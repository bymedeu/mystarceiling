#include "opengl_test_context.hh"

#include "appearance_trial_playback.hh"
#include "appearance_trial_private.hh"

#include <GLFW/glfw3.h>
#include <glad/gl.h>
#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <limits>
#include <mystarceiling/core/coordinates/declination.hh>
#include <mystarceiling/core/coordinates/icrs_direction.hh>
#include <mystarceiling/core/coordinates/icrs_to_enu.hh>
#include <mystarceiling/core/coordinates/latitude.hh>
#include <mystarceiling/core/coordinates/longitude.hh>
#include <mystarceiling/core/coordinates/observer_location.hh>
#include <mystarceiling/core/coordinates/right_ascension.hh>
#include <mystarceiling/core/maths/angle.hh>
#include <mystarceiling/core/maths/vector3.hh>
#include <mystarceiling/core/time/earth_rotation.hh>
#include <mystarceiling/core/time/playback_clock.hh>
#include <mystarceiling/render/appearance_trial.hh>
#include <numbers>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace trial = msc::render::trial;
using msc::core::coordinates::Declination;
using msc::core::coordinates::IcrsDirection;
using msc::core::coordinates::Latitude;
using msc::core::coordinates::Longitude;
using msc::core::coordinates::ObserverLocation;
using msc::core::coordinates::RightAscension;
using msc::core::maths::Angle;
using msc::core::maths::Vector3;
using msc::core::time::PlaybackInstant;
using msc::core::time::PlaybackTimePoint;
using msc::render::PlaybackControl;
using msc::render::PlaybackStatus;
using msc::render::PlaybackView;
using msc::render::TrialStar;
using msc::render::test::OpenGlContext;

namespace
{
    using std::chrono::hours;
    using std::chrono::milliseconds;
    using std::chrono::minutes;
    using std::chrono::seconds;

    constexpr PlaybackInstant initial =
        std::chrono::sys_days{std::chrono::year{2000} / std::chrono::January /
                              1} +
        hours{17} + minutes{10};
    constexpr PlaybackTimePoint start{};
    constexpr auto later = initial + hours{4};
    constexpr double float_epsilon = std::numeric_limits<float>::epsilon();

    Angle earth_angle(PlaybackInstant instant)
    {
        return msc::core::time::earth_rotation_angle(
            msc::core::time::approximate_ut1(instant));
    }

    struct Sky
    {
        const ObserverLocation observer{
            *Latitude::try_from(Angle::from_degrees(37.5)),
            *Longitude::try_from(Angle::from_degrees(-67.25))};
        const PlaybackView view{initial,
                                initial - hours{12},
                                initial + hours{12},
                                {false, 360000},
                                {},
                                observer.get_latitude()};
        const std::array<IcrsDirection, 8> directions{
            direction(initial, 11, 42),  direction(initial, -21, 33),
            direction(later, -13, 30),   direction(later, 22, 46),
            direction(later, 90, 0),     direction(later, 89.999, 0),
            direction(later, 90.001, 0), direction(later, 0, 40)};

        IcrsDirection direction(PlaybackInstant instant, double hour_angle,
                                double declination) const
        {
            constexpr auto turn = 2 * std::numbers::pi;
            const auto ra = earth_angle(instant).to_radian() +
                observer.get_longitude().get_angle().to_radian() -
                Angle::from_degrees(hour_angle).to_radian();
            return {*RightAscension::try_from(
                        Angle::from_radian(std::fmod(ra + turn, turn))),
                    *Declination::try_from(Angle::from_degrees(declination))};
        }

        std::vector<TrialStar> reference(PlaybackInstant instant) const
        {
            std::vector<TrialStar> result;
            for (const auto& witness : directions)
            {
                const auto index = static_cast<unsigned int>(result.size());
                result.push_back({msc::core::coordinates::icrs_to_enu(
                                      witness, observer, earth_angle(instant)),
                                  index == 7 ? 8.0 : 1.0 + index / 4.0,
                                  {231, 141, 65},
                                  {13 + index, 100 - index}});
            }
            return result;
        }
    };

    void initialize(OpenGlContext& context, std::span<const TrialStar> stars)
    {
        auto& resources = context.resources.emplace();
        const auto ready = trial::initialize_playback(resources, stars,
                                                      context.state.settings);
        ASSERT_TRUE(ready) << ready.error();
        const auto resized =
            trial::resize(resources, context.state.settings.width,
                          context.state.settings.height);
        ASSERT_TRUE(resized) << resized.error();
    }

