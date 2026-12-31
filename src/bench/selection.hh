#pragma once

#include <cstddef>
#include <iosfwd>

namespace msc::bench
{
    // Uses the initialized framework filter and registry without constructing
    // runners: the public ReportContext(false) gate precedes all execution.
    [[nodiscard]] std::size_t selected_case_count(std::ostream& diagnostics);
} // namespace msc::bench
