#include "bench/gpu_kernels.hh"

#include "bench/fixtures.hh"
#include "bench/gpu_lighting.hh"

#include <mystarceiling/core/appearance/scintillation.hh>
#include <mystarceiling/render/appearance_trial.hh>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <format>
#include <limits>
#include <numbers>
#include <span>
#include <stdexcept>
#include <utility>
#include <vector>

namespace msc::bench
{
    namespace
    {
        double packed(double value)
        {
            const auto uploaded = static_cast<float>(value);
            return uploaded;
        }

        double float_roundoff(double operations)
        {
            constexpr auto epsilon = std::numeric_limits<float>::epsilon();
            return operations * epsilon / (1 - operations * epsilon);
        }

        std::pair<double, double>
        wave_error(const core::appearance::ScintillationFrame& frame,
                   double horizon, double colour_delay)
        {
            // Harness cosine accuracy contract: absolute error <= 2^-14.
            // Weighted error uses absolute amplitudes, including signed bands.
            constexpr auto epsilon = std::numeric_limits<float>::epsilon();
            constexpr double cosine_error = 0x1p-14;
            double amplitude{}, error{};
            for (const auto& band : frame)
            {
                const double weight = std::abs(band[1]);
                const auto delay = band[2] * colour_delay * horizon;
                const auto angle_error = 2 * std::numbers::pi *
                    (2 * epsilon + float_roundoff(6) * (1 + delay));
                amplitude += weight;
                error += weight * (cosine_error + angle_error);
            }
            error += float_roundoff(25) * amplitude * (1 + cosine_error);
            return {amplitude, error};
        }

        double
        twinkle_tolerance(double z,
                          const core::appearance::ScintillationFrame& frame,
                          const core::appearance::TwinkleSettings& settings)
        {
            // Propagate the wave-sum bound through scaling and response.
            // Derivation/characterization: M3 slice 7 numerical contract.
            constexpr auto epsilon = std::numeric_limits<float>::epsilon();
            const auto horizon = 1 - std::clamp(z, 0.0, 1.0);
            const auto factor = settings.zenith_fraction +
                (1 - settings.zenith_fraction) * horizon * horizon;
            if (settings.strength * factor == 0)
                return 0;
            const auto [amplitude, signal_error] =
                wave_error(frame, horizon, settings.colour_delay);
            const auto deviation_error = settings.strength * factor *
                (signal_error + float_roundoff(8) * (amplitude + signal_error));
            // Global response derivative <=10; 32 eps also covers response
            // arithmetic and the required native tanh accuracy <=4 eps.
            return 10 * deviation_error + 32 * epsilon;
        }

        void near(double actual, double expected, double tolerance)
        {
            if (!std::isfinite(actual) ||
                std::abs(actual - expected) > tolerance)
                throw std::runtime_error("GPU kernel reference check failed");
        }

        std::size_t output_evaluations(GpuKernel kernel, std::size_t stars,
                                       const render::TrialSettings& settings)
        {
            if (!render::valid_trial_settings(settings) ||
                kernel < GpuKernel::project_visibility ||
                kernel > GpuKernel::rays)
                throw std::runtime_error(
                    "Invalid GPU kernel validation settings");
            (void)planned_kernel_bytes(stars);
            if (vertex_kernel(kernel))
                return stars * (kernel == GpuKernel::twinkle ? 1 : 4);
            return static_cast<std::size_t>(settings.width) *
                static_cast<std::size_t>(settings.height);
        }

