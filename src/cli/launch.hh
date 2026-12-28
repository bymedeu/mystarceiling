#pragma once

#include <functional>
#include <iosfwd>
#include <mystarceiling/catalogue/binary_catalogue.hh>

#include "config.hh"
#include "view_scene.hh"
#include "view_time.hh"

namespace msc::cli
{
    struct PreparedView
    {
        PreparedView(ViewScene scene, ResolvedViewTime time,
                     catalogue::SelectionStop selection_stop);

        ViewScene scene;
        ResolvedViewTime time;
        catalogue::SelectionStop selection_stop;
    };

    [[nodiscard]] PreparedView prepare_view(const Settings& settings,
                                            ViewClock clock = system_view_time);
    int run_cli(int argc, const char* const* argv, std::ostream& output,
                std::ostream& errors,
                const std::function<void(ViewScene)>& show);
} // namespace msc::cli
