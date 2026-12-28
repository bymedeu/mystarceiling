#include "bench/comparison_private.hh"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <numeric>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace msc::bench::comparison
{
    namespace
    {
        constexpr std::array common_context_keys{
            "msc_fixture",
            "msc_fixture_seed_decimal",
            "msc_cpu_model",
            "msc_architecture",
            "msc_os",
            "msc_os_release",
            "num_cpus",
            "caches",
            "cpu_scaling_enabled",
            "aslr_enabled",
            "msc_compiler",
            "msc_standard_library",
            "msc_build_type",
            "msc_support_compile_flags",
            "msc_core_compile_options",
            "msc_renderer_compile_options",
            "msc_cxx_standard",
            "msc_cxx_extensions",
            "msc_sanitizers",
            "library_version",
            "library_build_type",
            "json_schema_version",
            "msc_runtime_settings_version",
            "msc_progress_mode",
            "msc_progress_live_reporting",
            "msc_progress_refresh_interval_seconds"};

        bool unavailable(const Json& value)
        {
            return value.is_string() &&
                value.get<std::string>().starts_with("unavailable");
        }

        bool compatible_types(const Json& old, const Json& current)
        {
            return old.type() == current.type() ||
                (old.is_number() && current.is_number());
        }

        std::string matching(const Json& old, const Json& current,
                             const std::string& key)
        {
            if (!old.contains(key) || !current.contains(key) ||
                old[key].is_null() || current[key].is_null())
                return "required identity missing: " + key;
            if (!compatible_types(old[key], current[key]))
                return "identity type differs: " + key;
            if (unavailable(old[key]) || unavailable(current[key]))
                return "required identity unavailable: " + key;
            return old[key] == current[key] ? "" : "identity differs: " + key;
        }

        std::string gpu_context_reason(const Json& old, const Json& current,
                                       const std::string& name)
        {
            for (const auto* key :
                 {"gpu_backend", "gl_vendor", "gl_renderer", "gl_version",
                  "glsl_version", "glfw_version", "gpu_timestamp_counter_bits"})
                if (const auto reason = matching(old, current, key);
                    !reason.empty())
                    return reason;
            const bool passes =
                name.find("render_passes/") != std::string::npos;
            if (name.starts_with("gpu/kernel/"))
            {
                for (const auto* key :
                     {"gpu_kernel_settings", "gpu_kernel_timer"})
                    if (const auto reason = matching(old, current, key);
                        !reason.empty())
                        return reason;
                return {};
            }
            for (const auto* key : {"msc_replay", "msc_gpu_settings"})
                if (const auto reason = matching(old, current, key);
                    !reason.empty())
                    return reason;
            return matching(old, current,
                            passes ? "gpu_pass_timer" : "gpu_timer");
        }

        bool packing_case(const std::string& name)
        {
            return name.starts_with("cpu/startup/pack_instances/");
        }

        bool setup_case(const std::string& name)
        {
            return name.starts_with("renderer/startup/instance_buffer_setup/");
        }

        std::string setup_context_reason(const Json& old, const Json& current)
        {
            for (const auto* key :
                 {"gpu_backend", "gl_vendor", "gl_renderer", "gl_version",
                  "glsl_version", "glfw_version"})
                if (const auto reason = matching(old, current, key);
                    !reason.empty())
                    return reason;
            return {};
        }

        std::string context_reason(const Json& old, const Json& current,
                                   const std::string& name)
        {
            for (const auto* key : common_context_keys)
                if (const auto reason = matching(old, current, key);
                    !reason.empty())
                    return reason;
            for (const auto* control :
                 {"benchmark_min_time", "benchmark_min_warmup_time",
                  "benchmark_repetitions",
                  "benchmark_enable_random_interleaving", "benchmark_dry_run",
                  "benchmark_perf_counters", "benchmark_context", "v"})
                if (const auto reason =
                        matching(old, current,
                                 std::string{"msc_"} + control + "_effective");
                    !reason.empty())
                    return reason;
            if (setup_case(name))
                return setup_context_reason(old, current);
            return name.starts_with("gpu/")
                ? gpu_context_reason(old, current, name)
                : "";
        }

        bool measured_iterations(const Json& row)
        {
            return row.contains("iterations") &&
                row["iterations"].get<std::int64_t>() > 0;
        }

        std::string repetition_problem(const Json& row,
                                       std::int64_t repetitions,
                                       std::set<std::int64_t>& seen)
        {
            if (row.value("error_occurred", false) ||
                row.value("skipped", false))
                return "failed or skipped repetition";
            if (!row.contains("repetition_index") ||
                !row.contains("repetitions") ||
                row["repetitions"] != repetitions)
                return "required repetition identity missing/inconsistent";
            const auto index = row["repetition_index"].get<std::int64_t>();
            if (index < 0 || index >= repetitions || !seen.insert(index).second)
                return "duplicate/invalid repetition index";
            if (!measured_iterations(row))
                return "invalid measured iteration count";
            return {};
        }

        std::string complete(const std::vector<Json>& rows)
        {
            if (rows.empty())
                return "case missing";
            if (!rows.front().contains("repetitions"))
                return "required repetition count missing";
            const auto repetitions =
                rows.front()["repetitions"].get<std::int64_t>();
            if (repetitions <= 0 ||
                static_cast<std::uint64_t>(repetitions) != rows.size())
                return "partial or duplicate repetition set";
            std::set<std::int64_t> seen;
            for (const auto& row : rows)
                if (const auto reason =
                        repetition_problem(row, repetitions, seen);
                    !reason.empty())
                    return reason;
            return {};
        }

        struct LightingFamily
        {
            std::string_view prefix;
            const char* flag{};
            int kind{};
            int components{};
        };

        constexpr std::array lighting_families{
            LightingFamily{"gpu/kernel/magnitude_to_flux/",
                           "gpu_magnitude_to_flux", 5, 1},
            LightingFamily{"gpu/kernel/perceived_colour/",
                           "gpu_perceived_colour", 6, 3},
            LightingFamily{"gpu/kernel/vertex_light/", "gpu_vertex_light", 7,
                           3}};

        constexpr std::array lighting_identity_keys{
            "gpu_light_definition_version",
            "gpu_light_workload_version",
            "gpu_light_measurement_version",
            "gpu_light_validation_version",
            "gpu_light_output_components",
            "gpu_light_reference_samples",
            "gpu_light_full_scan_components",
            "gpu_light_fixture_version",
            "gpu_light_settings_version",
            "gpu_light_frame_version",
            "gpu_light_fixed_time_seconds",
            "gpu_light_exposure_seconds",
            "gpu_light_brightness",
            "gpu_light_twinkle_strength",
            "gpu_light_twinkle_zenith_fraction",
            "gpu_light_twinkle_colour_delay",
            "gpu_light_numerical_profile_version",
            "gpu_light_pow_qualification_version",
            "gpu_light_correctness_qualified"};

        const LightingFamily* lighting_family(const std::string& name)
        {
            const auto found = std::ranges::find_if(
                lighting_families, [&](const LightingFamily& family)
                { return name.starts_with(family.prefix); });
            return found == lighting_families.end() ? nullptr : &*found;
        }

        void lighting_identities(std::vector<std::string>& keys,
                                 const LightingFamily& family)
        {
            keys.emplace_back("submitted_stars");
            keys.emplace_back(family.flag);
            keys.insert(keys.end(), lighting_identity_keys.begin(),
                        lighting_identity_keys.end());
        }

        std::optional<double> lighting_count(const std::string& name,
                                             const LightingFamily& family)
        {
            const auto argument =
                std::string_view{name}.substr(family.prefix.size());
            const auto digits = argument.substr(0, argument.find('/'));
            std::uint64_t count{};
            const auto parsed = std::from_chars(
                digits.data(), digits.data() + digits.size(), count);
            if (parsed.ec != std::errc{} ||
                parsed.ptr != digits.data() + digits.size() || count == 0)
                return std::nullopt;
            return static_cast<double>(count);
        }

        std::string expected_numeric(const Json& row, const std::string& key,
                                     double expected)
        {
            if (!row.contains(key) || !row[key].is_number() ||
                row[key] != expected)
                return "invalid lighting identity: " + key;
            return {};
        }

        std::string lighting_versions_reason(const Json& row)
        {
            const auto invalid = std::ranges::find_if(
                lighting_identity_keys,
                [&](const char* key)
                {
                    return !row[key].is_number() ||
                        !std::isfinite(row[key].get<double>());
                });
            if (invalid != lighting_identity_keys.end())
                return "invalid numeric lighting identity: " +
                    std::string{*invalid};
            for (const auto* key :
                 {"gpu_light_definition_version", "gpu_light_workload_version",
                  "gpu_light_measurement_version",
                  "gpu_light_validation_version", "gpu_light_fixture_version",
                  "gpu_light_settings_version", "gpu_light_frame_version",
                  "gpu_light_numerical_profile_version",
                  "gpu_light_pow_qualification_version",
                  "gpu_light_correctness_qualified", "gpu_kernel_version"})
                if (const auto reason = expected_numeric(row, key, 1);
                    !reason.empty())
                    return reason;
            return {};
        }

        std::string lighting_row_reason(const Json& row,
                                        const LightingFamily& family,
                                        double count)
        {
            for (const auto& [key, value] : std::array{
                     std::pair{"gpu_kernel_kind",
                               static_cast<double>(family.kind)},
                     std::pair{family.flag, 1.0},
                     std::pair{"gpu_light_output_components",
                               static_cast<double>(family.components)},
                     std::pair{"submitted_stars", count},
                     std::pair{"gpu_kernel_batch_dispatches", 16.0},
                     std::pair{"operations_per_batch", 16 * count},
                     std::pair{"gpu_kernel_evaluations_per_batch", 16 * count},
                     std::pair{"gpu_light_reference_samples",
                               std::min(count, 256.0)},
                     std::pair{"gpu_light_full_scan_components",
                               count * family.components},
                     std::pair{"gpu_light_fixed_time_seconds", 17.125},
                     std::pair{"gpu_light_exposure_seconds", 1.0 / 30}})
                if (const auto reason = expected_numeric(row, key, value);
                    !reason.empty())
                    return reason;
            for (const auto& other : lighting_families)
                if (other.kind != family.kind && row.contains(other.flag))
                    if (const auto reason =
                            expected_numeric(row, other.flag, 0);
                        !reason.empty())
                        return reason;
            return lighting_versions_reason(row);
        }

        std::string lighting_reason(const std::string& name,
                                    const std::vector<Json>& rows)
        {
            const auto* family = lighting_family(name);
            if (!family)
                return {};
            const auto count = lighting_count(name, *family);
            if (!count)
                return "invalid lighting case count";
            for (const auto& row : rows)
                if (const auto reason =
                        lighting_row_reason(row, *family, *count);
                    !reason.empty())
                    return reason;
            return {};
        }

        void kernel_identities(std::vector<std::string>& keys,
                               const std::string& name)
        {
            for (const auto* key :
                 {"operations_per_batch", "gpu_kernel_evaluations_per_batch",
                  "gpu_kernel_batch_dispatches", "gpu_kernel_version",
                  "gpu_kernel_kind", "width_pixels", "height_pixels"})
                keys.emplace_back(key);
            if (name.starts_with("gpu/kernel/project_visibility/"))
            {
                keys.emplace_back("submitted_stars");
                keys.emplace_back("gpu_projection_visibility");
            }
            else if (name.starts_with("gpu/kernel/twinkle/"))
            {
                keys.emplace_back("submitted_stars");
                keys.emplace_back("gpu_twinkle");
            }
            else if (const auto* family = lighting_family(name))
                lighting_identities(keys, *family);
            else if (name.starts_with("gpu/kernel/core_halo/"))
                keys.emplace_back("gpu_core_halo");
            else if (name.starts_with("gpu/kernel/rays/"))
            {
                keys.emplace_back("ray_count");
                keys.emplace_back("gpu_ray_profile");
            }
        }

        bool render_condition(const std::string& name)
        {
            return name.starts_with(
                       "gpu/render_workloads/render_passes/concentrated/") ||
                name.starts_with(
                    "gpu/render_workloads/render_passes/limitingmag2.5/") ||
                name.starts_with(
                    "gpu/render_workloads/render_passes/resolution/");
        }

        void render_condition_identities(std::vector<std::string>& keys)
        {
            for (const auto* key : {"gpu_render_workload_version",
                                    "gpu_render_condition",
                                    "gpu_render_condition_version",
                                    "gpu_concentration_transform_version",
                                    "joint_eligible_stars",
                                    "projected_centres_counted",
                                    "projected_centres_peak_tile_occupancy",
                                    "projected_centres_tile_size_pixels",
                                    "projected_centres_tile_columns",
                                    "projected_centres_tile_rows",
                                    "gpu_workload_brightness",
                                    "gpu_workload_limiting_magnitude",
                                    "gpu_workload_core_width",
                                    "gpu_workload_halo_width",
                                    "gpu_workload_halo_fraction",
                                    "gpu_workload_ray_fraction",
                                    "gpu_workload_ray_length",
                                    "gpu_workload_ray_width",
                                    "gpu_workload_support_sigma",
                                    "gpu_workload_twinkle_strength",
                                    "gpu_workload_twinkle_zenith_fraction",
                                    "gpu_workload_twinkle_colour_delay",
                                    "gpu_workload_picture_mode"})
                keys.emplace_back(key);
        }

        void startup_identities(std::vector<std::string>& keys, bool packing)
        {
            for (const auto* key :
                 {"startup_workload_version", "startup_kind",
                  "startup_timing_protocol_version", "startup_record_count",
                  "startup_instance_layout_version",
                  "startup_instance_stride_bytes",
                  "startup_instance_alignment_bytes",
                  "startup_enu_offset_bytes", "startup_magnitude_offset_bytes",
                  "startup_colour_offset_bytes", "startup_key_offset_bytes",
                  "startup_payload_bytes", "startup_wall_clock_id",
                  "startup_rehearsals", "operations_per_batch"})
                keys.emplace_back(key);
            if (packing)
            {
                keys.emplace_back("startup_packing_version");
                keys.emplace_back("startup_thread_clock_id");
            }
            else
                for (const auto* key :
                     {"startup_gl_usage", "startup_completion_method",
                      "startup_queue_drained", "startup_fresh_objects"})
                    keys.emplace_back(key);
        }

        std::vector<std::string> identities(const std::string& name)
        {
            std::vector<std::string> keys{"run_name", "run_type", "threads",
                                          "label"};
            if (packing_case(name) || setup_case(name))
            {
                startup_identities(keys, packing_case(name));
                return keys;
            }
            if (name.starts_with("gpu/kernel/"))
            {
                kernel_identities(keys, name);
                return keys;
            }
            if (!name.starts_with("gpu/"))
            {
                keys.push_back("operations_per_batch");
                if (name.starts_with("cpu/scintillation_frame/"))
                    keys.push_back("exposure_seconds");
                return keys;
            }
            for (const auto* key :
                 {"frames_per_batch", "submitted_stars", "above_horizon_stars",
                  "magnitude_eligible_stars",
                  "geometric_candidate_estimate_stars", "width_pixels",
                  "height_pixels", "exposure_seconds", "ray_count",
                  "gpu_workload_version", "warmup_frames_before_scheduling",
                  "gpu_shader_variant"})
                keys.emplace_back(key);
            if (name.find("render_passes/") != std::string::npos)
            {
                keys.emplace_back("gpu_pass_probe_version");
                keys.emplace_back("gpu_timestamp_markers_per_batch");
            }
            if (render_condition(name))
                render_condition_identities(keys);
            if (name.find("/flat_profile") != std::string::npos)
                keys.emplace_back("gpu_flat_profile_version");
            return keys;
        }

        std::string case_identity_reason(const Json& old, const Json& current,
                                         const std::string& key, bool startup)
        {
            if (const auto reason = matching(old, current, key);
                !reason.empty())
                return reason;
            if (!startup ||
                (!key.starts_with("startup_") && key != "operations_per_batch"))
                return {};
            if (!current[key].is_number())
                return "invalid numeric startup identity: " + key;
            const auto value = current[key].get<double>();
            if (!std::isfinite(value) || value < 0 ||
                std::floor(value) != value)
                return "invalid numeric startup identity: " + key;
            return {};
        }

        std::string identities_reason(const std::string& name,
                                      const std::vector<Json>& old,
                                      const std::vector<Json>& current)
        {
            for (const auto& key : identities(name))
                for (const auto* rows : {&old, &current})
                    for (const auto& row : *rows)
                        if (const auto reason = case_identity_reason(
                                old.front(), row, key,
                                packing_case(name) || setup_case(name));
                            !reason.empty())
                            return reason;
            return {};
        }

        std::string case_reason(const std::string& name,
                                const std::vector<Json>& old,
                                const std::vector<Json>& current,
                                const Json& old_context,
                                const Json& current_context)
        {
            if (old.empty())
                return "new only: baseline case missing";
            if (current.empty())
                return "old only: current case missing (selection may differ)";
            if (const auto reason = complete(old); !reason.empty())
                return "baseline " + reason;
            if (const auto reason = complete(current); !reason.empty())
                return "current " + reason;
            if (const auto reason =
                    context_reason(old_context, current_context, name);
                !reason.empty())
                return reason;
            if (const auto reason = identities_reason(name, old, current);
                !reason.empty())
                return reason;
            if (const auto reason = lighting_reason(name, old); !reason.empty())
                return reason;
            return lighting_reason(name, current);
        }

        double median(std::vector<double> values)
        {
            std::ranges::sort(values);
            const auto mid = values.size() / 2;
            return values.size() % 2
                ? values[mid]
                : std::midpoint(values[mid - 1], values[mid]);
        }

        bool valid_startup_duration(double value, const std::string& key)
        {
            return key == "cpu_seconds_per_operation" ||
                key == "setup_return_seconds_per_setup" || value > 0;
        }

        bool valid_metric_value(double value, const std::string& key,
                                bool reciprocal, bool packing)
        {
            if (!std::isfinite(value) || value < 0)
                return false;
            if (!reciprocal && (packing || key.ends_with("_per_setup")))
                return valid_startup_duration(value, key);
            const auto operation = key.ends_with("_seconds_per_operation");
            return !(reciprocal || operation) ||
                (value > 0 && std::isfinite(1 / value));
        }

        bool setup_intervals(const Json& row)
        {
            for (const auto* key : {"setup_return_seconds_per_setup",
                                    "setup_completed_seconds_per_setup"})
                if (!row.contains(key) || !row[key].is_number())
                    return false;
            const auto returned =
                row["setup_return_seconds_per_setup"].get<double>();
            const auto completed =
                row["setup_completed_seconds_per_setup"].get<double>();
            return std::isfinite(returned) && std::isfinite(completed) &&
                returned >= 0 && completed > 0 && returned <= completed;
        }

        std::optional<std::vector<double>>
        samples(const std::vector<Json>& rows, const std::string& key,
                bool reciprocal)
        {
            std::vector<double> result;
            for (const auto& row : rows)
            {
                if (!row.contains(key) || !row[key].is_number())
                    return std::nullopt;
                if (setup_case(row.value("run_name", "")) &&
                    !setup_intervals(row))
                    return std::nullopt;
                auto value = row[key].get<double>();
                const bool packing = packing_case(row.value("run_name", ""));
                if (!valid_metric_value(value, key, reciprocal, packing))
                    return std::nullopt;
                if (reciprocal)
                    value = 1 / value;
                if (!std::isfinite(value))
                    return std::nullopt;
                result.push_back(value);
            }
            if (result.empty())
                return std::nullopt;
            return result;
        }

        std::string metric_unit(const std::string& key, bool reciprocal)
        {
            const bool evaluation = key.ends_with("_per_evaluation");
            if (reciprocal)
                return evaluation ? "evaluations_per_second"
                                  : "operations_per_second";
            if (evaluation)
                return "seconds_per_evaluation";
            if (key.ends_with("_per_setup"))
                return "seconds_per_setup";
            return key.ends_with("operation") ? "seconds_per_operation"
                                              : "seconds_per_frame";
        }

        Json metric_record(const std::string& key, bool reciprocal)
        {
            return {{"id", reciprocal ? key + "/reciprocal" : key},
                    {"unit", metric_unit(key, reciprocal)},
                    {"direction", reciprocal ? "higher" : "lower"},
                    {"status", "unavailable"},
                    {"old", nullptr},
                    {"new", nullptr},
                    {"change_percent", nullptr},
                    {"old_samples", nullptr},
                    {"new_samples", nullptr}};
        }

        void set_delta(Json& result, const std::vector<double>& old_values,
                       const std::vector<double>& current_values)
        {
            const auto delta = 100 *
                (result["new"].get<double>() / result["old"].get<double>() - 1);
            if (!std::isfinite(delta))
            {
                result["reason"] = "nonfinite ratio";
                return;
            }
            result["change_percent"] = delta;
            result["old_range"] = {*std::ranges::min_element(old_values),
                                   *std::ranges::max_element(old_values)};
            result["new_range"] = {*std::ranges::min_element(current_values),
                                   *std::ranges::max_element(current_values)};
            result["status"] = "available";
            result["reason"] = "compatible observed repetition medians";
        }

        Json metric(const std::vector<Json>& old,
                    const std::vector<Json>& current, const std::string& key,
                    bool reciprocal, const std::string& reason)
        {
            const auto old_values = samples(old, key, reciprocal);
            const auto current_values = samples(current, key, reciprocal);
            auto result = metric_record(key, reciprocal);
            // Explicit construction avoids initializer-list nesting of vectors.
            if (old_values)
            {
                result["old_samples"] = *old_values;
                result["old"] = median(*old_values);
            }
            if (current_values)
            {
                result["new_samples"] = *current_values;
                result["new"] = median(*current_values);
            }
            if (!reason.empty())
                result["reason"] = reason;
            else if (!old_values || !current_values)
                result["reason"] = "missing, negative, nonfinite or invalid "
                                   "zero metric samples";
            else if (result["old"] == 0 || result["new"] == 0)
                result["reason"] =
                    "zero duration/rate: ratio undefined or resolution limited";
            else
                set_delta(result, *old_values, *current_values);
            return result;
        }
        void gpu_metrics(Json& metrics, const std::string& name,
                         const std::vector<Json>& old,
                         const std::vector<Json>& current,
                         const std::string& reason)
        {
            metrics.push_back(
                metric(old, current, "gpu_seconds_per_frame", false, reason));
            if (name.find("render_passes/") != std::string::npos)
                for (const auto* key : {"gpu_star_pass_seconds_per_frame",
                                        "gpu_display_pass_seconds_per_frame"})
                    metrics.push_back(metric(old, current, key, false, reason));
            else
                metrics.push_back(metric(old, current,
                                         "cpu_submission_seconds_per_frame",
                                         false, reason));
        }

        Json case_metrics(const std::string& name, const std::vector<Json>& old,
                          const std::vector<Json>& current,
                          const std::string& reason)
        {
            Json metrics = Json::array();
            if (name.starts_with("cpu/"))
                for (const auto* key : {"cpu_seconds_per_operation",
                                        "elapsed_seconds_per_operation"})
                    for (const bool reciprocal : {false, true})
                        metrics.push_back(
                            metric(old, current, key, reciprocal, reason));
            else if (name.starts_with("gpu/kernel/"))
                for (const bool reciprocal : {false, true})
                    metrics.push_back(metric(
                        old, current, "gpu_kernel_seconds_per_evaluation",
                        reciprocal, reason));
            else if (setup_case(name))
                for (const auto* key : {"setup_return_seconds_per_setup",
                                        "setup_completed_seconds_per_setup"})
                    metrics.push_back(metric(old, current, key, false, reason));
            else if (name.starts_with("gpu/"))
                gpu_metrics(metrics, name, old, current, reason);
            return metrics;
        }
    } // namespace

    Json compare_case(const std::string& name, const std::vector<Json>& old,
                      const std::vector<Json>& current, const Json& old_context,
                      const Json& current_context)
    {
        const auto reason =
            case_reason(name, old, current, old_context, current_context);
        auto metrics = case_metrics(name, old, current, reason);
        return {{"native_case", name},
                {"status", reason.empty() ? "available" : "unavailable"},
                {"reason",
                 reason.empty() ? "compatible workload, scheduling, build and "
                                  "hardware metadata"
                                : reason},
                {"old_repetitions", old.size()},
                {"new_repetitions", current.size()},
                {"variability_limit",
                 old.size() < 2 || current.size() < 2
                     ? "single repetition: variability unavailable; no "
                       "confidence claim"
                     : "CV/ranges are descriptive; within-process repetitions "
                       "do not establish significance"},
                {"metrics", std::move(metrics)}};
    }
} // namespace msc::bench::comparison
