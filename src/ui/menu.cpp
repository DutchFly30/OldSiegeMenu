#include "menu.h"
#include "theme.h"
#include "../core/settings.h"
#include "../offsets/offsets.h"
#include "../features/internal_features.h"
#include "imgui.h"
#include <cstdio>
#include <cstring>

namespace MenuUI {

    namespace {
        const char* kTabNames[11] = {
            "Home",
            "Aimbot",
            "Silent Aim",
            "ESP",
            "Team Check",
            "Wall Check",
            "Triggerbot",
            "Utility ESP",
            "Camera",
            "Glow",
            "Misc & Crosshair"
        };

        const char* kProfileNames[4] = { "Default", "Legit", "Tournament", "Custom" };
        char g_StatusToast[128] = "Ready — Injected into RainbowSix.exe";

        void RenderHomeTab() {
            const auto diag = InternalFeatures::GetDiagnostics();

            UITheme::BeginSectionCard("home_status", "INTERNAL RUNTIME & LIVE CAMERA STATUS");
            ImGui::TextColored(ImVec4(0.30f, 0.85f, 0.45f, 1.0f), "Status: Native DX11 Present Hook Active (No External Overlay)");
            ImGui::TextColored(diag.cameraValid ? ImVec4(0.43f, 0.91f, 0.72f, 1.0f) : ImVec4(0.98f, 0.75f, 0.22f, 1.0f),
                "Camera: %s", diag.cameraSource.c_str());
            ImGui::Text("Active Entities: %d (Real Skeletons: %d) | Active Gadgets: %d",
                diag.entityCount, diag.skeletonCount, diag.gadgetCount);
            ImGui::Text("Hotkeys: INSERT = Toggle Menu | END = Unload DLL");
            ImGui::Spacing();
            if (ImGui::Button("Verify / Scan Offsets", ImVec2(190, 30))) {
                Offsets::ScanAllSignatures(false);
                snprintf(g_StatusToast, sizeof(g_StatusToast), "Offsets verified (%d / 13 active)", Offsets::SignaturesMatchedCount);
            }
            ImGui::SameLine();
            if (ImGui::Button("Force AOB Scan", ImVec2(150, 30))) {
                Offsets::ScanAllSignatures(true);
                snprintf(g_StatusToast, sizeof(g_StatusToast), "AOB scan completed (%d / 13 matched)", Offsets::SignaturesMatchedCount);
            }
            UITheme::EndSectionCard();

            UITheme::BeginSectionCard("home_offsets", "LIVE MANAGER OFFSETS & SIGNATURES");
            if (ImGui::BeginTable("OffsetsTable", 5, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp)) {
                ImGui::TableSetupColumn("Manager / Offset", ImGuiTableColumnFlags_WidthFixed, 145.0f);
                ImGui::TableSetupColumn("Address", ImGuiTableColumnFlags_WidthFixed, 85.0f);
                ImGui::TableSetupColumn("Category", ImGuiTableColumnFlags_WidthFixed, 105.0f);
                ImGui::TableSetupColumn("Status", ImGuiTableColumnFlags_WidthFixed, 115.0f);
                ImGui::TableSetupColumn("AOB Signature");
                ImGui::TableHeadersRow();

                for (const auto& entry : Offsets::GetReferenceTable()) {
                    ImGui::TableNextRow();
                    ImGui::TableSetColumnIndex(0);
                    ImGui::TextUnformatted(entry.name);
                    ImGui::TableSetColumnIndex(1);
                    ImGui::TextColored(UITheme::AccentRedHover, "0x%llX", static_cast<unsigned long long>(entry.hexValue));
                    ImGui::TableSetColumnIndex(2);
                    ImGui::TextColored(UITheme::TextSecondary, "%s", entry.category);
                    ImGui::TableSetColumnIndex(3);
                    bool ok = (std::strcmp(entry.status, "Dumper Verified") == 0 || std::strcmp(entry.status, "AOB Matched") == 0);
                    ImGui::TextColored(ok ? ImVec4(0.43f, 0.91f, 0.72f, 1.0f) : UITheme::TextSecondary, "%s", entry.status);
                    ImGui::TableSetColumnIndex(4);
                    ImGui::TextDisabled("%s", entry.signature);
                }
                ImGui::EndTable();
            }
            UITheme::EndSectionCard();
        }

