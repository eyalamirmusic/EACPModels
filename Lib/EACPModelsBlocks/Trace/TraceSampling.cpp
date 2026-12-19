#include "TraceSampling.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace EACPModels::Blocks
{
namespace
{
constexpr auto twoPi = 2.f * std::numbers::pi_v<float>;
constexpr auto quarterPi = 0.25f * std::numbers::pi_v<float>;
constexpr std::uint32_t pixelPrime = 9781u;
constexpr std::uint32_t samplePrime = 6271u;
constexpr std::uint32_t framePrime = 26699u;
constexpr std::uint32_t streamPrime = 104729u;

using eacp::Maths::dot;

float signOf(float value)
{
    return value >= 0.f ? 1.f : -1.f;
}

// The point at turn u on the unit circle. The angle stays within [-pi, pi],
// the only range where WGSL bounds the error of sin and cos.
Vec2 pointOnCircle(float u)
{
    auto angle = (u - 0.5f) * twoPi;
    return {-std::cos(angle), -std::sin(angle)};
}

GPU::Float2 pointOnCircle(const GPU::Float& u)
{
    using namespace eacp::GPU;

    auto angle = (u - 0.5f) * twoPi;
    return float2(-cos(angle), -sin(angle));
}
} // namespace

std::uint32_t traceHash(std::uint32_t value)
{
    auto state = value * 747796405u + 2891336453u;
    auto word = ((state >> ((state >> 28u) + 4u)) ^ state) * 277803737u;
    return (word >> 22u) ^ word;
}

GPU::UInt traceHash(const GPU::UInt& value)
{
    auto state = value * 747796405u + 2891336453u;
    auto word = ((state >> ((state >> 28u) + 4u)) ^ state) * 277803737u;
    return (word >> 22u) ^ word;
}

float traceUnitFloat(std::uint32_t bits)
{
    return static_cast<float>(bits >> 8u) * (1.f / 16777216.f);
}

GPU::Float traceUnitFloat(const GPU::UInt& bits)
{
    return GPU::toFloat(bits >> 8u) * (1.f / 16777216.f);
}

TraceRandomPair traceRandomPair(std::uint32_t pixel,
                                std::uint32_t sample,
                                std::uint32_t frame,
                                std::uint32_t stream)
{
    auto seed = traceHash(pixel * pixelPrime + sample * samplePrime
                          + frame * framePrime + stream * streamPrime);
    return {traceUnitFloat(seed), traceUnitFloat(traceHash(seed))};
}

ShaderRandomPair traceRandomPair(const GPU::UInt& pixel,
                                 const GPU::UInt& sample,
                                 const GPU::UInt& frame,
                                 unsigned stream)
{
    auto mixed = pixel * pixelPrime + sample * samplePrime + frame * framePrime;
    auto seed = traceHash(stream == 0u ? mixed : mixed + stream * streamPrime);
    return {traceUnitFloat(seed), traceUnitFloat(traceHash(seed))};
}

Vec3 TangentFrame::toWorld(const Vec3& local) const
{
    return tangent * local.x + bitangent * local.y + normal * local.z;
}

Vec3 TangentFrame::toLocal(const Vec3& world) const
{
    return {dot(world, tangent), dot(world, bitangent), dot(world, normal)};
}

TangentFrame tangentFrameOf(const Vec3& n)
{
    auto sign = signOf(n.z);
    auto a = -1.f / (sign + n.z);
    auto b = n.x * n.y * a;
    return {{1.f + sign * n.x * n.x * a, sign * b, -sign * n.x},
            {b, sign + n.y * n.y * a, -n.y},
            n};
}

GPU::Float3 ShaderTangentFrame::toWorld(const GPU::Float3& local) const
{
    return tangent * local.x() + bitangent * local.y() + normal * local.z();
}

GPU::Float3 ShaderTangentFrame::toLocal(const GPU::Float3& world) const
{
    using namespace eacp::GPU;
    return float3(dot(world, tangent), dot(world, bitangent), dot(world, normal));
}

ShaderTangentFrame tangentFrameOf(const GPU::Float3& n)
{
    using namespace eacp::GPU;

    auto sign = select(n.z() >= 0.f, 1.f, -1.f);
    auto a = -1.f / (sign + n.z());
    auto b = n.x() * n.y() * a;
    return {float3(1.f + sign * n.x() * n.x() * a, sign * b, -sign * n.x()),
            float3(b, sign + n.y() * n.y() * a, -n.y()),
            n};
}

Vec3 sampleCosineHemisphere(float u1, float u2)
{
    auto radius = std::sqrt(u1);
    auto circle = pointOnCircle(u2);
    auto lift = std::sqrt(std::max(1.f - u1, 0.f));
    return {radius * circle.x, radius * circle.y, lift};
}

GPU::Float3 sampleCosineHemisphere(const GPU::Float& u1, const GPU::Float& u2)
{
    using namespace eacp::GPU;

    auto radius = sqrt(u1);
    auto circle = pointOnCircle(u2);
    auto lift = sqrt(max(1.f - u1, 0.f));
    return float3(radius * circle.x(), radius * circle.y(), lift);
}

Vec3 sampleGgxVisibleNormal(const Vec3& viewLocal, float alpha, float u1, float u2)
{
    auto stretched =
        normalize(Vec3 {alpha * viewLocal.x, alpha * viewLocal.y, viewLocal.z});
    auto lengthSquared = stretched.x * stretched.x + stretched.y * stretched.y;
    auto t1 = lengthSquared > 0.f ? Vec3 {-stretched.y, stretched.x, 0.f}
                                        * (1.f / std::sqrt(lengthSquared))
                                  : Vec3 {1.f, 0.f, 0.f};
    auto t2 = cross(stretched, t1);

    auto radius = std::sqrt(u1);
    auto circle = pointOnCircle(u2);
    auto p1 = radius * circle.x;
    auto p2 = radius * circle.y;
    auto blend = 0.5f * (1.f + stretched.z);
    p2 = (1.f - blend) * std::sqrt(std::max(1.f - p1 * p1, 0.f)) + blend * p2;

    auto lift = std::sqrt(std::max(1.f - p1 * p1 - p2 * p2, 0.f));
    auto normal = t1 * p1 + t2 * p2 + stretched * lift;
    return normalize(
        Vec3 {alpha * normal.x, alpha * normal.y, std::max(normal.z, 1e-6f)});
}

GPU::Float3 sampleGgxVisibleNormal(const GPU::Float3& viewLocal,
                                   const GPU::Float& alpha,
                                   const GPU::Float& u1,
                                   const GPU::Float& u2)
{
    using namespace eacp::GPU;

    auto stretched = normalize(
        float3(alpha * viewLocal.x(), alpha * viewLocal.y(), viewLocal.z()));
    auto lengthSquared =
        stretched.x() * stretched.x() + stretched.y() * stretched.y();
    auto inverseLength = rsqrt(max(lengthSquared, 1e-20f));
    auto t1 = select(
        lengthSquared > 0.f,
        float3(-stretched.y() * inverseLength, stretched.x() * inverseLength, 0.f),
        float3(alpha * 0.f + 1.f, 0.f, 0.f));
    auto t2 = cross(stretched, t1);

    auto radius = sqrt(u1);
    auto circle = pointOnCircle(u2);
    auto p1 = radius * circle.x();
    auto blend = 0.5f * (1.f + stretched.z());
    auto p2 = (1.f - blend) * sqrt(max(1.f - p1 * p1, 0.f))
              + blend * (radius * circle.y());

    auto lift = sqrt(max(1.f - p1 * p1 - p2 * p2, 0.f));
    auto normal = t1 * p1 + t2 * p2 + stretched * lift;
    return normalize(
        float3(alpha * normal.x(), alpha * normal.y(), max(normal.z(), 1e-6f)));
}

Vec3 sampleUniformCone(float cosMax, float u1, float u2)
{
    auto cosine = 1.f - u1 * (1.f - cosMax);
    auto sine = std::sqrt(std::max(1.f - cosine * cosine, 0.f));
    auto circle = pointOnCircle(u2);
    return {sine * circle.x, sine * circle.y, cosine};
}

GPU::Float3 sampleUniformCone(const GPU::Float& cosMax,
                              const GPU::Float& u1,
                              const GPU::Float& u2)
{
    using namespace eacp::GPU;

    auto cosine = 1.f - u1 * (1.f - cosMax);
    auto sine = sqrt(max(1.f - cosine * cosine, 0.f));
    auto circle = pointOnCircle(u2);
    return float3(sine * circle.x(), sine * circle.y(), cosine);
}

Vec2 sampleConcentricDisk(float u1, float u2)
{
    auto a = u1 * 2.f - 1.f;
    auto b = u2 * 2.f - 1.f;

    if (a == 0.f && b == 0.f)
        return {0.f, 0.f};

    auto alongA = std::abs(a) > std::abs(b);
    auto radius = alongA ? a : b;
    auto angle =
        alongA ? quarterPi * (b / a) : 2.f * quarterPi - quarterPi * (a / b);
    return {radius * std::cos(angle), radius * std::sin(angle)};
}

GPU::Float2 sampleConcentricDisk(const GPU::Float& u1, const GPU::Float& u2)
{
    using namespace eacp::GPU;

    auto a = u1 * 2.f - 1.f;
    auto b = u2 * 2.f - 1.f;
    auto alongA = abs(a) > abs(b);
    auto safeA = select(abs(a) > 1e-12f, a, 1e-12f);
    auto safeB = select(abs(b) > 1e-12f, b, 1e-12f);
    auto radius = select(alongA, a, b);
    auto angle = select(
        alongA, (b / safeA) * quarterPi, 2.f * quarterPi - (a / safeB) * quarterPi);
    return float2(radius * cos(angle), radius * sin(angle));
}

Vec3 reflectAbout(const Vec3& incoming, const Vec3& normal)
{
    return incoming - normal * (2.f * dot(incoming, normal));
}
} // namespace EACPModels::Blocks
