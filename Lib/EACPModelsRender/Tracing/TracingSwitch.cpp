#include "TracingSwitch.h"

#include "../Renderer.h"

namespace EACPModels::Render
{
TracingChoice TracingChoice::from(const RenderOptions& options)
{
    auto choice = TracingChoice {};
    choice.reflections = options.rtReflections;
    choice.shadows = options.rtShadows;
    choice.occlusion = options.rtAo;
    choice.globalIllumination = options.rtGlobalIllumination;
    choice.reflectionProbe = options.reflectionProbe;
    choice.temporalAntialiasing = options.temporalAntialiasing.enabled;
    choice.sampleShading = options.sampleShading;
    choice.sampleCount = options.sampleCount;
    return choice;
}

void TracingChoice::applyTo(RenderOptions& options) const
{
    options.rtReflections = reflections;
    options.rtShadows = shadows;
    options.rtAo = occlusion;
    options.rtGlobalIllumination = globalIllumination;
    options.reflectionProbe = reflectionProbe;
    options.temporalAntialiasing.enabled = temporalAntialiasing;
    options.sampleShading = sampleShading;
    options.sampleCount = sampleCount;
}

bool TracingChoice::isOn() const
{
    return reflections || shadows || occlusion || globalIllumination;
}

TracingSwitch::TracingSwitch(bool waitsToUse)
    : waits(waitsToUse)
{
}

void TracingSwitch::setWaits(bool waitsToUse)
{
    waits = waitsToUse;
}

bool TracingSwitch::isWaiting(const RenderOptions& asked) const
{
    return waits && !ready && shown.has_value()
           && shown->isOn() != asked.anyRayTracing();
}

bool TracingSwitch::show(const RenderOptions& asked)
{
    auto endsWait =
        ready && shown.has_value() && shown->isOn() != asked.anyRayTracing();

    shown = TracingChoice::from(asked);
    tracingReady = false;
    ready = false;
    return endsWait;
}

const TracingChoice& TracingSwitch::getShown() const
{
    static const auto none = TracingChoice {};
    return shown.has_value() ? *shown : none;
}

void TracingSwitch::setTracingReady()
{
    tracingReady = true;
}

bool TracingSwitch::isTracingReady() const
{
    return tracingReady;
}

void TracingSwitch::setReady(bool isReady)
{
    ready = isReady;
}
} // namespace EACPModels::Render
