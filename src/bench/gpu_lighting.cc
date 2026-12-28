#include "bench/gpu_lighting.hh"

#include "bench/gpu_kernels.hh"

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

namespace msc::bench
{
    namespace
    {
        namespace appearance = core::appearance;
        constexpr double epsilon = std::numeric_limits<float>::epsilon();

        struct Estimate
        {
            std::array<double, 3> value{}, error{};
        };

        double gamma(double operations)
        {
            return operations * epsilon / (1 - operations * epsilon);
        }

        double packed(double value)
        {
            const auto uploaded = static_cast<float>(value);
            return uploaded;
        }

        double magnitude(const render::TrialStar& star)
        {
            return packed(std::clamp(star.magnitude, -30.0, 31.0));
        }

        double flux_relative_error(double mag)
        {
            // Falsifiable harness profile, NOT a GLSL 3.30 guarantee:
            // GLSL 4.20 section 4.7.1 precision profile, qualified on 3.30.
            // log2 <=3 ulps; exp2 <=(3+2*abs(argument)) ulps.
            // registry.khronos.org/OpenGL/specs/gl/GLSLangSpec.4.20.pdf
            const auto t = -.4 * std::clamp(mag, -30.0, 30.0);
            const auto dt = std::abs(t) * gamma(1) +
                std::abs(std::clamp(mag, -30.0, 30.0)) *
                    std::abs(packed(-.4) + .4) * (1 + gamma(1));
            const auto logarithm = std::log2(10.0);
            const auto rounded = static_cast<float>(logarithm);
            const auto log_error = 3.0 *
                (std::nextafter(rounded,
                                std::numeric_limits<float>::infinity()) -
                 rounded);
            const auto ds = dt * logarithm + (std::abs(t) + dt) * log_error +
                gamma(1) * (std::abs(t) + dt) * (logarithm + log_error);
            // A positive normal output's ulp/value is at most epsilon.
            const auto native_error =
                (3 + 2 * (std::abs(t * logarithm) + ds)) * epsilon;
            return std::expm1(std::numbers::ln2 * ds) * (1 + native_error) +
                native_error;
        }

        std::pair<double, double> flux(double mag)
        {
            const auto value =
                std::pow(10.0, -.4 * std::clamp(mag, -30.0, 30.0));
            return {value, value * flux_relative_error(mag)};
        }

        std::pair<double, double>
        wave_error(const appearance::ScintillationFrame& frame, double horizon,
                   double colour_delay)
        {
            // Same input-dependent cosine contract as legacy twinkle:
            // |cos error| <=2^-14; signed amplitudes enter by absolute value.
            constexpr double cosine_error = 0x1p-14;
            double amplitude{}, error{};
            for (const auto& band : frame)
            {
                const auto weight = std::abs(band[1]);
                const auto delay = band[2] * colour_delay * horizon;
                const auto angle_error = 2 * std::numbers::pi *
                    (2 * epsilon + gamma(6) * (1 + delay));
                amplitude += weight;
                error += weight * (cosine_error + angle_error);
            }
            error += gamma(25) * amplitude * (1 + cosine_error);
            return {amplitude, error};
        }

        double twinkle_error(double z,
                             const appearance::ScintillationFrame& frame,
                             const appearance::TwinkleSettings& settings)
        {
            const auto horizon = 1 - std::clamp(z, 0.0, 1.0);
            const auto factor = settings.zenith_fraction +
                (1 - settings.zenith_fraction) * horizon * horizon;
            if (settings.strength * factor == 0)
                return 0;
            const auto [amplitude, signal_error] =
                wave_error(frame, horizon, settings.colour_delay);
            const auto deviation_error = settings.strength * factor *
                (signal_error + gamma(8) * (amplitude + signal_error));
            // Response derivative <=10, native tanh error <=4 epsilon;
            // 32 epsilon includes response arithmetic (legacy slice 7).
            return 10 * deviation_error + 32 * epsilon;
        }

        Estimate incident(const render::TrialStar& star, bool combined,
                          const appearance::ScintillationFrame& frame,
                          const appearance::TwinkleSettings& settings)
        {
            const auto z = packed(star.enu.z());
            const auto gains = combined
                ? appearance::sample_twinkle(star.animation_key, frame, z,
                                             settings)
                : std::array{1., 1., 1.};
            const auto gain_error =
                combined ? twinkle_error(z, frame, settings) : 0;
            const std::array rgb{star.colour.red, star.colour.green,
                                 star.colour.blue};
            Estimate result;
            for (std::size_t c = 0; c < 3; ++c)
            {
                const auto channel = packed(rgb[c] / 255.0);
                result.value[c] = channel * gains[c];
                // Normalized attribute conversion and light multiplication.
                result.error[c] = channel * gain_error +
                    gamma(combined ? 2 : 1) *
                        (result.value[c] + channel * gain_error);
            }
            return result;
        }

        Estimate perceived(double mag, const Estimate& light)
        {
            const auto t = std::clamp((mag - 1) / 4, 0.0, 1.0);
            const auto saturation = 1 - t * t * (3 - 2 * t);
            // t is exact for packed magnitudes in [1,5]: subtract one,
            // then divide by four. Bound polynomial + final subtraction.
            const auto saturation_error =
                gamma(6) * t * t * (3 + 2 * t) + epsilon * saturation;
            constexpr std::array weights{.2126, .7152, .0722};
            double luminance{}, luminance_error{};
            for (std::size_t c = 0; c < 3; ++c)
            {
                luminance += weights[c] * light.value[c];
                luminance_error += weights[c] * light.error[c];
            }
            const auto scale =
                std::ranges::max(light.value) + std::ranges::max(light.error);
            luminance_error += gamma(6) * scale;
            Estimate result;
            for (std::size_t c = 0; c < 3; ++c)
            {
                result.value[c] =
                    saturation * light.value[c] + (1 - saturation) * luminance;
                result.error[c] = saturation * light.error[c] +
                    (1 - saturation) * luminance_error +
                    saturation_error *
                        (std::abs(light.value[c] - luminance) + light.error[c] +
                         luminance_error) +
                    gamma(5) * scale;
            }
            return result;
        }

