#include "launch.hh"

#include <CLI/CLI.hpp>
#include <algorithm>
#include <cstdlib>
#include <exception>
#include <functional>
#include <mystarceiling/catalogue/binary_catalogue.hh>
#include <mystarceiling/core/time/earth_rotation.hh>
#include <mystarceiling/core/time/playback_clock.hh>
#include <mystarceiling/render/appearance_trial.hh>
#include <ostream>
#include <spdlog/spdlog.h>
#include <stdexcept>
#include <string>
#include <utility>

#include "catalogue_commands.hh"
#include "config.hh"
#include "location.hh"
#include "logging.hh"
#include "scene_stars.hh"
#include "view_scene.hh"
#include "view_time.hh"

namespace msc::cli
{
    PreparedView::PreparedView(ViewScene scene, ResolvedViewTime time,
                               catalogue::SelectionStop selection_stop) :
        scene{std::move(scene)}, time{std::move(time)},
        selection_stop{selection_stop}
    {}

    PreparedView prepare_view(const Settings& settings, ViewClock clock)
    {
        if (!settings.location)
            throw std::runtime_error(
                "Missing view location. Set --location or [view].location.");
        const auto location = resolve_location(*settings.location);
        auto time = resolve_view_time(settings.time, settings.timezone,
                                      location.timezone, clock);
        const auto selection = catalogue::read_catalogue_selection(
            settings.catalogue, settings.quantity, settings.magnitude);
        if (!selection)
            throw std::runtime_error("Binary catalogue read failed: " +
                                     selection.error().detail);
        const auto rotation =
            core::time::earth_rotation_angle(time.approximate_ut1);
        auto scene = make_view_scene(selection->stars, location.observer,
                                     rotation, HorizonSelection::AllDirections);
        scene.playback = {
            time.instant,           first_view_instant,
            last_view_instant,      settings.playback,
            settings.playback_keys, location.observer.get_latitude()};
        return {std::move(scene), std::move(time), selection->stop};
    }

    namespace
    {
        struct Commands
        {
            CLI::App* build{};
            CLI::App* info{};
            bool force{};
        };

        void add_view_options(CLI::App& view, Overrides& overrides)
        {
            view.add_option("--catalogue,--path", overrides.catalogue,
                            "Prepared binary catalogue");
            view.add_option(
                "--quantity", overrides.quantity,
                "Catalogue quantity or magnitude-mode cap (minimum 64)");
            view.add_option("--magnitude", overrides.magnitude,
                            "Inclusive G-like magnitude admission limit");
            view.add_option("--location", overrides.location,
                            "Observer city and country or coordinates");
            view.add_option("--time", overrides.time,
                            "One sky timestamp or now");
            view.add_option("--timezone", overrides.timezone,
                            "IANA timezone for a timestamp without an offset");
            view.add_option(
                "--time-paused", overrides.time_paused,
                "Start astronomical playback paused (true or false)");
            view.add_option("--time-speed", overrides.time_speed,
                            "Initial playback percentage (100 is real time)");
        }

        void add_options(CLI::App& app, CLI::App& view, Overrides& overrides,
                         Commands& commands)
        {
            app.add_option("--config", overrides.config,
                           "TOML configuration path");
            app.add_option("--log-file", overrides.log_file,
                           "Log file (empty uses stderr)");
            app.add_option("--log-level", overrides.log_level,
                           "trace/debug/info/warning/error/critical/off");
            add_view_options(view, overrides);
            auto* catalogue = app.add_subcommand(
                "catalogue", "Prepare or inspect a catalogue");
            catalogue->require_subcommand(1);
            catalogue->fallthrough();
            commands.build = catalogue->add_subcommand(
                "build", "Build a Hipparcos-first catalogue");
            commands.info = catalogue->add_subcommand(
                "info", "Show catalogue path, record count and size");
            commands.build->fallthrough();
            commands.info->fallthrough();
            commands.build->add_option("--gaia", overrides.gaia,
                                       "Ordered Gaia gzip CSV");
            commands.build->add_option("--hipparcos", overrides.hipparcos,
                                       "Prepared Hipparcos supplement");
            commands.build->add_option(
                "--capacity", overrides.capacity,
                "Exact stored record count (at least 64)");
            commands.build->add_option("--catalogue,--path",
                                       overrides.catalogue,
                                       "Destination binary catalogue");
            commands.build->add_flag("--force", commands.force,
                                     "Replace an existing catalogue");
            commands.info->add_option("--catalogue,--path", overrides.catalogue,
                                      "Prepared binary catalogue");
        }