    void link_capture(trial::Resources& resources)
    {
        const std::array varyings{"enu", "gl_Position", "star_light"};
        glTransformFeedbackVaryings(resources.stars, 3, varyings.data(),
                                    GL_INTERLEAVED_ATTRIBS);
        glLinkProgram(resources.stars);
        GLint linked{};
        glGetProgramiv(resources.stars, GL_LINK_STATUS, &linked);
        ASSERT_EQ(linked, GL_TRUE);
        resources.sky_rotation =
            glGetUniformLocation(resources.stars, "sky_rotation");
        resources.camera_frame =
            glGetUniformLocation(resources.stars, "camera_frame");
        resources.camera_lens =
            glGetUniformLocation(resources.stars, "camera_lens");
        ASSERT_GE(resources.sky_rotation, 0);
        ASSERT_GE(resources.camera_frame, 0);
        ASSERT_GE(resources.camera_lens, 0);
    }

    using CapturedStar = std::array<float, 10>;

    struct CaptureBuffer
    {
        GLuint id{};
        CaptureBuffer()
        {
            glGenBuffers(1, &id);
        }
        CaptureBuffer(const CaptureBuffer&) = delete;
        CaptureBuffer& operator=(const CaptureBuffer&) = delete;
        ~CaptureBuffer()
        {
            glDeleteBuffers(1, &id);
        }
    };

    void capture(OpenGlContext& context, std::span<CapturedStar> output)
    {
        auto& resources = *context.resources;
        trial::draw_stars(resources, context.state);
        CaptureBuffer buffer;
        const auto bytes = static_cast<GLsizeiptr>(output.size_bytes());
        glBindBuffer(GL_TRANSFORM_FEEDBACK_BUFFER, buffer.id);
        glBufferData(GL_TRANSFORM_FEEDBACK_BUFFER, bytes, nullptr,
                     GL_STREAM_READ);
        glBindBufferBase(GL_TRANSFORM_FEEDBACK_BUFFER, 0, buffer.id);
        glEnable(GL_RASTERIZER_DISCARD);
        glBeginTransformFeedback(GL_POINTS);
        glDrawArraysInstanced(GL_POINTS, 0, 1, resources.count);
        glEndTransformFeedback();
        glDisable(GL_RASTERIZER_DISCARD);
        glGetBufferSubData(GL_TRANSFORM_FEEDBACK_BUFFER, 0, bytes,
                           output.data());
        ASSERT_EQ(glGetError(), GL_NO_ERROR);
    }

    void expect_direction(const CapturedStar& actual, const Vector3& expected)
    {
        // Unit directions and orthonormal rows bound the sum of absolute
        // products by one. Allow four binary32 epsilons for rounding both
        // operands, three multiplications and two additions.
        EXPECT_NEAR(actual[0], expected.x(), 4 * float_epsilon);
        EXPECT_NEAR(actual[1], expected.y(), 4 * float_epsilon);
        EXPECT_NEAR(actual[2], expected.z(), 4 * float_epsilon);
    }

    void expect_star(const CapturedStar& actual, const TrialStar& expected,
                     const trial::State& state)
    {
        expect_direction(actual, expected.enu);
        if (expected.enu.z() <= 4 * float_epsilon ||
            expected.magnitude > state.settings.limiting_magnitude)
        {
            EXPECT_EQ((std::array{actual[3], actual[4], actual[5], actual[6]}),
                      (std::array{2.F, 2.F, 2.F, 1.F}));
            EXPECT_EQ((std::array{actual[7], actual[8], actual[9]}),
                      (std::array{0.F, 0.F, 0.F}));
            return;
        }

        auto overhead = expected;
        overhead.enu = {0, 0, 1};
        const auto light = msc::render::test::reference_light(overhead, state);
        EXPECT_NEAR(actual[6], expected.enu.z(), 4 * float_epsilon);
        // Same CPU twinkle/magnitude tolerance as the existing light tests.
        for (std::size_t channel = 0; channel < 3; ++channel)
            EXPECT_NEAR(actual[7 + channel], light[channel],
                        3e-5 * std::max(1.0, light[channel]));
    }

