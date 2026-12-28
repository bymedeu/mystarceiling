#include "appearance_trial_playback.hh"
#include "appearance_trial_camera.hh"

#include <array>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <format>
#include <mystarceiling/core/time/earth_rotation.hh>
#include <mystarceiling/core/time/playback_clock.hh>
#include <mystarceiling/render/appearance_trial.hh>
#include <string>
#include <string_view>
#include <utility>

namespace msc::render::trial
{
    namespace
    {
        double earth_angle(PlaybackInstant instant)
        {
            return core::time::earth_rotation_angle(
                       core::time::approximate_ut1(instant))
                .to_radian();
        }

        EnuRotation rotate_about_celestial_pole(double angle, double north,
                                                double up)
        {
            // Fixed celestial directions counter-rotate as Earth turns. The
            // pole has no East component in the observer's local basis.
            const auto c = std::cos(angle);
            const auto s = std::sin(angle);
            const auto t = 1 - c;
            const auto nu = t * north * up;
            return {c,
                    -s * up,
                    s * north,
                    s * up,
                    c + t * north * north,
                    nu,
                    -s * north,
                    nu,
                    c + t * up * up};
        }
    } // namespace

    Playback::Playback(const PlaybackView& view, bool picture,
                       PlaybackTimePoint now, PlaybackObserver observer) :
        keys_(view.keys),
        clock_(view.initial, view.first, view.last, now, view.settings),
        camera_(view.latitude), displayed_(view.initial), next_title_(now),
        reference_angle_(earth_angle(view.initial)),
        north_pole_north_(std::cos(view.latitude.get_angle().to_radian())),
        north_pole_up_(std::sin(view.latitude.get_angle().to_radian())),
        picture_(picture), observer_(std::move(observer))
    {
        clock_.set_picture_mode(picture, now);
        update(now);
    }

    const PlaybackKeys& Playback::keys() const
    {
        return keys_;
    }

    void Playback::control(char key, PlaybackTimePoint now)
    {
        key_event(key, true, now);
        key_event(key, false, now);
    }

    void Playback::key_event(char key, bool pressed, PlaybackTimePoint now)
    {
        if (picture_ || rate_key(key, pressed, now) ||
            camera_key(key, pressed, now) || !pressed)
            return;
        if (key == keys_.pause)
        {
            clock_.toggle_pause(now);
            record_control({key, "pause/resume"});
        }
        else if (key == keys_.reverse)
        {
            clock_.toggle_reverse(now);
            record_control({key, "reverse"});
        }
        else
            return;
        title_changed_ = true;
    }

    bool Playback::rate_key(char key, bool pressed, PlaybackTimePoint now)
    {
        using core::time::RateHold;
        if (key != keys_.slower && key != keys_.faster)
            return false;
        const auto slower = key == keys_.slower;
        auto& held = slower ? slower_held_ : faster_held_;
        if (held == pressed)
            return true;
        held = pressed;
        if (pressed)
            clock_.tap_rate(slower ? RateHold::Slower : RateHold::Faster, now);
        constexpr std::array directions{RateHold::None, RateHold::Faster,
                                        RateHold::Slower, RateHold::None};
        const auto index = 2U * static_cast<unsigned>(slower_held_) +
            static_cast<unsigned>(faster_held_);
        const auto direction = directions[index];
        clock_.hold_rate(direction, now);
        if (pressed)
            record_control({key, slower ? "slower" : "faster"});
        title_changed_ = true;
        return true;
    }

    bool Playback::camera_key(char key, bool pressed, PlaybackTimePoint now)
    {
        const std::array bindings{keys_.up,    keys_.left,     keys_.down,
                                  keys_.right, keys_.zoom_out, keys_.zoom_in};
        constexpr std::array<std::string_view, 6> actions{
            "look up",    "look left", "look down",
            "look right", "zoom out",  "zoom in"};
        for (std::size_t i = 0; i < bindings.size(); ++i)
        {
            if (bindings[i] != key)
                continue;
            camera_.input(static_cast<CameraMotion>(i), pressed, now);
            if (pressed)
                record_control({key, actions[i]});
            return true;
        }
        return false;
    }

    void Playback::clear_holds(PlaybackTimePoint now)
    {
        camera_.clear(now);
        slower_held_ = faster_held_ = false;
        clock_.hold_rate(core::time::RateHold::None, now);
    }

    const Camera& Playback::camera() const
    {
        return camera_;
    }

    PlaybackStatus Playback::status() const
    {
        const auto pose = camera_.angles();
        return {displayed_, clock_.paused(), clock_.rate(),  clock_.reverse(),
                picture_,   pose.azimuth,    pose.elevation, pose.fov};
    }

    void Playback::record_control(const PlaybackControl& pressed)
    {
        if (observer_)
            controls_.push_back({status(), pressed});
    }

    void Playback::report_controls(PlaybackTimePoint now)
    {
        for (const auto& event : controls_)
            observer_(event.status, event.control, now);
        controls_.clear();
    }

    void Playback::report_frame(PlaybackTimePoint now) const
    {
        if (observer_)
            observer_(status(), {}, now);
    }

    void Playback::set_picture(bool picture, PlaybackTimePoint now)
    {
        clear_holds(now);
        clock_.set_picture_mode(picture, now);
        picture_ = picture;
        title_changed_ = true;
    }

    void Playback::update(PlaybackTimePoint now)
    {
        camera_.update(now);
        const auto was_paused = clock_.paused();
        const auto instant = clock_.sample(now);
        title_changed_ |= was_paused != clock_.paused();
        if (instant == displayed_)
            return;
        const auto delta = earth_angle(instant) - reference_angle_;
        rotation_ = rotate_about_celestial_pole(delta, north_pole_north_,
                                                north_pole_up_);
        displayed_ = instant;
    }

    const EnuRotation& Playback::rotation() const
    {
        return rotation_;
    }

    std::string Playback::title() const
    {
        const auto current = status();
        return std::format("MSC viewer | {:%F %T} UTC | {}{} | speed: {} {}",
                           current.displayed,
                           current.picture ? "picture | " : "",
                           current.paused ? "paused" : "running",
                           core::time::format_playback_speed(current.speed),
                           current.reverse ? "reverse" : "forward");
    }

    bool Playback::take_title_change(PlaybackTimePoint now)
    {
        // Preserve the caption refresh cadence without pacing sky updates.
        if (!title_changed_ && (clock_.paused() || now < next_title_))
            return false;
        next_title_ = now + std::chrono::milliseconds{250};
        title_changed_ = false;
        return true;
    }
} // namespace msc::render::trial
