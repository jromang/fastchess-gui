#pragma once

// fastchess-gui replaced by a new version of itself, in two steps:
//
// - prepare(), while the program works: the release's archive for this system downloaded (resumed after a cut),
//   checked, then unpacked beside the program. Its SHA-256 is the one SHA256SUMS.txt gives, and that file is signed
//   (Ed25519, SHA256SUMS.txt.sig) with a key whose public half is built into the program: a file that anyone else put
//   in the release is not taken. The archive's name, which has the version, is in what is signed.
// - install(), as the program ends or before its window opens: the program's own files are exchanged, one rename each,
//   for the new ones. Never the folder as a whole: in the portable mode the user's profile, engines and books are in
//   it. FILES.txt, in every archive, lists the program's files with their SHA-256: those that did not change stay in
//   place, those the new version no longer has go away. On macOS, the application is one unit, exchanged whole.
//
// The files replaced are kept until the next update (goBack()). What is under way is written first (state.json): an
// install cut half way is finished, or undone, by recover() at the next start.
//
// Everything is in one folder beside the program's files, WORK, so that a rename is enough. Without ImGui.

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "https.hpp"
#include "net_failure.hpp"
#include "update_check.hpp"

namespace fcg::update {

inline constexpr const char* WORK      = ".fastchess-gui-update";
inline constexpr const char* FILE_LIST = "FILES.txt";
inline constexpr const char* SUMS      = "SHA256SUMS.txt";
inline constexpr const char* SIGNATURE = "SHA256SUMS.txt.sig";

// A file of FILES.txt or of SHA256SUMS.txt: "<SHA-256>  <path>" a line, as sha256sum writes them.
struct ListedFile {
    std::string sha256;
    std::string path;  // with forward slashes
    bool operator==(const ListedFile&) const = default;
};
// The files listed; nullopt when a line is not one, or its path leaves the folder ("../x", "/x", "C:x").
[[nodiscard]] std::optional<std::vector<ListedFile>> parseFileList(std::string_view text);

// The archive of `version` for this system and processor, as the release names it; empty when it has none.
[[nodiscard]] std::string archiveName(std::string_view version);

// An Ed25519 public key, 32 bytes, in hexadecimal. The program takes a list signed by any of its keys, so that a new
// one can be shipped in a version signed with the old one (docs/design/updates.md).
using Keys = std::vector<std::string>;
[[nodiscard]] const Keys& publicKeys();
[[nodiscard]] bool signedBy(std::string_view text, std::string_view signature, const Keys& keys);

// Where this program is, and whether it can replace itself there.
struct Place {
    enum class Refusal {
        None,
        NotARelease,   // no list of its files: built from its sources, or packaged by someone else
        NotWritable,   // its folder is another user's or the system's
        Translocated,  // macOS runs it from a temporary place, the application still where it was downloaded
        NoArchive,     // the releases have none for this system
    };
    std::filesystem::path folder;  // the one that holds the files replaced (on macOS, the application)
    std::string program;           // the program in it: "fastchess-gui", "fastchess-gui.exe", "fastchess-gui.app"
    bool bundle     = false;       // macOS: one unit, the application
    Refusal refusal = Refusal::NotARelease;

    [[nodiscard]] bool ok() const noexcept { return refusal == Refusal::None; }
    [[nodiscard]] std::filesystem::path work() const { return folder / WORK; }
};
// `executable`: runningProgram(), or a test's.
[[nodiscard]] Place placeOf(const std::filesystem::path& executable);
// This program's file; empty when the system does not tell.
[[nodiscard]] std::filesystem::path runningProgram();

// What is beside the program: kept in WORK/state.json.
struct State {
    std::string ready;        // the version unpacked, waiting for the install; empty for none
    std::string previous;     // the version whose files are kept, for goBack()
    bool installing = false;  // an install began, and did not say it ended
    std::string installed;    // the version just installed, until its notice is closed; empty for none
    std::string error;        // why the last install was undone, in English; empty for none
};
[[nodiscard]] State stateOf(const Place& place);
// The notice of the version installed closed, or the failure read.
void acknowledge(const Place& place);

struct Prepared {
    enum class Fault {
        None,
        Cancelled,
        Network,    // `net` says what
        NoFile,     // the release has no archive for this system, or no signed list
        Signature,  // the list is not signed by one of the keys: nothing was kept
        Damaged,    // the archive is not the one the list tells, or cannot be unpacked
        Disk,       // a file could not be written
    };
    Fault fault = Fault::None;
    NetFailure net;
    std::string detail;  // in English, the log's

    [[nodiscard]] bool ok() const noexcept { return fault == Fault::None; }
};
// Downloads, checks and unpacks `release`'s archive: stateOf().ready is then its version. Blocks: from a thread of its
// own. Stopped by `cancel`, what came of the archive is kept, and the next call goes on from there.
[[nodiscard]] Prepared prepare(const Place& place, const Release& release, DownloadProgress* progress = nullptr,
                               const std::atomic<bool>* cancel = nullptr, const Keys& keys = publicKeys());
// What was downloaded or unpacked and not installed, deleted.
void discard(const Place& place);

struct Installed {
    bool ok = false;
    std::string error;  // why the program stays as it was, in English
};
// The version ready put in place of `current`, whose files are kept. On a failure, everything is put back.
[[nodiscard]] Installed install(const Place& place, std::string_view current);
// The version kept put back in place of `current`, which is kept in its turn.
[[nodiscard]] Installed goBack(const Place& place, std::string_view current);
// An install that did not end, finished, or undone when it cannot be. True when the files changed: the program
// running may be the version replaced, and starts again.
[[nodiscard]] bool recover(const Place& place);

// For the tests: the next install stops dead, with a Cut, before the step after `steps` of them, as a power cut would.
struct Cut {};
void cutAfter(int steps);

// The other processes of this program, its windows and the tournaments left playing: an install waits for their end.
// Held from the start of each to its end.
class InUse {
   public:
    explicit InUse(const std::filesystem::path& executable);
    ~InUse();
    InUse(const InUse&)            = delete;
    InUse& operator=(const InUse&) = delete;
    // No other process holds it now. False if the system cannot tell.
    [[nodiscard]] bool alone();

   private:
#ifdef _WIN32
    void* mutex_ = nullptr;
    std::wstring name_;
#else
    int fd_ = -1;
#endif
};

}  // namespace fcg::update
