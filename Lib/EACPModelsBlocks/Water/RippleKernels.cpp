#include "RippleKernels.h"

namespace EACPModels::Blocks
{
using namespace eacp::GPU;

namespace
{
struct RippleNeighbours
{
    UInt centre;
    UInt left;
    UInt right;
    UInt back;
    UInt front;
};

// The four cells around this one; across an edge, the cell itself.
RippleNeighbours
    rippleNeighbours(const auto& cell, const UInt& columns, const UInt& rows)
{
    auto row = cell.y * columns;
    auto left = select(cell.x > 0u, cell.x - 1u, cell.x);
    auto right = min(cell.x + 1u, columns - 1u);
    auto back = select(cell.y > 0u, cell.y - 1u, cell.y);
    auto front = min(cell.y + 1u, rows - 1u);
    return {row + cell.x,
            row + left,
            row + right,
            back * columns + cell.x,
            front * columns + cell.x};
}

// The flows in from the four neighbours, added up.
Float rippleLaplacian(const RippleNeighbours& cells,
                      const auto& valueAt,
                      const Float& scaleX,
                      const Float& scaleZ)
{
    auto centre = valueAt(cells.centre);
    auto alongX = (valueAt(cells.left) - centre) + (valueAt(cells.right) - centre);
    auto alongZ = (valueAt(cells.back) - centre) + (valueAt(cells.front) - centre);
    return alongX * scaleX + alongZ * scaleZ;
}

// The integral of (halfChord^2 - t^2)^3 from 0 to t.
Float sweptPotential(const Float& t, const Float& halfChordSquared)
{
    auto h2 = halfChordSquared;
    auto t2 = t * t;
    return t * (h2 * h2 * h2 + t2 * (t2 * (0.6f * h2 - t2 / 7.f) - h2 * h2));
}
} // namespace

void RipplePotentialKernel::define()
{
    auto p = threadPosition();
    auto position = placement.xy()
                    + (float2(toFloat(p.x), toFloat(p.y)) + 0.5f) * placement.zw();

    auto total = var(constant(0.f));
    auto index = var(0u);
    auto addDisturbance = [&]
    {
        auto path = disturbances.read4(index.get() * 2u);
        auto shape = disturbances.read4(index.get() * 2u + 1u);

        // Lengths from here on are in radii.
        auto fromStart = (position - path.xy()) / shape.x();
        auto along = dot(fromStart, path.zw());
        auto across = fromStart.x() * path.w() - fromStart.y() * path.z();
        auto halfChordSquared = 1.f - across * across;

        auto addWithinReach = [&]
        {
            auto halfChord = sqrt(halfChordSquared);
            auto from = clamp(-along, -halfChord, halfChord);
            auto to = clamp(shape.z() / shape.x() - along, -halfChord, halfChord);
            auto stroke = sweptPotential(to, halfChordSquared)
                          - sweptPotential(from, halfChordSquared);
            auto inside = max(halfChordSquared - along * along, 0.f);
            auto drop = inside * inside * inside;
            total = total.get() + select(shape.z() > 0.f, stroke, drop) * shape.y();
        };
        ifThen(halfChordSquared > 0.f, addWithinReach);

        index = index.get() + 1u;
    };
    loop(index.get() < disturbanceCount, addDisturbance);

    write(potential, p.y * gridWidth() + p.x, total.get());
}

void RippleDisturbKernel::define()
{
    auto cells = rippleNeighbours(threadPosition(), gridWidth(), gridHeight());
    auto potentialAt = [&](const UInt& index) { return potential[index]; };
    auto raised =
        rippleLaplacian(cells, potentialAt, curvatureScale.x(), curvatureScale.y());
    auto state = previous.read2(cells.centre);
    write(next, cells.centre, float2(state.x() + raised, state.y()));
}

void RippleStepKernel::define()
{
    auto cells = rippleNeighbours(threadPosition(), gridWidth(), gridHeight());
    auto heightAt = [&](const UInt& index) { return previous.read2(index).x(); };
    auto pull = rippleLaplacian(cells, heightAt, motion.x(), motion.y());
    auto state = previous.read2(cells.centre);
    auto velocity = (state.y() + pull) * motion.z();
    write(next, cells.centre, float2(state.x() + velocity * motion.w(), velocity));
}
} // namespace EACPModels::Blocks
