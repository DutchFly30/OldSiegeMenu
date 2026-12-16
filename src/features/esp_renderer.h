#pragma once
#include "../core/math_types.h"

namespace EspRenderer {
    bool WorldToScreen(const Vec3& world, const CameraViewData& cam, float screenW, float screenH, Vec2& outScreen);
    void RenderBackgroundVisuals(float screenW, float screenH);
}
