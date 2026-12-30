#include <doctest/doctest.hpp>

#include <filesystem>
#include <fstream>
#include <sstream>

#include <core/config/config.hpp>
#include <engine/uci_engine.hpp>

#include "engine_checks.hpp"
#include "engines.hpp"
#include "run.hpp"

using namespace fcg;
namespace fs = std::filesystem;

TEST_CASE("rating list: compare versions, ignoring build targets, and flag defaults separately") {
    const auto hash = *parseUciOption("option name Hash type spin default 16 min 1 max 256");
    CHECK(ratingListAdvice("rook-v1.2-x86-64-avx2.exe", "Rook 1.2", {hash}).empty());
    CHECK(ratingListAdvice("lc0-v0.32.1-avx-512.exe", "Lc0 0.32.1", {hash}).empty());
    CHECK(ratingListAdvice("rook-2.0.exe", "Rook 2.1", {hash}).find("Version mismatch") != std::string::npos);
    const auto missing = ratingListAdvice("rook-avx512.exe", "Rook x64", {});
    CHECK(missing.find("file name") != std::string::npos);
    CHECK(missing.find("id name") != std::string::npos);
    CHECK(missing.find("No Hash") != std::string::npos);
    const auto advice = ratingListAdvice("rook-1", "Rook 1",
                                         {*parseUciOption("option name Hash type spin default 16 min 1 max 128"),
                                          *parseUciOption("option name Threads type spin default 4 min 1 max 8"),
                                          *parseUciOption("option name OwnBook type check default true"),
                                          *parseUciOption("option name Learning type check default true"),
                                          *parseUciOption("option name UCI_LimitStrength type check default true"),
                                          *parseUciOption("option name MultiPV type spin default 1"),
                                          *parseUciOption("option name NalimovCache type spin default 64 min 2 max 16"),
                                          *parseUciOption("option name Use Book type check default false")});
    for (const auto* key : {"256 MB", "Threads", "OwnBook", "Learning", "UCI_LimitStrength", "MultiPV", "NalimovCache"})
        CHECK(advice.find(key) != std::string::npos);
    CHECK(advice.find("Use Book") == std::string::npos);
}

TEST_CASE("rating list: DLLs in both PE formats, excluding system imports and files supplied beside the engine") {
    const auto dir = fs::temp_directory_path() / "engine-dlls";
    fs::create_directories(dir);
    const auto exe = dir / "engine.EXE";
    for (const bool wide : {false, true}) {
        std::string image(1024, 0);
        const auto put = [&](int pos, uint32_t n) {
            for (int i = 0; i < 4; ++i) image[pos + i] = static_cast<char>(n >> (8 * i));
        };
        put(0, 0x5a4d);
        put(0x3c, 64);
        put(64, 0x4550);
        put(70, 1);
        const int dirs = wide ? 112 : 96;
        put(84, dirs + 128);
        put(88, wide ? 0x20b : 0x10b);
        put(88 + dirs - 4, 16);
        put(88 + dirs + 8, 4096);
        put(88 + dirs + 12, 60);
        const int section = 88 + dirs + 128;
        put(section + 12, 4096);
        put(section + 16, 512);
        put(section + 20, 512);
        put(512 + 12, 4096 + 128);
        put(532 + 12, 4096 + 160);
        image.replace(640, 12, "KERNEL32.dll");
        const std::string dll = wide ? "helper64.dll" : "helper32.dll";
        image.replace(672, dll.size(), dll);
        std::ofstream(exe, std::ios::binary) << image;
        const auto advice = dllAdvice(exe);
        CHECK(advice.find(dll) != std::string::npos);
        CHECK(advice.find("kernel32") == std::string::npos);
        std::ofstream(dir / (wide ? "Helper64.DLL" : "Helper32.DLL")) << "supplied";
        CHECK(dllAdvice(exe).empty());
        put(532 + 12, 0xffffffffu);
        std::ofstream(exe, std::ios::binary) << image;
        CHECK(dllAdvice(exe).empty());
    }
    std::ofstream(exe, std::ios::binary) << "MZ";
    CHECK(dllAdvice(exe).empty());
}

