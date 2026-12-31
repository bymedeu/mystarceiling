#pragma once

#include <nlohmann/json.hpp>

#include <cstdint>
#include <string>
#include <vector>

namespace msc::bench::owned_comparison
{
    using Json = nlohmann::json;
    [[nodiscard]] bool valid_worker(const Json&, const Json&, const Json&,
                                    std::uint64_t);
    [[nodiscard]] bool valid_contract(const Json&, std::uint64_t);
    [[nodiscard]] bool valid_memory(const Json&, const Json&);
    [[nodiscard]] std::string evidence_reason(const std::string&,
                                              const std::vector<Json>&,
                                              const Json& report);
    [[nodiscard]] Json cohort(const std::string&, const Json& report);
    [[nodiscard]] std::string context_reason(const Json&, const Json&);
    [[nodiscard]] Json metrics(const std::vector<Json>&,
                               const std::vector<Json>&,
                               const std::string& reason);
} // namespace msc::bench::owned_comparison
