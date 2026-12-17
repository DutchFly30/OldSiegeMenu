#pragma once
#include <string>
#include <vector>
#include <utility>
#include <cstdint>
#include "../core/math_types.h"

enum class UtilityType : int {
    Grenade = 0,
    Smoke = 1,
    Flashbang = 2,
    Explosive = 3,
    Deployable = 4
};

struct GameEntityInfo {
    uintptr_t entityAddress = 0;
    uintptr_t pawnAddress = 0;
    std::string name;
    std::string operatorName;
    int health = 100;
    int teamId = -1;
    bool isFriendly = false;
    bool isHostage = false;
    bool isBot = false;
    bool isVisible = true;
    bool hasRealSkeleton = false;
    Vec3 feetPos{};
    Vec3 headPos{};
    Vec3 headTopPos{};
    Vec3 neckPos{};
    Vec3 chestPos{};
    Vec3 pelvisPos{};
    std::vector<std::pair<Vec3, Vec3>> skeletonSegments;
    Vec3 box3DCorners[8]{};
};

struct GameGadgetInfo {
    uintptr_t address = 0;
    std::string label;
    UtilityType type = UtilityType::Deployable;
    Vec3 worldPos{};
    bool isEnemy = true;
    bool isVisible = true;
    bool isArmed = true;
    float remainingFuse = 0.0f;
};

struct InternalDiagnostics {
    bool attached = true;
    bool cameraValid = false;
    std::string cameraSource = "Zoeken naar camera...";
    int entityCount = 0;
    int skeletonCount = 0;
    int gadgetCount = 0;
    int localTeam = -1;
};

namespace InternalFeatures {
    void Initialize();
    void Tick(float screenW, float screenH);

    CameraViewData ReadLiveRenderCamera(float screenW = 1920.0f, float screenH = 1080.0f);
    std::vector<GameEntityInfo> GetEntities(const CameraViewData* camHint = nullptr);
    std::vector<GameGadgetInfo> GetGadgets();

    const CameraViewData& GetCachedCamera();
    const std::vector<GameEntityInfo>& GetCachedEntities();
    const std::vector<GameGadgetInfo>& GetCachedGadgets();

    void GetActiveGlowColor(float& outR, float& outG, float& outB);
    InternalDiagnostics GetDiagnostics();
}