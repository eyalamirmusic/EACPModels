#include "GoldenScenes.h"

#include <eacp/Core/Utils/Environment.h>
#include <eacp/Core/Utils/Format.h>

#include <functional>

namespace GoldenScenes
{
using eacp::Graphics::Image;

namespace
{
RenderOptions unmultisampled()
{
    auto options = RenderOptions {};
    options.sampleCount = 1;
    return options;
}

SceneResult loadModel(const FilePath& path)
{
    auto result = importGltf(path);

    if (!result.model)
        return {.scene = std::nullopt,
                .error = eacp::Strings::format("{}: {}", path.str(), result.error)};

    auto scene = Scene {};
    scene.model = std::move(*result.model);
    scene.options = unmultisampled();
    return {.scene = std::move(scene), .error = {}};
}

SceneResult ownAsset(std::string_view fileName)
{
    return loadModel(FilePath {EACP_MODELS_OWN_ASSET_DIRECTORY} / fileName);
}

SceneResult materialGrid(bool showSky, float environmentIntensity)
{
    auto scene = Scene {};
    scene.model = makeMaterialGrid();
    scene.options = unmultisampled();
    scene.options.showSky = showSky;
    scene.options.environmentIntensity = environmentIntensity;
    scene.width = 256;
    scene.height = 192;
    return {.scene = std::move(scene), .error = {}};
}

SceneResult turnedOwnAsset(std::string_view fileName)
{
    auto result = ownAsset(fileName);

    if (result.scene)
        result.scene->camera =
            FramedOrbit {.yaw = 0.45f, .pitch = 0.30f, .zoom = 1.f};

    return result;
}

SceneResult shadowedCube()
{
    auto lights = Vector<PunctualLight> {
        makeSunLight({1.f, -1.2f, 0.3f}, 1.2f),
        makePointLight({-1.f, 2.5f, -0.6f}, 3.f),
        makeSpotLight({0.8f, 2.2f, 1.2f}, {0.f, 0.f, 0.f}, 6.f)};

    auto scene = Scene {};
    scene.model = makeGroundAndCube();
    scene.camera = overheadCamera();
    scene.lights = lights;
    scene.options = shadowOptions(true);
    scene.width = shadowImageSize;
    scene.height = shadowImageSize;
    return {.scene = std::move(scene), .error = {}};
}

// The room from the camera it was authored with, as the LitScene demo opens it.
SceneResult litRoom()
{
    auto result = ownAsset("LitRoom.glb");

    if (!result.scene)
        return result;

    auto& scene = *result.scene;
    auto nodes = cameraNodes(scene.model);

    if (nodes.size() != 1)
        return {.scene = std::nullopt, .error = "LitRoom.glb: not one camera"};

    auto worlds = worldMatrices(scene.model);
    scene.camera = *cameraAtNode(scene.model, nodes[0], worlds);
    scene.lights = sceneLightsOrDefaultRig(scene.model);
    scene.options = shadowOptions(true);
    scene.options.environmentIntensity = 0.15f;
    scene.options.exposure = 0.6f;
    scene.options.tonemapper = Tonemapper::KhronosPbrNeutral;
    scene.width = 256;
    scene.height = 192;
    return result;
}

// One layered material's sweep, three spheres from none to full, in front
// of the environment so transmission shows what is behind.
SceneResult materialSweep(GalleryColumn column)
{
    auto scene = Scene {};
    scene.model = makeExtensionSweep(column, {.steps = 3});
    scene.camera = FramedOrbit {.yaw = 0.f, .pitch = 0.15f, .zoom = 0.9f};
    scene.options = unmultisampled();
    scene.options.showSky = true;
    scene.width = 240;
    scene.height = 96;
    return {.scene = std::move(scene), .error = {}};
}

SceneResult multiscatterGrid()
{
    auto result = materialGrid(true, 1.f);
    result.scene->options.multiscatterSpecular = true;
    return result;
}

// The ground and cube under a wide rect light, the only light, seen from the
// front and above so its reflection shows on the ground.
SceneResult rectLight()
{
    auto light = makeRectLight({0.f, 2.f, -0.8f}, {0.f, 0.f, 0.4f}, 1.8f, 0.5f, 6.f);
    light.colour = {1.f, 0.85f, 0.7f};

    auto scene = Scene {};
    scene.model = makeGroundAndCube();
    scene.model.materials[0].roughnessFactor = 0.35f;
    scene.camera = FramedOrbit {.yaw = 0.f, .pitch = 0.45f, .zoom = 0.75f};
    scene.lights = Vector<PunctualLight> {light};
    scene.options = shadowOptions(false);
    scene.options.environmentIntensity = 0.05f;
    scene.width = shadowImageSize;
    scene.height = shadowImageSize;
    return {.scene = std::move(scene), .error = {}};
}

// ShadowedCube's spot alone, its emitter a metre across: the shadow sharp
// at the cube's base, softening away from it.
SceneResult softSpotShadow()
{
    auto spot = makeSpotLight({0.6f, 2.6f, 0.9f}, {0.f, 0.f, 0.f}, 8.f, 0.6f, 0.9f);
    spot.size = 1.f;

    auto scene = Scene {};
    scene.model = makeGroundAndCube();
    scene.camera = overheadCamera();
    scene.lights = Vector<PunctualLight> {spot};
    scene.options = shadowOptions(true);
    scene.width = shadowImageSize;
    scene.height = shadowImageSize;
    return {.scene = std::move(scene), .error = {}};
}

#ifdef EACP_MODELS_SAMPLE_DIRECTORY
// A Khronos KHR_materials_* model from the front, as glTF-Sample-Viewer's
// screenshots show it.
SceneResult
    sample(std::string_view fileName, float zoom, int width = 320, int height = 240)
{
    auto result = loadModel(FilePath {EACP_MODELS_SAMPLE_DIRECTORY} / fileName);

    if (result.scene)
    {
        result.scene->camera = FramedOrbit {.yaw = 0.f, .pitch = 0.f, .zoom = zoom};
        result.scene->width = width;
        result.scene->height = height;
    }

    return result;
}
#endif

struct Entry
{
    std::string name;
    std::function<SceneResult()> make;
};

Vector<Entry> entries()
{
    auto list = Vector<Entry> {
        {"MaterialGridStudio", [] { return materialGrid(true, 1.f); }},
        {"MaterialGridDirectOnly", [] { return materialGrid(false, 0.f); }},
        {"CheckerCube", [] { return turnedOwnAsset("CheckerCube.glb"); }},
        {"MultiMaterial", [] { return turnedOwnAsset("MultiMaterial.glb"); }},
        {"ShadowedCube", shadowedCube},
        {"LitRoom", litRoom},
        {"SheenSweep", [] { return materialSweep(GalleryColumn::Sheen); }},
        {"AnisotropySweep", [] { return materialSweep(GalleryColumn::Anisotropy); }},
        {"IridescenceSweep",
         [] { return materialSweep(GalleryColumn::Iridescence); }},
        {"DispersionSweep", [] { return materialSweep(GalleryColumn::Dispersion); }},
        {"DiffuseTransmissionSweep",
         [] { return materialSweep(GalleryColumn::DiffuseTransmission); }},
        {"FlakesSweep", [] { return materialSweep(GalleryColumn::Flakes); }},
        {"MultiscatterGrid", multiscatterGrid},
        {"RectLight", rectLight},
        {"SoftSpotShadow", softSpotShadow},
    };

#ifdef EACP_MODELS_SAMPLE_DIRECTORY
    // Portrait for the clearcoat, so all six rows and the column labels fit.
    list.add({"EmissiveStrengthTest",
              [] { return sample("EmissiveStrengthTest.glb", 0.6f); }});
    list.add({"UnlitTest", [] { return sample("UnlitTest.glb", 0.9f); }});
    list.add({"ClearCoatTest",
              [] { return sample("ClearCoatTest.glb", 0.66f, 256, 320); }});
    list.add({"SpecularTest", [] { return sample("SpecularTest.glb", 0.6f); }});
    list.add(
        {"TransmissionTest", [] { return sample("TransmissionTest.glb", 0.6f); }});
    list.add({"IORTestGrid", [] { return sample("IORTestGrid.glb", 0.6f); }});
    list.add(
        {"AttenuationTest", [] { return sample("AttenuationTest.glb", 0.6f); }});
#endif

    return list;
}

SceneCamera cameraFor(const Scene& scene, const Bounds& bounds)
{
    if (auto* fixed = std::get_if<SceneCamera>(&scene.camera))
        return *fixed;

    return framedCamera(bounds, std::get<FramedOrbit>(scene.camera));
}
} // namespace

Vector<std::string> names()
{
    auto result = Vector<std::string> {};

    for (auto& entry: entries())
        result.add(entry.name);

    return result;
}

SceneResult makeScene(std::string_view name)
{
    for (auto& entry: entries())
        if (entry.name == name)
            return entry.make();

    return {.scene = std::nullopt,
            .error = eacp::Strings::format("no golden scene named {}", name)};
}

SceneView::SceneView(const Scene& scene)
    : ModelImageView(GpuModel::upload(scene.model), {}, scene.options)
{
    camera = cameraFor(scene, gpuModel.bounds);

    if (scene.lights)
        replaceLights(gpuModel, *scene.lights);

    auto environment = EnvironmentSettings {};
    environment.useGpuMipGeneration =
        !eacp::getEnvFlag("EACP_MODELS_DRAWN_ENVIRONMENT_MIPS");
    renderer.setEnvironment(EnvironmentLighting::neutral(environment));
}

Image renderScene(const Scene& scene)
{
    auto view = SceneView {scene};
    return view.renderImage(scene.width, scene.height);
}

SceneCamera overheadCamera()
{
    auto orbit = OrbitCamera {};
    orbit.target = {0.f, 0.3f, 0.f};
    orbit.yaw = 0.f;
    orbit.pitch = 1.1f;
    orbit.distance = 5.f;
    orbit.nearPlane = 0.05f;
    orbit.farPlane = 50.f;
    return orbit.sceneCamera();
}

RenderOptions shadowOptions(bool shadows)
{
    auto options = RenderOptions {};
    options.sampleCount = 1;
    options.tonemapper = Tonemapper::Clamp;
    options.environmentIntensity = 0.1f;
    options.shadows.enabled = shadows;
    options.shadows.directionalMapSize = 1024;
    options.shadows.spotMapSize = 512;
    options.shadows.pointMapSize = 256;
    return options;
}
} // namespace GoldenScenes
