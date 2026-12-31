#pragma once

#include "bench/owned.hh"
#include "bench/owned_memory_private.hh"

#include <nlohmann/json.hpp>

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace msc::bench::owned_detail
{
    inline constexpr std::string_view worker_variable =
        "MSC_OWNED_WORKER_REQUEST_JSON";
    inline constexpr std::size_t request_limit = 16384;
    inline constexpr std::size_t response_limit = 1048576;
    inline constexpr std::size_t diagnostics_limit = 65536;
    struct ChildOutput
    {
        std::string output;
        std::string diagnostics;
        bool diagnostics_truncated{};
        int status{};
        int pid{};
        ResidentSampler sampler;
    };
    [[nodiscard]] std::string role_name(OwnedRole);
    [[nodiscard]] nlohmann::json parse_protocol(std::string_view,
                                                std::size_t limit);
    [[nodiscard]] std::string encode_request(const OwnedRequest&);
    [[nodiscard]] OwnedRequest decode_request(std::string_view);
    void validate_response(const nlohmann::json&, const OwnedRequest&);
    [[nodiscard]] std::vector<std::string>
    worker_environment(const std::string& request);
    [[nodiscard]] ChildOutput execute_worker(const std::filesystem::path&,
                                             const std::string& request,
                                             bool memory);
} // namespace msc::bench::owned_detail
