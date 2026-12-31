#include "bench/gpu.hh"
#include "appearance_trial_private.hh"

#include <GLFW/glfw3.h>
#include <glad/gl.h>

#include <algorithm>
#include <span>
#include <stdexcept>
#include <string>

namespace msc::bench
{
    namespace
    {
        std::string provider_error()
        {
            const char* text{};
            const auto code = glfwGetError(&text);
            return std::to_string(code) + ": " +
                (text ? text : "no provider detail");
        }

        std::string gl_string(GLenum key)
        {
            const auto* value = glGetString(key);
            if (!value)
                throw std::runtime_error("OpenGL identity unavailable");
            return reinterpret_cast<const char*>(value);
        }

        void open(render::trial::Window& window, int width, int height)
        {
            glfwInitHint(GLFW_PLATFORM, GLFW_PLATFORM_NULL);
            if (glfwInit() != GLFW_TRUE)
                throw std::runtime_error("GPU unavailable: GLFW NULL: " +
                                         provider_error());
            glfwDefaultWindowHints();
            glfwWindowHint(GLFW_CONTEXT_CREATION_API, GLFW_EGL_CONTEXT_API);
            glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
            glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
            glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
            glfwWindowHint(GLFW_ALPHA_BITS, 8);
            glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
            window.handle = glfwCreateWindow(
                width, height, "MSC benchmark offscreen", nullptr, nullptr);
            if (!window.handle)
                throw std::runtime_error("GPU unavailable: NULL/EGL: " +
                                         provider_error());
            glfwMakeContextCurrent(window.handle);
            if (glfwGetCurrentContext() != window.handle)
                throw std::runtime_error("GPU unavailable: make current: " +
                                         provider_error());
            if (!gladLoadGL(glfwGetProcAddress) || !GLAD_GL_VERSION_3_3)
                throw std::runtime_error(
                    "GPU unsupported: OpenGL 3.3 core required");
            glfwSwapInterval(0);
        }
    } // namespace

    OffscreenContext::OffscreenContext(int width, int height,
                                       Metadata& metadata)
    {
        metadata["gpu_backend"] =
            "GLFW NULL/EGL offscreen pbuffer; no presentation";
        open(window_, width, height);
        metadata["gl_vendor"] = gl_string(GL_VENDOR);
        metadata["gl_renderer"] = gl_string(GL_RENDERER);
        metadata["gl_version"] = gl_string(GL_VERSION);
        metadata["glsl_version"] = gl_string(GL_SHADING_LANGUAGE_VERSION);
        metadata["glfw_version"] = glfwGetVersionString();
        metadata["gpu_status"] = "context_available";
    }

    GLint timestamp_counter_bits()
    {
        if (!glGetQueryiv || !glQueryCounter || !glGetQueryObjectui64v ||
            !glGenQueries || !glDeleteQueries)
            throw std::runtime_error(
                "GPU unsupported: timestamp queries unavailable");
        GLint bits{};
        glGetQueryiv(GL_TIMESTAMP, GL_QUERY_COUNTER_BITS, &bits);
        if (glGetError() != GL_NO_ERROR || bits != 64)
            throw std::runtime_error(
                "GPU unsupported: a 64-bit timestamp counter is required for "
                "unambiguous long batches");
        return bits;
    }

    void allocate_queries(std::span<GLuint> queries)
    {
        glGenQueries(static_cast<GLsizei>(queries.size()), queries.data());
        if (glGetError() == GL_NO_ERROR &&
            std::ranges::none_of(queries, [](GLuint id) { return id == 0; }))
            return;
        glDeleteQueries(static_cast<GLsizei>(queries.size()), queries.data());
        throw std::runtime_error("GPU query allocation failed");
    }

    void record_gpu_timer_metadata(Metadata& metadata, bool passes)
    {
        GpuTimer support_check;
        metadata["gpu_timestamp_counter_bits"] =
            std::to_string(support_check.counter_bits());
        if (passes)
            metadata["gpu_pass_timer"] =
                "probe v1: 3 GL_TIMESTAMP markers/frame + 2 outer; "
                "50 queries/16 frames; retrieve after outer endpoint";
        else
            metadata["gpu_timer"] =
                "GL_TIMESTAMP begin/end; retrieve once per 16-frame batch";
    }

    GpuTimer::GpuTimer() : bits_{timestamp_counter_bits()}
    {
        allocate_queries(queries_);
    }

    GpuTimer::~GpuTimer()
    {
        glDeleteQueries(static_cast<GLsizei>(queries_.size()), queries_.data());
    }

    GLint GpuTimer::counter_bits() const noexcept
    {
        return bits_;
    }

    void GpuTimer::begin()
    {
        glQueryCounter(queries_[0], GL_TIMESTAMP);
    }

    double GpuTimer::end_seconds()
    {
        glQueryCounter(queries_[1], GL_TIMESTAMP);
        glFlush();
        GLuint64 start_timestamp{}, end_timestamp{};
        // Blocking retrieval only at batch end; no per-frame completion wait.
        glGetQueryObjectui64v(queries_[1], GL_QUERY_RESULT, &end_timestamp);
        glGetQueryObjectui64v(queries_[0], GL_QUERY_RESULT, &start_timestamp);
        if (glGetError() != GL_NO_ERROR)
            throw std::runtime_error("GPU timestamp query failed");
        if (end_timestamp < start_timestamp)
            throw std::runtime_error("GPU timestamps out of order or wrapped");
        const auto elapsed = end_timestamp - start_timestamp;
        if (elapsed == 0)
            throw std::runtime_error("GPU timer returned zero duration");
        return static_cast<double>(elapsed) * 1e-9;
    }
} // namespace msc::bench
