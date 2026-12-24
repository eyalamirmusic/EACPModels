#include "Race.h"

#include <eacp/Core/Utils/Format.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <numbers>
#include <numeric>

namespace RacewayDemo
{
namespace
{
constexpr auto gravity = 9.81;
constexpr auto fullTurn = 2.0 * std::numbers::pi;

// What a GT car on slicks can do: grip in g, more of it with speed from the
// wings, watts per kilogram, and drag over speed squared.
constexpr auto cornerGrip = 1.6;
constexpr auto brakeGrip = 1.8;
constexpr auto tractionGrip = 1.0;
constexpr auto topSpeed = 75.0;
constexpr auto wingGripAtTopSpeed = 1.0;
constexpr auto wingGrip = wingGripAtTopSpeed / (topSpeed * topSpeed);
constexpr auto power = 430.0;
constexpr auto drag = 7.2e-4;

// The share of it the pace is built on. The rest is for making up ground.
constexpr auto cornerShare = 0.9;
constexpr auto brakeShare = 0.9;
constexpr auto tractionShare = 0.9;

constexpr auto lineSpacing = 4.0;
constexpr auto paceSpacing = 2.0;
constexpr auto samplesPerSecond = 120.0;

constexpr auto tyreHalfWidth = 0.15;

double clampedToOne(double value)
{
    return std::clamp(value, 0.0, 1.0);
}

double signOf(double value)
{
    return value < 0.0 ? -1.0 : 1.0;
}

double sideOf(int wheel)
{
    return wheel % 2 == 0 ? 1.0 : -1.0;
}

bool isFront(int wheel)
{
    return wheel < 2;
}

// 0 to 1, the same on every machine.
double chance(std::uint32_t seed, std::uint32_t index)
{
    auto mixed = seed * 0x9e3779b9u + index * 0x85ebca6bu + 0x1b873593u;
    mixed = (mixed ^ (mixed >> 15)) * 0x2c1b3c6du;
    mixed = (mixed ^ (mixed >> 12)) * 0x297a2d39u;
    return (mixed ^ (mixed >> 15)) / 4294967295.0;
}

// Averaged with its neighbours around the loop by a bell of this many samples.
Vector<double> smoothed(const Vector<double>& values, double spread)
{
    auto reach = static_cast<int>(std::ceil(3.0 * spread));
    auto weights = Vector<double> {};

    for (int i = -reach; i <= reach; ++i)
        weights.add(std::exp(-0.5 * i * i / (spread * spread)));

    auto total = std::accumulate(weights.begin(), weights.end(), 0.0);
    auto count = values.size();
    auto result = Vector<double> {};

    for (int i = 0; i < count; ++i)
    {
        auto sum = 0.0;

        for (int k = -reach; k <= reach; ++k)
            sum += weights[k + reach] * values[((i + k) % count + count) % count];

        result.add(sum / total);
    }

    return result;
}

// Smooth noise around the loop, 1 at its root mean square.
Vector<double> smoothNoise(int count, std::uint32_t seed, double spread)
{
    auto raw = Vector<double> {};

    for (int i = 0; i < count; ++i)
        raw.add(chance(seed, static_cast<std::uint32_t>(i)) - 0.5);

    auto noise = smoothed(raw, spread);
    auto mean = std::accumulate(noise.begin(), noise.end(), 0.0) / count;
    auto power2 = 0.0;

    for (auto& value: noise)
    {
        value -= mean;
        power2 += value * value;
    }

    auto scale = 1.0 / std::sqrt(std::max(power2 / count, 1e-12));

    for (auto& value: noise)
        value *= scale;

    return noise;
}

// A damped spring chasing the targets, settled into the loop by a lap before.
Vector<double> sprung(const Vector<double>& targets,
                      double seconds,
                      double frequency,
                      double damping)
{
    constexpr auto pieces = 4;
    auto pull = fullTurn * frequency;
    auto piece = seconds / pieces;
    auto count = targets.size();
    auto value = targets.back();
    auto rate = 0.0;
    auto result = Vector<double> {};

    for (int i = 0; i < 2 * count; ++i)
    {
        auto from = targets[(i + count - 1) % count];
        auto to = targets[i % count];

        for (int k = 1; k <= pieces; ++k)
        {
            auto target = std::lerp(from, to, static_cast<double>(k) / pieces);
            rate += (pull * pull * (target - value) - 2.0 * damping * pull * rate)
                    * piece;
            value += rate * piece;
        }

        if (i >= count)
            result.add(value);
    }

    return result;
}

struct Key
{
    double seconds = 0.0;
    double value = 0.0;
};

// Straight from key to key around the loop, the corners then rounded off.
Vector<double> easedKeys(Vector<Key> keys, int count, double lap, double softness)
{
    for (auto& key: keys)
        key.seconds = wrapped(key.seconds, lap);

    std::sort(keys.begin(),
              keys.end(),
              [](const Key& a, const Key& b) { return a.seconds < b.seconds; });

    auto values = Vector<double> {};

    for (int i = 0; i < count; ++i)
    {
        auto time = lap * i / count;
        auto next = 0;

        while (next < keys.size() && keys[next].seconds <= time)
            ++next;

        const auto& before = keys[(next + keys.size() - 1) % keys.size()];
        const auto& after = keys[next % keys.size()];
        auto span = wrapped(after.seconds - before.seconds, lap);
        auto share = span > 0.0 ? wrapped(time - before.seconds, lap) / span : 0.0;
        values.add(std::lerp(before.value, after.value, share));
    }

    return smoothed(values, softness * count / lap);
}

// The centre line and the way to its left, on level ground, evenly spaced.
struct Ribbon
{
    Vector<double> x;
    Vector<double> z;
    Vector<double> leftX;
    Vector<double> leftZ;
    double spacing = lineSpacing;

