#pragma once

#include "bench/owned.hh"

#include <benchmark/reporter.h>
#include <benchmark/state.h>
#include <nlohmann/json.hpp>

#include <span>
#include <string>

namespace msc::bench
{
    struct Comparison;
    [[nodiscard]] nlohmann::json owned_document(const OwnedRecords&);
    [[nodiscard]] nlohmann::json owned_footprint_ratios(const nlohmann::json&);
    void owned_counters(benchmark::State&, const nlohmann::json& timing,
                        const nlohmann::json& memory);
    [[nodiscard]] std::string
    owned_console(std::span<const benchmark::BenchmarkReporter::Run>,
                  const Comparison*, int width);
} // namespace msc::bench
