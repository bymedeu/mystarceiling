#pragma once

#include <cstdint>
#include <optional>
#include <span>

namespace msc::bench::model_detail
{
    struct Point
    {
        std::int64_t count{};
        double seconds{};
    };

    struct Fit
    {
        double intercept{};
        double slope{};
    };

    [[nodiscard]] std::optional<Fit> fit(std::span<const Point>, bool constant);
    [[nodiscard]] std::optional<double> evaluate(const Fit&, std::int64_t);
    [[nodiscard]] std::optional<double> validation_error(std::span<const Point>,
                                                         bool constant);
} // namespace msc::bench::model_detail
