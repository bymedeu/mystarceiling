#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <format>
#include <limits>
#include <mystarceiling/core/time/playback_clock.hh>
#include <ratio>
#include <stdexcept>
#include <string>

namespace msc::core::time
{
    namespace
    {
        constexpr auto max_speed = std::numeric_limits<std::uint32_t>::max();
        using TicksPerMillisecond =
            std::ratio_divide<std::milli, PlaybackTimePoint::duration::period>;
        constexpr std::int64_t fraction_per_ms = TicksPerMillisecond::num * 100;
        static_assert(TicksPerMillisecond::den == 1);
        static_assert(fraction_per_ms <=
                      std::numeric_limits<std::uint64_t>::max() / max_speed);

        constexpr long double grace = 0.150L;

        long double seconds_after(PlaybackTimePoint start,
                                  PlaybackTimePoint end)
        {
            return std::chrono::duration<long double>(
                       PlaybackTimePoint::duration{1})
                       .count() *
                (static_cast<long double>(end.time_since_epoch().count()) -
                 static_cast<long double>(start.time_since_epoch().count()));
        }

        template <class TimePoint>
        std::uint64_t epoch_count(TimePoint point)
        {
            // Unsigned subtraction can represent the entire signed clock span.
            return static_cast<std::uint64_t>(point.time_since_epoch().count());
        }
    } // namespace

    std::string format_playback_speed(double percentage)
    {
        // Four multiplier decimals retain hundredths of a percent.
        auto text = std::format("x{:.4f}", percentage / 100);
        if (text.contains('.'))
        {
            text.erase(text.find_last_not_of('0') + 1);
            if (text.back() == '.')
                text.pop_back();
        }
        return text;
    }

    PlaybackClock::PlaybackClock(PlaybackInstant initial, PlaybackInstant first,
                                 PlaybackInstant last, PlaybackTimePoint now,
                                 PlaybackSettings settings) :
        first_{first}, last_{last}, instant_{initial}, anchor_{now},
        rate_{static_cast<long double>(
            std::max(settings.speed, std::uint32_t{1}))},
        manual_paused_{settings.paused}
    {
        if (first_ > last_)
            throw std::invalid_argument{"Playback bounds must be ordered"};

        instant_ = std::clamp(instant_, first_, last_);
        if (at_limit())
            hold_at(last_);
    }

    PlaybackInstant PlaybackClock::sample(PlaybackTimePoint now)
    {
        if (now < anchor_)
            return instant_;

        const auto elapsed_ticks = epoch_count(now) - epoch_count(anchor_);
        if (!paused())
        {
            if (hold_ == RateHold::None && rate_ == speed())
                advance(elapsed_ticks);
            else
                advance_precise(integrated_rate(now) * 10);
        }
        anchor_ = now;
        return instant_;
    }

    void PlaybackClock::advance(std::uint64_t elapsed_ticks)
    {
        const auto integer_rate = speed();
        const auto limit = reverse_ ? first_ : last_;
        const auto count = epoch_count(instant_);
        const auto distance =
            reverse_ ? count - epoch_count(limit) : epoch_count(limit) - count;

        // Scale the quotient and remainder separately to avoid overflowing
        // even when a sample spans the full range of the steady clock.
        const auto groups = elapsed_ticks / fraction_per_ms;
        if (groups > distance / integer_rate)
        {
            hold_at(limit);
            return;
        }
        const auto whole = groups * integer_rate;
        const auto partial = (elapsed_ticks % fraction_per_ms) * integer_rate;
        const auto remainder =
            static_cast<std::int64_t>(partial % fraction_per_ms);
        const auto fraction = fraction_ + (reverse_ ? -remainder : remainder);
        const auto fine = partial / fraction_per_ms +
            (fraction < 0 || fraction >= fraction_per_ms);
        if (fine > distance - whole)
        {
            hold_at(limit);
            return;
        }

        const auto step = whole + fine;
        const auto next = reverse_ ? count - step : count + step;
        using MillisecondCount = std::chrono::milliseconds::rep;
        instant_ = PlaybackInstant{
            std::chrono::milliseconds{static_cast<MillisecondCount>(next)}};
        fraction_ = (fraction + fraction_per_ms) % fraction_per_ms;
        if (at_limit())
            hold_at(limit);
    }

