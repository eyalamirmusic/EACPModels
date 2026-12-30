#pragma once

#include "../Common.h"

namespace EACPModels
{
// Seconds of wall time, and how fast action time passes during them.
struct TimeSection
{
    double start = 0.0;
    double end = 0.0;
    double rate = 1.0;
};

// Maps looping wall time to action time that slows, stops or speeds up in
// sections, and passes at rate 1 between them. Every time is evaluated on its
// own, from the exact integral of the rate.
//
// A section may run past either end of the loop: it wraps around the seam. One
// that ends at or before its start is ignored, and where sections overlap the
// last one listed wins. Each rate change is a smoothstep centred on the edge
// between two rates, so the eases leave the action time of the whole loop at
// the sum of rate times duration. An ease shrinks to the shorter of the
// stretches it joins, so a short section still reaches its rate.
class TimeCurve
{
public:
    TimeCurve(double loopSeconds,
              const Vector<TimeSection>& sections,
              double easeSeconds);

    // From 0 at the start of the loop to actionLength() at its end.
    float actionTimeAt(double wallSeconds) const;
    float rateAt(double wallSeconds) const;

    float actionLength() const;
    float loopLength() const;

private:
    struct Piece
    {
        double start = 0.0;
        double duration = 0.0;
        double fromRate = 1.0;
        double toRate = 1.0;
        double actionAtStart = 0.0;
    };

    void addPiece(double duration, double fromRate, double toRate);
    const Piece& pieceAt(double curveSeconds) const;
    double actionSinceFirstPiece(double loopTime) const;

    // The pieces cover one loop from the first ease, which may start before or
    // after the seam.
    Vector<Piece> pieces;
    double loop = 0.0;
    double firstPieceStart = 0.0;
    double totalAction = 0.0;
    double actionAtSeam = 0.0;
};
} // namespace EACPModels
