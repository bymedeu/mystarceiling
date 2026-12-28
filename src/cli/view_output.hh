#pragma once

#include <chrono>
#include <cstddef>
#include <functional>
#include <iosfwd>
#include <mystarceiling/core/time/playback_clock.hh>
#include <mystarceiling/render/appearance_trial.hh>
#include <optional>
#include <string>
#include <string_view>

namespace msc::cli
{
    class ViewOutput
    {
    public:
        explicit ViewOutput(std::ostream&,
                            std::function<std::size_t()> terminal_width = {});

        void report(render::PlaybackStatus, const render::PlaybackControl&,
                    core::time::PlaybackTimePoint);
        void finish();

    private:
        void track_control(const render::PlaybackControl&);
        std::string compact_status(std::string_view angles,
                                   std::string_view speed,
                                   std::string_view timestamp,
                                   std::chrono::sys_seconds seconds,
                                   std::size_t budget) const;
        void redraw_status(std::string text, std::string_view angles,
                           std::string_view speed, std::string_view timestamp,
                           std::chrono::sys_seconds seconds);
        void redraw_tiny(std::string_view speed, std::size_t capacity);
        void redraw(std::string text, std::size_t cells, std::size_t capacity);

        std::ostream& output_;
        std::function<std::size_t()> terminal_width_;
        core::time::PlaybackTimePoint next_refresh_{};
        std::optional<std::size_t> last_capacity_;
        std::size_t line_cells_{};
        std::string line_;
        std::string feedback_;
        std::string short_feedback_;
        char latest_key_{};
        std::size_t presses_{};
    };
} // namespace msc::cli
