#include "bench/workload.hh"

#include "bench/fixtures.hh"
#include "bench/gpu.hh"
#include "bench/gpu_kernels.hh"
#include "bench/options.hh"
#include "bench/owned.hh"
#include "bench/render_workloads.hh"
#include "bench/startup.hh"
#include "bench/workload_private.hh"

#include "appearance_trial_private.hh"

#include <glad/gl.h>
#include <mystarceiling/core/maths/vector3.hh>
#include <mystarceiling/render/appearance_trial.hh>

#include <algorithm>
#include <array>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <limits>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace msc::bench
{
    namespace
    {
        constexpr auto coordinate_bytes_per_conversion =
            sizeof(CoordinateInput) + sizeof(core::maths::Vector3);

        std::size_t multiply(std::size_t a, std::size_t b)
        {
            if (b != 0 && a > std::numeric_limits<std::size_t>::max() / b)
                throw std::runtime_error("Workload allocation size overflow");
            return a * b;
        }

        std::size_t add(std::size_t a, std::size_t b)
        {
            if (a > std::numeric_limits<std::size_t>::max() - b)
                throw std::runtime_error("Workload allocation size overflow");
            return a + b;
        }

        void candidate(Workload& workload, std::int64_t count)
        {
            if (count <= 0)
                return;
            try
            {
                if (planned_workload_bytes(count) >
                    workload.memory_budget_bytes)
                    throw std::runtime_error(
                        "planned allocation exceeds budget");
                workload.counts.push_back(count);
            }
            catch (const std::runtime_error& error)
            {
                if (count == workload.reference_count || !workload.automatic)
                    throw;
                workload.omissions.push_back(std::to_string(count) + ": " +
                                             error.what());
            }
        }

        void automatic_counts(Workload& workload)
        {
            candidate(workload, workload.reference_count);
        }

        std::string counts_csv(const std::vector<std::int64_t>& counts)
        {
            std::string result;
            for (const auto count : counts)
            {
                if (!result.empty())
                    result += ',';
                result += std::to_string(count);
            }
            return result;
        }

        constexpr std::array experiment_names{
            std::pair{"concentrated", Experiment::concentrated},
            std::pair{"magnitude-2.5", Experiment::limiting_magnitude},
            std::pair{"resolution-1920x1080", Experiment::resolution},
            std::pair{"twinkle-off", Experiment::twinkle_off},
            std::pair{"uniform-shape", Experiment::uniform_shape},
            std::pair{"uniform-shape-twinkle-off",
                      Experiment::uniform_shape_twinkle_off}};

        int experiment_rays(std::string_view text)
        {
            render::TrialSettings settings;
            constexpr int reference_rays = render::TrialSettings{}.ray_count;
            if (text.empty() || text.front() == '0')
                throw std::runtime_error("Expected rays:N with N in 3..24");
            const auto [end, error] = std::from_chars(
                text.data(), text.data() + text.size(), settings.ray_count);
            if (error != std::errc{} || end != text.data() + text.size() ||
                !render::valid_trial_settings(settings))
                throw std::runtime_error("Expected rays:N with N in 3..24");
            if (settings.ray_count == reference_rays)
                throw std::runtime_error(
                    "rays:4 is already in the default suite");
            return settings.ray_count;
        }

        void add_experiment(Experiments& experiments, std::string_view token)
        {
            bool inserted{};
            if (token.starts_with("rays:"))
                inserted =
                    experiments.rays.insert(experiment_rays(token.substr(5)))
                        .second;
            else
            {
                const auto match = std::ranges::find_if(
                    experiment_names, [token](const auto& entry)
                    { return entry.first == token; });
                if (match == experiment_names.end())
                    throw std::runtime_error("Unknown benchmark experiment: '" +
                                             std::string{token} + "'");
                inserted = experiments.variants.insert(match->second).second;
            }
            if (!inserted)
                throw std::runtime_error("Duplicate benchmark experiment: " +
                                         std::string{token});
        }

        std::string experiment_csv(const Experiments& experiments)
        {
            std::string result;
            const auto append = [&result](std::string_view token)
            {
                if (!result.empty())
                    result += ',';
                result += token;
            };
            for (const auto rays : experiments.rays)
                append("rays:" + std::to_string(rays));
            for (const auto& [name, variant] : experiment_names)
                if (experiments.variants.contains(variant))
                    append(name);
            return result.empty() ? "none" : result;
        }
    } // namespace

    std::int64_t workload_count(std::string_view text)
    {
        std::int64_t count{};
        const auto [end, error] =
            std::from_chars(text.data(), text.data() + text.size(), count);
        if (error != std::errc{} || end != text.data() + text.size() ||
            count <= 0)
            throw std::runtime_error(
                "Workload values must be positive decimal integers: " +
                std::string{text});
        return count;
    }

    std::vector<std::int64_t> workload_counts(std::string_view text)
    {
        std::vector<std::int64_t> result;
        while (true)
        {
            const auto end = text.find(',');
            result.push_back(workload_count(text.substr(0, end)));
            if (end == std::string_view::npos)
                return result;
            text.remove_prefix(end + 1);
        }
    }

    Experiments parse_experiments(std::string_view text)
    {
        Experiments experiments;
        if (text.empty() || text == "none")
            return experiments;
        while (true)
        {
            const auto end = text.find(',');
            add_experiment(experiments, text.substr(0, end));
            if (end == std::string_view::npos)
                return experiments;
            text.remove_prefix(end + 1);
        }
    }

    void validate_workload_arguments(const Arguments& args)
    {
        for (const auto* field :
             {&args.reference, &args.memory_budget_mib, &args.prediction})
            if (*field)
                (void)workload_count(**field);
        if (args.counts && *args.counts != "auto")
            (void)workload_counts(*args.counts);
        if (args.experiments)
            (void)parse_experiments(*args.experiments);
        if (args.extrapolation && *args.extrapolation != "true" &&
            *args.extrapolation != "false")
            throw std::runtime_error(
                "--benchmark_allow_extrapolation expects true or false");
    }

    std::int64_t coordinate_batch_count(const Workload& workload)
    {
        constexpr std::size_t default_batch = 1000000;
        return static_cast<std::int64_t>(std::min(
            default_batch,
            workload.memory_budget_bytes / coordinate_bytes_per_conversion));
    }

    std::size_t planned_workload_bytes(std::int64_t count)
    {
        if (count <= 0 || !std::in_range<std::size_t>(count) ||
            count > std::numeric_limits<GLsizei>::max())
            throw std::runtime_error(
                "Workload count exceeds GL draw/API limit");
        const auto n = static_cast<std::size_t>(count);
        const auto packed = multiply(n, render::trial::instance_stride());
        if (packed >
            static_cast<std::size_t>(std::numeric_limits<GLsizeiptr>::max()))
            throw std::runtime_error(
                "Workload packed buffer exceeds GLsizeiptr");
        const auto stars = multiply(n, sizeof(render::TrialStar));
        const auto upload = add(stars, multiply(2, packed));
        constexpr std::size_t attachment = 1280 * 720 * 4 * sizeof(GLfloat);
        const auto render = add(add(stars, packed), attachment);
        const auto peak =
            std::max({upload, render, planned_kernel_bytes(n),
                      planned_startup_bytes(n), planned_owned_bytes(n)});
        return std::ranges::fold_left(
            render_conditions(), peak,
            [n](std::size_t current, RenderCondition condition)
            {
                return std::max(current,
                                planned_render_workload_bytes(
                                    n, render_condition_settings(condition)));
            });
    }

    void plan_workload(Workload& workload, const Arguments& args)
    {
        const auto listed = *args.counts == "auto"
            ? std::vector<std::int64_t>{}
            : workload_counts(*args.counts);
        workload.reference_count =
            args.reference ? workload_count(*args.reference) : listed.front();
        const auto budget = workload_count(*args.memory_budget_mib);
        if (!std::in_range<std::size_t>(budget))
            throw std::runtime_error("Workload memory budget exceeds size_t");
        workload.memory_budget_bytes =
            multiply(static_cast<std::size_t>(budget), 1024 * 1024);
        workload.automatic = *args.counts == "auto";
        if (args.prediction)
            workload.prediction_count = workload_count(*args.prediction);
        workload.allow_extrapolation = args.extrapolation == "true";
        if (workload.automatic)
            automatic_counts(workload);
        else
        {
            if (std::ranges::find(listed, workload.reference_count) ==
                listed.end())
                throw std::runtime_error(
                    "Benchmark reference must belong to explicit counts");
            for (const auto count : listed)
                candidate(workload, count);
        }
        std::ranges::sort(workload.counts);
        const auto duplicates = std::ranges::unique(workload.counts);
        workload.counts.erase(duplicates.begin(), duplicates.end());
    }

    Workload default_workload()
    {
        Arguments args;
        args.list = true;
        return resolve_workload(args);
    }

    namespace
    {
        Metadata selection_metadata(const Workload& workload)
        {
            Metadata result{
                {"msc_reference_count",
                 std::to_string(workload.reference_count)},
                {"msc_workload_counts", counts_csv(workload.counts)},
                {"msc_benchmark_experiments",
                 experiment_csv(workload.experiments)},
                {"msc_allow_extrapolation",
                 workload.allow_extrapolation ? "true" : "false"},
                {"msc_workload_mode", workload.automatic ? "auto" : "explicit"},
                {"msc_workload_memory_budget_bytes",
                 std::to_string(workload.memory_budget_bytes)},
                {"msc_workload_reference_source", workload.reference_source},
                {"msc_workload_counts_source", workload.counts_source},
                {"msc_workload_budget_source", workload.budget_source}};
            result["msc_prediction_count_effective"] = workload.prediction_count
                ? std::to_string(*workload.prediction_count)
                : "off";
            result["msc_prediction_count_source"] = workload.prediction_source;
            result["msc_allow_extrapolation_effective"] =
                workload.allow_extrapolation ? "true" : "false";
            result["msc_allow_extrapolation_source"] =
                workload.extrapolation_source;
            result["msc_workload_reference_effective"] =
                std::to_string(workload.reference_count);
            result["msc_workload_counts_effective"] =
                counts_csv(workload.counts);
            result["msc_workload_budget_effective"] =
                std::to_string(workload.memory_budget_bytes);
            return result;
        }
    } // namespace

    Metadata workload_metadata(const Workload& workload)
    {
        auto result = selection_metadata(workload);
        const auto coordinate_count = coordinate_batch_count(workload);
        const auto coordinate_bytes =
            static_cast<std::size_t>(coordinate_count) *
            coordinate_bytes_per_conversion;
        result["msc_coordinate_batch_count"] = std::to_string(coordinate_count);
        result["msc_coordinate_planned_bytes"] =
            std::to_string(coordinate_bytes);
        result["msc_workload_allocation_scope"] =
            "Peak one serial case including owned fixture/decoded catalogue, "
            "retained scene and bounded telemetry; coordinate input/output; "
            "render TrialStar, CPU/GPU "
            "compact instances, density bins, kernel transform "
            "feedback/readback, "
            "condition-sized RGBA32F attachments (up to 1920x1080), serial "
            "validation readbacks (render: one row; startup: 128 records); "
            "startup fixture/CPU instances/GL payload coexist; excludes RSS, "
            "opaque context/driver memory and allocator overhead";
        result["msc_workload_planned_peak_bytes"] = std::to_string(std::max(
            coordinate_bytes, planned_workload_bytes(workload.counts.back())));
        result["msc_workload_omission_count"] =
            std::to_string(workload.omissions.size());
        for (std::size_t i = 0; i < workload.omissions.size(); ++i)
            result["msc_workload_omission_" + std::to_string(i)] =
                workload.omissions[i];
        if (workload.prediction_count)
            result["msc_prediction_count"] =
                std::to_string(*workload.prediction_count);
        if (workload.config_consumed)
        {
            result["msc_config_consumed"] = "true";
            result["msc_config_path"] = workload.config_path.string();
        }
        return result;
    }
} // namespace msc::bench
