#include "Staging.h"

#include <algorithm>

namespace EACPModels
{
StagedMoment stagedAt(const HeldFeet& performer,
                      float time,
                      const Vector<StrikeAim>& aims,
                      const std::optional<Gaze>& gaze)
{
    auto held = performer.at(time);
    auto result =
        StagedMoment {.moment = held.moment, .pelvisShift = held.pelvisShift};
    auto striking = 0.f;

    for (const auto& aim: aims)
    {
        auto aimed = aimedAt(performer, held.moment, result.moment.body, time, aim);
        result.moment.body = aimed.moment.body;
        striking = std::max(striking, aimed.weight);
        result.aimed.add(aimed);
    }

    if (gaze)
    {
        const auto& performance = performer.getPerformance();
        auto here = *gaze;
        here.target = held.moment.footing.toLocal(gaze->target)
                      * (1.f / performance.getCharacterScale());
        here.chestShare *= 1.f - striking;
        result.moment.body =
            lookingAt(performance.getFit(), result.moment.body, here);
    }

    return result;
}
} // namespace EACPModels
