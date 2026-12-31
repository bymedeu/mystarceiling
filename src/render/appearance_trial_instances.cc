#include "appearance_trial_instances.hh"

#include <mystarceiling/render/appearance_trial.hh>

#include <algorithm>
#include <array>
#include <cmath>
#include <iterator>
#include <span>
#include <vector>

namespace msc::render::trial
{
    bool valid_stars(std::span<const TrialStar> stars)
    {
        return std::ranges::all_of(
            stars,
            [](const TrialStar& star)
            {
                const std::array xyz{star.enu.x(), star.enu.y(), star.enu.z()};
                return std::isfinite(star.magnitude) &&
                    std::ranges::all_of(xyz,
                                        [](double value)
                                        {
                                            return std::isfinite(value) &&
                                                std::abs(value) <= 1.00001;
                                        });
            });
    }

    std::vector<Instance> pack_instances(std::span<const TrialStar> stars)
    {
        std::vector<Instance> result;
        result.reserve(stars.size());
        std::ranges::transform(
            stars, std::back_inserter(result),
            [](const TrialStar& star)
            {
                return Instance{
                    {static_cast<float>(star.enu.x()),
                     static_cast<float>(star.enu.y()),
                     static_cast<float>(star.enu.z())},
                    static_cast<float>(std::clamp(star.magnitude, -30.0, 31.0)),
                    star.colour,
                    star.animation_key};
            });
        return result;
    }

} // namespace msc::render::trial
