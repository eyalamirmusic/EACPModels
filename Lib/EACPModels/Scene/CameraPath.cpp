#include "CameraPath.h"

#include <algorithm>
#include <cmath>

namespace EACPModels
{
namespace
{
constexpr auto shortestSpan = 1e-4f;

struct Span4
{
    // Seconds from the previous stop to `from`, from `from` to `to` and from
    // `to` to the next.
    float before = 1.f;
    float between = 1.f;
    float after = 1.f;
    float amount = 0.f;
};

template <typename Value>
Value hermite(const Value& previous,
              const Value& from,
              const Value& to,
              const Value& next,
              const Span4& span)
{
    auto startSlope =
        (to - previous) * (span.between / (span.before + span.between));
    auto endSlope = (next - from) * (span.between / (span.between + span.after));

    auto t = span.amount;
    auto t2 = t * t;
    auto t3 = t2 * t;
    return from * (2.f * t3 - 3.f * t2 + 1.f) + startSlope * (t3 - 2.f * t2 + t)
           + to * (3.f * t2 - 2.f * t3) + endSlope * (t3 - t2);
}
} // namespace

SceneCamera cameraLookingAt(const Vec3& eye,
                            const Vec3& target,
                            float verticalFov,
                            float nearPlane,
                            float farPlane)
{
    auto towards = normalize(target - eye);
    auto up =
        std::abs(towards.y) > 0.999f ? Vec3 {0.f, 0.f, -1.f} : Vec3 {0.f, 1.f, 0.f};
    return {Mat4::lookAt(eye, target, up), eye, verticalFov, nearPlane, farPlane};
}

float depthOf(const SceneCamera& camera, const Vec3& point)
{
    return dot(point - camera.eye, camera.forward());
}

CameraStop CameraPath::at(float seconds) const
{
    auto count = static_cast<int>(stops.size());

    if (count == 0)
        return {};

    if (count == 1 || duration <= 0.f)
        return stops[0];

    auto time = seconds - std::floor(seconds / duration) * duration;
    auto next = 0;

    while (next < count && stops[next].seconds <= time)
        ++next;

    auto stopAt = [&](int index) -> const CameraStop&
    { return stops[(index + count) % count]; };

    auto secondsBetween = [&](int first)
    {
        auto gap = stopAt(first + 1).seconds - stopAt(first).seconds;
        return std::max(gap > 0.f ? gap : gap + duration, shortestSpan);
    };

    const auto& from = stopAt(next - 1);
    const auto& to = stopAt(next);
    auto sinceFrom = time - from.seconds;

    if (sinceFrom < 0.f)
        sinceFrom += duration;

    auto span = Span4 {.before = secondsBetween(next - 2),
                       .between = secondsBetween(next - 1),
                       .after = secondsBetween(next)};
    span.amount = std::clamp(sinceFrom / span.between, 0.f, 1.f);

    auto through = [&](auto CameraStop::* member)
    {
        return hermite(stopAt(next - 2).*member,
                       from.*member,
                       to.*member,
                       stopAt(next + 1).*member,
                       span);
    };

    return {.seconds = time,
            .eye = through(&CameraStop::eye),
            .target = through(&CameraStop::target),
            .focus = through(&CameraStop::focus),
            .verticalFov = through(&CameraStop::verticalFov)};
}
} // namespace EACPModels
