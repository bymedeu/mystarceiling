#pragma once

#include "bench/gpu.hh"

#include "appearance_trial_instances.hh"
#include "appearance_trial_private.hh"

#include <benchmark/state.h>
#include <mystarceiling/render/appearance_trial.hh>

#include <cstddef>
#include <span>

namespace msc::bench
{
    void startup_record_identity(benchmark::State&, std::size_t count,
                                 bool buffer_setup);
    void startup_validate_packing(std::span<const render::TrialStar>,
                                  std::span<const render::trial::Instance>);
    void startup_validate_buffer(const render::trial::Resources&,
                                 std::span<const render::trial::Instance>);
    void startup_require_gl();
    void startup_packing_case(benchmark::State&);
    void startup_buffer_case(benchmark::State&, Metadata&);
} // namespace msc::bench
