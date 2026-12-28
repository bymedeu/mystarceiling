#pragma once

#include "bench/gpu.hh"

namespace msc::bench
{
    class Progress;
    struct OwnedRecords;
    struct Workload;
    void register_cases(Metadata&, const Workload&, Progress* = nullptr,
                        OwnedRecords* = nullptr);
    void register_cases(Metadata&, Progress* = nullptr);
} // namespace msc::bench