TEST_CASE("rating list: every move of the 150-move history is legal and the game is still live") {
    std::istringstream input(LONG_HISTORY);
    chess::Board board;
    int plies = 0;
    for (std::string move; input >> move;) {
        chess::Movelist legal;
        chess::movegen::legalmoves(legal, board);
        const auto m = chess::uci::uciToMove(board, move);
        REQUIRE(std::find(legal.begin(), legal.end(), m) != legal.end());
        board.makeMove(m);
        REQUIRE(board.isGameOver().second == chess::GameResult::NONE);
        ++plies;
    }
    CHECK(plies == 300);
}

#ifndef _WIN32
TEST_CASE("rating list: a real UCI exchange flags a lingering child and rejects a move ignoring the long history") {
    if (!fastchess::config::TournamentConfig)
        fastchess::config::TournamentConfig = std::make_unique<fastchess::config::Tournament>();
    const auto file = fs::temp_directory_path() / "rook-1.1.sh";
    std::ofstream(file) << R"(#!/bin/sh
while read line; do
 case "$line" in
 uci) echo 'id name Rook 1.2'; echo 'id author Test'; echo 'option name Hash type spin default 16 min 1 max 512'; echo uciok;;
 isready) echo readyok;;
 'go movetime 300') sleep 4 </dev/null >/dev/null 2>&1 & echo 'bestmove e2e4';;
 go*) echo 'info depth 1 score cp 0 pv e2e4'; echo 'bestmove e2e4';;
 quit) exit 0;;
 esac
done
)";
    fs::permissions(file, fs::perms::owner_all);
    EngineEntry e;
    e.cmd             = file.string();
    const auto result = checkEngine(e);
    CHECK_FALSE(result.ok);
    CHECK(result.report.find("Version mismatch") != std::string::npos);
    CHECK(result.report.find("✗ Play a legal move after 150 full moves") != std::string::npos);
#    if defined(__linux__) || defined(__APPLE__)
    CHECK(result.report.find("Child still running") != std::string::npos);
#    endif
}
#endif

TEST_CASE("quick test: losses of either copy count in self-play but an opponent's errors are its own") {
    tour::Participant a;
    a.id                   = 7;
    a.engine.limit.tc.time = 10000;
    tour::GameResult game;
    game.white  = a.id;
    game.black  = 13;
    game.result = "1-0";
    std::vector<EngineTotals> totals(2);
    totals[0].time_ms = 1000;
    totals[1].time_ms = 5000;
    using T           = fastchess::MatchTermination;
    for (const auto reason : {T::DISCONNECT, T::STALL, T::TIMEOUT, T::ILLEGAL_MOVE}) {
        game.termination = reason;
        const auto self  = quickTestReport(a, {game}, totals, true);
        CHECK_FALSE(self.ok);
        CHECK(self.message.find("30 %") != std::string::npos);
        const auto other = quickTestReport(a, {game}, totals, false);
        CHECK(other.ok);
        CHECK(other.message.find("10 %") != std::string::npos);
    }
    game.result = "0-1";
    CHECK_FALSE(quickTestReport(a, {game}, totals, false).ok);
    game.voided           = true;
    tour::GameResult draw = game;
    draw.voided           = false;
    draw.result           = "1/2-1/2";
    draw.termination      = T::NORMAL;
    CHECK(quickTestReport(a, {game, draw}, totals, true).ok);
}

TEST_CASE("quick test: repeating periods and a shareable plain text report") {
    EngineEntry entry;
    entry.name    = "Rook";
    entry.cmd     = "/private/engines/rook";
    entry.id_name = "Rook 1.2";
    std::vector<EngineEntry> engines{entry, entry};
    engines[1].name  = "Rook (2)";
    const auto setup = quickTestSetup(entry, "", fs::temp_directory_path() / "periodic.epd", engines, true);
    CHECK(setup.engine_b == "Rook (3)");
    CHECK(setup.tc_moves == 40);
    CHECK(setup.tc_base_s == 20);
    CHECK(setup.tc_inc_s == 0);
    entry.check_ok     = 1;
    entry.check_report = "! No Hash option advertised\n";
    entry.test_ok      = 0;
    entry.test_message = "1 illegal move";
    const auto text    = engineReport(entry);
    CHECK(text.find("Rook 1.2") != std::string::npos);
    CHECK(text.find("No Hash") != std::string::npos);
    CHECK(text.find("FAIL 1 illegal move") != std::string::npos);
    CHECK(text.find("/private") == std::string::npos);
}