    void expect_frame(OpenGlContext& context, const Sky& sky,
                      PlaybackTimePoint now, PlaybackInstant instant)
    {
        context.state.playback->update(now);
        const auto reference = sky.reference(instant);
        std::vector<CapturedStar> output(reference.size());
        ASSERT_NO_FATAL_FAILURE(capture(context, output));
        for (std::size_t i = 0; i < reference.size(); ++i)
        {
            SCOPED_TRACE(i);
            expect_star(output[i], reference[i], context.state);
        }
    }

    std::vector<std::byte> instance_bytes(const trial::Resources& resources)
    {
        glBindBuffer(GL_ARRAY_BUFFER, resources.buffer);
        const auto bytes =
            static_cast<GLsizeiptr>(static_cast<std::size_t>(resources.count) *
                                    trial::instance_stride());
        std::vector<std::byte> result(static_cast<std::size_t>(bytes));
        glGetBufferSubData(GL_ARRAY_BUFFER, 0, bytes, result.data());
        EXPECT_EQ(glGetError(), GL_NO_ERROR);
        return result;
    }

    void compare_fixed_pixels(OpenGlContext& context, const Sky& sky,
                              PlaybackInstant instant)
    {
        ASSERT_NO_FATAL_FAILURE(context.draw());
        const auto rotated = context.pixels();
        auto* playback = context.state.playback;
        context.state.playback = nullptr;
        auto& twinkle = context.state.settings.twinkle;
        const auto original_twinkle = twinkle;
        // Use the playback zenith calibration in the fixed comparison draw.
        twinkle.strength *= twinkle.zenith_fraction;
        twinkle.zenith_fraction = 1;
        twinkle.colour_delay = 0;
        ASSERT_NO_FATAL_FAILURE(
            context.initialize_scene(sky.reference(instant)));
        ASSERT_NO_FATAL_FAILURE(context.draw());
        const auto fixed = context.pixels();
        context.state.playback = playback;
        twinkle = original_twinkle;

        ASSERT_EQ(fixed.size(), rotated.size());
        // The two paths use the same projection, rasterization, appearance
        // and sRGB transfer. Allow one 8-bit LSB for float centre differences.
        bool lit = false;
        for (std::size_t i = 0; i < fixed.size(); ++i)
        {
            if (i % 4 != 3)
                lit |= fixed[i] != 0;
            ASSERT_NEAR(rotated[i], fixed[i], 1) << i;
        }
        EXPECT_TRUE(lit);
    }
} // namespace

TEST(OpenGlPlayback, MatchesCpuAcrossWrapHorizonAndReverseOnOneUpload)
{
    OpenGlContext context;
    const auto available = context.open();
    if (!available)
        GTEST_SKIP() << available.error();
    const Sky sky{};
    const auto across_wrap = initial + minutes{12};
    ASSERT_GT(earth_angle(initial).to_radian(),
              earth_angle(across_wrap).to_radian());
    const auto horizon = sky.reference(later);
    ASSERT_NEAR(horizon[4].enu.z(), 0, 1e-14);
    ASSERT_GT(horizon[5].enu.z(), 4 * float_epsilon);
    ASSERT_LT(horizon[6].enu.z(), -4 * float_epsilon);
    trial::Playback playback(sky.view, false, start);
    context.state.playback = &playback;
    context.state.clock.advance(0.113);
    ASSERT_NO_FATAL_FAILURE(initialize(context, sky.reference(initial)));
    ASSERT_NO_FATAL_FAILURE(link_capture(*context.resources));
    const auto buffer = context.resources->buffer;
    const auto bytes = instance_bytes(*context.resources);
    ASSERT_NO_FATAL_FAILURE(expect_frame(context, sky, start, initial));
    ASSERT_NO_FATAL_FAILURE(
        expect_frame(context, sky, start + milliseconds{200}, across_wrap));
    ASSERT_NO_FATAL_FAILURE(
        expect_frame(context, sky, start + seconds{4}, later));
    playback.control('I', start + seconds{4});
    ASSERT_NO_FATAL_FAILURE(
        expect_frame(context, sky, start + seconds{8}, initial));
    EXPECT_EQ(context.resources->buffer, buffer);
    EXPECT_EQ(context.resources->count,
              static_cast<GLsizei>(sky.directions.size()));
    EXPECT_EQ(instance_bytes(*context.resources), bytes);
}

