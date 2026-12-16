#include "esp_renderer.h"
#include "internal_features.h"
#include "../core/settings.h"
#include "imgui.h"
#include <cmath>
#include <cstdio>
#include <algorithm>

namespace EspRenderer {

    bool WorldToScreen(const Vec3& world, const CameraViewData& cam, float screenW, float screenH, Vec2& outScreen) {
        if (!cam.valid || cam.up.z <= 0.02f || cam.fovX <= 0.01f || cam.fovY <= 0.01f || screenW <= 1.0f || screenH <= 1.0f) {
            return false;
        }

        Vec3 delta = world - cam.translation;
        Vec3 viewForward = cam.invertForward ? (cam.forward * -1.0f) : cam.forward;

        float x = delta.Dot(cam.right);
        float y = delta.Dot(cam.up);
        float z = delta.Dot(viewForward);

        if (z < 0.15f) return false;

        float sx = (screenW * 0.5f) * (1.0f + (x / cam.fovX) / z);
        float sy = (screenH * 0.5f) * (1.0f - (y / cam.fovY) / z);

        if (!std::isfinite(sx) || !std::isfinite(sy)) return false;

        outScreen.x = sx;
        outScreen.y = sy;
        return true;
    }

    static void DrawCornerBox(ImDrawList* dl, float x, float y, float w, float h, ImU32 col, float thickness) {
        float lw = w * 0.25f;
        float lh = h * 0.25f;
        dl->AddLine({ x, y }, { x + lw, y }, col, thickness);
        dl->AddLine({ x, y }, { x, y + lh }, col, thickness);
        dl->AddLine({ x + w, y }, { x + w - lw, y }, col, thickness);
        dl->AddLine({ x + w, y }, { x + w, y + lh }, col, thickness);
        dl->AddLine({ x, y + h }, { x + lw, y + h }, col, thickness);
        dl->AddLine({ x, y + h }, { x, y + h - lh }, col, thickness);
        dl->AddLine({ x + w, y + h }, { x + w - lw, y + h }, col, thickness);
        dl->AddLine({ x + w, y + h }, { x + w, y + h - lh }, col, thickness);
    }

    static void Draw3DBox(ImDrawList* dl, const Vec3 corners[8], const CameraViewData& cam, float screenW, float screenH, ImU32 col, float thickness) {
        Vec2 p[8]{};
        for (int i = 0; i < 8; ++i) {
            if (!WorldToScreen(corners[i], cam, screenW, screenH, p[i])) return;
        }
        constexpr int edges[12][2] = {
            {0,1}, {1,2}, {2,3}, {3,0},
            {4,5}, {5,6}, {6,7}, {7,4},
            {0,4}, {1,5}, {2,6}, {3,7}
        };
        for (const auto& e : edges) {
            dl->AddLine({ p[e[0]].x, p[e[0]].y }, { p[e[1]].x, p[e[1]].y }, col, thickness);
        }
    }

