#include <doctest/doctest.hpp>

#include <algorithm>
#include <array>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <mutex>
#include <string>
#include <vector>

#ifndef _WIN32
#    include <unistd.h>
#endif

#include <fmt/include/fmt/format.h>
#include <monocypher-ed25519.h>

#include "child_process.hpp"

#include "scripted_server.hpp"
#include "self_update.hpp"

#include "zip.hpp"

using namespace fcg;
using namespace fcg::update;

namespace fs = std::filesystem;

namespace {
class ScratchDir {
   public:
    explicit ScratchDir(std::string_view name = "scratch") {
        static std::atomic<unsigned> made{0};
        path_ = std::filesystem::temp_directory_path() / (std::string(name) + "-" + std::to_string(++made));
        std::error_code ec;
        std::filesystem::remove_all(path_, ec);
        std::filesystem::create_directories(path_);
    }
    ~ScratchDir() {
        std::error_code ec;
        std::filesystem::remove_all(path_, ec);
    }
    ScratchDir(const ScratchDir&)            = delete;
    ScratchDir& operator=(const ScratchDir&) = delete;

    [[nodiscard]] const std::filesystem::path& path() const& { return path_; }
    const std::filesystem::path& path() const&& = delete;
    operator const std::filesystem::path&() const& { return path_; }
    operator const std::filesystem::path&() const&& = delete;
    [[nodiscard]] std::filesystem::path operator/(const std::filesystem::path& name) const& { return path_ / name; }
    std::filesystem::path operator/(const std::filesystem::path& name) const&& = delete;
    [[nodiscard]] std::string string() const& { return path_.string(); }
    std::string string() const&& = delete;

   private:
    std::filesystem::path path_;
};

std::string read(const fs::path& file) {
    std::ifstream in(file, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), {}};
}

void write(const fs::path& file, const std::string& data) {
    fs::create_directories(file.parent_path());
    std::ofstream(file, std::ios::binary) << data;
}

std::string sha256(const std::string& data) {
    const ScratchDir dir("sha");
    write(dir / "x", data);
    return sha256File(dir / "x");
}

using Files = std::map<std::string, std::string>;

std::string listOf(const Files& files) {
    std::string out;
    for (const auto& [path, data] : files) out += sha256(data) + "  ./" + path + "\n";
    return out;
}

// The program's files of a version, with their list.
Files version(const std::string& v, Files others = {}) {
    others["fastchess-gui"]    = "program " + v;
    others["libsame.so"]       = "the same library";
    others["libnew.so"]        = "library " + v;
    others["licenses/MIT.txt"] = "MIT";
    others[FILE_LIST]          = listOf(others);
    return others;
}

void put(const fs::path& folder, const Files& files) {
    for (const auto& [path, data] : files) write(folder / path, data);
}

// The files of `folder`, but those of the updates.
Files filesOf(const fs::path& folder) {
    Files out;
    for (auto it = fs::recursive_directory_iterator(folder); it != fs::recursive_directory_iterator(); ++it) {
        if (it->path().filename() == WORK) {
            it.disable_recursion_pending();
            continue;
        }
        if (it->is_regular_file()) out[fs::relative(it->path(), folder).generic_string()] = read(it->path());
    }
    return out;
}

Files with(Files a, const Files& b) {
    for (const auto& [k, v] : b) a[k] = v;
    return a;
}

std::string tarFile(const std::string& path, const std::string& data) {
    std::string h(512, '\0');
    const auto field = [&](std::size_t at, const std::string& text) { h.replace(at, text.size(), text); };
    field(0, path);
    field(100, "0000644");
    field(124, fmt::format("{:011o}", data.size()));
    field(136, "00000000000");
    field(148, "        ");
    field(156, "0");
    field(257, "ustar");
    unsigned sum = 0;
    for (const char c : h) sum += static_cast<unsigned char>(c);
    field(148, fmt::format("{:06o}", sum));
    h[154] = '\0';
    return h + data + std::string((512 - data.size() % 512) % 512, '\0');
}

