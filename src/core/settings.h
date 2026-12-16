#pragma once
#include <string>
#include <vector>
#include <Windows.h>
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
    HotkeyBind aimKey{ "Aimbot Activation", VK_RBUTTON, HotkeyMode::Hold };
    float fov = 45.0f;
    float smoothness = 6.5f;
    int aimBone = 0; // 0=Head, 1=Neck, 2=Chest
    bool headBoneEnabled = true;
    bool neckBoneEnabled = true;
    bool chestBoneEnabled = false;
    bool closestTargetSelection = true;
    int targetPriority = 0; // 0=Closest to Crosshair, 1=Lowest Distance, 2=Lowest Health
    int teamSelection = 0;  // 0=Enemies Only, 1=Friendlies Only, 2=All Players
    bool visibilityCheck = true;
    float maxTargetDistance = 150.0f;
    bool drawFovCircle = true;
    Vec4Color fovCircleColor{ 217, 38, 56, 200 };
    bool aimPrediction = false;
    float predictionScale = 1.0f;
    bool recoilCompensation = false;
    float recoilStrengthX = 0.0f;
    float recoilStrengthY = 0.0f;
    float horizontalSensitivity = 1.0f;
    float verticalSensitivity = 1.0f;
};

struct SilentAimSettings {
    bool enabled = false;
    HotkeyBind activationKey{ "Silent Aim Activation", VK_XBUTTON1, HotkeyMode::Hold };
    float fov = 25.0f;
    float maxDistance = 120.0f;
    int targetSelection = 0;
    int boneSelection = 0;
    int teamFilter = 0;
    int targetPriority = 0;
    bool visibilityFilter = true;
    bool autoFire = false;

    // Internal-only Anti-Aim / Spinbot (loopt op command-angles zonder eigen camera te draaien)
    bool spinbotEnabled = false;
    float spinSpeed = 720.0f;     // graden per seconde
    float pitchAngle = 89.0f;     // omlaag kijken voor derde persoon / server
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
    int teamIdentificationMode = 0; // 0=Game Team ID, 1=Attacker/Defender, 2=Squad
    Vec4Color teamColor{ 66, 135, 245, 255 };
    Vec4Color enemyColor{ 217, 38, 56, 255 };
    Vec4Color friendlyColor{ 46, 204, 113, 255 };
};

struct WallCheckSettings {
    bool enabled = true;
    bool visibilityIndicator = true;
    int visibilityStatusMode = 0; // 0=Ray / Spotted State, 1=Line-of-Sight, 2=Hybrid
    Vec4Color visibleTargetColor{ 46, 204, 113, 255 };
    Vec4Color occludedTargetColor{ 217, 38, 56, 220 };
};

struct TriggerbotSettings {
    bool enabled = false;
    HotkeyBind activationKey{ "Triggerbot Activation", VK_LMENU, HotkeyMode::Hold };
    int reactionDelayMs = 45;
    int randomDelayMs = 20;
    float maxDistance = 100.0f;
    int teamFilter = 0;
    int triggerMode = 0; // 0=Single Shot, 1=Burst, 2=Full Auto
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
    bool utilityVisibility = true;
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
    float cameraSensitivity = 1.0f;
    float cameraSmoothing = 4.0f;
    float cameraDistance = 2.5f;
    bool thirdPersonCamera = false;
    bool freeCamera = false;
    bool spectatorCamera = false;
};

struct GlowSettings {
    bool enabled = false;
    float glowRed = 0.85f;
    float glowGreen = 0.15f;
    float glowBlue = 0.22f;
    float glowAlpha = 0.85f;
    float glowDistance = 120.0f;

    Vec4Color primaryGlowColor{ 217, 38, 56, 217 };
    Vec4Color enemyGlowColor{ 217, 38, 56, 230 };
    Vec4Color friendlyGlowColor{ 46, 204, 113, 210 };
};

struct MiscSettings {
    bool customCrosshair = true;
    Vec4Color crosshairColor{ 217, 38, 56, 255 };
    float crosshairSize = 10.0f;
    float crosshairThickness = 2.0f;
    HotkeyBind menuHotkey{ "Toggle Menu", VK_INSERT, HotkeyMode::Toggle };
    bool streamerMode = false;
    bool fpsDisplay = true;
    bool notifications = true;
    float interfaceScaling = 1.0f;

    // Internal Weapon Mods (lokaal geheugen)
    bool noSpread = false;
    float spreadMultiplier = 0.0f;
    bool noRecoil = false;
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
