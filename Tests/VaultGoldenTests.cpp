#include "GoldenImages.h"

#include <VaultExhibits.h>
#include <VaultLook.h>

#include <NanoTest/NanoTest.h>
#include <eacp/Core/Utils/Format.h>
#include <eacp/Core/Utils/Environment.h>
#include <eacp/GPU/GPU.h>

#include <optional>

// One close-up per exhibit of the Vault demo's scene (Assets/Vault.glb), at
// its pose at rest, drawn as the demo draws a still (makeStillVaultOptions,
// ray traced, a few frames for the denoisers to settle): each material in the
// light it is shown in, against Goldens/<backend>/.
namespace
{
using namespace nano;
using namespace VaultDemo;
using eacp::GPU::Device;

constexpr auto goldenWidth = 256;
constexpr auto goldenHeight = 192;

// Enough frames for the ray-traced effects' denoisers to settle.
constexpr auto settleFrames = 6;

const Model* vaultModel()
{
    static const auto loaded = []
    {
        auto result =
            importModel(FilePath {EACP_MODELS_OWN_ASSET_DIRECTORY} / "Vault.glb");
        return result.model;
    }();

    return loaded ? &*loaded : nullptr;
}

void setVaultEnvironment(ModelImageView& view)
{
    auto environment = EnvironmentSettings {};
    environment.useGpuMipGeneration =
        !eacp::getEnvFlag("EACP_MODELS_DRAWN_ENVIRONMENT_MIPS");
    view.renderer.setEnvironment(makeVaultEnvironment(environment));
}

eacp::Graphics::Image renderSettled(ModelImageView& view, int width, int height)
{
    view.renderer.resetTemporalHistory();
    auto image = eacp::Graphics::Image {};

    for (int frame = 0; frame < settleFrames; ++frame)
        image = view.renderImage(width, height);

    return image;
}

void checkExhibitGolden(int index)
{
    if (!Device::shared().isValid())
        return;

    const auto* model = vaultModel();
    check(model != nullptr, "Vault.glb loads");
    if (model == nullptr)
        return;

    const auto& exhibit = vaultExhibits()[index];
    auto worlds = worldMatrices(*model);
    auto camera = exhibitCamera(*model, worlds, exhibit);
    check(camera.has_value(), exhibit.node);
    if (!camera)
        return;

    auto view = ModelImageView {GpuModel::upload(*model),
                                camera->sceneCamera(),
                                makeStillVaultOptions(VaultQuality::Full)};
    setVaultEnvironment(view);
    auto image = renderSettled(view, goldenWidth, goldenHeight);

    auto name = eacp::Strings::format("Vault{}", exhibit.name);
    check(image.isValid(), name);
    if (image.isValid())
        check(GoldenImages::matchesGolden(image, name), name);
}

// A surface with a height map seen at a low angle, where parallax reads.
struct GrazingView
{
    std::string name;
    Vec3 target;
    float yaw = 0.f;
    float pitch = 0.f;
    float distance = 1.f;
    float exposureScale = 1.f;
    float minChangedFraction = 0.f;
};

constexpr auto grazingWidth = 512;
constexpr auto grazingHeight = 288;

// In 8-bit steps: a change the eye picks out, not the denoisers' shimmer.
constexpr auto parallaxPixelThreshold = 8;

OrbitCamera grazingCamera(const GrazingView& grazing)
{
    auto camera = OrbitCamera {};
    camera.target = grazing.target;
    camera.yaw = grazing.yaw;
    camera.pitch = grazing.pitch;
    camera.distance = grazing.distance;
    camera.verticalFov = 0.6f;
    camera.nearPlane = 0.02f;
    camera.farPlane = 30.f;
    return camera;
}

// The still's raster look without what parallax doesn't touch: no ray-traced
// effects or light shafts, so nothing has to settle and one frame is the
// picture. Software rasterizers (CI's WARP) draw it in seconds.
RenderOptions makeParallaxOptions(const GrazingView& grazing)
{
    auto options = makeStillVaultOptions(VaultQuality::Full);
    options.rtReflections = false;
    options.rtShadows = false;
    options.rtAo = false;
    options.lightShafts.enabled = false;
    options.exposure *= grazing.exposureScale;
    return options;
}

// Renders the view with parallax on and off, writes both to
// GoldenOutput/<backend>/VaultParallax/, and checks that enough of the
// picture changes that the relief shows, not a faint shimmer.
void compareParallax(const GrazingView& grazing)
{
    if (!Device::shared().isValid())
        return;

    const auto* model = vaultModel();
    check(model != nullptr, "Vault.glb loads");
    if (model == nullptr)
        return;

    auto view = ModelImageView {GpuModel::upload(*model),
                                grazingCamera(grazing).sceneCamera(),
                                makeParallaxOptions(grazing)};
    setVaultEnvironment(view);
    auto withParallax = view.renderImage(grazingWidth, grazingHeight);
    view.options.parallax = false;
    auto flat = view.renderImage(grazingWidth, grazingHeight);

    check(withParallax.isValid() && flat.isValid(), grazing.name);
    if (!withParallax.isValid() || !flat.isValid())
        return;

    auto prefix = eacp::Strings::format("VaultParallax/{}", grazing.name);
    GoldenImages::saveRender(withParallax, prefix + "On");
    GoldenImages::saveRender(flat, prefix + "Off");
    GoldenImages::saveRender(GoldenImages::differenceImage(withParallax, flat),
                             prefix + "Difference");

    auto comparison =
        GoldenImages::compareImages(withParallax, flat, parallaxPixelThreshold);
    check(comparison.overThresholdFraction >= grazing.minChangedFraction,
          eacp::Strings::format("parallax visibly changes the surface ({} of {})",
                                comparison.overThresholdFraction,
                                grazing.name));
}
} // namespace

