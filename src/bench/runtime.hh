#pragma once

#include "bench/gpu.hh"

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace msc::bench
{
    struct Arguments;
    struct Runtime
    {
        std::vector<std::string> forwarded;
        Metadata metadata;
        Metadata custom_context;
        std::optional<std::filesystem::path> baseline;
        double comparison_threshold_percent{2};
        int console_width{80};
        bool config_consumed{};
        std::filesystem::path config_path;
    };

    // Resolve consumed defaults once, validate them, then pin canonical flags
    // after user flags so framework environment parsing cannot change them.
    [[nodiscard]] int terminal_console_width();
    [[nodiscard]] Runtime resolve_runtime(const Arguments&);
} // namespace msc::bench
