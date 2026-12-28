#include <GLFW/glfw3.h>
#include <expected>
#include <glad/gl.h>
#include <mystarceiling/render/appearance_trial.hh>
#include <ranges>
#include <span>
#include <string>
#include "appearance_trial_instances.hh"
#include "appearance_trial_private.hh"
#include "appearance_trial_shaders.hh"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <vector>

namespace msc::render::trial
{
    namespace
    {
        GLuint shader(GLenum type, const char* source, std::string& error)
        {
            const auto result = glCreateShader(type);
            glShaderSource(result, 1, &source, nullptr);
            glCompileShader(result);
            GLint ok{};
            glGetShaderiv(result, GL_COMPILE_STATUS, &ok);
            if (ok == GL_TRUE)
                return result;
            GLint length{};
            glGetShaderiv(result, GL_INFO_LOG_LENGTH, &length);
            error.resize(static_cast<std::size_t>(std::max(length, 1)));
            glGetShaderInfoLog(result, length, nullptr, error.data());
            glDeleteShader(result);
            return 0;
        }

        void attribute(GLuint index, GLint size, GLenum type,
                       std::size_t offset)
        {
            glVertexAttribPointer(index, size, type, type == GL_UNSIGNED_BYTE,
                                  sizeof(Instance),
                                  reinterpret_cast<const void*>(offset));
            glEnableVertexAttribArray(index);
            glVertexAttribDivisor(index, 1);
        }

        std::vector<float> block_magnitudes(std::span<const Instance> data)
        {
            std::vector<float> first;
            first.reserve(data.size() / magnitude_block_size +
                          (data.size() % magnitude_block_size != 0));
            auto previous = -std::numeric_limits<float>::infinity();
            for (std::size_t i = 0; i < data.size(); ++i)
            {
                const auto magnitude = data[i].magnitude;
                if (!std::isfinite(magnitude) || magnitude < previous)
                    return {};
                if (i % magnitude_block_size == 0)
                    first.push_back(magnitude);
                previous = magnitude;
            }
            return first;
        }

        void upload(Resources& resources, std::span<const TrialStar> stars,
                    bool playback)
        {
            const auto data = pack_instances(stars);
            resources.packed_host_capacity = data.capacity();
            if (playback)
                resources.playback_block_magnitudes = block_magnitudes(data);
            upload_instances(resources, data);
        }
    } // namespace

    void upload_instances(Resources& resources, std::span<const Instance> data)
    {
        glGenVertexArrays(1, &resources.vao);
        glGenBuffers(1, &resources.buffer);
        glBindVertexArray(resources.vao);
        glBindBuffer(GL_ARRAY_BUFFER, resources.buffer);
        glBufferData(GL_ARRAY_BUFFER,
                     static_cast<GLsizeiptr>(data.size() * sizeof(Instance)),
                     data.data(), GL_STATIC_DRAW);
        attribute(0, 3, GL_FLOAT, offsetof(Instance, enu));
        attribute(1, 1, GL_FLOAT, offsetof(Instance, magnitude));
        attribute(2, 3, GL_UNSIGNED_BYTE, offsetof(Instance, colour));
        glVertexAttribIPointer(
            3, 2, GL_UNSIGNED_INT, sizeof(Instance),
            reinterpret_cast<const void*>(offsetof(Instance, key)));
        glEnableVertexAttribArray(3);
        glVertexAttribDivisor(3, 1);
        resources.count = static_cast<GLsizei>(data.size());
    }

    std::size_t instance_stride()
    {
        return sizeof(Instance);
    }

    Window::~Window()
    {
        if (handle != nullptr)
            glfwDestroyWindow(handle);
        glfwTerminate();
    }

    Resources::~Resources()
    {
        glDeleteTextures(1, &texture);
        glDeleteFramebuffers(1, &framebuffer);
        glDeleteBuffers(1, &buffer);
        glDeleteVertexArrays(1, &vao);
        glDeleteProgram(stars);
        glDeleteProgram(display);
    }

    namespace
    {
        GLuint compile_program(const char* vertex, const char* fragment,
                               std::string& error)
        {
            const auto vs = shader(GL_VERTEX_SHADER, vertex, error);
            if (vs == 0)
                return 0;
            const auto fs = shader(GL_FRAGMENT_SHADER, fragment, error);
            if (fs == 0)
            {
                glDeleteShader(vs);
                return 0;
            }
            const auto result = glCreateProgram();
            glAttachShader(result, vs);
            glAttachShader(result, fs);
            glLinkProgram(result);
            glDeleteShader(vs);
            glDeleteShader(fs);
            GLint ok{};
            glGetProgramiv(result, GL_LINK_STATUS, &ok);
            if (ok == GL_TRUE)
                return result;
            GLint length{};
            glGetProgramiv(result, GL_INFO_LOG_LENGTH, &length);
            error.resize(static_cast<std::size_t>(std::max(length, 1)));
            glGetProgramInfoLog(result, length, nullptr, error.data());
            glDeleteProgram(result);
            return 0;
        }

