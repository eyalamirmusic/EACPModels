#include "DrawnCorners.h"

#include <EACPModels/EACPModels.h>

#include <NanoTest/NanoTest.h>
#include <eacp/Core/Threads/EventLoop.h>
#include <eacp/Core/Utils/Console.h>
#include <eacp/Core/Utils/Environment.h>
#include <eacp/Core/Utils/Files.h>
#include <eacp/Core/Utils/Format.h>
#include <eacp/Core/Utils/TemporaryFile.h>
#include <eacp/Core/Utils/Time.h>

#include <memory>
#include <optional>
#include <string>

using namespace nano;
using eacp::ScopedEnv;
using eacp::TemporaryFile;
using eacp::Time::MS;
namespace Files = eacp::Files;
using namespace EACPModels;

namespace
{
bool contains(std::string_view text, std::string_view part)
{
    return text.find(part) != std::string_view::npos;
}

FilePath missingBlender()
{
    return FilePath::tempDirectory() / "no-such-folder" / "blender";
}

BlenderSearch environmentOnly()
{
    auto search = BlenderSearch {};
    search.useSearchPath = false;
    search.useStandardLocations = false;
    return search;
}
} // namespace

auto tLocatorMissingExplicit =
    test("BlenderLocator/missingExplicitPathIsNotFound") = []
{
    auto search = BlenderSearch {};
    search.explicitPath = missingBlender();

    check(!findBlender(search).has_value(), "never falls back to another Blender");
    check(contains(blenderNotFoundMessage(search), missingBlender().str()));
};

auto tLocatorNothing = test("BlenderLocator/notFoundMessageSaysHowToConfigure") = []
{
    auto unset = ScopedEnv {blenderPathVariable, std::nullopt};
    auto search = environmentOnly();

    check(!findBlender(search).has_value());
    check(contains(blenderNotFoundMessage(search), blenderPathVariable));
    check(contains(blenderNotFoundMessage(search), "PATH"));
};

auto tLocatorStandard = test("BlenderLocator/standardLocationsAreAbsolute") = []
{
    for (const auto& location: standardBlenderLocations())
        check(location.isAbsolute(), location.str());
};

auto tCommand = test("BlendImport/commandExportsHeadlesslyWithTheScript") = []
{
    auto command =
        blendExportCommand("/b/blender", "/s/scene.blend", "/t/x.py", "/t/o.glb");

    check(command.executable == "/b/blender");
    check(command.arguments.size() == 9);
    check(command.arguments[0] == "-b"
          && command.arguments[1] == "--factory-startup");
    check(command.arguments[2] == "/s/scene.blend");
    check(command.arguments[5] == "--python" && command.arguments[6] == "/t/x.py");
    check(command.arguments[7] == "--" && command.arguments[8] == "/t/o.glb");
    check(command.mergeErrorOutput && command.captureOutput);

    auto selected = blendExportCommand("b", "s.blend", "x.py", "o.glb", true);
    check(selected.arguments.back() == "--selected-only");
};

auto tCompactArguments = test("BlendImport/compactSettingsBecomeScriptOptions") = []
{
    check(exportScriptArguments({}).empty(), "the defaults are the full export");

    auto settings = BlendExportSettings {};
    settings.tangents = false;
    settings.textureCoordinates = false;
    settings.vertexColours = false;
    settings.quantize = true;
    settings.positionBits = 14;
    settings.meshopt = true;

    auto expected = Vector<std::string> {"--no-tangents",
                                         "--no-uvs",
                                         "--no-vertex-colours",
                                         "--quantize",
                                         "--position-bits",
                                         "14",
                                         "--meshopt"};
    check(exportScriptArguments(settings) == expected);

    auto command =
        blendExportCommand("b", "s.blend", "x.py", "o.glb", false, settings);
    check(command.arguments.size() == 9 + expected.size());
    check(command.arguments[8] == "o.glb"
          && command.arguments.back() == "--meshopt");

    auto script = exportScriptSource();
    for (const auto& option: expected)
        if (option.starts_with("--"))
            check(contains(script, "\"" + option + "\""), option);
};

