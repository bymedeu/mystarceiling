#pragma once

#include <filesystem>
#include <nlohmann/json.hpp>
#include <optional>
#include <string>
#include <string_view>

namespace msc::bench
{
    struct Baseline
    {
        std::filesystem::path path;
        std::string contents;
        std::string crc32_hex;
    };

    struct Comparison
    {
        nlohmann::json document;
        [[nodiscard]] std::string cell(std::string_view native_case,
                                       std::string_view metric,
                                       const std::string& value) const;
        [[nodiscard]] std::string notes() const;
    };

    // Snapshot and validate before preparing outputs or running any cases.
    [[nodiscard]] Baseline load_baseline(const std::filesystem::path&);
    // Missing files skip comparison; existing invalid/unreadable files fail.
    [[nodiscard]] std::optional<Baseline>
    load_existing_baseline(const std::filesystem::path&);
    [[nodiscard]] Comparison compare_reports(const Baseline&,
                                             const std::string& current_json,
                                             double neutral_percent = 2);
    [[nodiscard]] std::string delta_colour(double change_percent,
                                           bool higher_is_better,
                                           double neutral_percent = 2);
} // namespace msc::bench
