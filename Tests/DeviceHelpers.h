#pragma once

#include <eacp/GPU/GPU.h>

// What several device test files share: TestHelpers.h for code that needs a
// GPU device.
namespace DeviceHelpers
{
template <typename Record>
void recordAndWait(Record&& record)
{
    auto commands = eacp::GPU::Device::shared().makeCommandBuffer();

    {
        auto pass = commands.beginCompute();
        record(pass);
    }

    commands.commit();
}
} // namespace DeviceHelpers
