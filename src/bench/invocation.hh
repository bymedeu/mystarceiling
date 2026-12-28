#pragma once

#include "bench/gpu.hh"
#include "bench/options.hh"

#include <string>

namespace msc::bench
{
    struct Runtime;
    // Capture validated effective global settings after initialization. Filter
    // also has an observed getter; iteration counts remain native run data.
    [[nodiscard]] Metadata invocation_metadata(const Arguments&, const Output&,
                                               const std::string& executable,
                                               const Runtime&);
} // namespace msc::bench