        void RenderAimbotTab() {
            auto& s = g_Settings.aimbot;
            UITheme::BeginSectionCard("aim_main", "AIMBOT CORE");
            UITheme::ToggleSwitch("Enable Aimbot", &s.enabled);
            UITheme::HotkeySelector(s.aimKey);
            ImGui::SliderFloat("FOV Radius", &s.fov, 1.0f, 180.0f, "%.1f deg");
            ImGui::SliderFloat("Smoothness (0 = Instant)", &s.smoothness, 0.0f, 20.0f, "%.1f");
            const char* bones[] = { "Head", "Neck", "Chest" };
            ImGui::Combo("Target Bone", &s.aimBone, bones, IM_ARRAYSIZE(bones));
            UITheme::EndSectionCard();

            UITheme::BeginSectionCard("aim_filter", "TARGETING & FILTERING");
            const char* priorities[] = { "Closest to Crosshair", "Lowest Distance", "Lowest Health" };
            ImGui::Combo("Target Priority", &s.targetPriority, priorities, IM_ARRAYSIZE(priorities));
            const char* teams[] = { "Enemies Only", "Friendlies Only", "All Players" };
            ImGui::Combo("Team Selection", &s.teamSelection, teams, IM_ARRAYSIZE(teams));
            UITheme::ToggleSwitch("Ignore Teammates", &s.ignoreTeammates);
            UITheme::ToggleSwitch("Ignore Hostage", &s.ignoreHostage);
            UITheme::ToggleSwitch("Visibility Check", &s.visibilityCheck);
            ImGui::SliderFloat("Max Target Distance", &s.maxTargetDistance, 10.0f, 500.0f, "%.0f m");
            UITheme::ToggleSwitch("Draw FOV Circle", &s.drawFovCircle);
            UITheme::ColorPickerCard("FOV Circle Color", s.fovCircleColor);
            UITheme::EndSectionCard();

            UITheme::BeginSectionCard("aim_recoil", "RECOIL COMPENSATION & SENSITIVITY");
            UITheme::ToggleSwitch("Recoil Compensation (No Recoil)", &s.recoilCompensation);
            ImGui::SliderFloat("Recoil Strength X", &s.recoilStrengthX, 0.0f, 10.0f, "%.2f");
            ImGui::SliderFloat("Recoil Strength Y", &s.recoilStrengthY, 0.0f, 10.0f, "%.2f");
            ImGui::SliderFloat("Horizontal Sensitivity", &s.horizontalSensitivity, 0.1f, 5.0f, "%.2f");
            ImGui::SliderFloat("Vertical Sensitivity", &s.verticalSensitivity, 0.1f, 5.0f, "%.2f");
            UITheme::EndSectionCard();
        }

        void RenderSilentAimTab() {
            auto& s = g_Settings.silentAim;
            UITheme::BeginSectionCard("sa_main", "SILENT AIM & INTERNAL ANTI-AIM");
            UITheme::ToggleSwitch("Enable Silent Aim", &s.enabled);
            UITheme::HotkeySelector(s.activationKey);
            ImGui::SliderFloat("Silent FOV", &s.fov, 1.0f, 180.0f, "%.1f deg");
            ImGui::SliderFloat("Max Distance", &s.maxDistance, 10.0f, 500.0f, "%.0f m");
            const char* bones[] = { "Head", "Neck", "Chest" };
            ImGui::Combo("Bone Selection", &s.boneSelection, bones, IM_ARRAYSIZE(bones));
            const char* teams[] = { "Enemies Only", "Friendlies Only", "All Players" };
            ImGui::Combo("Team Filter", &s.teamFilter, teams, IM_ARRAYSIZE(teams));
            UITheme::ToggleSwitch("Ignore Teammates", &s.ignoreTeammates);
            UITheme::ToggleSwitch("Ignore Hostage", &s.ignoreHostage);
            UITheme::ToggleSwitch("Visibility Filter", &s.visibilityFilter);
            UITheme::ToggleSwitch("Auto-Fire on Silent Lock", &s.autoFire);
            UITheme::EndSectionCard();

            UITheme::BeginSectionCard("sa_antiaim", "INTERNAL SERVER-SIDE SPINBOT / ANTI-AIM");
            UITheme::ToggleSwitch("Enable Spinbot (Command Angles Only)", &s.spinbotEnabled);
            ImGui::SliderFloat("Spin Speed", &s.spinSpeed, 90.0f, 1800.0f, "%.0f deg/s");
            ImGui::SliderFloat("Pitch Angle", &s.pitchAngle, -89.0f, 89.0f, "%.1f deg");
            UITheme::ToggleSwitch("Jitter Yaw", &s.jitterYaw);
            UITheme::EndSectionCard();
        }

