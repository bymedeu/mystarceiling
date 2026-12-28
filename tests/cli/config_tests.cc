#include "cli/config.hh"
#include "launch_test_support.hh"

#include <filesystem>
#include <gtest/gtest.h>
#include <stdexcept>
#include <stdlib.h>
#include <string>
#include <utility>
#include <vector>

using msc::cli::load_settings;
using msc::cli::Overrides;
using msc::cli::test::LaunchTest;

TEST_F(LaunchTest, MissingConfigStoresDefaultsBeforeOverrides)
{
    Overrides overrides;
    overrides.catalogue = "override.bin";
    overrides.quantity = "64";
    overrides.log_file = "";
    overrides.log_level = "off";
    const auto effective = load_settings(overrides);
    EXPECT_EQ(effective.catalogue, root / "override.bin");
    EXPECT_EQ(effective.quantity, 64);
    EXPECT_TRUE(effective.log_file.empty());
    EXPECT_EQ(effective.log_level, "off");
    const auto stored = load_settings({});
    EXPECT_EQ(stored.catalogue, root / "data/mystarceiling/catalogue.bin");
    EXPECT_EQ(stored.quantity, 128000);
    EXPECT_FALSE(stored.playback.paused);
    EXPECT_EQ(stored.playback.speed, 100u);
    EXPECT_EQ(stored.log_file, "/tmp/mystarceiling.log");
    EXPECT_EQ(stored.log_level, "warning");
}

TEST_F(LaunchTest, ExistingConfigIsPreservedAndPathsUseItsDirectory)
{
    const auto text = valid_config() + "# keep this comment\n";
    write(config(), text);
    const auto settings = load_settings({});
    EXPECT_EQ(settings.catalogue, config().parent_path() / "catalogue.bin");
    EXPECT_TRUE(settings.log_file.empty());
    EXPECT_EQ(settings.quantity, 4096);
    EXPECT_EQ(settings.capacity, 4096);
    EXPECT_EQ(read(config()), text);
}

TEST_F(LaunchTest, RelativeExplicitConfigAndCliPathsUseWorkingDirectory)
{
    const auto path = root / "other/settings.toml";
    auto text = valid_config();
    text.replace(text.find("file = ''"), 9, "file = 'saved.log'");
    write(path, text);
    Overrides overrides;
    overrides.config = "other/settings.toml";
    EXPECT_EQ(load_settings(overrides).log_file, root / "other/saved.log");
    overrides.catalogue = "cli.bin";
    overrides.log_file = "cli.log";
    const auto settings = load_settings(overrides);
    EXPECT_EQ(settings.catalogue, root / "cli.bin");
    EXPECT_EQ(settings.log_file, root / "cli.log");
    EXPECT_EQ(read(path), text);
}

TEST_F(LaunchTest, DefaultLookingAndEmptyExplicitValuesOverride)
{
    auto text = valid_config();
    text.replace(text.find("quantity = 4096"), 15, "quantity = 9000");
    text.replace(text.find("warning"), 7, "debug");
    text.replace(text.find("file = ''"), 9, "file = 'saved.log'");
    write(config(), text);
    Overrides overrides;
    overrides.quantity = "128000";
    overrides.log_level = "warning";
    overrides.log_file = "";
    const auto settings = load_settings(overrides);
    EXPECT_EQ(settings.quantity, 128000);
    EXPECT_EQ(settings.log_level, "warning");
    EXPECT_TRUE(settings.log_file.empty());
}

TEST_F(LaunchTest, EmptyAndRelativeXdgValuesFallBackToHome)
{
    setenv("XDG_CONFIG_HOME", "relative", 1);
    setenv("XDG_DATA_HOME", "", 1);
    const auto settings = load_settings({});
    EXPECT_TRUE(std::filesystem::exists(
        root / "home/.config/mystarceiling/config.toml"));
    EXPECT_EQ(settings.catalogue,
              root / "home/.local/share/mystarceiling/catalogue.bin");
}

TEST_F(LaunchTest, AbsoluteXdgDoesNotRequireHome)
{
    unsetenv("HOME");
    EXPECT_NO_THROW((void)load_settings({}));
}

TEST_F(LaunchTest, MissingAbsoluteHomeForFallbackFails)
{
    unsetenv("XDG_CONFIG_HOME");
    setenv("HOME", "relative", 1);
    EXPECT_THROW((void)load_settings({}), std::runtime_error);
}

