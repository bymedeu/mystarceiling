#include "appearance_trial_camera.hh"

#include <chrono>
#include <cmath>
#include <cstddef>
#include <gtest/gtest.h>
#include <initializer_list>
#include <mystarceiling/core/coordinates/latitude.hh>
#include <mystarceiling/core/maths/angle.hh>
#include <mystarceiling/core/time/playback_clock.hh>

namespace trial = msc::render::trial;

namespace
{
    using std::chrono_literals::operator""ms;
    using std::chrono_literals::operator""s;
    using std::chrono_literals::operator""us;
    using msc::core::coordinates::Latitude;
    using msc::core::maths::Angle;
    using msc::core::time::PlaybackTimePoint;
    using trial::CameraMotion;
    constexpr PlaybackTimePoint start{};
    constexpr double toulouse = 43.6045;
    constexpr double tolerance = 1e-14;

    Latitude latitude(double degrees)
    {
        return *Latitude::try_from(Angle::from_degrees(degrees));
    }

    double radians(double degrees)
    {
        return Angle::from_degrees(degrees).to_radian();
    }

    void tap(trial::Camera& camera, CameraMotion motion, PlaybackTimePoint now)
    {
        camera.input(motion, true, now);
        camera.input(motion, false, now);
    }

    double dot_axes(const trial::CameraFrame& a, std::size_t column_a,
                    const trial::CameraFrame& b, std::size_t column_b)
    {
        const auto i = 3 * column_a;
        const auto j = 3 * column_b;
        return a[i] * b[j] + a[i + 1] * b[j + 1] + a[i + 2] * b[j + 2];
    }

    void expect_same_forward(const trial::CameraFrame& a,
                             const trial::CameraFrame& b)
    {
        for (std::size_t i = 6; i < a.size(); ++i)
            EXPECT_EQ(a[i], b[i]);
    }

    void expect_orthonormal(const trial::CameraFrame& frame)
    {
        for (std::size_t i = 0; i < 3; ++i)
            for (std::size_t j = 0; j < 3; ++j)
                EXPECT_NEAR(dot_axes(frame, i, frame, j), i == j ? 1 : 0,
                            tolerance);
        const auto handedness =
            frame[0] * (frame[4] * frame[8] - frame[5] * frame[7]) +
            frame[1] * (frame[5] * frame[6] - frame[3] * frame[8]) +
            frame[2] * (frame[3] * frame[7] - frame[4] * frame[6]);
        EXPECT_NEAR(handedness, 1, tolerance);
    }
} // namespace

TEST(Camera, ToulouseStartsAtZenithAndHorizontalTapPreservesDeclination)
{
    trial::Camera camera{latitude(toulouse)};
    EXPECT_EQ(camera.frame(), (trial::CameraFrame{1, 0, 0, 0, 1, 0, 0, 0, 1}));
    EXPECT_DOUBLE_EQ(camera.angles().fov, 90);
    EXPECT_DOUBLE_EQ(camera.angles().elevation, 90);
    tap(camera, CameraMotion::Right, start);
    const auto& frame = camera.frame();
    const auto phi = radians(toulouse);
    EXPECT_NEAR(frame[7] * std::cos(phi) + frame[8] * std::sin(phi),
                std::sin(phi), tolerance);
    EXPECT_NEAR(frame[6], std::cos(phi) * std::sin(radians(0.25)), tolerance);
    EXPECT_GT(camera.angles().elevation, 89.75);
    tap(camera, CameraMotion::Left, start + 5ms);
    EXPECT_NEAR(camera.angles().elevation, 90, 1e-12);
}

TEST(Camera, ToulouseReachesEastHorizonAtQuarterTurnOnCelestialEquator)
{
    trial::Camera camera{latitude(toulouse)};
    camera.input(CameraMotion::Down, true, start);
    camera.input(CameraMotion::Down, false, start + 1197575us);
    camera.input(CameraMotion::Right, true, start + 2s);
    camera.input(CameraMotion::Right, false,
                 start + std::chrono::nanoseconds{3970833333});
    EXPECT_NEAR(camera.angles().elevation, 0, 3e-8);
    EXPECT_NEAR(camera.angles().azimuth, 90, 3e-8);
}

