#include "bench/options.hh"
#include "bench/runtime.hh"
#include "bench/workload.hh"

#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <fstream>
#include <gtest/gtest.h>
#include <optional>
#include <stdexcept>
#include <stdlib.h>
#include <string>
#include <utility>
#include <vector>

namespace
{
    const std::string defaults = R"([benchmarks]
formats=['json']
json_output='stdout'
reference_count=1000000
counts=[]
memory_budget_mib=2048
allow_extrapolation=false
compare_threshold_percent=2.0
[benchmarks.framework]
min_time='0.5s'
min_warmup_time=0.0
repetitions=7
filter=''
enable_random_interleaving=false
dry_run=false
time_unit=''
perf_counters=[]
verbosity=0
[benchmarks.framework.context]
)";

    std::vector<std::string> explicit_framework()
    {
        return {"--benchmark_min_time=1x",
                "--benchmark_min_warmup_time=0",
                "--benchmark_repetitions=1",
                "--benchmark_filter=^cpu/",
                "--benchmark_enable_random_interleaving=false",
                "--benchmark_dry_run=false",
                "--benchmark_time_unit=",
                "--benchmark_perf_counters=",
                "--benchmark_context=",
                "--v=0"};
    }

    class BenchRuntime : public testing::Test
    {
    protected:
        std::filesystem::path directory, path;
        std::vector<std::pair<std::string, std::optional<std::string>>> saved;
        void SetUp() override
        {
            directory = std::filesystem::temp_directory_path() /
                ("msc-runtime-" +
                 std::to_string(std::chrono::steady_clock::now()
                                    .time_since_epoch()
                                    .count()));
            std::filesystem::create_directory(directory);
            path = directory / "config.toml";
            for (const auto* key :
                 {"BENCHMARK_MIN_TIME", "BENCHMARK_MIN_WARMUP_TIME",
                  "BENCHMARK_REPETITIONS", "BENCHMARK_FILTER",
                  "BENCHMARK_ENABLE_RANDOM_INTERLEAVING", "BENCHMARK_DRY_RUN",
                  "BENCHMARK_TIME_UNIT", "BENCHMARK_PERF_COUNTERS",
                  "BENCHMARK_CONTEXT", "BENCHMARK_LIST_TESTS", "V", "COLUMNS"})
            {
                const auto* old = std::getenv(key);
                saved.emplace_back(
                    key, old ? std::optional<std::string>{old} : std::nullopt);
                unsetenv(key);
            }
        }
        void TearDown() override
        {
            for (const auto& [key, value] : saved)
                if (value)
                    setenv(key.c_str(), value->c_str(), 1);
                else
                    unsetenv(key.c_str());
            std::filesystem::remove_all(directory);
        }
        void write(const std::string& text = defaults) const
        {
            std::ofstream{path} << text;
        }
        msc::bench::Arguments
        args(const std::vector<std::string>& flags = {}) const
        {
            auto result = msc::bench::parse_arguments(flags);
            result.config = path.string();
            return result;
        }
    };
} // namespace

TEST_F(BenchRuntime, ConsumesTypedDefaultsWithOptionalActionsOff)
{
    write();
    const auto runtime = msc::bench::resolve_runtime(args());
    EXPECT_TRUE(runtime.config_consumed);
    EXPECT_FALSE(runtime.baseline);
    EXPECT_EQ(runtime.metadata.at("msc_benchmark_repetitions_effective"), "7");
    EXPECT_EQ(runtime.metadata.at("msc_benchmark_repetitions_source"),
              "config");
    EXPECT_EQ(runtime.metadata.at("msc_benchmark_min_time_effective"), "0.5s");
    const auto workload = msc::bench::resolve_workload(args());
    EXPECT_EQ(workload.counts, (std::vector<std::int64_t>{1000000}));
    EXPECT_FALSE(workload.prediction_count);
}

TEST_F(BenchRuntime, FullyExplicitBypassesMissingAndMalformedConfiguration)
{
    for (const auto& text : {std::string{}, std::string{"invalid TOML ["}})
    {
        if (!text.empty())
            write(text);
        const auto runtime =
            msc::bench::resolve_runtime(args(explicit_framework()));
        EXPECT_FALSE(runtime.config_consumed);
        EXPECT_EQ(runtime.metadata.at("msc_benchmark_repetitions_source"),
                  "CLI (last value)");
        EXPECT_FALSE(runtime.baseline);
    }
}

TEST_F(BenchRuntime,
       CliOverridesEnvironmentAndEnvironmentOverridesOnlyCorrespondingToml)
{
    auto text = defaults;
    text.replace(text.find("repetitions=7"), 13, "repetitions='unused'");
    write(text);
    setenv("BENCHMARK_REPETITIONS", "3", 1);
    auto runtime = msc::bench::resolve_runtime(args());
    EXPECT_EQ(runtime.metadata.at("msc_benchmark_repetitions_effective"), "3");
    EXPECT_EQ(runtime.metadata.at("msc_benchmark_repetitions_source"),
              "BENCHMARK_REPETITIONS");
    setenv("BENCHMARK_REPETITIONS", "invalid", 1);
    runtime = msc::bench::resolve_runtime(args({"--benchmark_repetitions=2"}));
    EXPECT_EQ(runtime.metadata.at("msc_benchmark_repetitions_effective"), "2");
    EXPECT_THROW((void)msc::bench::resolve_runtime(args()), std::runtime_error);
    EXPECT_THROW(
        (void)msc::bench::resolve_runtime(
            args({"--benchmark_repetitions=0", "--benchmark_repetitions=2"})),
        std::runtime_error);
}