TEST_F(LaunchTest, TomlPathsDoNotExpandEnvironmentVariables)
{
    auto text = valid_config();
    text.replace(text.find("catalogue.bin"), 13, "$HOME/catalogue.bin");
    write(config(), text);
    EXPECT_EQ(load_settings({}).catalogue,
              config().parent_path() / "$HOME/catalogue.bin");
}

TEST_F(LaunchTest, InvalidConfigurationStaysUnchangedAndNamesSetting)
{
    const std::vector<std::pair<std::string, std::string>> cases{
        {"", "catalogue"},
        {valid_config().replace(valid_config().find("path = 'catalogue.bin'"),
                                22, "path = 7"),
         "catalogue.path"},
        {valid_config().replace(valid_config().find("quantity = 4096"), 15,
                                "quantity = '64'"),
         "view.quantity"},
        {valid_config().replace(valid_config().find("quantity = 4096"), 15,
                                "quantity = 64.0"),
         "view.quantity"},
        {valid_config().replace(valid_config().find("quantity = 4096"), 15,
                                "quantity = true"),
         "view.quantity"},
        {valid_config().replace(valid_config().find("quantity = 4096"), 15,
                                "quantity = -1"),
         "view.quantity"},
        {valid_config() + "extra = true\n", "logging.extra"},
        {valid_config() + "[unknown]\ngaia = ''\n", "unknown"},
        {"catalogue = 3\n", "catalogue"},
        {valid_config().substr(0, valid_config().find("[logging]")),
         "logging"}};
    for (const auto& [text, setting] : cases)
    {
        write(config(), text);
        try
        {
            (void)load_settings({});
            FAIL() << text;
        }
        catch (const std::runtime_error& error)
        {
            EXPECT_NE(std::string{error.what()}.find(setting),
                      std::string::npos);
        }
        EXPECT_EQ(read(config()), text);
    }
}

TEST_F(LaunchTest, MalformedAndOverflowTomlRemainUnchanged)
{
    for (const auto& text :
         {"[view", "[view]\nquantity = 999999999999999999999999999\n"})
    {
        write(config(), text);
        try
        {
            (void)load_settings({});
            FAIL() << text;
        }
        catch (const std::runtime_error& error)
        {
            EXPECT_NE(std::string{error.what()}.find(config().string()),
                      std::string::npos);
            EXPECT_NE(std::string{error.what()}.find("line"),
                      std::string::npos);
        }
        EXPECT_EQ(read(config()), text);
    }
}

TEST_F(LaunchTest, OverridesCannotRepairMissingFieldsOrInvalidSavedLevel)
{
    Overrides overrides;
    overrides.quantity = "64";
    overrides.log_level = "warning";
    write(config(), "[catalogue]\npath = ''\n");
    EXPECT_THROW((void)load_settings(overrides), std::runtime_error);
    auto text = valid_config();
    text.replace(text.find("warning"), 7, "warn");
    write(config(), text);
    EXPECT_THROW((void)load_settings(overrides), std::runtime_error);
}

TEST_F(LaunchTest, RejectsInvalidExplicitQuantitiesAndLevels)
{
    write(config(), valid_config());
    for (const auto* value :
         {"", "-1", "+64", "64x", "1.5", "18446744073709551616"})
    {
        Overrides overrides;
        overrides.quantity = value;
        EXPECT_THROW((void)load_settings(overrides), std::runtime_error)
            << value;
    }
    Overrides overrides;
    overrides.log_level = "";
    EXPECT_THROW((void)load_settings(overrides), std::runtime_error);
    overrides = {};
    overrides.config = "";
    EXPECT_THROW((void)load_settings(overrides), std::runtime_error);
}

TEST_F(LaunchTest, EveryRequiredFieldHasStrictPresenceAndType)
{
    const std::vector<std::pair<std::string, std::string>> cases{
        {"path = 'catalogue.bin'", "catalogue.path"},
        {"quantity = 4096", "view.quantity"},
        {"capacity = 4096", "catalogue.capacity"},
        {"gaia = 'gaia.csv.gz'", "sources.gaia"},
        {"hipparcos = 'hipparcos.csv.gz'", "sources.hipparcos"},
        {"file = ''", "logging.file"},
        {"level = 'warning'", "logging.level"}};
    for (const auto& [field, setting] : cases)
    {
        for (const auto* replacement : {"", "false"})
        {
            auto text = valid_config();
            const auto invalid = std::string{replacement}.empty()
                ? ""
                : field.substr(0, field.find('=') + 1) + replacement;
            text.replace(text.find(field), field.size(), invalid);
            write(config(), text);
            try
            {
                (void)load_settings({});
                FAIL() << setting;
            }
            catch (const std::runtime_error& error)
            {
                EXPECT_NE(std::string{error.what()}.find(setting),
                          std::string::npos);
            }
            EXPECT_EQ(read(config()), text);
        }
    }
}

