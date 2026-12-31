#pragma once

#include <mystarceiling/render/appearance_trial.hh>

#include <array>
#include <cstddef>
#include <map>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace msc::bench
{
    enum class RenderCondition
    {
        concentrated = 1,
        limiting_magnitude = 2,
        resolution = 3
    };

    inline constexpr std::size_t centre_density_tile_pixels = 40;

    struct CentreDensity
    {
        std::size_t joint_eligible{}, counted_centres{}, peak_occupancy{};
        std::size_t tile_columns{}, tile_rows{};
    };

    [[nodiscard]] std::array<RenderCondition, 3> render_conditions();
    [[nodiscard]] std::string_view render_condition_family(RenderCondition);
    [[nodiscard]] render::TrialSettings
        render_condition_settings(RenderCondition);
    // In-place transformation retains order and every attribute except x/y.
    // The concentration selection uses the supplied height and copies z
    // exactly.
    void apply_render_condition(std::span<render::TrialStar>, RenderCondition,
                                const render::TrialSettings&);
    // Positive count must fit the checked draw/upload API limits.
    [[nodiscard]] std::vector<render::TrialStar>
    render_condition_fixture(std::size_t, RenderCondition);
    // Origin is the lower-left viewport corner; all tile bounds are half-open.
    // Counts jointly eligible centres, not footprints, fragments or overdraw.
    [[nodiscard]] CentreDensity
    centre_density(std::span<const render::TrialStar>,
                   const render::TrialSettings&);
    [[nodiscard]] std::map<std::string, double>
    render_condition_counters(RenderCondition, const render::TrialSettings&,
                              const CentreDensity&);
    // Checked peak explicit buffers for one serial rendering case: fixture,
    // upload, attachment, density bins and untimed validation readback.
    [[nodiscard]] std::size_t
    planned_render_workload_bytes(std::size_t, const render::TrialSettings&);
} // namespace msc::bench
