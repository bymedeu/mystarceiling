#pragma once

#include "bench/gpu.hh"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace msc::bench
{
    struct Arguments;

    enum class Experiment
    {
        concentrated,
        limiting_magnitude,
        resolution,
        twinkle_off,
        uniform_shape,
        uniform_shape_twinkle_off
    };

    struct Experiments
    {
        std::set<int> rays;
        std::set<Experiment> variants;
    };

    struct Workload
    {
        std::int64_t reference_count{1000000};
        std::vector<std::int64_t> counts;
        std::size_t memory_budget_bytes{};
        std::optional<std::int64_t> prediction_count;
        bool allow_extrapolation{};
        bool automatic{};
        bool config_consumed{};
        bool defaults_consumed{}; // Workload defaults beyond experiments.
        std::filesystem::path config_path;
        std::string reference_source, counts_source, budget_source;
        std::string prediction_source, extrapolation_source;
        std::vector<std::string> omissions;
        Experiments experiments;
    };

    [[nodiscard]] Workload default_workload();
    [[nodiscard]] Workload resolve_workload(const Arguments&);
    [[nodiscard]] std::int64_t coordinate_batch_count(const Workload&);
    // Explicit CPU/GL buffers for one count-dependent case; excludes RSS and
    // opaque driver data.
    [[nodiscard]] std::size_t planned_workload_bytes(std::int64_t);
    [[nodiscard]] Metadata workload_metadata(const Workload&);
} // namespace msc::bench
