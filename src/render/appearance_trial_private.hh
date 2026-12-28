#pragma once

#include <mystarceiling/render/appearance_trial.hh>

#include <GLFW/glfw3.h>
#include <glad/gl.h>

#include <cstddef>
#include <expected>
#include <span>
#include <string>
#include <vector>

namespace msc::render::trial
{
    class Playback;
    [[nodiscard]] std::size_t instance_stride();
    inline constexpr std::size_t magnitude_block_size = 256;

    struct Window
    {
        GLFWwindow* handle{};
        Window() = default;
        Window(const Window&) = delete;
        Window& operator=(const Window&) = delete;
        ~Window();
    };

    struct Resources
    {
        GLuint stars{}, display{}, vao{}, buffer{}, framebuffer{}, texture{};
        int width{}, height{};
        GLsizei count{};
        GLint sky_rotation{-1}, camera_frame{-1}, camera_lens{-1};
        double faintest{};
        std::size_t packed_host_capacity{};
        std::vector<float> playback_block_magnitudes;
        Resources() = default;
        Resources(const Resources&) = delete;
        Resources& operator=(const Resources&) = delete;
        ~Resources();
    };

    struct State
    {
        TrialSettings settings;
        core::appearance::AnimationClock clock;
        Playback* playback{};
    };

    [[nodiscard]] std::expected<void, std::string>
    initialize(Window&, const TrialSettings&);
    [[nodiscard]] std::expected<void, std::string>
    initialize(Resources&, std::span<const TrialStar>, const TrialSettings&);
    [[nodiscard]] std::expected<void, std::string>
    initialize_playback(Resources&, std::span<const TrialStar>,
                        const TrialSettings&);
    // Private benchmark/test seams: select both sources before linking and ray
    // initialization. Ordinary overloads forward the original production GLSL.
    [[nodiscard]] std::expected<void, std::string>
    initialize(Resources&, std::span<const TrialStar>, const TrialSettings&,
               const char* vertex_source);
    [[nodiscard]] std::expected<void, std::string>
    initialize(Resources&, std::span<const TrialStar>, const TrialSettings&,
               const char* vertex_source, const char* fragment_source);
    [[nodiscard]] std::expected<void, std::string> resize(Resources&, int width,
                                                          int height);
    [[nodiscard]] std::expected<void, std::string> render(Resources&,
                                                          const State&);
    void setup_frame(const Resources&);
    void draw_stars(Resources&, const State&);
    void display(const Resources&);
    [[nodiscard]] std::expected<void, std::string> validate_frame();
    void install_controls(GLFWwindow*, State&);
    void update_title(GLFWwindow*, const State&);
    void initialize_rays(GLuint program, const TrialSettings&);
} // namespace msc::render::trial