TEST_F(LaunchTest, MissingExplicitConfigIsCreatedWithoutChangingDefaultLocation)
{
    Overrides overrides;
    overrides.config = "explicit/sub/config.toml";
    const auto settings = load_settings(overrides);
    EXPECT_TRUE(std::filesystem::exists(root / *overrides.config));
    EXPECT_FALSE(std::filesystem::exists(config()));
    EXPECT_EQ(settings.quantity, 128000);
    EXPECT_EQ(settings.catalogue, root / "data/mystarceiling/catalogue.bin");
}

TEST_F(LaunchTest, BuilderDefaultsAndOverridesUseSamePathRules)
{
    const auto defaults = load_settings({});
    EXPECT_EQ(defaults.capacity, 128000);
    EXPECT_EQ(defaults.gaia,
              root / "data/mystarceiling/sources/gaia-dr3.csv.gz");
    EXPECT_EQ(defaults.hipparcos,
              root / "data/mystarceiling/sources/hipparcos2-supplement.csv.gz");
    write(config(), valid_config());
    EXPECT_EQ(load_settings({}).gaia, config().parent_path() / "gaia.csv.gz");
    Overrides overrides;
    overrides.gaia = "cli-gaia.gz";
    overrides.hipparcos = "cli-hip.gz";
    overrides.capacity = "64";
    const auto effective = load_settings(overrides);
    EXPECT_EQ(effective.gaia, root / "cli-gaia.gz");
    EXPECT_EQ(effective.hipparcos, root / "cli-hip.gz");
    EXPECT_EQ(effective.capacity, 64);
    EXPECT_EQ(read(config()), valid_config());
}

TEST_F(LaunchTest, ViewLocationIsReadWithoutRewritingTheConfig)
{
    const auto text = valid_config();
    write(config(), text);
    EXPECT_EQ(load_settings({}, true).location, "43.6045, 1.4440");
    EXPECT_FALSE(load_settings({}).location.has_value());
    EXPECT_EQ(read(config()), text);
}

TEST_F(LaunchTest, OnlyTheEffectiveViewLocationNeedsAStringValue)
{
    auto text = valid_config();
    const std::string value = "'43.6045, 1.4440'";
    text.replace(text.find(value), value.size(), "123");
    write(config(), text);
    EXPECT_THROW((void)load_settings({}, true), std::runtime_error);
    EXPECT_NO_THROW((void)load_settings({}));
    Overrides overrides;
    overrides.location = "0, -100";
    EXPECT_EQ(load_settings(overrides, true).location, "0, -100");
    EXPECT_EQ(read(config()), text);
}


TEST_F(LaunchTest, ViewTimeAndZoneOverridesOnlyApplyToViewing)
{
    auto text = valid_config();
    const auto time = text.find("time = ");
    text.replace(time, text.find('\n', time) - time, "time = 123");
    text.insert(text.find("[logging]"), "timezone = 456\n");
    write(config(), text);
    EXPECT_THROW((void)load_settings({}, true), std::runtime_error);
    const auto catalogue = load_settings({});
    EXPECT_FALSE(catalogue.time);
    EXPECT_FALSE(catalogue.timezone);

    Overrides overrides;
    overrides.time = "now";
    overrides.timezone = "Europe/Paris";
    const auto view = load_settings(overrides, true);
    EXPECT_EQ(view.time, "now");
    EXPECT_EQ(view.timezone, "Europe/Paris");
    EXPECT_EQ(read(config()), text);
}

TEST_F(LaunchTest, LegacyPlaybackDefaultsAndOverrides)
{
    auto text = valid_config();
    write(config(), text);
    const auto legacy = load_settings({}, true);
    EXPECT_FALSE(legacy.playback.paused);
    EXPECT_EQ(legacy.playback.speed, 100u);
    EXPECT_EQ(legacy.playback_keys.pause, 'K');
    EXPECT_EQ(legacy.playback_keys.picture, ' ');
    EXPECT_EQ(legacy.playback_keys.close, 0x1b);
    EXPECT_EQ(read(config()), text);

    text.insert(text.find("[logging]"),
                "time_paused = true\ntime_speed = 130\n");
    text += "[view.keys]\npause_time = 'p'\nclose = 'Escape'\npicture_mode = "
            "'Space'\nlook_up = 'u'\nzoom_in = 'z'\n";
    write(config(), text);
    const auto saved = load_settings({}, true);
    EXPECT_TRUE(saved.playback.paused);
    EXPECT_EQ(saved.playback.speed, 130u);
    EXPECT_EQ(saved.playback_keys.pause, 'P');
    EXPECT_EQ(saved.playback_keys.up, 'U');
    EXPECT_EQ(saved.playback_keys.zoom_in, 'Z');
    EXPECT_EQ(saved.playback_keys.zoom_out, 'Q');
    Overrides overrides;
    overrides.time_paused = "false";
    overrides.time_speed = "4294967295";
    const auto effective = load_settings(overrides, true);
    EXPECT_FALSE(effective.playback.paused);
    EXPECT_EQ(effective.playback.speed, 4294967295u);
    EXPECT_EQ(effective.playback_keys.pause, 'P');
}

