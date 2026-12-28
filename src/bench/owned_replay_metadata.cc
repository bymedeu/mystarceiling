#include <nlohmann/json_fwd.hpp>
#include "bench/owned_replay_private.hh"

#include "appearance_trial_private.hh"
#include "bench/fixtures.hh"
#include "bench/owned_fixture_private.hh"

#include <glad/gl.h>
#include <mystarceiling/catalogue/catalogue_star.hh>
#include <mystarceiling/render/appearance_trial.hh>
#include <nlohmann/json.hpp>

#include <cstdint>
#include <numeric>

namespace msc::bench
{
    nlohmann::json owned_settings_json(const render::TrialSettings& s)
    {
        nlohmann::json result{
            {"brightness", s.brightness},
            {"limiting_magnitude", s.limiting_magnitude},
            {"core_width", s.core_width},
            {"halo_width", s.halo_width},
            {"halo_fraction", s.halo_fraction},
            {"ray_fraction", s.ray_fraction},
            {"ray_length", s.ray_length},
            {"ray_width", s.ray_width},
            {"support_sigma", s.support_sigma},
            {"ray_count", s.ray_count},
            {"width", s.width},
            {"height", s.height},
            {"picture_mode", s.picture_mode},
            {"twinkle",
             {{"strength", s.twinkle.strength},
              {"zenith_fraction", s.twinkle.zenith_fraction},
              {"colour_delay", s.twinkle.colour_delay}}},
            {"observer_latitude_degrees", 43.6045},
            {"observer_longitude_degrees", 1.4440},
            {"astronomical_julian_date", {2457388.5, 0.0}},
            {"rotation_radians", owned_rotation().to_radian()},
            {"replay_identity", "msc-m3-frozen-16-clocks-v1"},
            {"clock_picture_mode", true},
            {"warmup_frames", replay_frames},
            {"timed_frames", replay_frames},
            {"first_frame_clock_index", 0}};
        result["clocks"] = nlohmann::json::array();
        for (const auto& clock : replay_clocks())
            result["clocks"].push_back(
                {{"seconds", clock.seconds()},
                 {"exposure_seconds", clock.exposure()}});
        return result;
    }

    nlohmann::json owned_footprint_json(const OwnedFootprint& f,
                                        const render::TrialSettings& s,
                                        std::uint64_t file_bytes)
    {
        const auto stride = render::trial::instance_stride();
        const auto cat_element = sizeof(catalogue::CatalogueStar);
        const auto scene_element = sizeof(render::TrialStar);
        return {
            {"catalogue_size", f.catalogue_size},
            {"catalogue_capacity", f.catalogue_capacity},
            {"catalogue_element_bytes", cat_element},
            {"catalogue_alignment_bytes", alignof(catalogue::CatalogueStar)},
            {"catalogue_live_bytes", f.catalogue_size * cat_element},
            {"catalogue_reserved_bytes", f.catalogue_capacity * cat_element},
            {"scene_size", f.scene_size},
            {"scene_capacity", f.scene_capacity},
            {"scene_element_bytes", scene_element},
            {"scene_alignment_bytes", alignof(render::TrialStar)},
            {"scene_live_bytes", f.scene_size * scene_element},
            {"scene_reserved_bytes", f.scene_capacity * scene_element},
            {"packed_size", f.scene_size},
            {"packed_capacity", f.packed_capacity},
            {"packed_stride_bytes", stride},
            {"packed_host_live_bytes", f.scene_size * stride},
            {"packed_host_reserved_bytes", f.packed_capacity * stride},
            {"upload_payload_bytes", f.scene_size * stride},
            {"attachment_payload_bytes",
             static_cast<std::uint64_t>(s.width) *
                 static_cast<std::uint64_t>(s.height) * 4 * sizeof(GLfloat)},
            {"input_file_bytes", file_bytes}};
    }

    nlohmann::json owned_timing_json(const OwnedTiming& t)
    {
        return {{"selection_wall_seconds", t.selection_wall},
                {"selection_cpu_seconds", t.selection_cpu},
                {"render_prepare_first_frame_seconds", t.preparation},
                {"selection_to_first_frame_seconds", t.outer},
                {"warm_frame_mean_seconds",
                 std::accumulate(t.frames.begin(), t.frames.end(), 0.0) /
                     replay_frames},
                {"warm_frame_seconds", t.frames}};
    }
} // namespace msc::bench
