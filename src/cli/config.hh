#pragma once

#include <cstddef>
#include <filesystem>
#include <mystarceiling/core/astronomy/stellar_measurements.hh>
#include <mystarceiling/core/time/playback_clock.hh>
#include <mystarceiling/render/appearance_trial.hh>
#include <optional>
#include <string>

namespace msc::cli
{
    inline constexpr std::size_t default_catalogue_count = 128000;
    inline constexpr core::time::PlaybackSettings default_view_playback{
        .paused = false};

    struct Settings
    {
        std::filesystem::path catalogue;
        std::size_t quantity{default_catalogue_count};
        std::filesystem::path log_file;
        std::string log_level{"warning"};
        std::filesystem::path gaia{};
        std::filesystem::path hipparcos{};
        std::size_t capacity{default_catalogue_count};
        std::filesystem::path config_file{};
        std::optional<std::string> location{};
        std::optional<std::string> time{};
        std::optional<std::string> timezone{};
        core::time::PlaybackSettings playback{default_view_playback};
        render::PlaybackKeys playback_keys{};
        std::optional<core::astronomy::ApparentMagnitude> magnitude{};
    };

    struct Overrides
    {
        std::optional<std::string> config;
        std::optional<std::string> catalogue;
        std::optional<std::string> quantity;
        std::optional<std::string> log_file;
        std::optional<std::string> log_level;
        std::optional<std::string> gaia;
        std::optional<std::string> hipparcos;
        std::optional<std::string> capacity;
        std::optional<std::string> location;
        std::optional<std::string> time;
        std::optional<std::string> timezone;
        std::optional<std::string> time_paused;
        std::optional<std::string> time_speed;
        std::optional<std::string> magnitude;
    };

    [[nodiscard]] Settings load_settings(const Overrides& overrides,
                                         bool viewing = false);
    [[nodiscard]] std::filesystem::path place_catalogue_path();

    // Resolves the config location without opening or creating a file.
    [[nodiscard]] std::filesystem::path
    configuration_path(const std::optional<std::string>& override_path);
} // namespace msc::cli