        void RenderEspTab() {
            auto& s = g_Settings.esp;
            UITheme::BeginSectionCard("esp_main", "ESP VISUALS");
            UITheme::ToggleSwitch("Enable Player ESP", &s.enabled);
            UITheme::ToggleSwitch("2D Boxes", &s.boxes2D);
            UITheme::ToggleSwitch("3D Boxes", &s.boxes3D);
            UITheme::ToggleSwitch("Corner Boxes", &s.cornerBoxes);
            UITheme::ToggleSwitch("Skeleton", &s.skeleton);
            UITheme::ToggleSwitch("Player Names", &s.playerNames);
            UITheme::ToggleSwitch("Operator / Role Labels", &s.operatorNames);
            UITheme::ToggleSwitch("Health Bar", &s.healthBar);
            UITheme::ToggleSwitch("Health Text", &s.healthText);
            UITheme::ToggleSwitch("Distance Indicator", &s.distance);
            UITheme::ToggleSwitch("Snaplines", &s.snaplines);
            UITheme::ToggleSwitch("Head Indicators", &s.headIndicators);
            UITheme::ToggleSwitch("Use Visibility Colors", &s.useVisibilityColors);
            UITheme::ToggleSwitch("Use Team Colors", &s.useTeamColors);
            UITheme::EndSectionCard();

            UITheme::BeginSectionCard("esp_style", "ESP DIMENSIONS & COLORS");
            ImGui::SliderFloat("Box Thickness", &s.boxThickness, 1.0f, 5.0f, "%.1f px");
            ImGui::SliderFloat("Skeleton Thickness", &s.skeletonThickness, 1.0f, 5.0f, "%.1f px");
            ImGui::SliderFloat("Max ESP Distance", &s.maxEspDistance, 10.0f, 500.0f, "%.0f m");
            ImGui::SliderFloat("ESP Font Size", &s.espFontSize, 10.0f, 22.0f, "%.0f px");
            UITheme::ColorPickerCard("2D/3D Box Color", s.boxColor);
            UITheme::ColorPickerCard("Corner Box Color", s.cornerBoxColor);
            UITheme::ColorPickerCard("Skeleton Color", s.skeletonColor);
            UITheme::ColorPickerCard("Player Name Color", s.playerNameColor);
            UITheme::ColorPickerCard("Operator Label Color", s.operatorNameColor);
            UITheme::ColorPickerCard("Health Bar Color", s.healthBarColor);
            UITheme::ColorPickerCard("Distance Color", s.distanceColor);
            UITheme::ColorPickerCard("Snapline Color", s.snaplineColor);
            UITheme::ColorPickerCard("Head Indicator Color", s.headIndicatorColor);
            UITheme::EndSectionCard();
        }

        void RenderTeamCheckTab() {
            auto& s = g_Settings.teamCheck;
            UITheme::BeginSectionCard("tc_main", "TEAM IDENTIFICATION & FILTERS");
            UITheme::ToggleSwitch("Enable Team Check", &s.enabled);
            UITheme::ToggleSwitch("Show Enemy Players", &s.enemyFilter);
            UITheme::ToggleSwitch("Show Friendly Players", &s.friendlyFilter);
            UITheme::ColorPickerCard("Enemy Color", s.enemyColor);
            UITheme::ColorPickerCard("Friendly Color", s.friendlyColor);
            UITheme::EndSectionCard();
        }

        void RenderWallCheckTab() {
            auto& s = g_Settings.wallCheck;
            UITheme::BeginSectionCard("wc_main", "WALL / SPOTTED VISIBILITY CHECK");
            UITheme::ToggleSwitch("Enable Wall / Spotted Check", &s.enabled);
            UITheme::ColorPickerCard("Visible Target Color", s.visibleTargetColor);
            UITheme::ColorPickerCard("Occluded Target Color", s.occludedTargetColor);
            UITheme::EndSectionCard();
        }

