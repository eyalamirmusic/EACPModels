#include "RaceTrack.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace RacewayDemo
{
namespace
{
constexpr auto sampleSpacing = 2.0;

// The second derivatives of the closed cubic spline through values that stand
// `steps` apart, steps[i] being the way from value i to the next. Each sweep
// takes the error down by half or better.
Vector<double> splineBends(const Vector<double>& values, const Vector<double>& steps)
{
    constexpr auto sweeps = 48;
    auto count = values.size();
    auto bends = Vector<double> {};
    bends.resize(count, 0.0);

    for (int sweep = 0; sweep < sweeps; ++sweep)
    {
        for (int i = 0; i < count; ++i)
        {
            auto before = i > 0 ? i - 1 : count - 1;
            auto after = i + 1 < count ? i + 1 : 0;
            auto stepIn = steps[before];
            auto stepOut = steps[i];
            auto turn = (values[after] - values[i]) / stepOut
                        - (values[i] - values[before]) / stepIn;
            bends[i] = (6.0 * turn - stepIn * bends[before] - stepOut * bends[after])
                       / (2.0 * (stepIn + stepOut));
        }
    }

    return bends;
}

struct SplineSpan
{
    double start = 0.0;
    double end = 0.0;
    double startBend = 0.0;
    double endBend = 0.0;
    double step = 1.0;

    double at(double share) const
    {
        auto rest = 1.0 - share;
        return rest * start + share * end
               + step * step / 6.0
                     * ((rest * rest * rest - rest) * startBend
                        + (share * share * share - share) * endBend);
    }
};

using Channel = double (*)(const TrackPoint&);

constexpr auto channelCount = 7;
constexpr auto channels = Array<Channel, channelCount> {
    [](const TrackPoint& point) -> double { return point.position.x; },
    [](const TrackPoint& point) -> double { return point.position.y; },
    [](const TrackPoint& point) -> double { return point.position.z; },
    [](const TrackPoint& point) -> double { return point.leftWidth; },
    [](const TrackPoint& point) -> double { return point.rightWidth; },
    [](const TrackPoint& point) -> double { return point.bank; },
    [](const TrackPoint& point) -> double
    { return point.racingLine.value_or(0.f); }};

// The points with the start line first, and without any that repeat the one
// before.
Vector<TrackPoint> fromStartLine(const Vector<TrackPoint>& points, int startLine)
{
    constexpr auto nearest = 0.05f;
    auto count = points.size();
    auto ordered = Vector<TrackPoint> {};

    for (int i = 0; i < count; ++i)
    {
        const auto& point = points[((startLine + i) % count + count) % count];

        if (ordered.empty()
            || length(point.position - ordered.back().position) > nearest)
            ordered.add(point);
    }

    while (ordered.size() > 1
           && length(ordered.back().position - ordered.front().position) <= nearest)
        ordered.removeAt(ordered.size() - 1);

    return ordered;
}

// The same points moved to stand evenly along the smooth line through them.
struct EvenPoints
{
    Array<Vector<double>, channelCount> values;
    double length = 0.0;
};

EvenPoints evenlySpaced(const Vector<TrackPoint>& points)
{
    constexpr auto piecesPerSpan = 32;
    auto count = points.size();
    auto steps = Vector<double> {};

    for (int i = 0; i < count; ++i)
        steps.add(length(points[(i + 1) % count].position - points[i].position));

    auto values = Array<Vector<double>, channelCount> {};
    auto bends = Array<Vector<double>, channelCount> {};

    for (int channel = 0; channel < channels.size(); ++channel)
    {
        for (const auto& point: points)
            values[channel].add(channels[channel](point));

        bends[channel] = splineBends(values[channel], steps);
    }

    auto valueAt = [&](int channel, int index, double share)
    {
        auto next = (index + 1) % count;
        auto span = SplineSpan {.start = values[channel][index],
                                .end = values[channel][next],
                                .startBend = bends[channel][index],
                                .endBend = bends[channel][next],
                                .step = steps[index]};
        return span.at(share);
    };

    auto placeAt = [&](int piece)
    {
        auto index = piece / piecesPerSpan % count;
        auto share = static_cast<double>(piece % piecesPerSpan) / piecesPerSpan;
        return Array<double, 3> {valueAt(0, index, share),
                                 valueAt(1, index, share),
                                 valueAt(2, index, share)};
    };

    auto travelled = Vector<double> {0.0};
    auto last = placeAt(0);

    for (int piece = 1; piece <= count * piecesPerSpan; ++piece)
    {
        auto place = placeAt(piece);
        travelled.add(travelled.back()
                      + std::hypot(place[0] - last[0],
                                   place[1] - last[1],
                                   place[2] - last[2]));
        last = place;
    }

    auto even = EvenPoints {};
    even.length = travelled.back();
    auto samples =
        std::max(8, static_cast<int>(std::round(even.length / sampleSpacing)));
    auto piece = 0;

    for (int i = 0; i < samples; ++i)
    {
        auto target = even.length * i / samples;

        while (travelled[piece + 1] < target)
            ++piece;

        auto within =
            (target - travelled[piece]) / (travelled[piece + 1] - travelled[piece]);
        auto along = (piece + within) / piecesPerSpan;
        auto index = std::min(static_cast<int>(along), count - 1);

        for (int channel = 0; channel < channels.size(); ++channel)
            even.values[channel].add(valueAt(channel, index, along - index));
    }

    return even;
}

std::optional<TrackPoint> trackPointFrom(const Miro::Json::Value& json)
{
    if (!json.isArray())
        return std::nullopt;

    auto numbers = Vector<float> {};

    for (const auto& element: json.asArray())
        if (element.isNumber())
            numbers.add(static_cast<float>(element.asNumber()));

    if (numbers.size() < 3)
        return std::nullopt;

    auto number = [&](int index, float other)
    { return index < numbers.size() ? numbers[index] : other; };

    auto point = TrackPoint {};
    point.position = {number(0, 0.f), number(1, 0.f), number(2, 0.f)};
    point.leftWidth = number(3, point.leftWidth);
    point.rightWidth = number(4, point.rightWidth);
    point.bank = number(5, point.bank);
    return point;
}
} // namespace

double wrapped(double x, double period)
{
    auto rest = std::fmod(x, period);
    rest = rest < 0.0 ? rest + period : rest;
    return rest < period ? rest : 0.0;
}

LoopCurve::LoopCurve(Vector<double> samplesToUse, double periodToUse)
    : samples(std::move(samplesToUse))
    , period(periodToUse)
    , step(periodToUse / std::max(samples.size(), 1))
{
    auto steps = Vector<double> {};
    steps.resize(samples.size(), step);
    bends = splineBends(samples, steps);
}

LoopCurve::Place LoopCurve::placeOf(double x) const
{
    auto along = wrapped(x, period) / step;
    auto start = std::min(static_cast<int>(along), samples.size() - 1);
    auto end = start + 1 < samples.size() ? start + 1 : 0;
    return {start, end, along - start};
}

double LoopCurve::at(double x) const
{
    if (samples.empty())
        return 0.0;

    auto place = placeOf(x);
    return SplineSpan {.start = samples[place.start],
                       .end = samples[place.end],
                       .startBend = bends[place.start],
                       .endBend = bends[place.end],
                       .step = step}
        .at(place.share);
}

double LoopCurve::rateAt(double x) const
{
    if (samples.empty())
        return 0.0;

    auto place = placeOf(x);
    auto rest = 1.0 - place.share;
    return (samples[place.end] - samples[place.start]) / step
           + step / 6.0
                 * ((3.0 * place.share * place.share - 1.0) * bends[place.end]
                    - (3.0 * rest * rest - 1.0) * bends[place.start]);
}

double LoopCurve::bendAt(double x) const
{
    if (samples.empty())
        return 0.0;

    auto place = placeOf(x);
    return std::lerp(bends[place.start], bends[place.end], place.share);
}

float TrackSpot::pastEdge() const
{
    return std::max(lateral - leftWidth, -lateral - rightWidth);
}

RaceTrack::RaceTrack(const Vector<TrackPoint>& points, int startLine)
{
    auto even = evenlySpaced(fromStartLine(points, startLine));
    length = even.length;
    x = {std::move(even.values[0]), length};
    y = {std::move(even.values[1]), length};
    z = {std::move(even.values[2]), length};
    leftWidth = {std::move(even.values[3]), length};
    rightWidth = {std::move(even.values[4]), length};
    bank = {std::move(even.values[5]), length};
    racingLine = {std::move(even.values[6]), length};
    hasRacingLine = std::ranges::all_of(points,
                                        [](const TrackPoint& point)
                                        { return point.racingLine.has_value(); });
    findCorners();
}

std::optional<double> RaceTrack::racingLineAt(double distance) const
{
    if (!hasRacingLine)
        return std::nullopt;

    return racingLine.at(distance);
}

TrackSpot RaceTrack::at(double distance, float lateral) const
{
    auto along = Vec3 {static_cast<float>(x.rateAt(distance)),
                       static_cast<float>(y.rateAt(distance)),
                       static_cast<float>(z.rateAt(distance))};
    auto forward = normalize(along);
    auto levelLeft = normalize(Vec3 {forward.z, 0.f, -forward.x});
    auto levelUp = cross(forward, levelLeft);
    auto tilt = static_cast<float>(bank.at(distance));

    auto spot = TrackSpot {};
    spot.distance = wrapped(distance, length);
    spot.lateral = lateral;
    spot.bank = tilt;
    spot.leftWidth = static_cast<float>(leftWidth.at(distance));
    spot.rightWidth = static_cast<float>(rightWidth.at(distance));
    spot.slope = std::asin(std::clamp(forward.y, -1.f, 1.f));
    spot.left = levelLeft * std::cos(tilt) + levelUp * std::sin(tilt);

    auto levelSquared = along.x * along.x + along.z * along.z;
    spot.curvature = static_cast<float>(
        (x.bendAt(distance) * along.z - z.bendAt(distance) * along.x)
        / std::max(levelSquared, 1e-6f));

    spot.position = {static_cast<float>(x.at(distance) + spot.left.x * lateral),
                     static_cast<float>(y.at(distance) + spot.left.y * lateral),
                     static_cast<float>(z.at(distance) + spot.left.z * lateral)};

    auto centreUp = cross(forward, spot.left);
    auto tilting = static_cast<float>(bank.rateAt(distance));
    spot.tangent = normalize(forward * (1.f - spot.curvature * lateral)
                             + centreUp * (tilting * lateral));
    spot.up = normalize(cross(spot.tangent, spot.left));
    return spot;
}

TrackPlace RaceTrack::locate(const Vec3& point, double nearDistance) const
{
    constexpr auto steps = 5;
    auto place = TrackPlace {.distance = nearDistance};

    for (int step = 0; step < steps; ++step)
    {
        auto spot = at(place.distance);
        auto offset = point - spot.position;
        auto sideways = dot(offset, spot.left);
        auto stretch = std::max(1.f - spot.curvature * sideways, 0.2f);
        place.distance += dot(offset, spot.tangent) / stretch;
    }

    auto spot = at(place.distance);
    auto offset = point - spot.position;
    place.distance = spot.distance;
    place.lateral = dot(offset, spot.left);
    place.height = dot(offset, spot.up);
    return place;
}

TrackPlace RaceTrack::locate(const Vec3& point) const
{
    auto nearest = 0.0;
    auto shortest = std::numeric_limits<double>::max();

    for (double distance = 0.0; distance < length; distance += sampleSpacing)
    {
        auto away = std::hypot(x.at(distance) - point.x,
                               y.at(distance) - point.y,
                               z.at(distance) - point.z);

        if (away < shortest)
        {
            shortest = away;
            nearest = distance;
        }
    }

    return locate(point, nearest);
}

void RaceTrack::findCorners()
{
    constexpr auto slightestCurvature = 1.f / 260.f;
    constexpr auto smallestTurn = 0.3f;
    auto count = static_cast<int>(length);
    auto step = length / count;

    auto turningAt = [&](int index)
    {
        auto curvature = at(index * step).curvature;
        return std::abs(curvature) < slightestCurvature ? 0.f : curvature;
    };

    auto first = 0;

    while (first < count && turningAt(first) != 0.f)
        ++first;

    auto corner = TrackCorner {};
    auto tightest = 0.f;

    auto finish = [&](int index)
    {
        corner.end = wrapped(index * step, length);
        corner.turnsLeft = corner.turn > 0.f;
        corner.radius = tightest > 0.f ? 1.f / tightest : 0.f;

        if (std::abs(corner.turn) > smallestTurn)
            corners.add(corner);

        corner = {};
        tightest = 0.f;
    };

    for (int i = first; i <= first + count; ++i)
    {
        auto turning = turningAt(i);

        if (tightest > 0.f && turning * corner.turn <= 0.f)
            finish(i);

        if (turning == 0.f)
            continue;

        if (tightest == 0.f)
            corner.start = wrapped(i * step, length);

        corner.turn += turning * static_cast<float>(step);

        if (std::abs(turning) > tightest)
        {
            tightest = std::abs(turning);
            corner.apex = wrapped(i * step, length);
        }
    }

    std::sort(corners.begin(),
              corners.end(),
              [](const TrackCorner& a, const TrackCorner& b)
              { return a.apex < b.apex; });
}

std::optional<RaceTrack> findRaceTrack(const Model& model)
{
    constexpr auto fewestPoints = 4;
    auto index = findNode(model, "Track");

    if (index < 0)
        return std::nullopt;

    const auto* found = model.nodes[index].extras.find("racewayLayout");

    if (found == nullptr)
        return std::nullopt;

    auto layout = Extras {};
    layout.json = *found;
    const auto* list = layout.find("points");

    if (list == nullptr || !list->isArray())
        return std::nullopt;

    auto points = Vector<TrackPoint> {};
    const auto& entries = list->asArray();
    const auto* line = layout.find("racingLine");
    auto isLined = line != nullptr && line->isArray()
                   && line->asArray().size() == entries.size();

    for (int i = 0; i < entries.size(); ++i)
    {
        auto point = trackPointFrom(entries[i]);

        if (!point)
            continue;

        if (isLined && line->asArray()[i].isNumber())
            point->racingLine = static_cast<float>(line->asArray()[i].asNumber());

        points.add(*point);
    }

    if (points.size() < fewestPoints)
        return std::nullopt;

    auto startLine = static_cast<int>(layout.getNumber("startLine").value_or(0.0));
    return RaceTrack {points, startLine};
}
} // namespace RacewayDemo