std::string archiveOf(const Files& files) {
    std::string tar;
    for (const auto& [path, data] : files) tar += tarFile("fastchess-gui/" + path, data);
    return gzipped(tar + std::string(1024, '\0'));
}

struct Signer {
    std::array<uint8_t, 64> secret{};
    std::array<uint8_t, 32> key{};
    explicit Signer(uint8_t seed_byte) {
        std::array<uint8_t, 32> seed{};
        seed.fill(seed_byte);
        crypto_ed25519_key_pair(secret.data(), key.data(), seed.data());
    }
    [[nodiscard]] std::string sign(const std::string& text) const {
        std::string out(64, '\0');
        crypto_ed25519_sign(reinterpret_cast<uint8_t*>(out.data()), secret.data(),
                            reinterpret_cast<const uint8_t*>(text.data()), text.size());
        return out;
    }
    [[nodiscard]] Keys keys() const {
        std::string hex;
        for (const auto b : key) hex += fmt::format("{:02x}", b);
        return {hex};
    }
};

// A release's files on a server of the test's: each whole, or from a Range; `cut` bytes at most of the archive the
// first time, then the connection closed.
class Releases {
   public:
    explicit Releases(Files files, std::size_t cut = 0)
        : files_(std::move(files)), cut_(cut), server_(0, [this](const std::string& head, net::TcpConnection& c) {
              const auto name = head.substr(5, head.find(' ', 5) - 5);
              const auto it   = files_.find(name);
              {
                  const std::lock_guard lock(mutex_);
                  asked_.push_back(name);
              }
              if (it == files_.end()) {
                  c.sendAll("HTTP/1.1 404 Not Found\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
                  return;
              }
              std::size_t from = 0;
              if (const auto at = head.find("Range: bytes="); at != std::string::npos)
                  from = std::strtoull(head.c_str() + at + 13, nullptr, 10);
              const auto body = it->second.substr(std::min(from, it->second.size()));
              c.sendAll(from ? fmt::format("HTTP/1.1 206 Partial Content\r\nContent-Range: bytes {}-{}/{}\r\n", from,
                                           it->second.size() - 1, it->second.size())
                             : std::string("HTTP/1.1 200 OK\r\n"));
              c.sendAll(fmt::format("ETag: \"one\"\r\nContent-Length: {}\r\nConnection: close\r\n\r\n", body.size()));
              std::size_t cut = 0;
              if (name == archiveName("2.0")) {
                  const std::lock_guard lock(mutex_);
                  cut = std::exchange(cut_, 0);
              }
              c.sendAll(cut ? body.substr(0, cut) : body);
          }) {}

    [[nodiscard]] Release release() const {
        Release r{"2.0", "", "", {}};
        for (const auto& [name, data] : files_)
            r.assets.push_back({name, fmt::format("http://127.0.0.1:{}/{}", server_.port(), name), data.size()});
        return r;
    }
    [[nodiscard]] std::vector<std::string> asked() {
        const std::lock_guard lock(mutex_);
        return asked_;
    }

   private:
    Files files_;
    std::size_t cut_;
    std::mutex mutex_;
    std::vector<std::string> asked_;
    test::ScriptedServer server_;
};

// The release's files: the archive, the list and its signature.
Files published(const Files& program, const Signer& signer) {
    const auto archive = archiveOf(program);
    const auto sums    = sha256(archive) + "  " + archiveName("2.0") + "\n";
    return {{archiveName("2.0"), archive}, {SUMS, sums}, {SIGNATURE, signer.sign(sums)}};
}

const Files USERS{{"portable", ""}, {"data/settings.json", "{}"}, {"engines/mine", "an engine"}, {"notes.txt", "mine"}};

}  // namespace