TEST_F(BenchRuntime,
       MalformedFileFailsEvenWhenEnvironmentOverridesOneConsumedField)
{
    write("malformed [");
    setenv("BENCHMARK_REPETITIONS", "2", 1);
    EXPECT_THROW((void)msc::bench::resolve_runtime(args()), std::exception);
    EXPECT_NO_THROW(
        (void)msc::bench::resolve_runtime(args(explicit_framework())));
}

TEST_F(BenchRuntime,
       RejectsMissingAndWrongConsumedTypesWithoutSubstitutingFactoryDefaults)
{
    for (const auto& [original, replacement] :
         std::vector<std::pair<std::string, std::string>>{
             {"repetitions=7", "repetitions=0"},
             {"repetitions=7", "repetitions=2.0"},
             {"repetitions=7", ""},
             {"dry_run=false", "dry_run=0"},
             {"min_warmup_time=0.0", "min_warmup_time='0'"},
             {"min_time='0.5s'", "min_time=0.5"},
             {"time_unit=''", "time_unit='years'"},
             {"perf_counters=[]", "perf_counters=''"},
             {"verbosity=0", "verbosity=-1"}})
    {
        auto text = defaults;
        text.replace(text.find(original), original.size(), replacement);
        write(text);
        EXPECT_THROW((void)msc::bench::resolve_runtime(args()), std::exception)
            << replacement;
    }
}

TEST_F(BenchRuntime, ContextMapsAndCounterListsReplaceLowerPriorityValues)
{
    auto text = defaults;
    text.replace(text.find("perf_counters=[]"), 16,
                 "perf_counters=['cycles','instructions']");
    write(text + "note='config'\n");
    auto runtime = msc::bench::resolve_runtime(args());
    EXPECT_EQ(runtime.metadata.at("msc_benchmark_context_effective"),
              "note=config");
    EXPECT_EQ(runtime.metadata.at("msc_benchmark_perf_counters_effective"),
              "cycles,instructions");
    setenv("BENCHMARK_CONTEXT", "msc_fixture=forged", 1);
    EXPECT_THROW((void)msc::bench::resolve_runtime(args()), std::runtime_error);
    runtime = msc::bench::resolve_runtime(
        args({"--benchmark_context=note=CLI", "--benchmark_perf_counters="}));
    EXPECT_EQ(runtime.metadata.at("msc_benchmark_context_effective"),
              "note=CLI");
    EXPECT_EQ(runtime.metadata.at("msc_benchmark_perf_counters_effective"), "");
}

TEST_F(BenchRuntime, ComparisonPathsAndThresholdUseConsumedDefaults)
{
    auto text = defaults;
    text.insert(text.find("[benchmarks.framework]"), "compare='old.json'\n");
    write(text);
    const auto runtime = msc::bench::resolve_runtime(args());
    EXPECT_EQ(runtime.baseline, directory / "old.json");
    EXPECT_EQ(runtime.comparison_threshold_percent, 2);
    text.erase(text.find("compare_threshold_percent=2.0\n"), 30);
    write(text);
    EXPECT_THROW((void)msc::bench::resolve_runtime(args()), std::exception);
    EXPECT_NO_THROW((void)msc::bench::resolve_runtime(
        args({"--benchmark_compare_threshold_percent=3"})));
}

TEST_F(BenchRuntime, UnknownNestedFrameworkKeysFailWhenConfigIsRead)
{
    write(defaults + "[benchmarks.framework.typo]\nvalue=1\n");
    EXPECT_THROW((void)msc::bench::resolve_runtime(args()), std::runtime_error);
    EXPECT_NO_THROW(
        (void)msc::bench::resolve_runtime(args(explicit_framework())));
}

TEST_F(BenchRuntime, LastPositiveCliRepetitionWinsIncludingInt32Maximum)
{
    write();
    const auto runtime = msc::bench::resolve_runtime(args(
        {"--benchmark_repetitions=2", "--benchmark_repetitions=2147483647"}));
    EXPECT_EQ(runtime.metadata.at("msc_benchmark_repetitions_effective"),
              "2147483647");
    EXPECT_EQ(runtime.metadata.at("msc_benchmark_repetitions_source"),
              "CLI (last value)");
}

TEST_F(BenchRuntime, ConsoleWidthOptionalDefaultAndCliOverrideAreCosmetic)
{
    write();
    setenv("COLUMNS", "120", 1);
    EXPECT_EQ(msc::bench::resolve_runtime(args()).console_width, 120);
    auto text = defaults;
    text.insert(text.find("[benchmarks.framework]"), "console_width=40\n");
    write(text);
    EXPECT_EQ(msc::bench::resolve_runtime(args()).console_width, 40);
    text.replace(text.find("console_width=40"), 16, "console_width='unused'");
    write(text);
    EXPECT_THROW((void)msc::bench::resolve_runtime(args()), std::runtime_error);
    EXPECT_EQ(
        msc::bench::resolve_runtime(args({"--benchmark_console_width=240"}))
            .console_width,
        240);
}

TEST_F(BenchRuntime, ConsoleWidthUsesOnlyValidColumnsFallback)
{
    for (const auto* invalid :
         {"", "0", "-1", "+80", " 80", "80x", "2147483648"})
    {
        setenv("COLUMNS", invalid, 1);
        EXPECT_EQ(msc::bench::terminal_console_width(), 80) << invalid;
    }
}
