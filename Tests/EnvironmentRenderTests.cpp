#include "RenderTestHelpers.h"

#include <EACPModels/Lighting/Directions.h>
#include <EACPModels/Lighting/SpecularBrdf.h>
#include <EACPModelsRender/EACPModelsRender.h>

#include <NanoTest/NanoTest.h>
#include <eacp/Core/Maths/Maths.h>
#include <eacp/Core/Utils/Format.h>
#include <eacp/GPU/GPU.h>
#include <eacp/TestSupport/Pixels.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <span>

using namespace nano;
using namespace EACPModels;
using namespace EACPModels::Render;
using namespace eacp::GPU;
using namespace RenderTestHelpers;
using eacp::Graphics::Color;
using eacp::Graphics::Image;
using eacp::Testing::isNearColor;

namespace
{
EnvironmentSettings smallSettings()
{
    auto settings = EnvironmentSettings {};
    settings.cubeSize = 32;
    settings.specularSize = 16;
    settings.specularLevels = 3;
    settings.specularSampleCount = 64;
    settings.brdfLutSize = 16;
    settings.brdfLutSampleCount = 256;
    return settings;
}

Vec3 directionColour(const Vec3& direction)
{
    return normalize(direction) * 0.5f + Vec3 {0.5f, 0.5f, 0.5f};
}

HdrImage directionalEquirect()
{
    auto image = HdrImage::filled(256, 128, {});

    for (int y = 0; y < image.height; ++y)
        for (int x = 0; x < image.width; ++x)
        {
            auto uv = Vec2 {(x + 0.5f) / image.width, (y + 0.5f) / image.height};
            image.set(x, y, directionColour(equirectDirection(uv)));
        }

    return image;
}

// A dim sky with small, very bright patches, as a studio's lights are: a
// cube's coarse levels average the patches in, which any other filter shows.
HdrImage contrastEquirect()
{
    auto image = HdrImage::filled(256, 128, {0.05f, 0.05f, 0.05f});

    for (int patch = 0; patch < 7; ++patch)
    {
        auto left = 17 + 37 * patch;
        auto top = 20 + 13 * patch;
        auto brightness = 10.f + 10.f * static_cast<float>(patch);

        for (int y = top; y < top + 3; ++y)
            for (int x = left; x < left + 5; ++x)
                image.set(
                    x, y, Vec3 {brightness, brightness * 0.8f, brightness * 0.6f});
    }

    return image;
}

bool nearRelative(const Vec3& actual, const Vec3& expected, float tolerance)
{
    auto within = [&](float a, float e)
    { return std::abs(a - e) <= tolerance * std::max(1.f, std::abs(e)); };

    return within(actual.x, expected.x) && within(actual.y, expected.y)
           && within(actual.z, expected.z);
}

struct SkyCamera
{
    Mat4 view;
    Mat4 projection = Mat4::perspective(1.f, 1.2f, 0.1f, 100.f);
};

// Bakes on its frame, then draws the sky: the one place a test gets a Frame.
struct EnvironmentView final : GPUView
{
    EnvironmentView(EnvironmentLighting& environmentToUse,
                    const SkyCamera& cameraToUse)
        : environment(environmentToUse)
        , camera(cameraToUse)
    {
        setSampleCount(1);
    }

    void render(Frame& frame) override
    {
        environment.bake(frame);

        auto options = SkyOptions {};
        options.colorFormat = pixelFormatFor(frame.drawableFormat());
        options.sampleCount = sampleCount();
        options.depth = false;

        auto pass = frame.beginPass({Color::black()});
        sky.draw(pass, environment, camera.view, camera.projection, options);
    }

