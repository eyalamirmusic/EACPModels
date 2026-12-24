#pragma once

#include "../Common.h"

namespace EACPModels::Blocks
{
// A ShaderProgram whose authoring vocabulary is public, so a shading function
// written outside define() - this library's, or a game's own - can branch,
// keep a variable, make a constant, declare an override and pull an instance
// field. A game derives its programs from this instead of ShaderProgram and
// passes *this to the functions that need it; everything else stays as in any
// eacp program.
class ComposedProgram : public GPU::ShaderProgram
{
public:
    using GPU::ShaderProgram::constant;
    using GPU::ShaderProgram::ifThen;
    using GPU::ShaderProgram::instanceId;
    using GPU::ShaderProgram::instanceInput;
    using GPU::ShaderProgram::loop;
    using GPU::ShaderProgram::overrideConstant;
    using GPU::ShaderProgram::setFragment;
    using GPU::ShaderProgram::setPosition;
    using GPU::ShaderProgram::var;
    using GPU::ShaderProgram::varying;
    using GPU::ShaderProgram::vertexInput;
    using GPU::ShaderProgram::vertexStage;
};
} // namespace EACPModels::Blocks