TEST(Camera, GraceDiagonalHoldAndReleaseMatchDissimilarCadences)
{
    trial::Camera camera{latitude(0)};
    camera.input(CameraMotion::Up, true, start);
    camera.input(CameraMotion::Right, true, start + 1ms);
    const auto tap = camera.frame();
    camera.update(start + 151ms);
    EXPECT_EQ(camera.frame(), tap);
    auto fine = camera;
    for (auto time = 156ms; time < 1000ms; time += 5ms)
        fine.update(start + time);
    for (auto* pose : {&camera, &fine})
    {
        pose->input(CameraMotion::Right, false, start + 1001ms);
        pose->clear(start + 1010ms);
    }
    EXPECT_EQ(camera.frame(), fine.frame());
    const auto& frame = camera.frame();
    // Integral of the smoothstep ramp is half its duration, then full rate.
    const auto component = radians(31.5) / std::sqrt(2.0);
    EXPECT_NEAR(std::asin(frame[7]) - std::asin(tap[7]), component, tolerance);
    EXPECT_NEAR(std::atan2(frame[6], frame[8]) - std::atan2(tap[6], tap[8]),
                component, tolerance);
    camera.update(start + 10s);
    EXPECT_EQ(camera.frame(), fine.frame());
}

TEST(Camera, BothPolesRollAndReverseAlongTheNewMeridian)
{
    for (const auto sign : {1, -1})
    {
        trial::Camera camera{latitude(toulouse)};
        const auto outward = sign > 0 ? CameraMotion::Up : CameraMotion::Down;
        const auto inward = sign > 0 ? CameraMotion::Down : CameraMotion::Up;
        tap(camera, CameraMotion::Right, start);
        const auto initial_meridian = camera.frame();
        camera.input(outward, true, start);
        camera.update(start + 5s);
        const auto pole = camera.frame();
        EXPECT_NEAR(camera.angles().elevation, sign * toulouse, 1e-12);
        EXPECT_NEAR(camera.angles().azimuth, sign > 0 ? 0 : 180, 1e-12);
        EXPECT_NEAR(dot_axes(pole, 0, initial_meridian, 0), 1, tolerance);
        camera.input(outward, false, start + 60s);
        EXPECT_EQ(camera.frame(), pole);
        tap(camera, CameraMotion::Left, start + 60s);
        const auto rolled = camera.frame();
        expect_same_forward(rolled, pole);
        EXPECT_NEAR(dot_axes(rolled, 0, pole, 1),
                    -sign * std::sin(radians(0.25)), tolerance);
        camera.input(outward, true, start + 60s);
        tap(camera, CameraMotion::Right, start + 61s);
        const auto diagonal_roll = camera.frame();
        expect_same_forward(diagonal_roll, pole);
        EXPECT_NEAR(dot_axes(diagonal_roll, 0, rolled, 1),
                    sign * std::sin(radians(0.25) / std::sqrt(2.0)), tolerance);
        expect_orthonormal(diagonal_roll);
        camera.input(outward, false, start + 62s);
        EXPECT_EQ(camera.frame(), diagonal_roll);
        tap(camera, inward, start + 62s);
        EXPECT_NEAR(dot_axes(camera.frame(), 2, diagonal_roll, 1),
                    -sign * std::sin(radians(0.25)), tolerance);
        EXPECT_NEAR(dot_axes(camera.frame(), 0, diagonal_roll, 0), 1,
                    tolerance);
    }
}

