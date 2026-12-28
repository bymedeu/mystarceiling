#pragma once

#include <cstddef>
#include <map>
#include <set>
#include <string>

namespace msc::bench
{
    // Ordinals follow first Setup, independently of native completion order.
    // Completion identities come from iteration reports after all repetitions.
    class ProgressModel
    {
    public:
        void select(std::size_t selected)
        {
            total_ = selected;
        }
        bool start(const std::string& identity);
        void complete(const std::string& identity);
        [[nodiscard]] std::string counter() const;
        [[nodiscard]] const std::string& current() const
        {
            return current_;
        }
        [[nodiscard]] std::size_t total() const
        {
            return total_;
        }
        [[nodiscard]] std::size_t started() const
        {
            return ordinals_.size();
        }
        [[nodiscard]] std::size_t done() const
        {
            return completed_.size();
        }

    private:
        std::size_t total_{}, ordinal_{};
        std::map<std::string, std::size_t> ordinals_;
        std::set<std::string> completed_;
        std::string current_{"preparing"};
    };
} // namespace msc::bench
