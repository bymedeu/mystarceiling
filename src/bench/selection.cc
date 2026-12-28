#include "bench/selection.hh"

#include <benchmark/benchmark_api.h>
#include <benchmark/reporter.h>

#include <cstddef>
#include <ostream>
#include <sstream>
#include <vector>

namespace msc::bench
{
    namespace
    {
        class Selection final : public benchmark::BenchmarkReporter
        {
        public:
            bool ReportContext(const Context&) override
            {
                return false;
            }
            void ReportRuns(const std::vector<Run>&) override
            {}
        };
    } // namespace

    std::size_t selected_case_count(std::ostream& diagnostics)
    {
        Selection selection;
        std::ostringstream unused;
        selection.SetOutputStream(&unused);
        selection.SetErrorStream(&diagnostics);
        return benchmark::RunSpecifiedBenchmarks(&selection);
    }
} // namespace msc::bench
