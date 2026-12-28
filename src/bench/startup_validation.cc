#include "bench/startup_private.hh"

#include "bench/startup.hh"

#include "appearance_trial_instances.hh"
#include "appearance_trial_private.hh"

#include <glad/gl.h>
#include <mystarceiling/render/appearance_trial.hh>

#include <algorithm>
#include <array>
#include <cstddef>
#include <span>
#include <stdexcept>
#include <type_traits>

namespace msc::bench
{
    namespace
    {
        using render::trial::Instance;

        bool same_record(const Instance& left, const Instance& right)
        {
            // Compare members, never indeterminate inter-field/tail padding.
            return left.enu == right.enu && left.magnitude == right.magnitude &&
                left.colour == right.colour && left.key.low == right.key.low &&
                left.key.high == right.key.high;
        }

        bool matches_star(const render::TrialStar& star, const Instance& packed)
        {
            const std::array expected{static_cast<float>(star.enu.x()),
                                      static_cast<float>(star.enu.y()),
                                      static_cast<float>(star.enu.z())};
            return packed.enu == expected &&
                packed.magnitude ==
                static_cast<float>(std::clamp(star.magnitude, -30.0, 31.0)) &&
                packed.colour == star.colour &&
                packed.key.low == star.animation_key.low &&
                packed.key.high == star.animation_key.high;
        }

        void validate_content(std::span<const Instance> packed)
        {
            static_assert(std::is_trivially_copyable_v<Instance>);
            std::array<Instance, startup_validation_records> scratch;
            for (std::size_t offset = 0; offset < packed.size();)
            {
                const auto count =
                    std::min(scratch.size(), packed.size() - offset);
                glGetBufferSubData(
                    GL_ARRAY_BUFFER,
                    static_cast<GLintptr>(offset * sizeof(Instance)),
                    static_cast<GLsizeiptr>(count * sizeof(Instance)),
                    scratch.data());
                startup_require_gl();
                for (std::size_t i = 0; i < count; ++i)
                    if (!same_record(scratch[i], packed[offset + i]))
                        throw std::runtime_error(
                            "Startup buffer content mismatch");
                offset += count;
            }
        }

        void attribute_value(GLuint index, GLenum property, GLint expected)
        {
            GLint actual{};
            glGetVertexAttribiv(index, property, &actual);
            if (actual != expected)
                throw std::runtime_error("Startup VAO attribute mismatch");
        }

        void validate_attribute(GLuint index,
                                const render::trial::Resources& resources)
        {
            constexpr std::array<GLint, 4> sizes{3, 1, 3, 2};
            constexpr std::array<GLint, 4> types{
                GL_FLOAT, GL_FLOAT, GL_UNSIGNED_BYTE, GL_UNSIGNED_INT};
            constexpr std::array offsets{
                offsetof(Instance, enu), offsetof(Instance, magnitude),
                offsetof(Instance, colour), offsetof(Instance, key)};
            attribute_value(index, GL_VERTEX_ATTRIB_ARRAY_ENABLED, GL_TRUE);
            attribute_value(index, GL_VERTEX_ATTRIB_ARRAY_SIZE, sizes[index]);
            attribute_value(index, GL_VERTEX_ATTRIB_ARRAY_TYPE, types[index]);
            attribute_value(index, GL_VERTEX_ATTRIB_ARRAY_NORMALIZED,
                            index == 2);
            attribute_value(index, GL_VERTEX_ATTRIB_ARRAY_INTEGER, index == 3);
            attribute_value(index, GL_VERTEX_ATTRIB_ARRAY_STRIDE,
                            sizeof(Instance));
            attribute_value(index, GL_VERTEX_ATTRIB_ARRAY_DIVISOR, 1);
            attribute_value(index, GL_VERTEX_ATTRIB_ARRAY_BUFFER_BINDING,
                            static_cast<GLint>(resources.buffer));
            void* pointer{};
            glGetVertexAttribPointerv(index, GL_VERTEX_ATTRIB_ARRAY_POINTER,
                                      &pointer);
            if (pointer != reinterpret_cast<void*>(offsets[index]))
                throw std::runtime_error(
                    "Startup VAO attribute offset mismatch");
            startup_require_gl();
        }
    } // namespace

    void startup_require_gl()
    {
        if (glGetError() != GL_NO_ERROR)
            throw std::runtime_error("Startup OpenGL operation failed");
    }

    void startup_validate_packing(std::span<const render::TrialStar> stars,
                                  std::span<const Instance> packed)
    {
        if (stars.size() != packed.size())
            throw std::runtime_error("Startup packed record count mismatch");
        for (std::size_t i = 0; i < stars.size(); ++i)
            if (!matches_star(stars[i], packed[i]))
                throw std::runtime_error("Startup packing invariant failed");
    }

    void startup_validate_buffer(const render::trial::Resources& resources,
                                 std::span<const Instance> packed)
    {
        if (!resources.vao || !resources.buffer ||
            !glIsVertexArray(resources.vao) || !glIsBuffer(resources.buffer) ||
            resources.count != static_cast<GLsizei>(packed.size()))
            throw std::runtime_error("Startup GL allocation/count failed");
        glBindVertexArray(resources.vao);
        glBindBuffer(GL_ARRAY_BUFFER, resources.buffer);
        GLint64 bytes{};
        GLint usage{};
        glGetBufferParameteri64v(GL_ARRAY_BUFFER, GL_BUFFER_SIZE, &bytes);
        glGetBufferParameteriv(GL_ARRAY_BUFFER, GL_BUFFER_USAGE, &usage);
        if (bytes != static_cast<GLint64>(packed.size_bytes()) ||
            usage != GL_STATIC_DRAW)
            throw std::runtime_error("Startup GL buffer size/usage mismatch");
        startup_require_gl();
        for (GLuint index = 0; index < 4; ++index)
            validate_attribute(index, resources);
        validate_content(packed);
    }
} // namespace msc::bench
