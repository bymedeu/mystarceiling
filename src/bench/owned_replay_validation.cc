#include "bench/owned_replay_private.hh"

#include "appearance_trial_instances.hh"
#include "appearance_trial_private.hh"
#include "bench/startup.hh"
#include "bench/startup_private.hh"

#include <glad/gl.h>
#include <mystarceiling/render/appearance_trial.hh>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <span>
#include <stdexcept>

namespace msc::bench
{
    namespace
    {
        bool equal_instance(const render::trial::Instance& a,
                            const render::trial::Instance& b)
        {
            return a.enu == b.enu && a.magnitude == b.magnitude &&
                a.colour == b.colour && a.key.low == b.key.low &&
                a.key.high == b.key.high;
        }

        void validate_buffer(std::span<const render::TrialStar> stars)
        {
            std::array<render::trial::Instance, startup_validation_records>
                scratch;
            for (std::size_t offset = 0; offset < stars.size();)
            {
                const auto count =
                    std::min(scratch.size(), stars.size() - offset);
                const auto expected =
                    render::trial::pack_instances(stars.subspan(offset, count));
                startup_validate_packing(stars.subspan(offset, count),
                                         expected);
                glGetBufferSubData(
                    GL_ARRAY_BUFFER,
                    static_cast<GLintptr>(offset * sizeof(scratch[0])),
                    static_cast<GLsizeiptr>(count * sizeof(scratch[0])),
                    scratch.data());
                startup_require_gl();
                for (std::size_t i = 0; i < count; ++i)
                    if (!equal_instance(scratch[i], expected[i]))
                        throw std::runtime_error(
                            "Owned uploaded instance mismatch");
                offset += count;
            }
        }
    } // namespace

    void owned_complete_frame(render::trial::Resources& resources,
                              const render::trial::State& state)
    {
        const auto result = render::trial::render(resources, state);
        if (!result)
            throw std::runtime_error(result.error());
        glFinish();
        startup_require_gl();
    }

    void validate_owned_gpu(const render::trial::Resources& resources,
                            std::span<const render::TrialStar> stars)
    {
        glBindVertexArray(resources.vao);
        glBindBuffer(GL_ARRAY_BUFFER, resources.buffer);
        GLint64 bytes{};
        glGetBufferParameteri64v(GL_ARRAY_BUFFER, GL_BUFFER_SIZE, &bytes);
        if (resources.count != static_cast<GLsizei>(stars.size()) ||
            bytes !=
                static_cast<GLint64>(stars.size() *
                                     render::trial::instance_stride()))
            throw std::runtime_error(
                "Owned uploaded instance size/count mismatch");
        startup_require_gl();
        validate_buffer(stars);
        std::array<float, 4> pixel{};
        glBindFramebuffer(GL_FRAMEBUFFER, resources.framebuffer);
        glReadPixels(resources.width / 2, resources.height / 2, 1, 1, GL_RGBA,
                     GL_FLOAT, pixel.data());
        startup_require_gl();
        if (!std::ranges::all_of(pixel, [](float value)
                                 { return std::isfinite(value); }))
            throw std::runtime_error(
                "Owned completed frame contains nonfinite light");
    }
} // namespace msc::bench