    int size() const { return x.size(); }
};

constexpr auto coarsestStride = 8;

Ribbon ribbonOf(const RaceTrack& track)
{
    auto count =
        std::max(
            static_cast<int>(track.getLength() / (lineSpacing * coarsestStride)), 4)
        * coarsestStride;
    auto ribbon = Ribbon {};
    ribbon.spacing = track.getLength() / count;

    for (int i = 0; i < count; ++i)
    {
        auto spot = track.at(i * ribbon.spacing);
        ribbon.x.add(spot.position.x);
        ribbon.z.add(spot.position.z);
        ribbon.leftX.add(spot.left.x);
        ribbon.leftZ.add(spot.left.z);
    }

    return ribbon;
}

// Where along the ribbon a car may be, left of the centre line, and where it
// would rather be.
struct Corridor
{
    Vector<double> low;
    Vector<double> high;
    Vector<double> liking;
    // How strongly, against bending: this only wins over bends longer than a
    // corner.
    double likingWeight = 3e-5;
};

// Moves the line toward the least bending it can have in its corridor, looking
// at every stride-th node only.
void straighten(Vector<double>& line,
                const Ribbon& ribbon,
                const Corridor& corridor,
                int stride)
{
    constexpr auto overshoot = 1.5;
    constexpr auto sweeps = 260;

    auto count = ribbon.size();
    auto weight = corridor.likingWeight * stride * stride * stride * stride;
    auto x = Vector<double> {};
    auto z = Vector<double> {};
    x.resize(count, 0.0);
    z.resize(count, 0.0);

    auto placeNode = [&](int i)
    {
        x[i] = ribbon.x[i] + ribbon.leftX[i] * line[i];
        z[i] = ribbon.z[i] + ribbon.leftZ[i] * line[i];
    };

    for (int i = 0; i < count; ++i)
        placeNode(i);

    for (int sweep = 0; sweep < sweeps; ++sweep)
    {
        for (int i = 0; i < count; i += stride)
        {
            auto a = (i + count - 2 * stride) % count;
            auto b = (i + count - stride) % count;
            auto c = (i + stride) % count;
            auto d = (i + 2 * stride) % count;
            auto pullX = x[a] - 4.0 * x[b] + 6.0 * x[i] - 4.0 * x[c] + x[d];
            auto pullZ = z[a] - 4.0 * z[b] + 6.0 * z[i] - 4.0 * z[c] + z[d];
            auto pull = ribbon.leftX[i] * pullX + ribbon.leftZ[i] * pullZ
                        + weight * (line[i] - corridor.liking[i]);
            line[i] = std::clamp(line[i] - overshoot * pull / (6.0 + weight),
                                 corridor.low[i],
                                 corridor.high[i]);
            placeNode(i);
        }
    }
}

void fillBetween(Vector<double>& line, int stride)
{
    auto half = stride / 2;

    for (int i = half; i < line.size(); i += stride)
        line[i] = 0.5 * (line[i - half] + line[(i + half) % line.size()]);
}

LoopCurve racingLine(const Ribbon& ribbon, const Corridor& corridor)
{
    auto line = Vector<double> {};

    for (int i = 0; i < ribbon.size(); ++i)
        line.add(std::clamp(0.0, corridor.low[i], corridor.high[i]));

    for (int stride = coarsestStride; stride >= 1; stride /= 2)
    {
        straighten(line, ribbon, corridor, stride);

        if (stride > 1)
            fillBetween(line, stride);
    }

    return {smoothed(line, 1.6), ribbon.spacing * ribbon.size()};
}

// How a line runs over the ground: metres of it for a metre of centre line,
// its direction away from the centre line's, and its curvature.
struct LineShape
{
    LoopCurve stretch;
    LoopCurve heading;
    LoopCurve curvature;
};

LineShape shapeOf(const RaceTrack& track, const LoopCurve& line)
{
    auto lap = track.getLength();
    auto count = static_cast<int>(std::round(lap / paceSpacing));
    auto stretch = Vector<double> {};
    auto heading = Vector<double> {};

    for (int i = 0; i < count; ++i)
    {
        auto distance = lap * i / count;
        auto along = 1.0 - track.at(distance).curvature * line.at(distance);
        auto across = line.rateAt(distance);
        stretch.add(std::hypot(along, across));
        heading.add(std::atan2(across, along));
    }

    auto shape = LineShape {};
    shape.stretch = {std::move(stretch), lap};
    shape.heading = {std::move(heading), lap};
    auto curvature = Vector<double> {};

    for (int i = 0; i < count; ++i)
    {
        auto distance = lap * i / count;
        curvature.add((track.at(distance).curvature + shape.heading.rateAt(distance))
                      / shape.stretch.at(distance));
    }

    shape.curvature = {smoothed(curvature, 1.0), lap};
    return shape;
}

// Metres covered by a time, with no seam between laps.
struct Pace
{
    LoopCurve ahead;
    double lapSeconds = 1.0;
    double lapLength = 1.0;

    double travelledBy(double seconds) const
    {
        return lapLength * seconds / lapSeconds + ahead.at(seconds);
    }

    double speedAt(double seconds) const
    {
        return lapLength / lapSeconds + ahead.rateAt(seconds);
    }

    double secondsAt(double distance) const
    {
        auto early = -lapSeconds;
        auto late = 2.0 * lapSeconds;

        for (int step = 0; step < 60; ++step)
        {
            auto middle = 0.5 * (early + late);
            (travelledBy(middle) < distance ? early : late) = middle;
        }

        return 0.5 * (early + late);
    }
};

// The grip the road has to give along a line, at one place.
struct LineDemand
{
    double stretch = 1.0;
    double stretchRate = 0.0;
    double curvature = 0.0;
    double bankHelp = 0.0;
    double slope = 0.0;

    double fastest() const
    {
        auto bend = std::abs(curvature) - cornerShare * gravity * wingGrip;

        if (bend < 1e-5)
            return topSpeed;

        auto grip = gravity * (cornerShare * cornerGrip + bankHelp);
        return std::min(topSpeed, std::sqrt(std::max(grip, 1.0) / bend));
    }

    // What cornering leaves for braking and driving, 0 to 1.
    double spareAt(double speed) const
    {
        auto grip = gravity * cornerShare * (cornerGrip + wingGrip * speed * speed);
        auto used =
            (std::abs(curvature) * speed * speed - gravity * bankHelp) / grip;
        return std::sqrt(std::max(1.0 - used * used, 0.0025));
    }

    double pullAt(double speed) const
    {
        auto driven = std::min(tractionShare * tractionGrip * gravity,
                               power / std::max(speed, 1.0));
        return driven * spareAt(speed) - drag * speed * speed - gravity * slope;
    }

