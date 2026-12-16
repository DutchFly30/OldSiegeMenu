#pragma once
#include <cstdint>
#include <vector>

namespace Offsets {
    // Base Managers (Legacy Throwback Archive - pas aan voor jouw lokale build)
    inline uintptr_t GameManager     = 0x51CB748;
    inline uintptr_t FovManager      = 0x51CB730;
    inline uintptr_t StatusManager   = 0x51CB6E0;
    inline uintptr_t NetworkManager  = 0x51B8958;
    inline uintptr_t RoundManager    = 0x51B8820;
    inline uintptr_t GlowManager     = 0x5E3F4E8;
    inline uintptr_t CameraManager   = 0x51B8960;
    inline uintptr_t GameProfile     = 0x51B87B0;

    // Entity Chain
    inline uintptr_t EntityChain1    = 0x68;
    inline uintptr_t EntityChain2    = 0x00;
    inline uintptr_t EntityChain3    = 0x28;
    inline uintptr_t EntityList      = 0x1C8;
    inline uintptr_t EntityCount     = 0x1D0;
    inline uintptr_t EntityObject    = 0x08;
    inline uintptr_t EntityPawn      = 0x28;

    // Visibility / Spotted Chain
    inline uintptr_t SpottedChain1   = 0x18;
    inline uintptr_t SpottedChain2   = 0xD8;

    // Glow Struct Offsets (GlowManager -> GlowBase -> Channels)
    inline uintptr_t GlowBase        = 0xB8;
    inline uintptr_t GlowRed         = 0x110;
    inline uintptr_t GlowGreen       = 0x114;
    inline uintptr_t GlowBlue        = 0x118;
    inline uintptr_t GlowAlpha       = 0x11C;
    inline uintptr_t GlowDistance    = 0x130;
    inline uintptr_t GlowAlpha2      = 0x138;

    // RenderCamera Struct Offsets (CamMgr -> 0x40 -> 0x0)
    inline uintptr_t CamRight        = 0x1C0;
    inline uintptr_t CamUp           = 0x1D0;
    inline uintptr_t CamForward      = 0x1E0;
    inline uintptr_t CamTranslation  = 0x1F0;
    inline uintptr_t CamFovX         = 0x370;
    inline uintptr_t CamFovY         = 0x384;

    // Weapon / Camera Mods (vul hier de offsets van jouw lokale build in)
    inline uintptr_t WeaponSpread    = 0x00;
    inline uintptr_t WeaponRecoil    = 0x00;
    inline uintptr_t ThirdPersonFlag = 0x00;
    inline uintptr_t ViewAngles      = 0x00;

    struct OffsetDocEntry {
        const char* name;
        uintptr_t hexValue;
        const char* category;
        const char* status;
        const char* signature;
    };

    inline const std::vector<OffsetDocEntry>& GetReferenceTable() {
        static const std::vector<OffsetDocEntry> table = {
            { "game_manager",   0x51CB748, "base_offsets",   "Throwback Archive", "48 8B 05 ? ? ? ? 8B 8E" },
            { "fov_manager",    0x51CB730, "base_offsets",   "Throwback Archive", "48 8B 05 ? ? ? ? F3 44 0F 10 91" },
            { "status_manager", 0x51CB6E0, "base_offsets",   "Throwback Archive", "48 8B 0D ? ? ? ? E8 ? ? ? ? 49 8B 8E" },
            { "round_manager",  0x51B8820, "base_offsets",   "Throwback Archive", "48 8B 0D ? ? ? ? 8B 91 ? ? ? ? 8D" },
            { "glow_manager",   0x5E3F4E8, "base_offsets",   "Throwback Archive", "48 8B 0D ? ? ? ? 48 8B D7 E8 ? ? ? ? 48 85 C0" },
            { "camera_manager", 0x51B8960, "base_offsets",   "Throwback Archive", "48 8B 0D ? ? ? ? 44 88 74 24" },
            { "entity_list",    0x1C8,     "entity",         "Throwback Archive", "48 8B 9E ? ? ? ? C1 E0 ? 8B E8" },
            { "entity_count",   0x1D0,     "entity",         "Throwback Archive", "8B 86 ? ? ? ? 49 8B FE 48 8B 9E" },
            { "glow_base",      0xB8,      "glow_offsets",   "Throwback Archive", "48 8B AA ? ? ? ? 48 3B F5" },
            { "glow_red",       0x110,     "glow_offsets",   "Throwback Archive", "F3 0F 10 9F ? ? ? ? 0F 14 D8" },
            { "glow_green",     0x114,     "glow_offsets",   "Throwback Archive", "F3 0F 10 97 ? ? ? ? F3 0F 10 9F" },
            { "glow_blue",      0x118,     "glow_offsets",   "Throwback Archive", "F3 0F 10 87 ? ? ? ? F3 0F 10 97" },
            { "glow_distance",  0x130,     "glow_offsets",   "Throwback Archive", "F3 0F 10 9F ? ? ? ? 0F 14 D8" },
            { "glow_alpha",     0x138,     "glow_offsets",   "Throwback Archive", "F3 0F 10 87 ? ? ? ? F3 0F 10 97" }
        };
        return table;
    }
}
