#pragma once
#include <string>
#include <vector>
#include <windows.h>
#include "math_types.h"

enum class HotkeyMode : int {
    Hold = 0,
    Toggle = 1
};

struct HotkeyBind {
    std::string actionName;
    int vkCode = 0;
    HotkeyMode mode = HotkeyMode::Hold;
    bool listening = false;
    bool toggledState = false;

    bool IsActive() {
        if (vkCode == 0) return false;
        if (mode == HotkeyMode::Hold) {
            return (GetAsyncKeyState(vkCode) & 0x8000) != 0;
        }
        if (GetAsyncKeyState(vkCode) & 1) {
            toggledState = !toggledState;
        }
        return toggledState;
    }
};

struct AimbotSettings {
    bool enabled = false;
    bool ignoreTeammates = true;
    HotkeyBind aimKey{ "Aimbot Activation", VK_RBUTTON, HotkeyMode::Hold };
    float fov = 45.0f;
    float smoothness = 6.5f;
    int aimBone = 0;           // 0=Head, 1=Neck, 2=Chest
    int targetPriority = 0;    // 0=Closest to Crosshair, 1=Lowest Distance, 2=Lowest Health
    int teamSelection = 0;     // 0=Enemies Only, 1=Friendlies Only, 2=All Players
    bool ignoreHostage = true;
    bool visibilityCheck = true;
    float maxTargetDistance = 150.0f;
    bool drawFovCircle = true;
    Vec4Color fovCircleColor{ 217, 38, 56, 200 };
    bool recoilCompensation = false;
    float recoilStrengthX = 0.0f;
    float recoilStrengthY = 0.0f;
    float horizontalSensitivity = 1.0f;
    float verticalSensitivity = 1.0f;
};

struct SilentAimSettings {
    bool enabled = false;
    bool ignoreTeammates = true;
    HotkeyBind activationKey{ "Silent Aim Activation", VK_XBUTTON1, HotkeyMode::Hold };
    float fov = 25.0f;
    float maxDistance = 120.0f;
    int boneSelection = 0;
    int teamFilter = 0;        // 0=Enemies Only, 1=Friendlies Only, 2=All Players
    bool ignoreHostage = true;
    bool visibilityFilter = true;
    bool autoFire = false;
    bool spinbotEnabled = false;
    float spinSpeed = 720.0f;
    float pitchAngle = 89.0f;
    bool jitterYaw = false;
};

struct EspSettings {
    bool enabled = true;
    bool boxes2D = true;
    bool boxes3D = false;
    bool cornerBoxes = false;
    bool skeleton = true;
    bool playerNames = true;
    bool operatorNames = true;
    bool healthBar = true;
    bool healthText = false;
    bool distance = true;
    bool snaplines = false;
    bool headIndicators = true;
    bool useVisibilityColors = true;
    bool useTeamColors = true;
    float boxThickness = 1.5f;
    float skeletonThickness = 1.2f;
    float maxEspDistance = 200.0f;
    float espFontSize = 13.0f;
    Vec4Color boxColor{ 217, 38, 56, 255 };
    Vec4Color cornerBoxColor{ 255, 80, 95, 255 };
    Vec4Color skeletonColor{ 242, 244, 248, 230 };
    Vec4Color playerNameColor{ 255, 255, 255, 255 };
    Vec4Color operatorNameColor{ 217, 38, 56, 255 };
    Vec4Color healthBarColor{ 46, 204, 113, 255 };
    Vec4Color healthTextColor{ 242, 244, 248, 255 };
    Vec4Color distanceColor{ 154, 163, 178, 255 };
    Vec4Color snaplineColor{ 217, 38, 56, 180 };
    Vec4Color headIndicatorColor{ 255, 235, 59, 255 };
};

struct TeamCheckSettings {
    bool enabled = true;
    bool friendlyFilter = false;
    bool enemyFilter = true;
    Vec4Color enemyColor{ 217, 38, 56, 255 };
    Vec4Color friendlyColor{ 46, 204, 113, 255 };
};

struct WallCheckSettings {
    bool enabled = true;
    Vec4Color visibleTargetColor{ 46, 204, 113, 255 };
    Vec4Color occludedTargetColor{ 217, 38, 56, 220 };
};

struct TriggerbotSettings {
    bool enabled = false;
    bool ignoreTeammates = true;
    HotkeyBind activationKey{ "Triggerbot Activation", VK_LMENU, HotkeyMode::Hold };
    int reactionDelayMs = 45;
    float maxDistance = 100.0f;
    int teamFilter = 0;        // 0=Enemies Only, 1=Friendlies Only, 2=All Players
    bool ignoreHostage = true;
    bool visibilityFilter = true;
};

struct UtilityEspSettings {
    bool enabled = true;
    bool grenadeIndicators = true;
    bool smokeIndicators = true;
    bool flashbangIndicators = true;
    bool explosiveGadgetIndicators = true;
    bool deployableGadgetIndicators = true;
    bool utilityLabels = true;
    bool debugGadgetScan = false;
    float utilityDistance = 75.0f;
    Vec4Color grenadeColor{ 255, 87, 34, 255 };
    Vec4Color smokeColor{ 176, 190, 197, 230 };
    Vec4Color flashbangColor{ 255, 235, 59, 255 };
    Vec4Color explosiveGadgetColor{ 217, 38, 56, 255 };
    Vec4Color deployableGadgetColor{ 56, 189, 248, 255 };
};

struct CameraSettings {
    float cameraFov = 90.0f;
    bool customWeaponFov = false;
    float weaponFovScale = 1.0f;
};

struct GlowSettings {
    bool enabled = false;
    bool rainbowGlow = false;
    float rainbowSpeed = 0.5f;
    float glowRed = 0.85f;
    float glowGreen = 0.15f;
    float glowBlue = 0.22f;
    float glowAlpha = 0.85f;
    float glowDistance = 120.0f;
};

struct MiscSettings {
    bool customCrosshair = true;
    Vec4Color crosshairColor{ 217, 38, 56, 255 };
    float crosshairSize = 10.0f;
    float crosshairThickness = 2.0f;
    HotkeyBind menuHotkey{ "Toggle Menu", VK_INSERT, HotkeyMode::Toggle };
    bool fpsDisplay = true;
    float interfaceScaling = 1.0f;
};

struct MenuSettings {
    std::string activeProfile = "Default";
    AimbotSettings aimbot;
    SilentAimSettings silentAim;
    EspSettings esp;
    TeamCheckSettings teamCheck;
    WallCheckSettings wallCheck;
    TriggerbotSettings triggerbot;
    UtilityEspSettings utilityEsp;
    CameraSettings camera;
    GlowSettings glow;
    MiscSettings misc;

    void ResetAllToDefaults() {
        std::string current = activeProfile;
        *this = MenuSettings{};
        activeProfile = current;
    }
};

inline MenuSettings g_Settings;