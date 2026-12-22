#pragma once

#include "../Common.h"

namespace EACPModels::Blocks
{
// Whether a program prepared for one draws as it would prepared for the other.
// The library, vertex layout and constants are left out: the program fills
// them in itself.
bool describeSamePipeline(const GPU::RenderPipelineDescriptor& first,
                          const GPU::RenderPipelineDescriptor& second);

// A program for a block that is told its pass's formats every frame.
// ShaderProgram::prepare() builds a pipeline each time it is called, so this
// keeps a prepared program for each pipeline asked for, and points at the
// last one.
template <typename Program>
class PipelinePrograms
{
public:
    // `setUp` gives a new program its vertices.
    template <typename SetUp>
    bool prepare(const GPU::RenderPipelineDescriptor& pipeline, SetUp&& setUp)
    {
        current = indexOf(pipeline);

        if (current == entries.size())
        {
            auto program = makeOwned<Program>();
            setUp(*program);
            program->prepare(pipeline);
            entries.add(Entry {pipeline, std::move(program)});
        }

        return isReady();
    }

    bool isReady() const
    {
        return current < entries.size()
               && entries[current].program->pipeline().isValid();
    }

    // How many pipelines have been built.
    int getNumPipelines() const { return entries.size(); }

    Program& operator*() const { return *entries[current].program; }
    Program* operator->() const { return entries[current].program.get(); }

private:
    struct Entry
    {
        GPU::RenderPipelineDescriptor pipeline;
        OwningPointer<Program> program;
    };

    int indexOf(const GPU::RenderPipelineDescriptor& pipeline) const
    {
        for (int index = 0; index < entries.size(); ++index)
            if (describeSamePipeline(entries[index].pipeline, pipeline))
                return index;

        return entries.size();
    }

    Vector<Entry> entries;
    int current = 0;
};
} // namespace EACPModels::Blocks
