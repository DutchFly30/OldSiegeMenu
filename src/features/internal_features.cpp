#include "internal_features.h"
#include "esp_renderer.h"
#include "../core/settings.h"
#include "../offsets/offsets.h"
#include <Windows.h>
#include <cmath>
#include <cstring>
#include <cstdio>
#include <algorithm>
#include <unordered_set>
#include <unordered_map>

namespace InternalFeatures {

namespace {
    uintptr_t g_ModuleBase = 0;
    bool g_SignaturesScanned = false;

    // Glow state
    uintptr_t g_LastGlowAddr = 0;
    float g_GlowBackup[7] = { 0 };
    bool g_HasGlowBackup = false;

    // FOV state
    uintptr_t g_CachedLiveFovBase = 0;
    float g_FovScaleBackup = 0.0f;
    float g_HipfireScale38 = 0.0f;
    float g_LastResolvedFovDeg = 60.0f;
    ULONGLONG g_LastFovScanMs = 0;

    // Camera cache
    uintptr_t g_CachedCamObj = 0;
    uintptr_t g_CachedCamOff = 0;
    bool g_CachedCamIsManager = false;
    std::string g_CachedCamLabel = "Cam: Zoeken...";
    ULONGLONG g_LastCamScanMs = 0;

    // Local player & spotted cache
    uintptr_t g_CachedLocalEnt = 0;
    uintptr_t g_CachedLocalPawn = 0;
    ULONGLONG g_LastLocalCheckMs = 0;
    std::unordered_map<uintptr_t, uintptr_t> g_SpottedCompCache;

    // Combat state
    double g_AccumX = 0.0;
    double g_AccumY = 0.0;
    ULONGLONG g_LastTriggerShotMs = 0;
    ULONGLONG g_TargetAcquiredMs = 0;
    uintptr_t g_LastTriggerTarget = 0;
    float g_SpinYaw = 0.0f;

    // Diagnostics
    InternalDiagnostics g_Diag{};

    bool IsReadableAddress(uintptr_t addr, size_t size) {
        if (addr < 0x10000ULL || addr > 0x7FFFFFFFFFFFULL) return false;
        MEMORY_BASIC_INFORMATION mbi{};
        if (VirtualQuery(reinterpret_cast<LPCVOID>(addr), &mbi, sizeof(mbi)) == 0) return false;
        if (mbi.State != MEM_COMMIT) return false;
        if (mbi.Protect & (PAGE_NOACCESS | PAGE_GUARD)) return false;
        uintptr_t regionEnd = reinterpret_cast<uintptr_t>(mbi.BaseAddress) + mbi.RegionSize;
        return (addr + size) <= regionEnd;
    }

    bool IsWritableAddress(uintptr_t addr, size_t size) {
        if (addr < 0x10000ULL || addr > 0x7FFFFFFFFFFFULL) return false;
        MEMORY_BASIC_INFORMATION mbi{};
        if (VirtualQuery(reinterpret_cast<LPCVOID>(addr), &mbi, sizeof(mbi)) == 0) return false;
        if (mbi.State != MEM_COMMIT) return false;
        if (mbi.Protect & (PAGE_NOACCESS | PAGE_GUARD)) return false;
        const DWORD writableMask = PAGE_READWRITE | PAGE_WRITECOPY | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY;
        if ((mbi.Protect & writableMask) == 0) return false;
        uintptr_t regionEnd = reinterpret_cast<uintptr_t>(mbi.BaseAddress) + mbi.RegionSize;
        return (addr + size) <= regionEnd;
    }

    template <typename T>
    bool SafeRead(uintptr_t addr, T& out) {
        if (!IsReadableAddress(addr, sizeof(T))) return false;
        std::memcpy(&out, reinterpret_cast<const void*>(addr), sizeof(T));
        return true;
    }

    template <typename T>
    bool SafeWrite(uintptr_t addr, const T& val) {
        if (!IsWritableAddress(addr, sizeof(T))) return false;
        std::memcpy(reinterpret_cast<void*>(addr), &val, sizeof(T));
        return true;
    }

    bool SafeReadBytes(uintptr_t addr, void* dst, size_t size) {
        if (!IsReadableAddress(addr, size)) return false;
        std::memcpy(dst, reinterpret_cast<const void*>(addr), size);
        return true;
    }

    uintptr_t SafeReadPtr(uintptr_t addr) {
        uintptr_t val = 0;
        if (!SafeRead(addr, val)) return 0;
        return Offsets::IsValidPtr(val) ? val : 0;
    }

    std::string SafeReadAsciiString(uintptr_t addr, size_t maxLen = 32) {
        if (!IsReadableAddress(addr, 1)) return {};
        char buf[64]{};
        size_t limit = std::min<size_t>(maxLen, sizeof(buf) - 1);
        for (size_t i = 0; i < limit; ++i) {
            char c = 0;
            if (!SafeRead(addr + i, c)) break;
            if (c < 0x20 || c > 0x7E) break;
            buf[i] = c;
        }
        return std::string(buf);
    }

    uintptr_t GetBase() {
        if (!g_ModuleBase) {
            g_ModuleBase = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
        }
        return g_ModuleBase;
    }

    uintptr_t Root(uintptr_t rva) {
        uintptr_t base = GetBase();
        if (!base || rva == 0) return 0;
        return SafeReadPtr(base + rva);
    }

    bool IsValidPos(const Vec3& v) {
        if (std::isnan(v.x) || std::isnan(v.y) || std::isnan(v.z)) return false;
        if (std::isinf(v.x) || std::isinf(v.y) || std::isinf(v.z)) return false;
        if (v.LengthSq() <= 0.0025f) return false;
        return std::fabs(v.x) < 3500.0f && std::fabs(v.y) < 3500.0f && std::fabs(v.z) < 1000.0f;
    }

    bool IsOrthonormalCamera(const Vec3& r, const Vec3& u, const Vec3& f, const Vec3& t) {
        if (std::isnan(r.x) || std::isnan(u.x) || std::isnan(f.x) || std::isnan(t.x)) return false;
        if (std::fabs(r.Length() - 1.0f) > 0.08f) return false;
        if (std::fabs(u.Length() - 1.0f) > 0.08f) return false;
        if (std::fabs(f.Length() - 1.0f) > 0.08f) return false;
        if (u.z <= 0.02f) return false;
        if (std::fabs(r.Dot(u)) > 0.08f) return false;
        if (std::fabs(r.Dot(f)) > 0.08f) return false;
        if (std::fabs(u.Dot(f)) > 0.08f) return false;
        return t.Length() > 0.05f && std::fabs(t.x) < 5000.0f && std::fabs(t.y) < 5000.0f && std::fabs(t.z) < 1500.0f;
    }

