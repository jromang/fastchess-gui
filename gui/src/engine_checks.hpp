#pragma once

#include <filesystem>
#include <string>
#include <vector>

#include "model.hpp"

namespace fcg {

// Rating-list advice, independent of whether the engine speaks UCI correctly.
[[nodiscard]] std::string ratingListAdvice(const std::string& file, const std::string& name,
                                           const std::vector<UciOptionInfo>& options);
[[nodiscard]] std::string dllAdvice(const std::filesystem::path& file);
[[nodiscard]] std::string engineReport(const EngineEntry& entry);

// A legal, non-terminal game, sent in a single position command to exercise long move lists.
extern const char LONG_HISTORY[];

}  // namespace fcg
