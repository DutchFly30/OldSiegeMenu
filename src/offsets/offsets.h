#pragma once
#include <cstdint>
#include <cstring>
#include <cstdlib>
#include <string>
#include <vector>
#include <Windows.h>
#include <Psapi.h>

namespace Offsets {
    // Base Managers (geverifieerde dumper RVAs voor jouw build)
    inline uintptr_t GameManager     = 0x51CB748;
    inline uintptr_t FovManager      = 0x51CB730;
    inline uintptr_t StatusManager   = 0x51CB6E0;
    inline uintptr_t NetworkManager  = 0x51B8958;
    inline uintptr_t RoundManager    = 0x51B8820;
    inline uintptr_t GlowManager     = 0x5E3F4E8;
    inline uintptr_t SkinManager     = 0x5E3FBF0;
    inline uintptr_t CameraManager   = 0x51B8960;
    inline uintptr_t GameProfile     = 0x51B87B0;
    inline uintptr_t SpoofManager    = 0x51B8840;
    inline uintptr_t GameModeManager = 0x5E3F538;
    inline uintptr_t SettingsManager = 0x5E3D6E8;
    inline uintptr_t GadgetManager   = 0x5E98408;

    // Settings (dumper: offset 6 -> 4 fov_setting)
    inline uintptr_t FovSetting      = 0x458;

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
    inline uintptr_t GlowAlpha       = 0x138;
    inline uintptr_t GlowAlpha2      = 0x11C;
    inline uintptr_t GlowDistance    = 0x130;

    // RenderCamera Struct Offsets (CamMgr -> 0x40 -> 0x0)
    inline uintptr_t CamRight        = 0x1C0;
    inline uintptr_t CamUp           = 0x1D0;
    inline uintptr_t CamForward      = 0x1E0;
    inline uintptr_t CamTranslation  = 0x1F0;
    inline uintptr_t CamFovXOffset   = 0x1B0; // 0x1C0 + 0x1B0 = 0x370
    inline uintptr_t CamFovYOffset   = 0x1C4; // 0x1C0 + 0x1C4 = 0x384

    // Gadget Struct Offsets
    inline uintptr_t GadgetList      = 0x40;
    inline uintptr_t GadgetCount     = 0x48;
    inline uintptr_t GadgetTransform = 0x20;
    inline uintptr_t GadgetWorldPos  = 0x50;
    inline uintptr_t GadgetTypeHash  = 0x88;
    inline uintptr_t GadgetState     = 0x94;
    inline uintptr_t GadgetFuse      = 0xA8;
    inline uintptr_t GadgetTeamId    = 0xB4;

    // Optionele lokale offsets
    inline uintptr_t ViewAngles      = 0x00;

    inline int SignaturesMatchedCount = 0;

    struct OffsetDocEntry {
        const char* name;
        uintptr_t hexValue;
        const char* category;
        const char* status;
        const char* signature;
    };

    inline bool IsValidPtr(uintptr_t ptr) {
        return ptr > 0x10000ULL && ptr < 0x7FFFFFFFFFFFULL;
    }

    inline bool GetTextSectionBounds(const uint8_t* modBytes, size_t modSize, size_t& outStart, size_t& outSize) {
        outStart = 0;
        outSize = modSize;
        if (!modBytes || modSize < sizeof(IMAGE_DOS_HEADER)) return false;

        const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(modBytes);
        if (dos->e_magic != IMAGE_DOS_SIGNATURE || dos->e_lfanew <= 0) return false;

        size_t ntOff = static_cast<size_t>(dos->e_lfanew);
        if (ntOff + sizeof(IMAGE_NT_HEADERS64) > modSize) return false;

        const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(modBytes + ntOff);
        if (nt->Signature != IMAGE_NT_SIGNATURE) return false;

        const IMAGE_SECTION_HEADER* sec = IMAGE_FIRST_SECTION(nt);
        WORD numSections = nt->FileHeader.NumberOfSections;
        for (WORD i = 0; i < numSections; ++i) {
            if (std::memcmp(sec[i].Name, ".text", 5) == 0) {
                size_t va = static_cast<size_t>(sec[i].VirtualAddress);
                size_t vs = static_cast<size_t>(sec[i].Misc.VirtualSize);
                if (va < modSize && vs > 0) {
                    outStart = va;
                    outSize = (va + vs <= modSize) ? vs : (modSize - va);
                    return true;
                }
            }
        }
        return false;
    }

