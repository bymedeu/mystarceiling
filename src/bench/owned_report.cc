#include "bench/owned_report.hh"
#include <nlohmann/json_fwd.hpp>
#include "bench/owned.hh"

#include <benchmark/state.h>
#include <nlohmann/json.hpp>

#include <initializer_list>
#include <string>

namespace msc::bench
{
    namespace
    {
        using Json = nlohmann::json;

        void memory_counter(benchmark::State& state, const Json& value,
                            const std::string& key)
        {
            if (value.value("available", false) && value.contains("bytes") &&
                value["bytes"].is_number())
                state.counters[key] = value["bytes"].get<double>();
        }

        void memory_counters(benchmark::State& state, const Json& record)
        {
            const auto& memory = record.at("memory");
            memory_counter(state, memory.at("scoped_peak"),
                           "owned_scoped_peak_bytes");
            for (const auto& checkpoint : memory.at("checkpoints"))
                memory_counter(state, checkpoint,
                               "owned_rss_" +
                                   checkpoint.at("name").get<std::string>() +
                                   "_bytes");
        }
    } // namespace

    void owned_counters(benchmark::State& state, const Json& timing,
                        const Json& memory)
    {
        state.counters["owned_protocol_version"] = 1;
        state.counters["owned_task_version"] = 1;
        state.counters["owned_scenario_version"] = 1;
        state.counters["owned_warmup_frames"] = 16;
        state.counters["owned_measured_frames"] = 16;
        for (const auto* key : {"count", "loaded_count", "examined_count",
                                "retained_count", "submitted_count"})
            state.counters[std::string{"owned_"} + key] =
                timing.at(key).get<double>();
        for (const auto* key : {"crc32", "bytes", "version"})
            state.counters[std::string{"owned_input_"} + key] =
                timing.at("fixture").at(key).get<double>();
        for (const auto& [key, value] : timing.at("timing").items())
            if (value.is_number())
                state.counters["owned_" + key] = value.get<double>();
        for (const auto& [key, value] : timing.at("footprint").items())
            if (value.is_number())
                state.counters["owned_" + key] = value.get<double>();
        for (const auto& [key, value] : owned_footprint_ratios(timing).items())
            if (value.is_number() && key.find("_per_") != std::string::npos)
                state.counters["owned_" + key] = value.get<double>();
        memory_counters(state, memory);
    }

    Json owned_document(const OwnedRecords& records)
    {
        auto observations = records.observations;
        for (auto& pair : observations)
            if (pair.contains("timing"))
                pair["data_size"] = owned_footprint_ratios(pair.at("timing"));
        return {{"version", 1},
                {"task_contract_id", "stars/selection_to_render/v1"},
                {"scenario", "Stars only"},
                {"implementation_id", "production_selection_trial_renderer"},
                {"scheduling",
                 "one linked replay per fresh executed worker; "
                 "one fixed native iteration; global repetition count"},
                {"warmup",
                 "one untimed 16-clock replay in each worker; positive native "
                 "benchmark_min_warmup_time is rejected before fixture "
                 "preparation"},
                {"time_units", "seconds; warm frame mean is seconds/frame"},
                {"memory_units", "bytes; process RSS, not VRAM"},
                {"cpu_scope",
                 "selection calling-thread CPU; native CPU is "
                 "parent harness observation"},
                {"layout_policy",
                 "representation, capacity and payload are "
                 "outcomes; task, input, settings and quality are identities"},
                {"observations", observations}};
    }
} // namespace msc::bench