TEST(OpenGlPlayback, MatchesFixedProjectionAndAppearanceWhileRunningAndPaused)
{
    OpenGlContext context;
    const auto available = context.open();
    if (!available)
        GTEST_SKIP() << available.error();
    const Sky sky{};
    trial::Playback playback(sky.view, false, start);
    context.state.playback = &playback;
    context.state.clock.advance(0.113);
    ASSERT_NO_FATAL_FAILURE(initialize(context, sky.reference(initial)));
    ASSERT_NO_FATAL_FAILURE(compare_fixed_pixels(context, sky, initial));

    playback.control('K', start + seconds{4});
    playback.update(start + seconds{9});
    EXPECT_NE(playback.title().find("21:10:00.000 UTC | paused"),
              std::string::npos);
    context.state.clock.advance(0.047);
    ASSERT_NO_FATAL_FAILURE(initialize(context, sky.reference(initial)));
    ASSERT_NO_FATAL_FAILURE(compare_fixed_pixels(context, sky, later));
}

TEST(OpenGlPlayback, PictureFreezesBothClocksAndResumesFromTheSameInstant)
{
    OpenGlContext context;
    const auto available = context.open();
    if (!available)
        GTEST_SKIP() << available.error();
    const Sky sky{};
    trial::Playback playback(sky.view, false, start);
    context.state.playback = &playback;
    ASSERT_NO_FATAL_FAILURE(initialize(context, sky.reference(initial)));

    playback.update(start + seconds{4});
    context.state.clock.advance(0.113);
    playback.set_picture(true, start + seconds{4});
    context.state.clock.set_picture_mode(true);
    ASSERT_NO_FATAL_FAILURE(context.draw());
    const auto picture = context.pixels();
    const auto matrix = playback.rotation();
    playback.update(start + seconds{10});
    context.state.clock.advance(6);
    ASSERT_NO_FATAL_FAILURE(context.draw());
    EXPECT_EQ(context.pixels(), picture);
    EXPECT_EQ(playback.rotation(), matrix);
    EXPECT_NE(playback.title().find("21:10:00.000 UTC | picture | paused"),
              std::string::npos);

    playback.set_picture(false, start + seconds{10});
    context.state.clock.set_picture_mode(false);
    playback.update(start + seconds{11});
    context.state.clock.advance(0.112);
    EXPECT_NE(playback.rotation(), matrix);
    ASSERT_NO_FATAL_FAILURE(
        compare_fixed_pixels(context, sky, later + hours{1}));
}

TEST(OpenGlPlayback, FormatsConfiguredSpeedInTitle)
{
    auto view = Sky{}.view;
    view.settings.speed = 376;
    const trial::Playback playback(view, false, start);
    EXPECT_NE(playback.title().find("speed: x3.76 forward"), std::string::npos);
}

TEST(OpenGlPlayback, RoutesConfiguredKeysAndIgnoresPlaybackInPictureMode)
{
    OpenGlContext context;
    const auto available = context.open();
    if (!available)
        GTEST_SKIP() << available.error();
    const auto now = std::chrono::steady_clock::now();
    const PlaybackView view{initial,
                            initial - seconds{10},
                            initial + seconds{10},
                            {},
                            {' ', 'J', 'L', 'R', 'P', 0x1b}};
    trial::Playback playback(view, false, now);
    context.state.playback = &playback;
    trial::install_controls(context.window.handle, context.state);
    const auto callback = glfwSetKeyCallback(context.window.handle, nullptr);
    ASSERT_NE(callback, nullptr);
    const auto key = [&](int binding)
    { callback(context.window.handle, binding, 0, GLFW_PRESS, 0); };

    key(GLFW_KEY_SPACE);
    EXPECT_NE(playback.title().find("running"), std::string::npos);
    key(GLFW_KEY_P);
    EXPECT_TRUE(context.state.settings.picture_mode);
    key(GLFW_KEY_R);
    key(GLFW_KEY_SPACE);
    EXPECT_NE(playback.title().find("picture | paused | speed: x1 forward"),
              std::string::npos);
    key(GLFW_KEY_P);
    key(GLFW_KEY_R);
    key(GLFW_KEY_J);
    EXPECT_FALSE(context.state.settings.picture_mode);
    EXPECT_NE(playback.title().find("running | speed: x0.9524 reverse"),
              std::string::npos);
    key(GLFW_KEY_L);
    EXPECT_NE(playback.title().find("running | speed: x1 reverse"),
              std::string::npos);
    key(GLFW_KEY_ESCAPE);
    EXPECT_EQ(glfwWindowShouldClose(context.window.handle), GLFW_TRUE);
}

