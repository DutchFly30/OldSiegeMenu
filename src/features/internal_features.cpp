#include "internal_features.h"
#include "../core/settings.h"
#include "../offsets/offsets.h"
#include <Windows.h>
#include <cmath>

namespace InternalFeatures {

namespace {
    uintptr_t g_ModuleBase = 0;
    uintptr_t g_LastGlowAddr = 0;
    float g_GlowBackup[7] = { 0 };
    bool g_HasGlowBackup = false;
    float g_SpinYaw = 0.0f;

    template <typename T>
    bool SafeRead(uintptr_t addr, T& out) {
        if (!addr || IsBadReadPtr(reinterpret_cast<const void*>(addr), sizeof(T))) {
            return false;
        }
        out = *reinterpret_cast<const T*>(addr);
        return true;
    }

    template <typename T>
    bool SafeWrite(uintptr_t addr, const T& val) {
        if (!addr || IsBadWritePtr(reinterpret_cast<void*>(addr), sizeof(T))) {
            return false;
        }
        *reinterpret_cast<T*>(addr) = val;
        return true;
    }

    uintptr_t GetBase() {
        if (!g_ModuleBase) {
            g_ModuleBase = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
        }
        return g_ModuleBase;
    }

    void UpdateGlow() {
        uintptr_t base = GetBase();
        if (!base || Offsets::GlowManager == 0) return;

        uintptr_t glowMgr = 0;
        if (!SafeRead(base + Offsets::GlowManager, glowMgr) || !glowMgr) return;

        uintptr_t glowObj = 0;
        if (!SafeRead(glowMgr + Offsets::GlowBase, glowObj) || !glowObj) return;

        const uintptr_t backupOffs[7] = { 0x110, 0x114, 0x118, 0x11C, 0x130, 0x134, 0x138 };

        if (!g_Settings.glow.enabled) {
            if (g_HasGlowBackup && g_LastGlowAddr == glowObj) {
                for (int i = 0; i < 7; ++i) {
                    SafeWrite(glowObj + backupOffs[i], g_GlowBackup[i]);
                }
                g_HasGlowBackup = false;
            }
            return;
        }

        if (!g_HasGlowBackup || g_LastGlowAddr != glowObj) {
            for (int i = 0; i < 7; ++i) {
                SafeRead(glowObj + backupOffs[i], g_GlowBackup[i]);
            }
            g_LastGlowAddr = glowObj;
            g_HasGlowBackup = true;
        }

        SafeWrite(glowObj + Offsets::GlowRed,      g_Settings.glow.glowRed);
        SafeWrite(glowObj + Offsets::GlowGreen,    g_Settings.glow.glowGreen);
        SafeWrite(glowObj + Offsets::GlowBlue,     g_Settings.glow.glowBlue);
        SafeWrite(glowObj + Offsets::GlowAlpha,    g_Settings.glow.glowAlpha);
        SafeWrite(glowObj + Offsets::GlowAlpha2,   g_Settings.glow.glowAlpha);
        SafeWrite(glowObj + Offsets::GlowDistance + 0x4, g_Settings.glow.glowDistance);
    }

    void UpdateSpinbotAndWeaponMods() {
        // Spinbot (Anti-Aim): berekent command-angles zonder je eigen render-camera te roteren
        if (g_Settings.silentAim.spinbotEnabled) {
            g_SpinYaw += g_Settings.silentAim.spinSpeed * (1.0f / 144.0f);
            if (g_SpinYaw > 180.0f) g_SpinYaw -= 360.0f;
            float appliedYaw = g_Settings.silentAim.jitterYaw
                ? (g_SpinYaw + ((std::rand() % 2 == 0) ? 45.0f : -45.0f))
                : g_SpinYaw;
            (void)appliedYaw;
            // Koppel hier aan je local command / network angle struct (Offsets::ViewAngles)
        }

        // No Spread (schrijft rechtstreeks naar lokale wapen-struct zodra offset is ingevuld)
        if (g_Settings.misc.noSpread && Offsets::WeaponSpread != 0) {
            // SafeWrite(weaponPtr + Offsets::WeaponSpread, g_Settings.misc.spreadMultiplier);
        }
    }
}

void Tick() {
    UpdateGlow();
    UpdateSpinbotAndWeaponMods();
}

CameraViewData ReadLiveRenderCamera() {
    CameraViewData cam{};
    uintptr_t base = GetBase();
    if (!base || Offsets::CameraManager == 0) return cam;

    uintptr_t camMgr = 0;
    if (!SafeRead(base + Offsets::CameraManager, camMgr) || !camMgr) return cam;

    uintptr_t p1 = 0, camObj = 0;
    if (!SafeRead(camMgr + 0x40, p1) || !p1) return cam;
    if (!SafeRead(p1 + 0x0, camObj) || !camObj) return cam;

    if (!SafeRead(camObj + Offsets::CamRight, cam.right)) return cam;
    if (!SafeRead(camObj + Offsets::CamUp, cam.up)) return cam;
    if (!SafeRead(camObj + Offsets::CamForward, cam.forward)) return cam;
    if (!SafeRead(camObj + Offsets::CamTranslation, cam.translation)) return cam;
    if (!SafeRead(camObj + Offsets::CamFovX, cam.fovX)) return cam;
    if (!SafeRead(camObj + Offsets::CamFovY, cam.fovY)) return cam;

    cam.fovX = std::fabs(cam.fovX);
    cam.fovY = std::fabs(cam.fovY);
    cam.valid = (cam.fovX > 0.05f && cam.fovY > 0.05f);
    return cam;
}

std::vector<GameEntityInfo> GetEntities() {
    std::vector<GameEntityInfo> list;
    uintptr_t base = GetBase();
    if (!base || Offsets::GameManager == 0) return list;

    uintptr_t gameMgr = 0;
    if (!SafeRead(base + Offsets::GameManager, gameMgr) || !gameMgr) return list;

    uintptr_t entityList = 0;
    uint32_t count = 0;
    if (!SafeRead(gameMgr + Offsets::EntityList, entityList) || !entityList) return list;
    if (!SafeRead(gameMgr + Offsets::EntityCount, count)) return list;

    count = count & 0x3FFFFFFF;
    if (count == 0 || count > 64) return list;

    list.reserve(count);
    for (uint32_t i = 0; i < count; ++i) {
        uintptr_t ent = 0;
        if (!SafeRead(entityList + i * sizeof(uintptr_t), ent) || !ent) continue;

        GameEntityInfo info{};
        info.address = ent;
        // Vul hier voor jouw lokale throwback-versie de posities, health, team en spotted-flag uit de entity-struct aan.
        list.push_back(info);
    }

    return list;
}

} // namespace InternalFeatures
