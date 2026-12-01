#include "variation_checks.hpp"

#include <system_error>

namespace fcg {

VariationChecks::~VariationChecks() {
    if (job_.valid()) job_.wait();
}

const tour::VariationCount* VariationChecks::get(const std::string& book) {
    using namespace std::chrono;
    const auto now = steady_clock::now();
    if (job_.valid() && job_.wait_for(seconds(0)) == std::future_status::ready) {
        auto& done   = entries_[job_book_];
        done.count   = job_.get();
        done.counted = job_stamp_;
    }
    // The books not asked for a while (the setup changed) are forgotten.
    std::erase_if(entries_, [&](const auto& e) { return e.first != book && now - e.second.asked > minutes(1); });

    auto& entry = entries_[book];
    entry.asked = now;
    if (!job_.valid() && now - entry.looked > seconds(2)) {
        entry.looked = now;
        std::error_code ec;
        Stamp stamp{std::filesystem::file_size(book, ec), {}};
        if (!ec) stamp.time = std::filesystem::last_write_time(book, ec);
        if (ec) {
            entry.count.reset();
        } else if (!entry.count || stamp != entry.counted) {
            job_book_  = book;
            job_stamp_ = stamp;
            job_       = std::async(std::launch::async, [book]() -> std::optional<tour::VariationCount> {
                try {
                    return tour::countVariations(book);
                } catch (const std::exception&) {
                    return std::nullopt;
                }
            });
        }
    }
    return entry.count ? &*entry.count : nullptr;
}

}  // namespace fcg