TEST(Camera, DiagonalContinuesRollingAtPoleAcrossCadences)
{
    trial::Camera coarse{latitude(toulouse)};
    coarse.input(CameraMotion::Right, true, start);
    coarse.input(CameraMotion::Up, true, start);
    auto fine = coarse;
    auto before = coarse;
    auto after = coarse;
    for (auto time = 3ms; time < 5s; time += 3ms)
        fine.update(start + time);
    coarse.update(start + 5s);
    fine.update(start + 5s);
    const auto pole = coarse.frame();
    EXPECT_EQ(fine.frame(), pole);
    const auto meridian =
        radians(0.25 + (0.25 + 60 * (5 - .475)) / std::sqrt(2.0));
    EXPECT_NEAR(pole[0], std::cos(meridian), tolerance);
    EXPECT_NEAR(pole[1], std::sin(meridian) * std::sin(radians(toulouse)),
                tolerance);
    // Sample one microsecond before the analytically calculated contact.
    const auto hit = .475 + (90 - toulouse) * std::sqrt(2.0) / 60 - .25 / 60;
    const auto contact =
        std::chrono::duration_cast<PlaybackTimePoint::duration>(
            std::chrono::duration<double>{hit});
    before.update(start + contact - 1us);
    after.update(start + contact + 1us);
    EXPECT_GT(before.frame()[6], 0);
    EXPECT_NEAR(dot_axes(before.frame(), 1, after.frame(), 1), 1, 1e-11);
    expect_same_forward(after.frame(), pole);
    expect_orthonormal(before.frame());
    expect_orthonormal(pole);
    coarse.update(start + 60s);
    const auto rolled = coarse.frame();
    expect_same_forward(rolled, pole);
    EXPECT_LT(dot_axes(rolled, 1, pole, 1), 0.99);
    coarse.clear(start + 60s);
    tap(coarse, CameraMotion::Down, start + 60s);
    EXPECT_NEAR(dot_axes(coarse.frame(), 2, rolled, 1),
                -std::sin(radians(0.25)), tolerance);
}

TEST(Camera, HorizontalTravelShrinksNearEitherPole)
{
    for (const auto degrees : {0.0, 89.0, -89.0})
    {
        trial::Camera camera{latitude(degrees)};
        tap(camera, CameraMotion::Left, start);
        EXPECT_NEAR(camera.frame()[6],
                    -std::cos(radians(degrees)) * std::sin(radians(0.25)),
                    tolerance);
        expect_orthonormal(camera.frame());
    }
}

TEST(Camera, OppositeKeysCancelAtContactAndReleaseAllowsReversal)
{
    trial::Camera camera{latitude(90)};
    const auto pole = camera.frame();
    camera.input(CameraMotion::Up, true, start);
    camera.input(CameraMotion::Down, true, start + 1s);
    camera.update(start + 5s);
    EXPECT_EQ(camera.frame(), pole);
    camera.input(CameraMotion::Up, false, start + 5s);
    camera.update(start + 6s);
    EXPECT_NEAR(camera.angles().azimuth, 180, 1e-12);
    EXPECT_NEAR(camera.angles().elevation, 58.5, 1e-12);
    expect_orthonormal(camera.frame());
}

TEST(Camera, LogZoomBoundsAndFocalScaledTap)
{
    trial::Camera camera{latitude(0)};
    camera.input(CameraMotion::In, true, start);
    EXPECT_DOUBLE_EQ(camera.focal(), 1.05);
    camera.input(CameraMotion::In, false, start + 20ms);
    camera.input(CameraMotion::Left, true, start + 20ms);
    EXPECT_NEAR(camera.angles().elevation, 90 - 0.25 / 1.05, 1e-12);
    EXPECT_NEAR(camera.angles().azimuth, 270, 1e-12);
    camera.input(CameraMotion::Left, false, start + 24ms);
    camera.input(CameraMotion::In, true, start + 25ms);
    camera.input(CameraMotion::In, false, start + 10s);
    EXPECT_NEAR(camera.angles().fov, .1, 1e-14);
    EXPECT_DOUBLE_EQ(camera.depth(), 1);
    camera.input(CameraMotion::Out, true, start + 11s);
    camera.input(CameraMotion::Out, false, start + 21s);
    EXPECT_NEAR(camera.angles().fov, 120, 1e-12);
    EXPECT_DOUBLE_EQ(camera.depth(), 0);
}
