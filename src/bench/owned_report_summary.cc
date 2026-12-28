#include "bench/comparison.hh"
#include "bench/console_table.hh"
#include "bench/owned_report.hh"

#include <benchmark/counter.h>
#include <benchmark/reporter.h>
#include <benchmark/statistics.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <iomanip>
#include <ios>
#include <iterator>
#include <map>
#include <numeric>
#include <span>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

namespace msc::bench
{
    namespace
    {
        using Run = benchmark::BenchmarkReporter::Run;
        using Runs = std::vector<const Run*>;
        struct Metric
        {
            const char* key{};
            const char* label{};
            double scale{1};
        };
        constexpr double mib = 1.0 / (1024 * 1024);
        constexpr Metric selection[]{
            {"owned_selection_wall_seconds", "Elapsed", 1000},
            {"owned_selection_cpu_seconds", "Calling-thread CPU", 1000}};
        constexpr Metric first_frame[]{
            {"owned_render_prepare_first_frame_seconds",
             "Prepare + first completed frame", 1000}};
        constexpr Metric warm_frames[]{
            {"owned_warm_frame_mean_seconds", "Completed warm frames", 1000}};
        constexpr Metric linked[]{{"owned_selection_to_first_frame_seconds",
                                   "Selection to first completed frame", 1000}};
        constexpr Metric memory[]{
            {"owned_rss_baseline_bytes", "Before loading", mib},
            {"owned_rss_loaded_bytes", "Catalogue loaded", mib},
            {"owned_rss_selected_bytes", "After selection", mib},
            {"owned_rss_ready_bytes", "First frame ready", mib},
            {"owned_rss_steady_bytes", "After warmed frames", mib},
            {"owned_scoped_peak_bytes", "Peak during replay", mib}};

        enum class FootprintUnit
        {
            ratio,
            bytes,
            buffer
        };

        std::string number(double value, int precision = 3)
        {
            std::ostringstream result;
            result << std::fixed << std::setprecision(precision) << value;
            return console_grouped_digits(result.str());
        }

        std::vector<double> samples(const Runs& runs, const char* key)
        {
            std::vector<double> result;
            for (const auto* run : runs)
            {
                const auto found = run->counters.find(key);
                if (run->skipped != benchmark::internal::NotSkipped ||
                    found == run->counters.end() ||
                    !std::isfinite(found->second.value) ||
                    found->second.value < 0)
                    return {};
                result.push_back(found->second.value);
            }
            std::ranges::sort(result);
            return result;
        }

        double median(const std::vector<double>& values)
        {
            const auto middle = values.size() / 2;
            return values.size() % 2
                ? values[middle]
                : std::midpoint(values[middle - 1], values[middle]);
        }

        std::string cv(const std::vector<double>& values)
        {
            if (values.size() < 2)
                return "--";
            const auto mean =
                std::accumulate(values.begin(), values.end(), 0.0) /
                static_cast<double>(values.size());
            if (mean == 0)
                return "--";
            const auto squares = std::accumulate(
                values.begin(), values.end(), 0.0,
                [mean](double sum, double value)
                { return sum + (value - mean) * (value - mean); });
            return number(
                100 *
                std::sqrt(squares / static_cast<double>(values.size() - 1)) /
                mean);
        }

        ConsoleRow metric_row(const Runs& runs, const Metric& item,
                              const Comparison* comparison)
        {
            const auto values = samples(runs, item.key);
            if (values.empty())
                return {item.label, "--", "--", "--", "--"};
            auto value = number(median(values) * item.scale);
            if (comparison)
                value = comparison->cell(runs.front()->run_name.str(), item.key,
                                         value);
            return {item.label, std::move(value),
                    number(values.front() * item.scale),
                    number(values.back() * item.scale), cv(values)};
        }

