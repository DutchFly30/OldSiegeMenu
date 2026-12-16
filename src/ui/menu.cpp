#include "menu.h"
#include "theme.h"
#include "../core/settings.h"
#include "../offsets/offsets.h"
#include "../features/internal_features.h"
#include "imgui.h"
#include <cstring>
#include <cstdio>

namespace MenuUI {

static void RenderHomeTab() {
    ImGui::Text("DASHBOARD & LIVE AOB OFFSET EXPLORER");
    ImGui::TextColored(UITheme::TextSecondary, "SiegeThrowback Internal Suite — C++20 / DirectX 11 In-Game Architecture");
    ImGui::Spacing();

    const auto diag = InternalFeatures::GetDiagnostics();

    UITheme::BeginSectionCard("##StatusCard", "SYSTEM & LIVE ENGINE STATUS");
    ImGui::Columns(3, nullptr, false);
    ImGui::TextColored(UITheme::TextMuted, "AOB SIGNATURES");
    ImGui::TextColored(ImVec4(0.18f, 0.80f, 0.44f, 1.0f), "%d Matched", Offsets::SignaturesMatchedCount);
    ImGui::NextColumn();
    ImGui::TextColored(UITheme::TextMuted, "ENTITIES / SKELETONS");
    ImGui::Text("%d Players | %d Skel | %d Gadgets", diag.entityCount, diag.skeletonCount, diag.gadgetCount);
    ImGui::NextColumn();
    ImGui::TextColored(UITheme::TextMuted, "CAMERA STATUS");
    ImGui::TextColored(diag.cameraValid ? ImVec4(0.18f, 0.80f, 0.44f, 1.0f) : ImVec4(0.96f, 0.62f, 0.0f, 1.0f),
                       "%s", diag.cameraValid ? "Active Orthonormal" : "Waiting for Match");
    ImGui::Columns(1);
    ImGui::Spacing();
    ImGui::TextColored(UITheme::TextSecondary, "%s", diag.cameraSource.c_str());
    UITheme::EndSectionCard();

    UITheme::BeginSectionCard("##OffsetCard", "OFFSET & AOB SIGNATURE EXPLORER");
    static char searchBuf[128] = "";
    ImGui::SetNextItemWidth(320.0f);
    ImGui::InputTextWithHint("##OffsetSearch", "Zoek offset naam, hex of signature...", searchBuf, sizeof(searchBuf));
    ImGui::SameLine();
    if (ImGui::Button("Re-Scan AOB Signatures")) {
        Offsets::ScanAllSignatures();
    }
    ImGui::Spacing();

    if (ImGui::BeginTable("##OffsetsTable", 5, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY, ImVec2(0, 300))) {
        ImGui::TableSetupColumn("Offset Name", ImGuiTableColumnFlags_WidthFixed, 145.0f);
        ImGui::TableSetupColumn("Hex RVA", ImGuiTableColumnFlags_WidthFixed, 95.0f);
        ImGui::TableSetupColumn("Namespace", ImGuiTableColumnFlags_WidthFixed, 115.0f);
        ImGui::TableSetupColumn("Status", ImGuiTableColumnFlags_WidthFixed, 140.0f);
        ImGui::TableSetupColumn("AOB Signature", ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableHeadersRow();

        for (const auto& entry : Offsets::GetReferenceTable()) {
            if (searchBuf[0] != '\0' &&
                std::strstr(entry.name, searchBuf) == nullptr &&
                std::strstr(entry.category, searchBuf) == nullptr &&
                std::strstr(entry.signature, searchBuf) == nullptr) {
                continue;
            }
            bool matched = std::strcmp(entry.status, "AOB Matched") == 0;
            ImVec4 statusCol = matched ? ImVec4(0.18f, 0.80f, 0.44f, 1.0f) : ImVec4(0.96f, 0.62f, 0.0f, 1.0f);

            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0); ImGui::TextUnformatted(entry.name);
            ImGui::TableSetColumnIndex(1); ImGui::Text("0x%llX", static_cast<unsigned long long>(entry.hexValue));
            ImGui::TableSetColumnIndex(2); ImGui::TextUnformatted(entry.category);
            ImGui::TableSetColumnIndex(3); ImGui::TextColored(statusCol, "%s", entry.status);
            ImGui::TableSetColumnIndex(4); ImGui::TextUnformatted(entry.signature);
        }
        ImGui::EndTable();
    }
    UITheme::EndSectionCard();
}

static void RenderAimbotTab() {
    auto& s = g_Settings.aimbot;
    ImGui::Text("AIMBOT CONFIGURATION");
    ImGui::Spacing();

    UITheme::BeginSectionCard("##AimGeneral", "GENERAL & ACTIVATION");
    UITheme::ToggleSwitch("Enable Aimbot", &s.enabled);
    UITheme::HotkeySelector(s.aimKey);
    UITheme::ToggleSwitch("Closest Target Selection", &s.closestTargetSelection);
    UITheme::ToggleSwitch("Visibility Check", &s.visibilityCheck);
    UITheme::ToggleSwitch("Draw FOV Circle", &s.drawFovCircle);
    UITheme::ColorPickerCard("FOV Circle Color", s.fovCircleColor);
    UITheme::EndSectionCard();

    UITheme::BeginSectionCard("##AimBones", "TARGETING & BONES");
    const char* bones[] = { "Head", "Neck", "Chest" };
    ImGui::Combo("Primary Aim Bone", &s.aimBone, bones, 3);
    UITheme::ToggleSwitch("Head", &s.headBoneEnabled); ImGui::SameLine();
    UITheme::ToggleSwitch("Neck", &s.neckBoneEnabled); ImGui::SameLine();
    UITheme::ToggleSwitch("Chest", &s.chestBoneEnabled);

    const char* priorities[] = { "Closest to Crosshair", "Lowest Distance", "Lowest Health" };
    ImGui::Combo("Target Priority", &s.targetPriority, priorities, 3);

    const char* teams[] = { "Enemies Only", "Friendlies Only", "All Players" };
    ImGui::Combo("Team Selection", &s.teamSelection, teams, 3);
    UITheme::EndSectionCard();

    UITheme::BeginSectionCard("##AimSliders", "FOV, SMOOTHNESS, PREDICTION & RECOIL");
    ImGui::SliderFloat("Aimbot FOV", &s.fov, 1.0f, 180.0f, "%.1f");
    ImGui::SliderFloat("Smoothness", &s.smoothness, 1.0f, 30.0f, "%.1f");
    ImGui::SliderFloat("Maximum Target Distance (m)", &s.maxTargetDistance, 10.0f, 300.0f, "%.0f m");
    UITheme::ToggleSwitch("Aim Prediction", &s.aimPrediction);
    ImGui::SliderFloat("Prediction Scale", &s.predictionScale, 0.1f, 3.0f, "%.2f");
    UITheme::ToggleSwitch("Recoil Compensation", &s.recoilCompensation);
    ImGui::SliderFloat("Horizontal Recoil (%)", &s.recoilStrengthX, 0.0f, 100.0f, "%.0f%%");
    ImGui::SliderFloat("Vertical Recoil (%)", &s.recoilStrengthY, 0.0f, 100.0f, "%.0f%%");
    ImGui::SliderFloat("Horizontal Sensitivity", &s.horizontalSensitivity, 0.1f, 5.0f, "%.2f");
    ImGui::SliderFloat("Vertical Sensitivity", &s.verticalSensitivity, 0.1f, 5.0f, "%.2f");
    UITheme::EndSectionCard();
}

static void RenderSilentAimTab() {
    auto& s = g_Settings.silentAim;
    ImGui::Text("SILENT AIM & INTERNAL ANTI-AIM (SPINBOT)");
    ImGui::Spacing();

    UITheme::BeginSectionCard("##SilentParams", "SILENT AIM PARAMETERS");
    UITheme::ToggleSwitch("Enable Silent Aim", &s.enabled);
    UITheme::ToggleSwitch("Auto-Fire on Target Lock", &s.autoFire);
    UITheme::HotkeySelector(s.activationKey);
    ImGui::SliderFloat("Silent Aim FOV", &s.fov, 1.0f, 180.0f, "%.1f");
    ImGui::SliderFloat("Maximum Distance (m)", &s.maxDistance, 10.0f, 300.0f, "%.0f m");

    const char* targetSel[] = { "Closest to Crosshair", "Nearest Player", "Lowest Health" };
    ImGui::Combo("Target Selection", &s.targetSelection, targetSel, 3);

    const char* bones[] = { "Head", "Neck", "Chest" };
    ImGui::Combo("Bone Selection", &s.boneSelection, bones, 3);

    const char* teams[] = { "Enemies Only", "Friendlies Only", "All Players" };
    ImGui::Combo("Team Filter", &s.teamFilter, teams, 3);

    UITheme::ToggleSwitch("Visibility Filter", &s.visibilityFilter);
    UITheme::EndSectionCard();

    UITheme::BeginSectionCard("##SpinbotCard", "INTERNAL SPINBOT / ANTI-AIM (CAMERA SAFE)");
    ImGui::TextColored(UITheme::TextSecondary, "Draait alleen je server/command kijkhoeken zonder je eigen scherm rond te draaien.");
    UITheme::ToggleSwitch("Enable Spinbot", &s.spinbotEnabled);
    UITheme::ToggleSwitch("Jitter Yaw", &s.jitterYaw);
    ImGui::SliderFloat("Spin Speed (deg/s)", &s.spinSpeed, 60.0f, 1800.0f, "%.0f deg/s");
    ImGui::SliderFloat("Pitch Angle", &s.pitchAngle, -89.0f, 89.0f, "%.1f deg");
    UITheme::EndSectionCard();
}

static void RenderEspTab() {
    auto& esp = g_Settings.esp;
    auto& team = g_Settings.teamCheck;
    auto& wall = g_Settings.wallCheck;

    ImGui::Text("ESP, TEAMCHECK & WALLCHECK");
    ImGui::Spacing();

    UITheme::BeginSectionCard("##EspElements", "PLAYER ESP ELEMENTS");
    UITheme::ToggleSwitch("Enable ESP", &esp.enabled);
    ImGui::Columns(2, nullptr, false);
    UITheme::ToggleSwitch("2D Boxes", &esp.boxes2D);
    UITheme::ToggleSwitch("3D Boxes", &esp.boxes3D);
    UITheme::ToggleSwitch("Corner Boxes", &esp.cornerBoxes);
    UITheme::ToggleSwitch("Skeleton", &esp.skeleton);
    UITheme::ToggleSwitch("Player Names", &esp.playerNames);
    UITheme::ToggleSwitch("Operator Names", &esp.operatorNames);
    UITheme::ToggleSwitch("Health Bar", &esp.healthBar);
    ImGui::NextColumn();
    UITheme::ToggleSwitch("Health Text", &esp.healthText);
    UITheme::ToggleSwitch("Distance", &esp.distance);
    UITheme::ToggleSwitch("Snaplines", &esp.snaplines);
    UITheme::ToggleSwitch("Head Indicators", &esp.headIndicators);
    UITheme::ToggleSwitch("Visibility Colors", &esp.useVisibilityColors);
    UITheme::ToggleSwitch("Team Colors", &esp.useTeamColors);
    ImGui::Columns(1);

    ImGui::SliderFloat("Box Thickness", &esp.boxThickness, 0.5f, 5.0f, "%.1f");
    ImGui::SliderFloat("Skeleton Thickness", &esp.skeletonThickness, 0.5f, 5.0f, "%.1f");
    ImGui::SliderFloat("Maximum ESP Distance (m)", &esp.maxEspDistance, 25.0f, 400.0f, "%.0f m");
    ImGui::SliderFloat("ESP Font Size", &esp.espFontSize, 8.0f, 24.0f, "%.0f px");
    UITheme::EndSectionCard();

    UITheme::BeginSectionCard("##EspColors", "INDIVIDUAL ESP ELEMENT COLORS");
    UITheme::ColorPickerCard("2D/3D Box Color", esp.boxColor);
    UITheme::ColorPickerCard("Corner Box Color", esp.cornerBoxColor);
    UITheme::ColorPickerCard("Skeleton Color", esp.skeletonColor);
    UITheme::ColorPickerCard("Player Name Color", esp.playerNameColor);
    UITheme::ColorPickerCard("Operator Name Color", esp.operatorNameColor);
    UITheme::ColorPickerCard("Health Bar Color", esp.healthBarColor);
    UITheme::ColorPickerCard("Distance Color", esp.distanceColor);
    UITheme::ColorPickerCard("Snapline Color", esp.snaplineColor);
    UITheme::ColorPickerCard("Head Indicator Color", esp.headIndicatorColor);
    UITheme::EndSectionCard();

    UITheme::BeginSectionCard("##TeamCard", "TEAMCHECK SETTINGS");
    UITheme::ToggleSwitch("Enable Teamcheck", &team.enabled);
    UITheme::ToggleSwitch("Friendly Filter", &team.friendlyFilter);
    UITheme::ToggleSwitch("Enemy Filter", &team.enemyFilter);
    const char* teamModes[] = { "Game Team ID", "Attacker / Defender Side", "Squad Roster" };
    ImGui::Combo("Team Identification", &team.teamIdentificationMode, teamModes, 3);
    UITheme::ColorPickerCard("Enemy Color", team.enemyColor);
    UITheme::ColorPickerCard("Friendly Color", team.friendlyColor);
    UITheme::EndSectionCard();

    UITheme::BeginSectionCard("##WallCard", "WALLCHECK / VISIBILITY FILTER");
    UITheme::ToggleSwitch("Enable Visibility Filter", &wall.enabled);
    UITheme::ToggleSwitch("Visibility Indicator", &wall.visibilityIndicator);
    const char* visModes[] = { "Ray / Spotted State", "Line-of-Sight Check", "Hybrid Check" };
    ImGui::Combo("Visibility Status Mode", &wall.visibilityStatusMode, visModes, 3);
    UITheme::ColorPickerCard("Visible Target", wall.visibleTargetColor);
    UITheme::ColorPickerCard("Occluded Target", wall.occludedTargetColor);
    UITheme::EndSectionCard();
}

static void RenderTriggerbotTab() {
    auto& s = g_Settings.triggerbot;
    ImGui::Text("TRIGGERBOT CONFIGURATION");
    ImGui::Spacing();

    UITheme::BeginSectionCard("##TriggerCard", "TRIGGERBOT PARAMETERS");
    UITheme::ToggleSwitch("Enable Triggerbot", &s.enabled);
    UITheme::HotkeySelector(s.activationKey);
    ImGui::SliderInt("Reaction Delay (ms)", &s.reactionDelayMs, 0, 500, "%d ms");
    ImGui::SliderInt("Random Delay Jitter (ms)", &s.randomDelayMs, 0, 250, "%d ms");
    ImGui::SliderFloat("Maximum Distance (m)", &s.maxDistance, 5.0f, 250.0f, "%.0f m");

    const char* teams[] = { "Enemies Only", "Friendlies Only", "All Players" };
    ImGui::Combo("Team Filter", &s.teamFilter, teams, 3);

    const char* modes[] = { "Single Shot", "Burst", "Full Auto" };
    ImGui::Combo("Trigger Mode", &s.triggerMode, modes, 3);

    UITheme::ToggleSwitch("Visibility Filter", &s.visibilityFilter);
    UITheme::EndSectionCard();
}

static void RenderUtilityTab() {
    auto& s = g_Settings.utilityEsp;
    ImGui::Text("UTILITY & GADGET ESP");
    ImGui::Spacing();

    UITheme::BeginSectionCard("##UtilIndicators", "UTILITY INDICATORS");
    UITheme::ToggleSwitch("Enable Utility ESP", &s.enabled);
    UITheme::ToggleSwitch("Grenade Indicators", &s.grenadeIndicators);
    UITheme::ToggleSwitch("Smoke Indicators", &s.smokeIndicators);
    UITheme::ToggleSwitch("Flashbang Indicators", &s.flashbangIndicators);
    UITheme::ToggleSwitch("Explosive Gadget Indicators (C4 / Claymore)", &s.explosiveGadgetIndicators);
    UITheme::ToggleSwitch("Deployable Gadget Indicators (Cameras / Traps)", &s.deployableGadgetIndicators);
    UITheme::ToggleSwitch("Utility Labels", &s.utilityLabels);
    UITheme::ToggleSwitch("Utility Visibility Check", &s.utilityVisibility);
    UITheme::ToggleSwitch("Debug Gadget Scanner", &s.debugGadgetScan);
    ImGui::SliderFloat("Utility Render Distance (m)", &s.utilityDistance, 10.0f, 200.0f, "%.0f m");
    UITheme::EndSectionCard();

    UITheme::BeginSectionCard("##UtilColors", "UTILITY COLORS");
    UITheme::ColorPickerCard("Grenade Color", s.grenadeColor);
    UITheme::ColorPickerCard("Smoke Color", s.smokeColor);
    UITheme::ColorPickerCard("Flashbang Color", s.flashbangColor);
    UITheme::ColorPickerCard("Explosive Gadget Color", s.explosiveGadgetColor);
    UITheme::ColorPickerCard("Deployable Gadget Color", s.deployableGadgetColor);
    UITheme::EndSectionCard();
}

static void RenderCameraTab() {
    auto& s = g_Settings.camera;
    ImGui::Text("CAMERA & THIRD PERSON SETTINGS");
    ImGui::Spacing();

    UITheme::BeginSectionCard("##CamCard", "FIELD OF VIEW & PERSPECTIVE");
    ImGui::SliderFloat("Camera FOV", &s.cameraFov, 60.0f, 140.0f, "%.0f deg");
    ImGui::SliderFloat("Camera Sensitivity", &s.cameraSensitivity, 0.1f, 5.0f, "%.2f");
    ImGui::SliderFloat("Camera Smoothing", &s.cameraSmoothing, 0.0f, 20.0f, "%.1f");
    ImGui::SliderFloat("Third-Person Distance (m)", &s.cameraDistance, 0.5f, 15.0f, "%.1f m");
    UITheme::ToggleSwitch("Third Person Camera", &s.thirdPersonCamera);
    UITheme::ToggleSwitch("Free Camera", &s.freeCamera);
    UITheme::ToggleSwitch("Spectator Camera", &s.spectatorCamera);
    UITheme::EndSectionCard();
}

static void RenderGlowTab() {
    auto& s = g_Settings.glow;
    ImGui::Text("GLOW VISUAL CONFIGURATION");
    ImGui::Spacing();

    UITheme::BeginSectionCard("##GlowChannels", "FLOAT CHANNELS & DISTANCE");
    UITheme::ToggleSwitch("Enable Glow", &s.enabled);
    if (ImGui::SliderFloat("Glow Red", &s.glowRed, 0.0f, 1.0f, "%.2f")) s.primaryGlowColor.r = s.glowRed;
    if (ImGui::SliderFloat("Glow Green", &s.glowGreen, 0.0f, 1.0f, "%.2f")) s.primaryGlowColor.g = s.glowGreen;
    if (ImGui::SliderFloat("Glow Blue", &s.glowBlue, 0.0f, 1.0f, "%.2f")) s.primaryGlowColor.b = s.glowBlue;
    if (ImGui::SliderFloat("Glow Alpha", &s.glowAlpha, 0.0f, 1.0f, "%.2f")) s.primaryGlowColor.a = s.glowAlpha;
    ImGui::SliderFloat("Glow Distance (m)", &s.glowDistance, 10.0f, 300.0f, "%.0f m");
    UITheme::EndSectionCard();

    UITheme::BeginSectionCard("##GlowPickers", "GLOW COLOR PICKERS");
    if (UITheme::ColorPickerCard("Primary Glow", s.primaryGlowColor)) {
        s.glowRed = s.primaryGlowColor.r;
        s.glowGreen = s.primaryGlowColor.g;
        s.glowBlue = s.primaryGlowColor.b;
        s.glowAlpha = s.primaryGlowColor.a;
    }
    UITheme::ColorPickerCard("Enemy Glow", s.enemyGlowColor);
    UITheme::ColorPickerCard("Friendly Glow", s.friendlyGlowColor);
    UITheme::EndSectionCard();
}

static void RenderMiscTab() {
    auto& s = g_Settings.misc;
    ImGui::Text("MISCELLANEOUS, WEAPON MODS & CROSSHAIR");
    ImGui::Spacing();

    UITheme::BeginSectionCard("##WeaponModsCard", "INTERNAL WEAPON MODS (NO SPREAD / NO RECOIL)");
    UITheme::ToggleSwitch("No Spread (Rechte Kogelbaan)", &s.noSpread);
    ImGui::SliderFloat("Spread Multiplier", &s.spreadMultiplier, 0.0f, 1.0f, "%.2f");
    UITheme::ToggleSwitch("No Recoil", &s.noRecoil);
    UITheme::EndSectionCard();

    UITheme::BeginSectionCard("##CrosshairCard", "CUSTOM CROSSHAIR");
    UITheme::ToggleSwitch("Custom Crosshair", &s.customCrosshair);
    UITheme::ColorPickerCard("Crosshair Color", s.crosshairColor);
    ImGui::SliderFloat("Crosshair Size (px)", &s.crosshairSize, 2.0f, 40.0f, "%.0f px");
    ImGui::SliderFloat("Crosshair Thickness (px)", &s.crosshairThickness, 1.0f, 8.0f, "%.1f px");
    UITheme::EndSectionCard();

    UITheme::BeginSectionCard("##SystemCard", "MENU & SYSTEM OPTIONS");
    UITheme::HotkeySelector(s.menuHotkey);
    UITheme::ToggleSwitch("Streamer Mode", &s.streamerMode);
    UITheme::ToggleSwitch("FPS Display", &s.fpsDisplay);
    UITheme::ToggleSwitch("Notifications", &s.notifications);
    ImGui::SliderFloat("Interface Scaling", &s.interfaceScaling, 0.8f, 1.4f, "%.2f");
    UITheme::EndSectionCard();
}

static void RenderSettingsTab() {
    ImGui::Text("CONFIGURATION PROFILE MANAGER");
    ImGui::Spacing();

    UITheme::BeginSectionCard("##ProfileCard", "PROFILES & PRESETS");
    static char profileName[64] = "Default";
    ImGui::InputText("Profile Name", profileName, sizeof(profileName));
    ImGui::Spacing();

    if (ImGui::Button("Apply Profile Name")) {
        g_Settings.activeProfile = profileName;
    }
    ImGui::SameLine();
    if (ImGui::Button("Reset All to Defaults")) {
        g_Settings.ResetAllToDefaults();
    }
    UITheme::EndSectionCard();
}

void Render() {
    if (!g_IsOpen) return;

    ImGui::SetNextWindowSize(ImVec2(1080.0f, 690.0f), ImGuiCond_FirstUseEver);
    ImGui::Begin("##SiegeThrowbackMain", &g_IsOpen,
                 ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoScrollbar);

    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 winPos = ImGui::GetWindowPos();
    ImVec2 winSize = ImGui::GetWindowSize();

    // Top Header Bar (38px - exact gelijk aan MainWindow.xaml)
    dl->AddRectFilled(winPos, ImVec2(winPos.x + winSize.x, winPos.y + 38.0f),
                      ImGui::ColorConvertFloat4ToU32(UITheme::BgSidebar));
    dl->AddLine(ImVec2(winPos.x, winPos.y + 38.0f), ImVec2(winPos.x + winSize.x, winPos.y + 38.0f),
                ImGui::ColorConvertFloat4ToU32(UITheme::BorderSubtle));

    dl->AddCircleFilled(ImVec2(winPos.x + 18.0f, winPos.y + 19.0f), 5.0f,
                        ImGui::ColorConvertFloat4ToU32(UITheme::AccentRed));
    dl->AddText(ImVec2(winPos.x + 32.0f, winPos.y + 12.0f),
                ImGui::ColorConvertFloat4ToU32(UITheme::TextPrimary), "SIEGE THROWBACK");
    dl->AddText(ImVec2(winPos.x + 158.0f, winPos.y + 12.0f),
                ImGui::ColorConvertFloat4ToU32(UITheme::AccentRedHover), "// INTERNAL SUITE UI");

    // Body Area
    float bodyHeight = winSize.y - 38.0f - 28.0f;
    ImGui::SetCursorPos(ImVec2(0.0f, 38.0f));

    // Left Sidebar (225px)
    ImGui::PushStyleColor(ImGuiCol_ChildBg, UITheme::BgSidebar);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(10.0f, 14.0f));
    ImGui::BeginChild("##Sidebar", ImVec2(225.0f, bodyHeight), ImGuiChildFlags_Border);

