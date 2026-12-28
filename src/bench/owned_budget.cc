#include "bench/owned.hh"

#include "appearance_trial_instances.hh"
#include "bench/owned_fixture_private.hh"

#include <glad/gl.h>
#include <mystarceiling/catalogue/catalogue_star.hh>
#include <mystarceiling/render/appearance_trial.hh>

#include <algorithm>
#include <cstddef>
#include <limits>
#include <stdexcept>
#include <vector>

namespace msc::bench
{
    namespace
    {
        std::size_t multiply(std::size_t a, std::size_t b)
        {
            if (b != 0 && a > std::numeric_limits<std::size_t>::max() / b)
                throw std::runtime_error("Owned allocation size overflow");
            return a * b;
        }

        std::size_t add(std::size_t a, std::size_t b)
        {
            if (a > std::numeric_limits<std::size_t>::max() - b)
                throw std::runtime_error("Owned allocation size overflow");
            return a + b;
        }

        void validate_count(std::size_t count)
        {
            if (count == 0 ||
                count > static_cast<std::size_t>(
                            std::numeric_limits<GLsizei>::max()) ||
                count > std::vector<catalogue::CatalogueStar>{}.max_size() ||
                count > std::vector<render::TrialStar>{}.max_size() ||
                count > std::vector<render::trial::Instance>{}.max_size())
                throw std::runtime_error(
                    "Owned count exceeds API/vector limit");
            const auto packed =
                multiply(count, sizeof(render::trial::Instance));
            if (packed > static_cast<std::size_t>(
                             std::numeric_limits<GLsizeiptr>::max()))
                throw std::runtime_error("Owned buffer exceeds GLsizeiptr");
            (void)add(owned_header_bytes, multiply(count, owned_record_bytes));
        }
    } // namespace

    std::size_t planned_owned_bytes(std::size_t count)
    {
        validate_count(count);
        const auto catalogue =
            multiply(count, sizeof(catalogue::CatalogueStar));
        const auto scene = multiply(count, sizeof(render::TrialStar));
        const auto packed = multiply(count, sizeof(render::trial::Instance));
        const auto attachment = multiply(1280U * 720U * 4U, sizeof(GLfloat));
        const auto selection = add(catalogue, scene);
        const auto rendering = add(add(scene, multiply(2, packed)), attachment);
        // Bounded telemetry/IPC, stream and readback scratch. This is a
        // declared payload bound, excluding opaque driver/allocator overhead,
        // not RSS.
        constexpr std::size_t harness = 8U * 1024U * 1024U;
        return add(std::max(selection, rendering), harness);
    }
} // namespace msc::bench