    // ---------- Glow ----------
    void UpdateGlow() {
        uintptr_t glowMgr = Root(Offsets::GlowManager);
        if (!glowMgr) {
            glowMgr = Root(0x5E3F4E8);
        }
        uintptr_t glowObj = glowMgr ? SafeReadPtr(glowMgr + Offsets::GlowBase) : 0;

        const uintptr_t backupOffs[7] = { 0x110, 0x114, 0x118, 0x11C, 0x130, 0x134, 0x138 };

        if (!g_Settings.glow.enabled) {
            if (g_HasGlowBackup && g_LastGlowAddr == glowObj && glowObj != 0) {
                for (int i = 0; i < 7; ++i) {
                    SafeWrite(glowObj + backupOffs[i], g_GlowBackup[i]);
                }
                g_HasGlowBackup = false;
            }
            return;
        }

        if (!glowObj) return;

        if (!g_HasGlowBackup || g_LastGlowAddr != glowObj) {
            bool ok = true;
            for (int i = 0; i < 7; ++i) {
                if (!SafeRead(glowObj + backupOffs[i], g_GlowBackup[i])) {
                    ok = false;
                    break;
                }
            }
            if (!ok) return;
            g_LastGlowAddr = glowObj;
            g_HasGlowBackup = true;
        }

        SafeWrite(glowObj + Offsets::GlowRed,          g_Settings.glow.glowRed);
        SafeWrite(glowObj + Offsets::GlowGreen,        g_Settings.glow.glowGreen);
        SafeWrite(glowObj + Offsets::GlowBlue,         g_Settings.glow.glowBlue);
        SafeWrite(glowObj + Offsets::GlowAlpha,        g_Settings.glow.glowAlpha);
        SafeWrite(glowObj + Offsets::GlowAlpha2,       g_Settings.glow.glowAlpha);
        SafeWrite(glowObj + Offsets::GlowDistance,     0.0f);
        SafeWrite(glowObj + Offsets::GlowDistance + 4, g_Settings.glow.glowDistance);
    }

    // ---------- Live FOV ----------
    uintptr_t ResolveLiveFovBase() {
        if (g_CachedLiveFovBase != 0) {
            float test = 0.0f;
            if (SafeRead(g_CachedLiveFovBase + 0x38, test) && test >= 0.15f && test <= 2.4f) {
                return g_CachedLiveFovBase;
            }
            g_CachedLiveFovBase = 0;
        }

        ULONGLONG now = GetTickCount64();
        if (now - g_LastFovScanMs < 500) return 0;
        g_LastFovScanMs = now;

        const uintptr_t rvas[3] = { Offsets::FovManager, 0x5225270, 0x51CB730 };
        for (uintptr_t rva : rvas) {
            uintptr_t fm = Root(rva);
            if (!fm) continue;

            uintptr_t p1 = SafeReadPtr(fm + 0x28);
            uintptr_t p2 = p1 ? SafeReadPtr(p1 + 0x0) : 0;
            float val = 0.0f;
            if (p2 && SafeRead(p2 + 0x38, val) && val >= 0.15f && val <= 2.4f) {
                g_CachedLiveFovBase = p2;
                return p2;
            }

            uintptr_t alt1 = SafeReadPtr(fm + 0x0);
            uintptr_t alt2 = alt1 ? SafeReadPtr(alt1 + 0x28) : 0;
            if (alt2 && SafeRead(alt2 + 0x38, val) && val >= 0.15f && val <= 2.4f) {
                g_CachedLiveFovBase = alt2;
                return alt2;
            }
        }
        return 0;
    }

    void UpdateFov() {
        float worldFov = g_Settings.camera.cameraFov;
        if (worldFov < 55.0f || worldFov > 150.0f) return;

        uintptr_t sm = Root(Offsets::SettingsManager);
        if (!sm) sm = Root(0x51DEE68);
        if (!sm) sm = Root(0x5E3D6E8);

        uintptr_t sAddr = (sm && Offsets::FovSetting != 0) ? (sm + Offsets::FovSetting) : 0;
        if (sAddr) {
            SafeWrite(sAddr, worldFov);
        }

        uintptr_t live = ResolveLiveFovBase();
        if (live != 0 && sAddr == 0) {
            bool isAds = (GetAsyncKeyState(VK_RBUTTON) & 0x8000) != 0;
            float curWorld = 0.0f;
            if (!isAds && SafeRead(live + 0x38, curWorld) && curWorld >= 0.4f && curWorld <= 2.4f) {
                if (g_FovScaleBackup == 0.0f) g_FovScaleBackup = curWorld;
                float worldScale = std::clamp(worldFov / 90.0f, 0.65f, 1.75f);
                SafeWrite(live + 0x38, worldScale);
            }
        }
    }

    float ResolveLiveZoomScale(uintptr_t liveFovBase, float vFovDeg, bool isAds) {
        if (!liveFovBase) return 1.0f;
        float curScale = 0.0f;
        if (!SafeRead(liveFovBase + 0x38, curScale) || curScale < 0.15f || curScale > 2.4f) {
            return 1.0f;
        }

        float expectedHip = g_FovScaleBackup > 0.4f
            ? g_FovScaleBackup
            : std::clamp(vFovDeg / 90.0f, 0.65f, 1.75f);

        if (!isAds && std::fabs(curScale - expectedHip) <= 0.12f) {
            g_HipfireScale38 = curScale;
            return 1.0f;
        }

        float hipBase = g_HipfireScale38 > 0.4f ? g_HipfireScale38 : expectedHip;
        if (curScale < hipBase - 0.02f) {
            return std::clamp(curScale / hipBase, 0.20f, 1.0f);
        }
        return 1.0f;
    }

    std::pair<float, float> GetStableFovTangents(float aspectRatio) {
        float vFovDeg = 60.0f;
        uintptr_t sm = Root(Offsets::SettingsManager);
        if (!sm) sm = Root(0x51DEE68);
        if (!sm) sm = Root(0x5E3D6E8);

        float deg = 0.0f;
        if (sm && Offsets::FovSetting != 0 && SafeRead(sm + Offsets::FovSetting, deg) && deg >= 50.0f && deg <= 160.0f) {
            vFovDeg = deg;
        } else if (g_Settings.camera.cameraFov >= 50.0f && g_Settings.camera.cameraFov <= 160.0f) {
            vFovDeg = g_Settings.camera.cameraFov;
        }
        g_LastResolvedFovDeg = vFovDeg;

        bool isAds = (GetAsyncKeyState(VK_RBUTTON) & 0x8000) != 0;
        float zoomScale = ResolveLiveZoomScale(ResolveLiveFovBase(), vFovDeg, isAds);

        constexpr float kDegToRad = 3.14159265358979323846f / 180.0f;
        float tanHalfV = std::tan(vFovDeg * 0.5f * kDegToRad) * zoomScale;
        float aspect = (aspectRatio >= 1.1f && aspectRatio <= 3.6f) ? aspectRatio : 1.7778f;
        return { tanHalfV * aspect, tanHalfV };
    }

    bool TryInterpretFovPair(float rawX, float rawY, float targetAspect, float& outFx, float& outFy) {
        float ax = std::fabs(rawX);
        float ay = std::fabs(rawY);
        bool isAds = (GetAsyncKeyState(VK_RBUTTON) & 0x8000) != 0;
        float minFy = isAds ? 0.14f : 0.52f;

        if (ax >= 0.25f && ax <= 3.6f && ay >= minFy && ay <= 2.2f) {
            if (std::fabs((ax / ay) - targetAspect) <= 0.015f) {
                outFx = ax;
                outFy = ay;
                return true;
            }
        }
        return false;
    }