    void PlaybackClock::advance_precise(long double milliseconds)
    {
        const auto limit = reverse_ ? first_ : last_;
        const auto count = epoch_count(instant_);
        const auto distance =
            reverse_ ? count - epoch_count(limit) : epoch_count(limit) - count;
        const auto offset =
            static_cast<long double>(fraction_) / fraction_per_ms;
        const auto signed_fraction = reverse_ ? -offset : offset;
        if (milliseconds >=
            static_cast<long double>(distance) - signed_fraction)
        {
            hold_at(limit);
            return;
        }

        const auto exact = offset + (reverse_ ? -milliseconds : milliseconds);
        const auto whole = std::floor(exact);
        const auto step = static_cast<std::uint64_t>(std::abs(whole));
        const auto next = reverse_ ? count - step : count + step;
        instant_ = PlaybackInstant{std::chrono::milliseconds{
            static_cast<std::chrono::milliseconds::rep>(next)}};
        fraction_ = static_cast<std::int64_t>(
            std::llround((exact - whole) * fraction_per_ms));
        if (fraction_ == fraction_per_ms)
        {
            fraction_ = 0;
            instant_ += std::chrono::milliseconds{1};
        }
        if (at_limit())
            hold_at(limit);
    }

    long double PlaybackClock::rate_at(PlaybackTimePoint now) const
    {
        if (hold_ == RateHold::None)
            return rate_;
        const auto t = std::max(0.0L, seconds_after(ramp_start_, now) - grace);
        const auto factor = 1 + t * t;
        return hold_ == RateHold::Faster
            ? std::min<long double>(max_speed, rate_ * factor)
            : std::max(1.0L, rate_ / factor);
    }

    long double PlaybackClock::integrated_rate(PlaybackTimePoint now) const
    {
        if (hold_ == RateHold::None)
            return rate_ * seconds_after(anchor_, now);

        // Integrate the bounded quadratic (or its reciprocal) against wall
        // time. The interval boundaries are independent of frame cadence.
        const auto a = seconds_after(ramp_start_, anchor_) - grace;
        const auto b = seconds_after(ramp_start_, now) - grace;
        const auto speeding_up = hold_ == RateHold::Faster;
        const auto cap =
            speeding_up ? static_cast<long double>(max_speed) : 1.0L;
        const auto bound =
            std::sqrt((speeding_up ? cap / rate_ : rate_ / cap) - 1);
        const auto start = std::clamp(a, 0.0L, bound);
        const auto end = std::clamp(b, 0.0L, bound);
        const auto active = speeding_up
            ? (end - start) *
                (1 + (end * end + end * start + start * start) / 3)
            : std::atan2(end - start, 1 + end * start);
        const auto before = std::min(b, 0.0L) - std::min(a, 0.0L);
        const auto after = std::max(b, bound) - std::max(a, bound);
        return (before + active) * rate_ + after * cap;
    }

    bool PlaybackClock::at_limit() const
    {
        if (reverse_)
            return instant_ == first_ && fraction_ == 0;
        return instant_ == last_;
    }

    void PlaybackClock::hold_at(PlaybackInstant limit)
    {
        instant_ = limit;
        manual_paused_ = true;
        fraction_ = 0;
    }

    bool PlaybackClock::paused() const
    {
        return manual_paused_ || picture_mode_;
    }

    std::uint32_t PlaybackClock::speed() const
    {
        return static_cast<std::uint32_t>(rate_at(anchor_));
    }

    bool PlaybackClock::reverse() const
    {
        return reverse_;
    }

    void PlaybackClock::toggle_pause(PlaybackTimePoint now)
    {
        sample(now);
        manual_paused_ = !manual_paused_ || at_limit();
    }

    double PlaybackClock::rate() const
    {
        return static_cast<double>(rate_at(anchor_));
    }

    void PlaybackClock::tap_rate(RateHold direction, PlaybackTimePoint now)
    {
        hold_rate(RateHold::None, now);
        if (direction == RateHold::Faster)
            rate_ = std::min<long double>(max_speed, rate_ * 1.05L);
        else if (direction == RateHold::Slower)
            rate_ = std::max(1.0L, rate_ / 1.05L);
    }

    void PlaybackClock::hold_rate(RateHold direction, PlaybackTimePoint now)
    {
        sample(now);
        rate_ = rate_at(anchor_);
        ramp_start_ = anchor_;
        hold_ = direction;
    }

    void PlaybackClock::slower(PlaybackTimePoint now)
    {
        hold_rate(RateHold::None, now);
        rate_ = std::max(speed() / 2, std::uint32_t{1});
    }

    void PlaybackClock::faster(PlaybackTimePoint now)
    {
        hold_rate(RateHold::None, now);
        const auto current = speed();
        rate_ = current + std::min(current, max_speed - current);
    }

    void PlaybackClock::toggle_reverse(PlaybackTimePoint now)
    {
        sample(now);
        reverse_ = !reverse_;
    }

    void PlaybackClock::set_picture_mode(bool enabled, PlaybackTimePoint now)
    {
        sample(now);
        picture_mode_ = enabled;
    }
} // namespace msc::core::time