        void RenderTriggerbotTab() {
            auto& s = g_Settings.triggerbot;
            UITheme::BeginSectionCard("tb_main", "TRIGGERBOT SETTINGS");
            UITheme::ToggleSwitch("Enable Triggerbot", &s.enabled);
            UITheme::HotkeySelector(s.activationKey);
            ImGui::SliderInt("Reaction Delay", &s.reactionDelayMs, 0, 500, "%d ms");
            ImGui::SliderFloat("Max Distance", &s.maxDistance, 10.0f, 300.0f, "%.0f m");
            const char* teams[] = { "Enemies Only", "Friendlies Only", "All Players" };
            ImGui::Combo("Team Filter", &s.teamFilter, teams, IM_ARRAYSIZE(teams));
            UITheme::ToggleSwitch("Ignore Teammates", &s.ignoreTeammates);
            UITheme::ToggleSwitch("Ignore Hostage", &s.ignoreHostage);
            UITheme::ToggleSwitch("Visibility Filter", &s.visibilityFilter);
            UITheme::EndSectionCard();
        }

        void RenderUtilityEspTab() {
            auto& s = g_Settings.utilityEsp;
            UITheme::BeginSectionCard("ut_main", "GADGET & UTILITY ESP");
            UITheme::ToggleSwitch("Enable Utility ESP", &s.enabled);
            UITheme::ToggleSwitch("Grenade Indicators", &s.grenadeIndicators);
            UITheme::ToggleSwitch("Smoke Indicators", &s.smokeIndicators);
            UITheme::ToggleSwitch("Flashbang Indicators", &s.flashbangIndicators);
            UITheme::ToggleSwitch("Explosive Gadget Indicators", &s.explosiveGadgetIndicators);
            UITheme::ToggleSwitch("Deployable Gadget Indicators", &s.deployableGadgetIndicators);
            UITheme::ToggleSwitch("Utility Labels", &s.utilityLabels);
            UITheme::ToggleSwitch("Debug Scan All Gadgets", &s.debugGadgetScan);
            ImGui::SliderFloat("Utility Max Distance", &s.utilityDistance, 10.0f, 250.0f, "%.0f m");
            UITheme::ColorPickerCard("Grenade Color", s.grenadeColor);
            UITheme::ColorPickerCard("Smoke Color", s.smokeColor);
            UITheme::ColorPickerCard("Flashbang Color", s.flashbangColor);
            UITheme::ColorPickerCard("Explosive Color", s.explosiveGadgetColor);
            UITheme::ColorPickerCard("Deployable Color", s.deployableGadgetColor);
            UITheme::EndSectionCard();
        }

        void RenderCameraTab() {
            auto& s = g_Settings.camera;
            UITheme::BeginSectionCard("cam_main", "FIELD OF VIEW (FOV)");
            ImGui::SliderFloat("Camera FOV", &s.cameraFov, 60.0f, 140.0f, "%.0f deg");
            ImGui::Spacing();
            if (ImGui::Button("60 deg", ImVec2(80, 28))) s.cameraFov = 60.0f;
            ImGui::SameLine();
            if (ImGui::Button("75 deg", ImVec2(80, 28))) s.cameraFov = 75.0f;
            ImGui::SameLine();
            if (ImGui::Button("90 deg (Default)", ImVec2(130, 28))) s.cameraFov = 90.0f;
            ImGui::SameLine();
            if (ImGui::Button("110 deg", ImVec2(85, 28))) s.cameraFov = 110.0f;
            ImGui::SameLine();
            if (ImGui::Button("120 deg", ImVec2(85, 28))) s.cameraFov = 120.0f;
            UITheme::EndSectionCard();

            UITheme::BeginSectionCard("cam_viewmodel", "GUN FORWARD / VIEWMODEL FOV");
            UITheme::ToggleSwitch("Enable Gun Forward (Viewmodel FOV)", &s.customWeaponFov);
            ImGui::SliderFloat("Gun Forward Scale", &s.weaponFovScale, 0.75f, 1.60f, "%.2fx");
            ImGui::Spacing();
            if (ImGui::Button("Default (1.00x)", ImVec2(125, 28))) {
                s.customWeaponFov = true;
                s.weaponFovScale = 1.00f;
            }
            ImGui::SameLine();
            if (ImGui::Button("Forward (1.25x)", ImVec2(125, 28))) {
                s.customWeaponFov = true;
                s.weaponFovScale = 1.25f;
            }
            ImGui::SameLine();
            if (ImGui::Button("Max Forward (1.45x)", ImVec2(145, 28))) {
                s.customWeaponFov = true;
                s.weaponFovScale = 1.45f;
            }
            UITheme::EndSectionCard();
        }

