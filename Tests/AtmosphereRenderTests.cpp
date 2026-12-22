#include <EACPModels/Lighting/Directions.h>
#include <EACPModelsBlocks/EACPModelsBlocks.h>

#include <NanoTest/NanoTest.h>
#include <eacp/Core/Maths/Maths.h>
#include <eacp/Core/Utils/Files.h>
#include <eacp/Core/Utils/Format.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>

using namespace nano;
using namespace EACPModels;
using namespace EACPModels::Blocks;
using eacp::GPU::Device;
using eacp::Graphics::Image;

namespace AtmosphereRenderTests
{
namespace
{
constexpr auto degree = eacp::Maths::pi / 180.f;
constexpr auto pictureWidth = 960;
constexpr auto pictureHeight = 540;

struct SkyShot
{
    AtmosphereSettings settings;
    float exposure = 1.f;
    // The way the camera looks, in degrees from +X toward +Z and up.
    float azimuth = 0.f;
    float elevation = 18.f;
    float fieldOfView = 65.f;
};

Vec3 heading(float azimuth, float elevation)
{
    auto flat = std::cos(elevation * degree);
    return {flat * std::cos(azimuth * degree),
            std::sin(elevation * degree),
            flat * std::sin(azimuth * degree)};
}

GPU::OverrideValues valuesFor(ToneCurve curve)
{
    auto values = GPU::OverrideValues {};
    setToneCurve(values, curve);
    return values;
}

struct SkyView final : GPU::GPUView
{
    explicit SkyView(const SkyShot& shotToUse)
        : shot(shotToUse)
        , atmosphere(shotToUse.settings)
    {
        setSampleCount(1);
    }

    void render(GPU::Frame& frame) override
    {
        textures.update(atmosphere);

        auto descriptor = GPU::RenderPipelineDescriptor {};
        descriptor.colorFormat = GPU::pixelFormatFor(frame.drawableFormat());
        descriptor.sampleCount = 1;
        descriptor.depth = false;
        sky.prepare(descriptor, valuesFor(ToneCurve::Aces));

        auto forward = heading(shot.azimuth, shot.elevation);
        auto right = normalize(cross(forward, Vec3 {0.f, 1.f, 0.f}));
        sky.atmosphere.set(atmosphere, textures);
        sky.setExposure(shot.exposure);
        sky.setView(forward,
                    right,
                    cross(right, forward),
                    shot.fieldOfView * degree,
                    static_cast<float>(pictureWidth) / pictureHeight);

        auto pass = frame.beginPass({eacp::Graphics::Color::black()});
        pass.draw(sky);
    }

    SkyShot shot;
    Atmosphere atmosphere;
    AtmosphereTextures textures;
    AtmosphereSkyProgram sky;
};

Image photograph(const SkyShot& shot, std::string_view name)
{
    auto view = SkyView {shot};
    view.setBounds({0.f,
                    0.f,
                    static_cast<float>(pictureWidth),
                    static_cast<float>(pictureHeight)});
    auto image = view.renderToImage(1.f);

    auto directory = eacp::FilePath {EACP_MODELS_GOLDEN_OUTPUT_DIRECTORY} / "Blocks";
    eacp::Files::createDirectories(directory);
    image.save(directory / eacp::Strings::format("{}.png", name));
    return image;
}

Vec3 averageOf(const Image& image, int top, int bottom)
{
    auto sum = Vec3 {};

    for (int y = top; y < bottom; ++y)
        for (int x = 0; x < image.width(); ++x)
        {
            auto pixel = image.at(x, y);
            sum += Vec3 {pixel.r, pixel.g, pixel.b};
        }

    return sum / static_cast<float>((bottom - top) * image.width());
}

// Draws the lighting sky into every face of a cube, then reads it back.
struct CubeView final : GPU::GPUView
{
    CubeView(const Atmosphere& atmosphereToUse, int sizeToUse)
        : atmosphere(atmosphereToUse)
        , size(sizeToUse)
    {
        setSampleCount(1);
        auto descriptor = GPU::TextureDescriptor {};
        descriptor.width = size;
        descriptor.height = size;
        descriptor.format = GPU::TextureFormat::RGBA16Float;
        descriptor.kind = GPU::TextureType::Cube;
        descriptor.renderTarget = true;
        cube.emplace(Device::shared().makeTexture(descriptor, nullptr));
    }

    void render(GPU::Frame& frame) override
    {
        textures.update(atmosphere);

        auto descriptor = GPU::RenderPipelineDescriptor {};
        descriptor.colorFormat = GPU::PixelFormat::RGBA16Float;
        descriptor.sampleCount = 1;
        descriptor.depth = false;
        sky.prepare(descriptor, valuesFor(ToneCurve::None));
        sky.atmosphere.set(atmosphere, textures);
        sky.setPurpose(AtmospherePurpose::Lighting);

        for (int face = 0; face < cubeFaceCount; ++face)
        {
            sky.setCubeFace(face);
            auto target = GPU::ColorTarget {&*cube};
            target.slice = face;
            auto pass = frame.beginMultiTargetPass(std::span {&target, 1});
            pass.draw(sky);
        }

        auto pass = frame.beginPass({eacp::Graphics::Color::black()});
    }

    Vector<Vec3> readFace(int face) const
    {
        auto halves = Vector<std::uint16_t> {};
        halves.resize(size * size * 4);
        cube->readSubresource(GPU::TextureRegion::wholeLevel(0, face),
                              halves.data());

        auto texels = Vector<Vec3> {};

        for (int i = 0; i < size * size; ++i)
            texels.add({GPU::halfToFloat(halves[i * 4]),
                        GPU::halfToFloat(halves[i * 4 + 1]),
                        GPU::halfToFloat(halves[i * 4 + 2])});

        return texels;
    }

