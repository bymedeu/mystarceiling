#pragma once

#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace msc::bench
{
    struct Formats
    {
        bool console{};
        bool json{};
        bool disabled{};
        bool operator==(const Formats&) const = default;
    };

    struct Arguments
    {
        std::optional<std::string> formats;
        std::optional<std::string> destination;
        std::optional<std::string> config;
        std::optional<std::string> reference;
        std::optional<std::string> counts;
        std::optional<std::string> memory_budget_mib;
        std::optional<std::string> prediction;
        std::optional<std::string> extrapolation;
        std::optional<std::string> experiments;
        std::optional<std::string> comparison;
        std::optional<std::string> comparison_threshold;
        std::optional<std::string> console_width;
        std::vector<std::string> forwarded;
        std::vector<std::string> original;
        std::string invoked_as;
        bool defaults_consumed{}; // Internal: another resolver opened this
                                  // config.
        bool legend{};
        bool help{};
        bool version{};
        bool list{};
    };

    struct Output
    {
        Formats formats;
        std::string destination;
        std::filesystem::path config_path;
        bool disabled{};
        bool config_consumed{};
        bool formats_from_config{};
        bool destination_from_config{};
        std::string formats_source, destination_source;
        std::vector<std::filesystem::path> protected_inputs;
    };

    [[nodiscard]] Formats parse_formats(const std::string&);
    [[nodiscard]] Arguments parse_arguments(std::span<const std::string>);
    void validate_forwarded_flags(const std::vector<std::string>&);
    [[nodiscard]] int parse_console_width(const std::string&);
    [[nodiscard]] Output resolve_output(const Arguments&);
    void
    validate_output_path(const Output&, const std::filesystem::path& executable,
                         std::span<const std::filesystem::path> inputs = {});
} // namespace msc::bench