TEST(OpenGlPlayback, ReportsDisplayedTimeAndOnlyAppliedKeyPresses)
{
    OpenGlContext context;
    const auto available = context.open();
    if (!available)
        GTEST_SKIP() << available.error();
    const auto now = std::chrono::steady_clock::now();
    const PlaybackView view{initial,
                            initial - seconds{10},
                            initial + seconds{10},
                            {false, 100},
                            {'F', 'J', 'L', 'I', ' ', 0x1b}};
    std::vector<PlaybackStatus> statuses;
    std::vector<char> keys;
    trial::Playback playback(view, false, now,
                             [&](const PlaybackStatus& status,
                                 const PlaybackControl& control,
                                 PlaybackTimePoint)
                             {
                                 statuses.push_back(status);
                                 keys.push_back(control.key);
                             });
    context.state.playback = &playback;
    trial::install_controls(context.window.handle, context.state);
    const auto callback = glfwSetKeyCallback(context.window.handle, nullptr);
    ASSERT_NE(callback, nullptr);
    playback.update(now + seconds{1});
    playback.report_frame(now + seconds{1});
    callback(context.window.handle, GLFW_KEY_F, 0, GLFW_PRESS, 0);
    callback(context.window.handle, GLFW_KEY_F, 0, GLFW_REPEAT, 0);
    callback(context.window.handle, GLFW_KEY_SPACE, 0, GLFW_PRESS, 0);
    callback(context.window.handle, GLFW_KEY_L, 0, GLFW_PRESS, 0);
    playback.report_controls(now + seconds{2});
    ASSERT_EQ(keys, (std::vector<char>{0, 'F', ' '}));
    EXPECT_EQ(statuses[0].displayed, initial + seconds{1});
    EXPECT_EQ(statuses[1].displayed, statuses[0].displayed);
    EXPECT_TRUE(statuses[1].paused);
    EXPECT_FALSE(statuses[1].picture);
    EXPECT_TRUE(statuses[2].picture);
}

namespace
{
    void aim_down(trial::Playback& playback, double degrees)
    {
        // After the grace and half-integrated ramp, pan advances at 60 deg/s.
        const auto duration =
            std::chrono::duration_cast<PlaybackTimePoint::duration>(
                std::chrono::duration<double>{(degrees - 0.25) / 60 + .475});
        playback.key_event('S', true, start);
        playback.key_event('S', false, start + duration);
    }

    Vector3 south_direction(double elevation)
    {
        const auto angle = Angle::from_degrees(elevation).to_radian();
        return {0, -std::cos(angle), std::sin(angle)};
    }

    using msc::render::test::display_pixel;
} // namespace

TEST(OpenGlPlayback, DeepZoomShowsResidentG20AtTheSouthernCelestialPole)
{
    OpenGlContext context;
    const auto available = context.open();
    if (!available)
        GTEST_SKIP() << available.error();
    constexpr double latitude = 43.6045;
    const auto direction = south_direction(-latitude);
    const std::array stars{
        TrialStar{direction, 20, {255, 255, 255}, {12, 21}},
        TrialStar{{-direction.x(), -direction.y(), -direction.z()},
                  4,
                  {255, 255, 255},
                  {21, 12}}};
    const PlaybackView view{
        initial, initial - hours{1},
        later,   {true, 100},
        {},      *Latitude::try_from(Angle::from_degrees(latitude))};
    trial::Playback playback(view, false, start);
    context.state.playback = &playback;
    ASSERT_NO_FATAL_FAILURE(initialize(context, stars));
    const auto uploaded = instance_bytes(*context.resources);

    aim_down(playback, 90 + latitude);
    EXPECT_NEAR(playback.camera().angles().elevation, -latitude, 1e-6);
    ASSERT_NO_FATAL_FAILURE(context.draw());
    EXPECT_EQ(display_pixel(32, 32)[0], 0);
    playback.key_event('E', true, start + seconds{4});
    playback.key_event('E', false, start + seconds{10});
    EXPECT_NEAR(playback.camera().angles().fov, .1, 1e-12);
    ASSERT_NO_FATAL_FAILURE(context.draw());
    EXPECT_GT(display_pixel(32, 32)[0], 0);
    EXPECT_GT(context.source_pixel(32, 32)[0], 0);
    EXPECT_EQ(instance_bytes(*context.resources), uploaded);
    EXPECT_EQ(playback.rotation(),
              (trial::EnuRotation{1, 0, 0, 0, 1, 0, 0, 0, 1}));
}

