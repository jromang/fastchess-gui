#include "trash.hpp"

#include <cerrno>
#include <cstdio>
#include <ctime>
#include <string_view>
#include <system_error>

#ifdef _WIN32
#    include <windows.h>

#    include <shellapi.h>
#elif defined(__APPLE__)
#    include <CoreFoundation/CoreFoundation.h>
#    include <objc/message.h>
#    include <objc/runtime.h>

extern "C" void* objc_autoreleasePoolPush(void);
extern "C" void objc_autoreleasePoolPop(void* pool);
#else
#    include <fcntl.h>
#    include <sys/stat.h>
#    include <unistd.h>

#    include <cstdlib>
#endif

namespace fs = std::filesystem;

namespace fcg::trash {

namespace {

// The path made absolute, without a separator at its end (whose file name would be empty).
fs::path plainAbsolute(const fs::path& path, std::error_code& ec) {
    auto out = fs::absolute(path, ec).lexically_normal();
    if (!out.has_filename() && out.has_relative_path()) out = out.parent_path();
    return out;
}

std::string systemMessage(int code) { return std::error_code(code, std::generic_category()).message(); }

}  // namespace

#ifdef _WIN32

bool moveToTrash(const fs::path& path, std::string& error) {
    std::error_code ec;
    const auto target = plainAbsolute(path, ec);
    if (ec || !fs::exists(fs::symlink_status(target, ec))) {
        error = systemMessage(ENOENT);
        return false;
    }
    std::wstring from = target.wstring();
    // A removable or a network drive has no Recycle Bin: Windows would delete it for good, without a word.
    wchar_t volume[MAX_PATH + 1];
    if (!GetVolumePathNameW(from.c_str(), volume, MAX_PATH + 1) || GetDriveTypeW(volume) != DRIVE_FIXED) {
        error = "this drive has no Recycle Bin";
        return false;
    }
    from.push_back(L'\0');  // a list, ended by two nulls
    SHFILEOPSTRUCTW op{};
    op.wFunc = FO_DELETE;
    op.pFrom = from.c_str();
    // Windows asks before deleting for good what is too large for the Recycle Bin; nothing else is asked or shown.
    op.fFlags      = FOF_ALLOWUNDO | FOF_NOCONFIRMATION | FOF_WANTNUKEWARNING | FOF_NOERRORUI | FOF_SILENT;
    const int code = SHFileOperationW(&op);
    if (code == 0 && !op.fAnyOperationsAborted) return true;
    char text[64];
    std::snprintf(text, sizeof text, code == 0 ? "cancelled" : "the system's error 0x%x", static_cast<unsigned>(code));
    error = text;
    return false;
}

#elif defined(__APPLE__)

bool moveToTrash(const fs::path& path, std::string& error) {
    std::error_code ec;
    const auto target = plainAbsolute(path, ec);
    const auto status = fs::symlink_status(target, ec);
    if (ec || !fs::exists(status)) {
        error = systemMessage(ENOENT);
        return false;
    }
    void* pool         = objc_autoreleasePoolPush();
    const auto& native = target.native();
    const CFURLRef url =
        CFURLCreateFromFileSystemRepresentation(kCFAllocatorDefault, reinterpret_cast<const UInt8*>(native.data()),
                                                static_cast<CFIndex>(native.size()), fs::is_directory(status));
    // [[NSFileManager defaultManager] trashItemAtURL:url resultingItemURL:nil error:&failure], NSURL and CFURL being
    // the same object.
    const id manager = reinterpret_cast<id (*)(Class, SEL)>(objc_msgSend)(objc_getClass("NSFileManager"),
                                                                          sel_registerName("defaultManager"));
    id failure       = nullptr;
    const bool moved = url && manager &&
                       reinterpret_cast<BOOL (*)(id, SEL, id, id*, id*)>(objc_msgSend)(
                           manager, sel_registerName("trashItemAtURL:resultingItemURL:error:"),
                           reinterpret_cast<id>(const_cast<void*>(static_cast<const void*>(url))), nullptr, &failure);
    if (!moved) {
        const id text =
            failure ? reinterpret_cast<id (*)(id, SEL)>(objc_msgSend)(failure, sel_registerName("localizedDescription"))
                    : nullptr;
        const char* utf8 =
            text ? reinterpret_cast<const char* (*)(id, SEL)>(objc_msgSend)(text, sel_registerName("UTF8String"))
                 : nullptr;
        error = utf8 ? utf8 : "the Trash did not take it";
    }
    if (url) CFRelease(url);
    objc_autoreleasePoolPop(pool);
    return moved;
}

#else

namespace {

// A path as the specification writes it: escaped as in URLs (RFC 2396), its slashes kept.
std::string escaped(const std::string& bytes) {
    static constexpr char HEX[] = "0123456789ABCDEF";
    std::string out;
    for (const char c : bytes) {
        const auto u     = static_cast<unsigned char>(c);
        const bool plain = (u >= 'a' && u <= 'z') || (u >= 'A' && u <= 'Z') || (u >= '0' && u <= '9') ||
                           std::string_view("/-_.!~*'()").find(c) != std::string_view::npos;
        if (plain) {
            out += c;
        } else {
            out += '%';
            out += HEX[u >> 4];
            out += HEX[u & 15];
        }
    }
    return out;
}

bool makeFolder(const fs::path& dir, std::string& error) {
    if (::mkdir(dir.c_str(), 0700) == 0) return true;
    struct stat st{};
    if (errno == EEXIST && ::stat(dir.c_str(), &st) == 0 && S_ISDIR(st.st_mode)) return true;
    error = dir.string() + ": " + systemMessage(errno == EEXIST ? ENOTDIR : errno);
    return false;
}

// The device of `path`, or of its nearest parent that exists.
dev_t deviceOf(fs::path path) {
    struct stat st{};
    while (::stat(path.c_str(), &st) != 0) {
        if (!path.has_relative_path()) return 0;
        path = path.parent_path();
    }
    return st.st_dev;
}

fs::path homeTrash() {
    if (const char* data = std::getenv("XDG_DATA_HOME"); data && *data == '/') return fs::path(data) / "Trash";
    const char* home = std::getenv("HOME");
    return fs::path(home && *home ? home : "/") / ".local" / "share" / "Trash";
}

}  // namespace

bool moveToTrashIn(const fs::path& path, const fs::path& trash, const fs::path& top, std::string& error) {
    std::error_code ec;
    const auto target = plainAbsolute(path, ec);
    struct stat st{};
    if (ec || ::lstat(target.c_str(), &st) != 0) {
        error = target.string() + ": " + systemMessage(ec ? ec.value() : errno);
        return false;
    }
    if (top.empty()) fs::create_directories(trash.parent_path(), ec);  // ~/.local/share on a new account
    if (!makeFolder(trash, error) || !makeFolder(trash / "files", error) || !makeFolder(trash / "info", error))
        return false;

    const auto place = top.empty() ? target.string() : target.lexically_relative(top).string();
    char date[32];
    const std::time_t now = std::time(nullptr);
    std::tm local{};
    localtime_r(&now, &local);
    std::strftime(date, sizeof date, "%Y-%m-%dT%H:%M:%S", &local);
    const std::string info_text = std::string("[Trash Info]\nPath=") + escaped(place) + "\nDeletionDate=" + date + "\n";

    // A name of its own in the trash, claimed by its .trashinfo made first: "name", then "name.2", "name.3"...
    const std::string base = target.filename().string();
    for (int n = 1; n < 10000; ++n) {
        const auto name = n == 1 ? base : base + "." + std::to_string(n);
        const auto info = trash / "info" / (name + ".trashinfo");
        const int fd    = ::open(info.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
        if (fd < 0) {
            if (errno == EEXIST) continue;
            error = info.string() + ": " + systemMessage(errno);
            return false;
        }
        const auto file = trash / "files" / name;
        struct stat taken{};
        const bool free_name = ::lstat(file.c_str(), &taken) != 0;  // a file left there without its .trashinfo
        const bool written =
            free_name && ::write(fd, info_text.data(), info_text.size()) == static_cast<ssize_t>(info_text.size());
        const int write_error = errno;
        ::close(fd);
        if (!free_name) {
            ::unlink(info.c_str());
            continue;
        }
        if (!written) {
            ::unlink(info.c_str());
            error = info.string() + ": " + systemMessage(write_error);
            return false;
        }
        if (::rename(target.c_str(), file.c_str()) != 0) {
            const int rename_error = errno;
            ::unlink(info.c_str());
            error = systemMessage(rename_error);
            return false;
        }
        return true;
    }
    error = "no free name in " + trash.string();
    return false;
}

bool moveToTrash(const fs::path& path, std::string& error) {
    std::error_code ec;
    const auto target = plainAbsolute(path, ec);
    struct stat st{};
    if (ec || ::lstat(target.c_str(), &st) != 0) {
        error = target.string() + ": " + systemMessage(ec ? ec.value() : errno);
        return false;
    }
    const auto home = homeTrash();
    if (deviceOf(home) == st.st_dev) return moveToTrashIn(target, home, {}, error);

    // Another drive: the trash at its top, the last parent on the same device.
    fs::path top = target.parent_path();
    while (top.has_relative_path()) {
        struct stat up{};
        if (::stat(top.parent_path().c_str(), &up) != 0 || up.st_dev != st.st_dev) break;
        top = top.parent_path();
    }
    const auto uid = std::to_string(::getuid());
    // $top/.Trash/$uid when the administrator made $top/.Trash for all (sticky, not a link); else $top/.Trash-$uid.
    struct stat shared{};
    const auto common = top / ".Trash";
    if (::lstat(common.c_str(), &shared) == 0 && S_ISDIR(shared.st_mode) && (shared.st_mode & S_ISVTX) &&
        moveToTrashIn(target, common / uid, top, error))
        return true;
    return moveToTrashIn(target, top / (".Trash-" + uid), top, error);
}

#endif

}  // namespace fcg::trash