// Named with a dot, not a slash, so that each exhibit is a ctest entry of its
// own under the suite's GROUP_BY PREFIX: together they take over 5 s.
auto tVaultCarPaint =
    test("VaultGolden.carPaintSculpture") = [] { checkExhibitGolden(0); };

auto tVaultBrushedSteel =
    test("VaultGolden.brushedSteelWatch") = [] { checkExhibitGolden(1); };

auto tVaultBeetle =
    test("VaultGolden.beetleAndSoapFilm") = [] { checkExhibitGolden(2); };

auto tVaultDiamond = test("VaultGolden.diamond") = [] { checkExhibitGolden(3); };

auto tVaultJade = test("VaultGolden.jadeLantern") = [] { checkExhibitGolden(4); };

// Parallax on and off at grazing angles, written for inspection, not compared
// against goldens, each close enough that the relief spans several pixels: the
// grout crossing of the marble floor under the vitrine's ceiling panel, the
// plaster wall over the vault door where the door's spot reaches it (opened up,
// as it is dim), and the top of the sculpture's spot-lit stone plinth.
auto tParallaxFloor = test("VaultParallax.marbleFloor") = []
{
    compareParallax({.name = "MarbleFloor",
                     .target = {0.8f, 0.f, 0.8f},
                     .yaw = 0.6f,
                     .pitch = 0.3f,
                     .distance = 0.4f,
                     .minChangedFraction = 0.02f});
};

auto tParallaxWall = test("VaultParallax.plasterWall") = []
{
    compareParallax({.name = "PlasterWall",
                     .target = {-3.99f, 2.5f, -0.3f},
                     .yaw = 0.12f,
                     .pitch = 0.05f,
                     .distance = 0.6f,
                     .exposureScale = 8.f,
                     .minChangedFraction = 0.017f});
};

auto tParallaxPlinth = test("VaultParallax.stonePlinth") = []
{
    compareParallax({.name = "StonePlinth",
                     .target = {-2.25f, 0.45f, -1.35f},
                     .yaw = 0.8f,
                     .pitch = 0.3f,
                     .distance = 0.3f,
                     .exposureScale = 3.f,
                     .minChangedFraction = 0.085f});
};
