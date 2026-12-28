#include "bench/workload.hh"

#include "appearance_trial_instances.hh"
#include "appearance_trial_private.hh"
#include "bench/fixtures.hh"
#include "bench/gpu_kernels.hh"
#include "bench/options.hh"
#include "bench/owned.hh"
#include "bench/render_workloads.hh"
#include "bench/startup.hh"

#include <glad/gl.h>
#include <gtest/gtest.h>
#include <mystarceiling/core/maths/vector3.hh>
#include <mystarceiling/render/appearance_trial.hh>

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>

namespace
{
    using msc::bench::Arguments;
    using msc::bench::Workload;

    Arguments arguments(std::initializer_list<std::string> values)
    {
        auto result =
            msc::bench::parse_arguments(std::vector<std::string>{values});
        if (!result.extrapolation)
            result.extrapolation = "false";
        return result;
    }

    class BenchWorkload : public testing::Test
    {
    protected:
        std::filesystem::path directory;
        std::filesystem::path config;
        void SetUp() override
        {
            directory = std::filesystem::temp_directory_path() /
                ("msc-workload-" +
                 std::to_string(std::chrono::steady_clock::now()
                                    .time_since_epoch()
                                    .count()));
            std::filesystem::create_directory(directory);
            config = directory / "config.toml";
        }
        void TearDown() override
        {
            std::filesystem::remove_all(directory);
        }
        void write(const std::string& value) const
        {
            std::ofstream file{config};
            file << "[benchmarks]\n" << value;
            ASSERT_TRUE(file.good());
        }
        Workload resolve(std::initializer_list<std::string> values = {}) const
        {
            auto args = arguments(values);
            args.config = config.string();
            return msc::bench::resolve_workload(args);
        }
    };
} // namespace

TEST(BenchWorkloadPlan, AutomaticDefaultsSelectOnlyReference)
{
    const auto workload = msc::bench::default_workload();
    EXPECT_EQ(workload.counts, (std::vector<std::int64_t>{1000000}));
    EXPECT_EQ(workload.reference_count, 1000000);
    EXPECT_TRUE(workload.automatic);
    EXPECT_FALSE(workload.config_consumed);
    EXPECT_TRUE(workload.omissions.empty());
    EXPECT_FALSE(workload.prediction_count);
    EXPECT_FALSE(workload.allow_extrapolation);
    EXPECT_EQ(
        msc::bench::workload_metadata(workload).at("msc_benchmark_experiments"),
        "none");
}

TEST_F(BenchWorkload,
       ExplicitListPreservesFirstReferenceBeforeSortingAndDeduplication)
{
    write("invalid [");
    const auto workload = resolve(
        {"--benchmark_counts=64,16,32,16", "--benchmark_memory_budget_mib=32"});
    EXPECT_EQ(workload.reference_count, 64);
    EXPECT_EQ(workload.counts, (std::vector<std::int64_t>{16, 32, 64}));
    EXPECT_EQ(workload.reference_source, "first CLI count");
    EXPECT_FALSE(workload.config_consumed);
    std::filesystem::remove(config);
    EXPECT_NO_THROW(
        (void)resolve({"--benchmark_counts=auto", "--benchmark_reference=64",
                       "--benchmark_memory_budget_mib=32"}));
    EXPECT_FALSE(std::filesystem::exists(config));
}

TEST_F(BenchWorkload, ExplicitReferenceMustBelongToManualList)
{
    EXPECT_THROW(
        (void)resolve({"--benchmark_counts=16,64", "--benchmark_reference=32",
                       "--benchmark_memory_budget_mib=32"}),
        std::runtime_error);
    const auto workload =
        resolve({"--benchmark_counts=64,16,32", "--benchmark_reference=16",
                 "--benchmark_memory_budget_mib=32"});
    EXPECT_EQ(workload.reference_count, 16);
    EXPECT_EQ(workload.reference_source, "CLI");
}

TEST_F(BenchWorkload, ReadsStrictConsumedDefaultsAndNeverCreatesConfig)
{
    EXPECT_THROW((void)resolve(), std::exception);
    EXPECT_FALSE(std::filesystem::exists(config));
    for (const auto* content :
         {"counts=[]\nmemory_budget_mib=32",
          "reference_count=64\nmemory_budget_mib=32",
          "reference_count=64\ncounts=[]",
          "reference_count='64'\ncounts=[]\nmemory_budget_mib=32",
          "reference_count=64\ncounts='auto'\nmemory_budget_mib=32",
          "reference_count=64\ncounts=[0]\nmemory_budget_mib=32",
          "reference_count=64\ncounts=[2.5]\nmemory_budget_mib=32",
          "reference_count=64\ncounts=[]\nmemory_budget_mib=-1",
          "reference_count=64\ncounts=[]\nmemory_budget_mib=32\nextra=1"})
    {
        write(content);
        EXPECT_THROW((void)resolve(), std::exception) << content;
    }
}

