#pragma once

// tour::countVariations() off the UI thread, for the setup summary, which asks every frame (#154): a PGN book is
// counted again when its size or time changes, looked at every two seconds.

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <future>
#include <map>
#include <optional>
#include <string>

#include <tour/pgn_lines.hpp>

namespace fcg {

class VariationChecks {
   public:
    VariationChecks()                                  = default;
    VariationChecks(const VariationChecks&)            = delete;
    VariationChecks& operator=(const VariationChecks&) = delete;
    ~VariationChecks();

    // The last count of `book`, nullptr until the first one ends or when the file cannot be read.
    const tour::VariationCount* get(const std::string& book);

   private:
    struct Stamp {
        std::uintmax_t size = 0;
        std::filesystem::file_time_type time{};
        bool operator==(const Stamp&) const = default;
    };
    struct Entry {
        std::optional<tour::VariationCount> count;
        Stamp counted;  // the file as it was counted
        std::chrono::steady_clock::time_point looked{}, asked{};
    };
    std::map<std::string, Entry> entries_;
    std::future<std::optional<tour::VariationCount>> job_;  // one count at a time
    std::string job_book_;
    Stamp job_stamp_;
};

}  // namespace fcg
