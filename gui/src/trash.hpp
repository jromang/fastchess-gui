#pragma once

// The system's trash, where a file or a folder deleted can be put back from.

#include <filesystem>
#include <string>

namespace fcg::trash {

// Moves a file or a folder to the trash: the Recycle Bin on Windows (on a local fixed drive only: elsewhere Windows
// would delete it for good), the Trash on macOS, and elsewhere the trash of the freedesktop.org specification (the
// home's, or the one at the top of the drive the path is on). False, the reason in `error`, when it stays where it was.
[[nodiscard]] bool moveToTrash(const std::filesystem::path& path, std::string& error);

#if !defined(_WIN32) && !defined(__APPLE__)
// moveToTrash() into the trash folder `trash` of the specification, its files/ and info/ made when missing. The
// original place is written relative to `top` when `top` is not empty (the trash at the top of a drive), absolute
// otherwise (the home's).
[[nodiscard]] bool moveToTrashIn(const std::filesystem::path& path, const std::filesystem::path& trash,
                                 const std::filesystem::path& top, std::string& error);
#endif

}  // namespace fcg::trash