TEST_F(BenchWorkload, ReadsOnlyNeededFieldsAndManualCliNeedsNoConfigReference)
{
    write("reference_count='unused'\ncounts='unused'\nmemory_budget_mib=32");
    const auto manual = resolve({"--benchmark_counts=64,16"});
    EXPECT_EQ(manual.reference_count, 64);
    EXPECT_TRUE(manual.config_consumed);
    EXPECT_EQ(manual.budget_source, "config");
    write("reference_count='unused'\ncounts=[]\nmemory_budget_mib='unused'");
    const auto automatic = resolve(
        {"--benchmark_reference=64", "--benchmark_memory_budget_mib=32"});
    EXPECT_EQ(automatic.counts, (std::vector<std::int64_t>{64}));
    EXPECT_EQ(automatic.counts_source, "config");
}

TEST_F(BenchWorkload, ConfigReferenceAndCountsRemainIndependentDefaults)
{
    write("reference_count=32\ncounts=[64,32,16]\nmemory_budget_mib=32");
    const auto workload = resolve();
    EXPECT_EQ(workload.reference_count, 32);
    EXPECT_EQ(workload.reference_source, "config");
    EXPECT_EQ(workload.config_path, config);
    write("reference_count=31\ncounts=[64,32,16]\nmemory_budget_mib=32");
    EXPECT_THROW((void)resolve(), std::runtime_error);
}

TEST_F(BenchWorkload, ConsumedConfigAcceptsOldFilesAndExperimentArrays)
{
    const std::string defaults =
        "reference_count=32\ncounts=[]\nmemory_budget_mib=32\n";
    write(defaults);
    EXPECT_TRUE(resolve().experiments.variants.empty());
    write(defaults + "experiments=[]");
    EXPECT_TRUE(resolve().experiments.variants.empty());
    write(defaults + "experiments=['twinkle-off','rays:24','rays:3']");
    const auto metadata = msc::bench::workload_metadata(resolve());
    EXPECT_EQ(metadata.at("msc_benchmark_experiments"),
              "rays:3,rays:24,twinkle-off");
}

TEST_F(BenchWorkload, ExplicitExperimentsUseMatchingSelectionsForListAndRun)
{
    write("counts='unused'\nexperiments=['rays:7','concentrated']");
    auto args = arguments(
        {"--benchmark_counts=32", "--benchmark_memory_budget_mib=32"});
    args.config = config.string();
    const auto run = msc::bench::resolve_workload(args);
    args.list = true;
    const auto list = msc::bench::resolve_workload(args);
    EXPECT_EQ(run.counts, list.counts);
    EXPECT_EQ(run.experiments.rays, list.experiments.rays);
    EXPECT_EQ(run.experiments.variants, list.experiments.variants);
    EXPECT_EQ(
        msc::bench::workload_metadata(list).at("msc_benchmark_experiments"),
        "rays:7,concentrated");
    EXPECT_TRUE(run.config_consumed);
    EXPECT_FALSE(run.defaults_consumed);
}

TEST_F(BenchWorkload, ReadsExperimentTypesOnlyWhenConsumed)
{
    for (const auto* value : {"false", "['']", "['none']", "[12]",
                              "['rays:3,rays:5']", "['rays:3','rays:3']"})
    {
        write(std::string{"experiments="} + value);
        EXPECT_THROW((void)resolve({"--benchmark_list_tests=true"}),
                     std::runtime_error)
            << value;
        const auto workload = resolve(
            {"--benchmark_list_tests=true", "--benchmark_experiments=rays:7"});
        EXPECT_EQ(msc::bench::workload_metadata(workload).at(
                      "msc_benchmark_experiments"),
                  "rays:7");
        EXPECT_FALSE(workload.config_consumed);
    }
}

TEST_F(BenchWorkload,
       ListDefaultsNeverReadConfigAndSmallAutoCountsAreUniquePositive)
{
    write("invalid [");
    const auto standard = resolve({"--benchmark_list_tests=true"});
    EXPECT_EQ(standard.counts, msc::bench::default_workload().counts);
    const auto tiny =
        resolve({"--benchmark_list_tests=true", "--benchmark_reference=1"});
    EXPECT_EQ(tiny.counts, (std::vector<std::int64_t>{1}));
    EXPECT_FALSE(tiny.config_consumed);
}