        Estimate reference(GpuKernel kernel, const render::TrialStar& star,
                           const render::TrialSettings& settings,
                           const appearance::ScintillationFrame& frame)
        {
            const auto mag = magnitude(star);
            const auto [power, power_error] = flux(mag);
            if (kernel == GpuKernel::magnitude_to_flux)
                return {{power, 0, 0}, {power_error, 0, 0}};
            const appearance::TwinkleSettings uploaded{
                packed(settings.twinkle.strength),
                packed(settings.twinkle.zenith_fraction),
                packed(settings.twinkle.colour_delay)};
            auto result =
                perceived(mag,
                          incident(star, kernel == GpuKernel::vertex_light,
                                   frame, uploaded));
            if (kernel == GpuKernel::perceived_colour)
                return result;
            const auto brightness = packed(settings.brightness);
            for (std::size_t c = 0; c < 3; ++c)
            {
                const auto value = result.value[c] * brightness * power;
                const auto propagated = brightness *
                    (result.error[c] * (power + power_error) +
                     result.value[c] * power_error);
                result.error[c] = propagated + gamma(2) * (value + propagated);
                result.value[c] = value;
            }
            return result;
        }

        bool valid_settings(const render::TrialSettings& settings)
        {
            auto checked = settings;
            checked.brightness = .01;
            return render::valid_trial_settings(checked) &&
                std::isfinite(settings.brightness) &&
                (settings.brightness == 0 || settings.brightness >= .01) &&
                settings.brightness <= 1000;
        }

        void scan_output(std::span<const float> output, double upper_bound,
                         bool positive)
        {
            const auto invalid = [upper_bound, positive](float value)
            {
                return !std::isfinite(value) || value < 0 ||
                    value > upper_bound || (positive && value == 0);
            };
            if (std::ranges::any_of(output, invalid))
                throw std::runtime_error(
                    "GPU lighting full-output range check failed");
        }

        std::size_t sample_index(std::size_t sample, std::size_t samples,
                                 std::size_t count)
        {
            if (samples == 1)
                return 0;
            // Quotient/remainder form avoids overflowing (count-1)*sample.
            return ((count - 1) / (samples - 1)) * sample +
                ((count - 1) % (samples - 1)) * sample / (samples - 1);
        }
    } // namespace

    LightingReference::LightingReference(
        GpuKernel kernel, std::span<const render::TrialStar> stars,
        const render::TrialSettings& settings) :
        LightingReference(
            kernel, stars, settings,
            appearance::scintillation_frame(gpu_kernel_time_seconds,
                                            gpu_kernel_exposure_seconds))
    {}

    LightingReference::LightingReference(
        GpuKernel kernel, std::span<const render::TrialStar> stars,
        const render::TrialSettings& settings,
        const appearance::ScintillationFrame& frame) :
        kernel_(kernel), count_(stars.size()),
        components_(kernel == GpuKernel::magnitude_to_flux ? 1 : 3),
        samples_(std::min(count_, lighting_reference_limit))
    {
        if (kernel < GpuKernel::magnitude_to_flux ||
            kernel > GpuKernel::vertex_light || count_ == 0 ||
            count_ > std::numeric_limits<std::size_t>::max() / components_ ||
            !valid_settings(settings))
            throw std::runtime_error("Invalid GPU lighting reference inputs");
        upper_bound_ = kernel == GpuKernel::perceived_colour
            ? 1 + gamma(32)
            : 1e12 * (1 + flux_relative_error(-30));
        if (kernel == GpuKernel::vertex_light)
            upper_bound_ *= packed(settings.brightness) * (1.9 + gamma(64));
        for (std::size_t i = 0; i < samples_; ++i)
        {
            const auto index = sample_index(i, samples_, count_);
            const auto estimate =
                reference(kernel, stars[index], settings, frame);
            reference_[i] = {index, estimate.value, estimate.error};
        }
    }

    void LightingReference::validate(std::span<const float> output) const
    {
        if (output.size() != count_ * components_)
            throw std::runtime_error("GPU lighting output size check failed");
        scan_output(output, upper_bound_,
                    kernel_ == GpuKernel::magnitude_to_flux);
        for (std::size_t i = 0; i < samples_; ++i)
            for (std::size_t c = 0; c < components_; ++c)
            {
                const auto& sample = reference_[i];
                const auto actual = output[sample.index * components_ + c];
                if (!std::isfinite(sample.expected[c]) ||
                    std::abs(actual - sample.expected[c]) > sample.tolerance[c])
                    throw std::runtime_error(std::format(
                        "GPU lighting qualification failed: kind={} index={} "
                        "channel={} actual={:.17g} expected={:.17g} "
                        "bound={:.17g} "
                        "protocol=lighting-binary32-exp2-log2-qualified-v1",
                        static_cast<int>(kernel_), sample.index, c, actual,
                        sample.expected[c], sample.tolerance[c]));
            }
    }

    std::size_t LightingReference::sample_count() const noexcept
    {
        return samples_;
    }
} // namespace msc::bench