TEST_CASE("update: the list of the files, whose paths stay in the folder") {
    const std::string h(64, 'A');
    const auto list = parseFileList(h + "  ./fastchess-gui\n" + h + " *licenses/MIT.txt\r\n\n");
    REQUIRE(list.has_value());
    REQUIRE(list->size() == 2);
    CHECK((*list)[0] == ListedFile{std::string(64, 'a'), "fastchess-gui"});
    CHECK((*list)[1].path == "licenses/MIT.txt");
    for (const char* path :
         {"../x", "/x", "a/../../x", "C:x", "a\\b", "a//b", "a/", "", ".fastchess-gui-update/state.json"}) {
        CAPTURE(path);
        CHECK_FALSE(parseFileList(h + "  " + path).has_value());
    }
    CHECK_FALSE(parseFileList("").has_value());
    CHECK_FALSE(parseFileList("<html>").has_value());
    CHECK_FALSE(parseFileList(std::string(64, 'g') + "  x").has_value());
}

TEST_CASE("update: a signature by one of the keys") {
    const Signer ours(1), other(2);
    CHECK(signedBy("text", ours.sign("text"), ours.keys()));
    CHECK_FALSE(signedBy("texT", ours.sign("text"), ours.keys()));
    CHECK_FALSE(signedBy("text", other.sign("text"), ours.keys()));
    CHECK_FALSE(signedBy("text", "", ours.keys()));
    CHECK_FALSE(signedBy("text", ours.sign("text").substr(0, 63), ours.keys()));
    // A key's rotation: the program knows both.
    CHECK(signedBy("text", other.sign("text"), {ours.keys()[0], other.keys()[0]}));
    CHECK_FALSE(signedBy("text", ours.sign("text"), {"not a key"}));
    REQUIRE(publicKeys().size() == 1);
    CHECK(publicKeys()[0].size() == 64);
}

TEST_CASE("update: where the program can replace itself") {
    const ScratchDir dir("place");
    write(dir / "fastchess-gui", "built from its sources");
    CHECK(placeOf(dir / "fastchess-gui").refusal == Place::Refusal::NotARelease);
    CHECK(placeOf({}).refusal == Place::Refusal::NotARelease);
    put(dir, version("1.0"));
    const auto place = placeOf(dir / "fastchess-gui");
    CHECK(place.folder == dir.path());
    CHECK(place.program == "fastchess-gui");
    CHECK(place.ok() == !archiveName("1.0").empty());
    CHECK(filesOf(dir) == version("1.0"));  // nothing left by the check
    // Another program in the same folder.
    CHECK(placeOf(dir / "other").refusal == Place::Refusal::NotARelease);
#ifndef _WIN32
    if (geteuid() != 0) {
        fs::permissions(dir, fs::perms::owner_read | fs::perms::owner_exec);
        CHECK(placeOf(dir / "fastchess-gui").refusal == Place::Refusal::NotWritable);
        fs::permissions(dir, fs::perms::owner_all);
    }
#endif
}

TEST_CASE("update: a version downloaded, checked, installed, then the one before put back") {
    if (archiveName("2.0").empty()) return;  // no archive for this system
    const ScratchDir dir("update");
    const auto one = version("1.0", {{"libgone.so", "no longer in 2.0"}});
    const auto two = version("2.0", {{"libadded.so", "new in 2.0"}});
    put(dir, with(one, USERS));
    const auto place = placeOf(dir / "fastchess-gui");
    REQUIRE(place.ok());

    const Signer signer(1);
    Releases server(published(two, signer));
    DownloadProgress progress;
    const auto got = prepare(place, server.release(), &progress, nullptr, signer.keys());
    REQUIRE_MESSAGE(got.ok(), got.detail);
    CHECK(progress.size > 0);
    CHECK(progress.bytes == progress.size);
    CHECK(stateOf(place).ready == "2.0");
    CHECK(filesOf(dir) == with(one, USERS));  // nothing changed yet
    CHECK_FALSE(recover(place));

    const auto done = install(place, "1.0");
    REQUIRE_MESSAGE(done.ok, done.error);
    CHECK(filesOf(dir) == with(two, USERS));  // the user's files as they were, libgone.so gone
    auto s = stateOf(place);
    CHECK(s.ready.empty());
    CHECK(s.previous == "1.0");
    CHECK(s.installed == "2.0");
    acknowledge(place);
    CHECK(stateOf(place).installed.empty());
    CHECK(stateOf(place).previous == "1.0");
#ifndef _WIN32
    CHECK((fs::status(dir / "fastchess-gui").permissions() & fs::perms::owner_exec) != fs::perms::none);
#endif

    const auto back = goBack(place, "2.0");
    REQUIRE_MESSAGE(back.ok, back.error);
    CHECK(filesOf(dir) == with(one, USERS));
    s = stateOf(place);
    CHECK(s.previous == "2.0");
    CHECK(s.installed == "1.0");
    CHECK_FALSE(install(place, "1.0").ok);  // nothing is ready
}