        void metric_table(std::ostringstream& out, const Runs& runs,
                          std::span<const Metric> metrics,
                          const std::string& unit, const Comparison* comparison,
                          std::size_t width)
        {
            const auto suffix = " (" + unit + ")";
            std::vector<ConsoleRow> rows{{"Metric", "Median" + suffix,
                                          "Min" + suffix, "Max" + suffix,
                                          "CV %"}};
            std::ranges::transform(
                metrics, std::back_inserter(rows), [&](const Metric& item)
                { return metric_row(runs, item, comparison); });
            console_table(out, std::move(rows), width);
        }

        void timing_tables(std::ostringstream& out, const Runs& runs,
                           const Comparison* comparison, std::size_t width)
        {
            console_heading(out, "Selection");
            metric_table(out, runs, selection, "ms", comparison, width);
            console_heading(out, "Rendering");
            metric_table(out, runs, first_frame, "ms", comparison, width);
            out << '\n';
            metric_table(out, runs, warm_frames, "ms/frame", comparison, width);
            console_heading(out, "Selection to first frame");
            metric_table(out, runs, linked, "ms", comparison, width);
        }

        std::string footprint_cell(const Runs& runs, const char* key,
                                   FootprintUnit unit,
                                   const Comparison* comparison)
        {
            const auto values = samples(runs, key);
            if (values.empty())
                return "--";
            const auto middle = median(values);
            auto value = unit == FootprintUnit::ratio ? number(middle)
                : unit == FootprintUnit::buffer && middle * mib >= 1
                ? number(middle * mib) + " MiB"
                : number(middle, 0) + " B";
            if (values.front() != values.back())
                value += " [varies]";
            if (comparison)
                return comparison->cell(runs.front()->run_name.str(), key,
                                        value);
            return value;
        }

        void footprint_table(std::ostringstream& out, const Runs& runs,
                             const Comparison* comparison, std::size_t width)
        {
            using enum FootprintUnit;
            const auto cell = [&](const char* key, FootprintUnit unit = ratio)
            { return footprint_cell(runs, key, unit, comparison); };
            console_heading(out, "Declared data footprint");
            console_table(
                out,
                {{"Metric", "Total", "B/loaded star", "B/retained star"},
                 {"Input file", cell("owned_input_file_bytes", bytes),
                  cell("owned_input_bytes_per_loaded_star"), "--"},
                 {"Scene capacity", cell("owned_scene_reserved_bytes", buffer),
                  cell("owned_scene_bytes_per_loaded_star"),
                  cell("owned_scene_bytes_per_retained_star")},
                 {"Upload payload", cell("owned_upload_payload_bytes", buffer),
                  "--", cell("owned_upload_bytes_per_retained_star")}},
                width);
        }

        void summary(std::ostringstream& out, std::int64_t count,
                     const Runs& runs, const Comparison* comparison,
                     std::size_t width)
        {
            const auto retained = samples(runs, "owned_retained_count");
            const auto k = retained.empty()
                ? "--"
                : console_grouped_digits(std::to_string(
                      static_cast<std::int64_t>(median(retained))));
            console_heading(out,
                            "Stars only | N " +
                                console_grouped_digits(std::to_string(count)) +
                                " | retained/submitted K " + k);
            out << "  " << runs.size()
                << " timing repetitions; paired memory replays\n";
            timing_tables(out, runs, comparison, width);
            console_heading(out, "Observed process RAM");
            metric_table(out, runs, memory, "MiB", comparison, width);
            footprint_table(out, runs, comparison, width);
        }
    } // namespace

    std::string owned_console(std::span<const Run> runs,
                              const Comparison* comparison, int width)
    {
        std::map<std::int64_t, Runs> counts;
        for (const auto& run : runs)
            if (run.run_type == Run::RT_Iteration &&
                run.run_name.function_name == "owned/star_replay")
            {
                const auto found = run.counters.find("owned_count");
                if (found != run.counters.end())
                    counts[static_cast<std::int64_t>(found->second.value)]
                        .push_back(&run);
            }
        std::ostringstream result;
        for (const auto& [count, selected] : counts)
            summary(result, count, selected, comparison,
                    width > 0 ? width : 80);
        return result.str();
    }
} // namespace msc::bench