namespace
{
    constexpr double light_tolerance = 3e-5;

    std::vector<TrialStar>
    stars_at_elevations(const TrialStar& overhead,
                        std::span<const double> elevations)
    {
        std::vector<TrialStar> stars;
        for (const auto elevation : elevations)
        {
            stars.push_back(overhead);
            stars.back().enu = south_direction(elevation);
        }
        return stars;
    }

    void expect_twinkle(std::span<const TrialStar> stars,
                        std::span<const double> elevations,
                        std::span<const CapturedStar> lower,
                        std::span<const CapturedStar> higher,
                        const std::array<double, 3>& expected)
    {
        for (std::size_t i = 0; i < stars.size(); ++i)
        {
            SCOPED_TRACE(elevations[i]);
            expect_direction(lower[i], stars[i].enu);
            expect_direction(higher[i], stars[i].enu);
            EXPECT_GT(lower[i][6], 0);
            EXPECT_GT(higher[i][6], 0);
            for (std::size_t channel = 0; channel < expected.size(); ++channel)
            {
                EXPECT_NEAR(lower[i][7 + channel], expected[channel],
                            light_tolerance);
                EXPECT_NEAR(lower[i][7 + channel], lower[0][7 + channel],
                            light_tolerance);
                EXPECT_NEAR(higher[i][7 + channel], lower[i][7 + channel],
                            light_tolerance);
            }
        }
        EXPECT_GT(std::abs(lower[0][6] - higher[0][6]), .1);
    }
} // namespace

TEST(OpenGlPlayback, UsesAnimatedZenithTwinkleAtEveryElevationAndAim)
{
    OpenGlContext context;
    const auto available = context.open();
    if (!available)
        GTEST_SKIP() << available.error();
    const Sky sky{};
    const PlaybackView view{initial, initial - hours{1},
                            later,   {true, 100},
                            {},      sky.observer.get_latitude()};
    trial::Playback lower_aim(view, false, start);
    trial::Playback higher_aim(view, false, start);
    aim_down(lower_aim, 70);
    aim_down(higher_aim, 55);
    const TrialStar overhead{{0, 0, 1}, 2, {231, 141, 65}, {13, 100}};
    constexpr std::array elevations{90., 45., .5, 0., -.5, -25.};
    const auto stars = stars_at_elevations(overhead, elevations);
    ASSERT_NO_FATAL_FAILURE(initialize(context, stars));
    ASSERT_NO_FATAL_FAILURE(link_capture(*context.resources));
    std::array<double, 2> horizon_red{};
    const std::array phase_steps{.113, .047};
    for (std::size_t phase = 0; phase < phase_steps.size(); ++phase)
    {
        SCOPED_TRACE(phase);
        context.state.clock.advance(phase_steps[phase]);
        const auto expected =
            msc::render::test::reference_light(overhead, context.state);
        std::array<CapturedStar, elevations.size()> lower{};
        std::array<CapturedStar, elevations.size()> higher{};
        context.state.playback = &lower_aim;
        ASSERT_NO_FATAL_FAILURE(capture(context, lower));
        context.state.playback = &higher_aim;
        ASSERT_NO_FATAL_FAILURE(capture(context, higher));
        expect_twinkle(stars, elevations, lower, higher, expected);
        horizon_red[phase] = lower[3][7];
    }
    EXPECT_GT(std::abs(horizon_red[1] - horizon_red[0]), 2 * light_tolerance);
}

namespace
{
    auto edge_image(OpenGlContext& context, const trial::Playback& playback)
    {
        // Center half a pixel beyond the right edge. Glowing fragments still
        // enter the viewport, with their original pixel-space profile.
        const auto width = context.state.settings.width;
        const auto height = context.state.settings.height;
        const auto x_over_z =
            (width + 1.0) / height / playback.camera().focal();
        const auto z = 1 / std::hypot(1, x_over_z);
        const TrialStar star{
            {x_over_z * z, 0, z}, 2, {255, 255, 255}, {12, 21}};
        initialize(context, std::array{star});
        context.draw();
        return context.pixels();
    }
} // namespace