TEST_F(BenchWorkload, ReferenceAndEveryExplicitCountMustFitBudget)
{
    const auto workload =
        resolve({"--benchmark_reference=1000000", "--benchmark_counts=auto",
                 "--benchmark_memory_budget_mib=512"});
    EXPECT_EQ(workload.counts, (std::vector<std::int64_t>{1000000}));
    EXPECT_TRUE(workload.omissions.empty());
    EXPECT_THROW((void)resolve({"--benchmark_reference=4000000",
                                "--benchmark_counts=auto",
                                "--benchmark_memory_budget_mib=512"}),
                 std::runtime_error);
    EXPECT_THROW((void)resolve({"--benchmark_counts=1000000,2000000",
                                "--benchmark_memory_budget_mib=512"}),
                 std::runtime_error);
    EXPECT_THROW((void)resolve({"--benchmark_counts=1",
                                "--benchmark_memory_budget_mib=1"}),
                 std::runtime_error);
}

TEST(BenchWorkloadPlan,
     ActualExplicitBuffersDefinePeakRatherThanAnArbitraryCountCap)
{
    constexpr std::size_t n = 17000000;
    const auto stride = msc::render::trial::instance_stride();
    const auto upload = n * (sizeof(msc::render::TrialStar) + 2 * stride);
    const auto render = n * (sizeof(msc::render::TrialStar) + stride) +
        1280 * 720 * 4 * sizeof(GLfloat);
    const auto expected = std::ranges::fold_left(
        msc::bench::render_conditions(),
        std::max({upload, render, msc::bench::planned_kernel_bytes(n),
                  msc::bench::planned_startup_bytes(n),
                  msc::bench::planned_owned_bytes(n)}),
        [](std::size_t current, msc::bench::RenderCondition condition)
        {
            return std::max(
                current,
                msc::bench::planned_render_workload_bytes(
                    n, msc::bench::render_condition_settings(condition)));
        });
    EXPECT_EQ(msc::bench::planned_workload_bytes(n), expected);
    EXPECT_THROW((void)msc::bench::planned_workload_bytes(0),
                 std::runtime_error);
    EXPECT_THROW(
        (void)msc::bench::planned_workload_bytes(
            static_cast<std::int64_t>(std::numeric_limits<GLsizei>::max()) + 1),
        std::runtime_error);
    EXPECT_THROW((void)msc::bench::planned_workload_bytes(
                     std::numeric_limits<std::int64_t>::max()),
                 std::runtime_error);
}

TEST_F(BenchWorkload,
       BudgetOverflowAndGlApiLimitsFailBeforeAnyFixtureAllocation)
{
    EXPECT_THROW(
        (void)resolve({"--benchmark_counts=1",
                       "--benchmark_memory_budget_mib=9223372036854775807"}),
        std::runtime_error);
    EXPECT_THROW((void)resolve({"--benchmark_counts=2147483648",
                                "--benchmark_memory_budget_mib=1048576"}),
                 std::runtime_error);
    EXPECT_THROW((void)resolve({"--benchmark_counts=auto",
                                "--benchmark_reference=9223372036854775807",
                                "--benchmark_memory_budget_mib=32"}),
                 std::runtime_error);
}

TEST_F(BenchWorkload, PredictionsAreOptInAndDoNotAllocateAtThePredictionSize)
{
    const auto workload =
        resolve({"--benchmark_counts=32", "--benchmark_memory_budget_mib=32",
                 "--benchmark_predict=9223372036854775807",
                 "--benchmark_allow_extrapolation"});
    EXPECT_EQ(workload.prediction_count,
              std::numeric_limits<std::int64_t>::max());
    EXPECT_TRUE(workload.allow_extrapolation);
    const auto metadata = msc::bench::workload_metadata(workload);
    EXPECT_EQ(metadata.at("msc_reference_count"), "32");
    EXPECT_EQ(metadata.at("msc_workload_counts"), "32");
    EXPECT_EQ(metadata.at("msc_prediction_count"), "9223372036854775807");
    EXPECT_EQ(metadata.at("msc_allow_extrapolation"), "true");
    EXPECT_EQ(metadata.at("msc_workload_mode"), "explicit");
}

TEST_F(BenchWorkload, MetadataPreservesSourcesBudgetOmissionsAndConfigUse)
{
    write("counts=[]\nreference_count=1000000\nmemory_budget_mib=512");
    const auto workload = resolve();
    const auto metadata = msc::bench::workload_metadata(workload);
    EXPECT_EQ(metadata.at("msc_workload_counts"), "1000000");
    EXPECT_EQ(metadata.at("msc_config_consumed"), "true");
    EXPECT_EQ(metadata.at("msc_config_path"), config.string());
    EXPECT_EQ(metadata.at("msc_workload_reference_source"), "config");
    EXPECT_EQ(metadata.at("msc_workload_memory_budget_bytes"), "536870912");
    EXPECT_EQ(metadata.at("msc_workload_omission_count"), "0");
    EXPECT_FALSE(metadata.contains("msc_prediction_count"));
    EXPECT_EQ(metadata.at("msc_allow_extrapolation"), "false");
}

