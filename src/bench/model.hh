#pragma once

#include <benchmark/reporter.h>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace msc::bench
{
    struct AnalysisOptions
    {
        std::int64_t reference_count{};
        std::optional<std::int64_t> prediction_count;
        bool allow_extrapolation{};
    };

    struct StarWorkload
    {
        std::int64_t count{};
        std::string group;
    };

    struct ScalingModel
    {
        std::string group;
        std::string family;
        std::string metric;
        std::string unit;
        std::string kind;
        std::string status;
        std::string reason;
        double intercept_seconds{};
        double slope_seconds_per_star{};
        std::int64_t min_count{};
        std::int64_t max_count{};
        std::vector<std::int64_t> sample_counts;
        std::size_t validation_points{};
        std::optional<double> max_relative_validation_error;
        std::optional<double> predicted_seconds;
        std::string prediction_status;
        std::string prediction_reason;
    };

    [[nodiscard]] std::optional<StarWorkload>
    star_workload(const benchmark::BenchmarkReporter::Run&);
    [[nodiscard]] std::vector<ScalingModel>
    scaling_models(std::span<const benchmark::BenchmarkReporter::Run>,
                   const AnalysisOptions&);
    [[nodiscard]] std::string
    scaling_json(std::span<const benchmark::BenchmarkReporter::Run>,
                 const AnalysisOptions&);
} // namespace msc::bench
