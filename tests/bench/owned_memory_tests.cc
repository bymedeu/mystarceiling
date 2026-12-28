#include "bench/owned.hh"
#include "bench/owned_memory_private.hh"

#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

#include <cstdint>
#include <filesystem>
#include <limits>
#include <stdexcept>
#include <string>
#include <string_view>

namespace
{
    using msc::bench::OwnedMemory;
    using msc::bench::owned_detail::parse_proc_kib;
    using msc::bench::owned_detail::ResidentSampler;
    using msc::bench::owned_detail::sample_limit;
} // namespace

TEST(OwnedMemoryProc, ParsesExactFieldAndConvertsBinaryKilobytes)
{
    const auto value = parse_proc_kib(
        "VmRSSExtra: 900 kB\nVmRSS:\t123 kB\nVmHWM: 999 kB\n", "VmRSS");
    ASSERT_TRUE(value.bytes);
    EXPECT_EQ(*value.bytes, 123U * 1024U);
    EXPECT_TRUE(value.reason.empty());
    const auto zero = parse_proc_kib("Rss: 0 kB\n", "Rss");
    ASSERT_TRUE(zero.bytes);
    EXPECT_EQ(*zero.bytes, 0U);
}

TEST(OwnedMemoryProc, RejectsInvalidUnitsIntegersAndDuplicateFields)
{
    constexpr std::string_view invalid[]{"Rss: -1 kB\n",
                                         "Rss: 1 MB\n",
                                         "Rss: 1\n",
                                         "Rss: kB\n",
                                         "Rss: 1kB\n",
                                         "Rss: 1.5 kB\n",
                                         "Rss: 1 kB junk\n",
                                         "Rss: 1 kB\nRss: 2 kB\n",
                                         "Rss: 18446744073709551616 kB\n",
                                         "Rss: 18014398509481984 kB\n"};
    for (const auto text : invalid)
    {
        const auto result = parse_proc_kib(text, "Rss");
        EXPECT_FALSE(result.bytes) << text;
        EXPECT_FALSE(result.reason.empty()) << text;
    }
}

TEST(OwnedMemoryProc, RejectsMissingTruncatedAndOversizedData)
{
    EXPECT_FALSE(parse_proc_kib("", "Rss").bytes);
    EXPECT_FALSE(parse_proc_kib("Rss: 123 kB", "Rss").bytes);
    EXPECT_FALSE(parse_proc_kib("VmRSS: 123 kB\n", "Rss").bytes);
    EXPECT_FALSE(parse_proc_kib(std::string(65537, '\n'), "Rss").bytes);
    const auto largest = std::numeric_limits<std::uint64_t>::max() / 1024;
    const auto result =
        parse_proc_kib("Rss: " + std::to_string(largest) + " kB\n", "Rss");
    ASSERT_TRUE(result.bytes);
    EXPECT_EQ(*result.bytes, largest * 1024);
}

TEST(OwnedMemoryProc, FailedResetCannotSubstituteUnscopedHighWater)
{
    const auto failure = msc::bench::owned_detail::reset_peak(
        "/proc/self/msc-no-such-clear-refs");
    ASSERT_FALSE(failure.empty());
    const auto peak =
        msc::bench::owned_detail::scoped_peak(failure, "/proc/self/status");
    EXPECT_FALSE(peak.bytes);
    EXPECT_EQ(peak.reason, failure);
    const auto record = msc::bench::owned_detail::resident_json(peak, "test");
    EXPECT_FALSE(record.at("available").get<bool>());
    EXPECT_TRUE(record.at("bytes").is_null());
}

TEST(OwnedMemoryProc, MissingOperatingSystemProbeKeepsFailureReason)
{
    const auto result = msc::bench::owned_detail::read_resident(
        "/proc/self/msc-no-such-status", "VmRSS");
    EXPECT_FALSE(result.bytes);
    EXPECT_NE(result.reason.find("msc-no-such-status"), std::string::npos);
}

TEST(OwnedMemoryEpoch, DisabledCollectorNeverEstablishesAnObservationEpoch)
{
    OwnedMemory memory{false};
    memory.checkpoint(std::string(100, 'x'));
    const auto first = memory.finish();
    memory.checkpoint("");
    EXPECT_EQ(memory.finish(), first);
    EXPECT_FALSE(first.at("enabled").get<bool>());
    EXPECT_TRUE(first.at("checkpoints").empty());
    EXPECT_FALSE(first.contains("epoch_start_ns"));
    EXPECT_FALSE(first.contains("scoped_peak"));
    EXPECT_FALSE(first.contains("baseline"));
}

TEST(OwnedMemoryEpoch, FinishIsIdempotentAndClosesCheckpoints)
{
    OwnedMemory memory{true};
    memory.checkpoint("loaded");
    const auto first = memory.finish();
    EXPECT_EQ(memory.finish(), first);
    EXPECT_THROW(memory.checkpoint("late"), std::logic_error);
    EXPECT_LE(first.at("epoch_start_ns").get<std::uint64_t>(),
              first.at("epoch_end_ns").get<std::uint64_t>());
    EXPECT_EQ(first.at("checkpoints").size(), 2U);
    EXPECT_EQ(first.at("baseline").at("name"), "baseline");
}

TEST(OwnedMemorySampler, FiltersBothProbeEndpointsBeforeComputingPeak)
{
    ResidentSampler sampler;
    sampler.opportunities = 5;
    sampler.samples = {{1, 2, {999999, {}}},
                       {10, 12, {100, {}}},
                       {20, 21, {{}, "proc denied"}},
                       {30, 32, {200, {}}},
                       {39, 41, {888888, {}}}};
    const auto value = sampler.finish(10, 40);
    EXPECT_EQ(value.at("count"), 3U);
    EXPECT_EQ(value.at("maximum_bytes"), 200U);
    EXPECT_EQ(value.at("largest_gap_ns"), 10U);
    EXPECT_EQ(value.at("samples").at(1).at("reason"), "proc denied");
    EXPECT_FALSE(value.at("truncated").get<bool>());
}

TEST(OwnedMemorySampler, BoundedStorageReportsDroppedOpportunities)
{
    ResidentSampler sampler;
    sampler.samples.resize(sample_limit, {10, 11, {123, {}}});
    sampler.opportunities = sample_limit + 3;
    const auto value = sampler.finish(1, 20);
    EXPECT_EQ(value.at("raw_count"), sample_limit);
    EXPECT_EQ(value.at("dropped"), 3U);
    EXPECT_TRUE(value.at("truncated").get<bool>());
    EXPECT_EQ(value.at("maximum_bytes"), 123U);
    // At the cap observe only records a dropped opportunity, without reading
    // proc.
    sampler.observe(-1);
    EXPECT_EQ(sampler.samples.size(), sample_limit);
    EXPECT_EQ(sampler.opportunities, sample_limit + 4);
}

TEST(OwnedMemorySampler, MissingSamplesHaveNoZeroFallback)
{
    const ResidentSampler sampler;
    const auto value = sampler.finish(1, 20);
    EXPECT_FALSE(value.at("available").get<bool>());
    EXPECT_TRUE(value.at("maximum_bytes").is_null());
    EXPECT_FALSE(value.at("reason").get<std::string>().empty());
}