        void check_twinkle(std::span<const render::TrialStar> stars,
                           const render::TrialSettings& settings,
                           std::span<const float> output, std::size_t index)
        {
            const auto frame = core::appearance::scintillation_frame(
                gpu_kernel_time_seconds, gpu_kernel_exposure_seconds);
            const core::appearance::TwinkleSettings uploaded{
                packed(settings.twinkle.strength),
                packed(settings.twinkle.zenith_fraction),
                packed(settings.twinkle.colour_delay)};
            const auto z = packed(stars[index].enu.z());
            const auto expected = core::appearance::sample_twinkle(
                stars[index].animation_key, frame, z, uploaded);
            const auto tolerance = twinkle_tolerance(z, frame, uploaded);
            for (std::size_t c = 0; c < expected.size(); ++c)
            {
                const double actual = output[index * 3 + c];
                constexpr double response_error =
                    32 * std::numeric_limits<float>::epsilon();
                if (!std::isfinite(actual) ||
                    std::abs(actual - expected[c]) > tolerance ||
                    actual < .1 - response_error ||
                    actual > 1.9 + response_error)
                    throw std::runtime_error(std::format(
                        "GPU twinkle reference check failed: index={} "
                        "channel={} actual={:.17g} expected={:.17g} "
                        "tolerance={:.17g} key=({}, {}) packed_z={:.17g} "
                        "strength={:.17g} zenith_fraction={:.17g} "
                        "colour_delay={:.17g} packed_twinkle=({:.17g}, "
                        "{:.17g}, {:.17g}) seconds={:.17g} exposure={:.17g}",
                        index, c, actual, expected[c], tolerance,
                        stars[index].animation_key.low,
                        stars[index].animation_key.high, z,
                        settings.twinkle.strength,
                        settings.twinkle.zenith_fraction,
                        settings.twinkle.colour_delay, uploaded.strength,
                        uploaded.zenith_fraction, uploaded.colour_delay,
                        gpu_kernel_time_seconds, gpu_kernel_exposure_seconds));
            }
        }

        void check_vertex(GpuKernel kernel,
                          std::span<const render::TrialStar> stars,
                          const render::TrialSettings& settings,
                          std::span<const float> output, std::size_t index)
        {
            if (kernel == GpuKernel::twinkle)
                return check_twinkle(stars, settings, output, index);
            const auto expected = reference_projection(
                stars[index / 4], static_cast<unsigned>(index % 4), settings);
            for (std::size_t c = 0; c < expected.size(); ++c)
                near(output[index * 6 + c], expected[c],
                     64 * std::numeric_limits<float>::epsilon() *
                         (1 + std::abs(expected[c])));
        }

        void check_pixel(GpuKernel kernel,
                         const render::TrialSettings& settings,
                         std::span<const float> output,
                         std::span<const KernelRay> rays, std::size_t index)
        {
            const auto width = static_cast<std::size_t>(settings.width);
            const auto radius = packed(kernel_support(settings));
            const auto x = (2 * (static_cast<double>(index % width) + .5) /
                                settings.width -
                            1) *
                radius;
            const auto y = (2 * (static_cast<double>(index / width) + .5) /
                                settings.height -
                            1) *
                radius;
            std::array<double, 4> expected{0, 0, 0, 1};
            if (kernel == GpuKernel::core_halo)
            {
                const auto pair = reference_core_halo(x, y, settings);
                expected = {pair[0], pair[1], pair[0] + pair[1], 1};
            }
            else
                for (int i = 0; i < settings.ray_count; ++i)
                    expected[0] += reference_ray(
                        x, y, rays[static_cast<std::size_t>(i)], settings);
            // Raster interpolation/float exp errors are bounded against peak
            // density; relative error alone is ill-conditioned in far tails.
            const auto peak = 1 /
                (2 * std::numbers::pi *
                 (settings.core_width * settings.core_width + 1.0 / 12));
            for (std::size_t c = 0; c < expected.size(); ++c)
                near(output[index * 4 + c], expected[c], 3e-5 * peak);
        }
    } // namespace

    std::vector<render::TrialStar> kernel_fixture(std::size_t count)
    {
        auto result = render_fixture(count);
        const std::array boundaries{
            render::TrialStar{{0, 0, 1}, 6, {255, 128, 32}, {0, 0}},
            render::TrialStar{{0, 1, 0}, -1, {255, 128, 32}, {1, 2}},
            render::TrialStar{{0, 0, -1}, -1, {255, 128, 32}, {3, 4}},
            render::TrialStar{{0, 0, 1}, 6.0001, {255, 128, 32}, {5, 6}},
            render::TrialStar{{0, 1, 0x1p-20}, 0, {255, 128, 32}, {7, 8}},
            render::TrialStar{{0, 1, -0x1p-20}, 0, {255, 128, 32}, {9, 10}},
            render::TrialStar{{0, .7071067811865476, .7071067811865476},
                              0,
                              {255, 128, 32},
                              {11, 12}},
            render::TrialStar{{0, .8, .6}, 0, {255, 128, 32}, {13, 14}}};
        std::copy_n(boundaries.begin(), std::min(count, boundaries.size()),
                    result.begin());
        return result;
    }

