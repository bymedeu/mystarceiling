#pragma once

#include "appearance_trial_private.hh"

#include <glad/gl.h>

#include <array>
#include <map>
#include <span>
#include <string>

namespace msc::bench
{
    using Metadata = std::map<std::string, std::string>;

    class OffscreenContext
    {
    public:
        OffscreenContext(int width, int height, Metadata&);
        OffscreenContext(const OffscreenContext&) = delete;
        OffscreenContext& operator=(const OffscreenContext&) = delete;

    private:
        render::trial::Window window_;
    };

    [[nodiscard]] GLint timestamp_counter_bits();
    void allocate_queries(std::span<GLuint>);
    void record_gpu_timer_metadata(Metadata&, bool passes);

    class GpuTimer
    {
    public:
        GpuTimer();
        ~GpuTimer();
        GpuTimer(const GpuTimer&) = delete;
        GpuTimer& operator=(const GpuTimer&) = delete;
        [[nodiscard]] GLint counter_bits() const noexcept;
        void begin();
        [[nodiscard]] double end_seconds();

    private:
        std::array<GLuint, 2> queries_{};
        GLint bits_{};
    };
} // namespace msc::bench