TEST_F(BenchWorkload, AutomaticReferenceAndExplicitLargeCountsHaveNoLegacyCap)
{
    const auto large = resolve(
        {"--benchmark_counts=17000000", "--benchmark_memory_budget_mib=8192"});
    EXPECT_EQ(large.counts, (std::vector<std::int64_t>{17000000}));
    const auto automatic =
        resolve({"--benchmark_reference=1000000000", "--benchmark_counts=auto",
                 "--benchmark_memory_budget_mib=300000"});
    EXPECT_EQ(automatic.counts, (std::vector<std::int64_t>{1000000000}));
    EXPECT_TRUE(automatic.omissions.empty());
}

TEST_F(BenchWorkload, ResolutionPeakPreservesTinyExplicitPlansWithoutConfig)
{
    write("invalid [");
    const auto workload =
        resolve({"--benchmark_counts=64", "--benchmark_memory_budget_mib=32"});
    EXPECT_FALSE(workload.config_consumed);
    EXPECT_EQ(workload.counts, (std::vector<std::int64_t>{64}));
    EXPECT_GT(msc::bench::planned_workload_bytes(64), 31 * 1024 * 1024);
    EXPECT_LT(msc::bench::planned_workload_bytes(64), 32 * 1024 * 1024);
    EXPECT_THROW((void)resolve({"--benchmark_counts=64",
                                "--benchmark_memory_budget_mib=31"}),
                 std::runtime_error);
}

TEST_F(BenchWorkload, CoordinateBatchUsesItsOwnBudgetedSerialPeak)
{
    constexpr auto bytes_per_conversion =
        sizeof(msc::bench::CoordinateInput) + sizeof(msc::core::maths::Vector3);
    constexpr std::size_t small_budget = 32 * 1024 * 1024;
    constexpr auto capped_count = small_budget / bytes_per_conversion;
    for (const auto* counts :
         {"--benchmark_counts=auto", "--benchmark_counts=50000,1000000"})
    {
        const auto workload = resolve({counts, "--benchmark_reference=1000000",
                                       "--benchmark_memory_budget_mib=2048"});
        EXPECT_EQ(msc::bench::coordinate_batch_count(workload), 1000000);
        EXPECT_EQ(msc::bench::workload_metadata(workload).at(
                      "msc_coordinate_planned_bytes"),
                  std::to_string(1000000 * bytes_per_conversion));
    }
    const auto small = resolve(
        {"--benchmark_counts=64,128", "--benchmark_memory_budget_mib=32"});
    const auto metadata = msc::bench::workload_metadata(small);
    EXPECT_EQ(metadata.at("msc_workload_counts"), "64,128");
    EXPECT_EQ(metadata.at("msc_coordinate_batch_count"),
              std::to_string(capped_count));
    EXPECT_EQ(metadata.at("msc_coordinate_planned_bytes"),
              std::to_string(capped_count * bytes_per_conversion));
    EXPECT_EQ(
        metadata.at("msc_workload_planned_peak_bytes"),
        std::to_string(std::max(capped_count * bytes_per_conversion,
                                msc::bench::planned_workload_bytes(128))));
}

TEST(BenchWorkloadPlan, StartupPeakIncludesBoundedScratchAndSerialLifetimes)
{
    using msc::render::TrialStar;
    using msc::render::trial::Instance;
    constexpr std::size_t count = 1000000;
    const auto expected = count * (sizeof(TrialStar) + 2 * sizeof(Instance)) +
        msc::bench::startup_validation_records * sizeof(Instance);
    EXPECT_EQ(msc::bench::planned_startup_bytes(count), expected);
    EXPECT_GE(msc::bench::planned_workload_bytes(count), expected);
    EXPECT_THROW((void)msc::bench::planned_startup_bytes(0),
                 std::runtime_error);
    EXPECT_THROW((void)msc::bench::planned_startup_bytes(
                     std::numeric_limits<std::size_t>::max()),
                 std::runtime_error);
}

TEST(BenchWorkloadPlan, OwnedSerialPeakParticipatesInTheSharedBudget)
{
    constexpr std::size_t n = 4000000;
    EXPECT_GE(msc::bench::planned_workload_bytes(n),
              msc::bench::planned_owned_bytes(n));
    EXPECT_THROW((void)msc::bench::planned_owned_bytes(0), std::runtime_error);
    EXPECT_THROW((void)msc::bench::planned_owned_bytes(
                     std::numeric_limits<std::size_t>::max()),
                 std::runtime_error);
}
