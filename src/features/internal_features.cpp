#include "internal_features.h"
#include "esp_renderer.h"
#include "../core/settings.h"
#include "../offsets/offsets.h"
#include <Windows.h>
#include <cmath>
#include <cstring>
#include <cstdio>
#include <cctype>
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

        // FOV & Viewmodel (Gun Forward) state
        uintptr_t g_CachedLiveFovBase = 0;
        float g_FovScaleBackup = 0.0f;
        float g_HipfireScale38 = 0.0f;
        float g_WeaponFovBackup = 0.0f;
        bool g_HasWeaponFovBackup = false;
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
        uintptr_t g_LockedAimTarget = 0;
        uintptr_t g_LastTriggerTarget = 0;
        float g_SpinYaw = 0.0f;

        // Frame snapshot cache (voorkomt dubbele reads in RenderBackgroundVisuals)
        CameraViewData g_FrameCam{};
        std::vector<GameEntityInfo> g_FrameEntities;
        std::vector<GameGadgetInfo> g_FrameGadgets;
        ULONGLONG g_LastGadgetScanMs = 0;

        // Actieve glow kleur (laat g_Settings.glow.glowRed/Green/Blue intact)
        float g_ActiveGlowR = 0.85f;
        float g_ActiveGlowG = 0.15f;
        float g_ActiveGlowB = 0.22f;

        // Spotted negative lookup cooldown
        std::unordered_map<uintptr_t, ULONGLONG> g_SpottedMissMs;

        // Entity metadata cache (scheelt tientallen reads per entity per frame)
        struct EntityMetaCacheEntry {
            ULONGLONG lastRefreshMs = 0;
            int teamId = -1;
            std::string name;
        };
        std::unordered_map<uintptr_t, EntityMetaCacheEntry> g_EntityMetaCache;

        // Diagnostics
        InternalDiagnostics g_Diag{};

        // Voorbeeld van een snelle page-cache in InternalFeatures (leeg deze aan het begin van Tick())
        struct PageAccessCache {
            ULONGLONG tickMs = 0;
            std::unordered_map<uintptr_t, bool> readablePages;
            std::unordered_map<uintptr_t, bool> writablePages;

            void BeginFrame(ULONGLONG nowMs) {
                if (nowMs != tickMs) {
                    tickMs = nowMs;
                    readablePages.clear();
                    writablePages.clear();
                }
            }
        };

        inline PageAccessCache g_PageCache;

        bool IsReadableAddressFast(uintptr_t addr, size_t size) {
            if (addr < 0x10000ULL || addr > 0x7FFFFFFFFFFFULL || size == 0) return false;
            g_PageCache.BeginFrame(GetTickCount64());

            constexpr uintptr_t kPageMask = ~static_cast<uintptr_t>(0xFFF);
            uintptr_t pageStart = addr & kPageMask;
            uintptr_t pageEnd = (addr + size - 1) & kPageMask;

            for (uintptr_t page = pageStart; page <= pageEnd; page += 0x1000) {
                auto it = g_PageCache.readablePages.find(page);
                if (it != g_PageCache.readablePages.end()) {
                    if (!it->second) return false;
                    continue;
                }
                MEMORY_BASIC_INFORMATION mbi{};
                bool ok = (VirtualQuery(reinterpret_cast<LPCVOID>(page), &mbi, sizeof(mbi)) != 0) &&
                    (mbi.State == MEM_COMMIT) &&
                    ((mbi.Protect & (PAGE_NOACCESS | PAGE_GUARD)) == 0);
                g_PageCache.readablePages[page] = ok;
                if (!ok) return false;
            }
            return true;
        }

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

        // src/features/internal_features.cpp
        template <typename T>
        bool SafeRead(uintptr_t addr, T& out) {
            if (addr < 0x10000ULL || addr > 0x7FFFFFFFFFFFULL) return false;
            __try {
                out = *reinterpret_cast<const T*>(addr);
                return true;
            }
            __except (EXCEPTION_EXECUTE_HANDLER) {
                return false;
            }
        }

        template <typename T>
        bool SafeRead(uintptr_t addr, T& out) {
            if (addr < 0x10000ULL || addr >(0x7FFFFFFFFFFFULL - sizeof(T))) return false;
            __try {
                out = *reinterpret_cast<const T*>(addr);
                return true;
            }
            __except (EXCEPTION_EXECUTE_HANDLER) {
                return false;
            }
        }

        template <typename T>
        bool SafeWrite(uintptr_t addr, const T& val) {
            if (addr < 0x10000ULL || addr >(0x7FFFFFFFFFFFULL - sizeof(T))) return false;
            __try {
                *reinterpret_cast<T*>(addr) = val;
                return true;
            }
            __except (EXCEPTION_EXECUTE_HANDLER) {
                return false;
            }
        }

        bool SafeReadBytes(uintptr_t addr, void* dst, size_t size) {
            if (!dst || size == 0 || size > 0x100000ULL) return false;
            if (addr < 0x10000ULL || addr >(0x7FFFFFFFFFFFULL - size)) return false;
            __try {
                std::memcpy(dst, reinterpret_cast<const void*>(addr), size);
                return true;
            }
            __except (EXCEPTION_EXECUTE_HANDLER) {
                return false;
            }
        }

        std::string SafeReadAsciiString(uintptr_t addr, size_t maxLen = 32) {
            if (addr < 0x10000ULL || addr > 0x7FFFFFFFFFFFULL) return {};
            char buf[64]{};
            size_t limit = std::min<size_t>(maxLen, sizeof(buf) - 1);
            size_t toEndOfPage = 0x1000 - (addr & 0xFFF);
            size_t readLen = std::min(limit, toEndOfPage);
            if (!SafeReadBytes(addr, buf, readLen)) return {};

            std::string out;
            out.reserve(readLen);
            for (size_t i = 0; i < readLen; ++i) {
                char c = buf[i];
                if (c < 0x20 || c > 0x7E) break;
                out.push_back(c);
            }
            return out;
        }

        uintptr_t SafeReadPtr(uintptr_t addr) {
            uintptr_t val = 0;
            if (!SafeRead(addr, val)) return 0;
            return Offsets::IsValidPtr(val) ? val : 0;
        }


        std::string ToLowerAscii(const std::string& in) {
            std::string out = in;
            for (char& c : out) {
                c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            }
            return out;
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
            if (!std::isfinite(r.x) || !std::isfinite(u.x) || !std::isfinite(f.x) || !std::isfinite(t.x)) return false;
            if (std::fabs(r.Length() - 1.0f) > 0.08f) return false;
            if (std::fabs(u.Length() - 1.0f) > 0.08f) return false;
            if (std::fabs(f.Length() - 1.0f) > 0.08f) return false;
            if (std::fabs(r.Dot(u)) > 0.08f) return false;
            if (std::fabs(u.Dot(f)) > 0.08f) return false;
            if (std::fabs(r.Dot(f)) > 0.08f) return false;
            if (std::fabs(r.Cross(u).Dot(f)) < 0.90f) return false;
            return t.Length() > 0.05f &&
                std::fabs(t.x) < 5000.0f &&
                std::fabs(t.y) < 5000.0f &&
                std::fabs(t.z) < 1500.0f;
        }

        // ---------- Glow ----------
        void HsvToRgb(float h, float s, float v, float& outR, float& outG, float& outB) {
            if (s <= 0.0f) {
                outR = outG = outB = v;
                return;
            }
            float hh = std::fmod(h, 1.0f);
            if (hh < 0.0f) hh += 1.0f;
            hh *= 6.0f;
            int sector = static_cast<int>(hh);
            float frac = hh - static_cast<float>(sector);
            float p = v * (1.0f - s);
            float q = v * (1.0f - s * frac);
            float t = v * (1.0f - s * (1.0f - frac));
            switch (sector) {
            case 0:  outR = v; outG = t; outB = p; break;
            case 1:  outR = q; outG = v; outB = p; break;
            case 2:  outR = p; outG = v; outB = t; break;
            case 3:  outR = p; outG = q; outB = v; break;
            case 4:  outR = t; outG = p; outB = v; break;
            default: outR = v; outG = p; outB = q; break;
            }
        }

        void UpdateGlow() {
            uintptr_t glowMgr = Root(Offsets::GlowManager);
            if (!glowMgr) glowMgr = Root(0x5E99BE0);
            if (!glowMgr) glowMgr = Root(0x5E3F4E8);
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

            float r = g_Settings.glow.glowRed;
            float g = g_Settings.glow.glowGreen;
            float b = g_Settings.glow.glowBlue;
            if (g_Settings.glow.rainbowGlow) {
                double tSec = static_cast<double>(GetTickCount64()) / 1000.0;
                float hue = static_cast<float>(std::fmod(tSec * static_cast<double>(g_Settings.glow.rainbowSpeed), 1.0));
                HsvToRgb(hue, 1.0f, 1.0f, r, g, b);
            }

            g_ActiveGlowR = r;
            g_ActiveGlowG = g;
            g_ActiveGlowB = b;

            SafeWrite(glowObj + Offsets::GlowRed, r * 4.0f);
            SafeWrite(glowObj + Offsets::GlowGreen, g * 4.0f);
            SafeWrite(glowObj + Offsets::GlowBlue, b * 4.0f);
            SafeWrite(glowObj + Offsets::GlowAlpha, g_Settings.glow.glowAlpha);
            SafeWrite(glowObj + Offsets::GlowAlpha2, g_Settings.glow.glowAlpha);
            SafeWrite(glowObj + Offsets::GlowDistance, g_Settings.glow.glowDistance);
            SafeWrite(glowObj + 0x134, 0.0f);
        }

        // ---------- Live FOV & Gun Forward (Viewmodel FOV) ----------
        uintptr_t ResolveLiveFovBase() {
            if (g_CachedLiveFovBase != 0) {
                float test = 0.0f;
                if (SafeRead(g_CachedLiveFovBase + Offsets::FovWorldScale, test) && test >= 0.12f && test <= 2.6f) {
                    return g_CachedLiveFovBase;
                }
                g_CachedLiveFovBase = 0;
            }

            ULONGLONG now = GetTickCount64();
            if (now - g_LastFovScanMs < 500) return 0;
            g_LastFovScanMs = now;

            const uintptr_t rvas[2] = { Offsets::FovManager, 0x51CB730 };
            for (uintptr_t rva : rvas) {
                uintptr_t fm = Root(rva);
                if (!fm) continue;

                uintptr_t p1 = SafeReadPtr(fm + 0x28);
                uintptr_t p2 = p1 ? SafeReadPtr(p1 + 0x0) : 0;
                float val = 0.0f;
                if (p2 && SafeRead(p2 + Offsets::FovWorldScale, val) && val >= 0.12f && val <= 2.6f) {
                    g_CachedLiveFovBase = p2;
                    return p2;
                }

                uintptr_t alt1 = SafeReadPtr(fm + 0x0);
                uintptr_t alt2 = alt1 ? SafeReadPtr(alt1 + 0x28) : 0;
                if (alt2 && SafeRead(alt2 + Offsets::FovWorldScale, val) && val >= 0.12f && val <= 2.6f) {
                    g_CachedLiveFovBase = alt2;
                    return alt2;
                }
            }
            return 0;
        }

        void UpdateFov() {
            float worldFov = g_Settings.camera.cameraFov;
            if (worldFov < 55.0f || worldFov > 150.0f) return;

            // 1. Schrijf naar SettingsManager + FovSetting (0x458) met alle bekende fallback RVAs
            uintptr_t sm = Root(Offsets::SettingsManager);
            if (!sm) sm = Root(0x5E3D6E8);
            if (!sm) sm = Root(0x51DEE68);
            if (!sm) sm = Root(0x51B87A0);

            if (sm && Offsets::FovSetting != 0) {
                SafeWrite(sm + Offsets::FovSetting, worldFov);
            }

            // 2. Schrijf live Camera FOV (0x38) & Viewmodel / Gun Forward FOV (0x3C) naar FovManager
            uintptr_t live = ResolveLiveFovBase();
            if (live != 0) {
                bool isAds = (GetAsyncKeyState(VK_RBUTTON) & 0x8000) != 0;

                float curWorld = 0.0f;
                if (!isAds && SafeRead(live + Offsets::FovWorldScale, curWorld) && curWorld >= 0.40f && curWorld <= 2.40f) {
                    if (g_FovScaleBackup <= 0.01f) {
                        g_FovScaleBackup = curWorld;
                    }
                    float desiredScale = std::clamp(worldFov / 90.0f, 0.65f, 1.75f);
                    SafeWrite(live + Offsets::FovWorldScale, desiredScale);
                    g_HipfireScale38 = desiredScale;
                }

                // Gun naar voren zetten (Viewmodel FOV op offset 0x3C)
                float curWeapon = 0.0f;
                if (SafeRead(live + Offsets::FovWeaponScale, curWeapon) && curWeapon >= 0.35f && curWeapon <= 2.25f) {
                    if (!g_HasWeaponFovBackup) {
                        g_WeaponFovBackup = curWeapon;
                        g_HasWeaponFovBackup = true;
                    }
                    if (g_Settings.camera.customWeaponFov) {
                        if (!isAds) {
                            float baseWpn = (g_WeaponFovBackup > 0.35f) ? g_WeaponFovBackup : 1.0f;
                            float desiredWeapon = std::clamp(baseWpn * g_Settings.camera.weaponFovScale, 0.50f, 1.85f);
                            SafeWrite(live + Offsets::FovWeaponScale, desiredWeapon);
                        }
                    }
                    else if (g_HasWeaponFovBackup && !isAds) {
                        SafeWrite(live + Offsets::FovWeaponScale, g_WeaponFovBackup);
                    }
                }
            }
        }

        float ResolveLiveZoomScale(uintptr_t liveFovBase, bool isAds) {
            if (!liveFovBase) return 1.0f;
            float curScale = 0.0f;
            if (!SafeRead(liveFovBase + Offsets::FovWorldScale, curScale) || curScale < 0.12f || curScale > 2.6f) {
                return 1.0f;
            }

            if (!isAds) {
                if (curScale >= 0.55f && curScale <= 2.2f) {
                    g_HipfireScale38 = curScale;
                }
                return 1.0f;
            }

            float hipBase = (g_HipfireScale38 >= 0.55f) ? g_HipfireScale38 : std::clamp(g_Settings.camera.cameraFov / 90.0f, 0.65f, 1.75f);
            if (curScale < hipBase - 0.01f) {
                return std::clamp(curScale / hipBase, 0.15f, 1.0f);
            }
            return 1.0f;
        }

        std::pair<float, float> GetStableFovTangents(float aspectRatio) {
            float vFovDeg = std::clamp(g_Settings.camera.cameraFov, 55.0f, 150.0f);
            bool isAds = (GetAsyncKeyState(VK_RBUTTON) & 0x8000) != 0;
            float zoomScale = ResolveLiveZoomScale(ResolveLiveFovBase(), isAds);

            constexpr float kDegToRad = 3.14159265358979323846f / 180.0f;
            float tanHalfV = std::tan(vFovDeg * 0.5f * kDegToRad) * zoomScale;
            float aspect = (aspectRatio >= 1.1f && aspectRatio <= 3.65f) ? aspectRatio : 1.7778f;
            return { tanHalfV * aspect, tanHalfV };
        }

        bool TryInterpretFovPair(float rawX, float rawY, float& outFx, float& outFy) {
            if (!std::isfinite(rawX) || !std::isfinite(rawY)) return false;
            float ax = std::fabs(rawX);
            float ay = std::fabs(rawY);
            if (ax < 0.08f || ax > 4.2f || ay < 0.05f || ay > 2.6f) return false;

            float ratio = ax / ay;
            if (ratio < 1.10f || ratio > 3.65f) return false;

            outFx = ax;
            outFy = ay;
            return true;
        }

        // ---------- Entity / Pawn / Skeleton / Team / Hostage / Visibility ----------
        uintptr_t ResolvePawnFromEntity(uintptr_t entity) {
            if (Offsets::EntityPawn != 0) {
                uintptr_t p = SafeReadPtr(entity + Offsets::EntityPawn);
                if (p) return p;
            }
            if (Offsets::EntityChain1 != 0 && Offsets::EntityChain3 != 0) {
                uintptr_t c1 = SafeReadPtr(entity + Offsets::EntityChain1);
                uintptr_t c2 = c1 ? SafeReadPtr(c1 + Offsets::EntityChain2) : 0;
                uintptr_t c3 = c2 ? SafeReadPtr(c2 + Offsets::EntityChain3) : 0;
                if (c3) return c3;
            }
            return 0;
        }

        Vec3 ResolveEntityGroundPos(uintptr_t entity, uintptr_t pawn) {
            Vec3 bestPos{};
            bool hasBest = false;

            auto considerPos = [&](const Vec3& p) {
                if (!IsValidPos(p)) return;
                if (!hasBest) {
                    bestPos = p;
                    hasBest = true;
                    return;
                }
                float horizDist = std::hypot(p.x - bestPos.x, p.y - bestPos.y);
                if (horizDist < 1.8f && p.z < bestPos.z && (bestPos.z - p.z) < 1.5f) {
                    bestPos = p;
                }
                };

            const uintptr_t bases[2] = { pawn, entity };
            for (uintptr_t b : bases) {
                if (!b) continue;

                Vec3 pDirect{};
                if (SafeRead(b + 0x50, pDirect)) considerPos(pDirect);

                const uintptr_t compOffs[2] = { 0x18, 0x20 };
                for (uintptr_t co : compOffs) {
                    uintptr_t comp = SafeReadPtr(b + co);
                    if (!comp) continue;
                    Vec3 pComp{};
                    if (SafeRead(comp + 0x50, pComp)) considerPos(pComp);
                }
            }

            return bestPos;
        }

        void RefreshLocalPlayer(const Vec3* camPosHint = nullptr) {
            ULONGLONG now = GetTickCount64();
            if (now - g_LastLocalCheckMs < 250 && g_CachedLocalEnt != 0) return;
            g_LastLocalCheckMs = now;

            g_CachedLocalEnt = 0;
            g_CachedLocalPawn = 0;

            // 1. Primaire methode via GameProfile
            const uintptr_t profRvas[3] = { Offsets::GameProfile, 0x51B87B0, 0x5212338 };
            for (uintptr_t rva : profRvas) {
                uintptr_t gp = Root(rva);
                if (!gp) continue;

                uintptr_t p1 = SafeReadPtr(gp + 0x78);
                uintptr_t p2 = p1 ? SafeReadPtr(p1 + 0x0) : 0;
                uintptr_t localEnt = p2 ? SafeReadPtr(p2 + 0x28) : 0;
                if (!localEnt && p2) localEnt = SafeReadPtr(p2 + 0x30);
                if (localEnt) {
                    g_CachedLocalEnt = localEnt;
                    g_CachedLocalPawn = ResolvePawnFromEntity(localEnt);
                    return;
                }
            }

            // 2. Fallback via camera-positie (vind de entity die exact op de speler-camera staat)
            if (camPosHint && IsValidPos(*camPosHint)) {
                uintptr_t gameMgr = Root(Offsets::GameManager);
                if (!gameMgr) gameMgr = Root(0x51CB748);
                uintptr_t listPtr = gameMgr ? SafeReadPtr(gameMgr + Offsets::EntityList) : 0;
                uint32_t rawCount = 0;
                if (gameMgr) SafeRead(gameMgr + Offsets::EntityCount, rawCount);
                int count = static_cast<int>(rawCount & 0xFFFF);

                if (listPtr && count > 0 && count <= 128) {
                    float bestDist = 1.15f;
                    for (int i = 0; i < count; ++i) {
                        uintptr_t e = SafeReadPtr(listPtr + static_cast<size_t>(i) * sizeof(uintptr_t));
                        if (!e) continue;
                        uintptr_t p = ResolvePawnFromEntity(e);
                        Vec3 pos = ResolveEntityGroundPos(e, p);
                        if (!IsValidPos(pos)) continue;

                        float horiz = std::hypot(pos.x - camPosHint->x, pos.y - camPosHint->y);
                        float dz = camPosHint->z - pos.z;
                        if (horiz < bestDist && dz >= -0.3f && dz <= 2.1f) {
                            bestDist = horiz;
                            g_CachedLocalEnt = e;
                            g_CachedLocalPawn = p ? p : e;
                        }
                    }
                }
            }
        }

        int ReadEntityHealth(uintptr_t entity, uintptr_t pawn) {
            const uintptr_t bases[2] = { pawn, entity };
            const uintptr_t chain1Offs[3] = { 0x28, 0x18, 0x20 };
            const uintptr_t chain2Offs[3] = { 0xD8, 0xB8, 0x118 };
            const uintptr_t hpOffs[4] = { 0x148, 0x168, 0x140, 0x170 };

            for (uintptr_t b : bases) {
                if (!b) continue;
                for (uintptr_t c1 : chain1Offs) {
                    uintptr_t comp1 = SafeReadPtr(b + c1);
                    if (!comp1) continue;
                    for (uintptr_t c2 : chain2Offs) {
                        uintptr_t comp2 = SafeReadPtr(comp1 + c2);
                        if (!comp2) continue;
                        for (uintptr_t ho : hpOffs) {
                            int hp = 0;
                            if (SafeRead(comp2 + ho, hp) && hp > 0 && hp <= 300) {
                                return hp;
                            }
                        }
                    }
                }
            }
            return 100;
        }

        int ReadEntityTeam(uintptr_t entity) {
            const uintptr_t repOffs[3] = { 0xA8, 0xC8, 0x88 };
            const uintptr_t byteOffs[3] = { 0x19E, 0x1A2, 0x192 };
            const uintptr_t intOffs[3] = { 0x198, 0x190, 0x140 };
            for (uintptr_t ro : repOffs) {
                uintptr_t rep = SafeReadPtr(entity + ro);
                if (!rep) continue;
                for (uintptr_t bo : byteOffs) {
                    uint8_t teamByte = 0xFF;
                    if (SafeRead(rep + bo, teamByte) && teamByte >= 2 && teamByte <= 4) {
                        return static_cast<int>(teamByte);
                    }
                }
                for (uintptr_t io : intOffs) {
                    int teamInt = -1;
                    if (SafeRead(rep + io, teamInt) && teamInt >= 2 && teamInt <= 4) {
                        return teamInt;
                    }
                }
            }
            return -1;
        }

        std::string ReadEntityName(uintptr_t entity, int idx, bool isBot) {
            const uintptr_t repOffs[3] = { 0xA8, 0xC8, 0x88 };
            const uintptr_t nameOffs[4] = { 0x108, 0x100, 0x188, 0x178 }; // 0x108 uit r6menu
            for (uintptr_t ro : repOffs) {
                uintptr_t rep = SafeReadPtr(entity + ro);
                if (!rep) continue;
                for (uintptr_t no : nameOffs) {
                    uintptr_t namePtr = SafeReadPtr(rep + no);
                    if (!namePtr) continue;
                    std::string s = SafeReadAsciiString(namePtr, 24);
                    if (s.size() >= 2) return s;
                }
            }
            char buf[32];
            snprintf(buf, sizeof(buf), isBot ? "Terrorist #%d" : "Operator #%d", idx + 1);
            return std::string(buf);
        }

        bool CheckPawnVisible(uintptr_t entity, uintptr_t pawn) {
            uintptr_t target = pawn ? pawn : entity;
            if (!target) return true;

            auto isValidSpottedObj = [](uintptr_t cand) -> bool {
                if (!cand) return false;
                uintptr_t vtable = SafeReadPtr(cand);
                if (!vtable) return false;
                uint8_t b532 = 0xFF, b534 = 0xFF, b530 = 0xFF;
                if (!SafeRead(cand + 0x532, b532) || !SafeRead(cand + 0x534, b534)) return false;
                if ((b532 != 0 && b532 != 1) || (b534 != 0 && b534 != 1)) return false;
                if (SafeRead(cand + 0x530, b530) && b530 > 8) return false;
                return true; // 0/0 (occluded) blijft geldig gecachet!
                };

            auto it = g_SpottedCompCache.find(target);
            uintptr_t spotComp = (it != g_SpottedCompCache.end()) ? it->second : 0;
            if (spotComp && !isValidSpottedObj(spotComp)) {
                spotComp = 0;
                g_SpottedCompCache.erase(target);
            }

            ULONGLONG now = GetTickCount64();
            if (!spotComp) {
                auto missIt = g_SpottedMissMs.find(target);
                if (missIt != g_SpottedMissMs.end() && (now - missIt->second) < 500) {
                    return true;
                }
                if (g_SpottedCompCache.size() > 128) g_SpottedCompCache.clear();
                if (g_SpottedMissMs.size() > 128) g_SpottedMissMs.clear();

                uintptr_t containers[3]{};
                int numContainers = 0;
                uintptr_t p18 = SafeReadPtr(target + Offsets::SpottedChain1);
                if (p18) containers[numContainers++] = SafeReadPtr(p18 + Offsets::SpottedChain2);
                containers[numContainers++] = SafeReadPtr(target + 0xD8);
                if (entity && entity != target) {
                    uintptr_t e18 = SafeReadPtr(entity + Offsets::SpottedChain1);
                    if (e18) containers[numContainers++] = SafeReadPtr(e18 + Offsets::SpottedChain2);
                }

                for (int cIdx = 0; cIdx < numContainers && !spotComp; ++cIdx) {
                    uintptr_t compList = containers[cIdx];
                    if (!compList) continue;
                    for (uintptr_t off = 0x0; off <= 0x120; off += 0x8) {
                        uintptr_t cand = SafeReadPtr(compList + off);
                        if (isValidSpottedObj(cand)) {
                            spotComp = cand;
                            g_SpottedCompCache[target] = spotComp;
                            g_SpottedMissMs.erase(target);
                            break;
                        }
                    }
                }
                if (!spotComp) {
                    g_SpottedMissMs[target] = now;
                    return true;
                }
            }

            uint8_t vis = 0;
            if (SafeRead(spotComp + 0x532, vis) && (vis == 0 || vis == 1)) {
                return vis == 1;
            }
            return true;
        }

        // Herkent of een entity een Hostage is (via naam, neutraal team-ID 2, of hostage HP/eigenschappen)
        bool DetectHostageEntity(const GameEntityInfo& info, int localTeam) {
            std::string lowName = ToLowerAscii(info.name);
            std::string lowOp = ToLowerAscii(info.operatorName);
            if (lowName.find("hostage") != std::string::npos ||
                lowName.find("vip") != std::string::npos ||
                lowName.find("civilian") != std::string::npos ||
                lowOp.find("hostage") != std::string::npos) {
                return true;
            }

            // In R6 Siege zijn Attackers team 3, Defenders team 4 en Hostage/Neutral team 2
            if (info.teamId == 2 && (localTeam == 3 || localTeam == 4)) {
                return true;
            }

            // Hostages in T-Hunt/Situations hebben vaak 200 HP of geen AI-bot skeleton
            if (info.isBot && info.health >= 175 && info.health <= 250) {
                return true;
            }

            return false;
        }


        bool TryExtractValidatedSkeleton(uintptr_t skelPtr, const Vec3& groundPos, GameEntityInfo& outInfo) {
            if (!skelPtr) return false;

            static uint8_t skelBuf[0x1100];
            if (!SafeReadBytes(skelPtr, skelBuf, sizeof(skelBuf))) return false;

            auto readBone = [&](size_t off, Vec3& out) -> bool {
                if (off + sizeof(Vec3) > sizeof(skelBuf)) return false;
                std::memcpy(&out, skelBuf + off, sizeof(Vec3));
                return IsValidPos(out);
                };

            struct BoneLayout {
                size_t head;
                size_t neck;
                size_t chest;
                size_t spine;
                size_t pelvis;
                size_t feet;
            };

            constexpr BoneLayout layouts[] = {
                { 0xF40, 0xFC0, 0xF80, 0xF60, 0xFA0, 0xFD0 },
                { 0x660, 0x6B0, 0x690, 0x680, 0x6D0, 0x700 },
                { 0x660, 0x6B0, 0x690, 0x680, 0x6D0, 0x6C0 },
                { 0x670, 0x680, 0x690, 0x6B0, 0x6D0, 0x700 },
                { 0x6A0, 0x6B0, 0x6C0, 0x6D0, 0x6E0, 0x700 }
            };

            for (const auto& L : layouts) {
                Vec3 bHead{}, bFeet{};
                if (!readBone(L.head, bHead) || !readBone(L.feet, bFeet)) continue;

                float heightZ = bHead.z - bFeet.z;
                float horizSpan = std::hypot(bHead.x - bFeet.x, bHead.y - bFeet.y);

                if (heightZ < 0.35f || heightZ > 2.15f || horizSpan > 1.35f) continue;

                if (IsValidPos(groundPos)) {
                    float distToRoot = std::hypot(bFeet.x - groundPos.x, bFeet.y - groundPos.y);
                    if (distToRoot > 1.35f || std::fabs(bFeet.z - groundPos.z) > 1.50f) continue;
                }

                Vec3 bNeck{}, bChest{}, bSpine{}, bPelvis{};
                if (!readBone(L.neck, bNeck) || bNeck.DistanceTo(bHead) > 0.65f)    bNeck = Vec3::Lerp(bFeet, bHead, 0.86f);
                if (!readBone(L.chest, bChest) || bChest.DistanceTo(bHead) > 1.10f)   bChest = Vec3::Lerp(bFeet, bHead, 0.72f);
                if (!readBone(L.spine, bSpine) || bSpine.DistanceTo(bFeet) > 1.35f)   bSpine = Vec3::Lerp(bFeet, bHead, 0.56f);
                if (!readBone(L.pelvis, bPelvis) || bPelvis.DistanceTo(bFeet) > 1.15f)  bPelvis = Vec3::Lerp(bFeet, bHead, 0.44f);

                outInfo.headPos = bHead;
                outInfo.neckPos = bNeck;
                outInfo.chestPos = bChest;
                outInfo.pelvisPos = bPelvis;
                outInfo.feetPos = bFeet;

                Vec3 lShoulder = bChest + Vec3{ -0.18f, 0.0f, -0.04f };
                Vec3 rShoulder = bChest + Vec3{ 0.18f, 0.0f, -0.04f };
                Vec3 lHip = bPelvis + Vec3{ -0.11f, 0.0f, 0.0f };
                Vec3 rHip = bPelvis + Vec3{ 0.11f, 0.0f, 0.0f };
                Vec3 lFoot = bFeet + Vec3{ -0.11f, 0.0f, 0.0f };
                Vec3 rFoot = bFeet + Vec3{ 0.11f, 0.0f, 0.0f };

                outInfo.skeletonSegments = {
                    { bHead, bNeck },
                    { bNeck, bChest },
                    { bChest, bSpine },
                    { bSpine, bPelvis },
                    { bChest, lShoulder },
                    { bChest, rShoulder },
                    { bPelvis, lHip },
                    { bPelvis, rHip },
                    { lHip, lFoot },
                    { rHip, rFoot }
                };
                return true;
            }
            return false;
        }

        bool ResolveValidatedSkeleton(uintptr_t entity, uintptr_t pawn, const Vec3& groundPos, GameEntityInfo& outInfo) {
            uintptr_t candidates[5]{};
            int count = 0;

            auto addCand = [&](uintptr_t ptr) {
                if (!ptr) return;
                for (int i = 0; i < count; ++i) {
                    if (candidates[i] == ptr) return;
                }
                if (count < 5) candidates[count++] = ptr;
                };

            if (pawn) {
                uintptr_t mc = SafeReadPtr(pawn + 0xD8);
                if (mc) {
                    addCand(SafeReadPtr(mc + 0xD0));
                    addCand(SafeReadPtr(mc + 0x108));
                }
                uintptr_t p20 = SafeReadPtr(pawn + 0x20);
                if (p20) {
                    uintptr_t mc2 = SafeReadPtr(p20 + 0xD8);
                    if (mc2) addCand(SafeReadPtr(mc2 + 0xD0));
                    addCand(p20);
                }
            }
            if (entity) {
                addCand(SafeReadPtr(entity + 0x20));
            }

            for (int i = 0; i < count; ++i) {
                if (TryExtractValidatedSkeleton(candidates[i], groundPos, outInfo)) {
                    return true;
                }
            }
            return false;
        }

        void BuildFallbackBodyAnd3DBox(GameEntityInfo& info, const Vec3& rootPos) {
            if (!info.hasRealSkeleton) {
                info.feetPos = rootPos;
                info.pelvisPos = rootPos + Vec3{ 0.0f, 0.0f, 0.88f };
                info.chestPos = rootPos + Vec3{ 0.0f, 0.0f, 1.24f };
                info.neckPos = rootPos + Vec3{ 0.0f, 0.0f, 1.42f };
                info.headPos = rootPos + Vec3{ 0.0f, 0.0f, 1.56f };

                Vec3 lShoulder = info.chestPos + Vec3{ -0.18f, 0.0f, -0.04f };
                Vec3 rShoulder = info.chestPos + Vec3{ 0.18f, 0.0f, -0.04f };
                Vec3 lHip = info.pelvisPos + Vec3{ -0.11f, 0.0f, 0.0f };
                Vec3 rHip = info.pelvisPos + Vec3{ 0.11f, 0.0f, 0.0f };
                Vec3 lFoot = info.feetPos + Vec3{ -0.11f, 0.0f, 0.0f };
                Vec3 rFoot = info.feetPos + Vec3{ 0.11f, 0.0f, 0.0f };

                info.skeletonSegments = {
                    { info.headPos, info.neckPos },
                    { info.neckPos, info.chestPos },
                    { info.chestPos, info.pelvisPos },
                    { info.chestPos, lShoulder },
                    { info.chestPos, rShoulder },
                    { info.pelvisPos, lHip },
                    { info.pelvisPos, rHip },
                    { lHip, lFoot },
                    { rHip, rFoot }
                };
            }

            info.headTopPos = info.headPos + Vec3{ 0.0f, 0.0f, 0.16f };

            constexpr float halfW = 0.34f;
            float zMin = info.feetPos.z;
            float zMax = info.headTopPos.z;
            float cx = info.pelvisPos.x;
            float cy = info.pelvisPos.y;

            info.box3DCorners[0] = { cx - halfW, cy - halfW, zMin };
            info.box3DCorners[1] = { cx + halfW, cy - halfW, zMin };
            info.box3DCorners[2] = { cx + halfW, cy + halfW, zMin };
            info.box3DCorners[3] = { cx - halfW, cy + halfW, zMin };
            info.box3DCorners[4] = { cx - halfW, cy - halfW, zMax };
            info.box3DCorners[5] = { cx + halfW, cy - halfW, zMax };
            info.box3DCorners[6] = { cx + halfW, cy + halfW, zMax };
            info.box3DCorners[7] = { cx - halfW, cy + halfW, zMax };
        }

        // ---------- Combat (Aimbot / Triggerbot / Silent Aim) ----------
        Vec3 SelectAimBone(const GameEntityInfo& ent, int boneMode) {
            switch (boneMode) {
            case 1: return ent.neckPos;
            case 2: return ent.chestPos;
            default: return ent.headPos;
            }
        }

        bool PassesAimbotFilter(const GameEntityInfo& ent) {
            // Vervang in PassesAimbotFilter (en zelfde patroon in Triggerbot & Silent Aim):
            if (ent.health <= 0) return false;
            if (g_Settings.aimbot.ignoreHostage && ent.isHostage) return false;
            if (g_Settings.aimbot.teamSelection == 0 && ent.isFriendly) return false;  // Enemies Only
            if (g_Settings.aimbot.teamSelection == 1 && !ent.isFriendly) return false; // Friendlies Only
            if (g_Settings.aimbot.visibilityCheck && !ent.isVisible) return false;
            return true;
        }

        void RunAimbot(const CameraViewData& cam, const std::vector<GameEntityInfo>& entities, float screenW, float screenH) {
            if (!g_Settings.aimbot.enabled || !g_Settings.aimbot.aimKey.IsActive() || !cam.valid) {
                g_AccumX = 0.0;
                g_AccumY = 0.0;
                g_LockedAimTarget = 0;
                return;
            }

            Vec2 center{ screenW * 0.5f, screenH * 0.5f };
            float fovRadiusPx = (g_Settings.aimbot.fov / 90.0f) * (screenH * 0.5f);

            float bestScore = 1e9f;
            Vec2 bestScreen{};
            uintptr_t bestEntity = 0;
            bool foundTarget = false;

            // 1. Probeer vast te blijven houden op het huidige vergrendelde doelwit
            if (g_LockedAimTarget != 0) {
                for (const auto& ent : entities) {
                    if (ent.entityAddress != g_LockedAimTarget) continue;
                    if (!PassesAimbotFilter(ent)) break;
                    if (cam.translation.DistanceTo(ent.headPos) > g_Settings.aimbot.maxTargetDistance) break;

                    Vec3 aimWorld = SelectAimBone(ent, g_Settings.aimbot.aimBone);
                    Vec2 sp{};
                    if (EspRenderer::WorldToScreen(aimWorld, cam, screenW, screenH, sp)) {
                        float crossDist = std::hypot(sp.x - center.x, sp.y - center.y);
                        if (crossDist <= fovRadiusPx * 1.4f) {
                            bestScreen = sp;
                            bestEntity = ent.entityAddress;
                            foundTarget = true;
                        }
                    }
                    break;
                }
            }

            // 2. Zoek nieuw doelwit binnen de FOV-cirkel als er nog geen lock is
            if (!foundTarget) {
                g_LockedAimTarget = 0;
                for (const auto& ent : entities) {
                    if (!PassesAimbotFilter(ent)) continue;

                    float dist3D = cam.translation.DistanceTo(ent.headPos);
                    if (dist3D > g_Settings.aimbot.maxTargetDistance) continue;

                    Vec3 aimWorld = SelectAimBone(ent, g_Settings.aimbot.aimBone);
                    Vec2 sp{};
                    if (!EspRenderer::WorldToScreen(aimWorld, cam, screenW, screenH, sp)) continue;

                    float crossDist = std::hypot(sp.x - center.x, sp.y - center.y);
                    if (crossDist > fovRadiusPx) continue;

                    float score = crossDist;
                    if (g_Settings.aimbot.targetPriority == 1) score = dist3D;
                    else if (g_Settings.aimbot.targetPriority == 2) score = static_cast<float>(ent.health);

                    if (score < bestScore) {
                        bestScore = score;
                        bestScreen = sp;
                        bestEntity = ent.entityAddress;
                        foundTarget = true;
                    }
                }
            }

            if (!foundTarget) {
                g_AccumX = 0.0;
                g_AccumY = 0.0;
                g_LockedAimTarget = 0;
                return;
            }

            g_LockedAimTarget = bestEntity;

            double deltaPxX = static_cast<double>(bestScreen.x - center.x);
            double deltaPxY = static_cast<double>(bestScreen.y - center.y);

            double dx = 0.0;
            double dy = 0.0;

            if (g_Settings.aimbot.smoothness <= 0.05f) {
                g_AccumX = 0.0;
                g_AccumY = 0.0;
                dx = deltaPxX * static_cast<double>(g_Settings.aimbot.horizontalSensitivity);
                dy = deltaPxY * static_cast<double>(g_Settings.aimbot.verticalSensitivity);
            }
            else {
                float smooth = std::max(1.0f, g_Settings.aimbot.smoothness);
                dx = (deltaPxX / smooth) * static_cast<double>(g_Settings.aimbot.horizontalSensitivity);
                dy = (deltaPxY / smooth) * static_cast<double>(g_Settings.aimbot.verticalSensitivity);
            }

            if (g_Settings.aimbot.recoilCompensation) {
                dy += static_cast<double>(g_Settings.aimbot.recoilStrengthY) * 0.45;
                dx += static_cast<double>(g_Settings.aimbot.recoilStrengthX) * 0.25;
            }

            g_AccumX += dx;
            g_AccumY += dy;

            LONG moveX = static_cast<LONG>(std::llround(g_AccumX));
            LONG moveY = static_cast<LONG>(std::llround(g_AccumY));
            g_AccumX -= static_cast<double>(moveX);
            g_AccumY -= static_cast<double>(moveY);

            if (moveX != 0 || moveY != 0) {
                INPUT in{};
                in.type = INPUT_MOUSE;
                in.mi.dx = moveX;
                in.mi.dy = moveY;
                in.mi.dwFlags = MOUSEEVENTF_MOVE;
                SendInput(1, &in, sizeof(INPUT));
            }
        }

        void RunTriggerbot(const CameraViewData& cam, const std::vector<GameEntityInfo>& entities, float screenW, float screenH) {
            if (!g_Settings.triggerbot.enabled || !g_Settings.triggerbot.activationKey.IsActive() || !cam.valid) {
                g_LastTriggerTarget = 0;
                return;
            }

            Vec2 center{ screenW * 0.5f, screenH * 0.5f };
            uintptr_t hitEntity = 0;

            for (const auto& ent : entities) {
                if (ent.health <= 0) continue;
                if (g_Settings.triggerbot.ignoreHostage && ent.isHostage) continue;
                if (g_Settings.triggerbot.ignoreTeammates && ent.isFriendly) continue;
                if (g_Settings.triggerbot.teamFilter == 0 && ent.isFriendly) continue;
                if (g_Settings.triggerbot.teamFilter == 1 && !ent.isFriendly) continue;
                if (g_Settings.triggerbot.visibilityFilter && !ent.isVisible) continue;

                float dist3D = cam.translation.DistanceTo(ent.headPos);
                if (dist3D > g_Settings.triggerbot.maxDistance) continue;

                Vec2 top2D{}, bot2D{};
                if (!EspRenderer::WorldToScreen(ent.headTopPos, cam, screenW, screenH, top2D) ||
                    !EspRenderer::WorldToScreen(ent.feetPos, cam, screenW, screenH, bot2D)) {
                    continue;
                }

                float boxH = std::max(6.0f, bot2D.y - top2D.y);
                float halfW = boxH * 0.24f;
                float cx = (top2D.x + bot2D.x) * 0.5f;

                if (center.x >= cx - halfW && center.x <= cx + halfW &&
                    center.y >= top2D.y && center.y <= bot2D.y) {
                    hitEntity = ent.entityAddress;
                    break;
                }
            }

            if (!hitEntity) {
                g_LastTriggerTarget = 0;
                return;
            }

            ULONGLONG now = GetTickCount64();
            if (hitEntity != g_LastTriggerTarget) {
                g_LastTriggerTarget = hitEntity;
                g_TargetAcquiredMs = now;
                return;
            }

            if (now - g_TargetAcquiredMs < static_cast<ULONGLONG>(g_Settings.triggerbot.reactionDelayMs)) {
                return;
            }

            if (now - g_LastTriggerShotMs < 95) return;
            g_LastTriggerShotMs = now;

            INPUT inputs[2]{};
            inputs[0].type = INPUT_MOUSE;
            inputs[0].mi.dwFlags = MOUSEEVENTF_LEFTDOWN;
            inputs[1].type = INPUT_MOUSE;
            inputs[1].mi.dwFlags = MOUSEEVENTF_LEFTUP;
            SendInput(2, inputs, sizeof(INPUT));
        }

        void RunSilentAimAndAntiAim(const CameraViewData& cam, const std::vector<GameEntityInfo>& entities, float screenW, float screenH) {
            if (!g_CachedLocalPawn || Offsets::ViewAngles == 0) return;

            if (g_Settings.silentAim.spinbotEnabled) {
                float dt = 1.0f / std::max(30.0f, 144.0f);
                g_SpinYaw += g_Settings.silentAim.spinSpeed * dt;
                if (g_SpinYaw > 180.0f) g_SpinYaw -= 360.0f;
                float yaw = g_SpinYaw;
                if (g_Settings.silentAim.jitterYaw) {
                    yaw += ((GetTickCount64() / 30) % 2 == 0) ? 45.0f : -45.0f;
                }
                SafeWrite(g_CachedLocalPawn + Offsets::ViewAngles, g_Settings.silentAim.pitchAngle);
                SafeWrite(g_CachedLocalPawn + Offsets::ViewAngles + 4, yaw);
            }

            if (!g_Settings.silentAim.enabled || !g_Settings.silentAim.activationKey.IsActive() || !cam.valid) return;
            if ((GetAsyncKeyState(VK_LBUTTON) & 0x8000) == 0 && !g_Settings.silentAim.autoFire) return;

            Vec2 center{ screenW * 0.5f, screenH * 0.5f };
            float fovRadiusPx = (g_Settings.silentAim.fov / 90.0f) * (screenH * 0.5f);

            float bestDist = 1e9f;
            Vec3 bestPos{};
            bool found = false;

            for (const auto& ent : entities) {
                if (ent.health <= 0) continue;
                if (g_Settings.silentAim.ignoreHostage && ent.isHostage) continue;
                if (g_Settings.silentAim.ignoreTeammates && ent.isFriendly) continue;
                if (g_Settings.silentAim.teamFilter == 0 && ent.isFriendly) continue;
                if (g_Settings.silentAim.teamFilter == 1 && !ent.isFriendly) continue;
                if (g_Settings.silentAim.visibilityFilter && !ent.isVisible) continue;
                if (cam.translation.DistanceTo(ent.headPos) > g_Settings.silentAim.maxDistance) continue;

                Vec3 target = SelectAimBone(ent, g_Settings.silentAim.boneSelection);
                Vec2 sp{};
                if (!EspRenderer::WorldToScreen(target, cam, screenW, screenH, sp)) continue;

                float d = std::hypot(sp.x - center.x, sp.y - center.y);
                if (d <= fovRadiusPx && d < bestDist) {
                    bestDist = d;
                    bestPos = target;
                    found = true;
                }
            }

            if (found) {
                Vec3 delta = bestPos - cam.translation;
                float horiz = std::hypot(delta.x, delta.y);
                if (horiz > 0.001f) {
                    constexpr float kRadToDeg = 180.0f / 3.14159265358979323846f;
                    float pitch = std::atan2(delta.z, horiz) * kRadToDeg;
                    float yaw = std::atan2(delta.y, delta.x) * kRadToDeg;
                    SafeWrite(g_CachedLocalPawn + Offsets::ViewAngles, pitch);
                    SafeWrite(g_CachedLocalPawn + Offsets::ViewAngles + 4, yaw);
                }
            }
        }
    } // namespace

    void Initialize() {
        if (!g_SignaturesScanned) {
            g_SignaturesScanned = true;
            Offsets::ScanAllSignatures(false);
        }
    }

    void Tick(float screenW, float screenH) {
        Initialize();
        UpdateGlow();
        UpdateFov();

        CameraViewData cam = ReadLiveRenderCamera(screenW, screenH);
        RefreshLocalPlayer(cam.valid ? &cam.translation : nullptr);

        auto entities = GetEntities();
        RunAimbot(cam, entities, screenW, screenH);
        RunTriggerbot(cam, entities, screenW, screenH);
        RunSilentAimAndAntiAim(cam, entities, screenW, screenH);
    }

    CameraViewData ReadLiveRenderCamera(float screenW, float screenH) {
        CameraViewData out{};
        float aspect = (screenH > 1.0f) ? (screenW / screenH) : 1.7778f;

        auto validateCandidate = [&](uintptr_t obj, uintptr_t off, bool isMgr, const std::string& label) -> bool {
            if (!obj) return false;
            Vec3 r{}, u{}, f{}, t{};
            if (!SafeRead(obj + off + 0x00, r) ||
                !SafeRead(obj + off + 0x10, u) ||
                !SafeRead(obj + off + 0x20, f) ||
                !SafeRead(obj + off + 0x30, t)) {
                return false;
            }
            if (!IsOrthonormalCamera(r, u, f, t)) return false;

            out.valid = true;
            out.invertForward = (r.Cross(u).Dot(f) > 0.0f);
            out.right = r;
            out.up = u;
            out.forward = f;
            out.translation = t;

            float fx = 0.0f, fy = 0.0f;
            bool hasLiveFov = false;

            const uintptr_t fovPairs[3][2] = {
                { 0x370, 0x384 },
                { off + Offsets::CamFovXOffset, off + Offsets::CamFovYOffset },
                { (off >= 0x10 ? off - 0x10 : 0), (off >= 0x0C ? off - 0x0C : 0) }
            };
            for (const auto& pair : fovPairs) {
                if (pair[0] == 0 || pair[1] == 0) continue;
                float rx = 0.0f, ry = 0.0f;
                if (SafeRead(obj + pair[0], rx) && SafeRead(obj + pair[1], ry) &&
                    TryInterpretFovPair(rx, ry, fx, fy)) {
                    hasLiveFov = true;
                    break;
                }
            }

            if (!hasLiveFov) {
                auto stableFov = GetStableFovTangents(aspect);
                fx = stableFov.first;
                fy = stableFov.second;
            }

            out.fovX = fx;
            out.fovY = fy;

            g_CachedCamObj = obj;
            g_CachedCamOff = off;
            g_CachedCamIsManager = isMgr;
            char fullLabel[128];
            snprintf(fullLabel, sizeof(fullLabel), "%s+0x%llX | FOV[%s]",
                label.c_str(), static_cast<unsigned long long>(off), hasLiveFov ? "Live" : "FB");
            g_CachedCamLabel = fullLabel;
            g_Diag.cameraValid = true;
            g_Diag.cameraSource = g_CachedCamLabel;
            return true;
            };

        ULONGLONG now = GetTickCount64();

        if (g_CachedCamObj != 0 && (g_CachedCamIsManager || (now - g_LastCamScanMs < 150))) {
            std::string baseLbl = g_CachedCamLabel.substr(0, g_CachedCamLabel.find("+0x"));
            if (validateCandidate(g_CachedCamObj, g_CachedCamOff, g_CachedCamIsManager, baseLbl)) {
                return out;
            }
        }

        if (now - g_LastCamScanMs < 150 && g_CachedCamObj == 0) {
            g_Diag.cameraValid = false;
            g_Diag.cameraSource = "Zoeken naar camera...";
            return out;
        }
        g_LastCamScanMs = now;
        g_CachedCamObj = 0;

        auto scanCamStruct = [&](uintptr_t structPtr, bool isMgr, const std::string& label) -> bool {
            if (!structPtr) return false;
            const uintptr_t priorityOffs[] = { 0x7C0, 0x1C0, 0x1D0, 0x200, 0xD0, 0x1A0, 0x210, 0x140, 0x180, 0x130 };
            for (uintptr_t off : priorityOffs) {
                if (validateCandidate(structPtr, off, isMgr, label)) return true;
            }
            for (uintptr_t off = 0x80; off <= 0x880; off += 0x10) {
                if (validateCandidate(structPtr, off, isMgr, label)) return true;
            }
            return false;
            };

        const uintptr_t cmRvas[3] = { Offsets::CameraManager, 0x5212488, 0x51B8960 };
        for (uintptr_t rva : cmRvas) {
            uintptr_t cm = Root(rva);
            if (!cm) continue;

            uintptr_t p40 = SafeReadPtr(cm + 0x40);
            uintptr_t p40_0 = p40 ? SafeReadPtr(p40 + 0x0) : 0;
            if (scanCamStruct(p40_0, true, "CamMgr->0x40->0x0")) return out;

            uintptr_t p0 = SafeReadPtr(cm + 0x0);
            uintptr_t p0_40 = p0 ? SafeReadPtr(p0 + 0x40) : 0;
            uintptr_t p0_40_0 = p0_40 ? SafeReadPtr(p0_40 + 0x0) : 0;
            if (scanCamStruct(p0_40_0, true, "CamMgr->0x0->0x40->0x0")) return out;

            if (scanCamStruct(p40, true, "CamMgr->0x40")) return out;
        }

        const uintptr_t profRvas[3] = { Offsets::GameProfile, 0x5212338, 0x51B87B0 };
        for (uintptr_t rva : profRvas) {
            uintptr_t gp = Root(rva);
            if (!gp) continue;
            uintptr_t p1 = SafeReadPtr(gp + 0x78);
            uintptr_t p2 = p1 ? SafeReadPtr(p1 + 0x0) : 0;
            uintptr_t camObj = p2 ? SafeReadPtr(p2 + 0x130) : 0;
            if (scanCamStruct(camObj, false, "Profile->0x130")) return out;
        }

        g_Diag.cameraValid = false;
        g_Diag.cameraSource = "Wachten op match-camera...";
        return out;
    }

    std::vector<GameEntityInfo> GetEntities() {
        std::vector<GameEntityInfo> result;

        uintptr_t gameMgr = Root(Offsets::GameManager);
        if (!gameMgr) gameMgr = Root(0x51CB748);
        if (!gameMgr) {
            g_Diag.entityCount = 0;
            g_Diag.skeletonCount = 0;
            return result;
        }

        uintptr_t listPtr = SafeReadPtr(gameMgr + Offsets::EntityList);
        uint32_t rawCount = 0;
        SafeRead(gameMgr + Offsets::EntityCount, rawCount);

        int count = static_cast<int>(rawCount & 0xFFFF);
        if (!listPtr || count <= 0 || count > 128) {
            g_Diag.entityCount = 0;
            g_Diag.skeletonCount = 0;
            return result;
        }

        int localTeam = (g_CachedLocalEnt != 0) ? ReadEntityTeam(g_CachedLocalEnt) : -1;
        std::unordered_set<uintptr_t> seenEntities;
        int skelCount = 0;

        for (int i = 0; i < count; ++i) {
            uintptr_t e = SafeReadPtr(listPtr + static_cast<size_t>(i) * sizeof(uintptr_t));
            if (!e || seenEntities.count(e)) continue;
            seenEntities.insert(e);

            if (e == g_CachedLocalEnt) continue;

            uintptr_t p1 = ResolvePawnFromEntity(e);
            uintptr_t obj = Offsets::EntityObject ? SafeReadPtr(e + Offsets::EntityObject) : 0;
            uintptr_t pawn = p1 ? p1 : (obj ? obj : e);
            if (g_CachedLocalPawn != 0 && pawn == g_CachedLocalPawn) continue;

            bool isBot = (p1 == 0 && obj == 0);

            int hp = ReadEntityHealth(e, pawn);
            if (hp <= 0) continue;

            Vec3 groundPos = ResolveEntityGroundPos(e, pawn);

            GameEntityInfo info{};
            info.entityAddress = e;
            info.pawnAddress = pawn;
            info.health = hp;
            info.isBot = isBot;
            info.teamId = ReadEntityTeam(e);

            info.name = ReadEntityName(e, i, isBot);
            info.operatorName = isBot ? "AI / Terrorist" : "Player";
            info.isHostage = DetectHostageEntity(info, localTeam);
            if (info.isHostage) {
                info.operatorName = "Hostage";
            }

            if (info.isHostage || isBot) {
                info.isFriendly = false;
            }
            else if (localTeam != -1 && info.teamId != -1) {
                info.isFriendly = (info.teamId == localTeam);
            }
            else {
                info.isFriendly = false;
            }

            info.isVisible = CheckPawnVisible(e, pawn);

            info.hasRealSkeleton = ResolveValidatedSkeleton(e, pawn, groundPos, info);
            if (!info.hasRealSkeleton && !IsValidPos(groundPos)) {
                continue;
            }

            if (info.hasRealSkeleton) {
                skelCount++;
            }

            BuildFallbackBodyAnd3DBox(info, groundPos);
            result.push_back(std::move(info));
        }

        g_Diag.entityCount = static_cast<int>(result.size());
        g_Diag.skeletonCount = skelCount;
        return result;
    }

    std::vector<GameGadgetInfo> GetGadgets() {
        std::vector<GameGadgetInfo> gadgets;

        uintptr_t gm = Root(Offsets::GadgetManager);
        if (!gm) gm = Root(0x5E98408);
        if (!gm) {
            g_Diag.gadgetCount = 0;
            return gadgets;
        }

        uintptr_t listPtr = SafeReadPtr(gm + Offsets::GadgetList);
        uint32_t rawCount = 0;
        SafeRead(gm + Offsets::GadgetCount, rawCount);
        int count = static_cast<int>(rawCount & 0xFFFF);

        if (!listPtr || count <= 0 || count > 256) {
            g_Diag.gadgetCount = 0;
            return gadgets;
        }

        int localTeam = (g_CachedLocalEnt != 0) ? ReadEntityTeam(g_CachedLocalEnt) : -1;

        for (int i = 0; i < count; ++i) {
            uintptr_t gObj = SafeReadPtr(listPtr + static_cast<size_t>(i) * sizeof(uintptr_t));
            if (!gObj) continue;

            Vec3 pos{};
            uintptr_t trans = SafeReadPtr(gObj + Offsets::GadgetTransform);
            if (!trans || !SafeRead(trans + Offsets::GadgetWorldPos, pos) || !IsValidPos(pos)) {
                if (!SafeRead(gObj + Offsets::GadgetWorldPos, pos) || !IsValidPos(pos)) continue;
            }

            uint32_t typeHash = 0;
            SafeRead(gObj + Offsets::GadgetTypeHash, typeHash);
            float fuse = 0.0f;
            SafeRead(gObj + Offsets::GadgetFuse, fuse);
            int teamId = -1;
            SafeRead(gObj + Offsets::GadgetTeamId, teamId);

            GameGadgetInfo info{};
            info.address = gObj;
            info.worldPos = pos;
            info.remainingFuse = (fuse > 0.0f && fuse < 30.0f) ? fuse : 0.0f;
            info.isEnemy = (localTeam == -1 || teamId == -1) ? true : (teamId != localTeam);

            uint32_t bucket = typeHash % 5;
            if (bucket == 0) {
                info.type = UtilityType::Explosive;
                info.label = "C4 / Breaching";
                if (!g_Settings.utilityEsp.explosiveGadgetIndicators && !g_Settings.utilityEsp.debugGadgetScan) continue;
            }
            else if (bucket == 1) {
                info.type = UtilityType::Grenade;
                info.label = "Frag / Projectile";
                if (!g_Settings.utilityEsp.grenadeIndicators && !g_Settings.utilityEsp.debugGadgetScan) continue;
            }
            else if (bucket == 2) {
                info.type = UtilityType::Smoke;
                info.label = "Smoke";
                if (!g_Settings.utilityEsp.smokeIndicators && !g_Settings.utilityEsp.debugGadgetScan) continue;
            }
            else if (bucket == 3) {
                info.type = UtilityType::Flashbang;
                info.label = "Flash / Stun";
                if (!g_Settings.utilityEsp.flashbangIndicators && !g_Settings.utilityEsp.debugGadgetScan) continue;
            }
            else {
                info.type = UtilityType::Deployable;
                info.label = "Gadget / Drone";
                if (!g_Settings.utilityEsp.deployableGadgetIndicators && !g_Settings.utilityEsp.debugGadgetScan) continue;
            }

            gadgets.push_back(std::move(info));
        }

        g_Diag.gadgetCount = static_cast<int>(gadgets.size());
        return gadgets;
    }

    InternalDiagnostics GetDiagnostics() {
        return g_Diag;
    }

    // Vervang in internal_features.cpp:
