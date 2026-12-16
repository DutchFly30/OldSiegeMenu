#include "esp_renderer.h"
#include "internal_features.h"
#include "../core/settings.h"
#include "imgui.h"
#include <cmath>
#include <cstdio>
#include <algorithm>

namespace EspRenderer {

bool WorldToScreen(const Vec3& world, const CameraViewData& cam, float screenW, float screenH, Vec2& outScreen) {
    if (!cam.valid || cam.up.z <= 0.02f || cam.fovX <= 0.01f || cam.fovY <= 0.01f) {
        return false;
    }

    Vec3 delta = world - cam.translation;
    float x = delta.Dot(cam.right);
    float y = delta.Dot(cam.up);
    float z = delta.Dot(cam.forward);

    if (z <= 0.1f) return false;

    outScreen.x = (screenW * 0.5f) * (1.0f + (x / cam.fovX) / z);
    outScreen.y = (screenH * 0.5f) * (1.0f - (y / cam.fovY) / z);
    return true;
}

static void DrawCornerBox(ImDrawList* dl, float x, float y, float w, float h, ImU32 col, float thickness) {
    float lw = w * 0.25f;
    float lh = h * 0.25f;
    // Top-left
    dl->AddLine({ x, y }, { x + lw, y }, col, thickness);
    dl->AddLine({ x, y }, { x, y + lh }, col, thickness);
    // Top-right
    dl->AddLine({ x + w, y }, { x + w - lw, y }, col, thickness);
    dl->AddLine({ x + w, y }, { x + w, y + lh }, col, thickness);
    // Bottom-left
    dl->AddLine({ x, y + h }, { x + lw, y + h }, col, thickness);
    dl->AddLine({ x, y + h }, { x, y + h - lh }, col, thickness);
    // Bottom-right
    dl->AddLine({ x + w, y + h }, { x + w - lw, y + h }, col, thickness);
    dl->AddLine({ x + w, y + h }, { x + w, y + h - lh }, col, thickness);
}

void RenderBackgroundVisuals(float screenW, float screenH) {
    ImDrawList* dl = ImGui::GetBackgroundDrawList();
    if (!dl) return;

    const Vec2 center{ screenW * 0.5f, screenH * 0.5f };

    // 1. Custom Crosshair
    if (g_Settings.misc.customCrosshair) {
        ImU32 chCol = g_Settings.misc.crosshairColor.ToImU32();
        float sz = g_Settings.misc.crosshairSize;
        float th = g_Settings.misc.crosshairThickness;
        dl->AddLine({ center.x - sz, center.y }, { center.x + sz, center.y }, chCol, th);
        dl->AddLine({ center.x, center.y - sz }, { center.x, center.y + sz }, chCol, th);
    }

    // 2. Aimbot FOV Circle
    if (g_Settings.aimbot.enabled && g_Settings.aimbot.drawFovCircle) {
        float radiusPx = (g_Settings.aimbot.fov / 90.0f) * (screenH * 0.5f);
        dl->AddCircle(ImVec2(center.x, center.y), radiusPx, g_Settings.aimbot.fovCircleColor.ToImU32(), 64, 1.5f);
    }

    // 3. FPS Counter
    if (g_Settings.misc.fpsDisplay) {
        char fpsText[64];
        snprintf(fpsText, sizeof(fpsText), "SIEGE THROWBACK INTERNAL | %.0f FPS", ImGui::GetIO().Framerate);
        dl->AddText(ImVec2(14.0f, 12.0f), g_Settings.esp.playerNameColor.ToImU32(), fpsText);
    }

    // 4. Player ESP (gesynchroniseerd met dezelfde Present frame — nul wobble)
    if (!g_Settings.esp.enabled) return;

    CameraViewData cam = InternalFeatures::ReadLiveRenderCamera();
    if (!cam.valid) return;

    const auto entities = InternalFeatures::GetEntities();
    for (const auto& ent : entities) {
        if (ent.health <= 0) continue;
        if (g_Settings.teamCheck.enabled) {
            if (ent.isFriendly && !g_Settings.teamCheck.friendlyFilter) continue;
            if (!ent.isFriendly && !g_Settings.teamCheck.enemyFilter) continue;
        }

        float dist = cam.translation.DistanceTo(ent.feetPos);
        if (dist > g_Settings.esp.maxEspDistance) continue;

        Vec2 feet2D, head2D;
        if (!WorldToScreen(ent.feetPos, cam, screenW, screenH, feet2D)) continue;
        if (!WorldToScreen(ent.headPos, cam, screenW, screenH, head2D)) continue;

        float boxH = std::abs(feet2D.y - head2D.y);
        if (boxH < 4.0f) continue;
        float boxW = boxH * 0.52f;
        float boxX = head2D.x - boxW * 0.5f;
        float boxY = head2D.y;

        ImU32 activeBoxCol = g_Settings.esp.boxColor.ToImU32();
        if (g_Settings.esp.useVisibilityColors && g_Settings.wallCheck.enabled) {
            activeBoxCol = ent.isVisible
                ? g_Settings.wallCheck.visibleTargetColor.ToImU32()
                : g_Settings.wallCheck.occludedTargetColor.ToImU32();
        } else if (g_Settings.esp.useTeamColors && g_Settings.teamCheck.enabled) {
            activeBoxCol = ent.isFriendly
                ? g_Settings.teamCheck.friendlyColor.ToImU32()
                : g_Settings.teamCheck.enemyColor.ToImU32();
        }

        if (g_Settings.esp.boxes2D) {
            dl->AddRect({ boxX, boxY }, { boxX + boxW, boxY + boxH }, activeBoxCol, 0.0f, 0, g_Settings.esp.boxThickness);
        }
        if (g_Settings.esp.cornerBoxes) {
            DrawCornerBox(dl, boxX, boxY, boxW, boxH, g_Settings.esp.cornerBoxColor.ToImU32(), g_Settings.esp.boxThickness);
        }
        if (g_Settings.esp.headIndicators) {
            dl->AddCircle(ImVec2(head2D.x, head2D.y), boxW * 0.14f, g_Settings.esp.headIndicatorColor.ToImU32(), 16, 1.5f);
        }
        if (g_Settings.esp.healthBar) {
            float hpRatio = std::clamp(ent.health / 100.0f, 0.0f, 1.0f);
            float barX = boxX - 5.0f;
            dl->AddRectFilled({ barX - 1.0f, boxY - 1.0f }, { barX + 3.0f, boxY + boxH + 1.0f }, IM_COL32(13, 15, 18, 200));
            dl->AddRectFilled({ barX, boxY + boxH * (1.0f - hpRatio) }, { barX + 2.0f, boxY + boxH }, g_Settings.esp.healthBarColor.ToImU32());
        }
        if (g_Settings.esp.snaplines) {
            dl->AddLine({ center.x, screenH }, { feet2D.x, feet2D.y }, g_Settings.esp.snaplineColor.ToImU32(), 1.0f);
        }
        if (g_Settings.esp.playerNames && !ent.name.empty()) {
            dl->AddText(ImVec2(boxX, boxY - 16.0f), g_Settings.esp.playerNameColor.ToImU32(), ent.name.c_str());
        }
        if (g_Settings.esp.distance) {
            char distBuf[32];
            snprintf(distBuf, sizeof(distBuf), "[%.0fm]", dist);
            dl->AddText(ImVec2(boxX, boxY + boxH + 2.0f), g_Settings.esp.distanceColor.ToImU32(), distBuf);
        }
    }
}

} // namespace EspRenderer
