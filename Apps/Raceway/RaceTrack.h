#pragma once

#include <EACPModels/EACPModels.h>

#include <algorithm>
#include <concepts>
#include <optional>

namespace RacewayDemo
{
using namespace EACPModels;

// A number that changes smoothly around a loop, both its slope and its bend
// continuous: evenly spaced samples, the first following the last after
// `period`. Any x is wrapped into the loop.
class LoopCurve
{
public:
    LoopCurve() = default;
    LoopCurve(Vector<double> samplesToUse, double periodToUse);

    double at(double x) const;
    double rateAt(double x) const;
    double bendAt(double x) const;

    int size() const { return samples.size(); }

private:
    struct Place
    {
        int start = 0;
        int end = 0;
        double share = 0.0;
    };

    Place placeOf(double x) const;

    Vector<double> samples;
    Vector<double> bends;
    double period = 1.0;
    double step = 1.0;
};

// x wrapped into [0, period).
double wrapped(double x, double period);

// 0 up to `from`, 1 past `to`, and eased at both ends between them.
template <std::floating_point Number>
Number smoothStep(Number from, Number to, Number value)
{
    auto share = std::clamp((value - from) / (to - from), Number {0}, Number {1});
    return share * share * (Number {3} - Number {2} * share);
}

// One entry of the circuit's `racewayLayout`.
struct TrackPoint
{
    Vec3 position;
    float leftWidth = 6.f;
    float rightWidth = 6.f;
    // Radians, positive raising the left edge.
    float bank = 0.f;
    // Where the rubber lies, metres to the left of the centre line.
    std::optional<float> racingLine {};
};

// A place on the road surface and the directions there. Curvature is positive
// in a left turn, and like the slope (positive uphill) it is the centre
// line's; the tangent is that of the lane at `lateral`.
struct TrackSpot
{
    Vec3 position;
    Vec3 tangent {0.f, 0.f, 1.f};
    Vec3 left {1.f, 0.f, 0.f};
    Vec3 up {0.f, 1.f, 0.f};
    float leftWidth = 6.f;
    float rightWidth = 6.f;
    float bank = 0.f;
    float slope = 0.f;
    float curvature = 0.f;
    // Metres from the start line, in [0, lap length), and metres to the left
    // of the centre line.
    double distance = 0.0;
    float lateral = 0.f;

    // How far past the nearer road edge this is, negative on the road.
    float pastEdge() const;
};

struct TrackPlace
{
    double distance = 0.0;
    float lateral = 0.f;
    // Above the road surface.
    float height = 0.f;
};

// A stretch that keeps turning one way, in race order from the start line.
struct TrackCorner
{
    double start = 0.0;
    double apex = 0.0;
    double end = 0.0;
    // The tightest radius of the centre line, and the turn in radians.
    float radius = 0.f;
    float turn = 0.f;
    bool turnsLeft = false;
};

// The road as one smooth closed ribbon: no kinks in heading, height, bank or
// width between the points it was made from. Distances are metres along the
// centre line from the start line and wrap at the lap's end.
class RaceTrack
{
public:
    // At least four points in race direction, the last leading to the first.
    explicit RaceTrack(const Vector<TrackPoint>& points, int startLine = 0);

    double getLength() const { return length; }
    const Vector<TrackCorner>& getCorners() const { return corners; }

    TrackSpot at(double distance, float lateral = 0.f) const;

    // Where the rubber lies, metres to the left of the centre line; none for a
    // road whose points do not all say.
    std::optional<double> racingLineAt(double distance) const;

    // The place under or over a point, looked for near a known distance, or
    // around the whole lap.
    TrackPlace locate(const Vec3& point, double nearDistance) const;
    TrackPlace locate(const Vec3& point) const;

private:
    void findCorners();

    LoopCurve x;
    LoopCurve y;
    LoopCurve z;
    LoopCurve leftWidth;
    LoopCurve rightWidth;
    LoopCurve bank;
    LoopCurve racingLine;
    bool hasRacingLine = false;
    double length = 1.0;
    Vector<TrackCorner> corners;
};

// From the `racewayLayout` extras of the model's `Track` node; none when the
// model has no usable layout.
std::optional<RaceTrack> findRaceTrack(const Model& model);
} // namespace RacewayDemo
