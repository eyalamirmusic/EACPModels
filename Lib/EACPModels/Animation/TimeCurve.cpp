#include "TimeCurve.h"

#include <algorithm>
#include <cmath>

namespace EACPModels
{
namespace
{
// Edges closer than this are one edge, so that sections meant to touch leave no
// sliver between them.
constexpr auto sameEdgeSeconds = 1e-6;

struct RateChange
{
    double time = 0.0;
    double rate = 1.0;
};

double wrapSeconds(double seconds, double loop)
{
    if (loop <= 0.0 || !std::isfinite(seconds))
        return 0.0;

    auto result = std::fmod(seconds, loop);

    if (result < 0.0)
        result += loop;

    return result < loop ? result : 0.0;
}

bool isSameEdge(double a, double b, double loop)
{
    auto distance = std::abs(a - b);
    return std::min(distance, loop - distance) < sameEdgeSeconds;
}

Vector<double> sectionEdges(const Vector<TimeSection>& sections, double loop)
{
    auto edges = Vector<double> {};

    auto addEdge = [&](double seconds)
    {
        auto edge = wrapSeconds(seconds, loop);
        auto isKnown =
            std::any_of(edges.begin(),
                        edges.end(),
                        [&](double known) { return isSameEdge(known, edge, loop); });

        if (!isKnown)
            edges.add(edge);
    };

    for (const auto& section: sections)
    {
        if (section.end <= section.start)
            continue;

        addEdge(section.start);
        addEdge(section.end);
    }

    std::sort(edges.begin(), edges.end());
    return edges;
}

double
    sectionRateAt(const Vector<TimeSection>& sections, double loop, double seconds)
{
    auto rate = 1.0;

    for (const auto& section: sections)
    {
        if (wrapSeconds(seconds - section.start, loop) < section.end - section.start)
            rate = section.rate;
    }

    return rate;
}

double secondsToNext(const Vector<double>& edges, int index, double loop)
{
    auto isLast = index + 1 == edges.size();
    return isLast ? edges[0] + loop - edges[index] : edges[index + 1] - edges[index];
}

Vector<RateChange> findRateChanges(const Vector<TimeSection>& sections, double loop)
{
    auto edges = sectionEdges(sections, loop);
    auto stretches = Vector<RateChange> {};

    for (int i = 0; i < edges.size(); ++i)
    {
        auto middle = edges[i] + secondsToNext(edges, i, loop) * 0.5;
        stretches.add({edges[i], sectionRateAt(sections, loop, middle)});
    }

    auto changes = Vector<RateChange> {};

    for (int i = 0; i < stretches.size(); ++i)
    {
        const auto& before = i > 0 ? stretches[i - 1] : stretches.back();

        if (stretches[i].rate != before.rate)
            changes.add(stretches[i]);
    }

    return changes;
}

// The integral of smoothstep from 0 to amount.
double smoothstepArea(double amount)
{
    return amount * amount * amount * (1.0 - amount * 0.5);
}
} // namespace

TimeCurve::TimeCurve(double loopSeconds,
                     const Vector<TimeSection>& sections,
                     double easeSeconds)
    : loop(std::max(loopSeconds, 0.0))
{
    auto changes = findRateChanges(sections, loop);

    if (changes.empty())
    {
        auto rate = sectionRateAt(sections, loop, 0.0);
        addPiece(loop, rate, rate);
        return;
    }

    auto times = Vector<double> {};

    for (const auto& change: changes)
        times.add(change.time);

    auto count = changes.size();
    auto eases = Vector<double> {};

    for (int i = 0; i < count; ++i)
    {
        auto before = secondsToNext(times, (i + count - 1) % count, loop);
        auto after = secondsToNext(times, i, loop);
        eases.add(std::clamp(easeSeconds, 0.0, std::min(before, after)));
    }

    firstPieceStart = times[0] - eases[0] * 0.5;

    for (int i = 0; i < count; ++i)
    {
        auto rate = changes[i].rate;
        auto easesInside = (eases[i] + eases[(i + 1) % count]) * 0.5;

        addPiece(eases[i], changes[(i + count - 1) % count].rate, rate);
        addPiece(secondsToNext(times, i, loop) - easesInside, rate, rate);
    }

    actionAtSeam = actionSinceFirstPiece(0.0);
}

float TimeCurve::actionTimeAt(double wallSeconds) const
{
    auto action = actionSinceFirstPiece(wrapSeconds(wallSeconds, loop));
    return static_cast<float>(action - actionAtSeam);
}

float TimeCurve::rateAt(double wallSeconds) const
{
    auto time = wrapSeconds(wrapSeconds(wallSeconds, loop) - firstPieceStart, loop);
    const auto& piece = pieceAt(time);

    if (piece.duration <= 0.0)
        return static_cast<float>(piece.toRate);

    auto amount = std::clamp((time - piece.start) / piece.duration, 0.0, 1.0);
    auto eased = amount * amount * (3.0 - 2.0 * amount);
    return static_cast<float>(std::lerp(piece.fromRate, piece.toRate, eased));
}

float TimeCurve::actionLength() const
{
    return static_cast<float>(totalAction);
}

float TimeCurve::loopLength() const
{
    return static_cast<float>(loop);
}

void TimeCurve::addPiece(double duration, double fromRate, double toRate)
{
    auto start = pieces.empty() ? 0.0 : pieces.back().start + pieces.back().duration;
    auto length = std::max(duration, 0.0);

    pieces.add({start, length, fromRate, toRate, totalAction});
    totalAction += length * (fromRate + toRate) * 0.5;
}

const TimeCurve::Piece& TimeCurve::pieceAt(double curveSeconds) const
{
    auto next = std::upper_bound(pieces.begin(),
                                 pieces.end(),
                                 curveSeconds,
                                 [](double seconds, const Piece& piece)
                                 { return seconds < piece.start; });

    return next == pieces.begin() ? *next : *(next - 1);
}

double TimeCurve::actionSinceFirstPiece(double loopTime) const
{
    auto time = loopTime - firstPieceStart;
    auto loopsBefore = std::floor(loop > 0.0 ? time / loop : 0.0);
    auto pieceTime = time - loopsBefore * loop;
    const auto& piece = pieceAt(pieceTime);

    auto elapsed = std::clamp(pieceTime - piece.start, 0.0, piece.duration);
    auto amount = piece.duration > 0.0 ? elapsed / piece.duration : 0.0;
    auto gained =
        piece.fromRate * elapsed
        + (piece.toRate - piece.fromRate) * piece.duration * smoothstepArea(amount);

    return loopsBefore * totalAction + piece.actionAtStart + gained;
}
} // namespace EACPModels
