#include "TestHelpers.h"

#include <EACPModels/EACPModels.h>

#include <NanoTest/NanoTest.h>
#include <eacp/Core/Threads/EventLoop.h>
#include <eacp/Core/Utils/Files.h>
#include <eacp/Core/Utils/TemporaryFile.h>
#include <eacp/Core/Utils/Time.h>

#include <string>

#if defined(EACP_MODELS_OWN_ASSET_DIRECTORY) && !defined(__EMSCRIPTEN__)
using namespace nano;
using eacp::TemporaryFile;
using eacp::Time::MS;
namespace Files = eacp::Files;
using namespace EACPModels;
using namespace TestHelpers;

namespace
{
LiveModelOptions fastOptions()
{
    auto options = LiveModelOptions {};
    options.pollInterval = MS {20};
    options.settle = MS {60};
    return options;
}

int materialCount(std::string_view asset)
{
    return importGltf(ownAsset(asset)).model->materials.size();
}

// Every update and error a LiveModel reports, in order.
struct LiveLog
{
    explicit LiveLog(LiveModel& live)
    {
        live.onUpdate = [this](const LiveModelUpdate& update)
        {
            paths.add(update.path);
            reloads.add(update.reloaded);
            materialCounts.add(update.model.materials.size());
        };
        live.onError = [this](const std::string& error) { errors.add(error); };
    }

    bool waitForUpdates(int count) const
    {
        return eacp::Threads::runEventLoopUntil(
            [this, count] { return paths.size() >= count; }, MS {5000});
    }

    bool waitForErrors(int count) const
    {
        return eacp::Threads::runEventLoopUntil(
            [this, count] { return errors.size() >= count; }, MS {5000});
    }

    Vector<FilePath> paths;
    Vector<int> reloads;
    Vector<int> materialCounts;
    Vector<std::string> errors;
};

struct LiveFolder
{
    LiveFolder() { Files::createDirectories(folder.path()); }

    FilePath operator/(std::string_view name) const { return folder.path() / name; }

    TemporaryFile folder;
};
} // namespace

auto tLiveOpens = test("LiveModel/opensAndShowsAModelFile") = []
{
    auto folder = LiveFolder {};
    auto file = folder / "live.glb";
    check(Files::copyFile(ownAsset("CheckerCube.glb"), file));

    auto live = LiveModel {fastOptions()};
    auto log = LiveLog {live};
    live.open(file);

    check(log.paths.size() == 1, "a model file loads before open returns");
    check(!log.reloads[0], "the first load is not a reload");
    check(live.getShownPath() == file && live.isWatching());
    check(log.materialCounts[0] == materialCount("CheckerCube.glb"));
};

auto tLiveReloads = test("LiveModel/reloadsWhenTheFileIsRewritten") = []
{
    auto folder = LiveFolder {};
    auto file = folder / "live.glb";
    check(Files::copyFile(ownAsset("CheckerCube.glb"), file));

    auto live = LiveModel {fastOptions()};
    auto log = LiveLog {live};
    live.open(file);

    check(Files::copyFile(ownAsset("MultiMaterial.glb"), file));

    check(log.waitForUpdates(2));
    check(log.reloads[1], "the same file again is a reload: the camera stays");
    check(log.materialCounts[1] == materialCount("MultiMaterial.glb"));
    check(log.errors.empty());
};

auto tLivePartial = test("LiveModel/partialWriteKeepsTheShownModel") = []
{
    auto folder = LiveFolder {};
    auto file = folder / "live.glb";
    check(Files::copyFile(ownAsset("CheckerCube.glb"), file));

    auto live = LiveModel {fastOptions()};
    auto log = LiveLog {live};
    live.open(file);

    auto bytes = Files::readFile(ownAsset("MultiMaterial.glb"));
    Files::writeFile(file, std::string_view {bytes}.substr(0, bytes.size() / 2));

    check(log.waitForErrors(1), "the truncated file is reported");
    check(log.paths.size() == 1, "and never shown");
    check(live.getShownPath() == file);

    Files::writeFile(file, bytes);

    check(log.waitForUpdates(2), "the write that completes it reloads");
    check(log.reloads[1]);
    check(log.materialCounts[1] == materialCount("MultiMaterial.glb"));
};

