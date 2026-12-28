#include "view_time.hh"

#include <charconv>
#include <chrono>
#include <format>
#include <mystarceiling/core/time/earth_rotation.hh>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>

namespace
{
    using msc::cli::ResolvedViewTime;
    using msc::cli::ViewInstant;
    using std::chrono::floor;
    using std::chrono::hours;
    using std::chrono::January;
    using std::chrono::local_days;
    using std::chrono::local_time;
    using std::chrono::milliseconds;
    using std::chrono::minutes;
    using std::chrono::seconds;
    using std::chrono::sys_days;
    using std::chrono::time_zone;
    using std::chrono::tzdb;
    using std::chrono::year;
    using std::chrono::year_month_day;

    using CivilTime = local_time<milliseconds>;

    [[noreturn]] void invalid_time(std::string_view reason)
    {
        throw std::runtime_error(std::format("Invalid --time: {}", reason));
    }

    std::string_view trim(std::string_view text)
    {
        constexpr std::string_view whitespace = " \t\n\r\f\v";
        const auto first = text.find_first_not_of(whitespace);
        if (first == std::string_view::npos)
            return {};
        return text.substr(first,
                           text.find_last_not_of(whitespace) - first + 1);
    }

    int unsigned_digits(std::string_view text)
    {
        if (text.empty() || text.front() < '0' || text.front() > '9')
            invalid_time("expected decimal digits");
        int value{};
        const auto* end = text.data() + text.size();
        const auto result = std::from_chars(text.data(), end, value);
        if (result.ec != std::errc{} || result.ptr != end)
            invalid_time("expected decimal digits");
        return value;
    }

    year_month_day parse_date(std::string_view& text)
    {
        const bool negative = text.starts_with('-');
        if (negative || text.starts_with('+'))
            text.remove_prefix(1);
        if (text.size() < 11 || text[4] != '-' || text[7] != '-' ||
            (text[10] != 'T' && text[10] != ' '))
            invalid_time("expected YYYY-MM-DD followed by T or one space");
        const int magnitude = unsigned_digits(text.substr(0, 4));
        const auto date = year{negative ? -magnitude : magnitude} /
            unsigned_digits(text.substr(5, 2)) /
            unsigned_digits(text.substr(8, 2));
        if (!date.ok())
            invalid_time("invalid Gregorian date");
        text.remove_prefix(11);
        return date;
    }

    milliseconds parse_fraction(std::string_view text)
    {
        if (text.size() < 2 || text.size() > 4 || text.front() != '.')
            invalid_time("expected one to three fractional-second digits");
        int value = unsigned_digits(text.substr(1));
        for (auto width = text.size(); width < 4; ++width)
            value *= 10;
        return milliseconds{value};
    }

    minutes parse_hours_minutes(std::string_view text)
    {
        if (text.size() != 5 || text[2] != ':')
            invalid_time("expected HH:MM");
        const int hour = unsigned_digits(text.substr(0, 2));
        const int minute = unsigned_digits(text.substr(3, 2));
        if (hour > 23 || minute > 59)
            invalid_time("hour or minute out of range");
        return hours{hour} + minutes{minute};
    }

    milliseconds parse_time_of_day(std::string_view text)
    {
        const auto first_minutes = parse_hours_minutes(text.substr(0, 5));
        if (text.size() == 5)
            return first_minutes;
        if (text.size() < 8 || text[5] != ':')
            invalid_time("expected seconds as :SS");
        const int second = unsigned_digits(text.substr(6, 2));
        if (second > 59)
            invalid_time("second out of range");
        const auto whole = first_minutes + seconds{second};
        if (text.size() == 8)
            return whole;
        return whole + parse_fraction(text.substr(8));
    }

    std::optional<seconds> parse_offset(std::string_view suffix)
    {
        if (suffix.empty())
            return std::nullopt;
        if (suffix == "Z")
            return seconds::zero();
        if (suffix.front() != '+' && suffix.front() != '-')
            invalid_time("expected Z or an offset as +HH:MM or -HH:MM");
        const auto magnitude = parse_hours_minutes(suffix.substr(1));
        return suffix.front() == '-' ? -magnitude : magnitude;
    }

    struct ParsedTime
    {
        CivilTime local;
        std::optional<seconds> offset;
        bool nonpositive_year{};
    };

    ParsedTime parse_timestamp(std::string_view text)
    {
        const auto date = parse_date(text);
        const auto suffix_start = text.find_first_of("Z+-");
        const auto time_of_day =
            parse_time_of_day(text.substr(0, suffix_start));
        const auto suffix = suffix_start == std::string_view::npos
            ? std::string_view{}
            : text.substr(suffix_start);
        return {local_days{date} + time_of_day, parse_offset(suffix),
                date.year() <= year{0}};
    }

    const tzdb& timezone_database()
    {
        try
        {
            return std::chrono::get_tzdb();
        }
        catch (const std::runtime_error& error)
        {
            throw std::runtime_error(std::format(
                "Local time-zone database unavailable: {}", error.what()));
        }
    }

