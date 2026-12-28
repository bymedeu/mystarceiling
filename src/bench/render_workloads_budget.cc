#include "bench/render_workloads.hh"

#include "appearance_trial_private.hh"

#include <glad/gl.h>
#include <mystarceiling/render/appearance_trial.hh>

#include <algorithm>
#include <cstddef>
#include <limits>
#include <stdexcept>

namespace msc::bench
{
    namespace
    {
        std::size_t multiply(std::size_t a, std::size_t b)
        {
            if (b != 0 && a > std::numeric_limits<std::size_t>::max() / b)
                throw std::runtime_error("Render workload allocation overflow");
            return a * b;
        }

        std::size_t add(std::size_t a, std::size_t b)
        {
            if (a > std::numeric_limits<std::size_t>::max() - b)
                throw std::runtime_error("Render workload allocation overflow");
            return a + b;
        }
    } // namespace

    std::size_t
    planned_render_workload_bytes(std::size_t count,
                                  const render::TrialSettings& settings)
    {
        if (!render::valid_trial_settings(settings) || count == 0 ||
            count >
                static_cast<std::size_t>(std::numeric_limits<GLsizei>::max()))
            throw std::runtime_error(
                "Render workload settings/count exceed API limits");
        const auto stars = multiply(count, sizeof(render::TrialStar));
        const auto packed = multiply(count, render::trial::instance_stride());
        if (packed >
            static_cast<std::size_t>(std::numeric_limits<GLsizeiptr>::max()))
            throw std::runtime_error(
                "Render workload buffer exceeds GLsizeiptr");
        const auto width = static_cast<std::size_t>(settings.width);
        const auto height = static_cast<std::size_t>(settings.height);
        const auto row = multiply(width, 4 * sizeof(GLfloat));
        const auto attachment = multiply(row, height);
        const auto columns = (width + centre_density_tile_pixels - 1) /
            centre_density_tile_pixels;
        const auto rows = (height + centre_density_tile_pixels - 1) /
            centre_density_tile_pixels;
        const auto bins =
            multiply(multiply(columns, rows), sizeof(std::size_t));
        // Diagnostics finish before upload; packing finishes before resize.
        // Validation scans one row at a time; before/after buffers do not
        // coexist.
        const auto upload = add(stars, multiply(2, packed));
        const auto validation = add(add(stars, packed), add(attachment, row));
        return std::max({add(stars, bins), upload, validation});
    }
} // namespace msc::bench
