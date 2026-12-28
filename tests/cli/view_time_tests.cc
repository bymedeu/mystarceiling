#include "cli/view_time.hh"

#include <chrono>
#include <gtest/gtest.h>
#include <initializer_list>
#include <mystarceiling/core/time/julian_date.hh>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>

namespace
{
    using msc::cli::resolve_view_time;
    using msc::cli::ResolvedViewTime;
    using msc::cli::ViewInstant;
    using msc::core::time::JulianDate;

    ViewInstant unexpected_clock()
    {
        throw std::logic_error(
            "The clock was called for an explicit timestamp");
    }

    ViewInstant fixed_clock()
    {
        return ViewInstant{std::chrono::sys_days{std::chrono::year{2024} /
                                                 std::chrono::July / 1}} +
            std::chrono::hours{12} + std::chrono::milliseconds{123};
    }

    ResolvedViewTime resolve(std::string_view input,
                             const std::optional<std::string>& zone = {},
                             const std::optional<std::string>& city = {})
    {
        return resolve_view_time(std::string{input}, zone, city,
                                 unexpected_clock);
    }

    void expect_error(std::string_view input, std::string_view prefix,
                      const std::optional<std::string>& zone = {})
    {
        try
        {
            (void)resolve(input, zone);
            ADD_FAILURE() << "Accepted " << input;
        }
        catch (const std::runtime_error& error)
        {
            EXPECT_TRUE(std::string_view{error.what()}.starts_with(prefix))
                << error.what();
        }
    }

    double sum(JulianDate date)
    {
        return date.part1() + date.part2();
    }
} // namespace

TEST(ViewTimeTest, ConvertsKnownJulianDates)
{
    EXPECT_DOUBLE_EQ(sum(resolve("1970-01-01T00:00Z").approximate_ut1),
                     2440587.5);
    EXPECT_DOUBLE_EQ(sum(resolve("2000-01-01T12:00Z").approximate_ut1),
                     2451545.0);
    EXPECT_DOUBLE_EQ(sum(resolve("2016-01-01T00:00Z").approximate_ut1),
                     2457388.5);
}

TEST(ViewTimeTest, PreservesMillisecondPrecisionInSeparateJulianDatePart)
{
    constexpr double milliseconds_per_day = 86400000.0;
    const auto at_epoch = resolve("1970-01-01T00:00:00.001Z").approximate_ut1;
    EXPECT_DOUBLE_EQ(at_epoch.part1(), 2440587.5);
    EXPECT_DOUBLE_EQ(at_epoch.part2(), 1.0 / milliseconds_per_day);
    const auto before_epoch =
        resolve("1969-12-31T23:59:59.999Z").approximate_ut1;
    EXPECT_DOUBLE_EQ(before_epoch.part1(), 2440586.5);
    EXPECT_DOUBLE_EQ(before_epoch.part2(), 86399999.0 / milliseconds_per_day);
}

TEST(ViewTimeTest, TimestampSuffixBypassesNamedZonesAndClock)
{
    const auto result = resolve(" \t+2024-01-01 01:02:03.4+02:30\r\n",
                                "Invalid/Zone", "Another/Invalid");
    EXPECT_EQ(result.effective_local, "2024-01-01 01:02:03.400 +02:30");
    EXPECT_EQ(result.zone, "+02:30");
    EXPECT_EQ(result.utc, "2023-12-31T22:32:03.400Z");
    EXPECT_FALSE(result.historical_approximation);
    EXPECT_EQ(resolve("2024-01-01T00:00Z", "Invalid/Zone").utc,
              "2024-01-01T00:00:00Z");
}

TEST(ViewTimeTest, NamedOverrideWinsOverCityAndCityIsUsedWhenAbsent)
{
    EXPECT_EQ(resolve("2024-07-01T12:00", "Europe/Paris", "Invalid/Zone").utc,
              "2024-07-01T10:00:00Z");
    EXPECT_EQ(resolve("2024-07-01T12:00", {}, "Europe/Paris").utc,
              "2024-07-01T10:00:00Z");
    expect_error("2024-07-01T12:00", "Invalid --timezone", "Invalid/Zone");
}

TEST(ViewTimeTest, AdvancesParisGapByTheOffsetChange)
{
    const auto result = resolve("2024-03-31T02:30:45.12", "Europe/Paris");
    EXPECT_EQ(result.effective_local, "2024-03-31 03:30:45.120 +02:00");
    EXPECT_EQ(result.zone, "Europe/Paris");
    EXPECT_EQ(result.utc, "2024-03-31T01:30:45.120Z");
}

TEST(ViewTimeTest, ChoosesTheEarlierParisFoldInstant)
{
    const auto result = resolve("2024-10-27T02:30", "Europe/Paris");
    EXPECT_EQ(result.effective_local, "2024-10-27 02:30:00 +02:00");
    EXPECT_EQ(result.utc, "2024-10-27T00:30:00Z");
}

