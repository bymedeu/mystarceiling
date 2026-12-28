#pragma once

#include <nlohmann/json.hpp>

#include <string>
#include <vector>

namespace msc::bench
{
    [[nodiscard]] nlohmann::json
    compare_owned_case(const std::string&, const std::vector<nlohmann::json>&,
                       const std::vector<nlohmann::json>&,
                       const nlohmann::json& old_report,
                       const nlohmann::json& new_report);
} // namespace msc::bench
