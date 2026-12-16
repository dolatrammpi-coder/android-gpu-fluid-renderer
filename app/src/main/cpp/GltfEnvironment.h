#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

namespace gltfenvironment {
struct Level {
    int width = 0, height = 0;
    std::vector<float> rgb;
};

inline float unsignedMiniFloat(uint32_t bits, unsigned mantissaBits) {
    const uint32_t exponent = bits >> mantissaBits;
    const uint32_t mantissa = bits & ((1u << mantissaBits) - 1u);
    if (exponent == 31u) return mantissa ? 0.0f : 65504.0f;
    if (exponent == 0u) return std::ldexp(float(mantissa), 1 - 15 - int(mantissaBits));
    return std::ldexp(1.0f + float(mantissa) / float(1u << mantissaBits), int(exponent) - 15);
}
inline float halfFloat(uint16_t bits) {
    const float value = unsignedMiniFloat(uint32_t(bits & 0x7fffu), 10);
    return bits & 0x8000u ? -value : value;
}
inline uint32_t u32(const unsigned char* p) {
    return uint32_t(p[0]) | uint32_t(p[1]) << 8u | uint32_t(p[2]) << 16u | uint32_t(p[3]) << 24u;
}

// KTX cubemap face order and coordinates are OpenGL's +X,-X,+Y,-Y,+Z,-Z.
inline std::array<float, 3> sampleCube(const std::array<std::vector<float>, 6>& faces,
                                    int side, float x, float y, float z) {
    const float ax = std::fabs(x), ay = std::fabs(y), az = std::fabs(z);
    int face; float s, t, major;
    if (ax >= ay && ax >= az) {
        face = x >= 0 ? 0 : 1; s = x >= 0 ? -z : z; t = -y; major = ax;
    } else if (ay >= az) {
        face = y >= 0 ? 2 : 3; s = x; t = y >= 0 ? z : -z; major = ay;
    } else {
        face = z >= 0 ? 4 : 5; s = z >= 0 ? x : -x; t = -y; major = az;
    }
    const float px = (s / major * 0.5f + 0.5f) * float(side) - 0.5f;
    const float py = (t / major * 0.5f + 0.5f) * float(side) - 0.5f;
    const int ix = int(std::floor(px)), iy = int(std::floor(py));
    const int x0 = std::clamp(ix, 0, side - 1), x1 = std::clamp(ix + 1, 0, side - 1);
    const int y0 = std::clamp(iy, 0, side - 1), y1 = std::clamp(iy + 1, 0, side - 1);
    const float fx = px - float(ix), fy = py - float(iy);
    const auto& data = faces[size_t(face)];
    std::array<float, 3> result{};
    for (int c = 0; c < 3; ++c) {
        auto at = [&](int a, int b) { return data[(size_t(b) * size_t(side) + size_t(a)) * 3u + size_t(c)]; };
        result[size_t(c)] = ((1 - fx) * at(x0, y0) + fx * at(x1, y0)) * (1 - fy) +
                            ((1 - fx) * at(x0, y1) + fx * at(x1, y1)) * fy;
    }
    return result;
}

inline bool loadKtxCube(const std::string& path, std::vector<Level>& levels, std::string& error) {
    const auto fail = [&](const std::string& reason) { error = path + ": " + reason; return false; };
    std::ifstream stream(path, std::ios::binary | std::ios::ate);
    if (!stream) return fail("Cannot open KTX environment");
    const auto size = stream.tellg();
    if (size < 64 || size > 256 * 1024 * 1024) return fail("Invalid/oversized KTX file");
    stream.seekg(0);
    std::vector<unsigned char> data(static_cast<size_t>(size));
    if (!stream.read(reinterpret_cast<char*>(data.data()), size)) return fail("Cannot read KTX environment");
    static const unsigned char magic[12] = {0xab, 'K', 'T', 'X', ' ', '1', '1', 0xbb, 0x0d, 0x0a, 0x1a, 0x0a};
    if (std::memcmp(data.data(), magic, 12) || u32(data.data() + 12) != 0x04030201u)
        return fail("Expected little-endian KTX1 cubemap");
    const uint32_t type = u32(data.data() + 16), format = u32(data.data() + 24), internal = u32(data.data() + 28);
    const uint32_t width = u32(data.data() + 36), height = u32(data.data() + 40);
    const uint32_t depth = u32(data.data() + 44), arrays = u32(data.data() + 48), faceCount = u32(data.data() + 52);
    const uint32_t mipCount = std::max(1u, u32(data.data() + 56)), kv = u32(data.data() + 60);
    if (!width || width > 2048 || width != height || depth || arrays || faceCount != 6 || mipCount > 12)
        return fail("Unsupported KTX cubemap dimensions");
    // Earlier phone packages wrote R11F_G11F_B10F in glType as well as
    // glInternalFormat (0x8c3a), and typeSize=1. Recognize that exact legacy
    // encoding; valid KTX uses UNSIGNED_INT_10F_11F_11F_REV (0x8c3b).
    const bool packed = internal == 0x8c3au && (type == 0x8c3bu || type == 0x8c3au);
    const int channels = format == 0x1907u ? 3 : format == 0x1908u ? 4 : 0;
    const int componentSize = type == 0x1401u ? 1 : type == 0x140bu ? 2 : type == 0x1406u ? 4 : 0;
    if (!packed && (!channels || !componentSize)) return fail("Unsupported KTX pixel encoding");
    if (kv > data.size() - 64) return fail("Invalid KTX metadata length");
    size_t offset = 64u + size_t(kv);
    levels.clear();
    for (uint32_t mip = 0; mip < mipCount; ++mip) {
        if (offset > data.size() || data.size() - offset < 4) return fail("Truncated KTX mip header");
        const uint32_t imageSize = u32(data.data() + offset); offset += 4;
        const int side = int(std::max(1u, width >> mip));
        const size_t rowBytes = packed ? size_t(side) * 4u :
            (size_t(side * channels * componentSize) + 3u) & ~size_t(3u);
        if (size_t(imageSize) < rowBytes * size_t(side)) return fail("Truncated KTX cubemap face");
        std::array<std::vector<float>, 6> faces;
        for (auto& face : faces) {
            if (offset > data.size() || size_t(imageSize) > data.size() - offset)
                return fail("KTX face exceeds file length");
            face.resize(size_t(side) * size_t(side) * 3u);
            for (int y = 0; y < side; ++y) for (int x = 0; x < side; ++x) {
                const unsigned char* pixel = data.data() + offset + size_t(y) * rowBytes +
                    size_t(x) * (packed ? 4u : size_t(channels * componentSize));
                const size_t dst = (size_t(y) * size_t(side) + size_t(x)) * 3u;
                if (packed) {
                    const uint32_t packedValue = u32(pixel);
                    face[dst] = unsignedMiniFloat(packedValue & 0x7ffu, 6);
                    face[dst + 1] = unsignedMiniFloat((packedValue >> 11u) & 0x7ffu, 6);
                    face[dst + 2] = unsignedMiniFloat((packedValue >> 22u) & 0x3ffu, 5);
                } else for (int c = 0; c < 3; ++c) {
                    float value = 0;
                    if (type == 0x1401u) value = float(pixel[c]) / 255.0f;
                    else if (type == 0x140bu) value = halfFloat(uint16_t(pixel[c * 2]) | uint16_t(pixel[c * 2 + 1]) << 8u);
                    else std::memcpy(&value, pixel + size_t(c) * 4u, 4);
                    face[dst + size_t(c)] = std::isfinite(value) ? std::clamp(value, 0.0f, 65504.0f) : 0.0f;
                }
            }
            offset += (size_t(imageSize) + 3u) & ~size_t(3u);
        }
        Level level;
        level.width = side * 4; level.height = side * 2;
        level.rgb.resize(size_t(level.width) * size_t(level.height) * 3u);
        constexpr float pi = 3.14159265358979323846f;
        for (int y = 0; y < level.height; ++y) {
            const float latitude = (0.5f - (float(y) + 0.5f) / float(level.height)) * pi;
            const float cy = std::sin(latitude), radius = std::cos(latitude);
            for (int x = 0; x < level.width; ++x) {
                const float longitude = ((float(x) + 0.5f) / float(level.width) - 0.5f) * 2.0f * pi;
                const auto color = sampleCube(faces, side, std::cos(longitude) * radius, cy, std::sin(longitude) * radius);
                const size_t dst = (size_t(y) * size_t(level.width) + size_t(x)) * 3u;
                std::copy(color.begin(), color.end(), level.rgb.begin() + dst);
            }
        }
        levels.push_back(std::move(level));
    }
    return true;
}
} // namespace gltfenvironment
