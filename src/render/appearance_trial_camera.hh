#pragma once

#include <array>
#include <mystarceiling/core/coordinates/latitude.hh>
#include <mystarceiling/core/time/playback_clock.hh>

namespace msc::render::trial
{
    // Columns contain the screen right, screen up and forward axes in local
    // ENU. Upload as-is and use row-vector multiplication for projection.
    using CameraFrame = std::array<double, 9>;
    using core::time::PlaybackTimePoint;

    enum class CameraMotion
    {
        Up,
        Left,
        Down,
        Right,
        Out,
        In
    };

    struct CameraAngles
    {
        double azimuth, elevation, fov;
    };

    class Camera
    {
    public:
        explicit Camera(core::coordinates::Latitude);
        void input(CameraMotion, bool pressed, PlaybackTimePoint);
        void clear(PlaybackTimePoint);
        void update(PlaybackTimePoint);
        [[nodiscard]] const CameraFrame& frame() const;
        [[nodiscard]] double focal() const;
        [[nodiscard]] double depth() const;
        [[nodiscard]] CameraAngles angles() const;

    private:
        struct Aim
        {
            double declination, meridian; // Radians in the observer's frame.
        };

        void start_pan(PlaybackTimePoint, bool tap);
        void start_zoom(PlaybackTimePoint, bool tap);
        void pan(double distance);
        void rebuild_frame();

        double pole_north_, pole_up_;
        Aim aim_, pan_anchor_{aim_};
        CameraFrame frame_{1, 0, 0, 0, 1, 0, 0, 0, 1};
        std::array<bool, 6> held_{};
        PlaybackTimePoint pan_start_{}, zoom_start_{};
        double x_{}, y_{}, pan_scale_{1};
        double log_focal_{}, zoom_anchor_{};
        int zoom_direction_{};
    };
} // namespace msc::render::trial