    double brakingAt(double speed) const
    {
        return brakeShare * brakeGrip * gravity * spareAt(speed);
    }
};

// The quickest lap that no line asks too much grip for: the cars share it, so
// that they can fight without driving through one another.
Pace paceFor(const RaceTrack& track, const Vector<LineShape>& lines)
{
    auto lap = track.getLength();
    auto count = static_cast<int>(std::round(lap / paceSpacing));
    auto spacing = lap / count;
    auto demands = Vector<Vector<LineDemand>> {};
    auto speeds = Vector<double> {};
    speeds.resize(count, topSpeed);

    for (const auto& line: lines)
    {
        auto& along = demands.create();

        for (int i = 0; i < count; ++i)
        {
            auto distance = i * spacing;
            auto spot = track.at(distance);
            auto demand = LineDemand {};
            demand.stretch = line.stretch.at(distance);
            demand.stretchRate = line.stretch.rateAt(distance);
            demand.curvature = line.curvature.at(distance);
            demand.bankHelp = -signOf(demand.curvature) * std::sin(spot.bank);
            demand.slope = std::sin(spot.slope);
            along.add(demand);
            speeds[i] = std::min(speeds[i], demand.fastest() / demand.stretch);
        }
    }

    // Moving onto a longer way around quickens a car that keeps its pace.
    auto limitNext = [&](int from, int to, bool pulling)
    {
        auto squared = speeds[from] * speeds[from];

        for (const auto& along: demands)
        {
            const auto& demand = along[from];
            auto speed = speeds[from] * demand.stretch;
            auto widening = demand.stretchRate * squared;
            auto change = pulling ? demand.pullAt(speed) - widening
                                  : demand.brakingAt(speed) + widening;
            auto reached = squared + 2.0 * spacing * change / demand.stretch;
            speeds[to] = std::min(speeds[to], std::sqrt(std::max(reached, 9.0)));
        }
    };

    for (int i = 0; i < 2 * count; ++i)
        limitNext(i % count, (i + 1) % count, true);

    for (int i = 2 * count; i > 0; --i)
        limitNext(i % count, (i - 1) % count, false);

    auto passing = Vector<double> {0.0};

    for (int i = 0; i < count; ++i)
        passing.add(passing.back()
                    + 2.0 * spacing / (speeds[i] + speeds[(i + 1) % count]));

    auto pace = Pace {};
    pace.lapLength = lap;
    pace.lapSeconds = passing.back();
    auto samples = static_cast<int>(std::round(pace.lapSeconds * samplesPerSecond));
    auto step = pace.lapSeconds / samples;
    auto overTime = Vector<double> {};
    auto index = 0;

    for (int i = 0; i < samples; ++i)
    {
        while (passing[index + 1] < i * step)
            ++index;

        auto share =
            (i * step - passing[index]) / (passing[index + 1] - passing[index]);
        overTime.add(std::lerp(speeds[index], speeds[(index + 1) % count], share));
    }

    constexpr auto pedalSeconds = 0.13;
    overTime = smoothed(overTime, pedalSeconds * samplesPerSecond);
    auto mean = std::accumulate(overTime.begin(), overTime.end(), 0.0) / samples;
    auto ahead = Vector<double> {0.0};

    for (int i = 0; i + 1 < samples; ++i)
        ahead.add(ahead.back()
                  + step * (0.5 * (overTime[i] + overTime[i + 1]) - mean));

    pace.ahead = {std::move(ahead), pace.lapSeconds};
    return pace;
}

// The two corners the lead changes in, and the stretches where its two cars
// need half the road each.
struct Battle
{
    struct Stretch
    {
        double start = 0.0;
        double end = 0.0;

        double shareAt(double distance, double lap) const
        {
            constexpr auto ramp = 70.0;
            auto within = wrapped(distance - start + ramp, lap);
            auto reach = wrapped(end - start, lap) + ramp;
            return smoothStep(0.0, ramp, within)
                   * (1.0 - smoothStep(reach, reach + ramp, within));
        }
    };

    TrackCorner hairpin;
    TrackCorner lastCorner;
    Stretch intoHairpin;
    Stretch ontoStraight;
    double brakingPoint = 0.0;
    double hairpinApex = 0.0;
    double lastExit = 0.0;
};

struct GearBox
{
    static int next(int gear, double speed)
    {
        constexpr auto tops = Array<double, 6> {21.0, 31.0, 42.0, 53.0, 64.0, 99.0};

        if (gear < 6 && speed > tops[gear - 1])
            return gear + 1;

        if (gear > 1 && speed < 0.84 * tops[gear - 2])
            return gear - 1;

        return gear;
    }
};

Vector<double> ratesOf(const Vector<double>& values, double step)
{
    auto count = values.size();
    auto rates = Vector<double> {};

    for (int i = 0; i < count; ++i)
        rates.add((values[(i + 1) % count] - values[(i + count - 1) % count])
                  / (2.0 * step));

    return rates;
}

float numberIn(const Extras& extras, const char* key, float other)
{
    auto number = static_cast<float>(extras.getNumber(key).value_or(other));
    return number > 0.f ? number : other;
}

Vector<Vec3> placesIn(const Extras& extras, const char* key)
{
    auto places = Vector<Vec3> {};
    const auto* list = extras.find(key);

    if (list == nullptr || !list->isArray())
        return places;

    for (const auto& entry: list->asArray())
    {
        if (!entry.isArray() || entry.asArray().size() < 3)
            continue;

        auto axis = [&](int index)
        { return static_cast<float>(entry.asArray()[index].asNumber()); };
        places.add({axis(0), axis(1), axis(2)});
    }

    return places;
}

// At speed a wheel turns past half a turn between two frames, which neither the
// eye nor the motion blur's straight streaks can follow: the wheels shown turn
// only as far in a frame as a streak still follows the rim.
double shownSpinRate(double rate)
{
    constexpr auto framesPerSecond = 60.0;
    constexpr auto furthestInFrame = 0.42;
    constexpr auto fastest = furthestInFrame * framesPerSecond;
    return fastest * std::tanh(rate / fastest);
}
} // namespace

// Works out the race that Race then reads back.
class RaceBuilder
{
public:
    explicit RaceBuilder(Race& raceToBuild)
        : race(raceToBuild)
        , track(raceToBuild.track)
        , ribbon(ribbonOf(raceToBuild.track))
        , lap(raceToBuild.track.getLength())
    {
    }

    void build()
    {
        for (int car = 0; car < carCount(); ++car)
            race.runs.create();

        drawLines(1, false);
        planBattle();
        drawLines(carCount(), hasBattle);
        planDelays();
        layRoad();

        for (int car = 0; car < carCount(); ++car)
            drive(car);

        race.lapSeconds = pace.lapSeconds;
    }

private:
    int carCount() const { return race.settings.cars.size(); }

