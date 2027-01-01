#include "FightAssets.h"

namespace OverclockDemo
{
namespace
{
#ifdef OVERCLOCK_LIGHT_ASSET
constexpr auto streetAsset = "OverclockStreetLight.glb";
constexpr auto vesperAsset = "OverclockVesperLight.glb";
constexpr auto wardenAsset = "OverclockWardenLight.glb";
#else
constexpr auto streetAsset = "OverclockStreet.glb";
constexpr auto vesperAsset = "OverclockVesper.glb";
constexpr auto wardenAsset = "OverclockWarden.glb";
#endif
} // namespace

ImportResult FightAssets::street()
{
    return importBundledGltf(streetAsset);
}

ImportResult FightAssets::vesper()
{
    return importBundledGltf(vesperAsset);
}

ImportResult FightAssets::warden()
{
    return importBundledGltf(wardenAsset);
}

ImportResult FightAssets::baton()
{
    return importBundledGltf("OverclockBaton.glb");
}

ImportResult FightAssets::moves()
{
    return importBundledGltf("OverclockMoves.glb");
}
} // namespace OverclockDemo
