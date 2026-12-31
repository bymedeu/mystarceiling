#pragma once

#include <chrono>
#include <mystarceiling/core/time/julian_date.hh>
#include <mystarceiling/core/time/playback_clock.hh>
#include <optional>
#include <string>
#include <string_view>

namespace msc::cli
{
    using ViewInstant = core::time::PlaybackInstant;
    using ViewClock = ViewInstant (*)();

    ViewInstant system_view_time();

    struct ResolvedViewTime
    {
        core::time::JulianDate approximate_ut1;
        std::string effective_local;
        std::string zone;
        std::string_view zone_source;
        std::string utc;
        bool historical_approximation{};
        ViewInstant instant;
    };

    inline constexpr ViewInstant first_view_instant = std::chrono::sys_days{
        std::chrono::year{-9999} / std::chrono::January / 1};
    inline constexpr ViewInstant last_view_instant =
        std::chrono::sys_days{std::chrono::year{10000} / std::chrono::January /
                              1} -
        std::chrono::milliseconds{1};

    [[nodiscard]] ResolvedViewTime
    resolve_view_time(const std::optional<std::string>& value,
                      const std::optional<std::string>& timezone,
                      const std::optional<std::string>& city_timezone,
                      ViewClock clock = system_view_time);
} // namespace msc::cli
