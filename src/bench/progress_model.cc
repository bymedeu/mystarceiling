#include "bench/progress_model.hh"

#include <string>

namespace msc::bench
{
    bool ProgressModel::start(const std::string& identity)
    {
        const auto [position, inserted] =
            ordinals_.try_emplace(identity, ordinals_.size() + 1);
        const bool changed = current_ != identity;
        current_ = identity;
        ordinal_ = position->second;
        return inserted || changed;
    }

    void ProgressModel::complete(const std::string& identity)
    {
        completed_.insert(identity);
    }

    std::string ProgressModel::counter() const
    {
        return '[' + std::to_string(ordinal_) + '/' + std::to_string(total_) +
            "; " + std::to_string(done()) + " done]";
    }
} // namespace msc::bench