    // ---------- Entity / Pawn / Skeleton / Team / Visibility ----------
    uintptr_t ResolvePawnFromEntity(uintptr_t entity) {
        if (Offsets::EntityPawn != 0) {
            uintptr_t p = SafeReadPtr(entity + Offsets::EntityPawn);
            if (p) return p;
        }
        if (Offsets::EntityChain1 != 0) {
            uintptr_t c1 = SafeReadPtr(entity + Offsets::EntityChain1);
            uintptr_t c2 = c1 ? SafeReadPtr(c1 + Offsets::EntityChain2) : 0;
            uintptr_t c3 = c2 ? SafeReadPtr(c2 + Offsets::EntityChain3) : 0;
            if (c3) return c3;
        }
        return 0;
    }

    uintptr_t ResolveSkeleton(uintptr_t pawn, uintptr_t entity) {
        uintptr_t mainComp = pawn ? SafeReadPtr(pawn + 0xD8) : 0;
        uintptr_t skel = mainComp ? SafeReadPtr(mainComp + 0xD0) : 0;
        if (skel) return skel;

        if (entity) {
            uintptr_t entSkel = SafeReadPtr(entity + 0x20);
            if (entSkel) return entSkel;
        }
        return pawn ? SafeReadPtr(pawn + 0x20) : 0;
    }

    void RefreshLocalPlayer() {
        ULONGLONG now = GetTickCount64();
        if (now - g_LastLocalCheckMs < 600 && g_CachedLocalEnt != 0) return;
        g_LastLocalCheckMs = now;

        uintptr_t gp = Root(Offsets::GameProfile);
        if (!gp) gp = Root(0x51B87B0);
        if (!gp) {
            g_CachedLocalEnt = 0;
            g_CachedLocalPawn = 0;
            return;
        }

        uintptr_t p1 = SafeReadPtr(gp + 0x78);
        uintptr_t p2 = p1 ? SafeReadPtr(p1 + 0x0) : 0;
        g_CachedLocalEnt = p2 ? SafeReadPtr(p2 + 0x28) : 0;
        g_CachedLocalPawn = g_CachedLocalEnt ? ResolvePawnFromEntity(g_CachedLocalEnt) : 0;
    }

    uintptr_t ResolveSpottedComponent(uintptr_t pawn) {
        if (!pawn) return 0;
        if (g_SpottedCompCache.size() > 128) g_SpottedCompCache.clear();

        auto it = g_SpottedCompCache.find(pawn);
        if (it != g_SpottedCompCache.end()) return it->second;

        uintptr_t mainComp = SafeReadPtr(pawn + 0xD8);
        if (!mainComp) {
            g_SpottedCompCache[pawn] = 0;
            return 0;
        }

        for (uintptr_t off = 0; off <= 0x78; off += 0x8) {
            uintptr_t comp = SafeReadPtr(mainComp + off);
            if (!comp) continue;
            uint8_t b1 = 255, b2 = 255;
            if (SafeRead(comp + 0x532, b1) && SafeRead(comp + 0x534, b2)) {
                if ((b1 == 0 || b1 == 1) && (b2 == 0 || b2 == 1)) {
                    g_SpottedCompCache[pawn] = comp;
                    return comp;
                }
            }
        }

        g_SpottedCompCache[pawn] = 0;
        return 0;
    }

    bool CheckPawnVisible(uintptr_t pawn, uintptr_t entity) {
        uintptr_t comp = ResolveSpottedComponent(pawn);
        if (comp) {
            uint8_t los = 255;
            if (SafeRead(comp + 0x532, los) && (los == 0 || los == 1)) {
                return los == 1;
            }
        }

        if (Offsets::SpottedChain1 != 0 && Offsets::SpottedChain2 != 0) {
            uintptr_t spPawn = pawn ? SafeReadPtr(pawn + Offsets::SpottedChain1) : 0;
            uint8_t bPawn = 0;
            if (spPawn && SafeRead(spPawn + Offsets::SpottedChain2, bPawn)) {
                return bPawn == 1;
            }

            uintptr_t spEnt = entity ? SafeReadPtr(entity + Offsets::SpottedChain1) : 0;
            uint8_t bEnt = 0;
            if (spEnt && SafeRead(spEnt + Offsets::SpottedChain2, bEnt)) {
                return bEnt == 1;
            }
        }
        return true;
    }

    std::string MapOperatorName(uint8_t ctu, uint8_t op) {
        uint16_t key = (static_cast<uint16_t>(ctu) << 8) | op;
        switch (key) {
            case 0x0101: return "SMOKE";
            case 0x0102: return "MUTE";
            case 0x0103: return "SLEDGE";
            case 0x0104: return "THATCHER";
            case 0x0201: return "CASTLE";
            case 0x0202: return "ASH";
            case 0x0203: return "PULSE";
            case 0x0204: return "THERMITE";
            case 0x0301: return "DOC";
            case 0x0302: return "ROOK";
            case 0x0303: return "TWITCH";
            case 0x0304: return "MONTAGNE";
            case 0x0401: return "GLAZ";
            case 0x0402: return "FUZE";
            case 0x0403: return "KAPKAN";
            case 0x0404: return "TACHANKA";
            case 0x0501: return "BLITZ";
            case 0x0502: return "IQ";
            case 0x0503: return "JAGER";
            case 0x0504: return "BANDIT";
            case 0x0601: return "BUCK";
            case 0x0602: return "FROST";
            case 0x0701: return "BLACKBEARD";
            case 0x0702: return "VALKYRIE";
            case 0x0801: return "CAPITAO";
            case 0x0802: return "CAVEIRA";
            case 0x0901: return "HIBANA";
            case 0x0902: return "ECHO";
            case 0x0A01: return "JACKAL";
            case 0x0A02: return "MIRA";
            case 0x0B01: return "YING";
            case 0x0B02: return "LESION";
            case 0x0C01: return "ZOFIA";
            case 0x0C02: return "ELA";
            case 0x0D01: return "DOKKAEBI";
            case 0x0D02: return "VIGIL";
            case 0x0E01: return "LION";
            case 0x0E02: return "FINKA";
            case 0x0F01: return "MAESTRO";
            case 0x0F02: return "ALIBI";
            case 0x1001: return "MAVERICK";
            case 0x1002: return "CLASH";
            case 0x1101: return "NOMAD";
            case 0x1102: return "KAID";
            case 0x1201: return "GRIDLOCK";
            case 0x1202: return "MOZZIE";
            case 0x1301: return "NOKK";
            case 0x1302: return "WARDEN";
            case 0x1401: return "AMARU";
            case 0x1402: return "GOYO";
            default: {
                if (ctu > 0) {
                    char buf[24];
                    snprintf(buf, sizeof(buf), "OP %u-%u", ctu, op);
                    return std::string(buf);
                }
                return "OPERATOR";
            }
        }
    }

    // ---------- Combat (Aimbot / Recoil / Silent Aim / Triggerbot) ----------
    void SendMouseMove(int dx, int dy) {
        INPUT input{};
        input.type = INPUT_MOUSE;
        input.mi.dx = dx;
        input.mi.dy = dy;
        input.mi.dwFlags = MOUSEEVENTF_MOVE;
        SendInput(1, &input, sizeof(INPUT));
    }

