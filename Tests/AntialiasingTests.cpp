#include "TestHelpers.h"

#include <EACPModels/EACPModels.h>

#include <NanoTest/NanoTest.h>

#include <cmath>

using namespace nano;
using namespace EACPModels;
using namespace TestHelpers;

namespace
{
float reinhard(float value)
{
    return value / (1.f + value);
}

Vec3 grey(float value)
{
    return {value, value, value};
}

const auto flat = Vec3 {};
} // namespace

auto tFlatNormal = test("SpecularAntialiasing/flatNormalKeepsRoughness") = []
{
    for (auto roughness: {0.03f, 0.26f, 0.7f, 1.f})
        check(near(antialiasedRoughness(roughness, flat, flat, {}), roughness));
};

auto tOff = test("SpecularAntialiasing/offKeepsRoughness") = []
{
    auto turn = Vec3 {0.5f, 0.f, 0.f};
    auto off = SpecularAntialiasing::off();
    check(!off.isOn());
    check(SpecularAntialiasing {}.isOn());
    check(antialiasedRoughness(0.06f, turn, turn, off) == 0.06f);
    check(specularKernelRoughness(turn, turn, off) == 0.f);
};

auto tFormula =
    test("SpecularAntialiasing/addsTheNormalsVarianceToAlphaSquared") = []
{
    auto settings = SpecularAntialiasing {0.15f, 0.2f};
    auto alongX = Vec3 {0.1f, 0.f, 0.f};
    auto alongY = Vec3 {0.f, 0.2f, 0.f};

    auto kernel = specularKernelRoughness(alongX, alongY, settings);
    check(near(kernel, 2.f * 0.15f * (0.01f + 0.04f)));

    auto alphaSquared = std::pow(0.3f, 4.f) + kernel;
    check(near(antialiasedRoughness(0.3f, alongX, alongY, settings),
               std::sqrt(std::sqrt(alphaSquared))));
};

auto tWidens = test("SpecularAntialiasing/widensMoreWhereTheNormalTurnsFaster") = []
{
    auto previous = antialiasedRoughness(0.1f, flat, flat, {});

    for (auto turn: {0.05f, 0.1f, 0.2f, 0.4f})
    {
        auto widened = antialiasedRoughness(0.1f, {turn, 0.f, 0.f}, flat, {});
        check(widened > previous);
        previous = widened;
    }
};

auto tCapped = test("SpecularAntialiasing/thresholdCapsTheWidening") = []
{
    auto settings = SpecularAntialiasing {0.15f, 0.05f};
    auto sharpTurn = Vec3 {4.f, 0.f, 0.f};

    check(near(specularKernelRoughness(sharpTurn, sharpTurn, settings), 0.05f));

    auto capped = std::sqrt(std::sqrt(std::pow(0.06f, 4.f) + 0.05f));
    check(near(antialiasedRoughness(0.06f, sharpTurn, sharpTurn, settings), capped));
    check(antialiasedRoughness(1.f, sharpTurn, sharpTurn, settings) == 1.f);
};

auto tRoundTrip = test("LumaWeightedResolve/expandUndoesCompress") = []
{
    for (auto weight: {0.f, 0.5f, 1.f, 1.6f, 4.f})
        for (auto colour: {Vec3 {}, grey(0.04f), Vec3 {1.f, 0.5f, 0.2f}, grey(30.f)})
        {
            auto stored = compressForResolve(colour, weight);
            auto back = expandAfterResolve(stored, weight);
            check(nearPerAxis(back, colour, 1e-4f * (1.f + resolveLuma(colour))));
        }
};

auto tZeroWeight = test("LumaWeightedResolve/zeroWeightStoresRadianceUnchanged") = []
{
    auto colour = Vec3 {3.f, 0.25f, 0.01f};
    check(nearPerAxis(compressForResolve(colour, 0.f), colour, 0.f));
    check(nearPerAxis(expandAfterResolve(colour, 0.f), colour, 0.f));
};

auto tBounded = test("LumaWeightedResolve/storedLumaStaysBelowOneOverWeight") = []
{
    for (auto value: {0.1f, 10.f, 1000.f})
        check(resolveLuma(compressForResolve(grey(value), 2.f)) < 0.5f);

    auto impossible = expandAfterResolve(grey(5.f), 1.f);
    check(std::isfinite(impossible.x) && impossible.x > 0.f);
};

// A pixel half covered by a highlight of 20 and half by a background of
// 0.05: averaged as radiance it tonemaps nearly white; averaged as stored
// values it lands where averaging the tonemapped samples does.
auto tEdge =
    test("LumaWeightedResolve/brightEdgeResolvesAsTonemappedSamplesAverage") = []
{
    auto highlight = grey(20.f);
    auto background = grey(0.05f);
    auto tonemappedAverage = 0.5f * (reinhard(highlight.x) + reinhard(background.x));

    auto plain = reinhard((highlight.x + background.x) * 0.5f);

    auto storedAverage =
        (compressForResolve(highlight, 1.f) + compressForResolve(background, 1.f))
        * 0.5f;
    auto weighted = reinhard(expandAfterResolve(storedAverage, 1.f).x);

    check(plain > 0.9f);
    check(near(weighted, tonemappedAverage, 1e-4f));
};
