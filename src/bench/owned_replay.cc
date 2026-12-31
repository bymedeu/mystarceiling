#include <nlohmann/json_fwd.hpp>
#include "bench/fixtures.hh"
#include "bench/owned.hh"

#include "appearance_trial_private.hh"
#include "bench/gpu.hh"
#include "bench/owned_fixture_private.hh"
#include "bench/owned_replay_private.hh"
#include "bench/startup_clock.hh"
#include "cli/scene_stars.hh"

#include <mystarceiling/catalogue/binary_catalogue.hh>
#include <mystarceiling/catalogue/catalogue_star.hh>
#include <mystarceiling/render/appearance_trial.hh>
#include <nlohmann/json.hpp>

#include <cstddef>
#include <ctime>
#include <span>
#include <stdexcept>
#include <utility>
#include <vector>

namespace msc::bench
{
    namespace
    {
        struct Replay
        {
            render::TrialSettings settings;
            OwnedTiming timing;
            OwnedFootprint footprint;
            std::vector<render::TrialStar> stars;
            timespec outer_begin{};
        };

        std::vector<catalogue::CatalogueStar> load(const OwnedRequest& request)
        {
            auto result =
                catalogue::read_binary_catalogue(request.fixture_path);
            if (!result)
                throw std::runtime_error(result.error().detail);
            if (result->size() != request.count)
                throw std::runtime_error(
                    "Owned decoded catalogue count mismatch");
            return std::move(*result);
        }

        void select(Replay& replay, const OwnedRequest& request,
                    OwnedMemory& memory)
        {
            auto catalogue = load(request);
            replay.footprint.catalogue_size = catalogue.size();
            replay.footprint.catalogue_capacity = catalogue.capacity();
            memory.checkpoint("loaded");
            const auto observer = owned_observer();
            const auto rotation = owned_rotation();
            replay.outer_begin = startup_clock_read(startup_wall_clock);
            const auto wall_begin = startup_clock_read(startup_wall_clock);
            const auto cpu_begin = startup_clock_read(startup_thread_clock);
            replay.stars =
                cli::prepare_above_horizon_stars(catalogue, observer, rotation);
            const auto cpu_end = startup_clock_read(startup_thread_clock);
            const auto wall_end = startup_clock_read(startup_wall_clock);
            replay.timing.selection_wall =
                startup_elapsed(wall_begin, wall_end, true);
            replay.timing.selection_cpu =
                startup_elapsed(cpu_begin, cpu_end, false);
            replay.footprint.scene_size = replay.stars.size();
            replay.footprint.scene_capacity = replay.stars.capacity();
            memory.checkpoint("selected");
            std::vector<catalogue::CatalogueStar>{}.swap(catalogue);
            memory.checkpoint("released");
        }

        void initialize(render::trial::Resources& resources,
                        const Replay& replay)
        {
            auto result = render::trial::initialize(resources, replay.stars,
                                                    replay.settings);
            if (!result)
                throw std::runtime_error(result.error());
            result = render::trial::resize(resources, replay.settings.width,
                                           replay.settings.height);
            if (!result)
                throw std::runtime_error(result.error());
        }

        void frames(render::trial::Resources& resources, Replay& replay)
        {
            const auto clocks = replay_clocks();
            for (const auto& clock : clocks)
                owned_complete_frame(resources, {replay.settings, clock});
            for (std::size_t i = 0; i < clocks.size(); ++i)
            {
                const render::trial::State state{replay.settings, clocks[i]};
                const auto begin = startup_clock_read(startup_wall_clock);
                owned_complete_frame(resources, state);
                const auto end = startup_clock_read(startup_wall_clock);
                replay.timing.frames[i] = startup_elapsed(begin, end, true);
            }
        }

        nlohmann::json result(const OwnedRequest& request, const Replay& replay,
                              nlohmann::json memory,
                              const Metadata& environment)
        {
            auto fixture =
                owned_fixture_metadata(request.fixture_path, request.count);
            if (fixture.at("crc32") != request.fixture_crc32 ||
                fixture.at("bytes") != request.fixture_bytes)
                throw std::runtime_error(
                    "Owned fixture checksum/length mismatch");
            return {{"protocol_version", 1},
                    {"role",
                     request.role == OwnedRole::memory ? "memory" : "timing"},
                    {"status", "ok"},
                    {"count", request.count},
                    {"loaded_count", replay.footprint.catalogue_size},
                    {"examined_count", replay.footprint.catalogue_size},
                    {"retained_count", replay.stars.size()},
                    {"submitted_count", replay.stars.size()},
                    {"fixture", fixture},
                    {"settings", owned_settings_json(replay.settings)},
                    {"timing", owned_timing_json(replay.timing)},
                    {"footprint",
                     owned_footprint_json(replay.footprint, replay.settings,
                                          request.fixture_bytes)},
                    {"memory", std::move(memory)},
                    {"environment", environment}};
        }

        nlohmann::json render_replay(const OwnedRequest& request,
                                     Replay& replay, OwnedMemory& memory)
        {
            Metadata environment;
            const render::trial::State first_state{replay.settings,
                                                   replay_clocks().front()};
            const auto begin = startup_clock_read(startup_wall_clock);
            OffscreenContext context{replay.settings.width,
                                     replay.settings.height, environment};
            memory.checkpoint("context");
            render::trial::Resources resources;
            initialize(resources, replay);
            owned_complete_frame(resources, first_state);
            const auto first_end = startup_clock_read(startup_wall_clock);
            const auto outer_end = startup_clock_read(startup_wall_clock);
            replay.timing.preparation = startup_elapsed(begin, first_end, true);
            replay.timing.outer =
                startup_elapsed(replay.outer_begin, outer_end, true);
            replay.footprint.packed_capacity = resources.packed_host_capacity;
            memory.checkpoint("ready");
            frames(resources, replay);
            memory.checkpoint("steady");
            auto memory_record = memory.finish();
            // No correctness readback, scratch or streamed reference before the
            // RAM endpoint. Timing mode has no memory observation hooks
            // enabled.
            validate_owned_survivors(request.count, replay.stars);
            validate_owned_gpu(resources, replay.stars);
            return result(request, replay, std::move(memory_record),
                          environment);
        }
    } // namespace

    nlohmann::json run_owned_replay(const OwnedRequest& request)
    {
        if (request.role == OwnedRole::fixture)
            throw std::runtime_error(
                "Fixture request cannot run an owned replay");
        (void)planned_owned_bytes(request.count);
        Replay replay;
        OwnedMemory memory{request.role == OwnedRole::memory};
        select(replay, request, memory);
        return render_replay(request, replay, memory);
    }
} // namespace msc::bench
