#include "LiveSky.h"

#include <eacp/Core/Platform/Platform.h>

#include <algorithm>
#include <utility>

namespace SunkenTempleDemo
{
LiveSky::LiveSky(const Blocks::Atmosphere& first)
    : shown(first)
    , from(first)
    , to(first)
    , next(first)
{
}

bool LiveSky::follow(const Blocks::AtmosphereSettings& settings)
{
    if (building == SkyBuilding::AtOnce)
    {
        shown.set(settings);
        return true;
    }

    build(settings);
    return moveOn();
}

void LiveSky::jumpTo(const Blocks::AtmosphereSettings& settings)
{
    worker.wait();
    isBuilding = false;

    if (shown.getSettings() != settings)
        shown.set(settings);

    framesMoved = framesOnTheWay;
}

void LiveSky::build(const Blocks::AtmosphereSettings& settings)
{
    if (isBuilding)
        ++framesBuilding;

    if (isBuilding && isOnWorker && built.load(std::memory_order_acquire))
        takeFinished();

    if (!isBuilding)
        startBuilding(settings);

    if (!isOnWorker && next.advance())
        takeFinished();
}

void LiveSky::startBuilding(const Blocks::AtmosphereSettings& settings)
{
    isBuilding = true;
    framesBuilding = 0;
    built.store(false, std::memory_order_relaxed);
    isOnWorker = building == SkyBuilding::OnWorkers && eacp::Platform::hasThreads()
                 && worker.submit(
                     [this, settings]
                     {
                         next.set(settings);
                         built.store(true, std::memory_order_release);
                     });

    if (!isOnWorker)
    {
        framesBuilding = 1;
        next.begin(settings);
    }
}

void LiveSky::takeFinished()
{
    isBuilding = false;
    std::swap(from, shown);
    std::swap(to, next);
    framesOnTheWay = std::max(framesBuilding, 1);
    framesMoved = 0;
}

bool LiveSky::moveOn()
{
    if (framesMoved >= framesOnTheWay)
        return false;

    ++framesMoved;
    shown.setBetween(from,
                     to,
                     static_cast<float>(framesMoved)
                         / static_cast<float>(framesOnTheWay));
    return true;
}
} // namespace SunkenTempleDemo