TEST_CASE("update: a download cut short goes on from there") {
    if (archiveName("2.0").empty()) return;
    const ScratchDir dir("cut-download");
    put(dir, version("1.0"));
    const auto place = placeOf(dir / "fastchess-gui");
    const Signer signer(1);
    Releases server(published(version("2.0"), signer), 100);
    const auto first = prepare(place, server.release(), nullptr, nullptr, signer.keys());
    CHECK(first.fault == Prepared::Fault::Network);
    CHECK(first.net.kind == NetFailure::Kind::Offline);
    CHECK(stateOf(place).ready.empty());
    CHECK(fs::file_size(place.work() / "download" / (archiveName("2.0") + ".part")) == 100);
    const auto second = prepare(place, server.release(), nullptr, nullptr, signer.keys());
    REQUIRE_MESSAGE(second.ok(), second.detail);
    CHECK(stateOf(place).ready == "2.0");
    // Given up: everything goes, the folder of the updates too.
    discard(place);
    CHECK_FALSE(fs::exists(place.work()));
}

TEST_CASE("update: what is not fastchess-gui's is not taken") {
    if (archiveName("2.0").empty()) return;
    using Fault = Prepared::Fault;
    const Signer signer(1), other(2);
    const auto two   = version("2.0");
    const auto good  = published(two, signer);
    const auto name  = archiveName("2.0");
    const auto tried = [&](const Files& files, std::vector<std::string>* asked = nullptr) {
        const ScratchDir dir("refused");
        put(dir, version("1.0"));
        const auto place = placeOf(dir / "fastchess-gui");
        Releases server(files);
        const auto got = prepare(place, server.release(), nullptr, nullptr, signer.keys());
        CHECK(stateOf(place).ready.empty() == !got.ok());
        CHECK(filesOf(dir) == version("1.0"));
        if (!got.ok()) CHECK_FALSE(install(place, "1.0").ok);
        if (asked) *asked = server.asked();
        return got.fault;
    };
    CHECK(tried(good) == Fault::None);

    // Signed by another key: nothing big was even asked for.
    auto files = published(two, other);
    std::vector<std::string> asked;
    CHECK(tried(files, &asked) == Fault::Signature);
    CHECK(std::find(asked.begin(), asked.end(), name) == asked.end());
    // The list changed after it was signed.
    files = good;
    files[SUMS] += sha256("more") + "  more.txt\n";
    CHECK(tried(files) == Fault::Signature);
    // Another archive under the same name.
    files       = good;
    files[name] = archiveOf(version("2.0", {{"extra", "?"}}));
    CHECK(tried(files) == Fault::Damaged);
    // The signed list of another version.
    files            = good;
    files[SUMS]      = sha256("x") + "  fastchess-gui-v1.5-other.zip\n";
    files[SIGNATURE] = signer.sign(files[SUMS]);
    CHECK(tried(files) == Fault::NoFile);
    // No signature, no archive.
    files = good;
    files.erase(SIGNATURE);
    CHECK(tried(files) == Fault::NoFile);
    files = good;
    files.erase(name);
    CHECK(tried(files) == Fault::NoFile);

    // Signed, but not what an archive of ours is: a path out of the folder, a file not as listed, no list.
    const auto signedArchive = [&](const Files& program) { return tried(published(program, signer)); };
    CHECK(signedArchive(with(two, {{"../out", "x"}})) == Fault::Damaged);
    CHECK(signedArchive(with(two, {{"libnew.so", "changed"}})) == Fault::Damaged);
    auto unlisted = two;
    unlisted.erase(FILE_LIST);
    CHECK(signedArchive(unlisted) == Fault::Damaged);
}