    // How far past the road edge a car's outer tyres may go: onto the kerbs
    // where a corner is clipped and where it is left, short of the edge
    // elsewhere.
    double edgeUse(int car, double distance, bool left) const
    {
        constexpr auto shyness = -0.35;
        auto boldness = 0.12 + 0.3 * chance(11, static_cast<std::uint32_t>(car));
        auto use = shyness;

        for (const auto& corner: track.getCorners())
        {
            auto inside = corner.turnsLeft == left;
            auto reach = wrapped(corner.end - corner.start, lap);
            auto from = (inside ? 0.15 : 0.8) * reach;
            auto to = inside ? 0.88 * reach : reach + 35.0;
            auto past = wrapped(distance - corner.start, lap);
            auto share = smoothStep(from, from + 12.0, past)
                         * (1.0 - smoothStep(to - 15.0, to, past));
            use = std::max(use, std::lerp(shyness, boldness, share));
        }

        return use;
    }

    Corridor corridorFor(int car, bool battling) const
    {
        constexpr auto strayingFromRubber = 0.1;
        // Rejoins the rubber within some 20 m of where it had to leave it.
        constexpr auto rubberWeight = 2e-3;
        const auto& shape = race.settings.cars[car];
        auto halfWidth =
            0.5 * std::max(shape.trackFront, shape.trackRear) + tyreHalfWidth;
        auto corridor = Corridor {};
        auto number = static_cast<std::uint32_t>(car);

        for (int i = 0; i < ribbon.size(); ++i)
        {
            auto distance = i * ribbon.spacing;
            auto spot = track.at(distance);
            auto low = halfWidth - spot.rightWidth - edgeUse(car, distance, false);
            auto high = spot.leftWidth + edgeUse(car, distance, true) - halfWidth;

            if (battling && car < 2)
            {
                giveHalf(battle.intoHairpin,
                         car == 1,
                         battle.hairpin,
                         distance,
                         low,
                         high);
                giveHalf(battle.ontoStraight,
                         car == 0,
                         battle.lastCorner,
                         distance,
                         low,
                         high);
            }

            corridor.low.add(low);
            corridor.high.add(high);

            // Each strays a little of its own: by a tyre's width about the
            // rubber, or by metres where no line is laid.
            auto rubber = track.racingLineAt(distance);
            auto straying = car == 0 ? 0.0 : rubber ? strayingFromRubber : 1.0;
            auto along = distance / lap;
            auto stray =
                1.6 * std::sin(fullTurn * (2.0 * along + chance(21, number)))
                + 1.1 * std::sin(fullTurn * (3.0 * along + chance(22, number)));
            corridor.liking.add(rubber.value_or(0.0) + straying * stray);
        }

        if (track.racingLineAt(0.0))
            corridor.likingWeight = rubberWeight;

        return corridor;
    }

    void giveHalf(const Battle::Stretch& stretch,
                  bool inside,
                  const TrackCorner& corner,
                  double distance,
                  double& low,
                  double& high) const
    {
        auto share = stretch.shareAt(distance, lap);
        auto widest =
            std::max(race.settings.cars[0].width, race.settings.cars[1].width);
        auto apart = 0.5 * widest + 0.4;

        if (corner.turnsLeft == inside)
            low = std::lerp(low, std::max(low, apart), share);
        else
            high = std::lerp(high, std::min(high, -apart), share);
    }

    // Draws the first few cars' lines, and the pace they can share.
    void drawLines(int count, bool battling)
    {
        shapes.clear();

        for (int car = 0; car < count; ++car)
        {
            race.runs[car].line = racingLine(ribbon, corridorFor(car, battling));
            shapes.add(shapeOf(track, race.runs[car].line));
        }

        pace = paceFor(track, shapes);
        samples = pace.ahead.size();
        step = pace.lapSeconds / samples;
    }

    // Where the cars were last near the best speed they reached between a corner
    // and the next one's apex.
    double brakingPointFor(double apex, double cornerBefore) const
    {
        constexpr auto lifting = 0.5;
        auto until = pace.secondsAt(apex);
        auto from = pace.secondsAt(apex - wrapped(apex - cornerBefore, lap));
        auto fastest = 0.0;

        for (double time = from; time < until; time += step)
            fastest = std::max(fastest, pace.speedAt(time));

        auto time = until;

        while (time > from && pace.speedAt(time) < fastest - lifting)
            time -= step;

        return pace.travelledBy(time);
    }

    void planBattle()
    {
        const auto& corners = track.getCorners();

        if (carCount() < 2 || corners.size() < 2)
            return;

        battle.lastCorner = corners.back();
        auto hairpin = 0;

        for (int i = 1; i + 1 < corners.size(); ++i)
            if (corners[i].radius < corners[hairpin].radius)
                hairpin = i;

        const auto& before =
            corners[(hairpin + corners.size() - 1) % corners.size()];
        battle.hairpin = corners[hairpin];
        battle.hairpinApex = battle.hairpin.apex;
        battle.brakingPoint = brakingPointFor(battle.hairpinApex, before.apex);
        battle.lastExit = battle.lastCorner.end;

        auto at = [&](double distance, double later)
        { return pace.travelledBy(pace.secondsAt(distance) + later); };

        battle.intoHairpin = {at(battle.brakingPoint, -0.9),
                              at(battle.hairpinApex, 2.2)};
        battle.ontoStraight = {at(battle.lastCorner.apex, -1.0),
                               at(battle.lastExit, 1.9)};
        hasBattle = true;
    }

    double longest() const
    {
        auto length = 0.0;

        for (const auto& shape: race.settings.cars)
            length = std::max(length, static_cast<double>(shape.length));

        return length;
    }

    // Seconds between the nose-to-tail cars of a pack, for the tightest corner
    // to leave them a car's nose apart.
    double closestGap() const
    {
        constexpr auto clearance = 1.2;
        auto slowest = topSpeed;

        for (int i = 0; i < samples; ++i)
        {
            auto distance = pace.travelledBy(i * step);

            // The two in front pass side by side: they need no gap there.
            for (int car = hasBattle && carCount() > 2 ? 2 : 0; car < carCount();
                 ++car)
                slowest = std::min(slowest,
                                   pace.speedAt(i * step)
                                       * shapes[car].stretch.at(distance));
        }

        return std::max(0.34, (longest() + clearance) / slowest);
    }