    void SendMouseClick() {
        INPUT inputs[2]{};
        inputs[0].type = INPUT_MOUSE;
        inputs[0].mi.dwFlags = MOUSEEVENTF_LEFTDOWN;
        inputs[1].type = INPUT_MOUSE;
        inputs[1].mi.dwFlags = MOUSEEVENTF_LEFTUP;
        SendInput(2, inputs, sizeof(INPUT));
    }

    void MoveMouseSubpixel(double dx, double dy) {
        g_AccumX += dx;
        g_AccumY += dy;
        int moveX = static_cast<int>(std::trunc(g_AccumX));
        int moveY = static_cast<int>(std::trunc(g_AccumY));
        if (moveX != 0 || moveY != 0) {
            g_AccumX -= moveX;
            g_AccumY -= moveY;
            SendMouseMove(moveX, moveY);
        }
    }

    bool PassesTeamFilter(const GameEntityInfo& ent, int filterIdx) {
        // 0=Enemies Only, 1=Friendlies Only, 2=All Players
        if (filterIdx == 1) return ent.isFriendly;
        if (filterIdx == 2) return true;
        return !ent.isFriendly;
    }

    Vec3 GetBoneWorldPos(const GameEntityInfo& ent, int boneIdx) {
        switch (boneIdx) {
            case 1:  return ent.neckPos;
            case 2:  return ent.chestPos;
            default: return ent.headPos;
        }
    }