auto tLiveFolder = test("LiveModel/folderShowsTheModelWrittenLast") = []
{
    auto folder = LiveFolder {};
    auto watched = folder / "exports";

    auto live = LiveModel {fastOptions()};
    auto log = LiveLog {live};
    live.open(watched);

    check(Files::isDirectory(watched), "a missing folder is created");
    check(log.paths.empty() && live.getShownPath().empty());

    check(Files::copyFile(ownAsset("CheckerCube.glb"), watched / "cube.glb"));
    check(log.waitForUpdates(1));
    check(log.paths[0] == watched / "cube.glb" && !log.reloads[0]);

    Files::writeFile(watched / "notes.txt", "not a model");
    check(Files::copyFile(ownAsset("MultiMaterial.glb"), watched / "other.glb"));
    check(log.waitForUpdates(2));
    check(log.paths[1] == watched / "other.glb");
    check(!log.reloads[1], "another file frames the camera afresh");

    check(Files::copyFile(ownAsset("CheckerCube.glb"), watched / "other.glb"));
    check(log.waitForUpdates(3));
    check(log.paths[2] == watched / "other.glb" && log.reloads[2]);
};

auto tLiveFolderStart = test("LiveModel/folderStartsWithTheModelAlreadyThere") = []
{
    auto folder = LiveFolder {};
    check(Files::copyFile(ownAsset("CheckerCube.glb"), folder / "cube.glb"));

    auto live = LiveModel {fastOptions()};
    auto log = LiveLog {live};
    live.open(folder.folder.path());

    check(log.paths.size() == 1 && log.paths[0] == folder / "cube.glb");
};

auto tLiveObjSidecar = test("LiveModel/objReloadsWhenItsMaterialLibraryChanges") = []
{
    auto folder = LiveFolder {};
    auto file = folder / "quad.obj";
    Files::writeFile(folder / "quad.mtl", "newmtl Paint\nKd 1 0 0\n");
    Files::writeFile(file,
                     "mtllib quad.mtl\nv 0 0 0\nv 1 0 0\nv 0 1 0\n"
                     "usemtl Paint\nf 1 2 3\n");

    auto live = LiveModel {fastOptions()};
    auto log = LiveLog {live};
    auto colours = Vector<Vec4> {};
    live.onUpdate = [&paths = log.paths, &colours](const LiveModelUpdate& update)
    {
        paths.add(update.path);
        colours.add(update.model.materials[0].baseColourFactor);
    };
    live.open(file);
    check(log.paths.size() == 1 && colours[0].x == 1.f);

    Files::writeFile(folder / "quad.mtl", "newmtl Paint\nKd 0.0 0.0 1.0\n");

    check(log.waitForUpdates(2));
    check(colours[1].x == 0.f && colours[1].z == 1.f);
};

auto tLiveMissing = test("LiveModel/missingFileIsReportedAndPickedUpLater") = []
{
    auto folder = LiveFolder {};
    auto file = folder / "later.glb";

    auto live = LiveModel {fastOptions()};
    auto log = LiveLog {live};
    live.open(file);

    check(log.errors.size() == 1 && log.paths.empty());

    check(Files::copyFile(ownAsset("CheckerCube.glb"), file));
    check(log.waitForUpdates(1));
    check(!log.reloads[0], "nothing was shown before, so the camera frames it");
};

auto tLiveClose = test("LiveModel/closeStopsWatching") = []
{
    auto folder = LiveFolder {};
    auto file = folder / "live.glb";
    check(Files::copyFile(ownAsset("CheckerCube.glb"), file));

    auto live = LiveModel {fastOptions()};
    auto log = LiveLog {live};
    live.open(file);
    live.close();

    check(!live.isWatching() && live.getShownPath().empty());
    check(Files::copyFile(ownAsset("MultiMaterial.glb"), file));

    eacp::Threads::runEventLoopUntil([] { return false; }, MS {400});
    check(log.paths.size() == 1);
};

auto tLiveDefaultFolder = test("LiveModel/defaultLiveLinkFolderIsInTemp") = []
{
    auto folder = defaultLiveLinkFolder();
    check(folder.fileName() == "eacp_live_link");
    check(Files::isWithin(folder, FilePath::tempDirectory()));
};
#endif
