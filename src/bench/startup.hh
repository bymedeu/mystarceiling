#pragma once

#include "bench/gpu.hh"

#include <cstddef>

namespace msc::bench
{
    class Progress;
    struct Workload;

    inline constexpr std::size_t startup_validation_records = 128;
    // Serial peak: fixture + packed CPU records + GL payload + bounded scratch.
    // Validates positive count, checked arithmetic and GL/vector API limits.
    [[nodiscard]] std::size_t planned_startup_bytes(std::size_t count);
    void register_startup_cases(Metadata&, const Workload&, Progress*);
} // namespace msc::bench