auto tScript = test("BlendImport/exportScriptIsThePinnedRepositoryScript") = []
{
    auto script = exportScriptSource();

    check(contains(script, "bpy.ops.export_scene.gltf"));
    check(contains(script, "export_draco_mesh_compression_enable=False"));
    check(contains(script, "export_import_convert_lighting_mode=\"SPEC\""));
};

auto tBlendMissingBlender = test("BlendImport/missingBlenderIsAClearError") = []
{
    auto blend = TemporaryFile {".blend"};
    Files::writeFile(blend.path(), "BLENDER");

    auto options = BlendImportOptions {};
    options.blender.explicitPath = missingBlender();
    auto result = importBlend(blend.path(), options);

    check(!result.model.has_value());
    check(contains(result.error, "Blender not found"), result.error);
};

auto tBlendMissingFile = test("BlendImport/missingBlendFileIsAnError") = []
{
    auto result = importBlend(FilePath::tempDirectory() / "no-such-scene.blend");

    check(!result.model.has_value());
    check(contains(result.error, "no-such-scene.blend"), result.error);
};

#if defined(BLENDER_FAKE_BLENDER) && defined(EACP_MODELS_OWN_ASSET_DIRECTORY)
namespace
{
FilePath fakeBlender()
{
    return FilePath {BLENDER_FAKE_BLENDER};
}

BlendImportOptions withFakeBlender()
{
    auto options = BlendImportOptions {};
    options.blender.explicitPath = fakeBlender();
    return options;
}

FilePath ownAsset(std::string_view name)
{
    return FilePath(EACP_MODELS_OWN_ASSET_DIRECTORY) / name;
}

// A .glb under a .blend name: what the fake Blender "exports" is the file.
FilePath disguisedBlend(const TemporaryFile& folder,
                        std::string_view name,
                        std::string_view asset)
{
    Files::createDirectories(folder.path());
    auto blend = folder.path() / name;
    Files::copyFile(ownAsset(asset), blend);
    return blend;
}
} // namespace

auto tLocatorExplicit = test("BlenderLocator/explicitPathIsUsed") = []
{
    auto search = BlenderSearch {};
    search.explicitPath = fakeBlender();

    check(findBlender(search) == fakeBlender());
};

auto tLocatorEnvironment =
    test("BlenderLocator/environmentVariableNamesBlender") = []
{
    auto named = ScopedEnv {blenderPathVariable, fakeBlender().str()};

    check(findBlender(environmentOnly()) == fakeBlender());
};

auto tBlendImports = test("BlendImport/importsWhatBlenderExports") = []
{
    auto folder = TemporaryFile {};
    auto blend = disguisedBlend(folder, "scene.blend", "MultiMaterial.glb");

    auto result = importBlend(blend, withFakeBlender());
    auto direct = importGltf(ownAsset("MultiMaterial.glb"));

    check(result.model.has_value(), result.error);
    check(result.model->materials.size() == direct.model->materials.size());
    check(result.model->bounds == direct.model->bounds);

    auto viaImportModel = importModel(blend, withFakeBlender());
    check(viaImportModel.model.has_value(), viaImportModel.error);
};

auto tBlendFails = test("BlendImport/blenderFailureCarriesItsOutput") = []
{
    auto folder = TemporaryFile {};
    auto blend = disguisedBlend(folder, "failing.blend", "CheckerCube.glb");

    auto result = importBlend(blend, withFakeBlender());

    check(!result.model.has_value());
    check(contains(result.error, "Blender failed to export failing.blend"),
          result.error);
    check(contains(result.error, "could not be exported"), result.error);
};

auto tBlendAsync = test("BlendImport/asyncImportResolvesOnTheMainThread") = []
{
    auto folder = TemporaryFile {};
    auto blend = disguisedBlend(folder, "scene.blend", "CheckerCube.glb");

    auto result = std::make_shared<std::optional<ImportResult>>();
    importBlendAsync(blend, withFakeBlender())
        .then([result](const ImportResult& imported) { *result = imported; });

    auto finished = eacp::Threads::runEventLoopUntil(
        [&] { return result->has_value(); }, MS {60000});
    check(finished, "the import resolves in time");
    if (!finished)
        return;

    check((*result)->model.has_value(), (*result)->error);
};