    inline uintptr_t FindRipRelativeRva(const uint8_t* modBytes, size_t modSize, const char* pattern, int opcodeLen = 3) {
        if (!modBytes || modSize < 16 || !pattern || pattern[0] == '\0') return 0;

        std::vector<uint8_t> bytes;
        std::vector<bool> mask;

        const char* p = pattern;
        while (*p) {
            while (*p == ' ' || *p == '\t') ++p;
            if (!*p) break;
            if (*p == '?') {
                bytes.push_back(0);
                mask.push_back(false);
                while (*p == '?') ++p;
            } else {
                char* endPtr = nullptr;
                unsigned long val = std::strtoul(p, &endPtr, 16);
                if (endPtr == p) break;
                bytes.push_back(static_cast<uint8_t>(val & 0xFF));
                mask.push_back(true);
                p = endPtr;
            }
        }

        if (bytes.empty() || modSize <= bytes.size() + 8) return 0;

        size_t scanStart = 0;
        size_t scanSize = modSize;
        GetTextSectionBounds(modBytes, modSize, scanStart, scanSize);

        if (scanSize <= bytes.size() + 8) return 0;
        const size_t scanEnd = scanStart + scanSize - bytes.size();
        const size_t patLen = bytes.size();

        for (size_t i = scanStart; i <= scanEnd; ++i) {
            bool found = true;
            for (size_t j = 0; j < patLen; ++j) {
                if (mask[j] && modBytes[i + j] != bytes[j]) {
                    found = false;
                    break;
                }
            }
            if (found) {
                size_t dispOffset = i + static_cast<size_t>(opcodeLen);
                if (dispOffset + 4 <= modSize) {
                    int32_t rel32 = 0;
                    std::memcpy(&rel32, modBytes + dispOffset, sizeof(int32_t));
                    int64_t rva = static_cast<int64_t>(i) + opcodeLen + 4 + rel32;
                    if (rva > 0 && static_cast<size_t>(rva) < modSize) {
                        return static_cast<uintptr_t>(rva);
                    }
                }
            }
        }
        return 0;
    }

    inline std::vector<OffsetDocEntry>& GetMutableReferenceTable() {
        static std::vector<OffsetDocEntry> table = {
            { "game_manager",     0x51CB748, "base_offsets",   "Dumper Verified", "48 8B 05 ? ? ? ? 8B 8E" },
            { "fov_manager",      0x51CB730, "base_offsets",   "Dumper Verified", "48 8B 05 ? ? ? ? F3 44 0F 10 91" },
            { "status_manager",   0x51CB6E0, "base_offsets",   "Dumper Verified", "48 8B 0D ? ? ? ? E8 ? ? ? ? 49 8B 8E ? ? ? ? E8" },
            { "network_manager",  0x51B8958, "base_offsets",   "Dumper Verified", "48 8B 05 ? ? ? ? 48 85 C0 0F 84 ? ? ? ? 48 8B 88 ? ? ? ? 48 85 C9 0F 84 ? ? ? ? 4C 8B 8D" },
            { "round_manager",    0x51B8820, "base_offsets",   "Dumper Verified", "48 8B 0D ? ? ? ? 8B 91 ? ? ? ? 8D" },
            { "glow_manager",     0x5E3F4E8, "base_offsets",   "Dumper Verified", "48 8B 0D ? ? ? ? 48 8B D7 E8 ? ? ? ? 48 85 C0 74 ? 4C" },
            { "skin_manager",     0x5E3FBF0, "base_offsets",   "Dumper Verified", "4C 8B 05 ? ? ? ? C6 80" },
            { "camera_manager",   0x51B8960, "base_offsets",   "Dumper Verified", "48 8B 0D ? ? ? ? 44 88 74 24" },
            { "game_profile",     0x51B87B0, "base_offsets",   "Dumper Verified", "48 8B 05 ? ? ? ? 33 D2 4C 8B 40 78" },
            { "spoof_manager",    0x51B8840, "base_offsets",   "Dumper Verified", "48 8B 0D ? ? ? ? 4D 89 73" },
            { "gamemode_manager", 0x5E3F538, "base_offsets",   "Dumper Verified", "48 8B 0D ? ? ? ? 44 0F B6 A1" },
            { "settings_manager", 0x5E3D6E8, "base_offsets",   "Dumper Verified", "4C 8B 05 ? ? ? ? 41 8B 80 ? ? ? ? 48 69" },
            { "gadget_manager",   0x5E98408, "gadget_offsets", "Dumper Verified", "48 8B 0D ? ? ? ? 48 85 C9 74 ? 48 8B 41 40 48 85 C0 74 ? 8B 41 48" },
            { "fov_setting",      0x458,     "settings",       "Struct Offset",   "F3 4A 0F 2C 84 19 ? ? ? ? 49" },
            { "entity_list",      0x1C8,     "entity",         "Struct Offset",   "48 8B 9E ? ? ? ? C1 E0 ? 8B E8" },
            { "entity_count",     0x1D0,     "entity",         "Struct Offset",   "8B 86 ? ? ? ? 49 8B FE 48 8B 9E" },
            { "glow_base",        0xB8,      "glow_offsets",   "Struct Offset",   "48 8B AA ? ? ? ? 48 3B F5" },
            { "glow_red",         0x110,     "glow_offsets",   "Struct Offset",   "F3 0F 10 9F ? ? ? ? 0F 14 D8" },
            { "glow_green",       0x114,     "glow_offsets",   "Struct Offset",   "F3 0F 10 97 ? ? ? ? F3 0F 10 9F" },
            { "glow_blue",        0x118,     "glow_offsets",   "Struct Offset",   "F3 0F 10 87 ? ? ? ? F3 0F 10 97" },
            { "glow_distance",    0x130,     "glow_offsets",   "Struct Offset",   "F3 0F 10 9F ? ? ? ? 0F 14 D8" },
            { "glow_alpha",       0x138,     "glow_offsets",   "Struct Offset",   "F3 0F 10 87 ? ? ? ? F3 0F 10 97" }
        };
        return table;
    }

