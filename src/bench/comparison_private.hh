#pragma once

#include <map>
#include <nlohmann/json.hpp>
#include <string>
#include <vector>

namespace msc::bench::comparison
{
    using Json = nlohmann::json;
    using Cases = std::map<std::string, std::vector<Json>>;
    [[nodiscard]] Json read_report(const std::string&);
    [[nodiscard]] Cases cases(const Json&);
    [[nodiscard]] Json compare_case(const std::string& name,
                                    const std::vector<Json>& old_rows,
                                    const std::vector<Json>& new_rows,
                                    const Json& old_context,
                                    const Json& new_context);
} // namespace msc::bench::comparison
