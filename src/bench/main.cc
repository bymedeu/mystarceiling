#include "bench/cases.hh"
#include "bench/comparison.hh"
#include "bench/gpu.hh"
#include "bench/invocation.hh"
#include "bench/legend.hh"
#include "bench/model.hh"
#include "bench/options.hh"
#include "bench/owned.hh"
#include "bench/progress.hh"
#include "bench/report.hh"
#include "bench/runtime.hh"
#include "bench/selection.hh"
#include "bench/workload.hh"

#include <benchmark/benchmark_api.h>
#include <benchmark/reporter.h>

#include <algorithm>
#include <exception>
#include <filesystem>
#include <iostream>
#include <iterator>
#include <optional>
#include <ostream>
#include <sstream>
#include <string>
#include <unistd.h>
#include <utility>
#include <vector>

namespace
{
    bool initialize(std::vector<std::string> arguments,
                    const std::string& executable)
    {
        arguments.insert(arguments.begin(), executable);
        // The adapter owns destinations and retains every repetition even when
        // upstream aggregate-display flags were supplied. Ignore environment
        // output defaults and normalize upstream colour even for an empty env;
        // human colour is owned solely by the MSC console formatter.
        arguments.insert(arguments.end(),
                         {"--benchmark_out=", "--benchmark_format=console",
                          "--benchmark_out_format=json",
                          "--benchmark_color=false",
                          "--benchmark_report_aggregates_only=false",
                          "--benchmark_display_aggregates_only=false"});
        std::vector<char*> pointers;
        std::ranges::transform(arguments, std::back_inserter(pointers),
                               [](auto& value) { return value.data(); });
        auto count = static_cast<int>(pointers.size());
        pointers.push_back(nullptr);
        benchmark::Initialize(&count, pointers.data());
        benchmark::BenchmarkReporter::Context::executable_name =
            executable.c_str();
        return !benchmark::ReportUnrecognizedArguments(count, pointers.data());
    }

    void measure(msc::bench::Report& report, msc::bench::Metadata& metadata,
                 const msc::bench::Workload& workload,
                 std::ostream& framework_diagnostics,
                 msc::bench::OwnedRecords& owned)
    {
        msc::bench::Progress progress{std::cerr, isatty(STDERR_FILENO) != 0};
        msc::bench::register_cases(metadata, workload, &progress, &owned);
        std::ostringstream selection_diagnostics;
        const auto selected =
            msc::bench::selected_case_count(selection_diagnostics);
        if (selected > 0)
        {
            progress.start(selected);
            report.observe(progress);
            benchmark::RunSpecifiedBenchmarks(&report);
            progress.finish(!report.failed());
        }
        else
            framework_diagnostics << selection_diagnostics.str();
        progress.add_metadata(metadata);
    }

    int run(const msc::bench::Output& output, const std::string& executable,
            msc::bench::Metadata& metadata,
            const msc::bench::Workload& workload,
            const msc::bench::Runtime& runtime,
            std::optional<msc::bench::Baseline> baseline)
    {
        msc::bench::prepare_output(output, executable);
        msc::bench::Report report;
        if (baseline)
            report.set_comparison(std::move(*baseline),
                                  runtime.comparison_threshold_percent);
        else if (runtime.baseline)
            report.set_comparison_skipped(*runtime.baseline);
        report.set_analysis(msc::bench::AnalysisOptions{
            workload.reference_count, workload.prediction_count,
            workload.allow_extrapolation});
        std::ostringstream framework_diagnostics;
        report.SetErrorStream(&framework_diagnostics);
        msc::bench::OwnedRecords owned;
        measure(report, metadata, workload, framework_diagnostics, owned);
        report.set_owned_records(std::move(owned));
        metadata["msc_invocation_status"] =
            report.failed() ? "failed_or_no_measurements" : "completed";
        report.set_metadata(metadata, runtime.custom_context);
        const auto json = report.json();
        const auto console = output.formats.console
            ? report.console(metadata, runtime.console_width)
            : std::string{};
        std::cerr << framework_diagnostics.str() << report.diagnostics();
        msc::bench::publish(output, json, console, executable);
        return report.failed() ? 1 : 0;
    }

    void print_workload_help()
    {
        std::cout
            << "legend (alone): statistics, stages and scaling "
               "definitions\n"
            << "--benchmark_reference=N  --benchmark_counts=auto|N,N,...\n"
            << "--benchmark_memory_budget_mib=N  --benchmark_predict=N\n"
            << "--benchmark_allow_extrapolation[=true|false] (opt-in)\n"
            << "--benchmark_experiments=LIST (default off; empty or none "
               "clears [benchmarks] experiments)\n"
            << "Workload defaults require [benchmarks] reference_count, counts "
               "(empty array = auto), memory_budget_mib. Manual CLI counts use "
               "the first listed reference unless explicitly overridden.\n"
            << "List defaults to a 1M reference, reference-only auto and "
               "2048 MiB. An explicit config can supply experiments.\n";
    }

