#include "Benchmark.h"
#include "VaultView.h"

#include <eacp/Core/Utils/Console.h>
#include <eacp/Core/Utils/Format.h>
#include <eacp/Core/Utils/Time.h>

#include <tuple>

namespace VaultDemo
{
namespace
{
constexpr auto benchWidth = 480;
constexpr auto benchHeight = 270;
} // namespace

int runBenchmark(const std::optional<FilePath>& file)
{
    if (!GPU::Device::shared().isValid())
    {
        Console::print("Vault --bench: no GPU device");
        return 1;
    }

    auto view = VaultView {file};

    if (!view.loading.finishNow())
        return 1;

    removeSubviews(view);
    view.setBounds(
        {0.f, 0.f, static_cast<float>(benchWidth), static_cast<float>(benchHeight)});

    if (!view.isLoaded())
    {
        Console::print(Strings::format("Vault --bench: {}", view.loadError()));
        return 1;
    }

    auto importMilliseconds =
        Time::millisecondsPerRun(0, 3, [] { std::ignore = importVault(); });
    Console::print(Strings::format(
        "Vault --bench: Vault.glb imported, textures transcoded: {:.1f} ms",
        importMilliseconds));

    view.followFlyThrough();
    auto milliseconds = Time::millisecondsPerRun(
        2, 10, [&] { std::ignore = view.renderToImage(1.f); });
    Console::print(Strings::format(
        "Vault --bench: {}x{} off-screen frame with read-back: {:.2f} ms "
        "({:.0f} fps)",
        benchWidth,
        benchHeight,
        milliseconds,
        milliseconds > 0.0 ? 1000.0 / milliseconds : 0.0));
    return 0;
}
} // namespace VaultDemo