    ImGui::TextColored(UITheme::TextMuted, "  NAVIGATION");
    ImGui::Spacing();

    const char* navItems[] = {
        "Home & Offsets",
        "Aimbot",
        "Silent Aim / Spin",
        "ESP / Team / Wall",
        "Triggerbot",
        "Utility ESP",
        "Camera",
        "Glow",
        "Misc & Crosshair",
        "Configurations"
    };

    for (int i = 0; i < 10; ++i) {
        if (i == 9) {
            ImGui::Spacing();
            ImGui::Separator();
            ImGui::Spacing();
        }
        if (UITheme::NavButton(navItems[i], g_ActiveTab == i)) {
            g_ActiveTab = i;
        }
    }

    ImGui::EndChild();
    ImGui::PopStyleVar();
    ImGui::PopStyleColor();

    // Right Content Host
    ImGui::SameLine(0.0f, 0.0f);
    ImGui::PushStyleColor(ImGuiCol_ChildBg, UITheme::BgPrimary);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(20.0f, 18.0f));
    ImGui::BeginChild("##ContentHost", ImVec2(winSize.x - 225.0f, bodyHeight), false);

    switch (g_ActiveTab) {
        case 0: RenderHomeTab(); break;
        case 1: RenderAimbotTab(); break;
        case 2: RenderSilentAimTab(); break;
        case 3: RenderEspTab(); break;
        case 4: RenderTriggerbotTab(); break;
        case 5: RenderUtilityTab(); break;
        case 6: RenderCameraTab(); break;
        case 7: RenderGlowTab(); break;
        case 8: RenderMiscTab(); break;
        case 9: RenderSettingsTab(); break;
    }

    ImGui::EndChild();
    ImGui::PopStyleVar();
    ImGui::PopStyleColor();

    // Bottom Status Bar (28px - exact gelijk aan MainWindow.xaml)
    ImVec2 footerMin(winPos.x, winPos.y + winSize.y - 28.0f);
    ImVec2 footerMax(winPos.x + winSize.x, winPos.y + winSize.y);
    dl->AddRectFilled(footerMin, footerMax, ImGui::ColorConvertFloat4ToU32(UITheme::BgSidebar));
    dl->AddLine(footerMin, ImVec2(footerMax.x, footerMin.y), ImGui::ColorConvertFloat4ToU32(UITheme::BorderSubtle));

    dl->AddText(ImVec2(footerMin.x + 12.0f, footerMin.y + 7.0f),
                ImGui::ColorConvertFloat4ToU32(UITheme::TextSecondary), "Ready | DX11 Internal Hook Active [INSERT = Toggle]");
    dl->AddText(ImVec2(footerMax.x - 255.0f, footerMin.y + 7.0f),
                ImGui::ColorConvertFloat4ToU32(UITheme::TextMuted), "x64 | C++20 | Local Throwback Build");

    ImGui::End();
}

} // namespace MenuUI