    EnvironmentLighting& environment;
    SkyCamera camera;
    SkyRenderer sky;
};

Image bakeAndDrawSky(EnvironmentLighting& environment,
                     const SkyCamera& camera = {},
                     int size = 64)
{
    auto view = EnvironmentView {environment, camera};
    view.setBounds({0.f, 0.f, static_cast<float>(size), static_cast<float>(size)});
    return view.renderToImage(1.f);
}

Vector<float> readHalfLevel(const Texture& texture, int level, int slice)
{
    auto width = mipExtent(texture.width(), level);
    auto height = mipExtent(texture.height(), level);
    auto channels = formatChannels(texture.format());
    auto halves = Vector<std::uint16_t> {};
    halves.resize(width * height * channels);
    texture.readSubresource(TextureRegion::wholeLevel(level, slice), halves.data());

    auto values = Vector<float> {};
    values.resize(halves.size());
    for (int i = 0; i < halves.size(); ++i)
        values[i] = halfToFloat(halves[i]);

    return values;
}

Vec3 rgbAt(const Vector<float>& rgba, int width, int x, int y)
{
    auto index = (y * width + x) * 4;
    return {rgba[index], rgba[index + 1], rgba[index + 2]};
}

bool near(const Vec3& a, const Vec3& b, float tolerance)
{
    return std::abs(a.x - b.x) <= tolerance && std::abs(a.y - b.y) <= tolerance
           && std::abs(a.z - b.z) <= tolerance;
}

CubePrefilterSettings smallPrefilter(bool useGpuMipGeneration)
{
    return {.size = 16,
            .levels = 5,
            .sampleCount = 64,
            .useGpuMipGeneration = useGpuMipGeneration};
}

// Clears level 0 of a source cube to one colour, then prefilters it.
struct ConstantCubeView final : GPUView
{
    ConstantCubeView(CubePrefilter& prefilterToUse, int size, const Vec3& valueToUse)
        : prefilter(prefilterToUse)
        , source(Device::shared().makeTexture(CubePrefilter::sourceDescriptor(size),
                                              nullptr))
        , value(valueToUse)
    {
        setSampleCount(1);
        setBounds({0.f, 0.f, 8.f, 8.f});
    }

    void render(Frame& frame) override
    {
        for (int face = 0; face < cubeFaceCount; ++face)
        {
            auto target = ColorTarget {&source};
            target.clearColor = {value.x, value.y, value.z, 1.f};
            target.slice = face;
            auto pass = frame.beginMultiTargetPass(std::span {&target, 1});
        }

        recorded = prefilter.record(frame, source);
        auto pass = frame.beginPass({Color::black()});
    }

    CubePrefilter& prefilter;
    Texture source;
    Vec3 value;
    bool recorded = false;
};

void checkEveryTexelIs(const Texture& cube, const Vec3& value)
{
    for (int level = 0; level < cube.mipLevels(); ++level)
        for (int face = 0; face < cubeFaceCount; ++face)
        {
            auto size = mipExtent(cube.width(), level);
            auto rgba = readHalfLevel(cube, level, face);
            auto mismatches = 0;

            for (int y = 0; y < size; ++y)
                for (int x = 0; x < size; ++x)
                    if (!near(rgbAt(rgba, size, x, y), value, 0.01f))
                        ++mismatches;

            check(
                mismatches == 0,
                eacp::Strings::format(
                    "level {} face {}: {} texels differ", level, face, mismatches));
        }
}

void checkConstantCubePrefilters(CubePrefilter& prefilter,
                                 int sourceSize,
                                 const Vec3& value)
{
    auto view = ConstantCubeView {prefilter, sourceSize, value};
    check(view.renderToImage(1.f).isValid());
    check(view.recorded);
    checkEveryTexelIs(view.source, value);
    checkEveryTexelIs(prefilter.specularCube(), value);
}

struct RejectedSourceView final : GPUView
{
    RejectedSourceView(CubePrefilter& prefilterToUse, const Texture& sourceToUse)
        : prefilter(prefilterToUse)
        , source(sourceToUse)
    {
        setSampleCount(1);
        setBounds({0.f, 0.f, 8.f, 8.f});
    }

    void render(Frame& frame) override
    {
        recorded = prefilter.record(frame, source);
        auto pass = frame.beginPass({Color::black()});
    }

    CubePrefilter& prefilter;
    const Texture& source;
    bool recorded = true;
};
} // namespace

auto tCubeFacesFollowConvention = test("EnvironmentDevice/equirectToCubeFaces") = []
{
    if (!hasDevice())
        return;

    auto environment =
        EnvironmentLighting::fromHdr(directionalEquirect(), smallSettings());
    check(environment.isValid());
    if (!environment.isValid())
        return;

    check(bakeAndDrawSky(environment).isValid());
    check(environment.isBaked());

    const auto& cube = environment.environmentCube();
    auto size = cube.width();
    check(cube.isCube() && size == 32);

    const int texels[][2] = {{3, 3}, {16, 16}, {28, 7}, {9, 25}};

    for (int face = 0; face < cubeFaceCount; ++face)
    {
        auto rgba = readHalfLevel(cube, 0, face);

        for (const auto& texel: texels)
        {
            auto uv = Vec2 {(texel[0] + 0.5f) / size, (texel[1] + 0.5f) / size};
            auto expected = directionColour(cubeFaceDirection(face, uv));
            auto actual = rgbAt(rgba, size, texel[0], texel[1]);
            check(near(actual, expected, 0.03f));
        }
    }
};

