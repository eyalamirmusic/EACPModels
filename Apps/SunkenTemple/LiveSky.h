#pragma once

#include <EACPModels/Common.h>
#include <EACPModelsBlocks/Sky/Atmosphere.h>

#include <eacp/Core/Threads/ThreadPool.h>

#include <atomic>

namespace SunkenTempleDemo
{
using namespace EACPModels;

enum class SkyBuilding
{
    // On eacp's worker threads, or in parts where there are none.
    OnWorkers,
    // A part each frame, which every run does alike.
    InParts,
    // Each frame its own sky, before follow returns: for stills.
    AtOnce
};

// An atmosphere that keeps up with a changing sky without holding the frame
// up, whose tables take milliseconds to build. What it shows goes evenly from
// one finished sky to the next, over as many frames as the next takes to
// build, so the light never steps.
class LiveSky
{
public:
    // Shows first until it is asked for another.
    explicit LiveSky(const Blocks::Atmosphere& first);

    // Asks for this sky, and returns whether another atmosphere is shown than
    // before the call: on its way to the last one asked for and finished.
    bool follow(const Blocks::AtmosphereSettings& settings);

    // This sky before returning.
    void jumpTo(const Blocks::AtmosphereSettings& settings);

    const Blocks::Atmosphere& getAtmosphere() const { return shown; }

    SkyBuilding building = SkyBuilding::OnWorkers;

private:
    void build(const Blocks::AtmosphereSettings& settings);
    void startBuilding(const Blocks::AtmosphereSettings& settings);
    void takeFinished();
    bool moveOn();

    Blocks::Atmosphere shown;
    Blocks::Atmosphere from;
    Blocks::Atmosphere to;
    Blocks::Atmosphere next;

    int framesBuilding = 0;
    int framesOnTheWay = 1;
    int framesMoved = 1;
    bool isBuilding = false;
    bool isOnWorker = false;
    std::atomic<bool> built = false;
    eacp::Threads::TaskGroup worker;
};
} // namespace SunkenTempleDemo
