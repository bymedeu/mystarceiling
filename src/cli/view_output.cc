#include "view_output.hh"

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <format>
#include <functional>
#include <mystarceiling/core/time/playback_clock.hh>
#include <mystarceiling/render/appearance_trial.hh>
#include <ostream>
#include <string>
#include <string_view>
#include <utility>

namespace msc::cli
{
    ViewOutput::ViewOutput(std::ostream& output,
                           std::function<std::size_t()> terminal_width) :
        output_{output}, terminal_width_{std::move(terminal_width)}
    {}

    void ViewOutput::report(render::PlaybackStatus status,
                            const render::PlaybackControl& control,
                            core::time::PlaybackTimePoint now)
    {
        if (control.key == 0 &&
            (!terminal_width_ || (last_capacity_ && now < next_refresh_)))
            return;

        if (control.key != 0)
            track_control(control);

        const auto speed = core::time::format_playback_speed(status.speed);
        const auto timestamp = std::format("{:%F %T} UTC", status.displayed);
        const auto angles =
            std::format("az {:.2f}° el {:.2f}° FOV {:.2f}°", status.azimuth,
                        status.elevation, status.fov);
        auto text = std::format("{} | {}{} | speed: {} {} | {}{}", timestamp,
                                status.picture ? "picture | " : "",
                                status.paused ? "paused" : "running", speed,
                                status.reverse ? "reverse" : "forward", angles,
                                feedback_);

        if (!terminal_width_)
        {
            output_ << text << '\n' << std::flush;
            return;
        }

        next_refresh_ = now + std::chrono::milliseconds{250};
        redraw_status(
            std::move(text), angles, speed, timestamp,
            std::chrono::floor<std::chrono::seconds>(status.displayed));
    }

    void ViewOutput::redraw_status(std::string text, std::string_view angles,
                                   std::string_view speed,
                                   std::string_view timestamp,
                                   std::chrono::sys_seconds seconds)
    {
        const auto width = terminal_width_();
        const auto capacity = width > 0 ? width - 1 : 0;
        // The three degree signs take two UTF-8 bytes and one cell each.
        const auto cells = text.size() - 3;
        if (cells <= capacity)
            return redraw(std::move(text), cells, capacity);

        const auto budget = capacity + 3;
        if (angles.size() > budget)
            return redraw_tiny(speed, capacity);

        auto compact =
            compact_status(angles, speed, timestamp, seconds, budget);
        const auto compact_cells = compact.size() - 3;
        redraw(std::move(compact), compact_cells, capacity);
    }

    std::string ViewOutput::compact_status(std::string_view angles,
                                           std::string_view speed,
                                           std::string_view timestamp,
                                           std::chrono::sys_seconds seconds,
                                           std::size_t budget) const
    {
        std::string text{angles};
        if (speed.size() + 3 + text.size() <= budget)
            text = std::format("{} | {}", speed, text);

        const auto utc = std::format("{:%T} UTC", seconds);
        const auto show_utc = utc.size() + 3 + text.size() <= budget;
        const auto feedback_budget =
            budget - text.size() - (show_utc ? utc.size() + 3 : 0);
        if (feedback_.size() <= feedback_budget)
            text += feedback_;
        else if (short_feedback_.size() <= feedback_budget)
            text += short_feedback_;

        if (timestamp.size() + 3 + text.size() <= budget)
            return std::format("{} | {}", timestamp, text);
        if (show_utc)
            return std::format("{} | {}", utc, text);
        return text;
    }

    void ViewOutput::redraw_tiny(std::string_view speed, std::size_t capacity)
    {
        auto text = std::format("speed: {}", speed);
        if (!feedback_.empty() && feedback_.size() - 3 <= capacity)
            text = feedback_.substr(3);
        else
            text.resize(std::min(text.size(), capacity));
        const auto cells = text.size();
        redraw(std::move(text), cells, capacity);
    }

    void ViewOutput::track_control(const render::PlaybackControl& control)
    {
        presses_ = latest_key_ == control.key ? presses_ + 1 : 1;
        latest_key_ = control.key;
        const auto key = control.key == ' ' ? "Space"
            : control.key == 0x1b           ? "Escape"
                                            : std::string(1, control.key);
        feedback_ = std::format(" | {} {}", key, control.action);
        short_feedback_ = std::format(" | {}", key);
        if (terminal_width_ && presses_ > 1)
        {
            const auto count = std::format(" (x{})", presses_);
            feedback_ += count;
            short_feedback_ += count;
        }
    }

    void ViewOutput::redraw(std::string text, std::size_t cells,
                            std::size_t capacity)
    {
        if (last_capacity_ == capacity && text == line_)
            return;
        if (last_capacity_)
            output_ << '\r';
        output_ << text;
        // A resize can leave stale cells past the new safe writing width.
        if (last_capacity_ && last_capacity_ != capacity)
            output_ << "\x1b[K";
        else if (cells < line_cells_)
            output_ << std::string(line_cells_ - cells, ' ');
        output_.flush();
        line_ = std::move(text);
        line_cells_ = cells;
        last_capacity_ = capacity;
    }

    void ViewOutput::finish()
    {
        if (!last_capacity_)
            return;
        output_ << '\n' << std::flush;
        line_.clear();
        line_cells_ = 0;
        last_capacity_.reset();
    }
} // namespace msc::cli
