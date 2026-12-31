#include <nlohmann/json_fwd.hpp>
#include <stdlib.h>
#include "bench/gpu.hh"
#include "bench/owned.hh"
#include "bench/owned_report.hh"
#include "bench/progress.hh"
#include "bench/workload.hh"

#include <benchmark/benchmark_api.h>
#include <benchmark/state.h>
#include <benchmark/types.h>
#include <nlohmann/json.hpp>

#include <cerrno>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <memory>
#include <stdexcept>
#include <string>
#include <system_error>
#include <utility>

namespace msc::bench
{
    namespace
    {
        using Json = nlohmann::json;

        class Fixture
        {
        public:
            ~Fixture()
            {
                std::error_code ignored;
                if (!directory_.empty())
                    std::filesystem::remove_all(directory_, ignored);
            }
            Fixture() = default;
            Fixture(const Fixture&) = delete;
            Fixture& operator=(const Fixture&) = delete;
            OwnedRequest request(std::size_t count)
            {
                if (directory_.empty())
                    prepare(count);
                return {OwnedRole::timing, count, directory_ / "catalogue.bin",
                        metadata_.at("crc32").get<std::uint32_t>(),
                        metadata_.at("bytes").get<std::uint64_t>()};
            }
            std::size_t repetition{};

        private:
            void prepare(std::size_t count)
            {
                auto pattern = (std::filesystem::temp_directory_path() /
                                "msc-owned-XXXXXX")
                                   .string();
                if (!::mkdtemp(pattern.data()))
                    throw std::system_error(errno, std::generic_category(),
                                            "Cannot prepare owned fixture");
                directory_ = pattern;
                const auto result = run_owned_child(
                    {OwnedRole::fixture, count, directory_ / "catalogue.bin"});
                metadata_ = result.at("fixture");
            }
            std::filesystem::path directory_;
            Json metadata_;
        };

        void stage(Progress* progress, const char* name)
        {
            if (progress)
                progress->owned_stage(name);
        }

        void validate_schedule(const Metadata& metadata)
        {
            const auto found =
                metadata.find("msc_benchmark_min_warmup_time_effective");
            if (found == metadata.end())
                return;
            const auto& text = found->second;
            double seconds{};
            const auto parsed = std::from_chars(
                text.data(), text.data() + text.size(), seconds);
            if (parsed.ec != std::errc{} ||
                parsed.ptr != text.data() + text.size() || seconds != 0)
                throw std::runtime_error(
                    "Owned fixed replay requires benchmark_min_warmup_time=0; "
                    "positive native warmup would add unreported replays");
        }

        void environment(Metadata& metadata, const Json& worker)
        {
            for (const auto& [key, value] : worker.at("environment").items())
                metadata[key] = value.get<std::string>();
        }

        void memory_replay(Json& paired, OwnedRequest request,
                           Progress* progress)
        {
            request.role = OwnedRole::memory;
            stage(progress, "memory replay");
            paired["memory"] = run_owned_child(request);
            if (paired.at("timing").at("environment") !=
                paired.at("memory").at("environment"))
                throw std::runtime_error(
                    "Owned timing/memory worker environment differs");
            paired["status"] = "ok";
        }

        void replay(benchmark::State& state, Fixture& fixture,
                    Metadata& metadata, Progress* progress,
                    OwnedRecords* records)
        {
            const auto count = static_cast<std::size_t>(state.range(0));
            stage(progress, "fixture preparation");
            auto request = fixture.request(count);
            Json paired{
                {"case_id",
                 "owned/star_replay/" + std::to_string(count) + "/manual_time"},
                {"repetition_id", fixture.repetition++},
                {"status", "incomplete"}};
            stage(progress, "timing replay");
            paired["timing"] = run_owned_child(request);
            environment(metadata, paired["timing"]);
            if (records)
                records->observations.push_back(paired);
            memory_replay(paired, request, progress);
            if (records)
                records->observations.back() = paired;
            owned_counters(state, paired["timing"], paired["memory"]);
            state.SetIterationTime(paired["timing"]["timing"]
                                       .at("selection_to_first_frame_seconds")
                                       .get<double>());
        }

        void invoke(benchmark::State& state, Fixture& fixture,
                    Metadata& metadata, Progress* progress,
                    OwnedRecords* records)
        {
            state.SetLabel("Stars only; fixed linked replay; fresh workers");
            try
            {
                validate_schedule(metadata);
                for (auto _ : state)
                    replay(state, fixture, metadata, progress, records);
            }
            catch (const std::exception& error)
            {
                state.SkipWithError(error.what());
            }
        }
    } // namespace

    void register_owned_cases(Metadata& metadata, const Workload& workload,
                              Progress* progress, OwnedRecords* records)
    {
        for (const auto count : workload.counts)
        {
            // Benchmark owns copies of this callback. Shared ownership keeps
            // the one lazy fixture alive until the last registered copy is
            // cleared.
            const auto fixture = std::make_shared<Fixture>();
            benchmark::RegisterBenchmark(
                "owned/star_replay",
                [fixture, &metadata, progress, records](benchmark::State& state)
                { invoke(state, *fixture, metadata, progress, records); })
                ->Arg(count)
                ->Setup(
                    [progress](const benchmark::State& state)
                    {
                        if (progress)
                            progress->case_started(state);
                    })
                ->Iterations(1)
                ->UseManualTime()
                ->Unit(benchmark::kMillisecond);
        }
    }
} // namespace msc::bench
