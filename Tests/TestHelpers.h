#pragma once

#include <EACPModels/EACPModels.h>

#include <NanoTest/NanoTest.h>
#include <eacp/Core/Maths/Maths.h>
#include <eacp/Core/Utils/Strings.h>

#include <algorithm>
#include <cstdint>
#include <numbers>
#include <optional>
#include <string>
#include <string_view>

// What several test files share. In a unity build they are one translation
// unit, where a helper repeated in two files would clash.
namespace TestHelpers
{
using namespace EACPModels;
using eacp::Strings::asBytes;
using eacp::Strings::contains;

inline constexpr auto halfRoot = std::numbers::sqrt2_v<float> * 0.5f;

inline constexpr auto onePixelPng =
    "data:image/png;base64,"
    "iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAQAAAC1HAwCAAAAC0lEQVR42mNk"
    "+A8AAQUBAScY42YAAAAASUVORK5CYII=";

inline bool near(float a, float b, float allowed = 1e-5f)
{
    return eacp::Maths::nearlyEqual(a, b, allowed);
}

inline bool near(const Vec3& a, const Vec3& b, float allowed = 1e-5f)
{
    return length(a - b) <= allowed;
}

inline bool nearPerAxis(const Vec3& a, const Vec3& b, float allowed = 1e-5f)
{
    return near(a.x, b.x, allowed) && near(a.y, b.y, allowed)
           && near(a.z, b.z, allowed);
}

inline bool nearPerAxis(const Vec4& a, const Vec4& b, float allowed = 1e-5f)
{
    return nearPerAxis(a.xyz(), b.xyz(), allowed) && near(a.w, b.w, allowed);
}

inline Vector<std::uint8_t> copyBytes(std::string_view text)
{
    auto bytes = Vector<std::uint8_t> {};
    bytes.assign(text.begin(), text.end());
    return bytes;
}

inline std::optional<Model> importDocument(const std::string& json)
{
    auto result = importGltf(asBytes(json));
    nano::check(result.model.has_value(), result.error);
    if (result.model)
        nano::check(result.model->warnings.empty(), "imports without warnings");
    return result.model;
}

inline const Material* materialNamed(const Model& model, std::string_view name)
{
    auto found = std::find_if(model.materials.begin(),
                              model.materials.end(),
                              [&](const Material& material)
                              { return material.name == name; });
    return found == model.materials.end() ? nullptr : &*found;
}

inline bool hasSameTurns(const Pose& a, const Pose& b)
{
    for (int i = 0; i < a.locals.size(); ++i)
    {
        if (a.locals[i].rotation != b.locals[i].rotation)
            return false;
    }

    return a.locals.size() == b.locals.size();
}

#ifdef EACP_MODELS_OWN_ASSET_DIRECTORY
inline FilePath ownAsset(std::string_view name)
{
    return FilePath(EACP_MODELS_OWN_ASSET_DIRECTORY) / name;
}
#endif
} // namespace TestHelpers