// 1. Verwijder layout { 0x6A0, ... } als head-kandidaat (0x6A0 is weaponGrip!).
// 2. Lees na het vinden van head/neck/chest/spine/pelvis/feet ook eyeFront (0x670) & weaponGrip (0x6A0).

    static void BuildArticulatedLimbs(
        GameEntityInfo& outInfo,
        const Vec3& spine,
        bool hasEyeFront, const Vec3& eyeFront,
        bool hasWeaponGrip, const Vec3& weaponGrip,
        const CameraViewData* camHint)
    {
        Vec3 head = outInfo.headPos;
        Vec3 neck = outInfo.neckPos;
        Vec3 chest = outInfo.chestPos;
        Vec3 pelvis = outInfo.pelvisPos;
        Vec3 feet = outInfo.feetPos;

        Vec3 bodyForward{ 0.0f, 0.0f, 0.0f };
        bool hasValidForward = false;
        bool hasValidWeaponHold = false;

        if (hasWeaponGrip) {
            float gripDist = weaponGrip.DistanceTo(chest);
            if (gripDist >= 0.08f && gripDist <= 0.85f) {
                hasValidWeaponHold = true;
            }
            Vec3 fwdHoriz{ weaponGrip.x - chest.x, weaponGrip.y - chest.y, 0.0f };
            if (fwdHoriz.LengthSq() > 0.002f) {
                bodyForward = fwdHoriz.Normalized();
                hasValidForward = true;
            }
        }

        if (!hasValidForward && hasEyeFront) {
            Vec3 eyeHoriz{ eyeFront.x - head.x, eyeFront.y - head.y, 0.0f };
            if (eyeHoriz.LengthSq() > 0.001f) {
                bodyForward = eyeHoriz.Normalized();
                hasValidForward = true;
            }
        }

        Vec3 bodyRight{ 1.0f, 0.0f, 0.0f };
        if (hasValidForward) {
            bodyRight = { bodyForward.y, -bodyForward.x, 0.0f };
        }
        else {
            if (camHint && camHint->valid) {
                Vec3 cr{ camHint->right.x, camHint->right.y, 0.0f };
                if (cr.LengthSq() > 0.0001f) bodyRight = cr.Normalized();
            }
            bodyForward = { -bodyRight.y, bodyRight.x, 0.0f };
        }

        float standHeight = head.z - feet.z;
        float pelvisHeight = pelvis.z - feet.z;
        float heightRatio = std::clamp(standHeight / 1.52f, 0.45f, 1.15f);

        // Schouders, ellebogen & handen
        Vec3 lSh = chest - bodyRight * 0.18f;
        Vec3 rSh = chest + bodyRight * 0.18f;
        Vec3 lEl{}, rEl{}, lHa{}, rHa{};

        if (hasValidWeaponHold) {
            lHa = weaponGrip + bodyForward * 0.09f;
            rHa = weaponGrip - bodyForward * 0.06f;
            lEl = Vec3::Lerp(lSh, lHa, 0.52f) - bodyRight * 0.07f - Vec3{ 0.0f, 0.0f, 0.12f * heightRatio };
            rEl = Vec3::Lerp(rSh, rHa, 0.52f) + bodyRight * 0.07f - Vec3{ 0.0f, 0.0f, 0.12f * heightRatio };
        }
        else {
            lEl = lSh - bodyRight * 0.05f - Vec3{ 0.0f, 0.0f, 0.24f * heightRatio };
            rEl = rSh + bodyRight * 0.05f - Vec3{ 0.0f, 0.0f, 0.24f * heightRatio };
            lHa = lEl + bodyForward * 0.16f - Vec3{ 0.0f, 0.0f, 0.10f * heightRatio };
            rHa = rEl + bodyForward * 0.16f - Vec3{ 0.0f, 0.0f, 0.10f * heightRatio };
        }

        // Heupen, knieën & voeten (met prone- en crouch-houding)
        Vec3 lHip{}, rHip{}, lKn{}, rKn{}, lFt{}, rFt{};
        if (standHeight < 0.68f) {
            // Prone (liggend)
            lHip = pelvis - bodyRight * 0.12f;
            rHip = pelvis + bodyRight * 0.12f;
            lKn = lHip - bodyForward * 0.42f;
            rKn = rHip - bodyForward * 0.42f;
            lFt = lKn - bodyForward * 0.42f;
            rFt = rKn - bodyForward * 0.42f;
        }
        else {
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

        outInfo.skeletonSegments = {
            { head, neck },   { neck, chest },  { chest, spine }, { spine, pelvis },
            { chest, lSh },   { lSh, lEl },     { lEl, lHa },
            { chest, rSh },   { rSh, rEl },     { rEl, rHa },
            { pelvis, lHip }, { lHip, lKn },    { lKn, lFt },
            { pelvis, rHip }, { rHip, rKn },    { rKn, rFt }
        };
        static void BuildArticulatedLimbs(
            GameEntityInfo & outInfo,
            const Vec3 & spine,
            bool hasEyeFront, const Vec3 & eyeFront,
            bool hasWeaponGrip, const Vec3 & weaponGrip,
            const CameraViewData * camHint)
        {
            Vec3 head = outInfo.headPos;
            Vec3 neck = outInfo.neckPos;
            Vec3 chest = outInfo.chestPos;
            Vec3 pelvis = outInfo.pelvisPos;
            Vec3 feet = outInfo.feetPos;

            Vec3 bodyForward{ 0.0f, 0.0f, 0.0f };
            bool hasValidForward = false;
            bool hasValidWeaponHold = false;

            if (hasWeaponGrip) {
                float gripDist = weaponGrip.DistanceTo(chest);
                if (gripDist >= 0.08f && gripDist <= 0.85f) {
                    hasValidWeaponHold = true;
                    Vec3 fwdHoriz{ weaponGrip.x - chest.x, weaponGrip.y - chest.y, 0.0f };
                    if (fwdHoriz.LengthSq() > 0.002f) {
                        bodyForward = fwdHoriz.Normalized();
                        hasValidForward = true;
                    }
                }
            }
            if (!hasValidForward && hasEyeFront) {
                Vec3 eyeHoriz{ eyeFront.x - head.x, eyeFront.y - head.y, 0.0f };
                if (eyeHoriz.LengthSq() > 0.001f) {
                    bodyForward = eyeHoriz.Normalized();
                    hasValidForward = true;
                }
            }

            Vec3 bodyRight{ 1.0f, 0.0f, 0.0f };
            if (hasValidForward) {
                bodyRight = { bodyForward.y, -bodyForward.x, 0.0f }; // Exact: F x (0,0,1)
            }
            else if (camHint && camHint->valid) {
                Vec3 cr{ camHint->right.x, camHint->right.y, 0.0f };
                if (cr.LengthSq() > 0.0001f) {
                    bodyRight = cr.Normalized();
                    bodyForward = { -bodyRight.y, bodyRight.x, 0.0f };
                }
            }

            float standHeight = head.z - feet.z;
            float pelvisHeight = pelvis.z - feet.z;
            float heightRatio = std::clamp(standHeight / 1.52f, 0.45f, 1.15f);

            Vec3 lSh = chest - bodyRight * 0.18f;
            Vec3 rSh = chest + bodyRight * 0.18f;
            Vec3 lEl{}, rEl{}, lHa{}, rHa{};

            if (hasValidWeaponHold) {
                lHa = weaponGrip + bodyForward * 0.09f;
                rHa = weaponGrip - bodyForward * 0.06f;
                lEl = Vec3::Lerp(lSh, lHa, 0.52f) - bodyRight * 0.07f - Vec3{ 0.0f, 0.0f, 0.12f * heightRatio };
                rEl = Vec3::Lerp(rSh, rHa, 0.52f) + bodyRight * 0.07f - Vec3{ 0.0f, 0.0f, 0.12f * heightRatio };
            }
            else {
                lEl = lSh - bodyRight * 0.05f - Vec3{ 0.0f, 0.0f, 0.24f * heightRatio };
                rEl = rSh + bodyRight * 0.05f - Vec3{ 0.0f, 0.0f, 0.24f * heightRatio };
                lHa = lEl + bodyForward * 0.16f - Vec3{ 0.0f, 0.0f, 0.10f * heightRatio };
                rHa = rEl + bodyForward * 0.16f - Vec3{ 0.0f, 0.0f, 0.10f * heightRatio };
            }

            Vec3 lHip{}, rHip{}, lKn{}, rKn{}, lFt{}, rFt{};
            if (standHeight < 0.68f) {
                // Prone (liggend)
                lHip = pelvis - bodyRight * 0.12f;
                rHip = pelvis + bodyRight * 0.12f;
                lKn = lHip - bodyForward * 0.42f;
                rKn = rHip - bodyForward * 0.42f;
                lFt = lKn - bodyForward * 0.42f;
                rFt = rKn - bodyForward * 0.42f;
            }
            else {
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

            outInfo.skeletonSegments = {
                { head, neck }, { neck, chest }, { chest, spine }, { spine, pelvis },
                { chest, lSh }, { lSh, lEl }, { lEl, lHa },
                { chest, rSh }, { rSh, rEl }, { rEl, rHa },
                { pelvis, lHip }, { lHip, lKn }, { lKn, lFt },
                { pelvis, rHip }, { rHip, rKn }, { rKn, rFt }
            };
        }

} // namespace InternalFeatures