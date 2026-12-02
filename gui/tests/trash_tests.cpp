#include <doctest/doctest.hpp>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

#include "trash.hpp"

namespace fs = std::filesystem;

#if !defined(_WIN32) && !defined(__APPLE__)

namespace {

// A folder of the test case's own, whatever runs beside it, removed at the end.
struct OwnFolder {
    explicit OwnFolder(const std::string& name)
        : path(fs::temp_directory_path() /
               ("fcg-" + name + "-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()))) {
        fs::create_directories(path);
    }
    ~OwnFolder() {
        std::error_code ec;
        fs::remove_all(path, ec);
    }
    OwnFolder(const OwnFolder&)            = delete;
    OwnFolder& operator=(const OwnFolder&) = delete;
    fs::path path;
};

std::string readText(const fs::path& file) {
    std::ifstream in(file);
    std::stringstream text;
    text << in.rdbuf();
    return text.str();
}

// A tournament's folder, with a game in it.
fs::path tournamentFolder(const fs::path& parent, const std::string& name) {
    const auto dir = parent / name;
    fs::create_directories(dir);
    std::ofstream(dir / "games.pgn") << "1. e4 e5 *\n";
    return dir;
}

}  // namespace

TEST_CASE("trash: a folder moved in with its original place, a second of the same name numbered, none lost") {
    const OwnFolder own("trash");
    const auto bin   = own.path / "data" / "Trash";  // ~/.local/share/Trash, made when missing
    const auto first = tournamentFolder(own.path / "runs", "Gaia 100% vs Ice");

    std::string error;
    REQUIRE_MESSAGE(fcg::trash::moveToTrashIn(first, bin, {}, error), error);
    CHECK_FALSE(fs::exists(first));
    CHECK(readText(bin / "files" / "Gaia 100% vs Ice" / "games.pgn") == "1. e4 e5 *\n");
    const auto info = readText(bin / "info" / "Gaia 100% vs Ice.trashinfo");
    // The place escaped as in URLs, its slashes kept; the date in local time, to the second.
    const auto place = (own.path / "runs").string() + "/Gaia%20100%25%20vs%20Ice";
    CHECK(info.starts_with("[Trash Info]\nPath=" + place + "\nDeletionDate="));
    const auto date = info.substr(info.find("DeletionDate=") + 13);
    CHECK(date.size() == 20);  // 2026-12-02T19:45:03 and the line's end
    CHECK(date[10] == 'T');

    // The same name again: the next free one, the first left as it was.
    const auto second = tournamentFolder(own.path / "runs", "Gaia 100% vs Ice");
    REQUIRE_MESSAGE(fcg::trash::moveToTrashIn(second, bin, {}, error), error);
    CHECK(fs::exists(bin / "files" / "Gaia 100% vs Ice.2" / "games.pgn"));
    CHECK(fs::exists(bin / "info" / "Gaia 100% vs Ice.2.trashinfo"));
    CHECK(fs::exists(bin / "files" / "Gaia 100% vs Ice" / "games.pgn"));

    // A name taken by a file left without its .trashinfo is not reused.
    fs::create_directories(bin / "files" / "Stray.2");
    std::ofstream(bin / "info" / "Stray.trashinfo") << "[Trash Info]\n";
    REQUIRE_MESSAGE(fcg::trash::moveToTrashIn(tournamentFolder(own.path / "runs", "Stray"), bin, {}, error), error);
    CHECK(fs::exists(bin / "files" / "Stray.3" / "games.pgn"));
    CHECK_FALSE(fs::exists(bin / "info" / "Stray.2.trashinfo"));
}

TEST_CASE("trash: at the top of a drive, the place relative to it; what is not there stays a refusal") {
    const OwnFolder own("trash-top");
    const auto bin = own.path / ".Trash-1000";
    const auto dir = tournamentFolder(own.path / "runs", "Knockout");

    std::string error;
    REQUIRE_MESSAGE(fcg::trash::moveToTrashIn(dir, bin, own.path, error), error);
    CHECK(readText(bin / "info" / "Knockout.trashinfo").starts_with("[Trash Info]\nPath=runs/Knockout\n"));
    CHECK((fs::status(bin).permissions() & fs::perms::all) == fs::perms::owner_all);

    // Gone already: refused, with the reason, and nothing written in the trash.
    error.clear();
    CHECK_FALSE(fcg::trash::moveToTrashIn(dir, bin, own.path, error));
    CHECK_FALSE(error.empty());
    CHECK(std::distance(fs::directory_iterator(bin / "info"), fs::directory_iterator()) == 1);
}

#endif