auto tDrawnMipsMatchGenerated =
    test("EnvironmentDevice/drawnCubeMipsMatchGeneratedOnes") = []
{
    if (!hasDevice())
        return;

    auto drawnSettings = smallSettings();
    drawnSettings.useGpuMipGeneration = false;

    auto generated =
        EnvironmentLighting::fromHdr(contrastEquirect(), smallSettings());
    auto drawn = EnvironmentLighting::fromHdr(contrastEquirect(), drawnSettings);
    check(generated.isValid() && drawn.isValid());
    if (!generated.isValid() || !drawn.isValid())
        return;

    check(bakeAndDrawSky(generated).isValid());
    check(bakeAndDrawSky(drawn).isValid());
    check(drawn.environmentMaxLevel() == generated.environmentMaxLevel());

    auto& cube = drawn.environmentCube();

    for (int level = 0; level < cube.mipLevels(); ++level)
    {
        auto size = mipExtent(cube.width(), level);
        auto mismatches = 0;

        for (int face = 0; face < cubeFaceCount; ++face)
        {
            auto expected = readHalfLevel(generated.environmentCube(), level, face);
            auto actual = readHalfLevel(cube, level, face);

            for (int y = 0; y < size; ++y)
                for (int x = 0; x < size; ++x)
                    if (!nearRelative(rgbAt(actual, size, x, y),
                                      rgbAt(expected, size, x, y),
                                      0.01f))
                        ++mismatches;
        }

        check(
            mismatches == 0,
            eacp::Strings::format("level {}: {} texels differ", level, mismatches));
    }
};

auto tPrefilterKeepsConstant =
    test("EnvironmentDevice/prefilterKeepsConstantRadiance") = []
{
    if (!hasDevice())
        return;

    auto value = Vec3 {0.5f, 1.25f, 2.f};
    auto environment = EnvironmentLighting::fromHdr(HdrImage::filled(64, 32, value),
                                                    smallSettings());
    check(environment.isValid());
    if (!environment.isValid())
        return;

    check(bakeAndDrawSky(environment).isValid());

    const auto& specular = environment.specularCube();
    check(specular.mipLevels() == 3);
    check(environment.specularMaxLevel() == 2.f);

    for (int level = 0; level < specular.mipLevels(); ++level)
    {
        auto size = mipExtent(specular.width(), level);

        for (int face = 0; face < cubeFaceCount; ++face)
        {
            auto rgba = readHalfLevel(specular, level, face);
            check(near(rgbAt(rgba, size, 0, 0), value, 0.02f));
            check(near(rgbAt(rgba, size, size / 2, size / 2), value, 0.02f));
            check(near(rgbAt(rgba, size, size - 1, size - 1), value, 0.02f));
        }
    }

    auto irradiance = environment.irradiance().evaluate({0.3f, -0.8f, 0.5f});
    check(near(irradiance, value, 0.01f));
};

auto tCubePrefilterKeepsConstant =
    test("EnvironmentDevice/cubePrefilterKeepsConstantSource") = []
{
    if (!hasDevice())
        return;

    for (auto useGpuMipGeneration: {true, false})
    {
        auto prefilter = CubePrefilter {smallPrefilter(useGpuMipGeneration)};
        check(prefilter.isValid());
        if (!prefilter.isValid())
            return;

        check(prefilter.specularCube().mipLevels() == 5);
        check(prefilter.maxLevel() == 4.f);
        checkConstantCubePrefilters(prefilter, 32, {0.5f, 1.25f, 2.f});
    }
};

auto tCubePrefilterTakesAnotherSource =
    test("EnvironmentDevice/cubePrefilterTakesAnotherSource") = []
{
    if (!hasDevice())
        return;

    for (auto useGpuMipGeneration: {true, false})
    {
        auto prefilter = CubePrefilter {smallPrefilter(useGpuMipGeneration)};
        check(prefilter.isValid());
        if (!prefilter.isValid())
            return;

        checkConstantCubePrefilters(prefilter, 32, {0.5f, 1.25f, 2.f});
        checkConstantCubePrefilters(prefilter, 32, {3.f, 0.25f, 0.75f});
        checkConstantCubePrefilters(prefilter, 64, {0.1f, 0.6f, 1.5f});
        checkConstantCubePrefilters(prefilter, 1, {1.f, 0.2f, 0.4f});
    }
};

