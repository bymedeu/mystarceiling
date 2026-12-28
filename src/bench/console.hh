#pragma once

#include "bench/gpu.hh"
#include "bench/model.hh"

#include <benchmark/reporter.h>

#include <span>
#include <string>

namespace msc::bench
{
    struct Comparison;
    [[nodiscard]] std::string
    format_console(std::span<const benchmark::BenchmarkReporter::Run>,
                   const Metadata&, const AnalysisOptions& = {},
                   const Comparison* = nullptr, int width = 80);
    [[nodiscard]] std::string
    format_diagnostics(std::span<const benchmark::BenchmarkReporter::Run>,
                       const benchmark::BenchmarkReporter::Context*);
} // namespace msc::bench