    // How far car 1 runs behind car 0, in seconds, negative while it leads.
    Vector<double> battleGap(double gap) const
    {
        auto braking = pace.secondsAt(battle.brakingPoint);
        auto apex = pace.secondsAt(battle.hairpinApex);
        auto lastApex = pace.secondsAt(battle.lastCorner.apex);
        auto exit = pace.secondsAt(battle.lastExit);
        auto metres = [&](double distance, double seconds)
        { return distance / pace.speedAt(seconds); };
        auto length = longest();

        return easedKeys({{apex + 2.8, -gap},
                          {lastApex - 2.6, -gap},
                          {lastApex - 0.3, metres(-length - 1.5, lastApex)},
                          {exit + 0.5, 0.0},
                          {exit + 2.4, metres(length + 5.0, exit + 2.4)},
                          {braking - 0.8, metres(length + 4.0, braking)},
                          {std::lerp(braking, apex, 0.5), 0.0},
                          {apex + 0.3, metres(-0.5 * length, apex)}},
                         samples,
                         pace.lapSeconds,
                         0.4);
    }

    // The share of its gap a car makes up behind the one ahead, at speed.
    Vector<double> slipstream() const
    {
        constexpr auto strength = 0.17;
        constexpr auto buildingSeconds = 1.2;
        auto towed = Vector<double> {};

        for (int i = 0; i < samples; ++i)
            towed.add(strength * smoothStep(35.0, 62.0, pace.speedAt(i * step)));

        return smoothed(towed, buildingSeconds / step);
    }

    // Every car drives the shared pace, each this long after it.
    void planDelays()
    {
        constexpr auto gapShares = Array<double, mostCars> {
            0.0, 1.0, 1.12, 1.05, 1.2, 0.0, 1.1, 1.25, 1.08, 0.0, 1.15, 1.3};
        constexpr auto packGaps = Array<double, mostCars> {
            0.0, 0.0, 0.0, 0.0, 0.0, 1.7, 0.0, 0.0, 0.0, 2.1, 0.0, 0.0};
        auto gap = closestGap();
        auto delay = 0.0;
        auto following = 0.0;
        auto towed = slipstream();

        for (int car = 0; car < carCount(); ++car)
        {
            following = packGaps[car] > 0.0 ? 0.0 : following + gap * gapShares[car];
            delay += gap * gapShares[car] + packGaps[car];
            auto& along = delays.create();
            auto number = static_cast<std::uint32_t>(car);

            for (int i = 0; i < samples; ++i)
            {
                auto share = static_cast<double>(i) / samples;
                auto drift =
                    0.014 * std::sin(fullTurn * (3.0 * share + chance(31, number)))
                    + 0.01 * std::sin(fullTurn * (5.0 * share + chance(32, number)));
                along.add(delay + drift - following * towed[i]);
            }
        }

        if (!hasBattle)
            return;

        auto between = battleGap(gap);

        for (int i = 0; i < samples; ++i)
        {
            delays[0][i] = 0.5 * (gap - between[i]);
            delays[1][i] = 0.5 * (gap + between[i]);
        }
    }

    // The bumps every car meets at the same places.
    void layRoad()
    {
        constexpr auto spacing = 1.5;
        auto count = static_cast<int>(std::round(lap / spacing));
        bumps = {smoothNoise(count, 41, 3.0), lap};
    }

    double risingAt(double distance) const
    {
        constexpr auto reach = 2.0;
        return (track.at(distance + reach).slope - track.at(distance - reach).slope)
               / (2.0 * reach);
    }

    LoopCurve overLap(Vector<double> values) const
    {
        return {std::move(values), pace.lapSeconds};
    }

    // One car's way around, sample by sample.
    struct Drive
    {
        Vector<double> distance;
        Vector<double> speed;
        Vector<double> forward;
        Vector<double> left;
        Vector<double> curvature;
        Vector<double> bank;
        Vector<double> slope;
        Array<Vector<double>, 4> wheelSpeed;
        Array<Vector<double>, 4> kerb;
        Vector<double> throttle;
        Vector<double> brake;
        // The share of the grip that cornering uses, signed.
        Vector<double> leaning;
    };

    Drive driveFor(int car) const
    {
        const auto& run = race.runs[car];
        const auto& shape = race.settings.cars[car];
        auto delay = overLap(delays[car]);
        auto drive = Drive {};

        for (int i = 0; i < samples; ++i)
        {
            auto time = i * step - delay.at(i * step);
            auto distance = pace.travelledBy(time);
            auto spot = track.at(distance);
            auto lateral = run.line.at(distance);
            auto speed = pace.speedAt(time) * (1.0 - delay.rateAt(i * step))
                         * shapes[car].stretch.at(distance);
            auto curvature = shapes[car].curvature.at(distance);
            auto left = curvature * speed * speed;
            auto grip = gravity * (cornerGrip + wingGrip * speed * speed);

            drive.distance.add(distance);
            drive.speed.add(speed);
            drive.curvature.add(curvature);
            drive.left.add(left);
            drive.bank.add(spot.bank);
            drive.slope.add(std::sin(spot.slope));
            drive.leaning.add((left + gravity * std::sin(spot.bank)) / grip);

            for (int wheel = 0; wheel < 4; ++wheel)
            {
                auto side = sideOf(wheel) * 0.5
                            * (isFront(wheel) ? shape.trackFront : shape.trackRear);
                spot.lateral = static_cast<float>(lateral + side);
                drive.kerb[wheel].add(
                    clampedToOne((spot.pastEdge() + tyreHalfWidth) / 0.25));
                drive.wheelSpeed[wheel].add(speed * (1.0 - curvature * side));
            }
        }

        drive.forward = smoothed(ratesOf(drive.speed, step), 3.0);
        addPedals(drive);
        return drive;
    }

    void addPedals(Drive& drive) const
    {
        for (int i = 0; i < samples; ++i)
        {
            auto speed = drive.speed[i];
            auto asked =
                drive.forward[i] + drag * speed * speed + gravity * drive.slope[i];
            auto pull =
                std::min(tractionShare * tractionGrip * gravity, power / speed);
            drive.throttle.add(clampedToOne(1.08 * asked / pull));
            drive.brake.add(clampedToOne((-asked - 0.6) / (1.5 * gravity)));
        }

        drive.throttle = smoothed(drive.throttle, 4.0);
        drive.brake = smoothed(drive.brake, 4.0);
    }

    // How keen a car is to lock its front wheels into the hairpin, and to spin
    // its rear ones out of the slow corners.
    static double locking(int car)
    {
        if (car == 1 || car == 4 || car == 7)
            return car == 1 ? 1.0 : 0.85;

        return 0.35 * chance(51, static_cast<std::uint32_t>(car));
    }

    static double spinning(int car)
    {
        return car == 0 ? 0.8
                        : 0.25 + 0.5 * chance(52, static_cast<std::uint32_t>(car));
    }