TEST_F(LaunchTest, PlaybackSettingsRejectMalformedTypesAndValues)
{
    for (const auto* setting :
         {"time_paused = 1\n", "time_paused = 'true'\n", "time_speed = 1.0\n",
          "time_speed = 0\n", "time_speed = -1\n", "time_speed = 4294967296\n",
          "[view.keys]\nclose = 'F1'\n"})
    {
        SCOPED_TRACE(setting);
        auto text = valid_config();
        text.insert(text.find("[logging]"), setting);
        write(config(), text);
        EXPECT_THROW((void)load_settings({}, true), std::runtime_error);
    }
}

TEST_F(LaunchTest, CameraBindingsShareConflictValidationWithPlayback)
{
    auto text = valid_config();
    text += "[view.keys]\nlook_down = 'k'\n";
    write(config(), text);
    try
    {
        (void)load_settings({}, true);
        FAIL() << "expected a conflicting binding";
    }
    catch (const std::runtime_error& error)
    {
        const std::string message = error.what();
        EXPECT_NE(message.find("pause_time"), std::string::npos);
        EXPECT_NE(message.find("look_down"), std::string::npos);
    }
}

TEST_F(LaunchTest, MagnitudeAcceptsSignedTomlAndCliWithQuantityPrecedence)
{
    auto text = valid_config();
    text.insert(text.find("[logging]"), "magnitude = -2\n");
    write(config(), text);
    const auto saved = load_settings({}, true);
    ASSERT_TRUE(saved.magnitude);
    EXPECT_EQ(saved.magnitude->gaia_g(), -2);
    EXPECT_EQ(saved.quantity, 4096);

    Overrides overrides;
    overrides.magnitude = "+3.25e0";
    overrides.quantity = "64";
    const auto effective = load_settings(overrides, true);
    ASSERT_TRUE(effective.magnitude);
    EXPECT_EQ(effective.magnitude->gaia_g(), 3.25);
    EXPECT_EQ(effective.quantity, 64);
    EXPECT_EQ(read(config()), text);
}

TEST_F(LaunchTest, MagnitudeWithoutSavedQuantityUsesDefaultOrCliCap)
{
    auto text = valid_config();
    text.replace(text.find("quantity = 4096"), 15, "magnitude = -0.75");
    write(config(), text);
    const auto saved = load_settings({}, true);
    ASSERT_TRUE(saved.magnitude);
    EXPECT_EQ(saved.magnitude->gaia_g(), -0.75);
    EXPECT_EQ(saved.quantity, 128000);

    Overrides overrides;
    overrides.quantity = "64";
    EXPECT_EQ(load_settings(overrides, true).quantity, 64);
    EXPECT_EQ(read(config()), text);
}

TEST_F(LaunchTest, RejectsInvalidMagnitudeUnlessTomlValueIsOverridden)
{
    Overrides overrides;
    overrides.magnitude = "-0.5";
    for (const auto* setting : {"nan", "-inf", "true", "'3.0'", "[1]"})
    {
        auto text = valid_config();
        text.insert(text.find("[logging]"),
                    std::string{"magnitude = "} + setting + '\n');
        write(config(), text);
        EXPECT_THROW((void)load_settings({}, true), std::runtime_error)
            << setting;
        const auto effective = load_settings(overrides, true);
        ASSERT_TRUE(effective.magnitude);
        EXPECT_EQ(effective.magnitude->gaia_g(), -0.5);
    }
    write(config(), valid_config());
    for (const auto* value :
         {"", "+", "+-1", "3x", "nan", "-inf", "1e999", " 3"})
    {
        overrides.magnitude = value;
        EXPECT_THROW((void)load_settings(overrides, true), std::runtime_error)
            << value;
    }
}
