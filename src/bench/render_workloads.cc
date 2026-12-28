#include "bench/render_workloads.hh"

#include "bench/fixtures.hh"

#include <mystarceiling/core/maths/vector3.hh>
#include <mystarceiling/render/appearance_trial.hh>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <map>
#include <numbers>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace msc::bench
{
    namespace
    {
        void require_settings(const render::TrialSettings& settings)
        {
            if (!render::valid_trial_settings(settings))
                throw std::runtime_error("Invalid render workload settings");
        }

        void concentrate(render::TrialStar& star, int height)
        {
            const auto z = star.enu.z();
            if (z <= 0)
                return;
            const auto radius = std::hypot(star.enu.x(), star.enu.y());
            if (height * radius / (2 * z) > height / 4.0)
                return;
            auto theta = std::atan2(star.enu.y(), star.enu.x());
            if (theta < 0)
                theta += 2 * std::numbers::pi;
            star.enu = core::maths::Vector3{radius * std::cos(theta / 32),
                                            radius * std::sin(theta / 32), z};
        }

        void count_centre(const render::TrialStar& star,
                          const render::TrialSettings& settings,
                          CentreDensity& result, std::span<std::size_t> bins)
        {
            if (!(star.enu.z() > 0 &&
                  star.magnitude <= settings.limiting_magnitude))
                return;
            ++result.joint_eligible;
            const auto scale = settings.height / (2 * star.enu.z());
            const auto x = settings.width / 2.0 + scale * star.enu.x();
            const auto y = settings.height / 2.0 + scale * star.enu.y();
            if (!(x >= 0 && x < settings.width && y >= 0 &&
                  y < settings.height))
                return;
            const auto column =
                static_cast<std::size_t>(x / centre_density_tile_pixels);
            const auto row =
                static_cast<std::size_t>(y / centre_density_tile_pixels);
            const auto occupancy = ++bins[row * result.tile_columns + column];
            ++result.counted_centres;
            result.peak_occupancy = std::max(result.peak_occupancy, occupancy);
        }

        std::map<std::string, double>
        settings_counters(const render::TrialSettings& settings)
        {
            return {
                {"gpu_workload_brightness", settings.brightness},
                {"gpu_workload_limiting_magnitude",
                 settings.limiting_magnitude},
                {"gpu_workload_core_width", settings.core_width},
                {"gpu_workload_halo_width", settings.halo_width},
                {"gpu_workload_halo_fraction", settings.halo_fraction},
                {"gpu_workload_ray_fraction", settings.ray_fraction},
                {"gpu_workload_ray_length", settings.ray_length},
                {"gpu_workload_ray_width", settings.ray_width},
                {"gpu_workload_support_sigma", settings.support_sigma},
                {"gpu_workload_twinkle_strength", settings.twinkle.strength},
                {"gpu_workload_twinkle_zenith_fraction",
                 settings.twinkle.zenith_fraction},
                {"gpu_workload_twinkle_colour_delay",
                 settings.twinkle.colour_delay},
                {"gpu_workload_picture_mode", settings.picture_mode}};
        }
    } // namespace

    std::array<RenderCondition, 3> render_conditions()
    {
        return {RenderCondition::concentrated,
                RenderCondition::limiting_magnitude,
                RenderCondition::resolution};
    }

    std::string_view render_condition_family(RenderCondition condition)
    {
        switch (condition)
        {
        case RenderCondition::concentrated:
            return "gpu/render_workloads/render_passes/concentrated";
        case RenderCondition::limiting_magnitude:
            return "gpu/render_workloads/render_passes/limitingmag2.5";
        case RenderCondition::resolution:
            return "gpu/render_workloads/render_passes/resolution";
        }
        throw std::runtime_error("Unknown render workload condition");
    }

    render::TrialSettings render_condition_settings(RenderCondition condition)
    {
        (void)render_condition_family(condition);
        render::TrialSettings settings;
        if (condition == RenderCondition::limiting_magnitude)
            settings.limiting_magnitude = 2.5;
        if (condition == RenderCondition::resolution)
        {
            settings.width = 1920;
            settings.height = 1080;
        }
        return settings;
    }

    void apply_render_condition(std::span<render::TrialStar> stars,
                                RenderCondition condition,
                                const render::TrialSettings& settings)
    {
        (void)render_condition_family(condition);
        require_settings(settings);
        if (condition == RenderCondition::concentrated)
            for (auto& star : stars)
                concentrate(star, settings.height);
    }

    std::vector<render::TrialStar>
    render_condition_fixture(std::size_t count, RenderCondition condition)
    {
        const auto settings = render_condition_settings(condition);
        (void)planned_render_workload_bytes(count, settings);
        auto stars = render_fixture(count);
        apply_render_condition(stars, condition, settings);
        return stars;
    }

    CentreDensity centre_density(std::span<const render::TrialStar> stars,
                                 const render::TrialSettings& settings)
    {
        require_settings(settings);
        CentreDensity result;
        result.tile_columns = (static_cast<std::size_t>(settings.width) +
                               centre_density_tile_pixels - 1) /
            centre_density_tile_pixels;
        result.tile_rows = (static_cast<std::size_t>(settings.height) +
                            centre_density_tile_pixels - 1) /
            centre_density_tile_pixels;
        std::vector<std::size_t> bins(result.tile_columns * result.tile_rows);
        for (const auto& star : stars)
            count_centre(star, settings, result, bins);
        return result;
    }

    std::map<std::string, double>
    render_condition_counters(RenderCondition condition,
                              const render::TrialSettings& settings,
                              const CentreDensity& density)
    {
        (void)render_condition_family(condition);
        require_settings(settings);
        auto result = settings_counters(settings);
        result["gpu_render_workload_version"] = 1;
        result["gpu_render_condition"] = static_cast<int>(condition);
        result["gpu_render_condition_version"] = 1;
        result["gpu_concentration_transform_version"] =
            condition == RenderCondition::concentrated ? 1 : 0;
        result["joint_eligible_stars"] =
            static_cast<double>(density.joint_eligible);
        result["projected_centres_counted"] =
            static_cast<double>(density.counted_centres);
        result["projected_centres_peak_tile_occupancy"] =
            static_cast<double>(density.peak_occupancy);
        result["projected_centres_tile_size_pixels"] =
            centre_density_tile_pixels;
        result["projected_centres_tile_columns"] =
            static_cast<double>(density.tile_columns);
        result["projected_centres_tile_rows"] =
            static_cast<double>(density.tile_rows);
        return result;
    }
} // namespace msc::bench
