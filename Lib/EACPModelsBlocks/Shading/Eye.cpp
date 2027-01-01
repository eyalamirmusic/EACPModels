#include "Eye.h"

#include <algorithm>
#include <cmath>

namespace EACPModels::Blocks
{
namespace
{
constexpr auto smallestEyeLength = 1e-5f;

// Each term once for float and GPU::Float: the unqualified calls find the
// standard functions for one and the shader's for the other.
template <typename Scalar>
Scalar clampedEyeTerm(const Scalar& value, float low, float high)
{
    using std::max;
    using std::min;
    return min(max(value, low), high);
}

template <typename Scalar>
Scalar smoothEyeStep(const Scalar& value)
{
    auto along = clampedEyeTerm(value, 0.f, 1.f);
    return along * along * (3.f - 2.f * along);
}

template <typename Scalar>
struct PlaceOnIris final
{
    // In iris radii, held at the edge past it.
    Scalar x;
    Scalar y;
    // 1 over the iris, 0 an edgeWidth past it.
    Scalar presence;
};

template <typename Scalar>
PlaceOnIris<Scalar> placeOnIris(const IrisShapeTerms<Scalar>& shape,
                                const Scalar& u,
                                const Scalar& v)
{
    using std::max;
    using std::sqrt;

    auto radius = max(shape.radius, smallestEyeLength);
    auto x = u / radius;
    auto y = v / radius;
    auto distance = sqrt(x * x + y * y);
    auto held = max(distance, 1.f);
    auto past = (distance - 1.f) / max(shape.edgeWidth, smallestEyeLength);
    return {x / held, y / held, 1.f - smoothEyeStep<Scalar>(past)};
}

// The offset over the view direction's x and y.
template <typename Scalar>
Scalar irisRefractionScale(const IrisShapeTerms<Scalar>& shape,
                           const Scalar& presence,
                           const Scalar& viewX,
                           const Scalar& viewY)
{
    using std::max;
    using std::sqrt;

    auto index = max(shape.indexOfRefraction, 1.f);
    auto sineSquared =
        clampedEyeTerm<Scalar>(viewX * viewX + viewY * viewY, 0.f, 1.f);
    auto cosine = sqrt(max(index * index - sineSquared, smallestEyeLength));
    return -presence * shape.chamberDepth * shape.radius / cosine;
}

template <typename Scalar>
Scalar limbalDarkeningOf(const LimbalRingTerms<Scalar>& ring, const Scalar& distance)
{
    using std::abs;
    using std::max;

    auto away = abs(distance - ring.radius) / max(ring.width, smallestEyeLength);
    auto darkness = 1.f - smoothEyeStep<Scalar>(away);
    return 1.f - darkness * clampedEyeTerm(ring.strength, 0.f, 1.f);
}

template <typename Scalar>
Scalar irisCausticOf(const PlaceOnIris<Scalar>& place,
                     const Scalar& lightX,
                     const Scalar& lightY,
                     const Scalar& strength)
{
    auto towardsLight = place.x * lightX + place.y * lightY;
    return 1.f - towardsLight * place.presence * clampedEyeTerm(strength, 0.f, 1.f);
}
} // namespace

Vec2 irisRefraction(const IrisShape& shape, const Vec2& fromCentre, const Vec3& view)
{
    auto place = placeOnIris(shape, fromCentre.x, fromCentre.y);
    auto scale = irisRefractionScale(shape, place.presence, view.x, view.y);
    return {view.x * scale, view.y * scale};
}

GPU::Float2 irisRefraction(const IrisShapeValues& shape,
                           const GPU::Float2& fromCentre,
                           const GPU::Float3& view)
{
    auto place = placeOnIris<GPU::Float>(shape, fromCentre.x(), fromCentre.y());
    auto scale =
        irisRefractionScale<GPU::Float>(shape, place.presence, view.x(), view.y());
    return GPU::float2(view.x() * scale, view.y() * scale);
}

float limbalDarkening(const LimbalRing& ring, float distance)
{
    return limbalDarkeningOf(ring, distance);
}

GPU::Float limbalDarkening(const LimbalRingValues& ring, const GPU::Float& distance)
{
    return limbalDarkeningOf(ring, distance);
}

float irisCaustic(const IrisShape& shape,
                  const Vec2& fromCentre,
                  const Vec3& light,
                  float strength)
{
    auto place = placeOnIris(shape, fromCentre.x, fromCentre.y);
    return irisCausticOf(place, light.x, light.y, strength);
}

GPU::Float irisCaustic(const IrisShapeValues& shape,
                       const GPU::Float2& fromCentre,
                       const GPU::Float3& light,
                       const GPU::Float& strength)
{
    auto place = placeOnIris<GPU::Float>(shape, fromCentre.x(), fromCentre.y());
    return irisCausticOf<GPU::Float>(place, light.x(), light.y(), strength);
}
} // namespace EACPModels::Blocks