    bool isBrakingForHairpin(double distance) const
    {
        auto reach = wrapped(battle.hairpinApex - battle.brakingPoint, lap);
        return hasBattle && wrapped(distance - battle.brakingPoint, lap) < reach;
    }

    // The share of its own speed each wheel has lost or gained on the road.
    Vector<double> slipOf(const Drive& drive, int car, int wheel) const
    {
        auto slip = Vector<double> {};

        for (int i = 0; i < samples; ++i)
        {
            auto leaning = drive.leaning[i];
            // In a left turn the left wheels are the light ones.
            auto isInner = leaning * sideOf(wheel) > 0.0;
            auto speed = drive.speed[i];

            if (isFront(wheel))
            {
                auto late =
                    smoothStep(48.0, 40.0, speed) * smoothStep(17.0, 25.0, speed);
                auto pressed = smoothStep(0.55, 0.85, drive.brake[i]);
                auto keen =
                    isBrakingForHairpin(drive.distance[i]) ? locking(car) : 0.0;
                slip.add(keen * late * pressed * (isInner ? 1.0 : 0.45));
            }
            else
            {
                auto slow = smoothStep(46.0, 24.0, speed);
                auto pressed = smoothStep(0.5, 0.95, drive.throttle[i]);
                auto loaded = 0.45 + 0.55 * smoothStep(0.1, 0.6, std::abs(leaning));
                slip.add(spinning(car) * slow * pressed * loaded
                         * (isInner ? 1.0 : 0.6));
            }
        }

        return smoothed(slip, 6.0);
    }

    void turnWheels(const Drive& drive, int car)
    {
        const auto& shape = race.settings.cars[car];

        for (int wheel = 0; wheel < 4; ++wheel)
        {
            auto& run = race.runs[car].wheels[wheel];
            auto slip = slipOf(drive, car, wheel);
            auto rates = Vector<double> {};

            for (int i = 0; i < samples; ++i)
            {
                // The front wheels lock, the rear ones spin.
                auto share =
                    isFront(wheel) ? 1.0 - 0.8 * slip[i] : 1.0 + 0.3 * slip[i];
                auto rolling = drive.wheelSpeed[wheel][i] / shape.wheelRadius;
                rates.add(shownSpinRate(rolling * share));
            }

            auto mean = std::accumulate(rates.begin(), rates.end(), 0.0) / samples;
            auto ahead = Vector<double> {0.0};

            for (int i = 0; i + 1 < samples; ++i)
                ahead.add(ahead.back()
                          + step * (0.5 * (rates[i] + rates[i + 1]) - mean));

            run.turns = std::round(mean * pace.lapSeconds / fullTurn);
            run.spinAhead = overLap(std::move(ahead));

            for (int i = 0; i < samples; ++i)
                slip[i] = std::max(
                    slip[i],
                    0.22 * smoothStep(0.55, 1.0, std::abs(drive.leaning[i])));

            run.slip = overLap(std::move(slip));
        }
    }

    void steer(const Drive& drive, int car)
    {
        const auto& shape = race.settings.cars[car];
        auto number = static_cast<std::uint32_t>(car);
        auto hands = smoothNoise(samples, 61 + number, 16.0);
        auto wander = smoothNoise(samples, 81 + number, 40.0);
        auto yaw = Vector<double> {};
        auto wheel = Vector<double> {};

        for (int i = 0; i < samples; ++i)
        {
            constexpr auto rearSlip = 0.034;
            constexpr auto frontSlip = 0.045;
            const auto& wheels = race.runs[car].wheels;
            auto leaning = std::clamp(drive.leaning[i], -1.1, 1.1);
            auto spinningRear =
                0.5 * (wheels[2].slip.at(i * step) + wheels[3].slip.at(i * step));
            auto slide = 0.05 * leaning * spinningRear;
            auto turn = shape.wheelBase * drive.curvature[i];
            auto busy = std::abs(leaning);
            yaw.add(-0.5 * turn + rearSlip * leaning + slide
                    + 0.0012 * busy * wander[i]);
            wheel.add(turn + (frontSlip - rearSlip) * leaning - 1.6 * slide
                      + (0.0016 + 0.007 * busy) * hands[i]);
        }

        race.runs[car].yaw = overLap(smoothed(yaw, 10.0));
        race.runs[car].steer = overLap(smoothed(wheel, 7.0));
    }

    void rideSprings(const Drive& drive, int car)
    {
        auto number = static_cast<std::uint32_t>(car);
        auto roll = Vector<double> {};
        auto pitch = Vector<double> {};
        auto heave = Vector<double> {};

        for (int i = 0; i < samples; ++i)
        {
            auto speed = drive.speed[i];
            auto pace2 = speed * speed / (topSpeed * topSpeed);
            auto distance = drive.distance[i];
            auto left =
                (drive.left[i] + gravity * std::sin(drive.bank[i])) / gravity;
            auto forward = drive.forward[i] / gravity + drive.slope[i];
            auto kerbLeft = 0.5 * (drive.kerb[0][i] + drive.kerb[2][i]);
            auto kerbRight = 0.5 * (drive.kerb[1][i] + drive.kerb[3][i]);

            roll.add(0.021 * left + 0.008 * (kerbLeft - kerbRight)
                     + 0.0016 * bumps.at(distance + 0.37 * lap));
            pitch.add((forward < 0.0 ? -0.0155 : -0.011) * forward
                      + 0.0011 * bumps.at(distance + 0.71 * lap));
            heave.add(-0.02 * pace2 - 0.0022 * risingAt(distance) * speed * speed
                      + 0.0032 * bumps.at(distance)
                      + 0.006 * (kerbLeft + kerbRight));
        }

        roll = sprung(roll, step, 2.1, 0.42);
        pitch = sprung(pitch, step, 2.4, 0.45);
        heave = sprung(heave, step, 2.8, 0.4);
        findScraping(drive, heave, car);

        auto shakeRoll = smoothNoise(samples, 101 + number, 1.9);
        auto shakePitch = smoothNoise(samples, 121 + number, 1.9);
        auto shakeHeave = smoothNoise(samples, 141 + number, 1.7);
        auto onKerb = Vector<double> {};

        for (int i = 0; i < samples; ++i)
            onKerb.add(std::max({drive.kerb[0][i],
                                 drive.kerb[1][i],
                                 drive.kerb[2][i],
                                 drive.kerb[3][i]}));

        onKerb = smoothed(onKerb, 5.0);

        for (int i = 0; i < samples; ++i)
        {
            auto fine = 0.25 + 0.75 * drive.speed[i] / topSpeed;
            roll[i] += (0.00035 * fine + 0.0016 * onKerb[i]) * shakeRoll[i];
            pitch[i] += (0.00025 * fine + 0.0011 * onKerb[i]) * shakePitch[i];
            heave[i] += (0.0005 * fine + 0.0022 * onKerb[i]) * shakeHeave[i];
        }

        race.runs[car].roll = overLap(std::move(roll));
        race.runs[car].pitch = overLap(std::move(pitch));
        race.runs[car].heave = overLap(std::move(heave));
    }