auto tLiveBlend = test("LiveModel/blendIsExportedThroughBlenderOnEverySave") = []
{
    auto folder = TemporaryFile {};
    auto blend = disguisedBlend(folder, "scene.blend", "CheckerCube.glb");

    auto options = LiveModelOptions {};
    options.pollInterval = MS {20};
    options.settle = MS {60};
    options.blend = withFakeBlender();

    auto live = LiveModel {options};
    auto reloads = Vector<int> {};
    auto materials = Vector<int> {};
    live.onUpdate = [&](const LiveModelUpdate& update)
    {
        reloads.add(update.reloaded);
        materials.add(update.model.materials.size());
    };

    live.open(blend);
    check(live.isConverting(), "Blender runs off the main thread");
    auto opened = eacp::Threads::runEventLoopUntil(
        [&] { return reloads.size() == 1; }, MS {60000});
    check(opened, "the .blend is shown in time");
    if (!opened)
        return;

    check(!reloads[0]);

    Files::copyFile(ownAsset("MultiMaterial.glb"), blend);

    auto reloaded = eacp::Threads::runEventLoopUntil(
        [&] { return reloads.size() == 2; }, MS {60000});
    check(reloaded, "the saved .blend is shown in time");
    if (!reloaded)
        return;

    check(reloads[1], "saving the .blend again reloads it in place");
    check(materials[1]
          == importGltf(ownAsset("MultiMaterial.glb")).model->materials.size());
};

// The RealBlender tests run a Blender that findBlender finds (set
// EACP_MODELS_BLENDER to pick one) and pass without checking anything
// where there is none, so boxes without Blender stay green.
namespace
{
std::optional<FilePath> realBlender(std::string_view testName)
{
    auto blender = findBlender();

    if (!blender)
        eacp::Console::print(
            eacp::Strings::format("{}: skipped, no Blender found", testName));

    return blender;
}

void checkIsTwoBoneRig(const ImportResult& result)
{
    check(result.model.has_value(), result.error);
    if (!result.model)
        return;

    const auto& model = *result.model;
    auto exported = importGltf(ownAsset("TwoBoneRig.glb"));
    check(exported.model.has_value(), exported.error);

    check(model.skins.size() == 1 && model.skins[0].joints.size() == 2);
    check(model.animations.size() == 1 && model.animations[0].name == "Bend");
    check(model.meshes.size() == 1);

    if (exported.model)
        check(model.bounds == exported.model->bounds,
              "the committed .glb is what this Blender exports");
}

enum class RealExport
{
    twoBoneRig,
    compactSampler,
    flatSampler,
    gameMarkers
};

struct RealExportJob
{
    FilePath blend;
    BlendImportOptions options;
};

Vector<RealExportJob> realExportJobs()
{
    auto compact = BlendImportOptions {};
    compact.exportSettings.quantize = true;
    compact.exportSettings.meshopt = true;

    auto flat = BlendImportOptions {};
    flat.meshes.normals = NormalShading::Flat;

    auto sampler = ownAsset("src/ShadingSampler.blend");

    return {{ownAsset("src/TwoBoneRig.blend"), {}},
            {sampler, compact},
            {sampler, flat},
            {ownAsset("src/GameMarkers.blend"), {}}};
}

// Every export the cases read starts at once on first use, so the group waits
// for about one Blender launch rather than one per export.
ImportResult realExport(RealExport which)
{
    static auto results = Vector<std::optional<ImportResult>> {};

    if (results.empty())
    {
        auto jobs = realExportJobs();

        for (int index = 0; index < jobs.size(); ++index)
            results.add(std::nullopt);

        for (int index = 0; index < jobs.size(); ++index)
            importBlendAsync(jobs[index].blend, jobs[index].options)
                .then([index](const ImportResult& imported)
                      { results[index] = imported; });
    }

    auto index = static_cast<int>(which);
    auto finished = eacp::Threads::runEventLoopUntil(
        [&] { return results[index].has_value(); }, MS {60000});

    if (!finished)
        return ImportResult {{}, "Blender did not finish exporting in time"};

    return *results[index];
}
} // namespace

auto tRealBlendImport = test("RealBlender/importsTheTwoBoneRigBlend") = []
{
    if (!realBlender("RealBlender/importsTheTwoBoneRigBlend"))
        return;

    checkIsTwoBoneRig(realExport(RealExport::twoBoneRig));
};

