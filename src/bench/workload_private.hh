#pragma once

#include "bench/workload.hh"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace msc::bench
{
    struct Arguments;
    [[nodiscard]] std::int64_t workload_count(std::string_view);
    [[nodiscard]] std::vector<std::int64_t> workload_counts(std::string_view);
    [[nodiscard]] Experiments parse_experiments(std::string_view);
    void validate_workload_arguments(const Arguments&);
    void plan_workload(Workload&, const Arguments&);
} // namespace msc::bench