        void RenderGlowTab() {
            auto& s = g_Settings.glow;
            UITheme::BeginSectionCard("glow_main", "ENGINE GLOW MANAGER");
            UITheme::ToggleSwitch("Enable Glow", &s.enabled);
            UITheme::ToggleSwitch("Rainbow Glow", &s.rainbowGlow);
            if (s.rainbowGlow) {
                ImGui::SliderFloat("Rainbow Speed", &s.rainbowSpeed, 0.1f, 3.0f, "%.2f Hz");
            }
            ImGui::ColorButton("##GlowPreview", ImVec4(s.glowRed, s.glowGreen, s.glowBlue, s.glowAlpha), ImGuiColorEditFlags_NoTooltip, ImVec2(24, 24));
            ImGui::SameLine();
            ImGui::TextColored(UITheme::TextSecondary, s.rainbowGlow ? "Active Rainbow Color" : "Active Glow Color");
            ImGui::SliderFloat("Glow Red", &s.glowRed, 0.0f, 1.0f, "%.2f");
            ImGui::SliderFloat("Glow Green", &s.glowGreen, 0.0f, 1.0f, "%.2f");
            ImGui::SliderFloat("Glow Blue", &s.glowBlue, 0.0f, 1.0f, "%.2f");
            ImGui::SliderFloat("Glow Alpha", &s.glowAlpha, 0.0f, 1.0f, "%.2f");
            ImGui::SliderFloat("Glow Distance", &s.glowDistance, 10.0f, 300.0f, "%.0f m");
            UITheme::EndSectionCard();
        }

        void RenderMiscTab() {
            auto& s = g_Settings.misc;
            UITheme::BeginSectionCard("misc_main", "CUSTOM CROSSHAIR & INTERFACE");
            UITheme::ToggleSwitch("Custom Crosshair", &s.customCrosshair);
            UITheme::ColorPickerCard("Crosshair Color", s.crosshairColor);
            ImGui::SliderFloat("Crosshair Size", &s.crosshairSize, 2.0f, 40.0f, "%.1f px");
            ImGui::SliderFloat("Crosshair Thickness", &s.crosshairThickness, 1.0f, 8.0f, "%.1f px");
            UITheme::HotkeySelector(s.menuHotkey);
            UITheme::ToggleSwitch("Diagnostic HUD & FPS", &s.fpsDisplay);
            ImGui::SliderFloat("Interface Scaling", &s.interfaceScaling, 0.8f, 1.5f, "%.2fx");
            UITheme::EndSectionCard();
        }
    } // namespace