auto tRealBlendCompact =
    test("RealBlender/compactExportMatchesTheCommittedFullExport") = []
{
    if (!realBlender("RealBlender/compactExportMatchesTheCommittedFullExport"))
        return;

    auto compact = realExport(RealExport::compactSampler);
    auto full = importGltf(ownAsset("ShadingSampler.glb"));
    check(compact.model.has_value(), compact.error);
    check(full.model.has_value(), full.error);
    if (!compact.model || !full.model)
        return;

    auto tolerances = DrawnCorners::Tolerances {};
    tolerances.position = DrawnCorners::largestExtent(*full.model) / 8191.f;
    tolerances.normalCosine = 0.998f;
    tolerances.textureCoordinate = 2.f / 65535.f;
    DrawnCorners::checkSameCorners(*full.model, *compact.model, tolerances);

    auto flat = realExport(RealExport::flatSampler);
    check(flat.model.has_value(), flat.error);
    if (flat.model)
        for (const auto& mesh: flat.model->meshes)
            for (const auto& primitive: mesh.primitives)
                for (int corner = 0; corner + 2 < primitive.indices.size();
                     corner += 3)
                {
                    const auto& a = primitive.vertices[primitive.indices[corner]];
                    const auto& b =
                        primitive.vertices[primitive.indices[corner + 1]];
                    check(a.normal == b.normal, mesh.name + " is flat");
                }
};

// A group of its own, so it runs beside RealBlender: its two Blender launches
// follow one another.
auto tRealBlendLive = test("RealBlenderLive/reexportsASavedBlend") = []
{
    if (!realBlender("RealBlenderLive/reexportsASavedBlend"))
        return;

    auto folder = TemporaryFile {};
    Files::createDirectories(folder.path());
    auto blend = folder.path() / "rig.blend";
    Files::copyFile(ownAsset("src/TwoBoneRig.blend"), blend);

    auto options = LiveModelOptions {};
    options.pollInterval = MS {20};
    options.settle = MS {60};

    auto live = LiveModel {options};
    auto reloads = Vector<int> {};
    auto errors = Vector<std::string> {};
    live.onUpdate = [&](const LiveModelUpdate& update)
    {
        reloads.add(update.reloaded);
        checkIsTwoBoneRig(ImportResult {update.model, {}});
    };
    live.onError = [&](const std::string& error) { errors.add(error); };

    live.open(blend);
    check(eacp::Threads::runEventLoopUntil(
        [&] { return reloads.size() == 1 || !errors.empty(); }, MS {60000}));
    check(errors.empty(), errors.empty() ? "" : errors[0]);

    Files::writeFile(blend, Files::readFile(ownAsset("src/TwoBoneRig.blend")));

    check(eacp::Threads::runEventLoopUntil(
        [&] { return reloads.size() == 2 || !errors.empty(); }, MS {60000}));
    check(reloads.size() == 2 && reloads[1], "saving again reloads in place");
};

// The export script's Collision collection default and export_extras, through
// a real Blender: the same volumes and markers as the committed .glb.
auto tRealBlendGameMarkers = test("RealBlender/importsGameMarkersBlend") = []
{
    if (!realBlender("RealBlender/importsGameMarkersBlend"))
        return;

    auto result = realExport(RealExport::gameMarkers);
    check(result.model.has_value(), result.error);
    auto exported = importGltf(ownAsset("GameMarkers.glb"));
    check(exported.model.has_value(), exported.error);
    if (!result.model || !exported.model)
        return;

    const auto& model = *result.model;
    const auto& volumes = model.collisionVolumes;
    check(volumes.size() == exported.model->collisionVolumes.size());
    check(model.bounds == exported.model->bounds,
          "the committed .glb is what this Blender exports");

    auto troughIsMesh = false;
    for (const auto& volume: volumes)
        troughIsMesh =
            troughIsMesh || (volume.name == "Trough" && volume.kind == "mesh");
    check(troughIsMesh,
          "the Collision collection gives its objects collision = mesh");
    check(findMarkersWithPrefix(model, "Spot.").size() == 2);
};
#endif