TEST_CASE("update: an install cut at any step ends at the next start, the user's files untouched") {
    if (archiveName("2.0").empty()) return;
    const auto one = version("1.0", {{"libgone.so", "no longer in 2.0"}, {"libother.so", "1"}});
    const auto two = version("2.0", {{"libadded.so", "new in 2.0"}, {"libother.so", "2"}});
    const Signer signer(1);
    Releases server(published(two, signer));
    int cuts = 0;
    for (int steps = 0; steps < 100; ++steps) {
        CAPTURE(steps);
        const ScratchDir dir("cut");
        put(dir, with(one, USERS));
        const auto place = placeOf(dir / "fastchess-gui");
        REQUIRE(prepare(place, server.release(), nullptr, nullptr, signer.keys()).ok());
        cutAfter(steps);
        bool cut = false, ok = false;
        try {
            ok = install(place, "1.0").ok;
        } catch (const Cut&) {
            cut = true;
        }
        cutAfter(-1);
        CHECK(ok != cut);
        if (cut) {
            ++cuts;
#ifndef _WIN32
            CHECK(fs::exists(dir / "fastchess-gui"));  // at no moment without a program to start
#endif
            CHECK(stateOf(place).installing);
            CHECK(recover(place));
        }
        CHECK(filesOf(dir) == with(two, USERS));
        CHECK(stateOf(place).installed == "2.0");
        CHECK_FALSE(stateOf(place).installing);
        CHECK_FALSE(recover(place));
        // The version before is whole all the same.
        CHECK(goBack(place, "2.0").ok);
        CHECK(filesOf(dir) == with(one, USERS));
        if (!cut) break;
    }
    CHECK(cuts >= 5);
}

TEST_CASE("update: an install that cannot end is undone") {
    if (archiveName("2.0").empty()) return;
    const ScratchDir dir("undone");
    const auto one = version("1.0", {{"libzzz.so", "1"}});
    put(dir, with(one, USERS));
    const auto place = placeOf(dir / "fastchess-gui");
    const Signer signer(1);
    Releases server(published(version("2.0", {{"libzzz.so", "2"}, {"libadded.so", "new"}}), signer));
    REQUIRE(prepare(place, server.release(), nullptr, nullptr, signer.keys()).ok());
    // A file of the new version gone since it was unpacked, after others are exchanged.
    fs::remove(place.work() / "new" / "libzzz.so");
    fs::remove(dir / "libzzz.so");
    const auto done = install(place, "1.0");
    CHECK_FALSE(done.ok);
    CHECK_FALSE(done.error.empty());
    auto left = with(one, USERS);
    left.erase("libzzz.so");
    CHECK(filesOf(dir) == left);
    const auto s = stateOf(place);
    CHECK(s.ready.empty());
    CHECK(s.error == done.error);
    CHECK_FALSE(s.installing);
}