    void RenderBackgroundVisuals(float screenW, float screenH) {
        ImDrawList* dl = ImGui::GetBackgroundDrawList();
        if (!dl || screenW <= 1.0f || screenH <= 1.0f) return;

        const Vec2 center{ screenW * 0.5f, screenH * 0.5f };

        // 1. Custom Crosshair
        if (g_Settings.misc.customCrosshair) {
            ImU32 chCol = g_Settings.misc.crosshairColor.ToImU32();
            float sz = g_Settings.misc.crosshairSize;
            float th = g_Settings.misc.crosshairThickness;
            dl->AddLine({ center.x - sz, center.y }, { center.x - 3.0f, center.y }, chCol, th);
            dl->AddLine({ center.x + 3.0f, center.y }, { center.x + sz, center.y }, chCol, th);
            dl->AddLine({ center.x, center.y - sz }, { center.x, center.y - 3.0f }, chCol, th);
            dl->AddLine({ center.x, center.y + 3.0f }, { center.x, center.y + sz }, chCol, th);
        }

        // 2. Aimbot FOV Circle
        if (g_Settings.aimbot.enabled && g_Settings.aimbot.drawFovCircle) {
            float radiusPx = (g_Settings.aimbot.fov / 90.0f) * (screenH * 0.5f);
            dl->AddCircle(ImVec2(center.x, center.y), radiusPx, g_Settings.aimbot.fovCircleColor.ToImU32(), 64, 1.5f);
        }

        CameraViewData cam = InternalFeatures::ReadLiveRenderCamera(screenW, screenH);
        const auto entities = InternalFeatures::GetEntities();
        const auto gadgets = InternalFeatures::GetGadgets();
        const auto diag = InternalFeatures::GetDiagnostics();

        // 3. Top-Left Diagnostic HUD
        if (g_Settings.misc.fpsDisplay) {
            char hudText[256];
            double vFovDeg = cam.valid ? (std::atan(cam.fovY) * 2.0 * (180.0 / 3.14159265358979323846)) : 0.0;
            snprintf(hudText, sizeof(hudText),
                "SIEGE THROWBACK INTERNAL | %.0f FPS | %s | vFOV: %.1f deg | Players: %d (Skel: %d) | Gadgets: %d",
                ImGui::GetIO().Framerate,
                diag.cameraSource.c_str(),
                vFovDeg,
                diag.entityCount,
                diag.skeletonCount,
                diag.gadgetCount);

            ImVec2 textSz = ImGui::CalcTextSize(hudText);
            dl->AddRectFilled(ImVec2(12.0f, 10.0f), ImVec2(24.0f + textSz.x, 18.0f + textSz.y), IM_COL32(12, 14, 20, 195), 4.0f);
            dl->AddText(ImVec2(18.0f, 14.0f), cam.valid ? IM_COL32(110, 231, 183, 255) : IM_COL32(251, 191, 36, 255), hudText);
        }

        if (!cam.valid) return;

        // 4. Utility / Gadget ESP
        if (g_Settings.utilityEsp.enabled || g_Settings.utilityEsp.debugGadgetScan) {
            for (const auto& g : gadgets) {
                if (!g_Settings.utilityEsp.debugGadgetScan && g_Settings.teamCheck.enabled) {
                    if (g.isEnemy && !g_Settings.teamCheck.enemyFilter) continue;
                    if (!g.isEnemy && !g_Settings.teamCheck.friendlyFilter) continue;
                }

                float dist = cam.translation.DistanceTo(g.worldPos);
                if (dist < 0.25f || dist > g_Settings.utilityEsp.utilityDistance) continue;

                Vec2 sp{};
                if (!WorldToScreen(g.worldPos, cam, screenW, screenH, sp)) continue;
                if (sp.x < -50.0f || sp.x > screenW + 50.0f || sp.y < -50.0f || sp.y > screenH + 50.0f) continue;

                Vec4Color col = g_Settings.utilityEsp.deployableGadgetColor;
                if (g.type == UtilityType::Grenade) col = g_Settings.utilityEsp.grenadeColor;
                else if (g.type == UtilityType::Smoke) col = g_Settings.utilityEsp.smokeColor;
                else if (g.type == UtilityType::Flashbang) col = g_Settings.utilityEsp.flashbangColor;
                else if (g.type == UtilityType::Explosive) col = g_Settings.utilityEsp.explosiveGadgetColor;

                ImU32 imCol = col.ToImU32();
                dl->AddCircle(ImVec2(sp.x, sp.y), 6.0f, IM_COL32(8, 10, 14, 220), 16, 2.5f);
                dl->AddCircle(ImVec2(sp.x, sp.y), 6.0f, imCol, 16, 1.5f);
                dl->AddCircleFilled(ImVec2(sp.x, sp.y), 2.0f, imCol);

                if (g_Settings.utilityEsp.utilityLabels) {
                    char gBuf[64];
                    if (g.remainingFuse > 0.05f) {
                        snprintf(gBuf, sizeof(gBuf), "%s (%.1fs) [%.0fm]", g.label.c_str(), g.remainingFuse, dist);
                    }
                    else {
                        snprintf(gBuf, sizeof(gBuf), "%s [%.0fm]", g.label.c_str(), dist);
                    }
                    dl->AddText(ImVec2(sp.x + 9.0f, sp.y - 7.0f), imCol, gBuf);
                }
            }
        }

        // 5. Player ESP
        if (!g_Settings.esp.enabled) return;

        const ImU32 outlineCol = IM_COL32(8, 10, 14, 215);
        const ImU32 skelCol = g_Settings.esp.skeletonColor.ToImU32();
        ImFont* font = ImGui::GetFont();
        const float fontSize = std::clamp(g_Settings.esp.espFontSize, 10.0f, 22.0f);

        for (const auto& ent : entities) {
            if (ent.health <= 0) continue;
            if (g_Settings.teamCheck.enabled && !ent.isHostage) {
                if (ent.isFriendly && !g_Settings.teamCheck.friendlyFilter) continue;
                if (!ent.isFriendly && !g_Settings.teamCheck.enemyFilter) continue;
            }

            float dist = cam.translation.DistanceTo(ent.feetPos);
            if (dist < 0.25f || dist > g_Settings.esp.maxEspDistance) continue;

            Vec2 feet2D{}, headTop2D{}, headCenter2D{};
            bool feetVis = WorldToScreen(ent.feetPos, cam, screenW, screenH, feet2D);
            bool topVis = WorldToScreen(ent.headTopPos, cam, screenW, screenH, headTop2D);
            if (!feetVis && !topVis) continue;

            if (!feetVis) feet2D = { headTop2D.x, screenH + 20.0f };
            if (!topVis) headTop2D = { feet2D.x, -20.0f };

            if ((feet2D.x < -180.0f || feet2D.x > screenW + 180.0f) &&
                (headTop2D.x < -180.0f || headTop2D.x > screenW + 180.0f)) {
                continue;
            }

            if (!WorldToScreen(ent.headPos, cam, screenW, screenH, headCenter2D)) {
                headCenter2D = headTop2D;
            }

            float boxH = std::max(4.0f, feet2D.y - headTop2D.y);
            float centerX = (headTop2D.x + feet2D.x) * 0.5f;

            float boxW = boxH * 0.48f;
            Vec2 sLeft{}, sRight{};
            if (WorldToScreen(ent.pelvisPos - cam.right * 0.36f, cam, screenW, screenH, sLeft) &&
                WorldToScreen(ent.pelvisPos + cam.right * 0.36f, cam, screenW, screenH, sRight)) {
                float projectedW = std::fabs(sRight.x - sLeft.x);
                if (projectedW >= 3.0f && projectedW <= screenW) {
                    boxW = projectedW;
                }
            }

            float boxX = centerX - boxW * 0.5f;
            float boxY = headTop2D.y;

            ImU32 activeBoxCol = g_Settings.esp.boxColor.ToImU32();
            if (ent.isHostage) {
                activeBoxCol = IM_COL32(56, 189, 248, 255); // Lichtblauw voor Hostage
            }
            else if (g_Settings.esp.useVisibilityColors && g_Settings.wallCheck.enabled) {
                activeBoxCol = ent.isVisible
                    ? g_Settings.wallCheck.visibleTargetColor.ToImU32()
                    : g_Settings.wallCheck.occludedTargetColor.ToImU32();
            }
            else if (g_Settings.esp.useTeamColors && g_Settings.teamCheck.enabled) {
                activeBoxCol = ent.isFriendly
                    ? g_Settings.teamCheck.friendlyColor.ToImU32()
                    : g_Settings.teamCheck.enemyColor.ToImU32();
            }

            if (g_Settings.esp.snaplines) {
                dl->AddLine({ center.x, screenH }, { centerX, feet2D.y }, g_Settings.esp.snaplineColor.ToImU32(), 1.2f);
            }

            if (g_Settings.esp.boxes2D && !g_Settings.esp.cornerBoxes) {
                dl->AddRect({ boxX, boxY }, { boxX + boxW, boxY + boxH }, outlineCol, 0.0f, 0, g_Settings.esp.boxThickness + 1.4f);
                dl->AddRect({ boxX, boxY }, { boxX + boxW, boxY + boxH }, activeBoxCol, 0.0f, 0, g_Settings.esp.boxThickness);
            }

            if (g_Settings.esp.cornerBoxes) {
                ImU32 cCol = (g_Settings.esp.useTeamColors || g_Settings.esp.useVisibilityColors || ent.isHostage)
                    ? activeBoxCol
                    : g_Settings.esp.cornerBoxColor.ToImU32();
                DrawCornerBox(dl, boxX, boxY, boxW, boxH, outlineCol, g_Settings.esp.boxThickness + 1.4f);
                DrawCornerBox(dl, boxX, boxY, boxW, boxH, cCol, g_Settings.esp.boxThickness);
            }

            if (g_Settings.esp.boxes3D) {
                Draw3DBox(dl, ent.box3DCorners, cam, screenW, screenH, outlineCol, g_Settings.esp.boxThickness + 1.2f);
                Draw3DBox(dl, ent.box3DCorners, cam, screenW, screenH, activeBoxCol, g_Settings.esp.boxThickness);
            }

            if (g_Settings.esp.skeleton) {
                for (const auto& seg : ent.skeletonSegments) {
                    Vec2 sa{}, sb{};
                    if (WorldToScreen(seg.first, cam, screenW, screenH, sa) &&
                        WorldToScreen(seg.second, cam, screenW, screenH, sb)) {
                        dl->AddLine({ sa.x, sa.y }, { sb.x, sb.y }, outlineCol, g_Settings.esp.skeletonThickness + 1.1f);
                        dl->AddLine({ sa.x, sa.y }, { sb.x, sb.y }, skelCol, g_Settings.esp.skeletonThickness);
                    }
                }
            }

            if (g_Settings.esp.headIndicators) {
                float headRadius = std::clamp(boxH * 0.085f, 2.5f, 16.0f);
                Vec2 headEdge{};
                if (WorldToScreen(ent.headPos + cam.right * 0.105f, cam, screenW, screenH, headEdge)) {
                    float dx = headEdge.x - headCenter2D.x;
                    float dy = headEdge.y - headCenter2D.y;
                    float projR = std::sqrt(dx * dx + dy * dy);
                    if (projR >= 1.5f && projR <= 48.0f) headRadius = projR;
                }
                dl->AddCircle(ImVec2(headCenter2D.x, headCenter2D.y), headRadius, outlineCol, 20, 2.2f);
                dl->AddCircle(ImVec2(headCenter2D.x, headCenter2D.y), headRadius, g_Settings.esp.headIndicatorColor.ToImU32(), 20, 1.3f);
            }

            if (g_Settings.esp.healthBar) {
                float maxHp = ent.isHostage ? 200.0f : 100.0f;
                float hpRatio = std::clamp(ent.health / maxHp, 0.0f, 1.0f);
                float barX = boxX - 6.0f;
                dl->AddRectFilled({ barX - 1.0f, boxY - 1.0f }, { barX + 4.0f, boxY + boxH + 1.0f }, IM_COL32(12, 14, 18, 200));
                dl->AddRectFilled({ barX, boxY + boxH * (1.0f - hpRatio) }, { barX + 3.0f, boxY + boxH }, g_Settings.esp.healthBarColor.ToImU32());
            }

            float topLabelY = boxY - 4.0f;
            if (g_Settings.esp.operatorNames && !ent.operatorName.empty()) {
                ImVec2 sz = font->CalcTextSizeA(fontSize, FLT_MAX, 0.0f, ent.operatorName.c_str());
                topLabelY -= sz.y;
                ImU32 opCol = ent.isHostage ? IM_COL32(56, 189, 248, 255) : g_Settings.esp.operatorNameColor.ToImU32();
                dl->AddText(font, fontSize, ImVec2(centerX - sz.x * 0.5f + 1.0f, topLabelY + 1.0f), outlineCol, ent.operatorName.c_str());
                dl->AddText(font, fontSize, ImVec2(centerX - sz.x * 0.5f, topLabelY), opCol, ent.operatorName.c_str());
                topLabelY -= 2.0f;
            }
            if (g_Settings.esp.playerNames && !ent.name.empty()) {
                ImVec2 sz = font->CalcTextSizeA(fontSize, FLT_MAX, 0.0f, ent.name.c_str());
                topLabelY -= sz.y;
                dl->AddText(font, fontSize, ImVec2(centerX - sz.x * 0.5f + 1.0f, topLabelY + 1.0f), outlineCol, ent.name.c_str());
                dl->AddText(font, fontSize, ImVec2(centerX - sz.x * 0.5f, topLabelY), g_Settings.esp.playerNameColor.ToImU32(), ent.name.c_str());
            }

            float bottomLabelY = boxY + boxH + 3.0f;
            if (g_Settings.esp.healthText) {
                char hpBuf[24];
                snprintf(hpBuf, sizeof(hpBuf), "%d HP", ent.health);
                ImVec2 sz = font->CalcTextSizeA(fontSize, FLT_MAX, 0.0f, hpBuf);
                dl->AddText(font, fontSize, ImVec2(centerX - sz.x * 0.5f + 1.0f, bottomLabelY + 1.0f), outlineCol, hpBuf);
                dl->AddText(font, fontSize, ImVec2(centerX - sz.x * 0.5f, bottomLabelY), g_Settings.esp.healthTextColor.ToImU32(), hpBuf);
                bottomLabelY += sz.y + 1.0f;
            }
            if (g_Settings.esp.distance) {
                char distBuf[32];
                snprintf(distBuf, sizeof(distBuf), "[%.1fm]", dist);
                ImVec2 sz = font->CalcTextSizeA(fontSize, FLT_MAX, 0.0f, distBuf);
                dl->AddText(font, fontSize, ImVec2(centerX - sz.x * 0.5f + 1.0f, bottomLabelY + 1.0f), outlineCol, distBuf);
                dl->AddText(font, fontSize, ImVec2(centerX - sz.x * 0.5f, bottomLabelY), g_Settings.esp.distanceColor.ToImU32(), distBuf);
            }
        }
    }

} // namespace EspRenderer