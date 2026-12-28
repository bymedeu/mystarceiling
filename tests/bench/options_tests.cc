#include "bench/options.hh"

#include <gtest/gtest.h>

#include <chrono>
#include <exception>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <stdexcept>
#include <string>
#include <vector>

namespace
{
    using msc::bench::Arguments;
    using msc::bench::Formats;
    using msc::bench::Output;

    Arguments arguments(std::initializer_list<std::string> values)
    {
        return msc::bench::parse_arguments(std::vector<std::string>{values});
    }

    class BenchOptions : public ::testing::Test
    {
    protected:
        std::filesystem::path directory;
        std::filesystem::path config;
        void SetUp() override
        {
            directory = std::filesystem::temp_directory_path() /
                ("msc-bench-options-" +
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
        void write(const std::string& content) const
        {
            std::ofstream file{config};
            file << content;
            ASSERT_TRUE(file.good());
        }
        Output resolve(std::initializer_list<std::string> extra = {}) const
        {
            auto args = arguments(extra);
            args.config = config.string();
            return msc::bench::resolve_output(args);
        }
    };

} // namespace

TEST(BenchFormats, SetParsingAndStrictEntries)
{
    EXPECT_EQ(msc::bench::parse_formats("json,console,json"),
              (Formats{true, true, false}));
    EXPECT_EQ(msc::bench::parse_formats("none"), (Formats{false, false, true}));
    for (const auto* invalid :
         {"", "json,", ",json", "json,,console", "csv", "JSON", "none,json",
          "none,none", "console,none", " json"})
        EXPECT_THROW((void)msc::bench::parse_formats(invalid),
                     std::runtime_error)
            << invalid;
}

TEST(BenchArguments, RejectsInvalidSuppliedSyntaxBeforeNoop)
{
    EXPECT_THROW(
        (void)arguments({"--benchmark_out=none", "--benchmark_format=csv"}),
        std::runtime_error);
    EXPECT_THROW(
        (void)arguments({"--benchmark_format=none", "--benchmark_out="}),
        std::runtime_error);
    EXPECT_THROW((void)arguments({"--benchmark_format=none",
                                  "--benchmark_out_format=console"}),
                 std::runtime_error);
    EXPECT_THROW((void)arguments({"--benchmark_out"}), std::runtime_error);
    EXPECT_THROW((void)arguments({"--config", "--benchmark_format=none"}),
                 std::runtime_error);
    EXPECT_THROW((void)arguments(
                     {"--benchmark_format=json", "--benchmark_format=console"}),
                 std::runtime_error);
}

TEST_F(BenchOptions, AllCliDoesNotReadOrRepairConfig)
{
    write("this is not valid TOML [");
    const auto output =
        resolve({"--benchmark_format=json", "--benchmark_out=stdout"});
    EXPECT_TRUE(output.formats.json);
    EXPECT_EQ(output.destination, "stdout");
    EXPECT_EQ(std::filesystem::file_size(config), 24);
    std::filesystem::remove(config);
    EXPECT_NO_THROW((void)resolve(
        {"--benchmark_format=console", "--benchmark_out=stdout"}));
    EXPECT_FALSE(std::filesystem::exists(config));
}

TEST_F(BenchOptions, KnownNoneDoesNotConsultUnusedConfig)
{
    EXPECT_TRUE(resolve({"--benchmark_format=none"}).disabled);
    EXPECT_TRUE(resolve({"--benchmark_out=none"}).disabled);
    write("[benchmarks]\nformats=['none']\n");
    EXPECT_TRUE(resolve().disabled);
    write("[benchmarks]\njson_output='none'\n");
    EXPECT_TRUE(resolve().disabled);
    EXPECT_FALSE(std::filesystem::exists(directory / "result.json"));
}

TEST_F(BenchOptions, NeededConfigIsStrictAndNeverCreated)
{
    EXPECT_THROW((void)resolve(), std::exception);
    EXPECT_FALSE(std::filesystem::exists(config));
    for (const auto* content :
         {"[unrelated]\nx=1", "[benchmarks]\nformats=['json']",
          "[benchmarks]\nformats='json'\njson_output='stdout'",
          "[benchmarks]\nformats=['json']\njson_output=42",
          "[benchmarks]\nformats=[]\njson_output='stdout'",
          "[benchmarks]\nformats=['json,console']\njson_output='stdout'",
          "[benchmarks]\nformats=['json']\njson_output='stdout'\nextra=1",
          "invalid ["})
    {
        write(content);
        EXPECT_THROW((void)resolve(), std::exception) << content;
    }
}

TEST_F(BenchOptions, ReadsOnlyNeededBenchmarkDefaults)
{
    write("[unrelated]\nanything=true\n[benchmarks]\nformats=42\njson_"
          "output='stdout'\n");
    EXPECT_EQ(resolve({"--benchmark_format=json"}).destination, "stdout");
    write("[benchmarks]\nformats=['json']\njson_output=42\n");
    EXPECT_EQ(resolve({"--benchmark_out=literal"}).destination, "literal");
    write("[benchmarks]\nformats=['console','json']\njson_output='literal'"
          "\n");
    const auto output = resolve();
    EXPECT_TRUE(output.formats.console);
    EXPECT_TRUE(output.formats.json);
    EXPECT_EQ(output.destination, (directory / "literal").string());
}

TEST_F(BenchOptions, OutputMatrixAndLiteralNames)
{
    for (const auto* name : {"result", "result.json", "./none", "./stdout"})
        EXPECT_EQ(resolve({"--benchmark_format=json",
                           std::string{"--benchmark_out="} + name})
                      .destination,
                  name);
    EXPECT_THROW((void)resolve({"--benchmark_format=console,json",
                                "--benchmark_out=stdout"}),
                 std::runtime_error);
    EXPECT_THROW(
        (void)resolve({"--benchmark_format=console", "--benchmark_out=file"}),
        std::runtime_error);
    EXPECT_NO_THROW((void)resolve(
        {"--benchmark_format=console", "--benchmark_out=stdout"}));
    EXPECT_NO_THROW((void)resolve(
        {"--benchmark_format=console,json", "--benchmark_out=file"}));
}

TEST_F(BenchOptions, ProtectsAliasesIncludingSymlinksHardlinksAndInputs)
{
    write("protected");
    auto output = resolve(
        {"--benchmark_format=json", "--benchmark_out=" + config.string()});
    EXPECT_THROW(msc::bench::validate_output_path(output, "msc_bench"),
                 std::runtime_error);
    const auto link = directory / "alias";
    std::filesystem::create_symlink(config, link);
    output.destination = link.string();
    EXPECT_THROW(msc::bench::validate_output_path(output, "msc_bench"),
                 std::runtime_error);
    std::filesystem::remove(link);
    std::filesystem::create_hard_link(config, link);
    EXPECT_THROW(msc::bench::validate_output_path(output, "msc_bench"),
                 std::runtime_error);
    output.config_path.clear();
    EXPECT_THROW(msc::bench::validate_output_path(output, config),
                 std::runtime_error);
    const std::vector<std::filesystem::path> inputs{config};
    EXPECT_THROW(msc::bench::validate_output_path(output, "other", inputs),
                 std::runtime_error);
    EXPECT_TRUE(std::filesystem::exists(link));
}

TEST(BenchArguments, NativeSchedulingSyntaxIsValidatedBeforeDisabledSuccess)
{
    for (const auto* option :
         {"--benchmark_min_time=bad", "--benchmark_min_time=-1s",
          "--benchmark_min_time=0x", "--benchmark_min_time=nan",
          "--benchmark_repetitions=0", "--benchmark_min_warmup_time=-2",
          "--benchmark_time_unit=years", "--benchmark_color="})
        EXPECT_THROW((void)arguments({"--benchmark_out=none", option}),
                     std::runtime_error)
            << option;
    for (const auto* option :
         {"--benchmark_min_time=1x", "--benchmark_min_time=0.1s",
          "--benchmark_min_time=1e-3", "--benchmark_min_warmup_time=0",
          "--benchmark_repetitions=3", "--benchmark_time_unit=ns"})
        EXPECT_NO_THROW((void)arguments({"--benchmark_format=none", option}))
            << option;
}

TEST(BenchArguments, ListBooleansRemainInformationOnlyAndRespectLastValue)
{
    EXPECT_TRUE(arguments({"--benchmark_list_tests=1"}).list);
    EXPECT_TRUE(arguments({"--benchmark_list_tests=yes"}).list);
    EXPECT_FALSE(arguments({"--benchmark_list_tests=OFF"}).list);
    EXPECT_FALSE(
        arguments({"--benchmark_list_tests", "--benchmark_list_tests=false"})
            .list);
}

TEST_F(BenchOptions, ConfigPathsUseConfigDirectoryAndPreserveExactSentinels)
{
    write("[benchmarks]\nformats=['json']\njson_output='nested/result'\n");
    const auto output = resolve();
    EXPECT_EQ(output.destination, (directory / "nested/result").string());
    EXPECT_TRUE(output.config_consumed);
    EXPECT_TRUE(output.formats_from_config);
    EXPECT_TRUE(output.destination_from_config);
    EXPECT_NE(std::filesystem::current_path(), directory);
    write("[benchmarks]\nformats=['json']\njson_output='./none'\n");
    EXPECT_FALSE(resolve().disabled);
    EXPECT_EQ(resolve().destination, (directory / "./none").string());
    write("[benchmarks]\nformats=['json']\njson_output='stdout'\n");
    EXPECT_EQ(resolve().destination, "stdout");
    const auto cli = resolve({"--benchmark_out=relative"});
    EXPECT_EQ(cli.destination, "relative");
    EXPECT_FALSE(cli.destination_from_config);
}

TEST_F(BenchOptions, DisabledConfigDoesNotRequireUnusedDefaults)
{
    for (const auto* content :
         {"json_output='none'", "json_output='none'\nformats=42",
          "formats=['none']", "formats=['none']\njson_output=42"})
    {
        write(std::string{"[benchmarks]\n"} + content + '\n');
        EXPECT_TRUE(resolve().disabled) << content;
    }
    write("[benchmarks]\njson_output='none'\n");
    EXPECT_THROW((void)resolve({"--benchmark_format=csv"}), std::runtime_error);
    write("[benchmarks]\njson_output=42\n");
    EXPECT_THROW((void)resolve({"--benchmark_format=json"}),
                 std::runtime_error);
    write("[benchmarks]\nformats=42\n");
    EXPECT_THROW((void)resolve({"--benchmark_out=stdout"}), std::runtime_error);
}

TEST(BenchArguments, NormalizesListModeAfterEveryForwardedFlag)
{
    for (const auto* value : {"true", "1", "", "yes"})
    {
        const auto args =
            arguments({"--benchmark_list_tests=" + std::string{value}});
        EXPECT_TRUE(args.list);
        EXPECT_EQ(args.forwarded.back(), "--benchmark_list_tests=true");
    }
    for (const auto* value : {"false", "0", "OFF", "no"})
    {
        const auto args =
            arguments({"--benchmark_list_tests=true",
                       "--benchmark_list_tests=" + std::string{value}});
        EXPECT_FALSE(args.list);
        EXPECT_EQ(args.forwarded.back(), "--benchmark_list_tests=false");
    }
}

TEST(BenchArguments, RemovedColourSwitchIsRejectedEvenForInformationOrNoWork)
{
    for (const auto* option :
         {"--benchmark_color=true", "--benchmark_color=", "--benchmark_color"})
        for (const auto* mode : {"--help", "--benchmark_list_tests=true",
                                 "--benchmark_format=none"})
            EXPECT_THROW((void)arguments({mode, option}), std::runtime_error);
}

TEST(BenchArguments, RepetitionSyntaxIsStrictEvenBeforeInformationOrNoWork)
{
    for (const auto* value : {"", "0", "-1", "1.5", "nan", "2x", " 2", "+2",
                              "2147483648", "99999999999999999999999999"})
        EXPECT_THROW(
            (void)arguments({"--benchmark_out=none",
                             "--benchmark_repetitions=" + std::string{value}}),
            std::runtime_error)
            << value;
    EXPECT_THROW((void)arguments({"--help", "--benchmark_repetitions"}),
                 std::runtime_error);
    EXPECT_THROW((void)arguments({"--benchmark_repetitions=0",
                                  "--benchmark_repetitions=2"}),
                 std::runtime_error);
}

TEST(BenchArguments, ConsumesWorkloadOptionsAndPreservesOriginalArguments)
{
    const auto args =
        arguments({"--benchmark_counts", "64,32", "--benchmark_reference=32",
                   "--benchmark_memory_budget_mib=64", "--benchmark_predict=48",
                   "--benchmark_allow_extrapolation=false"});
    EXPECT_EQ(args.counts, "64,32");
    EXPECT_EQ(args.reference, "32");
    EXPECT_EQ(args.memory_budget_mib, "64");
    EXPECT_EQ(args.prediction, "48");
    EXPECT_EQ(args.extrapolation, "false");
    EXPECT_EQ(args.forwarded.size(), 1);
    EXPECT_EQ(args.original.size(), 6);
    EXPECT_EQ(arguments({"--benchmark_allow_extrapolation"}).extrapolation,
              "true");
}

TEST(BenchArguments, WorkloadCountsRequirePositiveDecimalValuesEvenForNoWork)
{
    for (const auto* key :
         {"--benchmark_reference=", "--benchmark_counts=",
          "--benchmark_memory_budget_mib=", "--benchmark_predict="})
        for (const auto* value :
             {"", "0", "-1", "+1", "1M", "1.5", " 1", "9223372036854775808"})
            EXPECT_THROW((void)arguments({"--benchmark_format=none",
                                          std::string{key} + value}),
                         std::runtime_error);
    for (const auto* value : {"1,", ",1", "1,,2", "1,0", "AUTO"})
        EXPECT_THROW(
            (void)arguments({"--benchmark_counts=" + std::string{value}}),
            std::runtime_error);
    EXPECT_THROW((void)arguments({"--benchmark_allow_extrapolation=1"}),
                 std::runtime_error);
    EXPECT_THROW(
        (void)arguments({"--benchmark_counts=1", "--benchmark_counts=2"}),
        std::runtime_error);
    EXPECT_NO_THROW((void)arguments(
        {"--benchmark_counts=auto", "--benchmark_reference=1"}));
}

TEST(BenchArguments, ConsumesExperimentListsAndExplicitEmptyOverrides)
{
    for (const auto* value : {"", "none", "rays:3,rays:24,twinkle-off"})
    {
        const auto args =
            arguments({std::string{"--benchmark_experiments="} + value});
        EXPECT_EQ(args.experiments, value);
        EXPECT_EQ(args.forwarded.size(), 1);
        EXPECT_EQ(args.original.size(), 1);
    }
    EXPECT_EQ(
        arguments({"--benchmark_experiments", "uniform-shape"}).experiments,
        "uniform-shape");
}

TEST(BenchArguments, RejectsInvalidExperimentListsEvenForInformationOrNoWork)
{
    for (const auto* value :
         {"unknown", "none,rays:12", "rays:", "rays:2", "rays:4", "rays:25",
          "rays:+12", "rays:012", "rays:12.0", "rays:12,rays:12", ",rays:12",
          "rays:12,", "rays:12, rays:24", "uniform-shape,uniform-shape"})
        EXPECT_THROW(
            (void)arguments({"--benchmark_format=none",
                             std::string{"--benchmark_experiments="} + value}),
            std::runtime_error)
            << value;
    EXPECT_THROW((void)arguments({"--benchmark_list_tests=true",
                                  "--benchmark_experiments"}),
                 std::runtime_error);
    EXPECT_THROW((void)arguments({"--benchmark_experiments=",
                                  "--benchmark_experiments=none"}),
                 std::runtime_error);
}

TEST(BenchArguments, LegendIsStandaloneAndBypassesFrameworkEnvironment)
{
    const auto args = arguments({"--benchmark_legend"});
    EXPECT_TRUE(args.legend);
    EXPECT_TRUE(args.forwarded.empty());
    EXPECT_THROW((void)arguments({"--benchmark_legend=true"}),
                 std::runtime_error);
    for (const auto* extra :
         {"--help", "--config=missing", "--benchmark_out=none",
          "--benchmark_counts=32", "--benchmark_legend", "unknown"})
        EXPECT_THROW((void)arguments({"--benchmark_legend", extra}),
                     std::runtime_error);
}

TEST(BenchArguments, PositionalLegendIsStandalone)
{
    const auto args = arguments({"legend"});
    EXPECT_TRUE(args.legend);
    EXPECT_TRUE(args.forwarded.empty());
    EXPECT_EQ(args.original, (std::vector<std::string>{"legend"}));
    for (const auto* extra :
         {"--help", "--config=missing", "--benchmark_out=none",
          "--benchmark_counts=32", "legend"})
        EXPECT_THROW((void)arguments({"legend", extra}), std::runtime_error);
}

TEST_F(BenchOptions,
       OutputDefaultsAcceptWorkloadKeysWithoutConsumingTheirValues)
{
    write("[benchmarks]\nformats=['json']\njson_output='stdout'\nreference_"
          "count='unused'\ncounts='unused'\nmemory_budget_mib='unused'\n");
    EXPECT_EQ(resolve().destination, "stdout");
}

TEST(BenchArguments, ConsoleWidthRequiresANonnegativeIntegerEvenForNoop)
{
    for (const auto* value : {"-1", "+80", " 80", "80x", "1.5", "2147483648"})
        EXPECT_THROW((void)arguments(
                         {"--benchmark_format=none",
                          std::string{"--benchmark_console_width="} + value}),
                     std::runtime_error);
    EXPECT_EQ(arguments({"--benchmark_console_width=0"}).console_width, "0");
    EXPECT_EQ(arguments({"--benchmark_console_width", "120"}).console_width,
              "120");
}
