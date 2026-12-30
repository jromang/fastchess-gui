#pragma once

#include <filesystem>
#include <functional>
#include <string>
#include <string_view>

namespace fcg::archives {

// Only for release archives whose signature and hash have already been checked. The Linux and Windows
// workflows write regular files in a single directory, with short names, no links and no ZIP64 records.
using Entry = std::function<bool(const std::string&, std::string_view)>;
std::string readFiles(const std::filesystem::path& file, const Entry& each);

}  // namespace fcg::archives