        std::expected<void, std::string> initialize_resources(
            Resources& resources, std::span<const TrialStar> stars,
            const TrialSettings& settings, const char* vertex_source,
            const char* fragment_source, bool playback)
        {
            if (stars.size() > static_cast<std::size_t>(
                                   std::numeric_limits<GLsizei>::max()) ||
                !valid_stars(stars))
                return std::unexpected{"Invalid MSC viewer stars"};
            std::string error;
            resources.stars =
                compile_program(vertex_source, fragment_source, error);
            if (resources.stars == 0)
                return std::unexpected{"Star shader failure: " + error};
            resources.display =
                compile_program(display_vertex, display_fragment, error);
            if (resources.display == 0)
                return std::unexpected{"Display shader failure: " + error};
            upload(resources, stars, playback);
            initialize_rays(resources.stars, settings);
            glGenFramebuffers(1, &resources.framebuffer);
            glGenTextures(1, &resources.texture);
            glDisable(GL_FRAMEBUFFER_SRGB);
            if (glGetError() != GL_NO_ERROR)
                return std::unexpected{"OpenGL MSC viewer allocation failed"};
            return {};
        }
    } // namespace

    std::expected<void, std::string> initialize(Window& window,
                                                const TrialSettings& settings)
    {
        if (glfwInit() != GLFW_TRUE)
            return std::unexpected{"GLFW initialization failed"};
        glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
        glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
        glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
        window.handle =
            glfwCreateWindow(settings.width, settings.height,
                             "MyStarCeiling viewer", nullptr, nullptr);
        if (window.handle == nullptr)
            return std::unexpected{"Could not create MSC viewer window"};
        glfwMakeContextCurrent(window.handle);
        glfwSwapInterval(1);
        if (gladLoadGL(glfwGetProcAddress) == 0)
            return std::unexpected{"Could not load OpenGL 3.3"};
        return {};
    }

    std::expected<void, std::string>
    initialize_playback(Resources& resources, std::span<const TrialStar> stars,
                        const TrialSettings& settings)
    {
        const auto vertex = playback_star_vertex();
        if (auto result =
                initialize_resources(resources, stars, settings, vertex.c_str(),
                                     star_fragment, true);
            !result)
            return result;
        resources.sky_rotation =
            glGetUniformLocation(resources.stars, "sky_rotation");
        resources.camera_frame =
            glGetUniformLocation(resources.stars, "camera_frame");
        resources.camera_lens =
            glGetUniformLocation(resources.stars, "camera_lens");
        if (resources.sky_rotation < 0 || resources.camera_frame < 0 ||
            resources.camera_lens < 0)
            return std::unexpected{"Missing MSC playback pose uniform"};
        resources.faintest = stars.empty()
            ? settings.limiting_magnitude
            : std::ranges::max(stars |
                               std::views::transform(&TrialStar::magnitude));
        return {};
    }

    std::expected<void, std::string>
    initialize(Resources& resources, std::span<const TrialStar> stars,
               const TrialSettings& settings)
    {
        return initialize(resources, stars, settings, star_vertex);
    }

    std::expected<void, std::string>
    initialize(Resources& resources, std::span<const TrialStar> stars,
               const TrialSettings& settings, const char* vertex_source)
    {
        return initialize(resources, stars, settings, vertex_source,
                          star_fragment);
    }

    std::expected<void, std::string>
    initialize(Resources& resources, std::span<const TrialStar> stars,
               const TrialSettings& settings, const char* vertex_source,
               const char* fragment_source)
    {
        return initialize_resources(resources, stars, settings, vertex_source,
                                    fragment_source, false);
    }

    std::expected<void, std::string> resize(Resources& resources, int width,
                                            int height)
    {
        if (resources.width == width && resources.height == height)
            return {};
        glBindTexture(GL_TEXTURE_2D, resources.texture);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA32F, width, height, 0, GL_RGBA,
                     GL_FLOAT, nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glBindFramebuffer(GL_FRAMEBUFFER, resources.framebuffer);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0,
                               GL_TEXTURE_2D, resources.texture, 0);
        if (glGetError() != GL_NO_ERROR ||
            glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
            return std::unexpected{
                "OpenGL floating framebuffer allocation failed"};
        resources.width = width;
        resources.height = height;
        return {};
    }
} // namespace msc::render::trial
