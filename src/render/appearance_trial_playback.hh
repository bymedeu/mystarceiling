#pragma once

#include "appearance_trial_camera.hh"

#include <array>
#include <mystarceiling/core/time/playback_clock.hh>
#include <mystarceiling/render/appearance_trial.hh>
#include <string>
#include <vector>

namespace msc::render::trial
{
    using core::time::PlaybackClock;
    using core::time::PlaybackInstant;
    using core::time::PlaybackTimePoint;
    // Column-major reference ENU to current ENU, ready for OpenGL narrowing.
    using EnuRotation = std::array<double, 9>;

    class Playback
    {
    public:
        Playback(const PlaybackView&, bool picture, PlaybackTimePoint,
                 PlaybackObserver = {});
        [[nodiscard]] const PlaybackKeys& keys() const;
        void control(char key, PlaybackTimePoint);
        void key_event(char key, bool pressed, PlaybackTimePoint);
        void clear_holds(PlaybackTimePoint);
        [[nodiscard]] const Camera& camera() const;
        void set_picture(bool, PlaybackTimePoint);
        void record_control(const PlaybackControl&);
        void report_controls(PlaybackTimePoint);
        void report_frame(PlaybackTimePoint) const;
        void update(PlaybackTimePoint);
        [[nodiscard]] const EnuRotation& rotation() const;
        [[nodiscard]] std::string title() const;
        [[nodiscard]] bool take_title_change(PlaybackTimePoint);

    private:
        bool rate_key(char, bool, PlaybackTimePoint);
        bool camera_key(char, bool, PlaybackTimePoint);
        [[nodiscard]] PlaybackStatus status() const;

        struct ControlReport
        {
            PlaybackStatus status{};
            PlaybackControl control{};
        };

        PlaybackKeys keys_;
        PlaybackClock clock_;
        Camera camera_;
        bool slower_held_{}, faster_held_{};
        PlaybackInstant displayed_;
        PlaybackTimePoint next_title_;
        double reference_angle_;
        double north_pole_north_;
        double north_pole_up_;
        EnuRotation rotation_{1, 0, 0, 0, 1, 0, 0, 0, 1};
        bool picture_;
        bool title_changed_{true};
        PlaybackObserver observer_;
        std::vector<ControlReport> controls_;
    };
} // namespace msc::render::trial
