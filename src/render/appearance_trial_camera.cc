#include "appearance_trial_camera.hh"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <mystarceiling/core/coordinates/latitude.hh>
#include <numbers>

namespace msc::render::trial
{
    namespace
    {
        constexpr double radians = std::numbers::pi / 180;
        constexpr double pole = std::numbers::pi / 2;
        constexpr double tap = 0.25 * radians;
        const double lens_tap = std::log(1.05);
        const double min_log_focal = -std::log(std::tan(60 * radians));
        const double max_log_focal = -std::log(std::tan(0.05 * radians));
        constexpr double grace = 0.150;
        constexpr double ramp = 0.65;

        double hold_seconds(PlaybackTimePoint start, PlaybackTimePoint now)
        {
            // Integral of smoothstep velocity after the key's tap/grace.
            const auto elapsed =
                std::chrono::duration<double>(now - start).count() - grace;
            const auto t = std::clamp(elapsed / ramp, 0.0, 1.0);
            return ramp * t * t * t * (1 - 0.5 * t) +
                std::max(0.0, elapsed - ramp);
        }

        double cosine_declination(double declination)
        {
            return std::abs(declination) == pole ? 0.0 : std::cos(declination);
        }
    } // namespace

    Camera::Camera(core::coordinates::Latitude latitude) :
        pole_north_(cosine_declination(latitude.get_angle().to_radian())),
        pole_up_(std::sin(latitude.get_angle().to_radian())),
        aim_{latitude.get_angle().to_radian(), 0}
    {}

    void Camera::rebuild_frame()
    {
        const auto [declination, meridian] = aim_;
        const auto sin_dec = std::sin(declination);
        const auto cos_dec = cosine_declination(declination);
        const auto sin_h = std::sin(meridian);
        const auto cos_h = std::cos(meridian);
        // A is the equatorial direction at the current celestial meridian.
        const auto a_north = -cos_h * pole_up_;
        const auto a_up = cos_h * pole_north_;
        frame_ = {cos_h,
                  sin_h * pole_up_,
                  -sin_h * pole_north_,
                  -sin_dec * sin_h,
                  -sin_dec * a_north + cos_dec * pole_north_,
                  -sin_dec * a_up + cos_dec * pole_up_,
                  cos_dec * sin_h,
                  cos_dec * a_north + sin_dec * pole_north_,
                  cos_dec * a_up + sin_dec * pole_up_};
    }

    void Camera::pan(double distance)
    {
        if (distance == 0)
            return;
        const auto [declination, meridian] = pan_anchor_;
        aim_ = {std::clamp(declination + y_ * distance, -pole, pole),
                std::remainder(meridian + x_ * distance, 2 * std::numbers::pi)};
        rebuild_frame();
    }

    void Camera::input(CameraMotion motion, bool pressed, PlaybackTimePoint now)
    {
        const auto index = static_cast<std::size_t>(motion);
        if (held_[index] == pressed)
            return;
        update(now);
        held_[index] = pressed;
        if (motion < CameraMotion::Out)
            start_pan(now, pressed);
        else
            start_zoom(now, pressed);
    }

    void Camera::clear(PlaybackTimePoint now)
    {
        update(now);
        held_.fill(false);
        start_pan(now, false);
        start_zoom(now, false);
    }

    void Camera::start_pan(PlaybackTimePoint now, bool pressed)
    {
        x_ = static_cast<int>(held_[3]) - static_cast<int>(held_[1]);
        y_ = static_cast<int>(held_[0]) - static_cast<int>(held_[2]);
        const auto length = std::hypot(x_, y_);
        if (length == 0)
            return;
        x_ /= length;
        y_ /= length;
        pan_scale_ = std::min(1.0, 1.0 / focal());
        pan_anchor_ = aim_;
        if (pressed)
            pan(tap * pan_scale_);
        pan_anchor_ = aim_;
        pan_start_ = now;
    }

    void Camera::start_zoom(PlaybackTimePoint now, bool pressed)
    {
        zoom_direction_ =
            static_cast<int>(held_[5]) - static_cast<int>(held_[4]);
        if (pressed)
            log_focal_ = std::clamp(log_focal_ + zoom_direction_ * lens_tap,
                                    min_log_focal, max_log_focal);
        zoom_anchor_ = log_focal_;
        zoom_start_ = now;
    }

    void Camera::update(PlaybackTimePoint now)
    {
        if (x_ != 0 || y_ != 0)
            pan((60 * radians) * pan_scale_ * hold_seconds(pan_start_, now));
        if (zoom_direction_ != 0)
            log_focal_ = std::clamp(zoom_anchor_ +
                                        zoom_direction_ * 2 *
                                            hold_seconds(zoom_start_, now),
                                    min_log_focal, max_log_focal);
    }

    const CameraFrame& Camera::frame() const
    {
        return frame_;
    }
    double Camera::focal() const
    {
        return std::exp(log_focal_);
    }
    double Camera::depth() const
    {
        return std::max(0.0, log_focal_) / max_log_focal;
    }

    CameraAngles Camera::angles() const
    {
        const auto horizontal = std::hypot(frame_[6], frame_[7]);
        const auto bearing = horizontal < 1e-14
            ? 0.0
            : std::atan2(frame_[6], frame_[7]) / radians;
        return {std::fmod(bearing + 360, 360),
                std::atan2(frame_[8], horizontal) / radians,
                2 * std::atan(1 / focal()) / radians};
    }
} // namespace msc::render::trial
