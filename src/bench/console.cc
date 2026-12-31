#include "bench/console.hh"
#include "bench/comparison.hh"
#include "bench/console_table.hh"
#include "bench/gpu.hh"
#include "bench/model.hh"
#include "bench/owned_report.hh"

#include <benchmark/counter.h>
#include <benchmark/reporter.h>
#include <benchmark/statistics.h>
#include <benchmark/sysinfo.h>
#include <benchmark/types.h>

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <iomanip>
#include <ios>
#include <iterator>
#include <map>
#include <numeric>
#include <optional>
#include <span>
#include <sstream>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace msc::bench
{
    namespace
    {
        using Run = benchmark::BenchmarkReporter::Run;
        using Context = benchmark::BenchmarkReporter::Context;
        using Row = ConsoleRow;

        struct Case
        {
            std::string name;
            std::vector<const Run*> runs;
        };

        enum class Kind
        {
            cpu,
            render,
            passes,
            experiments,
            kernel,
            packing,
            setup,
            unknown
        };

        struct Family
        {
            std::string_view native;
            std::string_view label;
            Kind kind{Kind::unknown};
        };

        constexpr std::array families{
            Family{"cpu/startup/pack_instances", "Pack instances",
                   Kind::packing},
            Family{"renderer/startup/instance_buffer_setup",
                   "Instance buffer setup", Kind::setup},
            Family{"cpu/icrs_to_enu", "ICRS to ENU", Kind::cpu},
            Family{"cpu/scintillation_frame", "", Kind::cpu},
            Family{"cpu/scintillation_frame/30", "", Kind::cpu},
            Family{"cpu/scintillation_frame/60", "", Kind::cpu},
            Family{"gpu/production_render", "Normal render", Kind::render},
            Family{"gpu/production_render_passes", "Normal render",
                   Kind::passes},
            Family{"gpu/production_render_passes/rays", "", Kind::experiments},
            Family{"gpu/experiment_render_passes/twinkle_identity",
                   "Twinkle off", Kind::experiments},
            Family{"gpu/experiment_render_passes/flat_profile",
                   "Uniform star shape", Kind::experiments},
            Family{"gpu/experiment_render_passes/flat_profile_twinkle_identity",
                   "Uniform + twinkle off", Kind::experiments},
            Family{"gpu/render_workloads/render_passes/concentrated",
                   "Concentrated positions", Kind::experiments},
            Family{"gpu/render_workloads/render_passes/limitingmag2.5",
                   "Magnitude limit 2.5", Kind::experiments},
            Family{"gpu/render_workloads/render_passes/resolution", "1920x1080",
                   Kind::experiments},
            Family{"gpu/kernel/project_visibility", "Project + reject",
                   Kind::kernel},
            Family{"gpu/kernel/twinkle", "Per-star twinkle", Kind::kernel},
            Family{"gpu/kernel/magnitude_to_flux", "Magnitude to flux",
                   Kind::kernel},
            Family{"gpu/kernel/perceived_colour", "Colour adjustment",
                   Kind::kernel},
            Family{"gpu/kernel/vertex_light", "Combined star light",
                   Kind::kernel},
            Family{"gpu/kernel/core_halo", "Core + halo 1280x720",
                   Kind::kernel},
            Family{"gpu/kernel/rays", "", Kind::kernel}};

        const Family* family(const Run& run)
        {
            const auto found = std::ranges::find(
                families, run.run_name.function_name, &Family::native);
            return found == families.end() ? nullptr : &*found;
        }

        std::string plain(std::string text)
        {
            std::ranges::replace_if(
                text, [](unsigned char c) { return c < 32 || c == 127; }, ' ');
            return text;
        }

        std::string paint(const std::string& text, bool color,
                          std::string_view code)
        {
            return color ? "\033[" + std::string{code} + "m" + text + "\033[0m"
                         : text;
        }

        bool successful(const Run& run)
        {
            return run.skipped == benchmark::internal::NotSkipped;
        }

        std::vector<Case> cases(std::span<const Run> runs)
        {
            std::vector<Case> result;
            for (const auto& run : runs)
            {
                if (run.run_type != Run::RT_Iteration ||
                    run.run_name.function_name == "owned/star_replay")
                    continue;
                const auto name = run.run_name.str();
                const auto found = std::ranges::find(result, name, &Case::name);
                if (found == result.end())
                    result.push_back({name, {&run}});
                else
                    found->runs.push_back(&run);
            }
            return result;
        }

        std::optional<std::int64_t> quantity(const Metadata& metadata,
                                             const char* key)
        {
            const auto found = metadata.find(key);
            if (found == metadata.end())
                return std::nullopt;
            const auto& text = found->second;
            std::int64_t value{};
            const auto parsed =
                std::from_chars(text.data(), text.data() + text.size(), value);
            if (parsed.ec != std::errc{} ||
                parsed.ptr != text.data() + text.size() || value <= 0)
                return std::nullopt;
            return value;
        }

        AnalysisOptions analysis(const Metadata& metadata)
        {
            const auto allow = metadata.find("msc_allow_extrapolation");
            return {quantity(metadata, "msc_reference_count").value_or(0),
                    quantity(metadata, "msc_prediction_count"),
                    allow != metadata.end() && allow->second == "true"};
        }

        std::string number(double value)
        {
            if (!std::isfinite(value))
                return "--";
            std::ostringstream out;
            if (value != 0 && std::abs(value) < .0005)
                out << std::scientific << std::setprecision(3) << value;
            else
                out << std::fixed << std::setprecision(3) << value;
            return console_grouped_digits(out.str());
        }

        std::optional<double> counter(const Run& run, const std::string& key)
        {
            const auto found = run.counters.find(key);
            if (found == run.counters.end())
                return std::nullopt;
            const auto value = found->second.value;
            if (!std::isfinite(value) || value < 0)
                return std::nullopt;
            return value;
        }

        bool invalid_duration(double value, const std::string& key, bool rate,
                              bool packing)
        {
            if (!rate && key == "setup_completed_seconds_per_setup")
                return value == 0;
            if (!rate && packing)
                return key == "elapsed_seconds_per_operation" && value == 0;
            if (rate || key.ends_with("_seconds_per_operation"))
                return value == 0 || !std::isfinite(1 / value);
            return false;
        }

        std::vector<double> samples(const Case& item, const std::string& key,
                                    bool rate = false)
        {
            std::vector<double> result;
            for (const auto* run : item.runs)
            {
                if (!successful(*run))
                    return {}; // Failed repetition invalidates all metrics.
                const auto value = counter(*run, key);
                const bool packing =
                    family(*run) && family(*run)->kind == Kind::packing;
                if (!value || invalid_duration(*value, key, rate, packing))
                    return {}; // Incomplete metrics must not select a subset.
                const auto displayed = rate ? 1 / *value : *value;
                if (!std::isfinite(displayed))
                    return {};
                result.push_back(displayed);
            }
            return result;
        }

        std::string median(std::vector<double> values, double scale,
                           bool = false)
        {
            if (values.empty())
                return "--";
            std::ranges::sort(values);
            const auto mid = values.size() / 2;
            const auto value = values.size() % 2 == 0
                ? std::midpoint(values[mid - 1], values[mid])
                : values[mid];
            return number(value * scale);
        }

        std::string cv(const std::vector<double>& values)
        {
            if (values.size() < 2)
                return "--";
            const auto largest = *std::ranges::max_element(values);
            if (largest == 0)
                return "--";
            // Scaling preserves CV while avoiding squared-duration overflow.
            std::vector<double> scaled;
            std::ranges::transform(values, std::back_inserter(scaled),
                                   [largest](double v) { return v / largest; });
            const auto count = static_cast<double>(scaled.size());
            const auto mean =
                std::accumulate(scaled.begin(), scaled.end(), 0.0) / count;
            const auto squared = std::accumulate(
                scaled.begin(), scaled.end(), 0.0,
                [mean](double sum, double value)
                { return sum + (value - mean) * (value - mean); });
            return number(100 * std::sqrt(squared / (count - 1)) / mean);
        }

        std::size_t successes(const Case& item)
        {
            return static_cast<std::size_t>(std::ranges::count_if(
                item.runs, [](const Run* run) { return successful(*run); }));
        }

        std::string exposure_name(const Run& run)
        {
            const auto& native = run.run_name.function_name;
            const auto denominator = native == "cpu/scintillation_frame"
                ? run.run_name.args.substr(0, run.run_name.args.find('/'))
                : native.substr(native.rfind('/') + 1);
            return "Prepare twinkle 1/" + denominator + " s";
        }

        std::string short_name(const Run& run)
        {
            const auto* known = family(run);
            if (!known)
                return plain(run.run_name.str());
            if (!known->label.empty())
                return std::string{known->label};
            if (known->native == "gpu/production_render_passes/rays")
                return run.run_name.args.substr(run.run_name.args.find('/') +
                                                1) +
                    " light streaks";
            if (known->kind == Kind::cpu)
                return exposure_name(run);
            if (known->native == "gpu/kernel/rays")
                return run.run_name.args.substr(0,
                                                run.run_name.args.find('/')) +
                    " streak sum 1280x720";
            return plain(run.run_name.str());
        }

        std::string presentation_name(const Case& item)
        {
            auto name = short_name(*item.runs.front());
            if (!item.runs.front()->run_name.min_time.empty())
                name += "/" + item.runs.front()->run_name.min_time;
            const auto ok = successes(item);
            if (ok != item.runs.size())
                name += " [" +
                    std::string{ok == 0 ? "ERROR" : "PARTIAL ERROR"} + "; " +
                    std::to_string(ok) + '/' +
                    std::to_string(item.runs.size()) + " repetitions passed]";
            return plain(name);
        }

        std::string metric_cell(const Case& item, const std::string& key,
                                double scale, const Comparison* comparison,
                                bool rate = false)
        {
            const auto value = median(samples(item, key, rate), scale);
            return comparison
                ? comparison->cell(item.name, rate ? key + "/reciprocal" : key,
                                   value)
                : value;
        }

        Row cpu_summary(const Case& item, const Comparison* comparison)
        {
            const auto cpu = samples(item, "cpu_seconds_per_operation");
            const auto elapsed = samples(item, "elapsed_seconds_per_operation");
            return {
                presentation_name(item),
                metric_cell(item, "cpu_seconds_per_operation", 1e9, comparison),
                metric_cell(item, "elapsed_seconds_per_operation", 1e9,
                            comparison),
                metric_cell(item, "cpu_seconds_per_operation", 1, comparison,
                            true),
                metric_cell(item, "elapsed_seconds_per_operation", 1,
                            comparison, true),
                cv(cpu),
                cv(elapsed)};
        }

        Row summary(const Case& item, bool gpu, bool repeated,
                    const Comparison* comparison)
        {
            if (!gpu)
                return cpu_summary(item, comparison);
            const auto first = samples(item, "gpu_seconds_per_frame");
            const auto second =
                samples(item, "cpu_submission_seconds_per_frame");
            Row row{presentation_name(item),
                    metric_cell(item, "gpu_seconds_per_frame", 1e3, comparison),
                    metric_cell(item, "cpu_submission_seconds_per_frame", 1e6,
                                comparison)};
            if (repeated)
            {
                row.push_back(cv(first));
                row.push_back(cv(second));
            }
            return row;
        }

        std::size_t visible_width(std::string_view text)
        {
            std::size_t width{};
            bool escape{};
            for (const char c : text)
            {
                if (c == '\033')
                    escape = true;
                else if (escape)
                {
                    if (c == 'm')
                        escape = false;
                }
                else
                    ++width;
            }
            return width;
        }

        bool numeric_cell(std::string_view text)
        {
            if (text.starts_with('\033'))
                text.remove_prefix(text.find('m') + 1);
            return !text.empty() &&
                ((text.front() >= '0' && text.front() <= '9') ||
                 text.front() == '-');
        }

        std::size_t suffix_width(std::string_view text)
        {
            const auto start = text.find(" (");
            return start == std::string_view::npos
                ? 0
                : visible_width(text.substr(start));
        }

        void pad_comparison_suffixes(std::vector<Row>& rows)
        {
            for (std::size_t c = 1; c < rows.front().size(); ++c)
            {
                std::size_t suffix{};
                for (std::size_t r = 1; r < rows.size(); ++r)
                    if (numeric_cell(rows[r][c]))
                        suffix = std::max(suffix, suffix_width(rows[r][c]));
                if (suffix == 0)
                    continue;
                for (std::size_t r = 1; r < rows.size(); ++r)
                    if (numeric_cell(rows[r][c]))
                        rows[r][c].append(suffix - suffix_width(rows[r][c]),
                                          ' ');
            }
        }

        std::string aligned_cell(const std::string& text, std::size_t width,
                                 bool right)
        {
            const std::string padding(width - visible_width(text), ' ');
            return right && numeric_cell(text) ? padding + text
                                               : text + padding;
        }

        void table_row(std::ostringstream& out, const Row& row,
                       const std::vector<std::size_t>& widths, bool heading)
        {
            for (std::size_t i = 0; i < widths.size(); ++i)
            {
                const auto code = heading ? "1" : i == 0 ? "36" : "33";
                const auto marked = heading || i == 0 || i + 1 == widths.size();
                out << (i == 0 ? "  " : " | ")
                    << aligned_cell(paint(row[i],
                                          marked && !row[i].contains('\033'),
                                          code),
                                    widths[i], !heading && i != 0);
            }
            out << '\n';
        }

        std::vector<std::size_t> column_widths(const std::vector<Row>& rows)
        {
            std::vector<std::size_t> widths(rows.front().size());
            for (const auto& row : rows)
                for (std::size_t i = 0; i < row.size(); ++i)
                    widths[i] = std::max(widths[i], visible_width(row[i]));
            return widths;
        }

        void stacked(std::ostringstream& out, const std::vector<Row>& rows,
                     std::size_t first, std::size_t end)
        {
            for (std::size_t r = 1; r < rows.size(); ++r)
            {
                out << "  " << paint(rows[r][0], true, "36") << '\n';
                for (auto c = first; c < end; ++c)
                    out << "    " << rows[0][c] << ": " << rows[r][c] << '\n';
            }
        }

        void block(std::ostringstream& out, const std::vector<Row>& rows,
                   std::size_t first, std::size_t end)
        {
            std::vector<Row> selected;
            for (const auto& row : rows)
            {
                Row cells{row[0]};
                cells.insert(cells.end(), row.begin() + first,
                             row.begin() + end);
                selected.push_back(std::move(cells));
            }
            const auto widths = column_widths(selected);
            for (std::size_t r = 0; r < selected.size(); ++r)
                table_row(out, selected[r], widths, r == 0);
        }

        Row table_header(bool gpu, bool repeated)
        {
            if (!gpu)
                return {"Case",
                        "CPU ns/op",
                        "Elapsed ns/op",
                        "CPU ops/s",
                        "Elapsed ops/s",
                        "CPU time CV %",
                        "Elapsed time CV %"};
            Row header{"Case", "Total render (ms/frame)",
                       "CPU submission (us/frame)"};
            if (repeated)
                header.insert(header.end(),
                              {"Render time CV %", "Submission time CV %"});
            return header;
        }

        Row pass_summary(const Case& item, bool repeated,
                         const Comparison* comparison)
        {
            const std::array values{
                samples(item, "gpu_seconds_per_frame"),
                samples(item, "gpu_star_pass_seconds_per_frame"),
                samples(item, "gpu_display_pass_seconds_per_frame")};
            Row row{presentation_name(item)};
            for (const auto* key :
                 {"gpu_seconds_per_frame", "gpu_star_pass_seconds_per_frame",
                  "gpu_display_pass_seconds_per_frame"})
                row.push_back(metric_cell(item, key, 1e3, comparison));
            if (repeated)
                std::ranges::transform(values, std::back_inserter(row), cv);
            return row;
        }

        Row kernel_summary(const Case& item, const Comparison* comparison)
        {
            constexpr auto* key = "gpu_kernel_seconds_per_evaluation";
            std::vector<double> batches;
            for (const auto* run : item.runs)
            {
                const auto seconds = counter(*run, key);
                const auto operations = counter(*run, "operations_per_batch");
                if (!successful(*run) || !seconds || !operations)
                {
                    batches.clear();
                    break;
                }
                batches.push_back(*seconds * *operations);
            }
            return {presentation_name(item),
                    metric_cell(item, key, 1e9, comparison),
                    metric_cell(item, key, 1, comparison, true),
                    cv(samples(item, key)), median(batches, 1e3)};
        }

        Kind kind(const Case& item)
        {
            const auto* known = family(*item.runs.front());
            return known ? known->kind : Kind::unknown;
        }

        Kind metric_kind(const Case& item)
        {
            // Unknown families keep observed units without inferring their role
            // from a namespace prefix. Missing counters remain unavailable.
            for (const auto* run : item.runs)
            {
                if (run->counters.contains("gpu_kernel_seconds_per_evaluation"))
                    return Kind::kernel;
                if (run->counters.contains("gpu_star_pass_seconds_per_frame") ||
                    run->counters.contains(
                        "gpu_display_pass_seconds_per_frame"))
                    return Kind::passes;
                if (run->counters.contains("gpu_seconds_per_frame") ||
                    run->counters.contains("cpu_submission_seconds_per_frame"))
                    return Kind::render;
            }
            return Kind::cpu;
        }

        Row setup_summary(const Case& item, const Comparison* comparison)
        {
            constexpr auto* returned = "setup_return_seconds_per_setup";
            constexpr auto* completed = "setup_completed_seconds_per_setup";
            return {presentation_name(item),
                    metric_cell(item, returned, 1e3, comparison),
                    metric_cell(item, completed, 1e3, comparison),
                    cv(samples(item, returned)), cv(samples(item, completed))};
        }

        Row header(Kind type, bool repeated)
        {
            if (type == Kind::packing)
                return {"Case",          "CPU ns/star",  "Wall ns/star",
                        "CPU stars/s",   "Wall stars/s", "CPU time CV %",
                        "Wall time CV %"};
            if (type == Kind::setup)
                return {"Case", "Return wall ms/setup",
                        "Completed wall ms/setup", "Return time CV %",
                        "Completed time CV %"};
            if (type == Kind::kernel)
                return {"Case", "GPU ns/eval", "GPU eval/s", "GPU time CV %",
                        "Batch GPU ms"};
            if (type != Kind::passes && type != Kind::experiments)
                return table_header(type == Kind::render, repeated);
            Row row{"Case", "Total render (ms/frame)",
                    "Star rendering (ms/frame)",
                    "Final image conversion (ms/frame)"};
            if (repeated)
                row.insert(row.end(),
                           {"Render time CV %", "Star time CV %",
                            "Conversion time CV %"});
            return row;
        }

        Row row(const Case& item, Kind type, bool repeated,
                const Comparison* comparison)
        {
            if (type == Kind::setup)
                return setup_summary(item, comparison);
            if (type == Kind::kernel)
                return kernel_summary(item, comparison);
            if (type == Kind::passes || type == Kind::experiments)
                return pass_summary(item, repeated, comparison);
            return summary(item, type == Kind::render, repeated, comparison);
        }

        void metric_table(std::ostringstream& out,
                          const std::vector<const Case*>& selected, Kind type,
                          const Comparison* comparison, std::size_t width)
        {
            if (selected.empty())
                return;
            const auto repeated = std::ranges::any_of(
                selected, [](const Case* c) { return c->runs.size() > 1; });
            std::vector<Row> rows{header(type, repeated)};
            std::ranges::transform(
                selected, std::back_inserter(rows), [&](const Case* item)
                { return row(*item, type, repeated, comparison); });
            console_table(out, std::move(rows), width);
        }

        void fallback_tables(std::ostringstream& out,
                             const std::vector<const Case*>& selected,
                             const Comparison* comparison, std::size_t width)
        {
            for (const auto type :
                 {Kind::cpu, Kind::render, Kind::passes, Kind::kernel})
            {
                std::vector<const Case*> matched;
                std::ranges::copy_if(selected, std::back_inserter(matched),
                                     [type](const Case* item)
                                     { return metric_kind(*item) == type; });
                metric_table(out, matched, type, comparison, width);
            }
        }

        void section(std::ostringstream& out, const std::vector<Case>& groups,
                     Kind type, const Comparison* comparison, std::size_t width)
        {
            std::vector<const Case*> selected;
            for (const auto& item : groups)
                if (kind(item) == type)
                    selected.push_back(&item);
            if (selected.empty())
                return;
            const std::array titles{
                "CPU preparation",
                "Overall timing",
                "Stage timings",
                "Rendering experiments (optional stage timings)",
                "GPU calculation throughput (isolated kernels)",
                "CPU instance packing",
                "Instance buffer setup (host wall time)",
                "Other workloads"};
            console_heading(out, titles[static_cast<std::size_t>(type)]);
            if (type == Kind::unknown)
                fallback_tables(out, selected, comparison, width);
            else
                metric_table(out, selected, type, comparison, width);
        }

        void workload_sections(std::ostringstream& out,
                               const std::vector<Case>& groups,
                               const Comparison* comparison, std::size_t width)
        {
            section(out, groups, Kind::cpu, comparison, width);
            section(out, groups, Kind::packing, comparison, width);
            section(out, groups, Kind::setup, comparison, width);
            if (std::ranges::any_of(groups,
                                    [](const Case& item)
                                    {
                                        return kind(item) == Kind::render ||
                                            kind(item) == Kind::passes;
                                    }))
                out << '\n' << paint("Normal rendering", true, "1") << '\n';
            for (const auto type :
                 {Kind::render, Kind::passes, Kind::experiments, Kind::kernel,
                  Kind::unknown})
                section(out, groups, type, comparison, width);
        }

        void measurements(std::ostringstream& out,
                          const std::vector<Case>& groups,
                          const Comparison* comparison, std::size_t width)
        {
            std::map<std::int64_t, std::vector<Case>> counts;
            std::vector<Case> fixed;
            const auto coordinate_case = [](const Case& item)
            {
                return item.runs.front()->run_name.function_name ==
                    "cpu/icrs_to_enu";
            };
            // Historical coordinate sweeps retain their separate size groups.
            const auto coordinate_sweep =
                std::ranges::count_if(groups, coordinate_case) > 1;
            for (const auto& item : groups)
            {
                const auto workload = !coordinate_sweep && coordinate_case(item)
                    ? std::nullopt
                    : star_workload(*item.runs.front());
                if (workload)
                    counts[workload->count].push_back(item);
                else
                    fixed.push_back(item);
            }
            for (const auto& [count, selected] : counts)
            {
                out << '\n'
                    << paint("Count: " +
                                 console_grouped_digits(std::to_string(count)),
                             true, "1")
                    << '\n';
                workload_sections(out, selected, comparison, width);
            }
            if (!fixed.empty())
                out << '\n' << paint("Fixed workloads", true, "1") << '\n';
            workload_sections(out, fixed, comparison, width);
        }

        void result_summary(std::ostringstream& out,
                            const std::vector<Case>& groups)
        {
            if (groups.empty())
                return;
            std::size_t total{}, ok{};
            for (const auto& item : groups)
            {
                total += item.runs.size();
                ok += successes(item);
            }
            const auto count = groups.front().runs.size();
            const auto uniform =
                std::ranges::all_of(groups, [count](const Case& c)
                                    { return c.runs.size() == count; });
            out << "  Repetitions: "
                << (uniform ? std::to_string(count) + " per case"
                            : "vary by case")
                << "; ";
            if (ok == total)
                out << "all " << total << " measured repetitions passed";
            else
                out << "FAILED: " << ok << '/' << total
                    << " measured repetitions passed; failed case summaries "
                       "unavailable";
            out << " (" << groups.size() << " cases).\n";
        }

        std::string metric_name(const ScalingModel& model)
        {
            if (model.metric == "cpu_seconds_per_operation")
                return "CPU batch";
            if (model.metric == "elapsed_seconds_per_operation")
                return "Elapsed batch";
            if (model.metric == "gpu_seconds_per_frame")
                return "Total render";
            if (model.metric == "gpu_star_pass_seconds_per_frame")
                return "Star rendering";
            if (model.metric == "gpu_display_pass_seconds_per_frame")
                return "Final image conversion";
            if (model.metric == "cpu_submission_seconds_per_frame")
                return "CPU submission";
            return plain(model.metric);
        }

        Row prediction_row(const ScalingModel& model, std::int64_t target)
        {
            const auto available = model.predicted_seconds.has_value();
            auto status = available ? model.prediction_status : "unavailable";
            const auto& reason = model.prediction_reason.empty()
                ? model.reason
                : model.prediction_reason;
            if (!available && !reason.empty())
                status += ": " + plain(reason);
            return {plain(model.group + " / " + metric_name(model)),
                    console_grouped_digits(std::to_string(target)),
                    available ? number(*model.predicted_seconds * 1e3) : "--",
                    model.unit == "seconds_per_batch" ? "batch" : "frame",
                    plain(status)};
        }

        void predictions(std::ostringstream& out, std::span<const Run> runs,
                         const AnalysisOptions& options, std::size_t width)
        {
            if (!options.prediction_count)
                return;
            const auto models = scaling_models(runs, options);
            if (models.empty())
            {
                out << "\n  No scalable measurements; estimates unavailable.\n";
                return;
            }
            const auto batch_model = std::ranges::any_of(
                models, [](const ScalingModel& model)
                { return model.unit == "seconds_per_batch"; });
            out << '\n'
                << paint(batch_model ? "Estimated times (ms/batch or ms/frame)"
                                     : "Estimated times (ms/frame)",
                         true, "1")
                << '\n';
            std::vector<Row> rows{{"Family / metric", "Target N",
                                   "Estimated ms", "Basis", "Availability"}};
            std::ranges::transform(
                models, std::back_inserter(rows),
                [target = *options.prediction_count](const ScalingModel& model)
                { return prediction_row(model, target); });
            console_table(out, std::move(rows), width);
        }

        std::string identity(const Metadata& metadata, const char* key)
        {
            const auto found = metadata.find(key);
            return found == metadata.end() || found->second.empty()
                ? "unavailable"
                : plain(found->second);
        }

        std::string selected_counts(std::string_view values)
        {
            std::string result;
            while (!values.empty())
            {
                const auto end = values.find(',');
                if (!result.empty())
                    result += ", ";
                result +=
                    console_grouped_digits(std::string{values.substr(0, end)});
                if (end == std::string_view::npos)
                    break;
                values.remove_prefix(end + 1);
            }
            return result;
        }

        void context(std::ostringstream& out, const Metadata& metadata,
                     std::span<const Run> runs)
        {
            const auto gpu = std::ranges::any_of(
                runs, [](const Run& run)
                { return run.run_name.function_name.starts_with("gpu/"); });
            out << "  Build: " << identity(metadata, "msc_build_type") << '\n'
                << "  Compiler: " << identity(metadata, "msc_compiler") << '\n'
                << "  CPU: " << identity(metadata, "msc_cpu_model") << '\n'
                << "  GPU: "
                << (gpu ? identity(metadata, "gl_renderer") : "not used")
                << '\n';
            if (const auto found = metadata.find("msc_workload_counts");
                found != metadata.end())
                out << "  Selected counts: " << selected_counts(found->second)
                    << '\n';
            if (const auto batch =
                    quantity(metadata, "msc_coordinate_batch_count");
                batch &&
                std::ranges::any_of(runs,
                                    [](const Run& run)
                                    {
                                        return run.run_name.function_name ==
                                            "cpu/icrs_to_enu";
                                    }))
                out << "  ICRS to ENU batch: "
                    << console_grouped_digits(std::to_string(*batch))
                    << " conversions, "
                    << console_grouped_digits(
                           identity(metadata, "msc_coordinate_planned_bytes"))
                    << " planned bytes\n";
        }

        void append_token(std::string& result, std::string_view token,
                          std::size_t width, std::size_t& column)
        {
            bool escape{};
            for (const char c : token)
            {
                if (!escape && c != '\033' && column == width)
                {
                    result += '\n';
                    column = 0;
                }
                result += c;
                if (c == '\033')
                    escape = true;
                else if (escape)
                    escape = c != 'm';
                else
                    ++column;
            }
        }

        std::string wrapped(std::string_view text, std::size_t width)
        {
            std::string result;
            std::size_t column{}, spaces{};
            while (!text.empty())
            {
                const auto end = text.find_first_of(" \n");
                const auto token = text.substr(0, end);
                if (column && column + spaces + visible_width(token) > width)
                {
                    result += '\n';
                    column = spaces = 0;
                }
                result.append(spaces, ' ');
                column += spaces;
                append_token(result, token, width, column);
                spaces = 0;
                if (end == std::string_view::npos)
                    break;
                if (text[end] == '\n')
                {
                    result += '\n';
                    column = 0;
                }
                else
                    ++spaces;
                text.remove_prefix(end + 1);
            }
            return result;
        }

        void errors(std::ostringstream& out, std::span<const Run> runs,
                    bool color)
        {
            for (const auto& run : runs)
            {
                if (successful(run))
                    continue;
                const auto severity =
                    run.skipped == benchmark::internal::SkippedWithError
                    ? "ERROR"
                    : "SKIPPED";
                out << paint(severity, color, "31") << ": "
                    << plain(run.benchmark_name());
                if (run.repetition_index >= 0)
                    out << " repetition " << run.repetition_index + 1;
                out << ": " << plain(run.skip_message) << '\n';
            }
        }
    } // namespace

    std::string console_grouped_digits(std::string text)
    {
        const auto end = text.find_first_of(".eE");
        const auto digits = end == std::string::npos ? text.size() : end;
        const std::size_t start = !text.empty() && text.front() == '-' ? 1 : 0;
        for (auto position = digits; position > start + 3;)
        {
            position -= 3;
            text.insert(position, " ");
        }
        return text;
    }

    void console_table(std::ostringstream& out, std::vector<ConsoleRow> rows,
                       std::size_t width)
    {
        pad_comparison_suffixes(rows);
        const auto widths = column_widths(rows);
        for (std::size_t first = 1; first < widths.size();)
        {
            auto end = first;
            auto used = widths[0] + 2;
            while (end < widths.size() && used + widths[end] + 3 <= width)
                used += widths[end++] + 3;
            if (end == first)
                stacked(out, rows, first, ++end);
            else
                block(out, rows, first, end);
            first = end;
            if (first < widths.size())
                out << '\n';
        }
    }

    void console_heading(std::ostringstream& out, std::string_view title)
    {
        out << '\n' << paint(std::string{title}, true, "1") << '\n';
    }

    std::string format_console(std::span<const Run> runs,
                               const Metadata& metadata,
                               const AnalysisOptions& supplied,
                               const Comparison* comparison, int width)
    {
        width = width > 0 ? width : 80;
        std::ostringstream out;
        out << paint("MSC benchmarks", true, "1") << '\n';
        context(out, metadata, runs);
        out << "  See msc_bench legend for metrics, cases and comparison.\n";
        const auto options =
            supplied.reference_count > 0 || supplied.prediction_count
            ? supplied
            : analysis(metadata);
        const auto groups = cases(runs);
        const auto owned = owned_console(runs, comparison, width);
        out << owned;
        if (!owned.empty() && !groups.empty())
            out << '\n' << paint("Component diagnostics", true, "1") << '\n';
        measurements(out, groups, comparison, width);
        if (groups.empty() && owned.empty())
            out << "No measurements recorded.\n";
        predictions(out, runs, options, width);
        if (comparison)
            out << comparison->notes();
        errors(out, runs, true);
        return wrapped(out.str(), width);
    }

    std::string format_diagnostics(std::span<const Run> runs,
                                   const Context* measured)
    {
        std::ostringstream out;
        if (measured &&
            measured->cpu_info.scaling == benchmark::CPUInfo::ENABLED)
            out << "Warning: CPU scaling enabled; timings may be noisy.\n";
        if (measured &&
            measured->sys_info.ASLRStatus ==
                benchmark::SystemInfo::ASLR::ENABLED)
            out << "Warning: ASLR enabled; results may contain unreproducible "
                   "noise.\n";
#ifndef NDEBUG
        out << "Warning: Debug build; timings are correctness checks, not "
               "performance evidence.\n";
#endif
        if (runs.empty())
            out << "Error: no benchmark measurements recorded.\n";
        if (std::ranges::any_of(runs, [](const Run& run)
                                { return !successful(run); }))
            result_summary(out, cases(runs));
        errors(out, runs, false);
        return out.str();
    }
} // namespace msc::bench