    // The floor meets the road where the car is pressed lowest at speed.
    void findScraping(const Drive& drive, const Vector<double>& heave, int car)
    {
        constexpr auto scrapingShare = 0.05;
        auto sorted = heave;
        std::sort(sorted.begin(), sorted.end());
        auto lowest = sorted.front();
        auto clear = sorted[static_cast<int>(scrapingShare * samples)];
        auto contact = Vector<double> {};

        for (int i = 0; i < samples; ++i)
            contact.add(smoothStep(clear, 0.5 * (clear + lowest), heave[i])
                        * smoothStep(35.0, 50.0, drive.speed[i]));

        race.runs[car].underbodyContact = overLap(smoothed(contact, 1.5));
    }

    void heatBrakes(const Drive& drive, int car)
    {
        constexpr auto coolingSeconds = 3.6;
        auto heat = Vector<double> {};
        auto level = 0.0;

        for (int i = 0; i < 2 * samples; ++i)
        {
            auto at = i % samples;
            auto rushing = 0.6 + 0.8 * drive.speed[at] / topSpeed;
            level += step
                     * (drive.brake[at] * drive.speed[at]
                        - level * rushing / coolingSeconds);

            if (i >= samples)
                heat.add(level);
        }

        auto hottest = std::max(*std::max_element(heat.begin(), heat.end()), 1.0);

        for (auto& value: heat)
            value /= hottest;

        race.runs[car].brakeHeat = overLap(std::move(heat));
    }

    void shiftGears(const Drive& drive, int car)
    {
        auto gear = 1;
        auto& gears = race.runs[car].gears;
        gears.resize(samples, 1);

        for (int i = 0; i < 2 * samples; ++i)
        {
            gear = GearBox::next(gear, drive.speed[i % samples]);
            gears[i % samples] = gear;
        }
    }

    void drive(int car)
    {
        auto& run = race.runs[car];
        auto driven = driveFor(car);
        auto ahead = Vector<double> {};

        for (int i = 0; i < samples; ++i)
            ahead.add(driven.distance[i] - lap * i / samples);

        run.ahead = overLap(std::move(ahead));
        turnWheels(driven, car);
        steer(driven, car);
        rideSprings(driven, car);
        heatBrakes(driven, car);
        shiftGears(driven, car);
        run.speed = overLap(std::move(driven.speed));
        run.throttle = overLap(std::move(driven.throttle));
        run.brake = overLap(std::move(driven.brake));
    }