    const time_zone& explicit_zone(const tzdb& database, std::string_view name)
    {
        try
        {
            return *database.locate_zone(name);
        }
        catch (const std::runtime_error& error)
        {
            throw std::runtime_error(std::format(
                "Invalid --timezone: '{}' ({})", name, error.what()));
        }
    }

    const time_zone& computer_zone(const tzdb& database)
    {
        try
        {
            return *database.current_zone();
        }
        catch (const std::runtime_error& error)
        {
            throw std::runtime_error(
                std::format("Could not determine the computer's time zone: {}",
                            error.what()));
        }
    }

    struct SelectedZone
    {
        SelectedZone(const time_zone& rules, std::string_view source) :
            rules{rules}, source{source}
        {}

        const time_zone& rules;
        std::string_view source;
    };

    SelectedZone select_zone(const std::optional<std::string>& timezone,
                             const std::optional<std::string>& city_timezone)
    {
        const auto& database = timezone_database();
        if (timezone)
            return {explicit_zone(database, *timezone), "explicit timezone"};
        if (city_timezone)
        {
            try
            {
                return {*database.locate_zone(*city_timezone),
                        "observing city"};
            }
            catch (const std::runtime_error&)
            {
                // A place index may have been prepared with a newer zone ID.
                return {computer_zone(database), "computer timezone fallback"};
            }
        }
        return {computer_zone(database), "computer timezone"};
    }

    void validate_utc(ViewInstant utc)
    {
        if (utc < msc::cli::first_view_instant ||
            utc > msc::cli::last_view_instant)
            invalid_time("normalized UTC year must be in -9999..9999");
    }

    std::string format_civil(ViewInstant time, char separator)
    {
        const auto whole = floor<seconds>(time);
        const auto millis = time - whole;
        auto text = std::format("{:%F}{}{:%T}", whole, separator, whole);
        if (millis != milliseconds::zero())
            text += std::format(".{:03}", millis.count());
        return text;
    }

    std::string format_offset(seconds offset)
    {
        if (offset == seconds::zero())
            return "Z";
        const char sign = offset < seconds::zero() ? '-' : '+';
        const std::chrono::hh_mm_ss parts{offset};
        const auto hour = parts.hours().count();
        const auto minute = parts.minutes().count();
        const auto second = parts.seconds().count();
        if (second == 0)
            return std::format("{}{:02}:{:02}", sign, hour, minute);
        return std::format("{}{:02}:{:02}:{:02}", sign, hour, minute, second);
    }

    ResolvedViewTime make_result(ViewInstant utc, seconds offset,
                                 std::string_view zone,
                                 std::string_view zone_source)
    {
        constexpr sys_days first_utc_era = year{1972} / January / 1;
        auto local = format_civil(utc + offset, ' ');
        if (offset != seconds::zero())
            local += ' ' + format_offset(offset);
        return {msc::core::time::approximate_ut1(utc),
                std::move(local),
                std::string{zone},
                zone_source,
                format_civil(utc, 'T') + 'Z',
                utc < first_utc_era,
                utc};
    }

    ResolvedViewTime fixed_result(CivilTime local, seconds offset,
                                  std::string_view source)
    {
        const ViewInstant utc{local.time_since_epoch() - offset};
        validate_utc(utc);
        const auto zone =
            offset == seconds::zero() ? "UTC" : format_offset(offset);
        return make_result(utc, offset, zone, source);
    }

    ResolvedViewTime zoned_result(ViewInstant utc, const SelectedZone& zone)
    {
        validate_utc(utc);
        return make_result(utc, zone.rules.get_info(utc).offset,
                           zone.rules.name(), zone.source);
    }

    ViewInstant resolve_local(CivilTime local, const time_zone& zone)
    {
        const auto info = zone.get_info(local);
        // The pre-transition offset picks the earlier instant in a fold. In
        // a gap it advances the effective local time by the change in offset.
        return ViewInstant{local.time_since_epoch() - info.first.offset};
    }
} // namespace

namespace msc::cli
{
    ViewInstant system_view_time()
    {
        return floor<milliseconds>(std::chrono::system_clock::now());
    }

    ResolvedViewTime
    resolve_view_time(const std::optional<std::string>& value,
                      const std::optional<std::string>& timezone,
                      const std::optional<std::string>& city_timezone,
                      ViewClock clock)
    {
        const auto text = value ? trim(*value) : std::string_view{"now"};
        if (text == "now")
        {
            const auto utc = clock();
            return zoned_result(utc, select_zone(timezone, city_timezone));
        }
        const auto parsed = parse_timestamp(text);
        if (parsed.offset)
            return fixed_result(parsed.local, *parsed.offset,
                                "explicit offset");
        if (parsed.nonpositive_year && !timezone)
            return fixed_result(parsed.local, seconds::zero(),
                                "proleptic calendar");
        const auto zone = select_zone(timezone, city_timezone);
        return zoned_result(resolve_local(parsed.local, zone.rules), zone);
    }
} // namespace msc::cli