        void report_time(const ResolvedViewTime& time,
                         const render::PlaybackView& playback,
                         std::ostream& output)
        {
            const core::time::PlaybackClock initial{playback.initial,
                                                    playback.first,
                                                    playback.last,
                                                    {},
                                                    playback.settings};
            output << "Sky starts at " << time.effective_local << " ("
                   << time.zone << ", " << time.zone_source << ")\n"
                   << "Playback " << (initial.paused() ? "paused" : "running")
                   << " (speed: "
                   << core::time::format_playback_speed(initial.speed())
                   << ", forward)\n"
                   << "Replay with --time " << time.utc << '\n';
            if (time.historical_approximation)
                output << "Approximate historical sky using J2016 directions "
                          "and a simplified Earth rotation model.\n";
            else
                output << "Approximate J2016 sky\n";
        }

        const char* stop_reason(catalogue::SelectionStop stop)
        {
            using enum catalogue::SelectionStop;
            switch (stop)
            {
            case FileEnd:
                return "file end";
            case QuantityCap:
                return "quantity cap";
            case MagnitudeBoundary:
                return "magnitude boundary";
            }
            return "unknown";
        }

        void report_scene(const PreparedView& view, std::ostream& output)
        {
            const auto& scene = view.scene;
            const auto above_horizon = std::ranges::count_if(
                scene.stars,
                [](const render::TrialStar& star) { return star.enu.z() > 0; });
            output << "Catalogue: " << scene.stars.size() << " loaded sources, "
                   << above_horizon << " above the geometric horizon at launch"
                   << "; selection stopped at "
                   << stop_reason(view.selection_stop) << ".\n";
            spdlog::info("MSC viewer: {} loaded sources, {} above-horizon "
                         "at launch; G-like limit {} applied by the renderer.",
                         scene.stars.size(), above_horizon,
                         scene.settings.limiting_magnitude);
        }
    } // namespace

    namespace
    {
        void execute(const Commands& commands, const Settings& settings,
                     std::ostream& output,
                     const std::function<void(ViewScene)>& show)
        {
            if (commands.build->parsed())
                check_build_paths(settings, commands.force);
            check_log_paths(settings);
            const ScopedLogging logging{settings.log_file, settings.log_level};
            if (commands.build->parsed())
                build_catalogue(settings, commands.force, output);
            else if (commands.info->parsed())
                catalogue_info(settings, output);
            else
            {
                auto view = prepare_view(settings);
                report_time(view.time, view.scene.playback, output);
                report_scene(view, output);
                output.flush();
                show(std::move(view.scene));
            }
        }
    } // namespace

    int run_cli(int argc, const char* const* argv, std::ostream& output,
                std::ostream& errors,
                const std::function<void(ViewScene)>& show)
    {
        CLI::App app{"MyStarCeiling catalogue tools and viewer", "msc"};
        app.set_version_flag("--version", MSC_PROJECT_VERSION);
        app.require_subcommand(1);
        auto* view =
            app.add_subcommand("view", "Display the animated star ceiling");
        view->fallthrough();
        Overrides overrides;
        Commands commands{};
        add_options(app, *view, overrides, commands);
        try
        {
            if (argc == 1)
            {
                output << app.help();
                return EXIT_SUCCESS;
            }
            app.parse(argc, argv);
            execute(commands, load_settings(overrides, view->parsed()), output,
                    show);
            return EXIT_SUCCESS;
        }
        catch (const CLI::ParseError& error)
        {
            return app.exit(error, output, errors);
        }
        catch (const InsufficientStars& error)
        {
            errors << "msc: " << error.what() << '\n';
            suggest_capacity(argc, argv, error.available(), errors);
        }
        catch (const std::exception& error)
        {
            errors << "msc: " << error.what() << '\n';
        }
        return EXIT_FAILURE;
    }
} // namespace msc::cli