    void Render() {
        if (!g_IsOpen) return;

        ImGui::SetNextWindowSize(ImVec2(1060.0f * g_Settings.misc.interfaceScaling, 680.0f * g_Settings.misc.interfaceScaling), ImGuiCond_FirstUseEver);
        ImGui::SetNextWindowSizeConstraints(ImVec2(860.0f, 540.0f), ImVec2(1600.0f, 1050.0f));

        ImGuiWindowFlags flags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoScrollbar;
        if (!ImGui::Begin("##SiegeThrowbackMain", nullptr, flags)) {
            ImGui::End();
            return;
        }

        ImVec2 winPos = ImGui::GetWindowPos();
        ImVec2 winSize = ImGui::GetWindowSize();
        ImDrawList* dl = ImGui::GetWindowDrawList();

        constexpr float topBarH = 44.0f;
        constexpr float sidebarW = 205.0f;
        constexpr float bottomBarH = 42.0f;

        // 1. Top Header Bar
        dl->AddRectFilled(winPos, ImVec2(winPos.x + winSize.x, winPos.y + topBarH), ImGui::ColorConvertFloat4ToU32(UITheme::BgSidebar));
        dl->AddLine(ImVec2(winPos.x, winPos.y + topBarH), ImVec2(winPos.x + winSize.x, winPos.y + topBarH), ImGui::ColorConvertFloat4ToU32(UITheme::BorderSubtle));

        ImGui::SetCursorPos(ImVec2(16.0f, 13.0f));
        ImGui::TextColored(UITheme::TextPrimary, "SIEGE THROWBACK");
        ImGui::SameLine(0.0f, 6.0f);
        ImGui::TextColored(UITheme::AccentRed, "INTERNAL");

        ImGui::SetCursorPos(ImVec2(winSize.x - 190.0f, 9.0f));
        if (ImGui::Button("Hide Menu [INS]", ImVec2(174.0f, 26.0f))) {
            g_IsOpen = false;
        }

        // 2. Left Navigation Sidebar
        float bodyY = topBarH;
        float bodyH = winSize.y - topBarH - bottomBarH;
        dl->AddRectFilled(ImVec2(winPos.x, winPos.y + bodyY), ImVec2(winPos.x + sidebarW, winPos.y + bodyY + bodyH), ImGui::ColorConvertFloat4ToU32(UITheme::BgSidebar));
        dl->AddLine(ImVec2(winPos.x + sidebarW, winPos.y + bodyY), ImVec2(winPos.x + sidebarW, winPos.y + bodyY + bodyH), ImGui::ColorConvertFloat4ToU32(UITheme::BorderSubtle));

        ImGui::SetCursorPos(ImVec2(8.0f, bodyY + 10.0f));
        ImGui::BeginChild("##SidebarNav", ImVec2(sidebarW - 16.0f, bodyH - 20.0f), false);
        for (int i = 0; i < 11; ++i) {
            if (UITheme::NavButton(kTabNames[i], g_ActiveTab == i)) {
                g_ActiveTab = i;
            }
        }
        ImGui::EndChild();

        // 3. Main Content Panel
        ImGui::SetCursorPos(ImVec2(sidebarW + 14.0f, bodyY + 12.0f));
        ImGui::BeginChild("##MainContent", ImVec2(winSize.x - sidebarW - 28.0f, bodyH - 24.0f), false);
        switch (g_ActiveTab) {
        case 0:  RenderHomeTab(); break;
        case 1:  RenderAimbotTab(); break;
        case 2:  RenderSilentAimTab(); break;
        case 3:  RenderEspTab(); break;
        case 4:  RenderTeamCheckTab(); break;
        case 5:  RenderWallCheckTab(); break;
        case 6:  RenderTriggerbotTab(); break;
        case 7:  RenderUtilityEspTab(); break;
        case 8:  RenderCameraTab(); break;
        case 9:  RenderGlowTab(); break;
        case 10: RenderMiscTab(); break;
        }
        ImGui::EndChild();

        // 4. Bottom Action Bar
        float botY = winSize.y - bottomBarH;
        dl->AddRectFilled(ImVec2(winPos.x, winPos.y + botY), ImVec2(winPos.x + winSize.x, winPos.y + winSize.y), ImGui::ColorConvertFloat4ToU32(UITheme::BgSidebar));
        dl->AddLine(ImVec2(winPos.x, winPos.y + botY), ImVec2(winPos.x + winSize.x, winPos.y + botY), ImGui::ColorConvertFloat4ToU32(UITheme::BorderSubtle));

        ImGui::SetCursorPos(ImVec2(14.0f, botY + 8.0f));
        ImGui::TextColored(UITheme::TextSecondary, "Profile:");
        ImGui::SameLine();
        ImGui::SetNextItemWidth(120.0f);
        static int profIdx = 0;
        if (ImGui::Combo("##ProfileCombo", &profIdx, kProfileNames, IM_ARRAYSIZE(kProfileNames))) {
            g_Settings.activeProfile = kProfileNames[profIdx];
            snprintf(g_StatusToast, sizeof(g_StatusToast), "Switched to profile '%s'", g_Settings.activeProfile.c_str());
        }

        ImGui::SameLine(0.0f, 16.0f);
        ImGui::TextColored(UITheme::TextMuted, "%s", g_StatusToast);

        ImGui::SetCursorPos(ImVec2(winSize.x - 320.0f, botY + 7.0f));
        if (ImGui::Button("Apply", ImVec2(96.0f, 28.0f))) {
            snprintf(g_StatusToast, sizeof(g_StatusToast), "Settings applied to active session");
        }
        ImGui::SameLine();
        if (ImGui::Button("Reset", ImVec2(96.0f, 28.0f))) {
            g_Settings.ResetAllToDefaults();
            snprintf(g_StatusToast, sizeof(g_StatusToast), "Reset all settings to defaults");
        }
        ImGui::SameLine();
        if (ImGui::Button("Save", ImVec2(96.0f, 28.0f))) {
            snprintf(g_StatusToast, sizeof(g_StatusToast), "Profile '%s' saved", g_Settings.activeProfile.c_str());
        }

        ImGui::End();
    }

} // namespace MenuUI