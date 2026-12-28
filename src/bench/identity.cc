#include "bench/fixtures.hh"
#include "bench/gpu.hh"
#include "bench/gpu_kernels.hh"
#include "bench/report.hh"
#include "bench_build_identity.hh"

#include <bits/c++config.h>
#include <mystarceiling/render/appearance_trial.hh>
#include <nlohmann/json_fwd.hpp>
#include <string>

namespace msc::bench
{
    namespace
    {
        std::string gpu_settings()
        {
            const render::TrialSettings s;
            return nlohmann::json{
                {"version", 1},
                {"brightness", s.brightness},
                {"limiting_magnitude", s.limiting_magnitude},
                {"core_width", s.core_width},
                {"halo_width", s.halo_width},
                {"halo_fraction", s.halo_fraction},
                {"ray_fraction", s.ray_fraction},
                {"ray_length", s.ray_length},
                {"ray_width", s.ray_width},
                {"support_sigma", s.support_sigma},
                {"twinkle_strength", s.twinkle.strength},
                {"twinkle_zenith_fraction", s.twinkle.zenith_fraction},
                {"twinkle_colour_delay", s.twinkle.colour_delay},
                {"picture_mode", s.picture_mode},
                {"ray_count_scope", "per-case counter"},
                {"dimensions_scope",
                 "per-case width_pixels/height_pixels counters"}}
                .dump();
        }

        std::string kernel_settings()
        {
            auto settings = nlohmann::json::parse(gpu_settings());
            settings["animation_seconds"] = gpu_kernel_time_seconds;
            settings["exposure_seconds"] = gpu_kernel_exposure_seconds;
            settings["offset_domain"] = "support square; pixel centres";
            return settings.dump();
        }

        constexpr auto gpu_workload =
            "Per-case gpu_shader_variant: 0=production (accepted baseline), "
            "1=twinkle_identity (benchmark-only vertex unit gain inside "
            "perceived_colour; other vertex work and fragment/display "
            "unchanged); 2=flat_profile (production vertex, constant-density "
            "full-quad fragment); 3=flat_profile_twinkle_identity (unit-gain "
            "vertex and flat fragment). Flat density=1/(4*support_radius^2); "
            "gpu_flat_profile_version=1. These change appearance. "
            "Per-case ray_count is 4 for the reference or the selected ray "
            "experiment count; other variants use 4; other "
            "settings "
            "fixed. Full/star/display are elapsed render intervals. Deltas are "
            "whole-program sensitivity, not additive twinkle ALU or ray cost; "
            "compiler activity, light values and submission starvation may "
            "differ.";
        constexpr auto measurement_scope =
            "operation, full offscreen render and production/experimental pass "
            "timing; no interactive FPS; Debug/sanitized runs are correctness "
            "dry runs, not performance evidence";
        Metadata fixture_metadata()
        {
            return {
                {"msc_fixture", fixture_identity},
                {"msc_fixture_seed_decimal", std::to_string(fixture_seed)},
                {"msc_fixture_distribution",
                 "render fixture: generated isotropic sphere; magnitude "
                 "uniform [-1,8); RGB8 "
                 "channels [64,255]; not a catalogue"},
                {"msc_gpu_settings", gpu_settings()},
                {"msc_replay",
                 "16 clocks: seconds=1+97*i+1/30, i=0..15; exposure=1/30; same "
                 "sequence every batch"},
                {"msc_raw_totals",
                 "raw_* counters on iteration records only; native time "
                 "columns are batch means; GPU manual elapsed is timestamp "
                 "delta; native CPU includes host query overhead"},
                {"msc_candidate_scope",
                 "CPU double geometric footprint/viewport estimate, not exact "
                 "GPU clipping or fragment count"},
                {"msc_measurement_scope", measurement_scope},
                {"msc_repetitions",
                 "all repetition records retained; aggregate-only display "
                 "flags normalized off"},
                {"gpu_workload", gpu_workload},
                {"gpu_kernel_settings", kernel_settings()},
                {"gpu_kernel_workload",
                 "v1; production GLSL helpers; projection/shader rejection "
                 "captures 4 vertices per star; twinkle captures 1 RGB gain "
                 "per "
                 "star; core/halo and 4/12/24 ray loops use fixed 1280x720 "
                 "offset grids. Timestamp elapsed includes kernel input/output "
                 "and harness; no presentation or exclusive instruction time. "
                 "Readbacks/reference checks, allocation and compilation "
                 "excluded."},
                {"gpu_status", "not_initialized"}};
        }
    } // namespace

    Metadata build_metadata()
    {
        Metadata result{
            {"msc_compiler", identity::compiler},
            {"msc_build_type", identity::build_type},
            {"msc_standard_library",
             "libstdc++ " + std::to_string(__GLIBCXX__)},
            {"msc_support_compile_flags", identity::flags},
            {"msc_core_compile_options", identity::core_options},
            {"msc_renderer_compile_options", identity::render_options},
            {"msc_cxx_standard", identity::cxx_standard},
            {"msc_cxx_extensions", identity::cxx_extensions},
            {"msc_sanitizers", identity::sanitizers},
            {"msc_git_revision", identity::revision},
            {"msc_git_dirty", identity::dirty},
            {"msc_source_inputs_sha256", identity::source_sha256},
            {"msc_build_inputs_sha256", identity::build_sha256}};
        result.merge(fixture_metadata());
        result["gpu_kernel_validation"] =
            "v2; independent CPU references; native cos abs error contract "
            "2^-14, native tanh <=4 float eps; weighted forward-error gain "
            "bound plus finite/range checks; not a universal GLSL guarantee";
        return result;
    }
} // namespace msc::bench