TEST_CASE("update: the program replaced while it runs, once no other process of it does") {
    if (archiveName("2.0").empty()) return;
    const ScratchDir dir("running");
    const auto mover = fs::path(runningProgram().parent_path() / FCG_RANDOM_MOVER);
    REQUIRE(fs::exists(mover));
    const auto name = "fastchess-gui" + mover.extension().string();
    Files one{{name, read(mover)}}, two{{name, read(mover) + "2"}};
    one[FILE_LIST] = listOf(one);
    two[FILE_LIST] = listOf(two);
    put(dir, one);
#ifndef _WIN32
    fs::permissions(dir / name, fs::perms::owner_all);
#endif
    const auto place = placeOf(dir / name);
    REQUIRE(place.ok());
    const Signer signer(1);
    Releases server(published(two, signer));
    REQUIRE(prepare(place, server.release(), nullptr, nullptr, signer.keys()).ok());

    ChildProcess child;
    std::string error;
    REQUIRE_MESSAGE(child.start((dir / name).string(), {}, error), error);
    const auto answers = [&] {
        CHECK(child.write("isready\n"));
        std::string said;
        char buffer[256];
        while (said.find("readyok") == std::string::npos) {
            const auto n = child.read(buffer, sizeof buffer);
            if (n <= 0) break;
            said.append(buffer, static_cast<std::size_t>(n));
        }
        return said.find("readyok") != std::string::npos;
    };
    CHECK(answers());
    const auto done = install(place, "1.0");
    CHECK_MESSAGE(done.ok, done.error);
    CHECK(read(dir / name) == two[name]);
    CHECK(answers());  // the one that runs goes on
    child.write("quit\n");
    CHECK(child.wait() == 0);
    ChildProcess after;
    REQUIRE_MESSAGE(after.start((dir / name).string(), {}, error), error);  // the new one starts
    after.write("quit\n");
    CHECK(after.wait() == 0);

    InUse ours(dir / name);
    CHECK(ours.alone());
    {
        InUse other(dir / name);
        CHECK_FALSE(ours.alone());
        CHECK_FALSE(other.alone());
    }
    CHECK(ours.alone());
    CHECK(ours.alone());
}

#ifdef __APPLE__
TEST_CASE("update: macOS's application exchanged whole, at any step") {
    const Signer signer(1);
    const ScratchDir made("app");
    const auto app = [&](const fs::path& in, const std::string& v) {
        const auto contents = in / "fastchess-gui.app" / "Contents";
        write(contents / "MacOS" / "fastchess-gui", "#!/bin/sh\necho " + v + "\n");
        fs::permissions(contents / "MacOS" / "fastchess-gui", fs::perms::owner_all);
        write(contents / "Info.plist",
              "<?xml version=\"1.0\" encoding=\"UTF-8\"?><plist version=\"1.0\"><dict><key>CFBundleExecutable</key>"
              "<string>fastchess-gui</string><key>CFBundleIdentifier</key><string>test.fastchess-gui</string></dict></"
              "plist>");
        write(contents / "Resources" / FILE_LIST, sha256(v) + "  fastchess-gui\n");
        const auto sign = "codesign --force --deep --sign - '" + (in / "fastchess-gui.app").string() + "'";
        REQUIRE(std::system(sign.c_str()) == 0);
    };
    app(made / "two", "2.0");
    write(made / "two" / "README.md", "beside it");
    const auto zip = "ditto -c -k --keepParent '" + (made / "two").string() + "' '" + (made / "two.zip").string() + "'";
    REQUIRE(std::system(zip.c_str()) == 0);
    const auto archive = read(made / "two.zip");
    const auto sums    = sha256(archive) + "  " + archiveName("2.0") + "\n";
    Releases server(Files{{archiveName("2.0"), archive}, {SUMS, sums}, {SIGNATURE, signer.sign(sums)}});
    int cuts = 0;
    for (int steps = 0; steps < 20; ++steps) {
        CAPTURE(steps);
        const ScratchDir dir("bundle");
        app(dir, "1.0");
        write(dir / "mine.txt", "the user's");
        const auto program = dir / "fastchess-gui.app" / "Contents" / "MacOS" / "fastchess-gui";
        const auto place   = placeOf(program);
        REQUIRE(place.ok());
        CHECK(place.program == "fastchess-gui.app");
        const auto got = prepare(place, server.release(), nullptr, nullptr, signer.keys());
        REQUIRE_MESSAGE(got.ok(), got.detail);
        cutAfter(steps);
        bool cut = false, ok = false;
        try {
            ok = install(place, "1.0").ok;
        } catch (const Cut&) {
            cut = true;
        }
        cutAfter(-1);
        CHECK(ok != cut);
        if (cut) {
            ++cuts;
            CHECK(fs::exists(program));
            CHECK(recover(place));
        }
        CHECK(read(program).find("2.0") != std::string::npos);
        CHECK(read(dir / "mine.txt") == "the user's");
        // Its seal whole, and no quarantine: Gatekeeper asks nothing.
        CHECK(std::system(
                  ("codesign --verify --deep --strict '" + (dir / "fastchess-gui.app").string() + "'").c_str()) == 0);
        CHECK(std::system(("xattr -p com.apple.quarantine '" + (dir / "fastchess-gui.app").string() + "' 2>/dev/null")
                              .c_str()) != 0);
        CHECK(goBack(place, "2.0").ok);
        CHECK(read(program).find("1.0") != std::string::npos);
        if (!cut) break;
    }
    CHECK(cuts >= 2);
}
#endif