auto tCubePrefilterRejectsFlatTexture =
    test("EnvironmentDevice/cubePrefilterRejectsFlatTexture") = []
{
    if (!hasDevice())
        return;

    auto descriptor = CubePrefilter::sourceDescriptor(16);
    descriptor.kind = TextureType::TwoD;
    auto flat = Device::shared().makeTexture(descriptor, nullptr);
    auto prefilter = CubePrefilter {smallPrefilter(true)};
    auto view = RejectedSourceView {prefilter, flat};
    check(flat.isValid());
    check(view.renderToImage(1.f).isValid());
    check(!view.recorded);
};

auto tPrefilterBlursWithRoughness =
    test("EnvironmentDevice/prefilterBlursWithRoughness") = []
{
    if (!hasDevice())
        return;

    auto environment =
        EnvironmentLighting::fromHdr(directionalEquirect(), smallSettings());
    if (!environment.isValid())
        return;

    check(bakeAndDrawSky(environment).isValid());

    const auto& specular = environment.specularCube();
    auto sharp = readHalfLevel(specular, 0, 0);
    auto rough = readHalfLevel(specular, 2, 0);

    auto sharpCentre = rgbAt(sharp, 16, 8, 8);
    auto roughCentre = rgbAt(rough, 4, 2, 2);

    // Toward +X the face reads (1, 0.5, 0.5) when sharp; a rough lobe averages
    // in directions with smaller x, still centred on the same hue.
    check(near(sharpCentre, {1.f, 0.5f, 0.5f}, 0.05f));
    check(roughCentre.x < sharpCentre.x - 0.02f);
    check(roughCentre.x > 0.6f);
    check(roughCentre.x > roughCentre.y && roughCentre.x > roughCentre.z);
};

auto tBrdfLutMatchesReference =
    test("EnvironmentDevice/brdfLutMatchesCpuReference") = []
{
    if (!hasDevice())
        return;

    auto settings = smallSettings();
    auto environment = EnvironmentLighting::neutral(settings);
    check(environment.isValid());
    if (!environment.isValid())
        return;

    check(bakeAndDrawSky(environment).isValid());

    const auto& lut = environment.brdfLut();
    check(lut.format() == TextureFormat::RG16Float);

    auto size = lut.width();
    auto values = readHalfLevel(lut, 0, 0);

    for (int y = 0; y < size; y += 3)
        for (int x = 0; x < size; x += 3)
        {
            auto nDotV = (x + 0.5f) / size;
            auto roughness = (y + 0.5f) / size;
            auto expected =
                integrateSpecularBrdf(nDotV, roughness, settings.brdfLutSampleCount);
            auto index = (y * size + x) * 2;
            check(std::abs(values[index] - expected.x) < 0.01f);
            check(std::abs(values[index + 1] - expected.y) < 0.01f);
        }
};

auto tSkyLooksAlongView = test("EnvironmentDevice/skyShowsTheViewDirection") = []
{
    if (!hasDevice())
        return;

    auto environment =
        EnvironmentLighting::fromHdr(directionalEquirect(), smallSettings());
    if (!environment.isValid())
        return;

    const Vec3 targets[] = {{1.f, 0.f, 0.f}, {0.f, 0.f, -1.f}, {-1.f, 0.f, 0.f}};

    for (const auto& target: targets)
    {
        auto camera = SkyCamera {};
        camera.view = Mat4::lookAt({}, target, {0.f, 1.f, 0.f});

        auto image = bakeAndDrawSky(environment, camera);
        check(image.isValid());
        if (!image.isValid())
            continue;

        auto centre = image.at(image.width() / 2, image.height() / 2);
        auto expected = directionColour(target);
        check(
            isNearColor(centre, Color {expected.x, expected.y, expected.z}, 0.04f));

        auto top = image.at(image.width() / 2, 2);
        auto bottom = image.at(image.width() / 2, image.height() - 3);
        check(top.g > centre.g + 0.1f);
        check(bottom.g < centre.g - 0.1f);
    }
};

auto tNeutralEnvironment = test("EnvironmentDevice/neutralEnvironmentBakes") = []
{
    if (!hasDevice())
        return;

    auto environment = EnvironmentLighting::neutral();
    check(environment.isValid());
    if (!environment.isValid())
        return;

    check(!environment.isBaked());
    check(bakeAndDrawSky(environment).isValid());
    check(environment.isBaked());

    check(environment.specularCube().mipLevels() == 6);
    check(environment.specularMaxLevel() == 5.f);
    check(environment.environmentCube().width() == 512);
    check(environment.brdfLut().width() == 128);

    auto above = environment.irradiance().evaluate({0.f, 1.f, 0.f});
    auto below = environment.irradiance().evaluate({0.f, -1.f, 0.f});
    check(above.x > below.x);
};
