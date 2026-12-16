#pragma once
#include <string>
#include <vector>
#include <cstdint>
#include "../core/math_types.h"

struct GameEntityInfo {
    uintptr_t address = 0;
    std::string name;
    int health = 100;
    bool isFriendly = false;
    bool isVisible = false;
    Vec3 feetPos{};
    Vec3 headPos{};
};

namespace InternalFeatures {
    void Tick();
    CameraViewData ReadLiveRenderCamera();
    std::vector<GameEntityInfo> GetEntities();
}
