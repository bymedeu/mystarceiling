#include <GLFW/glfw3.h>
#include <expected>
#include <mystarceiling/render/appearance_trial.hh>
#include <span>
#include <string>

#include "appearance_trial_playback.hh"
#include "appearance_trial_private.hh"

#include <chrono>
#include <exception>
#include <optional>
#include <thread>
#include <utility>
#include <vector>

namespace msc::render
{
    namespace
    {
        std::expected<void, std::string> draw_frame(GLFWwindow* window,
                                                    trial::Resources& resources,
                                                    const trial::State& state,
                                                    int width, int height)
        {
            if (auto result = trial::resize(resources, width, height); !result)
                return result;
            if (state.playback != nullptr)
                state.playback->update(std::chrono::steady_clock::now());
            if (auto result = trial::render(resources, state); !result)
                return result;
            glfwSwapBuffers(window);
            if (state.playback != nullptr)
            {
                trial::update_title(window, state);
                state.playback->report_frame(std::chrono::steady_clock::now());
            }
            return {};
        }

        void wait_for_framebuffer(trial::Playback* playback)
        {
            if (playback != nullptr)
                playback->clear_holds(std::chrono::steady_clock::now());
            glfwWaitEventsTimeout(.05);
            if (playback != nullptr)
                playback->report_controls(std::chrono::steady_clock::now());
        }

        std::expected<void, std::string> run(trial::Window& window,
                                             trial::Resources& resources,
                                             TrialSettings settings,
                                             trial::Playback* playback)
        {
            trial::State state{std::move(settings), {}, playback};
            trial::install_controls(window.handle, state);
            auto previous = glfwGetTime();
            while (glfwWindowShouldClose(window.handle) == GLFW_FALSE)
            {
                const auto current = glfwGetTime();
                state.clock.advance(current - previous);
                previous = current;
                glfwPollEvents();
                if (playback != nullptr)
                    playback->report_controls(std::chrono::steady_clock::now());
                if (glfwWindowShouldClose(window.handle) == GLFW_TRUE)
                    break;
                int width{}, height{};
                glfwGetFramebufferSize(window.handle, &width, &height);
                if (width == 0 || height == 0)
                {
                    wait_for_framebuffer(playback);
                    continue;
                }
                if (auto result = draw_frame(window.handle, resources, state,
                                             width, height);
                    !result)
                    return result;
                const auto spare = 1.0 / 60 - (glfwGetTime() - current);
                if (spare > 0)
                    std::this_thread::sleep_for(
                        std::chrono::duration<double>(spare));
            }
            return {};
        }
        std::expected<void, std::string> show(TrialSettings settings,
                                              const PlaybackView* view,
                                              PlaybackObserver observer,
                                              auto initialize_scene)
        {
            if (!valid_trial_settings(settings))
                return std::unexpected{"Invalid MSC viewer settings"};
            trial::Window window;
            if (auto result = trial::initialize(window, settings); !result)
                return result;
            trial::Resources resources;
            try
            {
                if (auto result = initialize_scene(resources, settings);
                    !result)
                    return result;
                std::optional<trial::Playback> playback;
                if (view)
                    playback.emplace(*view, settings.picture_mode,
                                     std::chrono::steady_clock::now(),
                                     std::move(observer));
                return run(window, resources, std::move(settings),
                           playback ? &*playback : nullptr);
            }
            catch (const std::exception& error)
            {
                return std::unexpected{"MSC viewer failed: " +
                                       std::string(error.what())};
            }
            catch (...)
            {
                return std::unexpected{"Unknown MSC viewer failure"};
            }
        }
    } // namespace

    std::expected<void, std::string>
    show_appearance_trial(std::span<const TrialStar> stars,
                          TrialSettings settings)
    {
        return show(
            std::move(settings), nullptr, {},
            [stars](trial::Resources& resources, const TrialSettings& config)
            { return trial::initialize(resources, stars, config); });
    }

    std::expected<void, std::string>
    show_appearance_trial(std::vector<TrialStar> stars, TrialSettings settings,
                          const PlaybackView& view, PlaybackObserver observer)
    {
        return show(
            std::move(settings), &view, std::move(observer),
            [stars = std::move(stars)](trial::Resources& resources,
                                       const TrialSettings& config) mutable
            {
                const auto input = std::move(stars);
                return trial::initialize_playback(resources, input, config);
            });
    }
} // namespace msc::render