    inline const std::vector<OffsetDocEntry>& GetReferenceTable() {
        return GetMutableReferenceTable();
    }

    inline void ScanAllSignatures(bool forceAob = false) {
        HMODULE hMod = GetModuleHandleW(nullptr);
        if (!hMod) return;

        MODULEINFO modInfo{};
        if (!GetModuleInformation(GetCurrentProcess(), hMod, &modInfo, sizeof(modInfo)) || !modInfo.SizeOfImage) {
            return;
        }

        const auto* modBytes = reinterpret_cast<const uint8_t*>(hMod);
        const size_t modSize = static_cast<size_t>(modInfo.SizeOfImage);
        const uintptr_t base = reinterpret_cast<uintptr_t>(hMod);

        auto tryResolve = [&](const char* entryName, uintptr_t& targetVar, const char* altSig = nullptr) {
            auto& tbl = GetMutableReferenceTable();
            for (auto& entry : tbl) {
                if (std::strcmp(entry.name, entryName) == 0) {
                    // 1. Controleer eerst of het geverifieerde dumper-adres al geldig is in geheugen
                    if (!forceAob && targetVar != 0 && targetVar + sizeof(uintptr_t) < modSize) {
                        uintptr_t existingPtr = *reinterpret_cast<const uintptr_t*>(base + targetVar);
                        if (IsValidPtr(existingPtr)) {
                            entry.hexValue = targetVar;
                            entry.status = "Dumper Verified";
                            SignaturesMatchedCount++;
                            return;
                        }
                    }

                    // 2. Fallback: scan alleen de .text sectie met de AOB-signature
                    uintptr_t rva = FindRipRelativeRva(modBytes, modSize, entry.signature, 3);
                    if (rva == 0 && altSig) {
                        rva = FindRipRelativeRva(modBytes, modSize, altSig, 3);
                    }
                    if (rva != 0 && rva + sizeof(uintptr_t) < modSize) {
                        uintptr_t candidatePtr = *reinterpret_cast<const uintptr_t*>(base + rva);
                        if (IsValidPtr(candidatePtr)) {
                            targetVar = rva;
                            entry.hexValue = rva;
                            entry.status = "AOB Matched";
                            SignaturesMatchedCount++;
                            return;
                        }
                    }

                    entry.hexValue = targetVar;
                    entry.status = "Static Fallback";
                    return;
                }
            }
        };

        SignaturesMatchedCount = 0;
        tryResolve("game_manager",     GameManager);
        tryResolve("fov_manager",      FovManager);
        tryResolve("status_manager",   StatusManager);
        tryResolve("network_manager",  NetworkManager);
        tryResolve("round_manager",    RoundManager);
        tryResolve("glow_manager",     GlowManager);
        tryResolve("skin_manager",     SkinManager);
        tryResolve("camera_manager",   CameraManager);
        tryResolve("game_profile",     GameProfile);
        tryResolve("spoof_manager",    SpoofManager);
        tryResolve("gamemode_manager", GameModeManager);
        tryResolve("settings_manager", SettingsManager, "48 8B 0D ? ? ? ? 48 85 C9 74 ? 8B 81");
        tryResolve("gadget_manager",   GadgetManager,   "48 8B 0D ? ? ? ? 48 8B 5C 24 ? 48 85 C9");
    }
}