    Race& race;
    const RaceTrack& track;
    Ribbon ribbon;
    double lap = 1.0;
    Vector<LineShape> shapes;
    Pace pace;
    int samples = 1;
    double step = 1.0;
    Battle battle;
    bool hasBattle = false;
    Vector<Vector<double>> delays;
    LoopCurve bumps;
};

Vec3 CarShape::hubOf(int wheel) const
{
    auto across = isFront(wheel) ? trackFront : trackRear;
    return {static_cast<float>(sideOf(wheel)) * 0.5f * across,
            wheelRadius,
            (isFront(wheel) ? 0.5f : -0.5f) * wheelBase};
}

std::string nameOfCarPart(std::string_view part, int car)
{
    return eacp::Strings::format("{}_{:02}", part, car);
}

Vector<CarShape> findCarShapes(const Model& model)
{
    auto shapes = Vector<CarShape> {};

    for (int car = 0; car < mostCars; ++car)
    {
        auto index = findNode(model, nameOfCarPart("Car", car));

        if (index < 0)
            break;

        auto& shape = shapes.create();
        const auto* found = model.nodes[index].extras.find("racewayCar");

        if (found == nullptr)
            continue;

        auto extras = Extras {};
        extras.json = *found;
        shape.length = numberIn(extras, "length", shape.length);
        shape.width = numberIn(extras, "width", shape.width);
        shape.wheelBase = numberIn(extras, "wheelBase", shape.wheelBase);
        shape.trackFront = numberIn(extras, "trackFront", shape.trackFront);
        shape.trackRear = numberIn(extras, "trackRear", shape.trackRear);
        shape.wheelRadius = numberIn(extras, "wheelRadius", shape.wheelRadius);
        shape.exhausts = placesIn(extras, "exhausts");
        shape.skidPoints = placesIn(extras, "skidPoints");
        shape.headlamps = placesIn(extras, "headlamps");
    }

    if (shapes.empty())
        shapes.create();

    return shapes;
}

Mat4 CarState::world() const
{
    return Mat4::fromTRS(position, rotation, {1.f, 1.f, 1.f});
}

Mat4 CarState::bodyMotion() const
{
    // About where the suspension lets it lean.
    constexpr auto rollCentre = 0.22f;
    auto lean = Quat::fromAxisAngle({0.f, 0.f, 1.f}, roll)
                * Quat::fromAxisAngle({1.f, 0.f, 0.f}, pitch);
    return Mat4::translation({0.f, rollCentre + heave, 0.f}) * lean.toMat4()
           * Mat4::translation({0.f, -rollCentre, 0.f});
}

Vec3 CarState::bodyPoint(const Vec3& point) const
{
    return transformPoint(world() * bodyMotion(), point);
}

Race::Race(RaceTrack trackToUse, const RaceSettings& settingsToUse)
    : track(std::move(trackToUse))
    , settings(settingsToUse)
{
    if (settings.cars.size() > mostCars)
        settings.cars.resize(mostCars);

    RaceBuilder {*this}.build();
}

float Race::kerbRise(float pastEdge) const
{
    // Steepest at the road, as the circuit's kerbs are.
    constexpr auto rounding = 1.6f;
    auto share = std::clamp(pastEdge / settings.kerbWidth, 0.f, 1.f);
    return settings.kerbHeight * (1.f - std::pow(1.f - share, rounding));
}

RaceMoment Race::raceAt(double seconds) const
{
    auto moment = RaceMoment {};

    for (int car = 0; car < runs.size(); ++car)
        moment.cars.add(carAt(car, seconds));

    return moment;
}

CarState Race::carAt(int car, double seconds) const
{
    const auto& run = runs[car];
    auto time = wrapped(seconds, lapSeconds);
    auto read = [&](const LoopCurve& curve)
    { return static_cast<float>(curve.at(time)); };
    auto readShare = [&](const LoopCurve& curve)
    { return static_cast<float>(clampedToOne(curve.at(time))); };

    auto state = CarState {};
    auto distance = track.getLength() * time / lapSeconds + run.ahead.at(time);
    state.distance = wrapped(distance, track.getLength());
    state.lateral = static_cast<float>(run.line.at(distance));
    state.speed = read(run.speed);

    auto spot = track.at(distance, state.lateral);
    auto sway = std::atan2(run.line.rateAt(distance),
                           1.0 - spot.curvature * run.line.at(distance));
    auto facing = [&](double angle)
    {
        return normalize(spot.tangent * static_cast<float>(std::cos(angle))
                         + spot.left * static_cast<float>(std::sin(angle)));
    };
    auto forward = facing(sway + run.yaw.at(time));
    auto left = cross(spot.up, forward);

    auto axes = Mat4 {};
    axes.setColumn(0, {left.x, left.y, left.z, 0.f});
    axes.setColumn(1, {spot.up.x, spot.up.y, spot.up.z, 0.f});
    axes.setColumn(2, {forward.x, forward.y, forward.z, 0.f});
    state.position = spot.position;
    state.rotation = Quat::fromMat4(axes);
    state.velocity = facing(sway) * state.speed;

    state.roll = read(run.roll);
    state.pitch = read(run.pitch);
    state.heave = read(run.heave);
    state.throttle = readShare(run.throttle);
    state.brake = readShare(run.brake);
    state.brakeHeat = readShare(run.brakeHeat);
    state.underbodyContact = readShare(run.underbodyContact);
    auto sample = static_cast<int>(time / lapSeconds * run.gears.size());
    state.gear = run.gears[std::min(sample, run.gears.size() - 1)];
    placeWheels(state, car, time);
    return state;
}

void Race::placeWheels(CarState& state, int car, double seconds) const
{
    const auto& shape = settings.cars[car];
    auto up = state.up();

    for (int index = 0; index < 4; ++index)
    {
        const auto& run = runs[car].wheels[index];
        auto& wheel = state.wheels[index];
        auto spin =
            fullTurn * run.turns * seconds / lapSeconds + run.spinAhead.at(seconds);
        wheel.spin = static_cast<float>(wrapped(spin, fullTurn));
        wheel.slip = static_cast<float>(clampedToOne(run.slip.at(seconds)));

        if (isFront(index))
            wheel.steer = static_cast<float>(runs[car].steer.at(seconds));

        auto foot = shape.hubOf(index);
        foot.y = 0.f;
        auto resting = state.position + state.rotation * foot;
        auto place = track.locate(resting, state.distance);
        auto ground = track.at(place.distance, place.lateral);
        auto pastEdge = ground.pastEdge() + static_cast<float>(tyreHalfWidth);
        wheel.travel = kerbRise(pastEdge) - place.height;
        wheel.contact = resting + up * wheel.travel;
        wheel.onKerb = pastEdge > 0.f && pastEdge <= settings.kerbWidth;
        wheel.offRoad = pastEdge > settings.kerbWidth;
        state.onKerb = state.onKerb || wheel.onKerb;
    }
}

CarNodes::CarNodes(const Model& model)
{
    auto worlds = worldMatrices(model);
    for (int car = 0; car < mostCars; ++car)
    {
        auto root = findNode(model, nameOfCarPart("Car", car));

        if (root >= 0)
            gather(model,
                   {worlds.data(), worlds.size()},
                   worlds[root].inverted(),
                   root,
                   {.car = car});
    }
}

void CarNodes::gather(const Model& model,
                      Span<const Mat4> worlds,
                      const Mat4& intoCar,
                      int node,
                      Piece piece)
{
    constexpr auto wheels =
        Array<const char*, 4> {"WheelFL", "WheelFR", "WheelRL", "WheelRR"};
    constexpr auto hubs = Array<const char*, 4> {"HubFL", "HubFR", "HubRL", "HubRR"};
    const auto& name = model.nodes[node].name;
    auto inCar = intoCar * worlds[node];

    if (name == nameOfCarPart("Body", piece.car))
        piece.part = Part::Body;

    for (int wheel = 0; wheel < wheels.size(); ++wheel)
    {
        auto isWheel = name == nameOfCarPart(wheels[wheel], piece.car);
        auto isHub = name == nameOfCarPart(hubs[wheel], piece.car);

        if (!isWheel && !isHub)
            continue;

        piece.part = isWheel ? Part::Wheel : Part::Hub;
        piece.wheel = wheel;
        piece.hub = inCar.column(3).xyz();
    }

    piece.node = node;
    piece.rest = Mat4::translation(piece.hub * -1.f) * inCar;
    pieces.add(piece);

    for (auto child: model.nodes[node].children)
        gather(model, worlds, intoCar, child, piece);
}

void CarNodes::place(const RaceMoment& moment, Vector<Mat4>& nodeMatrices) const
{
    auto worlds = Array<Mat4, mostCars> {};
    auto bodies = Array<Mat4, mostCars> {};

    for (int car = 0; car < moment.cars.size(); ++car)
    {
        worlds[car] = moment.cars[car].world();
        bodies[car] = worlds[car] * moment.cars[car].bodyMotion();
    }

    for (const auto& piece: pieces)
    {
        auto& placed = nodeMatrices[piece.node];

        if (piece.car >= moment.cars.size())
        {
            placed = Mat4::scale(0.f);
            continue;
        }

        if (piece.part == Part::Car || piece.part == Part::Body)
        {
            placed =
                (piece.part == Part::Car ? worlds : bodies)[piece.car] * piece.rest;
            continue;
        }

        const auto& wheel = moment.cars[piece.car].wheels[piece.wheel];
        auto turned = Quat::fromAxisAngle({0.f, 1.f, 0.f}, wheel.steer);

        if (piece.part == Part::Wheel)
            turned = turned * Quat::fromAxisAngle({1.f, 0.f, 0.f}, wheel.spin);

        placed = worlds[piece.car]
                 * Mat4::translation(piece.hub + Vec3 {0.f, wheel.travel, 0.f})
                 * turned.toMat4() * piece.rest;
    }
}
} // namespace RacewayDemo
