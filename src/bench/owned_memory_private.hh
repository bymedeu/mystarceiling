#pragma once

#include <nlohmann/json.hpp>

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace msc::bench::owned_detail
{
    inline constexpr std::size_t sample_limit = 4096;
    inline constexpr std::uint64_t sample_interval_ns = 10000000;
    struct ResidentRead
    {
        std::optional<std::uint64_t> bytes;
        std::string reason;
    };
    struct ResidentSample
    {
        std::uint64_t begin_ns{};
        std::uint64_t end_ns{};
        ResidentRead resident;
    };
    struct ResidentSampler
    {
        std::vector<ResidentSample> samples;
        std::uint64_t opportunities{};
        std::uint64_t next_ns{};
        void observe(int pid);
        [[nodiscard]] nlohmann::json finish(std::uint64_t begin_ns,
                                            std::uint64_t end_ns) const;
    };
    [[nodiscard]] std::uint64_t monotonic_ns();
    [[nodiscard]] ResidentRead parse_proc_kib(std::string_view,
                                              std::string_view field);
    [[nodiscard]] ResidentRead read_resident(const std::filesystem::path&,
                                             std::string_view field);
    [[nodiscard]] std::string reset_peak(const std::filesystem::path&);
    [[nodiscard]] ResidentRead scoped_peak(std::string_view reset_failure,
                                           const std::filesystem::path& status);
    [[nodiscard]] nlohmann::json resident_json(const ResidentRead&,
                                               std::string_view method);
} // namespace msc::bench::owned_detail
