#pragma once

#include <chrono>
#include <cstdint>
#include <string>

namespace msc::core::time
{
    using PlaybackInstant = std::chrono::sys_time<std::chrono::milliseconds>;
    using PlaybackTimePoint = std::chrono::steady_clock::time_point;

    [[nodiscard]] std::string format_playback_speed(double percentage);

    struct PlaybackSettings
    {
        bool paused{true};
        std::uint32_t speed{100};
    };

    enum class RateHold
    {
        None,
        Slower,
        Faster
    };

    class PlaybackClock
    {
    public:
        // Bounds are inclusive and ordered. Clamp the initial instant and
        // normalize a zero speed to the minimum of one percent.
        PlaybackClock(PlaybackInstant initial, PlaybackInstant first,
                      PlaybackInstant last, PlaybackTimePoint now,
                      PlaybackSettings settings = {});

        // Call with successive steady-clock readings. Return the whole
        // millisecond at or before the exact astronomical instant.
        PlaybackInstant sample(PlaybackTimePoint now);
        [[nodiscard]] bool paused() const;
        [[nodiscard]] std::uint32_t speed() const;
        [[nodiscard]] bool reverse() const;

        void toggle_pause(PlaybackTimePoint now);
        // A physical press changes the rate by a factor of 1.05. A held
        // direction changes it continuously after the tap grace period.
        [[nodiscard]] double rate() const;
        void tap_rate(RateHold, PlaybackTimePoint);
        void hold_rate(RateHold, PlaybackTimePoint);

        void slower(PlaybackTimePoint now);
        void faster(PlaybackTimePoint now);
        void toggle_reverse(PlaybackTimePoint now);
        void set_picture_mode(bool enabled, PlaybackTimePoint now);

    private:
        void advance(std::uint64_t elapsed_ticks);
        void advance_precise(long double milliseconds);
        [[nodiscard]] long double rate_at(PlaybackTimePoint) const;
        [[nodiscard]] long double integrated_rate(PlaybackTimePoint) const;
        [[nodiscard]] bool at_limit() const;
        void hold_at(PlaybackInstant limit);

        PlaybackInstant first_;
        PlaybackInstant last_;
        PlaybackInstant instant_;
        PlaybackTimePoint anchor_;
        // Nonnegative sub-millisecond fraction, in hundredths of a steady tick.
        std::int64_t fraction_{0};
        long double rate_;
        PlaybackTimePoint ramp_start_{};
        RateHold hold_{RateHold::None};
        bool manual_paused_;
        bool reverse_{false};
        bool picture_mode_{false};
    };
} // namespace msc::core::time
