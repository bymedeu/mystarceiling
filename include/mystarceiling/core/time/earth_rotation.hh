#pragma once

#include <chrono>
#include <mystarceiling/core/maths/angle.hh>
#include <mystarceiling/core/time/julian_date.hh>
namespace msc::core::time
{

    [[nodiscard]] maths::Angle earth_rotation_angle(JulianDate ut1) noexcept;
    [[nodiscard]] JulianDate approximate_ut1(
        std::chrono::sys_time<std::chrono::milliseconds> utc) noexcept;

} // namespace msc::core::time