TEST(ViewTimeTest, UsesProlepticZeroOffsetForNonpositiveYearsWithoutOverride)
{
    const auto year_zero = resolve("0000-01-01T00:00", {}, "Invalid/Zone");
    EXPECT_EQ(year_zero.zone, "UTC");
    EXPECT_EQ(year_zero.utc, "0000-01-01T00:00:00Z");
    EXPECT_DOUBLE_EQ(sum(year_zero.approximate_ut1), 1721059.5);
    EXPECT_TRUE(year_zero.historical_approximation);
    EXPECT_EQ(resolve("-0001-12-31T23:45-00:15").utc, "0000-01-01T00:00:00Z");
    EXPECT_EQ(resolve("0000-02-29T00:00").utc, "0000-02-29T00:00:00Z");
}

TEST(ViewTimeTest, AllowsAnExplicitNamedRuleForNonpositiveYears)
{
    const auto result =
        resolve("0000-01-01T00:00", "Etc/GMT-2", "Invalid/Zone");
    EXPECT_EQ(result.zone, "Etc/GMT-2");
    EXPECT_EQ(result.effective_local, "0000-01-01 00:00:00 +02:00");
    EXPECT_EQ(result.utc, "-0001-12-31T22:00:00Z");
    EXPECT_TRUE(result.historical_approximation);
}

TEST(ViewTimeTest, HistoricalFlagUsesTheNormalizedUtcInstant)
{
    EXPECT_TRUE(resolve("1972-01-01T00:00:00+00:01").historical_approximation);
    EXPECT_FALSE(resolve("1971-12-31T23:59:00-00:01").historical_approximation);
}

TEST(ViewTimeTest, NormalizesAndChecksTheSupportedUtcBoundaries)
{
    EXPECT_EQ(resolve("-9999-01-01T23:59+23:59").utc, "-9999-01-01T00:00:00Z");
    EXPECT_EQ(resolve("9999-12-31T00:00:59.999-23:59").utc,
              "9999-12-31T23:59:59.999Z");
    expect_error("-9999-01-01T00:00+00:01", "Invalid --time");
    expect_error("9999-12-31T23:59-00:01", "Invalid --time");
}

TEST(ViewTimeTest, RejectsInvalidCivilTimestampsAndOffsets)
{
    for (const std::string_view input : {
             "",
             "2024-01-01",
             "12:00Z",
             "10000-01-01T00:00Z",
             "-10000-01-01T00:00Z",
             "2024-1-01T00:00Z",
             "2024-00-01T00:00Z",
             "2024-01-00T00:00Z",
             "1900-02-29T00:00Z",
             "2024-04-31T00:00Z",
             "2024-01-01  00:00Z",
             "2024-01-01\t00:00Z",
             "2024-01-01T0:00Z",
             "2024-01-01T24:00Z",
             "2024-01-01T00:60Z",
             "2024-01-01T00:00:60Z",
             "2024-01-01T00:00.5Z",
             "2024-01-01T00:00:00.Z",
             "2024-01-01T00:00:00.0000Z",
             "2024-01-01T00:00+24:00",
             "2024-01-01T00:00-00:60",
             "2024-01-01T00:00+0100",
             "2024-01-01T00:00Z+00:00",
             "2024-01-01T00:00z",
         })
    {
        SCOPED_TRACE(input);
        expect_error(input, "Invalid --time");
    }
}

TEST(ViewTimeTest, UsesTheInjectedClockForAbsentAndNow)
{
    const auto absent =
        resolve_view_time({}, "Europe/Paris", "Invalid/Zone", fixed_clock);
    const auto now =
        resolve_view_time(" now ", {}, "Europe/Paris", fixed_clock);
    EXPECT_EQ(absent.utc, "2024-07-01T12:00:00.123Z");
    EXPECT_EQ(absent.effective_local, "2024-07-01 14:00:00.123 +02:00");
    EXPECT_EQ(absent.zone, "Europe/Paris");
    EXPECT_EQ(now.utc, absent.utc);
    EXPECT_EQ(now.effective_local, absent.effective_local);
    EXPECT_EQ(now.zone, absent.zone);
}

TEST(ViewTimeTest, FallsBackToTheComputerZone)
{
    const std::string computer_zone{std::chrono::current_zone()->name()};
    const auto now = resolve_view_time({}, {}, {}, fixed_clock);
    const auto named_now =
        resolve_view_time({}, computer_zone, {}, fixed_clock);
    EXPECT_EQ(now.zone, computer_zone);
    EXPECT_EQ(now.effective_local, named_now.effective_local);
    EXPECT_EQ(now.zone_source, "computer timezone");
    const auto unavailable_city =
        resolve_view_time({}, {}, "Invalid/Zone", fixed_clock);
    EXPECT_EQ(unavailable_city.zone, computer_zone);
    EXPECT_EQ(unavailable_city.zone_source, "computer timezone fallback");
    EXPECT_EQ(resolve("2024-07-01T12:00").utc,
              resolve("2024-07-01T12:00", computer_zone).utc);
}
