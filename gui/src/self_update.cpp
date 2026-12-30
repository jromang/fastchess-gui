#include "self_update.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <map>
#include <set>
#include <system_error>
#include <utility>

#ifdef _WIN32
#    include <windows.h>
#else
#    include <fcntl.h>
#    include <sys/file.h>
#    include <unistd.h>
#    ifdef __APPLE__
#        include <mach-o/dyld.h>
#        include <spawn.h>
#        include <stdio.h>
#        include <sys/wait.h>
extern char** environ;
#    endif
#endif

#include <monocypher-ed25519.h>

#include <json.hpp>
#include <tour/files.hpp>

#include "archives.hpp"

namespace fcg::update {

namespace fs = std::filesystem;

namespace {

constexpr const char* DOWNLOAD = "download";
constexpr const char* NEW      = "new";
constexpr const char* PREVIOUS = "previous";
constexpr const char* STATE    = "state.json";

std::string readAll(const fs::path& file) {
    std::ifstream in(file, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), {}};
}

std::optional<std::vector<ListedFile>> listIn(const fs::path& folder) {
    std::error_code ec;
    if (!fs::is_regular_file(folder / FILE_LIST, ec)) return std::nullopt;
    return parseFileList(readAll(folder / FILE_LIST));
}

bool saveState(const Place& place, const State& s, std::string* error = nullptr) {
    const nlohmann::json j{{"ready", s.ready},
                           {"previous", s.previous},
                           {"installing", s.installing},
                           {"installed", s.installed},
                           {"error", s.error}};
    std::error_code ec;
    fs::create_directories(place.work(), ec);
    try {
        tour::replaceFile(place.work() / STATE, j.dump(2) + "\n");
        return true;
    } catch (const std::exception& e) {
        if (error) *error = e.what();
        return false;
    }
}

std::optional<std::vector<uint8_t>> fromHex(std::string_view hex) {
    if (hex.size() % 2 != 0) return std::nullopt;
    std::vector<uint8_t> out;
    const auto digit = [](char c) {
        return c >= '0' && c <= '9'   ? c - '0'
               : c >= 'a' && c <= 'f' ? c - 'a' + 10
               : c >= 'A' && c <= 'F' ? c - 'A' + 10
                                      : -1;
    };
    for (std::size_t i = 0; i < hex.size(); i += 2) {
        const int a = digit(hex[i]), b = digit(hex[i + 1]);
        if (a < 0 || b < 0) return std::nullopt;
        out.push_back(static_cast<uint8_t>(a * 16 + b));
    }
    return out;
}

// On macOS, the list is in the application: it tells which version an application is.
fs::path listOf(const fs::path& app) { return app / "Contents" / "Resources" / FILE_LIST; }
// The application in `folder` is the version whose list is `list`.
bool isVersion(const fs::path& app, const fs::path& list) {
    const auto has = readAll(listOf(app));
    return !has.empty() && has == readAll(list);
}

// Whether the user may make and rename files in `folder`.
bool writable(const fs::path& folder) {
#ifdef _WIN32
    // The attributes and access() do not tell the rights: a file made there, gone at once.
    const auto probe = folder / (std::string(WORK) + "-probe");
    const HANDLE h   = CreateFileW(probe.c_str(), GENERIC_WRITE | DELETE, 0, nullptr, CREATE_NEW,
                                   FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    CloseHandle(h);
    return true;
#else
    return ::access(folder.c_str(), W_OK | X_OK) == 0;
#endif
}

// The tests' power cut (cutAfter()).
int g_steps = -1;
void step() {
    if (g_steps < 0) return;
    if (g_steps == 0) {
        g_steps = -1;
        throw Cut{};
    }
    --g_steps;
}

bool move(const fs::path& from, const fs::path& to, std::string& error) {
    step();
    std::error_code ec;
    if (to.has_parent_path()) fs::create_directories(to.parent_path(), ec);
    fs::rename(from, to, ec);
    if (!ec) return true;
    error = "cannot move " + from.string() + ": " + ec.message();
    return false;
}

// `coming` in the place of `file`, which goes to `aside`: at no moment without a file there where the system can, a
// moment of a few microseconds elsewhere. A program or a library that runs can be moved, not written over.
bool swapIn(const fs::path& file, const fs::path& coming, const fs::path& aside, std::string& error) {
    std::error_code ec;
    if (aside.has_parent_path()) fs::create_directories(aside.parent_path(), ec);
    if (file.has_parent_path()) fs::create_directories(file.parent_path(), ec);
    if (!fs::exists(file, ec)) return move(coming, file, error);  // new in this version, or already aside
#ifdef _WIN32
    step();
    // An antivirus may hold a file it has just seen written: a few more tries before the renames.
    for (int i = 0; i < 10 && fs::is_regular_file(file, ec); ++i) {
        if (i > 0) Sleep(200);
        if (ReplaceFileW(file.c_str(), coming.c_str(), aside.c_str(), REPLACEFILE_IGNORE_MERGE_ERRORS, nullptr,
                         nullptr))
            return true;
    }
#else
    if (fs::is_regular_file(file, ec)) {
        step();
        fs::remove(aside, ec);
        fs::create_hard_link(file, aside, ec);
        if (!ec) return move(coming, file, error);
    }
#    ifdef __APPLE__
    else {
        step();
        // The application, a folder. Cut between the two, the old one is where the new one was: exchange() and undo()
        // look at which is which.
        if (::renamex_np(coming.c_str(), file.c_str(), RENAME_SWAP) == 0) return move(coming, aside, error);
    }
#    endif
#endif
    // A disk without hard links (exFAT, a USB stick), or the system's own way refused.
    if (fs::exists(file, ec) && !move(file, aside, error)) return false;
    if (move(coming, file, error)) return true;
    std::string ignored;
    (void)move(aside, file, ignored);
    return false;
}

// What an exchange of WORK/new and the program's files does.
struct Exchange {
    std::vector<std::string> in;   // from WORK/new to the folder, the program last
    std::vector<std::string> out;  // to WORK/previous, not in the version coming
};

Exchange exchangeOf(const Place& place, const std::vector<ListedFile>& now, const std::vector<ListedFile>& coming) {
    Exchange x;
    if (place.bundle) {
        x.in.push_back(place.program);
        return x;
    }
    std::error_code ec;
    std::map<std::string, std::string> have;
    for (const auto& f : now) have[f.path] = f.sha256;
    std::set<std::string> kept;
    bool program = false;
    for (const auto& f : coming) {
        kept.insert(f.path);
        const auto it = have.find(f.path);
        if (it != have.end() && it->second == f.sha256 && fs::exists(place.folder / f.path, ec)) continue;
        if (f.path == place.program)
            program = true;
        else
            x.in.push_back(f.path);
    }
    if (program) x.in.push_back(place.program);
    for (const auto& f : now)
        if (!kept.count(f.path)) x.out.push_back(f.path);
    return x;
}

// The exchange made, from wherever an earlier try stopped: what is no longer in WORK/new is in place already.
bool exchange(const Place& place, std::string& error) {
    const auto coming = place.work() / NEW, aside = place.work() / PREVIOUS;
    std::error_code ec;
    std::vector<ListedFile> before, after;
    if (!place.bundle) {
        const auto b = listIn(aside), a = listIn(coming);
        if (!b || !a) {
            error = "the list of the program's files is missing";
            return false;
        }
        before = *b;
        after  = *a;
        // A release can introduce new files. A user may already have a different file of that name
        // beside a portable installation. Do not take it over, even temporarily.
        std::set<std::string> owned;
        for (const auto& f : before) owned.insert(f.path);
        for (const auto& f : after) {
            if (!owned.contains(f.path) && fs::exists(coming / f.path, ec) && fs::exists(place.folder / f.path, ec)) {
                error = "a file of your own already exists: " + f.path;
                return false;
            }
        }
    }
    if (place.bundle && isVersion(place.folder / place.program, coming / FILE_LIST)) {
        if (fs::exists(coming / place.program, ec)) return move(coming / place.program, aside / place.program, error);
        return true;
    }
    const auto x = exchangeOf(place, before, after);
    std::map<std::string, std::string> hashes;
    for (const auto& file : after) hashes[file.path] = file.sha256;
    for (const auto& f : x.in) {
        const bool staged = fs::exists(coming / f, ec);
        // Installation may be much later than preparation. Also check files already moved if we
        // are finishing an interrupted exchange.
        const auto src = (staged ? coming : place.folder) / f;
        if (!place.bundle && (fs::is_symlink(src, ec) || sha256File(src) != hashes.at(f))) {
            error = f + " is missing or damaged";
            return false;
        }
        if (staged) {
            if (!swapIn(place.folder / f, coming / f, aside / f, error)) return false;
        } else if (!fs::exists(place.folder / f, ec)) {
            error = f + " is missing from the new version";
            return false;
        }
    }
    for (const auto& f : x.out)
        if (fs::exists(place.folder / f, ec) && !move(place.folder / f, aside / f, error)) return false;
    if (!place.bundle) {
        // The list last: until it is there, the program's files are the version's before.
        try {
            tour::replaceFile(place.folder / FILE_LIST, readAll(coming / FILE_LIST));
        } catch (const std::exception& e) {
            error = e.what();
            return false;
        }
    }
    tour::syncFolder(place.folder);
    return true;
}

// Everything put back as WORK/previous has it. What cannot be is told to nobody: there is nothing else to try.
void undo(const Place& place) {
    const auto coming = place.work() / NEW, aside = place.work() / PREVIOUS;
    std::error_code ec;
    std::string error;
    std::set<std::string> had;
    std::vector<std::string> back;
    if (place.bundle) {
        const auto app = place.folder / place.program;
        if (isVersion(app, aside / FILE_LIST)) return;
        if (!fs::exists(aside / place.program, ec)) (void)move(coming / place.program, aside / place.program, error);
        back.push_back(place.program);
    } else if (const auto before = listIn(aside)) {
        for (const auto& f : *before) {
            had.insert(f.path);
            back.push_back(f.path);
        }
        if (const auto after = listIn(coming))
            for (const auto& f : *after)  // new files, already in place
                if (!had.count(f.path) && !fs::exists(coming / f.path, ec) && fs::exists(place.folder / f.path, ec))
                    (void)move(place.folder / f.path, coming / f.path, error);
        back.push_back(FILE_LIST);
    }
    for (const auto& f : back)
        if (fs::exists(aside / f, ec)) (void)swapIn(place.folder / f, aside / f, coming / f, error);
    tour::syncFolder(place.folder);
}

void removeTree(const fs::path& folder) {
    std::error_code ec;
    fs::remove_all(folder, ec);
}

// After an exchange that ended.
void finish(const Place& place, State s) {
    s.installing = false;
    s.installed  = std::exchange(s.ready, {});
    s.error.clear();
    saveState(place, s);
    removeTree(place.work() / NEW);
}

#ifdef __APPLE__
// A system tool run to its end; its exit code, -1 when it did not start.
int runTool(const std::vector<std::string>& command) {
    std::vector<char*> argv;
    for (const auto& a : command) argv.push_back(const_cast<char*>(a.c_str()));
    argv.push_back(nullptr);
    pid_t pid = 0;
    if (posix_spawn(&pid, argv[0], nullptr, nullptr, argv.data(), environ) != 0) return -1;
    int status = 0;
    while (waitpid(pid, &status, 0) < 0)
        if (errno != EINTR) return -1;
    return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
}
#endif

// The archive's files into `folder`, without the folder that holds them all in it. Why not, empty when done.
std::string unpack(const Place& place, const fs::path& archive, const fs::path& folder,
                   const std::atomic<bool>* cancel) {
    std::error_code ec;
    fs::create_directories(folder, ec);
#ifdef __APPLE__
    if (place.bundle) {
        // ditto, which made it: the permissions, the links and the signature of the application as they were.
        const auto all = fs::path(folder).concat("-all");
        removeTree(all);
        if (runTool({"/usr/bin/ditto", "-x", "-k", archive.string(), all.string()}) != 0)
            return "ditto cannot unpack " + archive.string();
        std::string error = "the application is not in the archive";
        for (const auto& top : fs::directory_iterator(all, ec)) {
            const auto app = top.path() / "fastchess-gui.app";
            if (!fs::is_directory(app, ec)) continue;
            error.clear();
            if (runTool({"/usr/bin/codesign", "--verify", "--deep", "--strict", app.string()}) != 0)
                error = "the application's seal is broken";
            else if (fs::copy_file(listOf(app), folder / FILE_LIST, ec); ec)
                error = "the application has no list of its files";
            else
                (void)move(app, folder / place.program, error);
            break;
        }
        removeTree(all);
        return error;
    }
#endif
    const auto inside = [](std::string_view name) {
        const auto slash = name.find('/');
        return slash == std::string_view::npos ? std::string_view() : name.substr(slash + 1);
    };
    std::string failed;
    const auto error = archives::readFiles(archive, [&](const std::string& name, std::string_view data) {
        // The same check as the list's: a path that stays in the folder.
        const std::string path(inside(name));
        if (cancel && cancel->load())
            failed = "cancelled";
        else if (!parseFileList(std::string(64, '0') + "  " + path))
            failed = "a path of the archive leaves its folder: " + name;
        else {
            fs::create_directories((folder / path).parent_path(), ec);
            try {
                tour::replaceFile(folder / path, data);
            } catch (const std::exception& e) {
                failed = "cannot write " + path + ": " + e.what();
            }
        }
        return failed.empty();
    });
    if (!failed.empty()) return failed;
    if (!error.empty()) return error;
    const auto list = listIn(folder);
    if (!list) return "the archive has no list of its files";
    bool program = false;
    for (const auto& f : *list) {
        if (sha256File(folder / f.path) != f.sha256) return f.path + " is not as the archive's list tells";
        program = program || f.path == place.program;
    }
    if (!program) return "the program is not in the archive";
#ifndef _WIN32
    fs::permissions(folder / place.program, fs::perms::owner_exec | fs::perms::group_exec | fs::perms::others_exec,
                    fs::perm_options::add, ec);
    if (ec) return "cannot make the program executable: " + ec.message();
#endif
    return {};
}

}  // namespace

void cutAfter(int steps) { g_steps = steps; }

std::optional<std::vector<ListedFile>> parseFileList(std::string_view text) {
    std::vector<ListedFile> out;
    while (!text.empty()) {
        const auto end = text.find('\n');
        auto line      = text.substr(0, end);
        text           = end == std::string_view::npos ? std::string_view() : text.substr(end + 1);
        if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
        if (line.empty()) continue;
        if (line.size() < 67 || line[64] != ' ' || (line[65] != ' ' && line[65] != '*')) return std::nullopt;
        ListedFile f{std::string(line.substr(0, 64)), std::string(line.substr(66))};
        for (auto& c : f.sha256) {
            if (!std::isxdigit(static_cast<unsigned char>(c))) return std::nullopt;
            c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        }
        if (f.path.rfind("./", 0) == 0) f.path.erase(0, 2);
        // Each part of the path a plain name: neither "..", nor a drive, nor another separator.
        for (std::size_t at = 0;;) {
            const auto slash = f.path.find('/', at);
            const auto part  = std::string_view(f.path).substr(at, slash == std::string::npos ? slash : slash - at);
            if (!tour::plainFileName(part) || part == WORK) return std::nullopt;
            if (slash == std::string::npos) break;
            at = slash + 1;
        }
        out.push_back(std::move(f));
    }
    if (out.empty()) return std::nullopt;
    return out;
}

std::string archiveName(std::string_view version) {
    if (version.empty() || !tour::plainFileName(version)) return {};
    const auto name = "fastchess-gui-v" + std::string(version);
#if defined(_WIN32) && defined(__x86_64__)
    return name + "-windows-x86_64.zip";
#elif defined(__APPLE__)
    return name + "-macos-universal.zip";
#elif defined(__linux__) && defined(__x86_64__)
    return name + "-linux-x86_64.tar.gz";
#else
    return {};
#endif
}

const Keys& publicKeys() {
    // The half that signs is a secret of the repository's release environment, which the workflow's release job alone
    // reads, for a tag alone (docs/design/updates.md).
    static const Keys keys{"c9c3586bc3676e97f14f652fae7782bf257d142193377e02975d56734407fe59"};
    return keys;
}

bool signedBy(std::string_view text, std::string_view signature, const Keys& keys) {
    if (signature.size() != 64) return false;
    return std::any_of(keys.begin(), keys.end(), [&](const std::string& hex) {
        const auto key = fromHex(hex);
        return key && key->size() == 32 &&
               crypto_ed25519_check(reinterpret_cast<const uint8_t*>(signature.data()), key->data(),
                                    reinterpret_cast<const uint8_t*>(text.data()), text.size()) == 0;
    });
}

fs::path runningProgram() {
    std::error_code ec;
#ifdef _WIN32
    std::wstring buffer(32768, L'\0');
    const DWORD n = GetModuleFileNameW(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
    if (n == 0 || n >= buffer.size()) return {};
    buffer.resize(n);
    return buffer;
#elif defined(__APPLE__)
    uint32_t size = 0;
    _NSGetExecutablePath(nullptr, &size);
    std::string buffer(size, '\0');
    if (size == 0 || _NSGetExecutablePath(buffer.data(), &size) != 0) return {};
    const auto exe = fs::canonical(buffer.c_str(), ec);
    return ec ? fs::path() : exe;
#else
    const auto exe = fs::read_symlink("/proc/self/exe", ec);
    return ec ? fs::path() : exe;
#endif
}

Place placeOf(const fs::path& executable) {
    Place place;
    if (executable.empty()) return place;
    std::error_code ec;
    auto folder   = executable.parent_path();
    place.program = executable.filename().string();
    if (folder.filename() == "MacOS" && folder.parent_path().filename() == "Contents") {
        const auto app = folder.parent_path().parent_path();
        place.bundle   = true;
        place.program  = app.filename().string();
        place.folder   = app.parent_path();
        if (!fs::is_regular_file(listOf(app), ec)) return place;
        if (app.string().find("/AppTranslocation/") != std::string::npos) {
            place.refusal = Place::Refusal::Translocated;
            return place;
        }
    } else {
        place.folder    = folder;
        const auto list = listIn(folder);
        if (!list || std::none_of(list->begin(), list->end(), [&](const auto& f) { return f.path == place.program; }))
            return place;
    }
    place.refusal = archiveName("0").empty()  ? Place::Refusal::NoArchive
                    : !writable(place.folder) ? Place::Refusal::NotWritable
                                              : Place::Refusal::None;
    return place;
}

State stateOf(const Place& place) {
    State s;
    std::error_code ec;
    if (!place.ok() || place.folder.empty() || fs::is_symlink(place.work(), ec) ||
        !fs::is_regular_file(place.work() / STATE, ec))
        return s;
    try {
        const auto j = nlohmann::json::parse(readAll(place.work() / STATE));
        s.ready      = j.value("ready", std::string{});
        s.previous   = j.value("previous", std::string{});
        s.installing = j.value("installing", false);
        s.installed  = j.value("installed", std::string{});
        s.error      = j.value("error", std::string{});
    } catch (const nlohmann::json::exception&) {
        return {};
    }
    // Deleted by hand since.
    if (!fs::exists(place.work() / NEW, ec) && !s.installing) s.ready.clear();
    if (!fs::exists(place.work() / PREVIOUS, ec)) s.previous.clear();
    return s;
}

void acknowledge(const Place& place) {
    auto s = stateOf(place);
    if (s.installed.empty() && s.error.empty()) return;
    s.installed.clear();
    s.error.clear();
    saveState(place, s);
}

Prepared prepare(const Place& place, const Release& release, DownloadProgress* progress,
                 const std::atomic<bool>* cancel, const Keys& keys) {
    using Fault = Prepared::Fault;
    Prepared out;
    const auto fail = [&](Fault fault, std::string detail) {
        out.fault  = fault;
        out.detail = std::move(detail);
        return out;
    };
    if (!place.ok() || stateOf(place).installing) return fail(Fault::Disk, "cannot update here");
    const auto name  = archiveName(release.version);
    const auto asset = [&](std::string_view wanted) -> const Asset* {
        const auto it = std::find_if(release.assets.begin(), release.assets.end(),
                                     [&](const Asset& a) { return a.name == wanted; });
        return it == release.assets.end() ? nullptr : &*it;
    };
    const auto* archive = name.empty() ? nullptr : asset(name);
    const auto* sums    = asset(SUMS);
    const auto* sig     = asset(SIGNATURE);
    if (!archive || !sums || !sig)
        return fail(Fault::NoFile, "the release has no " + std::string(!archive ? name : !sums ? SUMS : SIGNATURE));

    std::error_code ec;
    fs::create_directories(place.work(), ec);
    if (ec || fs::is_symlink(place.work(), ec)) return fail(Fault::Disk, "cannot create the update folder");
    // All windows of this installation share one staging directory.
    std::optional<tour::FolderLock> lock;
    try {
        lock.emplace(place.work());
    } catch (const std::exception& e) {
        return fail(Fault::Disk, e.what());
    }
    const auto downloads = place.work() / DOWNLOAD;
    // What is left of another version's download goes.
    if (fs::is_directory(downloads, ec)) {
        std::vector<fs::path> others;
        for (const auto& e : fs::directory_iterator(downloads, ec))
            if (e.path().filename().string().rfind(name, 0) != 0) others.push_back(e.path());
        for (const auto& o : others) removeTree(o);
    }
    if (progress) progress->size = archive->size;

    const auto get = [&](const Asset& a, DownloadProgress* told, std::string_view sha256) {
        const auto got = httpDownload(a.url, downloads / a.name, told, cancel, sha256);
        if (got.ok) return true;
        out.net    = got.failure;
        out.detail = got.error;
        out.fault  = got.failure.cancelled()                            ? Fault::Cancelled
                     : got.failure.kind == NetFailure::Kind::Unwritable ? Fault::Disk
                     : got.failure.kind == NetFailure::Kind::Unexpected ? Fault::Damaged
                                                                        : Fault::Network;
        return false;
    };
    // The list and its signature first: nothing big is downloaded for a release that is not signed.
    if (!get(*sums, nullptr, {}) || !get(*sig, nullptr, {})) return out;
    const auto text = readAll(downloads / SUMS);
    if (!signedBy(text, readAll(downloads / SIGNATURE), keys)) {
        removeTree(downloads);
        return fail(Fault::Signature, std::string(SUMS) + " is not signed by fastchess-gui's key");
    }
    const auto listed = parseFileList(text);
    std::string sha256;
    if (listed)
        for (const auto& f : *listed)
            if (f.path == name) sha256 = f.sha256;
    if (sha256.empty()) return fail(Fault::NoFile, name + " is not in " + SUMS);
    if (sha256File(downloads / name) != sha256 && !get(*archive, progress, sha256)) return out;
    if (cancel && cancel->load()) return fail(Fault::Cancelled, "cancelled");
    if (progress && archive->size > 0) progress->bytes = archive->size;

    // Unpacked aside, and named "new" once it is whole and checked.
    const auto part = place.work() / "new.part";
    removeTree(part);
    const auto error = unpack(place, downloads / name, part, cancel);
    if (!error.empty()) {
        removeTree(part);
        if (error == "cancelled") return fail(Fault::Cancelled, error);
        const bool disk = error.rfind("cannot write", 0) == 0;
        if (!disk) removeTree(downloads);
        return fail(disk ? Fault::Disk : Fault::Damaged, error);
    }
    if (cancel && cancel->load()) {
        removeTree(part);
        return fail(Fault::Cancelled, "cancelled");
    }
    auto s = stateOf(place);
    s.ready.clear();
    s.error.clear();
    std::string why;
    if (!saveState(place, s, &why)) return fail(Fault::Disk, why);
    removeTree(place.work() / NEW);
    if (!move(part, place.work() / NEW, why)) return fail(Fault::Disk, why);
    s.ready = release.version;
    if (!saveState(place, s, &why)) return fail(Fault::Disk, why);
    removeTree(downloads);
    return out;
}

void discard(const Place& place) {
    std::error_code ec;
    if (!place.ok() || !fs::is_directory(place.work(), ec) || fs::is_symlink(place.work(), ec)) return;
    std::optional<tour::FolderLock> lock;
    try {
        lock.emplace(place.work());
    } catch (const std::exception&) {
        return;  // Another window is downloading.
    }
    auto s = stateOf(place);
    if (s.installing) return;  // recover()'s
    removeTree(place.work() / DOWNLOAD);
    removeTree(place.work() / "new.part");
    if (!s.ready.empty()) {
        s.ready.clear();
        saveState(place, s);
        removeTree(place.work() / NEW);
    }
    if (s.previous.empty() && s.installed.empty() && s.error.empty()) {
        lock.reset();
        removeTree(place.work());
    }
}

Installed install(const Place& place, std::string_view current) {
    Installed out;
    auto s = stateOf(place);
    if (!place.ok() || s.ready.empty() || s.installing) {
        out.error = "no version is ready";
        return out;
    }
    const auto coming = place.work() / NEW, aside = place.work() / PREVIOUS;
    s.previous.clear();
    if (!saveState(place, s, &out.error)) return out;
    removeTree(aside);
    std::error_code ec;
    fs::create_directories(aside, ec);
    fs::copy_file(place.bundle ? listOf(place.folder / place.program) : place.folder / FILE_LIST, aside / FILE_LIST,
                  fs::copy_options::overwrite_existing, ec);
    if (ec) {
        out.error = "cannot keep the list of the program's files: " + ec.message();
        return out;
    }
    s.previous   = std::string(current);
    s.installing = true;
    if (!saveState(place, s, &out.error)) return out;
    if (exchange(place, out.error)) {
        finish(place, s);
        out.ok = true;
        return out;
    }
    undo(place);
    s.installing = false;
    s.previous.clear();
    s.ready.clear();
    s.error = out.error;
    saveState(place, s);
    removeTree(coming);
    removeTree(aside);
    return out;
}

Installed goBack(const Place& place, std::string_view current) {
    Installed out;
    auto s = stateOf(place);
    if (!place.ok() || s.previous.empty() || s.installing) {
        out.error = "no earlier version is kept";
        return out;
    }
    const auto wanted = std::exchange(s.previous, {});
    s.ready.clear();
    if (!saveState(place, s, &out.error)) return out;
    removeTree(place.work() / NEW);
    if (!move(place.work() / PREVIOUS, place.work() / NEW, out.error)) return out;
    s.ready = wanted;
    if (!saveState(place, s, &out.error)) return out;
    return install(place, current);
}

bool recover(const Place& place) {
    auto s = stateOf(place);
    if (!place.ok() || !s.installing) return false;
    std::string error;
    if (exchange(place, error)) {
        finish(place, s);
        return true;
    }
    undo(place);
    s.installing = false;
    s.ready.clear();
    s.previous.clear();
    s.error = error;
    saveState(place, s);
    removeTree(place.work() / NEW);
    return true;
}

#ifdef _WIN32

InUse::InUse(const fs::path& executable) {
    // A name for this program's file: its path without its case, hashed (a mutex's name takes no backslash).
    uint64_t hash = 14695981039346656037ull;
    for (const wchar_t c : executable.wstring()) {
        hash ^= static_cast<uint64_t>(towlower(c));
        hash *= 1099511628211ull;
    }
    name_  = L"Local\\fastchess-gui-" + std::to_wstring(hash);
    mutex_ = CreateMutexW(nullptr, FALSE, name_.c_str());
}

InUse::~InUse() {
    if (mutex_) CloseHandle(mutex_);
}

bool InUse::alone() {
    if (!mutex_) return false;
    // The name lives as long as a process holds it: let go of, it is still there when another one does.
    CloseHandle(mutex_);
    SetLastError(ERROR_SUCCESS);
    mutex_ = CreateMutexW(nullptr, FALSE, name_.c_str());
    return mutex_ && GetLastError() != ERROR_ALREADY_EXISTS;
}

#else

InUse::InUse(const fs::path& executable) : fd_(::open(executable.c_str(), O_RDONLY | O_CLOEXEC)) {
    if (fd_ >= 0) (void)::flock(fd_, LOCK_SH | LOCK_NB);
}

InUse::~InUse() {
    if (fd_ >= 0) ::close(fd_);
}

bool InUse::alone() {
    if (fd_ < 0) return false;
    const bool alone = ::flock(fd_, LOCK_EX | LOCK_NB) == 0;
    (void)::flock(fd_, LOCK_SH | LOCK_NB);
    return alone;
}

#endif

}  // namespace fcg::update