    double kernel_support(const render::TrialSettings& settings)
    {
        const auto sigma = std::max({settings.core_width, settings.halo_width,
                                     settings.ray_length, settings.ray_width});
        return settings.support_sigma * std::sqrt(sigma * sigma + 1.0 / 12);
    }

    std::array<double, 6>
    reference_projection(const render::TrialStar& star, unsigned corner,
                         const render::TrialSettings& settings)
    {
        const auto radius = packed(kernel_support(settings));
        const auto ox = (corner % 2 == 0 ? -1 : 1) * radius;
        const auto oy = (corner < 2 ? -1 : 1) * radius;
        const auto z = packed(star.enu.z());
        const auto magnitude = packed(std::clamp(star.magnitude, -30.0, 31.0));
        if (z <= 0 || magnitude > packed(settings.limiting_magnitude))
            return {2, 2, 2, 1, ox, oy};
        return {packed(star.enu.x()) * settings.height / settings.width +
                    2 * ox / settings.width * z,
                packed(star.enu.y()) + 2 * oy / settings.height * z,
                0,
                z,
                ox,
                oy};
    }

    std::array<double, 2>
    reference_core_halo(double x, double y,
                        const render::TrialSettings& settings)
    {
        const auto density = [x, y](double sigma)
        {
            const auto variance = packed(sigma) * packed(sigma) + 1.0 / 12;
            return std::exp(-(x * x + y * y) / (2 * variance)) /
                (2 * std::numbers::pi * variance);
        };
        return {(1 - packed(settings.halo_fraction) -
                 packed(settings.ray_fraction)) *
                    density(settings.core_width),
                packed(settings.halo_fraction) * density(settings.halo_width)};
    }

    double reference_ray(double x, double y, const KernelRay& ray,
                         const render::TrialSettings& settings)
    {
        const auto along = x * ray[0] + y * ray[1];
        if (along < 0)
            return 0;
        const auto across = -x * ray[1] + y * ray[0];
        const auto sigma = packed(settings.ray_length) * ray[2];
        const auto length = std::sqrt(sigma * sigma + 1.0 / 12);
        const auto width = std::sqrt(
            packed(settings.ray_width) * packed(settings.ray_width) + 1.0 / 12);
        return ray[3] *
            std::exp(-.5 *
                     (along * along / (length * length) +
                      across * across / (width * width))) /
            (std::numbers::pi * length * width);
    }

    void validate_kernel_output(GpuKernel kernel,
                                std::span<const render::TrialStar> stars,
                                const render::TrialSettings& settings,
                                std::span<const float> output,
                                std::span<const KernelRay> rays)
    {
        if (lighting_kernel(kernel))
            return LightingReference{kernel, stars, settings}.validate(output);
        const auto evaluations =
            output_evaluations(kernel, stars.size(), settings);
        const std::size_t components =
            vertex_kernel(kernel) ? (kernel == GpuKernel::twinkle ? 3 : 6) : 4;
        if (evaluations == 0 || output.size() != evaluations * components)
            throw std::runtime_error("GPU kernel output size check failed");
        if (kernel == GpuKernel::rays &&
            rays.size() < static_cast<std::size_t>(settings.ray_count))
            throw std::runtime_error("GPU kernel ray input size check failed");
        const auto check = [&](std::size_t i)
        {
            if (vertex_kernel(kernel))
                check_vertex(kernel, stars, settings, output, i);
            else
                check_pixel(kernel, settings, output, rays, i);
        };
        // Validation is outside the timed interval: reject corruption anywhere,
        // including unsampled stars, image tails and nonfinite components.
        for (std::size_t i = 0; i < evaluations; ++i)
            check(i);
    }
} // namespace msc::bench