    const Atmosphere& atmosphere;
    int size = 0;
    std::optional<GPU::Texture> cube;
    AtmosphereTextures textures;
    AtmosphereSkyProgram sky;
};

struct Disagreement
{
    float worst = 0.f;
    float average = 0.f;
};

// How far apart the cube and getRadiance are, relative to what they show.
Disagreement compareWithCpu(const Atmosphere& atmosphere, int size)
{
    auto view = CubeView {atmosphere, size};
    view.setBounds({0.f, 0.f, 8.f, 8.f});
    view.renderToImage(1.f);

    auto result = Disagreement {};

    for (int face = 0; face < cubeFaceCount; ++face)
    {
        auto texels = view.readFace(face);

        for (int y = 0; y < size; ++y)
            for (int x = 0; x < size; ++x)
            {
                auto uv = Vec2 {(static_cast<float>(x) + 0.5f) / size,
                                (static_cast<float>(y) + 0.5f) / size};
                auto expected = atmosphere.getRadiance(cubeFaceDirection(face, uv));
                auto actual = texels[y * size + x];
                auto apart = length(actual - expected) / length(expected);
                result.worst = std::max(result.worst, apart);
                result.average += apart / static_cast<float>(6 * size * size);
            }
    }

    return result;
}

SkyShot noonShot()
{
    auto shot = SkyShot {};
    shot.settings.towardSun = heading(50.f, 48.f);
    shot.settings.overcast = 0.31f;
    shot.exposure = 1.7f;
    shot.elevation = 24.f;
    return shot;
}

SkyShot sunriseShot()
{
    auto shot = SkyShot {};
    shot.settings.towardSun = heading(6.f, 2.2f);
    shot.settings.overcast = 0.3f;
    shot.settings.turbidity = 2.4f;
    shot.exposure = 2.6f;
    return shot;
}

SkyShot stormShot()
{
    auto shot = SkyShot {};
    shot.settings.towardSun = heading(30.f, 24.f);
    shot.settings.overcast = 1.f;
    shot.settings.turbidity = 4.f;
    shot.exposure = 1.4f;
    return shot;
}

SkyShot nightShot()
{
    auto shot = SkyShot {};
    shot.settings.towardSun = heading(200.f, -40.f);
    shot.settings.towardMoon = heading(18.f, 32.f);
    shot.settings.overcast = 0.24f;
    shot.exposure = 7.f;
    shot.elevation = 24.f;
    return shot;
}
} // namespace
} // namespace AtmosphereRenderTests

using namespace AtmosphereRenderTests;

auto tFourSkies = test("AtmosphereRender/noonSunriseStormAndNightDraw") = []
{
    if (!Device::shared().isValid())
        return;

    auto noon = photograph(noonShot(), "AtmosphereNoon");
    auto sunrise = photograph(sunriseShot(), "AtmosphereSunrise");
    auto storm = photograph(stormShot(), "AtmosphereStorm");
    auto night = photograph(nightShot(), "AtmosphereNight");

    auto clearNoon = noonShot();
    clearNoon.settings.overcast = 0.f;
    photograph(clearNoon, "AtmosphereClearNoon");

    auto dusk = sunriseShot();
    dusk.settings.towardSun = heading(6.f, -4.f);
    dusk.settings.overcast = 0.f;
    dusk.exposure = 5.f;
    photograph(dusk, "AtmosphereDusk");

    auto gathering = stormShot();
    gathering.settings.overcast = 0.55f;
    gathering.exposure = 0.9f;
    photograph(gathering, "AtmosphereGathering");

    auto top = averageOf(noon, 0, 60);
    check(top.z > top.x, "a blue noon");

    auto low = averageOf(sunrise, 330, 380);
    auto high = averageOf(sunrise, 0, 40);
    check(low.x > low.z, "a warm horizon at sunrise");
    check(high.z > high.x, "under a blue sky");

    auto stormy = averageOf(storm, 0, 200);
    check(std::abs(stormy.x - stormy.z) < 0.15f, "a grey storm");

    auto dark = averageOf(night, 0, 200);
    check(dark.z > dark.x && dark.z > 0.02f, "a dim blue night");
};

auto tAgreement = test("AtmosphereRender/theGpuSkyIsTheCpuSky") = []
{
    if (!Device::shared().isValid())
        return;

    for (auto elevation: {60.f, 8.f, -3.f, -50.f})
    {
        auto settings = AtmosphereSettings {};
        settings.towardSun = heading(25.f, elevation);
        auto apart = compareWithCpu(Atmosphere {settings}, 32);
        check(apart.worst < 0.02f && apart.average < 0.005f,
              eacp::Strings::format("clear, the sun at {}: worst {}, average {}",
                                    elevation,
                                    apart.worst,
                                    apart.average));
    }

    // Clouds are filtered to the texel on the GPU, so only the average agrees.
    auto stormy = AtmosphereSettings {};
    stormy.overcast = 0.7f;
    auto apart = compareWithCpu(Atmosphere {stormy}, 128);
    check(apart.average < 0.03f,
          eacp::Strings::format(
              "clouded: worst {}, average {}", apart.worst, apart.average));
};

#if defined(EACP_MODELS_BLOCKS_PRECOMPILED)
auto tAtmospherePrecompiled = test("AtmosphereRender/theSkyIsPrecompiled") = []
{
    if (!Device::shared().isValid())
        return;

    auto sky = AtmosphereSkyProgram {};
    auto descriptor = GPU::RenderPipelineDescriptor {};
    descriptor.sampleCount = 1;
    sky.prepare(descriptor);

    for (auto curve: listAllToneCurves())
        check(sky.isPrecompiled(valuesFor(curve)),
              eacp::Strings::format("under curve {}", static_cast<int>(curve)));
};
#endif
