#pragma once

#include "../Common.h"

#include <Miro/Json.h>

#include <optional>
#include <string>
#include <string_view>

namespace EACPModels
{
// A glTF object's "extras": what Blender writes from an object's, a mesh's, a
// material's, an action's or a scene's custom properties. json is null where the file has
// none. The getters read one key of an extras object and are empty when the
// key is missing or holds another type.
struct Extras
{
    bool empty() const;
    bool contains(std::string_view key) const;
    const Miro::Json::Value* find(std::string_view key) const;

    std::optional<std::string> getString(std::string_view key) const;
    std::optional<double> getNumber(std::string_view key) const;

    // true and false, or a number, nonzero meaning true, as older Blenders
    // store a boolean property.
    std::optional<bool> getBool(std::string_view key) const;

    std::optional<Vector<double>> getNumbers(std::string_view key) const;
    std::optional<Vec3> getVec3(std::string_view key) const;

    Miro::Json::Value json;
};

// Malformed JSON reads as no extras.
Extras parseExtras(std::string_view json);
} // namespace EACPModels
