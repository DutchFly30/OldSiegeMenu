#pragma once
#include <cmath>
#include <cstdint>
#include <algorithm>

struct Vec2 {
    float x = 0.0f;
    float y = 0.0f;
};

struct Vec3 {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;

    Vec3 operator+(const Vec3& o) const { return { x + o.x, y + o.y, z + o.z }; }
    Vec3 operator-(const Vec3& o) const { return { x - o.x, y - o.y, z - o.z }; }
    Vec3 operator*(float s) const { return { x * s, y * s, z * s }; }

    float Dot(const Vec3& o) const { return x * o.x + y * o.y + z * o.z; }
    float Length() const { return std::sqrt(x * x + y * y + z * z); }
    float DistanceTo(const Vec3& o) const { return (*this - o).Length(); }
};

struct Vec4Color {
    float r = 0.85f;
    float g = 0.15f;
    float b = 0.22f;
    float a = 1.0f;

    Vec4Color() = default;
    Vec4Color(uint8_t r8, uint8_t g8, uint8_t b8, uint8_t a8 = 255)
        : r(r8 / 255.0f), g(g8 / 255.0f), b(b8 / 255.0f), a(a8 / 255.0f) {}

    uint32_t ToImU32() const {
        uint32_t ir = static_cast<uint32_t>(std::clamp(r, 0.0f, 1.0f) * 255.0f);
        uint32_t ig = static_cast<uint32_t>(std::clamp(g, 0.0f, 1.0f) * 255.0f);
        uint32_t ib = static_cast<uint32_t>(std::clamp(b, 0.0f, 1.0f) * 255.0f);
        uint32_t ia = static_cast<uint32_t>(std::clamp(a, 0.0f, 1.0f) * 255.0f);
        return (ia << 24) | (ib << 16) | (ig << 8) | ir;
    }
};

struct CameraViewData {
    bool valid = false;
    Vec3 right{ 1, 0, 0 };
    Vec3 up{ 0, 0, 1 };
    Vec3 forward{ 0, 1, 0 };
    Vec3 translation{ 0, 0, 0 };
    float fovX = 1.0f;
    float fovY = 0.5625f;
};
