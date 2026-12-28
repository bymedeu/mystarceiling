#include "appearance_trial_private.hh"

#include "appearance_trial_playback.hh"

#include <GLFW/glfw3.h>

#include <chrono>


namespace msc::render::trial
{
    namespace
    {
        char binding(int key)
        {
            if (key == GLFW_KEY_ESCAPE)
                return 0x1b;
            if (key >= GLFW_KEY_A && key <= GLFW_KEY_Z)
                return static_cast<char>('A' + key - GLFW_KEY_A);
            return key == GLFW_KEY_SPACE ? ' ' : '\0';
        }

        State& controls_state(GLFWwindow* window)
        {
            return *static_cast<State*>(glfwGetWindowUserPointer(window));
        }

        void clear_holds(GLFWwindow* window)
        {
            if (auto* playback = controls_state(window).playback)
                playback->clear_holds(std::chrono::steady_clock::now());
        }

        void focus_event(GLFWwindow* window, int focused)
        {
            if (focused == GLFW_FALSE)
                clear_holds(window);
        }

        void iconify_event(GLFWwindow* window, int iconified)
        {
            if (iconified == GLFW_TRUE)
                clear_holds(window);
        }

        void toggle_picture(GLFWwindow* window, State& state)
        {
            auto& picture = state.settings.picture_mode;
            picture = !picture;
            state.clock.set_picture_mode(picture);
            if (state.playback != nullptr)
            {
                state.playback->set_picture(picture,
                                            std::chrono::steady_clock::now());
                state.playback->record_control(
                    {state.playback->keys().picture, "picture"});
            }
            else
                update_title(window, state);
        }

        void key_event(GLFWwindow* window, int key, int, int action, int)
        {
            const auto pressed = action == GLFW_PRESS;
            if (!pressed && action != GLFW_RELEASE)
                return;
            auto& state = controls_state(window);
            const auto key_binding = binding(key);
            static constexpr PlaybackKeys defaults;
            const auto& keys =
                state.playback ? state.playback->keys() : defaults;
            if (pressed && key_binding == keys.close)
            {
                if (state.playback)
                    state.playback->record_control({keys.close, "close"});
                glfwSetWindowShouldClose(window, GLFW_TRUE);
            }
            else if (pressed && key_binding == keys.picture)
                toggle_picture(window, state);
            else if (state.playback)
                state.playback->key_event(key_binding, pressed,
                                          std::chrono::steady_clock::now());
        }
    } // namespace

    void update_title(GLFWwindow* window, const State& state)
    {
        if (state.playback != nullptr)
        {
            if (state.playback->take_title_change(
                    std::chrono::steady_clock::now()))
                glfwSetWindowTitle(window, state.playback->title().c_str());
            return;
        }
        glfwSetWindowTitle(
            window,
            state.settings.picture_mode
                ? "MSC viewer | picture | Space resume, Esc close"
                : "MSC viewer | animated | Space freeze, Esc close");
    }

    void install_controls(GLFWwindow* window, State& state)
    {
        glfwSetWindowUserPointer(window, &state);
        glfwSetKeyCallback(window, key_event);
        glfwSetWindowFocusCallback(window, focus_event);
        glfwSetWindowIconifyCallback(window, iconify_event);
        state.clock.set_picture_mode(state.settings.picture_mode);
        update_title(window, state);
    }
} // namespace msc::render::trial