    void UpdateCombat(const CameraViewData& cam, const std::vector<GameEntityInfo>& entities, float screenW, float screenH) {
        if (!cam.valid || screenW <= 1.0f || screenH <= 1.0f) return;

        const Vec2 center{ screenW * 0.5f, screenH * 0.5f };

        // 1. Recoil Control
        if (g_Settings.aimbot.recoilCompensation && (GetAsyncKeyState(VK_LBUTTON) & 0x8000) != 0) {
            double rx = g_Settings.aimbot.recoilStrengthX * 0.15;
            double ry = g_Settings.aimbot.recoilStrengthY * 0.25;
            MoveMouseSubpixel(rx, ry);
        }

        // Helper om beste target op scherm te kiezen
        auto findBestTarget = [&](float fovDeg, float maxDist, int teamFilter, bool visOnly, int priority, int boneIdx, Vec2& outAimPt) -> const GameEntityInfo* {
            const GameEntityInfo* best = nullptr;
            float bestScore = 1e9f;
            float fovRadiusPx = (fovDeg / 90.0f) * (screenH * 0.5f);

            for (const auto& ent : entities) {
                if (ent.health <= 0) continue;
                if (!PassesTeamFilter(ent, teamFilter)) continue;
                if (visOnly && !ent.isVisible) continue;

                float dist = cam.translation.DistanceTo(ent.feetPos);
                if (dist < 0.25f || dist > maxDist) continue;

                Vec3 boneWorld = GetBoneWorldPos(ent, boneIdx);
                Vec2 aimPt{};
                if (!EspRenderer::WorldToScreen(boneWorld, cam, screenW, screenH, aimPt)) continue;

                float dx = aimPt.x - center.x;
                float dy = aimPt.y - center.y;
                float crosshairDist = std::sqrt(dx * dx + dy * dy);
                if (crosshairDist > fovRadiusPx) continue;

                float score = crosshairDist;
                if (priority == 1) score = dist;
                else if (priority == 2) score = static_cast<float>(ent.health);

                if (score < bestScore) {
                    bestScore = score;
                    best = &ent;
                    outAimPt = aimPt;
                }
            }
            return best;
        };

        // 2. Aimbot
        if (g_Settings.aimbot.enabled && g_Settings.aimbot.aimKey.IsActive()) {
            Vec2 aimPt{};
            const GameEntityInfo* target = findBestTarget(
                g_Settings.aimbot.fov,
                g_Settings.aimbot.maxTargetDistance,
                g_Settings.aimbot.teamSelection,
                g_Settings.aimbot.visibilityCheck,
                g_Settings.aimbot.targetPriority,
                g_Settings.aimbot.aimBone,
                aimPt
            );

            if (target) {
                double smooth = std::max(1.0, static_cast<double>(g_Settings.aimbot.smoothness));
                double moveX = ((aimPt.x - center.x) / smooth) * g_Settings.aimbot.horizontalSensitivity;
                double moveY = ((aimPt.y - center.y) / smooth) * g_Settings.aimbot.verticalSensitivity;
                MoveMouseSubpixel(moveX, moveY);
            }
        }

        // 3. Silent Aim & Spinbot
        if (g_Settings.silentAim.spinbotEnabled) {
            g_SpinYaw += g_Settings.silentAim.spinSpeed * (1.0f / 144.0f);
            if (g_SpinYaw > 180.0f) g_SpinYaw -= 360.0f;
            float appliedYaw = g_Settings.silentAim.jitterYaw
                ? (g_SpinYaw + ((std::rand() % 2 == 0) ? 45.0f : -45.0f))
                : g_SpinYaw;
            if (Offsets::ViewAngles != 0) {
                // Schrijf command-angles alleen als lokale build-offset is ingevuld
                (void)appliedYaw;
            }
        }

        if (g_Settings.silentAim.enabled && g_Settings.silentAim.activationKey.IsActive()) {
            Vec2 aimPt{};
            const GameEntityInfo* target = findBestTarget(
                g_Settings.silentAim.fov,
                g_Settings.silentAim.maxDistance,
                g_Settings.silentAim.teamFilter,
                g_Settings.silentAim.visibilityFilter,
                g_Settings.silentAim.targetPriority,
                g_Settings.silentAim.boneSelection,
                aimPt
            );

            if (target) {
                int dx = static_cast<int>(std::lround(aimPt.x - center.x));
                int dy = static_cast<int>(std::lround(aimPt.y - center.y));
                if (std::abs(dx) > 1 || std::abs(dy) > 1) {
                    SendMouseMove(dx, dy);
                    if (g_Settings.silentAim.autoFire) {
                        SendMouseClick();
                    }
                    SendMouseMove(-dx, -dy);
                }
            }
        }

        // 4. Triggerbot
        if (g_Settings.triggerbot.enabled && g_Settings.triggerbot.activationKey.IsActive()) {
            const GameEntityInfo* crosshairTarget = nullptr;
            for (const auto& ent : entities) {
                if (ent.health <= 0) continue;
                if (!PassesTeamFilter(ent, g_Settings.triggerbot.teamFilter)) continue;
                if (g_Settings.triggerbot.visibilityFilter && !ent.isVisible) continue;

                float dist = cam.translation.DistanceTo(ent.feetPos);
                if (dist < 0.25f || dist > g_Settings.triggerbot.maxDistance) continue;

                Vec2 sHead{}, sFeet{};
                if (!EspRenderer::WorldToScreen(ent.headTopPos, cam, screenW, screenH, sHead)) continue;
                if (!EspRenderer::WorldToScreen(ent.feetPos, cam, screenW, screenH, sFeet)) continue;

                float top = sHead.y - 6.0f;
                float bottom = sFeet.y + 4.0f;
                float height = std::max(12.0f, bottom - top);
                float halfW = height * 0.28f;
                float midX = (sHead.x + sFeet.x) * 0.5f;

                if (center.x >= midX - halfW && center.x <= midX + halfW &&
                    center.y >= top && center.y <= bottom) {
                    crosshairTarget = &ent;
                    break;
                }
            }

            ULONGLONG now = GetTickCount64();
            if (!crosshairTarget) {
                g_LastTriggerTarget = 0;
            } else if (g_LastTriggerTarget != crosshairTarget->pawnAddress) {
                g_LastTriggerTarget = crosshairTarget->pawnAddress;
                g_TargetAcquiredMs = now;
            } else {
                int jitter = g_Settings.triggerbot.randomDelayMs > 0 ? (std::rand() % (g_Settings.triggerbot.randomDelayMs + 1)) : 0;
                int totalDelay = g_Settings.triggerbot.reactionDelayMs + jitter;
                if (static_cast<int>(now - g_TargetAcquiredMs) >= totalDelay) {
                    int cooldown = (g_Settings.triggerbot.triggerMode == 1) ? 110 : (g_Settings.triggerbot.triggerMode == 2 ? 75 : 240);
                    if (static_cast<int>(now - g_LastTriggerShotMs) >= cooldown) {
                        g_LastTriggerShotMs = now;
                        SendMouseClick();
                    }
                }
            }
        } else {
            g_LastTriggerTarget = 0;
        }
    }
}

void Initialize() {
    if (!g_SignaturesScanned) {
        Offsets::ScanAllSignatures();
        g_SignaturesScanned = true;
    }
}

void Tick(float screenW, float screenH) {
    if (!g_SignaturesScanned) {
        Initialize();
    }

    UpdateGlow();
    UpdateFov();

    CameraViewData cam = ReadLiveRenderCamera(screenW, screenH);
    if (cam.valid) {
        auto entities = GetEntities();
        UpdateCombat(cam, entities, screenW, screenH);
    }
}

CameraViewData ReadLiveRenderCamera(float screenW, float screenH) {
    CameraViewData cam{};
    float aspectRatio = (screenH > 1.0f) ? (screenW / screenH) : 1.7778f;

    auto tryReadCandidate = [&](uintptr_t obj, uintptr_t off, const char* label, bool isMgr) -> bool {
        if (!obj) return false;
        Vec3 r{}, u{}, f{}, t{};
        if (!SafeRead(obj + off + 0x00, r)) return false;
        if (!SafeRead(obj + off + 0x10, u)) return false;
        if (!SafeRead(obj + off + 0x20, f)) return false;
        if (!SafeRead(obj + off + 0x30, t)) return false;
        if (!IsOrthonormalCamera(r, u, f, t)) return false;

        float fx = 0.0f, fy = 0.0f;
        bool liveFov = false;
        if (isMgr) {
            float rx = 0.0f, ry = 0.0f;
            if (SafeRead(obj + Offsets::CamFovX, rx) && SafeRead(obj + Offsets::CamFovY, ry)) {
                liveFov = TryInterpretFovPair(rx, ry, aspectRatio, fx, fy);
            }
        }
        if (!liveFov) {
            auto fb = GetStableFovTangents(aspectRatio);
            fx = fb.first;
            fy = fb.second;
        }

        g_CachedCamObj = obj;
        g_CachedCamOff = off;
        g_CachedCamIsManager = isMgr;

        char buf[128];
        snprintf(buf, sizeof(buf), "Cam: %s+0x%llX | FOV[%s]: (%.3f, %.3f)",
                 label, static_cast<unsigned long long>(off), liveFov ? "LIVE" : "FB", fx, fy);
        g_CachedCamLabel = buf;

        cam.right = r;
        cam.up = u;
        cam.forward = f;
        cam.translation = t;
        cam.fovX = fx;
        cam.fovY = fy;
        cam.invertForward = r.Cross(u).Dot(f) > 0.0f;
        cam.valid = true;

        g_Diag.cameraValid = true;
        g_Diag.cameraSource = g_CachedCamLabel;
        return true;
    };

    // 1. Probeer gecachte camera eerst (0 extra scans per frame)
    if (g_CachedCamObj != 0) {
        if (tryReadCandidate(g_CachedCamObj, g_CachedCamOff, g_CachedCamIsManager ? "CamMgr" : "Cam", g_CachedCamIsManager)) {
            return cam;
        }
        g_CachedCamObj = 0;
        g_CachedCamIsManager = false;
    }

    ULONGLONG now = GetTickCount64();
    if (now - g_LastCamScanMs < 150) {
        g_Diag.cameraValid = false;
        g_Diag.cameraSource = g_CachedCamLabel;
        return cam;
    }
    g_LastCamScanMs = now;

    const uintptr_t knownCamOffsets[] = { 0x1C0, 0x1D0, 0x200, 0x7C0, 0xD0, 0x1A0, 0x210, 0x140, 0x180 };

    // 2. Scan CameraManager chains (AOB-matched + fallback)
    const uintptr_t camRvas[] = { Offsets::CameraManager, 0x5212488, 0x51B8960 };
    for (uintptr_t rva : camRvas) {
        uintptr_t cm = Root(rva);
        if (!cm) continue;

        uintptr_t p1 = SafeReadPtr(cm + 0x40);
        uintptr_t p2 = p1 ? SafeReadPtr(p1 + 0x0) : 0;
        if (p2) {
            for (uintptr_t off : knownCamOffsets) {
                if (tryReadCandidate(p2, off, "CamMgr->0x40->0x0", true)) return cam;
            }
        }

        uintptr_t p0 = SafeReadPtr(cm + 0x0);
        uintptr_t p0_40 = p0 ? SafeReadPtr(p0 + 0x40) : 0;
        uintptr_t p0_40_0 = p0_40 ? SafeReadPtr(p0_40 + 0x0) : 0;
        if (p0_40_0) {
            for (uintptr_t off : knownCamOffsets) {
                if (tryReadCandidate(p0_40_0, off, "CamMgr->0x0->0x40->0x0", true)) return cam;
            }
        }

        if (p1) {
            for (uintptr_t off : knownCamOffsets) {
                if (tryReadCandidate(p1, off, "CamMgr->0x40", false)) return cam;
            }
        }
    }

    // 3. Fallback: GameProfile -> 0x78 -> 0x0 -> 0x130
    uintptr_t gp = Root(Offsets::GameProfile);
    if (!gp) gp = Root(0x51B87B0);
    if (gp) {
        uintptr_t p1 = SafeReadPtr(gp + 0x78);
        uintptr_t p2 = p1 ? SafeReadPtr(p1 + 0x0) : 0;
        uintptr_t p3 = p2 ? SafeReadPtr(p2 + 0x130) : 0;
        if (p3) {
            for (uintptr_t off : knownCamOffsets) {
                if (tryReadCandidate(p3, off, "Profile->0x130", false)) return cam;
            }
        }
    }

    g_CachedCamLabel = "Cam: Geen actieve match-camera";
    g_Diag.cameraValid = false;
    g_Diag.cameraSource = g_CachedCamLabel;
    return cam;
}

std::vector<GameEntityInfo> GetEntities() {
    std::vector<GameEntityInfo> list;
    RefreshLocalPlayer();

    int localTeam = -1;
    if (g_CachedLocalEnt != 0) {
        uintptr_t localRep = SafeReadPtr(g_CachedLocalEnt + 0xA8);
        if (localRep) {
            SafeRead(localRep + 0x19E, localTeam);
        }
    }

    uintptr_t gameMgr = Root(Offsets::GameManager);
    if (!gameMgr) gameMgr = Root(0x5225280);
    if (!gameMgr) gameMgr = Root(0x51CB748);
    if (!gameMgr) {
        g_Diag.entityCount = 0;
        g_Diag.skeletonCount = 0;
        return list;
    }

    struct ListCandidate { uintptr_t listPtr; uint32_t count; };
    std::vector<ListCandidate> pools;
    std::unordered_set<uintptr_t> seenLists;

    auto tryAddList = [&](uintptr_t listOff, uintptr_t countOff) {
        uintptr_t lPtr = SafeReadPtr(gameMgr + listOff);
        uint32_t rawCnt = 0;
        if (lPtr && SafeRead(gameMgr + countOff, rawCnt)) {
            uint32_t cnt = rawCnt & 0x3FF;
            if (cnt >= 1 && cnt <= 128 && seenLists.insert(lPtr).second) {
                pools.push_back({ lPtr, cnt });
            }
        }
    };

    tryAddList(Offsets::EntityList, Offsets::EntityCount);
    if (Offsets::EntityList != 0x1C8) tryAddList(0x1C8, 0x1D0);
    tryAddList(0xB8, 0xC0);

    std::unordered_set<uintptr_t> seenPawns;
    int realSkeletons = 0;
    uint8_t skelBuf[0x1100]{};

    for (const auto& pool : pools) {
        for (uint32_t i = 0; i < pool.count; ++i) {
            uintptr_t e = SafeReadPtr(pool.listPtr + i * sizeof(uintptr_t));
            if (!e || e == g_CachedLocalEnt || e == g_CachedLocalPawn) continue;

            uintptr_t p1 = ResolvePawnFromEntity(e);
            uintptr_t obj = Offsets::EntityObject ? SafeReadPtr(e + Offsets::EntityObject) : 0;
            uintptr_t pawn = p1 ? p1 : (obj ? obj : e);
            bool isBot = (p1 == 0 && obj == 0);

            if (!pawn || pawn == g_CachedLocalEnt || pawn == g_CachedLocalPawn) continue;
            if (!seenPawns.insert(pawn).second) continue;

            uintptr_t skel = ResolveSkeleton(pawn, e);

            Vec3 posHint{};
            bool hasPos = false;
            if (SafeRead(pawn + 0x50, posHint) && IsValidPos(posHint)) {
                hasPos = true;
            } else if (skel && SafeRead(skel + 0xFD0, posHint) && IsValidPos(posHint)) {
                hasPos = true;
            }
            if (!hasPos) continue;

            int hp = 100;
            uintptr_t healthComp = SafeReadPtr(pawn + 0x28);
            int rawHp = 0;
            if (healthComp && SafeRead(healthComp + 0x148, rawHp)) {
                if (rawHp <= 0 || rawHp > 250) continue;
                hp = rawHp;
            }

            int teamId = -1;
            char fallbackName[32];
            snprintf(fallbackName, sizeof(fallbackName), isBot ? "Terrorist #%u" : "Player #%u", i + 1);
            std::string playerName = fallbackName;
            std::string operatorName = isBot ? "AI" : "OP";

            uintptr_t rep = SafeReadPtr(e + 0xA8);
            if (rep) {
                SafeRead(rep + 0x19E, teamId);
                uintptr_t namePtr = SafeReadPtr(rep + 0x1C8);
                if (namePtr) {
                    std::string parsed = SafeReadAsciiString(namePtr, 32);
                    if (!parsed.empty()) playerName = parsed;
                }
                uint8_t ctu = 0, opIdx = 0;
                SafeRead(rep + 0x1A6, ctu);
                SafeRead(rep + 0x1A7, opIdx);
                if (ctu > 0) operatorName = MapOperatorName(ctu, opIdx);
            }

            bool isEnemy = isBot || localTeam == -1 || teamId == -1 || teamId != localTeam;
            bool visible = !g_Settings.wallCheck.enabled || CheckPawnVisible(pawn, e);

            Vec3 feet = posHint;
            Vec3 head = feet + Vec3{ 0.0f, 0.0f, 1.48f };
            Vec3 neck = feet + Vec3{ 0.0f, 0.0f, 1.38f };
            Vec3 chest = feet + Vec3{ 0.0f, 0.0f, 1.12f };
            Vec3 spine = feet + Vec3{ 0.0f, 0.0f, 1.04f };
            Vec3 pelvis = feet + Vec3{ 0.0f, 0.0f, 0.90f };

            Vec3 weaponGrip{};
            bool hasWeaponGrip = false;
            Vec3 eyeFront{};
            bool hasEyeFront = false;
            bool hasRealSkel = false;

            if (skel && SafeReadBytes(skel, skelBuf, sizeof(skelBuf))) {
                auto readBone = [&](size_t boneOff, Vec3& outV) -> bool {
                    if (boneOff + sizeof(Vec3) > sizeof(skelBuf)) return false;
                    Vec3 v{};
                    std::memcpy(&v, skelBuf + boneOff, sizeof(Vec3));
                    if (IsValidPos(v) && (v - feet).LengthSq() <= 6.25f) {
                        outV = v;
                        return true;
                    }
                    return false;
                };

                Vec3 bFeet{};
                if (readBone(0xFD0, bFeet) || readBone(0x6C0, bFeet) || readBone(0x700, bFeet)) {
                    feet = bFeet;
                }

                Vec3 bHead{};
                if (readBone(0xF40, bHead) || readBone(0x660, bHead) || readBone(0x6A0, bHead)) {
                    head = bHead;
                    Vec3 bPelvis{};
                    if ((readBone(0xFA0, bPelvis) || readBone(0x6D0, bPelvis)) &&
                        head.DistanceTo(bPelvis) >= 0.20f && head.DistanceTo(bPelvis) <= 1.35f) {
                        pelvis = bPelvis;
                    } else {
                        pelvis = Vec3::Lerp(head, feet, 0.42f);
                    }

                    if (!readBone(0xFC0, neck) && !readBone(0x6B0, neck)) neck = Vec3::Lerp(head, pelvis, 0.16f);
                    if (!readBone(0xF80, chest)) chest = Vec3::Lerp(head, pelvis, 0.55f);
                    if (!readBone(0xF60, spine)) spine = Vec3::Lerp(chest, pelvis, 0.50f);
                    hasEyeFront = readBone(0x670, eyeFront);
                    hasWeaponGrip = readBone(0x6A0, weaponGrip);

                    hasRealSkel = true;
                    realSkeletons++;
                }
            }

            // Reconstrueer volledige anatomische 16-lijn skeleton (identiek aan GameEngine.cs)
            Vec3 bodyForward{ 0.0f, 0.0f, 0.0f };
            bool hasValidWeaponHold = false;
            if (hasWeaponGrip) {
                float gripDist = weaponGrip.DistanceTo(chest);
                if (gripDist >= 0.08f && gripDist <= 0.85f) hasValidWeaponHold = true;
                Vec3 fwdHoriz{ weaponGrip.x - chest.x, weaponGrip.y - chest.y, 0.0f };
                if (fwdHoriz.LengthSq() > 0.002f) bodyForward = fwdHoriz.Normalized();
            }
            if (bodyForward.LengthSq() == 0.0f && hasEyeFront) {
                Vec3 eyeHoriz{ eyeFront.x - head.x, eyeFront.y - head.y, 0.0f };
                if (eyeHoriz.LengthSq() > 0.001f) bodyForward = eyeHoriz.Normalized();
            }

            Vec3 bodyRight{};
            if (bodyForward.LengthSq() > 0.0f) {
                bodyRight = { -bodyForward.y, bodyForward.x, 0.0f };
            } else {
                bodyRight = { 1.0f, 0.0f, 0.0f };
                bodyForward = { 0.0f, -1.0f, 0.0f };
            }

            float standHeight = head.z - feet.z;
            float pelvisHeight = pelvis.z - feet.z;
            float heightRatio = std::clamp(standHeight / 1.52f, 0.45f, 1.15f);

            Vec3 lSh = chest - bodyRight * 0.18f;
            Vec3 rSh = chest + bodyRight * 0.18f;
            Vec3 lHa{}, rHa{}, lEl{}, rEl{};

            if (hasValidWeaponHold) {
                lHa = weaponGrip + bodyForward * 0.09f;
                rHa = weaponGrip - bodyForward * 0.06f;
                lEl = Vec3::Lerp(lSh, lHa, 0.52f) - bodyRight * 0.07f - Vec3{ 0.0f, 0.0f, 0.12f * heightRatio };
                rEl = Vec3::Lerp(rSh, rHa, 0.52f) + bodyRight * 0.07f - Vec3{ 0.0f, 0.0f, 0.12f * heightRatio };
            } else {
                lEl = lSh - bodyRight * 0.05f - Vec3{ 0.0f, 0.0f, 0.24f * heightRatio };
                rEl = rSh + bodyRight * 0.05f - Vec3{ 0.0f, 0.0f, 0.24f * heightRatio };
                lHa = lEl + bodyForward * 0.16f - Vec3{ 0.0f, 0.0f, 0.10f * heightRatio };
                rHa = rEl + bodyForward * 0.16f - Vec3{ 0.0f, 0.0f, 0.10f * heightRatio };
            }

            Vec3 lHip{}, rHip{}, lKn{}, rKn{}, lFt{}, rFt{};
            if (standHeight < 0.68f) {
                lHip = pelvis - bodyRight * 0.12f;
                rHip = pelvis + bodyRight * 0.12f;
                lKn = lHip - bodyForward * 0.42f;
                rKn = rHip - bodyForward * 0.42f;
                lFt = lKn - bodyForward * 0.42f;
                rFt = rKn - bodyForward * 0.42f;
            } else {
                float headCrouch = std::clamp((1.38f - standHeight) / 0.42f, 0.0f, 1.0f);
                float pelvisCrouch = std::clamp((0.82f - pelvisHeight) / 0.26f, 0.0f, 1.0f);
                float crouchFactor = std::max(headCrouch, pelvisCrouch);

                float hipHalfW = 0.11f + 0.04f * crouchFactor;
                float kneeOutW = 0.11f + 0.13f * crouchFactor;
                float kneeFwd = 0.03f + 0.34f * crouchFactor;
                float footBack = 0.12f * crouchFactor;

                lHip = pelvis - bodyRight * hipHalfW;
                rHip = pelvis + bodyRight * hipHalfW;
                lFt = feet - bodyRight * (hipHalfW + 0.02f) - bodyForward * footBack;
                rFt = feet + bodyRight * (hipHalfW + 0.02f) - bodyForward * footBack;

                lKn = Vec3::Lerp(lHip, lFt, 0.50f) - bodyRight * (kneeOutW - hipHalfW) + bodyForward * kneeFwd;
                rKn = Vec3::Lerp(rHip, rFt, 0.50f) + bodyRight * (kneeOutW - hipHalfW) + bodyForward * kneeFwd;
            }

            GameEntityInfo info{};
            info.entityAddress = e;
            info.pawnAddress = pawn;
            info.name = std::move(playerName);
            info.operatorName = std::move(operatorName);
            info.health = hp;
            info.teamId = teamId;
            info.isFriendly = !isEnemy;
            info.isBot = isBot;
            info.isVisible = visible;
            info.hasRealSkeleton = hasRealSkel;
            info.feetPos = feet;
            info.headPos = head;
            info.headTopPos = head + Vec3{ 0.0f, 0.0f, 0.15f };
            info.neckPos = neck;
            info.chestPos = chest;
            info.pelvisPos = pelvis;

            info.skeletonSegments = {
                { head, neck }, { neck, chest }, { chest, spine }, { spine, pelvis },
                { chest, lSh }, { lSh, lEl }, { lEl, lHa },
                { chest, rSh }, { rSh, rEl }, { rEl, rHa },
                { pelvis, lHip }, { lHip, lKn }, { lKn, lFt },
                { pelvis, rHip }, { rHip, rKn }, { rKn, rFt }
            };

            constexpr float halfExt = 0.36f;
            float z0 = feet.z;
            float z1 = info.headTopPos.z;
            info.box3DCorners[0] = { feet.x - halfExt, feet.y - halfExt, z0 };
            info.box3DCorners[1] = { feet.x + halfExt, feet.y - halfExt, z0 };
            info.box3DCorners[2] = { feet.x + halfExt, feet.y + halfExt, z0 };
            info.box3DCorners[3] = { feet.x - halfExt, feet.y + halfExt, z0 };
            info.box3DCorners[4] = { feet.x - halfExt, feet.y - halfExt, z1 };
            info.box3DCorners[5] = { feet.x + halfExt, feet.y - halfExt, z1 };
            info.box3DCorners[6] = { feet.x + halfExt, feet.y + halfExt, z1 };
            info.box3DCorners[7] = { feet.x - halfExt, feet.y + halfExt, z1 };

            list.push_back(std::move(info));
        }
    }

    g_Diag.entityCount = static_cast<int>(list.size());
    g_Diag.skeletonCount = realSkeletons;
    return list;
}

std::vector<GameGadgetInfo> GetGadgets() {
    std::vector<GameGadgetInfo> result;
    if (!g_Settings.utilityEsp.enabled && !g_Settings.utilityEsp.debugGadgetScan) {
        g_Diag.gadgetCount = 0;
        return result;
    }

    int localTeam = -1;
    if (g_CachedLocalEnt != 0) {
        uintptr_t localRep = SafeReadPtr(g_CachedLocalEnt + 0xA8);
        if (localRep) SafeRead(localRep + 0x19E, localTeam);
    }

    std::unordered_set<uintptr_t> seen;
    if (g_CachedLocalEnt) seen.insert(g_CachedLocalEnt);
    if (g_CachedLocalPawn) seen.insert(g_CachedLocalPawn);

    struct Pool { uintptr_t listPtr; uint32_t count; bool isGadgetPool; };
    std::vector<Pool> pools;
    std::unordered_set<uintptr_t> seenLists;

    auto probeContainer = [&](uintptr_t container, uintptr_t listOff, bool isGadgetPool) {
        uintptr_t listPtr = SafeReadPtr(container + listOff);
        if (!listPtr) return;
        uint64_t secondQword = 0;
        if (!SafeRead(container + listOff + 0x8, secondQword)) return;

        if (Offsets::IsValidPtr(static_cast<uintptr_t>(secondQword)) && secondQword > listPtr && (secondQword - listPtr) % 8 == 0) {
            uint64_t vecCount = (secondQword - listPtr) / 8;
            if (vecCount >= 1 && vecCount <= 256 && seenLists.insert(listPtr).second) {
                pools.push_back({ listPtr, static_cast<uint32_t>(vecCount), isGadgetPool });
                return;
            }
        }
        uint32_t cnt = static_cast<uint32_t>(secondQword & 0x3FF);
        if (cnt >= 1 && cnt <= 256 && seenLists.insert(listPtr).second) {
            pools.push_back({ listPtr, cnt, isGadgetPool });
        }
    };

    const uintptr_t gmRvas[] = { Offsets::GadgetManager, 0x5E98408, 0x51CB788 };
    for (uintptr_t rva : gmRvas) {
        uintptr_t gm = Root(rva);
        if (!gm) continue;
        for (uintptr_t off = 0; off <= 0x180; off += 0x8) {
            probeContainer(gm, off, true);
        }
        const uintptr_t subs[] = { 0x40, 0x38, 0x48, 0x50, 0x60, 0x70, 0x88 };
        for (uintptr_t sub : subs) {
            uintptr_t inner = SafeReadPtr(gm + sub);
            if (inner && inner != gm) {
                for (uintptr_t off = 0; off <= 0x60; off += 0x8) {
                    probeContainer(inner, off, true);
                }
            }
        }
    }

    uintptr_t nm = Root(Offsets::NetworkManager);
    if (!nm) nm = Root(0x51B8958);
    if (nm) {
        uintptr_t p1 = SafeReadPtr(nm + 0xF0);
        if (p1) {
            for (uintptr_t sub = 0; sub <= 0x60; sub += 0x8) {
                probeContainer(p1, sub, true);
            }
        }
    }

    for (const auto& pool : pools) {
        for (uint32_t i = 0; i < pool.count; ++i) {
            uintptr_t obj = SafeReadPtr(pool.listPtr + i * sizeof(uintptr_t));
            if (!obj || !seen.insert(obj).second) continue;

            // Sla player-entities over
            if (ResolvePawnFromEntity(obj) != 0) continue;

            uint32_t typeHash = 0;
            SafeRead(obj + Offsets::GadgetTypeHash, typeHash);

            UtilityType uType = UtilityType::Deployable;
            std::string label;
            bool isKnown = false;

            if (typeHash != 0) {
                uint32_t hi = typeHash >> 12;
                if (hi == 0x1) { uType = UtilityType::Grenade; label = "GRENADE"; isKnown = true; }
                else if (hi == 0x2) { uType = UtilityType::Smoke; label = "SMOKE"; isKnown = true; }
                else if (hi == 0x3) { uType = UtilityType::Flashbang; label = "FLASH"; isKnown = true; }
                else if (hi == 0x4) { uType = UtilityType::Explosive; label = "EXPLOSIVE"; isKnown = true; }
                else if (hi == 0x5) { uType = UtilityType::Deployable; label = "GADGET"; isKnown = true; }
            }

            if (!isKnown) {
                const uintptr_t nameOffs[] = { 0x10, 0x18, 0x30, 0xA8 };
                for (uintptr_t no : nameOffs) {
                    uintptr_t sp = SafeReadPtr(obj + no);
                    if (!sp) continue;
                    std::string s = SafeReadAsciiString(sp, 32);
                    if (s.empty()) continue;
                    if (s.find("Frag") != std::string::npos || s.find("Grenade") != std::string::npos) { uType = UtilityType::Grenade; label = "FRAG"; isKnown = true; break; }
                    if (s.find("Smoke") != std::string::npos || s.find("Gas") != std::string::npos) { uType = UtilityType::Smoke; label = "SMOKE"; isKnown = true; break; }
                    if (s.find("Flash") != std::string::npos || s.find("Stun") != std::string::npos) { uType = UtilityType::Flashbang; label = "FLASH"; isKnown = true; break; }
                    if (s.find("C4") != std::string::npos || s.find("Nitro") != std::string::npos || s.find("Claymore") != std::string::npos || s.find("Breach") != std::string::npos) { uType = UtilityType::Explosive; label = "EXPLOSIVE"; isKnown = true; break; }
                    if (s.find("Drone") != std::string::npos) { uType = UtilityType::Deployable; label = "DRONE"; isKnown = true; break; }
                    if (s.find("Cam") != std::string::npos || s.find("Valk") != std::string::npos) { uType = UtilityType::Deployable; label = "CAMERA"; isKnown = true; break; }
                }
            }

            if (!isKnown && !g_Settings.utilityEsp.debugGadgetScan) continue;
            if (!isKnown) {
                char buf[32];
                snprintf(buf, sizeof(buf), "OBJ 0x%X", typeHash);
                label = buf;
            }

            if (!g_Settings.utilityEsp.debugGadgetScan) {
                if (uType == UtilityType::Grenade && !g_Settings.utilityEsp.grenadeIndicators) continue;
                if (uType == UtilityType::Smoke && !g_Settings.utilityEsp.smokeIndicators) continue;
                if (uType == UtilityType::Flashbang && !g_Settings.utilityEsp.flashbangIndicators) continue;
                if (uType == UtilityType::Explosive && !g_Settings.utilityEsp.explosiveGadgetIndicators) continue;
                if (uType == UtilityType::Deployable && !g_Settings.utilityEsp.deployableGadgetIndicators) continue;
            }

            Vec3 pos{};
            bool hasPos = false;
            uintptr_t comp = SafeReadPtr(obj + Offsets::GadgetTransform);
            if (comp && SafeRead(comp + Offsets::GadgetWorldPos, pos) && IsValidPos(pos)) {
                hasPos = true;
            } else if (SafeRead(obj + Offsets::GadgetWorldPos, pos) && IsValidPos(pos)) {
                hasPos = true;
            }
            if (!hasPos) continue;

            uint8_t stateFlags = 0;
            SafeRead(obj + Offsets::GadgetState, stateFlags);
            if (!g_Settings.utilityEsp.debugGadgetScan && (stateFlags & 0x02) != 0) continue;

            uint8_t gTeam = 255;
            SafeRead(obj + Offsets::GadgetTeamId, gTeam);
            bool isEnemy = (localTeam == -1 || gTeam == 255 || static_cast<int>(gTeam) != localTeam);

            float fuse = 0.0f;
            float rawFuse = 0.0f;
            if (SafeRead(obj + Offsets::GadgetFuse, rawFuse) && rawFuse > 0.0f && rawFuse < 30.0f) {
                fuse = rawFuse;
            }

            GameGadgetInfo gInfo{};
            gInfo.address = obj;
            gInfo.label = std::move(label);
            gInfo.type = uType;
            gInfo.worldPos = pos;
            gInfo.isEnemy = isEnemy;
            gInfo.isVisible = !g_Settings.utilityEsp.utilityVisibility || ((stateFlags & 0x04) != 0);
            gInfo.isArmed = (stateFlags & 0x01) != 0;
            gInfo.remainingFuse = fuse;
            result.push_back(std::move(gInfo));
        }
    }

    g_Diag.gadgetCount = static_cast<int>(result.size());
    return result;
}

InternalDiagnostics GetDiagnostics() {
    return g_Diag;
}

} // namespace InternalFeatures