TEST(OpenGlPlayback, ZoomKeepsBrightPixelProfileAndOffscreenCenterGlow)
{
    OpenGlContext context;
    const auto available = context.open();
    if (!available)
        GTEST_SKIP() << available.error();
    const PlaybackView view{
        initial, initial - hours{1}, later, {true, 100}, {}};
    trial::Playback playback(view, false, start);
    context.state.playback = &playback;
    context.state.settings.twinkle.strength = 0;
    const auto wide = edge_image(context, playback);
    ASSERT_GT(display_pixel(63, 32)[0], 0);
    playback.key_event('E', true, start);
    playback.key_event('E', false, start + seconds{3});
    const auto tight = edge_image(context, playback);
    ASSERT_EQ(wide.size(), tight.size());
    // Clip-space narrowing and rasterization may differ by one RGB8 step.
    for (std::size_t i = 0; i < wide.size(); ++i)
        ASSERT_NEAR(wide[i], tight[i], 1) << i;
}

namespace
{
    GLuint submitted_instances(OpenGlContext& context)
    {
        GLuint query{}, primitives{};
        glGenQueries(1, &query);
        trial::setup_frame(*context.resources);
        glBeginQuery(GL_PRIMITIVES_GENERATED, query);
        trial::draw_stars(*context.resources, context.state);
        glEndQuery(GL_PRIMITIVES_GENERATED);
        glGetQueryObjectuiv(query, GL_QUERY_RESULT, &primitives);
        glDeleteQueries(1, &query);
        trial::display(*context.resources);
        const auto valid = trial::validate_frame();
        EXPECT_TRUE(valid) << valid.error();
        EXPECT_EQ(primitives % 2, 0U);
        return primitives / 2; // Two triangles per star quad.
    }

    std::vector<TrialStar> prefix_stars()
    {
        std::vector<TrialStar> stars(
            513, {{0, 0, -1}, 5, {255, 255, 255}, {12, 21}});
        for (std::size_t i = 256; i < 512; ++i)
            stars[i].magnitude = 6;
        // The doubles descend here, while both packed GPU magnitudes are 6.
        stars[256].magnitude = std::nextafter(6.0, 7.0);
        stars[256].enu = {0, 0, 1};
        stars[511].magnitude = 7;
        stars[511].enu = {0, 0, 1};
        stars[512].magnitude = 12;
        stars[512].enu = {0, 0, 1};
        return stars;
    }

    void expect_full_pixels(OpenGlContext& context, GLuint count)
    {
        EXPECT_EQ(submitted_instances(context), count);
        const auto optimized = context.pixels();
        auto& first = context.resources->playback_block_magnitudes;
        auto index = std::exchange(first, {});
        EXPECT_EQ(submitted_instances(context), 513U);
        EXPECT_EQ(context.pixels(), optimized);
        first = std::move(index);
    }
} // namespace

TEST(OpenGlPlayback, MagnitudePrefixUsesPackedTiesAndMatchesFullPixels)
{
    OpenGlContext context;
    const auto available = context.open();
    if (!available)
        GTEST_SKIP() << available.error();
    const PlaybackView view{
        initial, initial - hours{1}, later, {true, 100}, {}};
    trial::Playback playback(view, false, start);
    context.state.playback = &playback;
    ASSERT_NO_FATAL_FAILURE(initialize(context, prefix_stars()));
    ASSERT_EQ(context.resources->count, 513);
    const auto bytes = instance_bytes(*context.resources);

    context.state.settings.limiting_magnitude = 4;
    expect_full_pixels(context, 0);
    context.state.settings.limiting_magnitude = 5;
    expect_full_pixels(context, 256);
    context.state.settings.limiting_magnitude = 6;
    expect_full_pixels(context, 512);
    EXPECT_GT(context.source_pixel(32, 32)[0], 0);

    playback.key_event('E', true, start);
    playback.key_event('E', false, start + seconds{6});
    expect_full_pixels(context, 513);
    EXPECT_EQ(context.resources->count, 513);
    EXPECT_EQ(instance_bytes(*context.resources), bytes);
}

