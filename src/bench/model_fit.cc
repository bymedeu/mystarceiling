#include "bench/model_fit.hh"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace msc::bench::model_detail
{
    namespace
    {
        struct Moments
        {
            long double scale{};
            long double mean_x{};
            long double mean_y{};
            long double variance{};
            long double covariance{};
            long double xx{};
            long double xy{};
        };

        Moments moments(std::span<const Point> points)
        {
            Moments result;
            for (const auto& point : points)
                result.scale = std::max(result.scale,
                                        static_cast<long double>(point.count));
            for (const auto& point : points)
            {
                result.mean_x += point.count / result.scale;
                result.mean_y += point.seconds;
            }
            result.mean_x /= points.size();
            result.mean_y /= points.size();
            for (const auto& point : points)
            {
                const auto x = point.count / result.scale;
                const auto dx = x - result.mean_x;
                result.variance += dx * dx;
                result.covariance += dx * (point.seconds - result.mean_y);
                result.xx += x * x;
                result.xy += x * point.seconds;
            }
            return result;
        }

        long double residual(std::span<const Point> points, const Moments& data,
                             long double intercept, long double scaled_slope)
        {
            long double result{};
            for (const auto& point : points)
            {
                const auto error = intercept +
                    scaled_slope * (point.count / data.scale) - point.seconds;
                result += error * error;
            }
            return result;
        }

        Fit constrained_fit(std::span<const Point> points, const Moments& data)
        {
            // Convex least squares on a,b >= 0: feasible OLS or an axis.
            long double intercept = data.mean_y;
            long double slope{};
            auto error = residual(points, data, intercept, slope);
            const auto origin_slope = std::max(0.0L, data.xy / data.xx);
            const auto origin_error = residual(points, data, 0, origin_slope);
            if (origin_error < error)
            {
                intercept = 0;
                slope = origin_slope;
                error = origin_error;
            }
            if (data.variance > 0)
            {
                const auto candidate_slope = data.covariance / data.variance;
                const auto candidate_intercept =
                    data.mean_y - candidate_slope * data.mean_x;
                if (candidate_intercept >= 0 && candidate_slope >= 0 &&
                    residual(points, data, candidate_intercept,
                             candidate_slope) <= error)
                {
                    intercept = candidate_intercept;
                    slope = candidate_slope;
                }
            }
            return {static_cast<double>(intercept),
                    static_cast<double>(slope / data.scale)};
        }
    } // namespace

    std::optional<Fit> fit(std::span<const Point> points, bool constant)
    {
        if (points.empty())
            return std::nullopt;
        const auto data = moments(points);
        const auto result = constant ? Fit{static_cast<double>(data.mean_y), 0}
                                     : constrained_fit(points, data);
        if (!std::isfinite(result.intercept) || !std::isfinite(result.slope))
            return std::nullopt;
        return result;
    }

    std::optional<double> evaluate(const Fit& coefficients, std::int64_t count)
    {
        const auto result = coefficients.intercept +
            coefficients.slope * static_cast<double>(count);
        if (!std::isfinite(result) || result <= 0)
            return std::nullopt;
        return result;
    }

    std::optional<double> validation_error(std::span<const Point> points,
                                           bool constant)
    {
        double worst{};
        for (std::size_t held_out = 0; held_out < points.size(); ++held_out)
        {
            std::vector<Point> training;
            for (std::size_t index = 0; index < points.size(); ++index)
                if (index != held_out)
                    training.push_back(points[index]);
            const auto fitted = fit(training, constant);
            if (!fitted)
                return std::nullopt;
            const auto prediction = evaluate(*fitted, points[held_out].count);
            if (!prediction)
                return std::nullopt;
            const auto error =
                std::abs(*prediction - points[held_out].seconds) /
                points[held_out].seconds;
            if (!std::isfinite(error))
                return std::nullopt;
            worst = std::max(worst, error);
        }
        return worst;
    }
} // namespace msc::bench::model_detail