    void print_help()
    {
        std::cout
            << "msc_bench: Google Benchmark 1.10.0; --config FILE\n"
            << "--benchmark_format=console,json|console|json|none\n"
            << "--benchmark_out=stdout|none|LITERAL_FILE\n"
            << "Missing output defaults require [benchmarks] formats and "
               "json_output in an existing config; no config is created.\n"
            << "--benchmark_filter=REGEX  --benchmark_list_tests=true\n"
            << "--benchmark_min_time=SECONDS[s]|ITERATIONSx\n"
            << "--benchmark_min_warmup_time=SECONDS  "
               "--benchmark_repetitions=N\n"
            << "--benchmark_time_unit=ns|us|ms|s (native JSON batch "
               "means)\n"
            << "Repetitions: CLI last value > BENCHMARK_REPETITIONS > TOML "
               "(generated default 7, minimum 1); minimum time default 0.5s.\n"
            << "Human console results always use colour. Progress uses stderr "
               "(interactive elapsed timer every 0.25s; otherwise start/end).\n"
            << "Console medians/CV use successful repetition MEANS of "
               "batches, normalized per operation/frame; they are not "
               "individual frame/batch statistics.\n"
            << "Supported framework controls use CLI > corresponding "
               "environment > "
               "[benchmarks.framework]; all consumed defaults are required. "
               "--benchmark_compare=OLD.json; "
               "--benchmark_compare_threshold_percent=N (default 2). "
               "--benchmark_console_width=N (0=auto; fallback 80). "
               "Other Google Benchmark flags are forwarded; aggregate-only "
               "display is normalized off to retain all JSON "
               "repetitions.\n";
        print_workload_help();
    }

    struct MeasurementSettings
    {
        msc::bench::Workload workload;
        msc::bench::Runtime runtime;
    };

    MeasurementSettings measurement_settings(msc::bench::Arguments args,
                                             msc::bench::Output& output)
    {
        args.defaults_consumed = output.config_consumed;
        auto workload = msc::bench::resolve_workload(args);
        args.defaults_consumed =
            output.config_consumed || workload.defaults_consumed;
        auto runtime = msc::bench::resolve_runtime(args);
        if (runtime.config_consumed && !args.defaults_consumed)
        {
            args.defaults_consumed = true;
            workload = msc::bench::resolve_workload(args);
        }
        if (workload.config_consumed || runtime.config_consumed)
        {
            output.config_consumed = true;
            output.config_path = runtime.config_consumed ? runtime.config_path
                                                         : workload.config_path;
        }
        return {std::move(workload), std::move(runtime)};
    }

    std::optional<msc::bench::Baseline>
    comparison_baseline(msc::bench::Output& output,
                        const msc::bench::Runtime& runtime,
                        const std::string& executable)
    {
        if (!runtime.baseline)
            return std::nullopt;
        auto baseline = msc::bench::load_existing_baseline(*runtime.baseline);
        if (baseline)
        {
            output.protected_inputs.push_back(*runtime.baseline);
            output.protected_inputs.push_back(baseline->path);
            msc::bench::validate_output_path(output, executable);
        }
        return baseline;
    }

    int execute_measurements(const msc::bench::Arguments& args,
                             msc::bench::Output output,
                             const std::string& executable)
    {
        const auto settings = measurement_settings(args, output);
        auto baseline =
            comparison_baseline(output, settings.runtime, executable);
        if (!initialize(settings.runtime.forwarded, executable))
            return 1;
        auto metadata = msc::bench::build_metadata();
        metadata.merge(msc::bench::invocation_metadata(args, output, executable,
                                                       settings.runtime));
        const auto workload_values =
            msc::bench::workload_metadata(settings.workload);
        for (const auto& [key, value] : workload_values)
            metadata[key] = value;
        return run(output, executable, metadata, settings.workload,
                   settings.runtime, std::move(baseline));
    }

    int execute(const msc::bench::Arguments& args,
                const std::string& executable)
    {
        if (args.legend)
        {
            std::cout << msc::bench::benchmark_legend();
            return 0;
        }
        if (args.help || args.version)
        {
            print_help();
            return 0;
        }
        if (args.list)
        {
            if (!initialize(args.forwarded, executable))
                return 1;
            auto metadata = msc::bench::build_metadata();
            msc::bench::register_cases(metadata,
                                       msc::bench::resolve_workload(args));
            benchmark::RunSpecifiedBenchmarks();
            return 0;
        }
        auto output = msc::bench::resolve_output(args);
        if (output.disabled)
        {
            if (!initialize(args.forwarded, executable))
                return 1;
            std::cerr
                << "Warning: benchmark output disabled; no benchmarks run.\n";
            return 0;
        }
        return execute_measurements(args, std::move(output), executable);
    }
} // namespace

int main(int argc, char** argv)
{
    try
    {
        if (const auto worker = msc::bench::maybe_owned_worker())
            return *worker;
        std::vector<std::string> arguments;
        for (int i = 1; i < argc; ++i)
            arguments.emplace_back(argv[i]);
        const auto executable =
            std::filesystem::canonical("/proc/self/exe").string();
        auto args = msc::bench::parse_arguments(arguments);
        args.invoked_as = argv[0];
        const auto result = execute(args, executable);
        benchmark::Shutdown();
        return result;
    }
    catch (const std::exception& error)
    {
        std::cerr << "msc_bench: " << error.what() << '\n';
        benchmark::Shutdown();
        return 1;
    }
}
