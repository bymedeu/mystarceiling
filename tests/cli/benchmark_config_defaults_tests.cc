#include "cli/config.hh"
#include "launch_test_support.hh"

#include <filesystem>
#include <gtest/gtest.h>
#include <optional>
#include <string>

using msc::cli::configuration_path;
using msc::cli::load_settings;
using msc::cli::test::LaunchTest;

TEST_F(LaunchTest, ResolvingConfigLocationDoesNotCreateAFile)
{
    EXPECT_EQ(configuration_path(std::nullopt), config());
    EXPECT_FALSE(std::filesystem::exists(config()));
    const auto explicit_path = configuration_path(std::string{"other.toml"});
    EXPECT_EQ(explicit_path, root / "other.toml");
    EXPECT_FALSE(std::filesystem::exists(explicit_path));
}

TEST_F(LaunchTest, GeneratedConfigContainsBenchmarkReportDefaults)
{
    (void)load_settings({});
    const auto text = read(config());
    EXPECT_NE(text.find("[benchmarks]"), std::string::npos);
    EXPECT_NE(text.find("formats"), std::string::npos);
    EXPECT_NE(
        text.find(
            (std::filesystem::temp_directory_path() / "latest.json").string()),
        std::string::npos);
    EXPECT_NE(text.find("reference_count = 1000000"), std::string::npos);
    EXPECT_NE(text.find("counts = []"), std::string::npos);
    EXPECT_NE(text.find("experiments = []"), std::string::npos);
    EXPECT_NE(text.find("console_width = 0"), std::string::npos);
    EXPECT_NE(text.find("memory_budget_mib = 2048"), std::string::npos);
    EXPECT_NE(text.find("[benchmarks.framework]"), std::string::npos);
    EXPECT_NE(text.find("repetitions = 7"), std::string::npos);
    EXPECT_NE(text.find("0.5s"), std::string::npos);
    EXPECT_NE(text.find("compare_threshold_percent = 2"), std::string::npos);
}

TEST_F(LaunchTest, ViewerDoesNotRequireUnusedBenchmarkDefaults)
{
    const auto text = valid_config() + "\n[benchmarks]\n";
    write(config(), text);
    EXPECT_NO_THROW((void)load_settings({}));
    EXPECT_EQ(read(config()), text);
}

TEST_F(LaunchTest, ViewerAcceptsWorkloadKeysWithoutConsumingTheirDefaults)
{
    const auto text = valid_config() +
        "\n[benchmarks]\nreference_count='unused'\ncounts=false\nmemory_budget_"
        "mib='unused'\nexperiments='unused'\n";
    write(config(), text);
    EXPECT_NO_THROW((void)load_settings({}));
    EXPECT_EQ(read(config()), text);
}

TEST_F(LaunchTest, ViewerDoesNotConsumeFrameworkValueTypes)
{
    const auto text = valid_config() + "\n[benchmarks]\nframework='unused'\n";
    write(config(), text);
    EXPECT_NO_THROW((void)load_settings({}));
    EXPECT_EQ(read(config()), text);
}