TEST_CASE("update: an introduced file cannot take over a user's file in portable mode") {
    if (archiveName("2.0").empty()) return;
    const ScratchDir dir("collision");
    const auto original = with(version("1.0"), USERS);
    put(dir, original);
    const auto place = placeOf(dir / "fastchess-gui");
    const Signer signer(1);
    Releases server(published(version("2.0", {{"notes.txt", "release notes"}}), signer));
    REQUIRE(prepare(place, server.release(), nullptr, nullptr, signer.keys()).ok());
    CHECK_FALSE(install(place, "1.0").ok);
    CHECK(filesOf(dir) == original);
}

TEST_CASE("update: a staged program damaged after verification is never installed") {
    if (archiveName("2.0").empty()) return;
    const ScratchDir dir("staged");
    const auto original = with(version("1.0"), USERS);
    put(dir, original);
    const auto place = placeOf(dir / "fastchess-gui");
    const Signer signer(1);
    Releases server(published(version("2.0"), signer));
    REQUIRE(prepare(place, server.release(), nullptr, nullptr, signer.keys()).ok());
    write(place.work() / "new" / "fastchess-gui", "damaged");
    CHECK_FALSE(install(place, "1.0").ok);
    CHECK(filesOf(dir) == original);
}

TEST_CASE("update: Windows ZIP entries stored and deflated, signed and installed") {
    if (archiveName("2.0").empty()) return;
    const ScratchDir dir("zip");
    put(dir, version("1.0"));
    const auto place = placeOf(dir / "fastchess-gui");
    const auto two   = version("2.0", {{"licenses/long.txt", std::string(8192, 'x')}});
    // The updater walks only local headers in a signed archive. Concatenate a local record for each file.
    std::string archive, directory;
    for (const auto& [name, data] : two) {
        const auto zip    = zipArchive("fastchess-gui-v2.0-windows-x86_64/" + name, data, 0, 0);
        const auto offset = zip.rfind("PK\x01\x02");
        REQUIRE(offset != std::string::npos);
        archive += zip.substr(0, offset);
        directory += zip.substr(offset);
    }
    archive += directory;
    const Signer signer(1);
    const auto sums = sha256(archive) + "  " + archiveName("2.0") + "\n";
    Releases server(Files{{archiveName("2.0"), archive}, {SUMS, sums}, {SIGNATURE, signer.sign(sums)}});
    const auto got = prepare(place, server.release(), nullptr, nullptr, signer.keys());
    REQUIRE_MESSAGE(got.ok(), got.detail);
    REQUIRE(install(place, "1.0").ok);
    CHECK(filesOf(dir) == two);
}