TEST(OpenGlPlayback, MagnitudePrefixFallsBackForUnsortedAndHandlesTinyScenes)
{
    OpenGlContext context;
    const auto available = context.open();
    if (!available)
        GTEST_SKIP() << available.error();
    const PlaybackView view{
        initial, initial - hours{1}, later, {true, 100}, {}};
    trial::Playback playback(view, false, start);
    context.state.playback = &playback;
    auto stars = prefix_stars();
    std::swap(stars[1], stars[511]);
    ASSERT_NO_FATAL_FAILURE(initialize(context, stars));
    EXPECT_TRUE(context.resources->playback_block_magnitudes.empty());
    EXPECT_EQ(submitted_instances(context), 513U);

    ASSERT_NO_FATAL_FAILURE(initialize(context, {}));
    EXPECT_EQ(submitted_instances(context), 0U);
    stars.back().magnitude = 5;
    ASSERT_NO_FATAL_FAILURE(initialize(context, std::span{stars}.last(1)));
    EXPECT_EQ(submitted_instances(context), 1U);
    context.state.settings.limiting_magnitude = 4;
    EXPECT_EQ(submitted_instances(context), 0U);

    context.state.playback = nullptr;
    ASSERT_NO_FATAL_FAILURE(context.initialize_scene(prefix_stars()));
    EXPECT_EQ(submitted_instances(context), 513U);
}

TEST(OpenGlPlayback, MagnitudePrefixUsesFullDrawForZeroAndSubnormalCutoffs)
{
    OpenGlContext context;
    const auto available = context.open();
    if (!available)
        GTEST_SKIP() << available.error();
    const PlaybackView view{
        initial, initial - hours{1}, later, {true, 100}, {}};
    trial::Playback playback(view, false, start);
    context.state.playback = &playback;
    constexpr double tiny = std::numeric_limits<float>::denorm_min();
    const std::array stars{
        TrialStar{{0, 0, 1}, 2 * tiny, {255, 255, 255}, {12, 21}}};
    ASSERT_NO_FATAL_FAILURE(initialize(context, stars));
    const auto& first = context.resources->playback_block_magnitudes;
    ASSERT_EQ(first.size(), 1U);
    ASSERT_EQ(first.front(), static_cast<float>(2 * tiny));

    // The negative double rounds to negative zero at the float uniform.
    for (const auto cutoff : std::array{0.0, -tiny / 4, tiny, -tiny})
    {
        SCOPED_TRACE(cutoff);
        context.state.settings.limiting_magnitude = cutoff;
        EXPECT_EQ(submitted_instances(context), 1U);
    }

    context.state.settings.limiting_magnitude =
        -std::numeric_limits<float>::min();
    EXPECT_EQ(submitted_instances(context), 0U);
}

TEST(OpenGlPlayback, FocusIconifyAndPictureClearPhysicalCameraAndRateHolds)
{
    OpenGlContext context;
    const auto available = context.open();
    if (!available)
        GTEST_SKIP() << available.error();
    const auto now = std::chrono::steady_clock::now();
    const PlaybackView view{
        initial, initial - hours{1}, later, {true, 100}, {}};
    trial::Playback playback(view, false, now);
    context.state.playback = &playback;
    trial::install_controls(context.window.handle, context.state);
    auto* window = context.window.handle;
    const auto key = glfwSetKeyCallback(window, nullptr);
    const auto focus = glfwSetWindowFocusCallback(window, nullptr);
    const auto iconify = glfwSetWindowIconifyCallback(window, nullptr);
    ASSERT_TRUE(key && focus && iconify);
    key(window, GLFW_KEY_S, 0, GLFW_PRESS, 0);
    key(window, GLFW_KEY_L, 0, GLFW_PRESS, 0);
    const auto tapped = playback.camera().frame();
    key(window, GLFW_KEY_S, 0, GLFW_REPEAT, 0);
    EXPECT_EQ(tapped, playback.camera().frame());
    focus(window, GLFW_FALSE);
    key(window, GLFW_KEY_E, 0, GLFW_PRESS, 0);
    iconify(window, GLFW_TRUE);
    const auto focal = playback.camera().focal();
    key(window, GLFW_KEY_D, 0, GLFW_PRESS, 0);
    key(window, GLFW_KEY_SPACE, 0, GLFW_PRESS, 0);
    const auto picture = playback.camera().frame();
    key(window, GLFW_KEY_A, 0, GLFW_PRESS, 0);
    playback.update(now + seconds{2});
    EXPECT_EQ(picture, playback.camera().frame());
    EXPECT_DOUBLE_EQ(focal, playback.camera().focal());
    EXPECT_NE(playback.title().find("picture | paused | speed: x1.05"),
              std::string::npos);
    EXPECT_NE(picture, tapped);
}
