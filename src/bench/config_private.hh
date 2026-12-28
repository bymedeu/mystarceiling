#pragma once

#include <algorithm>
#include <initializer_list>
#include <stdexcept>
#include <string>
#include <string_view>
#include <toml.hpp>

namespace msc::bench
{
    inline void
    benchmark_config_keys(const toml::table& table, std::string_view scope,
                          std::initializer_list<std::string_view> allowed)
    {
        for (const auto& [key, node] : table)
            if (std::ranges::find(allowed, key.str()) == allowed.end())
                throw std::runtime_error("Unknown benchmark " +
                                         std::string{scope} +
                                         " setting: " + std::string{key.str()});
    }

    inline const toml::table& benchmark_config_table(const toml::table& root)
    {
        const auto* table = root["benchmarks"].as_table();
        if (!table)
            throw std::runtime_error("Missing or wrong type: [benchmarks]");
        benchmark_config_keys(*table, "",
                              {"formats", "json_output", "reference_count",
                               "counts", "memory_budget_mib", "framework",
                               "predict", "allow_extrapolation", "compare",
                               "compare_threshold_percent", "console_width",
                               "experiments"});
        if (const auto* framework = (*table)["framework"].as_table())
            benchmark_config_keys(*framework, "framework",
                                  {"min_time", "min_warmup_time", "repetitions",
                                   "filter", "enable_random_interleaving",
                                   "dry_run", "time_unit", "perf_counters",
                                   "context", "verbosity"});
        return *table;
    }
} // namespace msc::bench
