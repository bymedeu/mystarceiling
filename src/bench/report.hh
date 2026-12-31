#pragma once

#include "bench/comparison.hh"
#include "bench/gpu.hh"
#include "bench/model.hh"
#include "bench/options.hh"
#include "bench/owned.hh"

#include <benchmark/reporter.h>

#include <filesystem>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace msc::bench
{
    class Progress;

    // Capture upstream runs without formatting or I/O while cases execute.
    class Report final : public benchmark::BenchmarkReporter
    {
    public:
        void observe(Progress& progress)
        {
            progress_ = &progress;
        }
        void set_analysis(AnalysisOptions options)
        {
            analysis_ = options;
        }
        void set_comparison(Baseline baseline, double threshold_percent)
        {
            baseline_ = std::move(baseline);
            comparison_threshold_ = threshold_percent;
        }
        void set_comparison_skipped(std::filesystem::path path)
        {
            missing_baseline_ = std::move(path);
        }
        void set_metadata(Metadata metadata, Metadata custom_context = {})
        {
            metadata_ = std::move(metadata);
            custom_context_ = std::move(custom_context);
        }
        void set_owned_records(OwnedRecords records)
        {
            owned_ = std::move(records);
        }
        bool ReportContext(const Context&) override;
        void ReportRuns(const std::vector<Run>&) override;
        [[nodiscard]] bool failed() const;
        [[nodiscard]] std::string json() const;
        [[nodiscard]] std::string console(const Metadata& = {},
                                          int width = 80) const;
        [[nodiscard]] std::string diagnostics() const;

    private:
        [[nodiscard]] std::string native_json() const;
        std::optional<Baseline> baseline_;
        std::optional<std::filesystem::path> missing_baseline_;
        std::optional<Metadata> metadata_;
        Metadata custom_context_;
        double comparison_threshold_{2};
        AnalysisOptions analysis_;
        OwnedRecords owned_;
        Progress* progress_{};
        std::optional<Context> context_;
        std::vector<Run> runs_;
    };

    void prepare_output(const Output&, const std::string& executable);
    void publish(const Output&, const std::string& json,
                 const std::string& console, const std::string& executable);
    [[nodiscard]] Metadata build_metadata();
} // namespace msc::bench
