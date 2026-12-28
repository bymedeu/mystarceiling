#include "bench/model.hh"

#include <benchmark/reporter.h>

#include <cmath>
#include <iomanip>
#include <limits>
#include <locale>
#include <optional>
#include <ostream>
#include <span>
#include <sstream>
#include <string>
#include <string_view>

namespace msc::bench
{
    namespace
    {
        std::string json_string(std::string_view value)
        {
            constexpr std::string_view hex = "0123456789abcdef";
            std::string result{"\""};
            for (const auto character : value)
            {
                const auto byte = static_cast<unsigned char>(character);
                if (byte == '\"' || byte == '\\')
                {
                    result += '\\';
                    result += character;
                }
                else if (byte < 0x20)
                {
                    result += "\\u00";
                    result += hex[byte >> 4];
                    result += hex[byte & 0x0f];
                }
                else
                    result += character;
            }
            return result + '\"';
        }

        void number(std::ostream& out, std::optional<double> value)
        {
            if (value && std::isfinite(*value))
                out << *value;
            else
                out << "null";
        }

        void coefficients(std::ostream& out, const ScalingModel& model)
        {
            const auto valid = model.status == "validated";
            out << ",\"intercept_seconds\":";
            number(out,
                   valid ? std::optional{model.intercept_seconds}
                         : std::nullopt);
            out << ",\"slope_seconds_per_star\":";
            number(out,
                   valid ? std::optional{model.slope_seconds_per_star}
                         : std::nullopt);
        }

        void sources(std::ostream& out, const ScalingModel& model)
        {
            out << ",\"min_count\":" << model.min_count
                << ",\"max_count\":" << model.max_count
                << ",\"sample_counts\":[";
            bool first = true;
            for (const auto count : model.sample_counts)
            {
                if (!first)
                    out << ',';
                out << count;
                first = false;
            }
            out << ']';
        }

        void validation(std::ostream& out, const ScalingModel& model)
        {
            out << ",\"validation\":{\"method\":\"leave_one_size_out\","
                   "\"point_statistic\":\"median_repetition_duration\","
                   "\"minimum_distinct_sizes\":4,\"minimum_repetitions_per_"
                   "size\":2,"
                   "\"relative_error_limit\":0.1,\"points\":"
                << model.validation_points << ",\"max_relative_error\":";
            number(out, model.max_relative_validation_error);
            out << '}';
        }

        void model_json(std::ostream& out, const ScalingModel& model)
        {
            out << "{\"group\":" << json_string(model.group)
                << ",\"family\":" << json_string(model.family)
                << ",\"metric\":" << json_string(model.metric)
                << ",\"unit\":" << json_string(model.unit)
                << ",\"kind\":" << json_string(model.kind)
                << ",\"status\":" << json_string(model.status)
                << ",\"reason\":" << json_string(model.reason);
            coefficients(out, model);
            sources(out, model);
            validation(out, model);
            out << ",\"prediction\":{\"status\":"
                << json_string(model.prediction_status)
                << ",\"reason\":" << json_string(model.prediction_reason)
                << ",\"seconds\":";
            number(out, model.predicted_seconds);
            out << "}}";
        }
    } // namespace

    std::string
    scaling_json(std::span<const benchmark::BenchmarkReporter::Run> runs,
                 const AnalysisOptions& options)
    {
        std::ostringstream result;
        result.imbue(std::locale::classic());
        result << std::setprecision(std::numeric_limits<double>::max_digits10);
        result << "{\"version\":1,\"options\":{\"reference_count\":"
               << options.reference_count << ",\"prediction_count\":";
        if (options.prediction_count)
            result << *options.prediction_count;
        else
            result << "null";
        result << ",\"allow_extrapolation\":"
               << (options.allow_extrapolation ? "true" : "false")
               << "},\"models\":[";
        bool first = true;
        for (const auto& model : scaling_models(runs, options))
        {
            if (!first)
                result << ',';
            model_json(result, model);
            first = false;
        }
        result << "]}";
        return result.str();
    }
} // namespace msc::bench
