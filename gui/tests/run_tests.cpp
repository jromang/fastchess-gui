// Plays real tournaments through RunController with fastchess' random mover engine.

#include <doctest/doctest.hpp>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <future>
#include <map>
#include <set>
#include <thread>

#include <core/config/config.hpp>
#include <core/globals/globals.hpp>
#include <engine/uci_engine.hpp>

#include "../../tournament/tests/own_temp.hpp"
#include "../../tournament/tests/self_path.hpp"
#include "app.hpp"
#include "engines.hpp"
#include "free_ports.hpp"
#include "headless.hpp"
#include "keep_awake.hpp"
#include "net.hpp"
#include "proc_tree.hpp"
#include "run.hpp"
#include "storage.hpp"
#include "suite_run.hpp"

#ifdef _WIN32
#    include <windows.h>
// After windows.h, which it needs.
#    include <tlhelp32.h>
#else
#    include <unistd.h>
#endif

using namespace fcg;
namespace fs = std::filesystem;
using namespace std::chrono_literals;

namespace {

// The test binary.
fs::path self() { return fcg::test::selfPath(); }

// The mock engine is built next to the test binary.
std::string randomMover() { return (self().parent_path() / FCG_RANDOM_MOVER).string(); }

// Sets (or, with nullptr, removes) a variable of the environment, which the mock engine reads.
void setEnv(const char* name, const char* value) {
#ifdef _WIN32
    _putenv_s(name, value ? value : "");
#else
    if (value)
        setenv(name, value, 1);
    else
        unsetenv(name);
#endif
}

// A variable of the mock engines for the time of a test, unset however the test ends: a REQUIRE that fails must not
// leave the next tests' engines slow (on Windows a 2 ms wait lasts a timer tick, about 16 ms).
struct ScopedEnv {
    ScopedEnv(const char* name, const char* value) : name_(name) { setEnv(name, value); }
    ~ScopedEnv() { setEnv(name_, nullptr); }
    ScopedEnv(const ScopedEnv&)            = delete;
    ScopedEnv& operator=(const ScopedEnv&) = delete;

   private:
    const char* name_;
};

struct Harness {
    RunController run;
    std::vector<GameRecord> games;
    std::vector<fastchess::Stats> stats;

    void pump() {
        run.update();
        if (auto* obs = run.observer()) obs->drain(games, stats);
    }

    // Pumps until `done` holds or the timeout expires.
    template <typename F>
    bool waitFor(F done, std::chrono::milliseconds timeout = 20s) {
        const auto end = std::chrono::steady_clock::now() + timeout;
        while (std::chrono::steady_clock::now() < end) {
            pump();
            if (done()) return true;
            std::this_thread::sleep_for(10ms);
        }
        return false;
    }

    // Pumps until the run is finished, however long that takes, as long as games keep ending: fails once none ended
    // for `quiet`. A machine busy with other tests plays slowly, but plays; a fixed time to the end would be too short
    // there one day.
    bool waitFinished(std::chrono::milliseconds quiet = 90s) {
        auto last_game   = std::chrono::steady_clock::now();
        std::size_t seen = games.size();
        while (std::chrono::steady_clock::now() - last_game < quiet) {
            pump();
            if (run.state() == RunController::State::Finished) return true;
            if (games.size() != seen) {
                seen      = games.size();
                last_game = std::chrono::steady_clock::now();
            }
            std::this_thread::sleep_for(10ms);
        }
        return false;
    }
};

MatchSetup randomSetup(int games) {
    MatchSetup setup;
    setup.engine_a         = "random-a";
    setup.engine_b         = "random-b";
    setup.mode             = MatchMode::Fixed;
    setup.fixed_games      = games;
    setup.limit            = LimitKind::Nodes;
    setup.nodes            = 1;
    setup.concurrency_auto = false;
    setup.concurrency      = 2;
    setup.affinity         = false;
    setup.notify           = false;
    return setup;
}

std::vector<EngineEntry> randomEngines() {
    std::vector<EngineEntry> engines(2);
    engines[0].name = "random-a";
    engines[0].cmd  = randomMover();
    engines[1].name = "random-b";
    engines[1].cmd  = randomMover();
    return engines;
}

}  // namespace

TEST_CASE("pause lets running games finish and starts no new one; stop when idle ends the run") {
    if (!fs::is_regular_file(randomMover())) {
        MESSAGE("random mover not available on this platform, skipped");
        return;
    }

    const auto root = fs::temp_directory_path() / "fcg-run-tests";
    fcg::test::removeAll(root);

    Harness h;
    REQUIRE(h.run.start(randomSetup(400), randomEngines(), topologyFromCores({{0, 0}, {0, 1}, {0, 2}, {0, 3}}), root)
                .empty());
    CHECK(h.run.running());

    REQUIRE(h.waitFor([&] { return h.games.size() >= 4; }));

    h.run.setPaused(true);
    CHECK(h.run.paused());

    // The games that were running finish...
    REQUIRE(h.waitFor([&] { return h.run.runningGames() == 0; }));
    const auto at_pause = h.games.size();

    // ...and nothing starts while paused.
    std::this_thread::sleep_for(700ms);
    h.pump();
    CHECK(h.games.size() == at_pause);
    CHECK(h.run.runningGames() == 0);
    CHECK(h.run.running());

    h.run.setPaused(false);
    REQUIRE(h.waitFor([&] { return h.games.size() >= at_pause + 4; }));

    h.run.stopWhenIdle();
    REQUIRE(h.waitFinished());
    CHECK(h.run.takeFinishedEvent());
    CHECK(h.run.stoppedByUser());
    CHECK(h.run.error().empty());

    // Nothing was lost when stopping: every game is recorded, and scored but for those whose pair is left half played,
    // which the statistics count once the tournament's resume plays their second game.
    REQUIRE_FALSE(h.stats.empty());
    REQUIRE(h.run.tournament());
    const auto results = h.run.tournament()->results();
    CHECK(results.size() == h.games.size());
    std::map<uint64_t, int> pairs;
    for (const auto& r : results) ++pairs[r.encounter];
    const auto halves = std::count_if(pairs.begin(), pairs.end(), [](const auto& pair) { return pair.second == 1; });
    CHECK(static_cast<std::size_t>(h.stats.back().sum() + halves) == h.games.size());
    CHECK(h.games.size() < 400);

    // Both PGN files hold every game.
    auto* obs = h.run.observer();
    REQUIRE(obs);
    const auto& last = h.games.back();
    CHECK(tour::readSpan(obs->fastchessPgn(), last.fastchess_span).has_value());
    CHECK(tour::readSpan(obs->chessbasePgn(), last.chessbase_span).has_value());

    // A second run in the same process works (fastchess keeps its state in globals).
    Harness second;
    REQUIRE(second.run.start(randomSetup(6), randomEngines(), topologyFromCores({{0, 0}, {0, 1}}), root).empty());
    REQUIRE(second.waitFinished());
    CHECK_FALSE(second.run.stoppedByUser());
    CHECK(second.games.size() == 6);
    CHECK(second.stats.back().sum() == 6);
}

TEST_CASE("an engine whose file name has a space is the one started, not the program named like its first word") {
    if (!fs::is_regular_file(randomMover())) {
        MESSAGE("random mover not available on this platform, skipped");
        return;
    }

    if (!fastchess::config::TournamentConfig)
        fastchess::config::TournamentConfig = std::make_unique<fastchess::config::Tournament>();

    // The engine may still be exiting when the directory is removed, so removal errors are ignored.
    std::error_code ec;
    const auto dir = fs::temp_directory_path() / "fcg-probe-tests";
    fs::remove_all(dir, ec);
    fs::create_directories(dir);

    // Started unquoted, "mover 4.4.exe" would run the decoy "mover.exe" with the argument "4.4.exe".
    const auto ext = fs::path(randomMover()).extension().string();
    fs::copy_file(randomMover(), dir / ("mover 4.4" + ext));
    std::ofstream(dir / ("mover" + ext)) << "not a program";

    EngineEntry entry;
    entry.cmd = (dir / ("mover 4.4" + ext)).string();

    const auto result = probeEngine(entry);
    CHECK_MESSAGE(result.ok, result.error);
    CHECK_FALSE(result.options.empty());

    fs::remove_all(dir, ec);
}

TEST_CASE("the engine check runs fastchess' UCI compliance steps, and stops at the first that fails") {
    if (!fs::is_regular_file(randomMover())) {
        MESSAGE("random mover not available on this platform, skipped");
        return;
    }
    if (!fastchess::config::TournamentConfig)
        fastchess::config::TournamentConfig = std::make_unique<fastchess::config::Tournament>();

    EngineEntry entry;
    entry.cmd         = randomMover();
    const auto passed = checkEngine(entry);
    CHECK_MESSAGE(passed.ok, passed.message);
    CHECK(passed.report.rfind("✓ Start the engine\n", 0) == 0);
    CHECK(passed.report.find("✗") == std::string::npos);
    CHECK(passed.message.find("UCI: ") != std::string::npos);

#ifndef _WIN32
    // An engine that plays, but gives no "id author": the fourth step fails, with what it wrote.
    const auto dir = fs::temp_directory_path() / "fcg-check-tests";
    fcg::test::removeAll(dir);
    fs::create_directories(dir);
    const auto script = dir / "no-author.sh";
    std::ofstream(script) << "#!/bin/sh\n"
                             "while read line; do case \"$line\" in\n"
                             "uci) echo 'id name No author'; echo uciok;;\n"
                             "isready) echo readyok;;\n"
                             "go*) echo 'info depth 1 score cp 0 pv e2e4'; echo 'bestmove e2e4';;\n"
                             "quit) exit 0;;\n"
                             "esac; done\n";
    fs::permissions(script, fs::perms::owner_all);
    entry.cmd         = script.string();
    const auto failed = checkEngine(entry);
    CHECK_FALSE(failed.ok);
    CHECK(failed.message.find("4") != std::string::npos);
    CHECK(failed.report.find("✓ Check id name\n✗ Check id author\n") != std::string::npos);
    CHECK(failed.report.find("id name No author") != std::string::npos);
    fcg::test::removeAll(dir);
#endif
}

#ifndef _WIN32
TEST_CASE("an engine that describes an option badly is read and checked, the option kept and settable") {
    // What Amyan 1.72 and Cerebro 3.03d announce (#45): a spin option without bounds, one whose default is outside
    // its range, a combo whose default is not one of its values. fastchess refused the whole engine for the first
    // two, so no option was shown and no game could start.
    if (!fastchess::config::TournamentConfig)
        fastchess::config::TournamentConfig = std::make_unique<fastchess::config::Tournament>();
    const auto dir = fs::temp_directory_path() / "fcg-bad-options";
    fcg::test::removeAll(dir);
    fs::create_directories(dir);
    std::ofstream(dir / "uci.txt") << "id name Cerebro 3.03d\n"
                                      "id author Antonio Senatore\n"
                                      "option name Hash type spin default 256 min 1 max 512\n"
                                      "option name Pawn Hash type spin default 8 min 1 max 512\n"
                                      "option name NalimovCache type spin default 64 min 2 max 16\n"
                                      "option name NalimovPath type string default F:\\Sakk\\TB\n"
                                      "option name MultiPV type spin min 1 max 255 default 1\n"
                                      "option name Noise type spin default 4 min 2 max 6\n"
                                      "option name Book Mode type combo default Tournamen var Tournament var Normal\n"
                                      "option name Ponder type check default false\n"
                                      "option name Clear Hash type button\n"
                                      "option name Amyan MultiPV type spin default 1\n"
                                      "uciok\n";
    // Cerebro's banner, its board and its prompt, without a newline, before it reads anything.
    std::ofstream(dir / "banner.txt") << "by Antonio Senatore, Argentina\n"
                                         "Version 3.03d (Jun-08-08)\n\n"
                                         "Found Cerebro.cfg!\n"
                                         "Hash table memory = 256 Mb\n\n"
                                         "                             8  r n b q k b n r\n"
                                         "                             1  R N B Q K B N R\n\n"
                                         "white(1): ";
    const auto script = dir / "bad-options.sh";
    std::ofstream(script) << "#!/bin/sh\n"
                             "cat \"$(dirname \"$0\")/banner.txt\"\n"
                             "while read line; do case \"$line\" in\n"
                             "uci) echo; cat \"$(dirname \"$0\")/uci.txt\";;\n"
                             "isready) echo readyok;;\n"
                             "'go movetime 200') echo 'bestmove e8g7';;\n"
                             "go*) echo 'info depth 1 score cp 0 pv e2e4'; echo 'bestmove e2e4';;\n"
                             "quit) exit 0;;\n"
                             "esac; done\n";
    fs::permissions(script, fs::perms::owner_all);

    EngineEntry entry;
    entry.name       = "Cerebro 3.03d";
    entry.cmd        = script.string();
    entry.protocol   = "uci";
    const auto probe = probeEngine(entry);
    REQUIRE_MESSAGE(probe.ok, probe.error);
    std::set<std::string> names;
    for (const auto& o : probe.options) names.insert(o.name);
    CHECK(names == std::set<std::string>{"Hash", "Pawn Hash", "NalimovCache", "NalimovPath", "MultiPV", "Noise",
                                         "Book Mode", "Ponder", "Clear Hash", "Amyan MultiPV"});

    entry.options      = {{"NalimovCache", "16"}, {"Amyan MultiPV", "2"}, {"MultiPV", "3"}};
    const auto checked = checkEngine(entry);
    CHECK_MESSAGE(checked.ok, checked.message);
    fcg::test::removeAll(dir);
}
#endif

#ifndef _WIN32
TEST_CASE("the check takes a move from the engine's own book, without a search line, as compliant") {
    // Amyan 1.72 answers the start position from its book: "info string  e2e4 70%,d2d4 30%", then bestmove (#45).
    if (!fastchess::config::TournamentConfig)
        fastchess::config::TournamentConfig = std::make_unique<fastchess::config::Tournament>();
    const auto dir = fs::temp_directory_path() / "fcg-book-move";
    fcg::test::removeAll(dir);
    fs::create_directories(dir);
    const auto script = dir / "book-move.sh";
    std::ofstream(script) << "#!/bin/sh\n"
                             "start=0\n"
                             "while read line; do case \"$line\" in\n"
                             "uci) echo 'id name Book mover'; echo 'id author Test'; echo uciok;;\n"
                             "isready) echo readyok;;\n"
                             "'position startpos') start=1;;\n"
                             "position*) start=0;;\n"
                             "'go wtime 100 btime 100') if [ $start = 1 ]; then\n"
                             "    echo 'info string  e2e4 70%,d2d4 30%'; echo 'bestmove d2d4'\n"
                             "  else echo 'info depth 1 score cp 0 pv e2e4'; echo 'bestmove e2e4'; fi;;\n"
                             "'go movetime 200') echo 'bestmove e8g7';;\n"
                             "go*) echo 'info depth 1 score cp 0 pv e2e4'; echo 'bestmove e2e4';;\n"
                             "quit) exit 0;;\n"
                             "esac; done\n";
    fs::permissions(script, fs::perms::owner_all);

    EngineEntry entry;
    entry.name         = "Book mover";
    entry.cmd          = script.string();
    entry.protocol     = "uci";
    const auto checked = checkEngine(entry);
    CHECK_MESSAGE(checked.ok, checked.message << "\n" << checked.report);
    fcg::test::removeAll(dir);
}

TEST_CASE("the check sends the engine's options, and a failed read or check shows what the engine wrote") {
    if (!fastchess::config::TournamentConfig)
        fastchess::config::TournamentConfig = std::make_unique<fastchess::config::Tournament>();
    const auto dir = fs::temp_directory_path() / "fcg-check-options";
    fcg::test::removeAll(dir);
    fs::create_directories(dir);
    // Like Stockfish with a wrong EvalFile: it stops once the network it was given cannot be loaded.
    const auto script = dir / "evalfile.sh";
    std::ofstream(script)
        << "#!/bin/sh\n"
           "eval=nn.bin\n"
           "while read line; do case \"$line\" in\n"
           "uci) echo 'id name Evalfile'; echo 'id author Test';\n"
           "     echo 'option name EvalFile type string default nn.bin'; echo uciok;;\n"
           "'setoption name EvalFile value '*) eval=${line#setoption name EvalFile value };;\n"
           "isready) if [ \"$eval\" != nn.bin ]; then echo \"info string ERROR: cannot load $eval\";\n"
           "         exit 1; fi; echo readyok;;\n"
           "'go movetime 200') echo 'bestmove e8g7';;\n"
           "go*) echo 'info depth 1 score cp 0 pv e2e4'; echo 'bestmove e2e4';;\n"
           "quit) exit 0;;\n"
           "esac; done\n";
    fs::permissions(script, fs::perms::owner_all);

    EngineEntry entry;
    entry.name     = "Evalfile";
    entry.cmd      = script.string();
    entry.protocol = "uci";
    CHECK_MESSAGE(checkEngine(entry).ok, checkEngine(entry).message);

    entry.options    = {{"EvalFile", "missing.bin"}};
    const auto wrong = checkEngine(entry);
    CHECK_FALSE(wrong.ok);
    CHECK(wrong.report.find("ERROR: cannot load missing.bin") != std::string::npos);

    entry.options      = {{"Threads", "4"}};
    const auto unknown = checkEngine(entry);
    CHECK_FALSE(unknown.ok);
    CHECK(unknown.message.find("Threads") != std::string::npos);

    // An engine that cannot start: the read fails with its last words.
    const auto broken = dir / "broken.sh";
    std::ofstream(broken) << "#!/bin/sh\necho 'cannot find MSVCR100.dll'\nexit 1\n";
    fs::permissions(broken, fs::perms::owner_all);
    entry.cmd        = broken.string();
    const auto probe = probeEngine(entry);
    CHECK_FALSE(probe.ok);
    CHECK(probe.output.find("cannot find MSVCR100.dll") != std::string::npos);
    fcg::test::removeAll(dir);
}
#endif

TEST_CASE("a match stopped abruptly is offered for resume and ends with exactly its games") {
    if (!fs::is_regular_file(randomMover())) {
        MESSAGE("random mover not available on this platform, skipped");
        return;
    }

    const auto root = fs::temp_directory_path() / "fcg-run-tests-resume";
    fcg::test::removeAll(root);
    const auto topology = topologyFromCores({{0, 0}, {0, 1}, {0, 2}, {0, 3}});

    // Two random movers play some 330 plies a game on average, until a mate, a repetition, the 50-move rule or bare
    // kings end it, and every ply is a few exchanges with the engines, each a wait for the other process. Those
    // waits make the test as slow as the machine is busy: under Wine every one is dozens of requests to its
    // single-threaded server, and with the other processor cores busy 40 such games took from 2 to 24 s. The test
    // is about the resume, not the length of the games: they end, as draws, after 30 moves.
    auto setup             = randomSetup(40);
    setup.maxmoves_enabled = true;
    setup.maxmoves         = 30;

    std::vector<EngineTotals> totals;
    {
        Harness h;
        REQUIRE(h.run.start(setup, randomEngines(), topology, root).empty());
        REQUIRE(h.waitFor([&] { return h.games.size() >= 8; }));
        h.run.stopNow();  // running games are lost, as when the program is killed
        REQUIRE(h.waitFinished());
        totals = h.run.observer()->totals();
    }

    const auto unfinished = unfinishedMatch(root);
    REQUIRE(unfinished);
    CHECK(unfinished->played >= 8);
    CHECK(unfinished->played < 40);
    REQUIRE(unfinished->total);
    CHECK(*unfinished->total == 40);

    // The search statistics of the games played are read back from the PGN.
    {
        Harness viewer;
        REQUIRE(viewer.run.view(unfinished->dir).empty());
        REQUIRE(viewer.waitFor([&] { return !viewer.run.observer()->loading(); }));
        const auto again = viewer.run.observer()->totals();
        REQUIRE(again.size() == totals.size());
        for (std::size_t i = 0; i < totals.size(); ++i) {
            CHECK(totals[i].moves > 0);
            CHECK(again[i].moves == totals[i].moves);
            CHECK(again[i].depth_sum == totals[i].depth_sum);
            CHECK(again[i].time_ms == totals[i].time_ms);
        }
    }

    Harness h;
    const auto resumed_at = std::chrono::steady_clock::now();
    REQUIRE(h.run.resume(unfinished->dir).empty());
    // The rest of the match takes under half a second on Linux, about one under Wine; a few seconds when the
    // processor cores are all busy with other work, but up to 30 s when they are shared by four times as many busy
    // processes (Wine's server then waits its turn at every request): the limit only tells a match that does not end.
    const bool finished  = h.waitFor([&] { return h.run.state() == RunController::State::Finished; }, 120s);
    const auto resumed_s = std::chrono::duration<double>(std::chrono::steady_clock::now() - resumed_at).count();
    MESSAGE("the rest of the match took " << resumed_s << " s");
    REQUIRE_MESSAGE(finished, "after " << resumed_s << " s, " << h.games.size() << " of 40 games, "
                                       << h.run.runningGames() << " running");
    CHECK(h.run.error().empty());
    CHECK_FALSE(h.run.stoppedByUser());

    // The games played before the stop are shown again, and the match ends with exactly 40.
    CHECK(h.games.size() == 40);
    REQUIRE_FALSE(h.stats.empty());
    CHECK(h.stats.back().sum() == 40);

    std::set<uint64_t> ids;
    for (const auto& g : h.games) {
        ids.insert(g.game_id);
        CHECK(g.plies <= 60);  // the games stay short, the test quick
    }
    CHECK(ids.size() == 40);

    CHECK_FALSE(unfinishedMatch(root));
    CHECK_FALSE(h.run.resume(unfinished->dir).empty());  // already finished
}

TEST_CASE("the games of a new setup's tournament have in their PGN every field the charts of the Games tab read") {
    if (!fs::is_regular_file(randomMover())) {
        MESSAGE("random mover not available on this platform, skipped");
        return;
    }
    const auto setEnv = [](const char* name, const char* value) {
#ifdef _WIN32
        _putenv_s(name, value ? value : "");
#else
        if (value)
            setenv(name, value, 1);
        else
            unsetenv(name);
#endif
    };
    // Two search lines a move, with nodes, nps, seldepth, a time and a PV.
    const ScopedEnv mock_search("FCG_MOCK_SEARCH", "1");

    const auto root = fs::temp_directory_path() / "fcg-run-tests-chart-fields";
    fcg::test::removeAll(root);
    {  // The harness keeps the journal open: Windows removes the folder only once it is closed.
        Harness h;
        REQUIRE(h.run.start(randomSetup(2), randomEngines(), topologyFromCores({{0, 0}, {0, 1}}), root).empty());
        REQUIRE(h.waitFinished());
        setEnv("FCG_MOCK_SEARCH", nullptr);
        REQUIRE(h.games.size() == 2);

        const auto text = tour::readSpan(h.run.observer()->fastchessPgn(), h.games[0].fastchess_span);
        REQUIRE(text);
        const auto game = parseReplay(*text);
        REQUIRE(game);
        CHECK(game->fields == (PGN_NODES | PGN_SELDEPTH | PGN_NPS | PGN_TBHITS | PGN_PV | PGN_DECISION));
        for (const auto chart :
             {GraphChart::Time, GraphChart::Depth, GraphChart::Nodes, GraphChart::Speed, GraphChart::Predicted}) {
            CAPTURE(static_cast<int>(chart));
            const auto g = buildGameGraph(*game, false, chart, {}, {});
            CHECK(g.available[static_cast<std::size_t>(chart)]);
            CHECK_FALSE(g.players[0].x.empty());
        }
        // The decision time beside the move time, the seldepth beside the depth.
        for (const auto chart : {GraphChart::Time, GraphChart::Depth}) {
            const auto g = buildGameGraph(*game, false, chart, {}, {});
            CHECK(std::any_of(g.players[0].extra.begin(), g.players[0].extra.end(),
                              [](float v) { return std::isfinite(v); }));
        }
    }
    fcg::test::removeAll(root);
}

TEST_CASE("a round robin of three engines plays every pairing and shows every name") {
    if (!fs::is_regular_file(randomMover())) {
        MESSAGE("random mover not available on this platform, skipped");
        return;
    }

    const auto root = fs::temp_directory_path() / "fcg-run-tests-rr";
    fcg::test::removeAll(root);

    auto engines = randomEngines();
    engines.push_back(engines[0]);
    engines[2].name = "random-c";

    MatchSetup setup   = randomSetup(0);
    setup.format       = TournamentFormat::RoundRobin;
    setup.cycles       = 2;
    setup.participants = {{"random-a"}, {"random-b"}, {"random-c"}};
    setup.name         = "Three randoms";

    Harness h;
    REQUIRE(h.run.start(setup, engines, topologyFromCores({{0, 0}, {0, 1}, {0, 2}, {0, 3}}), root).empty());
    REQUIRE(h.waitFinished());
    CHECK(h.run.error().empty());

    // 3 pairings x 2 games x 2 cycles.
    CHECK(h.games.size() == 12);
    REQUIRE(h.run.observer());
    CHECK(h.run.observer()->names().size() == 3);
    std::set<std::pair<int, int>> colours;
    for (const auto& g : h.games) colours.insert({g.white, g.black});
    CHECK(colours.size() == 6);  // every ordered pair had White at least once

    const auto summary = tour::summarize(h.run.tournament()->dir());
    REQUIRE(summary);
    CHECK(summary->spec.name == "Three randoms");
    CHECK(summary->finished);

    // fastchess does not keep its timeouts in tournament.json: engines must still get the GUI's startup time
    // (Windows scans a new executable before it can answer), in the run and in the probes after it.
    REQUIRE(fastchess::config::TournamentConfig);
    CHECK(fastchess::config::TournamentConfig->startup_time == ENGINE_STARTUP_TIME);
    // Nor be stopped at once by a stop flag left behind by the run.
    CHECK_FALSE(fastchess::atomic::stop.load());
}

TEST_CASE("a tournament keeps the machine awake while it plays, and lets go of it at its end") {
    if (!fs::is_regular_file(randomMover())) {
        MESSAGE("random mover not available on this platform, skipped");
        return;
    }
    std::vector<std::string> holds;
    int releases = 0;
    setKeepAwakeSystem({[&](const std::string& why) {
                            holds.push_back(why);
                            return true;
                        },
                        [&] { ++releases; }});
    struct Restore {
        ~Restore() { setKeepAwakeSystem({}); }
    } restore;

    const auto root = fs::temp_directory_path() / "fcg-run-tests-awake";
    fcg::test::removeAll(root);
    Harness h;
    REQUIRE(h.run.start(randomSetup(4), randomEngines(), topologyFromCores({{0, 0}, {0, 1}}), root).empty());
    REQUIRE(h.waitFinished());
    CHECK(h.games.size() == 4);
    CHECK(holds == std::vector<std::string>{"A tournament is running"});
    CHECK(releases == 1);
    CHECK_FALSE(keptAwake());
}

#ifndef _WIN32
TEST_CASE("an engine that cannot start: the other games go on through the controller, Try again brings it back") {
    if (!fs::is_regular_file(randomMover())) {
        MESSAGE("random mover not available on this platform, skipped");
        return;
    }

    const auto root = fs::temp_directory_path() / "fcg-run-tests-cannot-start";
    fs::remove_all(root);
    fs::create_directories(root);

    // Exits while `broken` exists (after a moment: the test shortens the waits between the tries meanwhile), then is
    // the random mover.
    const auto broken = root / "broken";
    const auto script = root / "flaky.sh";
    {
        std::ofstream out(script);
        out << "#!/bin/sh\nif [ -e \"" << broken.string() << "\" ]; then sleep 0.3; exit 1; fi\nexec \""
            << randomMover() << "\"\n";
    }
    fs::permissions(script, fs::perms::owner_all);
    std::ofstream(broken).put('x');

    auto engines = randomEngines();
    engines.push_back(engines[0]);
    engines[2].name = "random-c";
    engines[2].cmd  = script.string();

    MatchSetup setup   = randomSetup(0);
    setup.format       = TournamentFormat::RoundRobin;
    setup.cycles       = 40;
    setup.participants = {{"random-a"}, {"random-b"}, {"random-c"}};
    setup.name         = "One cannot start";

    Harness h;
    REQUIRE(h.run.start(setup, engines, topologyFromCores({{0, 0}, {0, 1}, {0, 2}, {0, 3}}), root).empty());
    const auto* t = h.run.tournament();
    REQUIRE(t);
    CHECK_FALSE(t->spec().stop_on_start_failure);  // the setup's default: keep playing
    const_cast<tour::TournamentState*>(t)->startFailures().setWaits(100ms, 1h);
    const int c = t->spec().participants.at(2).id;

    // Set aside once its tries are used up, while the games of the two others go on.
    REQUIRE(h.waitFor(
        [&] {
            const auto e = t->startFailures().engine(c);
            return e && e->failed;
        },
        60s));
    CHECK(h.run.running());
    CHECK_FALSE(h.run.tryEngineAgain(t->spec().participants.at(0).id));  // it starts: nothing to try

    // Repaired, then tried again at once: its games are played, and the tournament ends complete.
    fs::remove(broken);
    CHECK(h.run.tryEngineAgain(c));
    REQUIRE(h.waitFinished());
    CHECK(h.run.error().empty());
    CHECK(h.games.size() == 3u * 2 * 40);
    CHECK(t->finished());
    CHECK(t->startFailures().empty());
    CHECK_FALSE(t->startFailures().stalled());
}
#endif

TEST_CASE("stopping at once for an engine that cannot start: the setup's choice reaches the tournament") {
    const auto root = fs::temp_directory_path() / "fcg-run-tests-stop-on-start-failure";
    fs::remove_all(root);
    const auto engines = randomEngines();
    auto setup         = randomSetup(2);
    CHECK_FALSE(buildRun(setup, engines, topologyFromCores({{0, 0}, {0, 1}}), root).spec.stop_on_start_failure);
    setup.stop_on_start_failure = true;
    CHECK(buildRun(setup, engines, topologyFromCores({{0, 0}, {0, 1}}), root).spec.stop_on_start_failure);

    // A quick test has nothing to test without its engine: it says so at once.
    auto library = engines;
    CHECK(quickTestSetup(engines[0], "", root / "quick-test.epd", library).stop_on_start_failure);
}

TEST_CASE("a match with B always White plays every game with B as White; other formats alternate") {
    const auto root     = fs::temp_directory_path() / "fcg-run-tests-locked-colours";
    const auto topology = topologyFromCores({{0, 0}, {0, 1}});
    fcg::test::removeAll(root);
    auto setup       = randomSetup(4);
    setup.colours    = tour::Colours::BWhite;
    const auto built = buildRun(setup, randomEngines(), topology, root);
    CHECK(built.spec.colours == tour::Colours::BWhite);
    CHECK(built.info.colours == tour::Colours::BWhite);

    auto rr         = setup;
    rr.format       = TournamentFormat::RoundRobin;
    rr.participants = {{"random-a"}, {"random-b"}};
    CHECK(buildRun(rr, randomEngines(), topology, root).spec.colours == tour::Colours::Alternate);

    if (!fs::is_regular_file(randomMover())) {
        MESSAGE("random mover not available on this platform, skipped");
        return;
    }
    {  // The harness keeps the journal open: Windows removes the folder only once it is closed.
        Harness h;
        REQUIRE(h.run.start(setup, randomEngines(), topology, root).empty());
        REQUIRE(h.waitFinished());
        CHECK(h.run.error().empty());
        REQUIRE(h.games.size() == 4);
        for (const auto& g : h.games) {
            CHECK(g.white == 1);
            CHECK_FALSE(g.a_white);
        }
        // Still counted in pairs: two of them.
        REQUIRE_FALSE(h.stats.empty());
        const auto& s = h.stats.back();
        CHECK(s.penta_WW + s.penta_WD + s.penta_WL + s.penta_DD + s.penta_LD + s.penta_LL == 2);
    }
    fcg::test::removeAll(root);
}

TEST_CASE("a finished round robin extended by a cycle resumes to play exactly the new games") {
    if (!fs::is_regular_file(randomMover())) {
        MESSAGE("random mover not available on this platform, skipped");
        return;
    }

    const auto root = fs::temp_directory_path() / "fcg-run-tests-edit";
    fcg::test::removeAll(root);
    auto engines = randomEngines();
    engines.push_back(engines[0]);
    engines[2].name = "random-c";

    MatchSetup setup   = randomSetup(0);
    setup.format       = TournamentFormat::RoundRobin;
    setup.participants = {{"random-a"}, {"random-b"}, {"random-c"}};
    // Games of random moves can last hundreds of plies, slow on Windows: this test is about the games played again,
    // not their length, and they end as draws after 40 moves.
    setup.maxmoves_enabled = true;
    setup.maxmoves         = 40;
    const auto cores       = topologyFromCores({{0, 0}, {0, 1}, {0, 2}, {0, 3}});

    fs::path dir;
    {
        Harness h;
        REQUIRE(h.run.start(setup, engines, cores, root).empty());
        REQUIRE(h.waitFinished());
        CHECK(h.games.size() == 6);
        dir = h.run.tournament()->dir();

        tour::Edit more;
        more.kind   = tour::Edit::Kind::SetCycles;
        more.cycles = 2;
        CHECK(h.run.applyEdit(more).empty());
        CHECK(h.run.info().total_games == 12);
    }

    const auto unfinished = unfinishedMatch(root);
    REQUIRE(unfinished);
    CHECK(unfinished->played == 6);
    CHECK(unfinished->total == 12u);

    Harness h;
    REQUIRE(h.run.resume(dir).empty());
    REQUIRE(h.waitFinished());
    CHECK(h.run.error().empty());
    CHECK(h.games.size() == 12);
}

TEST_CASE("headless: a setup file becomes a tournament played to the end; the queue is stored") {
    if (!fs::is_regular_file(randomMover())) {
        MESSAGE("random mover not available on this platform, skipped");
        return;
    }

    const auto profile = fs::temp_directory_path() / "fcg-run-tests-headless";
    fcg::test::removeAll(profile);
    fs::create_directories(profile);
    const Storage storage(profile);
    storage.saveEngines(randomEngines());

    MatchSetup setup = randomSetup(10);
    REQUIRE(writeJson(profile / "setup-file.json", setup));

    const auto cores = topologyFromCores({{0, 0}, {0, 1}});
    CHECK(runHeadless((profile / "setup-file.json").string(), storage, cores) == 0);

    const auto dirs = tour::tournamentDirs(storage.runsDir());
    REQUIRE(dirs.size() == 1);
    const auto summary = tour::summarize(dirs[0]);
    REQUIRE(summary);
    CHECK(summary->finished);
    CHECK(summary->played == 10);
    // Its setup kept beside it, for the window's Clone.
    const auto kept = readTournamentSetup(dirs[0], ProfileStore{});
    REQUIRE(kept);
    CHECK(kept->fixed_games == 10);

    // Running a finished tournament again does nothing and succeeds.
    CHECK(runHeadless(dirs[0].string(), storage, cores) == 0);

    std::vector<QueuedTournament> queue = {{"first", setup}, {"second", setup}};
    storage.saveQueue(queue);
    const auto loaded = storage.loadQueue();
    REQUIRE(loaded.size() == 2);
    CHECK(loaded[1].label == "second");
    CHECK(loaded[1].setup.fixed_games == 10);
}

TEST_CASE("headless: the processor use of each game is kept in processor.tsv, as the window keeps it") {
    if (!fs::is_regular_file(randomMover())) {
        MESSAGE("random mover not available on this platform, skipped");
        return;
    }

    // Each move takes a few milliseconds, so that the engines' thinking lasts long enough to be measured.
    const ScopedEnv mock_move_ms("FCG_MOCK_MOVE_MS", "3");
    // Without a broadcast (no observer of the games but the one measuring), and with one (the window's observer).
    for (const bool broadcasting : {false, true}) {
        CAPTURE(broadcasting);
        const auto profile = fs::temp_directory_path() / "fcg-run-tests-headless-cpu";
        fcg::test::removeAll(profile);
        fs::create_directories(profile);
        const Storage storage(profile);
        storage.saveEngines(randomEngines());
        REQUIRE(writeJson(profile / "setup-file.json", randomSetup(2)));
        HeadlessBroadcast broadcast;
        broadcast.end_wait_ms = 100;  // no client to wait for
        if (broadcasting) broadcast.live_dir = (profile / "live").string();
        const auto code = runHeadless((profile / "setup-file.json").string(), storage,
                                      topologyFromCores({{0, 0}, {0, 1}}), broadcast);
        REQUIRE(code == 0);

        const auto dirs = tour::tournamentDirs(storage.runsDir());
        REQUIRE(dirs.size() == 1);
        std::set<uint64_t> offsets;
        for (const auto& result : tour::TournamentState::open(dirs[0])->results()) offsets.insert(result.pgn.offset);
        REQUIRE(offsets.size() == 2);

        // One line per game, by its PGN offset, with the time White's and Black's engines thought.
        std::ifstream in(dirs[0] / "processor.tsv", std::ios::binary);
        std::set<uint64_t> lines;
        for (std::string text; std::getline(in, text);) {
            const auto line = parseGameCpuLine(text);
            REQUIRE(line);
            CHECK(line->cpu.own_wall_ms[0] > 0);
            CHECK(line->cpu.own_wall_ms[1] > 0);
            lines.insert(line->offset);
        }
        CHECK(lines == offsets);
        in.close();
        fcg::test::removeAll(profile);
    }
    setEnv("FCG_MOCK_MOVE_MS", nullptr);
}

TEST_CASE("a Swiss and a knockout are played to the end through the GUI's controller") {
    if (!fs::is_regular_file(randomMover())) {
        MESSAGE("random mover not available on this platform, skipped");
        return;
    }

    const auto root = fs::temp_directory_path() / "fcg-run-tests-swiss";
    fcg::test::removeAll(root);
    auto engines = randomEngines();
    for (const char* name : {"random-c", "random-d", "random-e"}) {
        engines.push_back(engines[0]);
        engines.back().name = name;
    }
    const auto cores = topologyFromCores({{0, 0}, {0, 1}, {0, 2}, {0, 3}});

    MatchSetup setup   = randomSetup(0);
    setup.format       = TournamentFormat::Swiss;
    setup.cycles       = 3;  // rounds
    setup.participants = {{"random-a"}, {"random-b"}, {"random-c"}, {"random-d"}, {"random-e"}};
    {
        Harness h;
        REQUIRE(h.run.start(setup, engines, cores, root).empty());
        REQUIRE(h.waitFinished());
        CHECK(h.run.error().empty());
        CHECK(h.games.size() == 3u * 2u * 2u);  // 3 rounds, 2 pairings (one bye), 2 games
        CHECK(h.run.tournament()->byes().size() == 3);
    }

    setup.format = TournamentFormat::Knockout;
    setup.cycles = 1;
    Harness h;
    REQUIRE(h.run.start(setup, engines, cores, root).empty());
    REQUIRE(h.waitFinished());
    CHECK(h.run.error().empty());
    CHECK(h.run.tournament()->finished());
    const auto brackets = h.run.tournament()->brackets();
    REQUIRE_FALSE(brackets.empty());
    CHECK(brackets.rbegin()->second.size() == 1);  // a final
    CHECK(h.games.size() >= 4u * 2u);              // 4 matches, plus tiebreaks
}

TEST_CASE("the engines' search output reaches the live view while they think") {
    if (!fs::is_regular_file(randomMover())) {
        MESSAGE("random mover not available on this platform, skipped");
        return;
    }

    const auto root = fs::temp_directory_path() / "fcg-run-tests-lines";
    fcg::test::removeAll(root);

    Harness h;
    REQUIRE(h.run.start(randomSetup(20), randomEngines(), topologyFromCores({{0, 0}, {0, 1}}), root).empty());

    // The random mover prints "info depth 1 score cp 0 pv <move>" before every bestmove.
    std::vector<SlotState> slots(2);
    bool seen = false;
    h.waitFor(
        [&] {
            auto* obs = h.run.observer();
            for (int i = 0; obs && i < obs->slotCount() && i < 2; ++i) {
                obs->copySlot(i, slots[static_cast<std::size_t>(i)]);
                for (const auto& line : slots[static_cast<std::size_t>(i)].info) {
                    if (line.rfind("info depth 1 score cp 0 pv ", 0) == 0) seen = true;
                }
            }
            return seen || h.run.state() == RunController::State::Finished;
        },
        30s);
    CHECK(seen);

    h.run.stopWhenIdle();
    REQUIRE(h.waitFinished());
}

TEST_CASE("finish the running games, then stop: not even a pair's second game starts; a resume takes it back") {
    if (!fs::is_regular_file(randomMover())) {
        MESSAGE("random mover not available on this platform, skipped");
        return;
    }

    const auto root = fs::temp_directory_path() / "fcg-run-tests-stop-idle";
    fcg::test::removeAll(root);

    // One game at a time, long enough to be stopped while it is played, short enough for a slow machine.
    const ScopedEnv mock_move_ms("FCG_MOCK_MOVE_MS", "3");
    auto setup        = randomSetup(4);
    setup.concurrency = 1;
    Harness h;
    REQUIRE(h.run.start(setup, randomEngines(), topologyFromCores({{0, 0}, {0, 1}}), root).empty());

    // Taken back while the first game is played: the tournament goes on.
    REQUIRE(h.waitFor([&] { return h.run.runningGames() == 1; }));
    h.run.stopWhenIdle();
    CHECK(h.run.stoppingWhenIdle());
    h.run.setPaused(false);
    CHECK_FALSE(h.run.stoppingWhenIdle());
    // The third game started: the second one still counts as running for a moment once it is recorded. Two whole games
    // before it: a busy Mac took more than 20 s for them.
    SlotState slot;
    REQUIRE(h.waitFor(
        [&] {
            if (auto* obs = h.run.observer()) obs->copySlot(0, slot);
            return slot.active && slot.game_id == 3;
        },
        180s));

    // It is the first of the second pair: it ends, and the fourth does not start.
    h.run.stopWhenIdle();
    REQUIRE(h.waitFinished());
    CHECK(h.run.stoppedByUser());
    CHECK(h.run.error().empty());
    CHECK(h.games.size() == 3);
}

TEST_CASE("a game ended by the operator while it is played counts with their result, and the match goes on") {
    if (!fs::is_regular_file(randomMover())) {
        MESSAGE("random mover not available on this platform, skipped");
        return;
    }

    const auto root = fs::temp_directory_path() / "fcg-run-tests-end-game";
    fs::remove_all(root);

    // Games that last: the engines think 20 ms over each move.
    const ScopedEnv mock_move_ms("FCG_MOCK_MOVE_MS", "20");
    auto setup        = randomSetup(4);
    setup.concurrency = 1;
    Harness h;
    REQUIRE(h.run.start(setup, randomEngines(), topologyFromCores({{0, 0}, {0, 1}}), root).empty());

    // A few moves into the first game, its engine on move is stopped and the game counts as a draw.
    SlotState slot;
    REQUIRE(h.waitFor([&] {
        auto* obs = h.run.observer();
        if (obs) obs->copySlot(0, slot);
        return slot.active && slot.game_id == 1 && slot.moves.size() >= 8;
    }));
    std::string error;
    for (int i = 0; i < 100; ++i) {  // its engines may still be starting for a moment
        error = h.run.endGame(0, 0, "1/2-1/2", "a test");
        if (error.empty()) break;
        std::this_thread::sleep_for(10ms);
    }
    CHECK(error.empty());
    CHECK_FALSE(h.run.endGame(0, 3, "1-0", "").empty());  // not being played

    REQUIRE(h.waitFinished());
    setEnv("FCG_MOCK_MOVE_MS", nullptr);
    CHECK(h.run.error().empty());
    const auto* t = h.run.tournament();
    REQUIRE(t);
    CHECK(t->results().size() == 4);
    const auto first = t->resultOf(0);
    REQUIRE(first);
    CHECK(first->result == "1/2-1/2");
    REQUIRE(first->set);
    CHECK(first->set->why == "a test");
    for (uint64_t n = 1; n < 4; ++n) {
        const auto r = t->resultOf(n);
        REQUIRE(r);
        CHECK(r->termination != fastchess::MatchTermination::DISCONNECT);
    }
}

TEST_CASE("headless: the tournament is broadcast over TLCS and as live files") {
    if (!fs::is_regular_file(randomMover())) {
        MESSAGE("random mover not available on this platform, skipped");
        return;
    }

    const auto profile = fs::temp_directory_path() / "fcg-run-tests-headless-broadcast";
    fcg::test::removeAll(profile);
    fs::create_directories(profile);
    const Storage storage(profile);
    storage.saveEngines(randomEngines());
    REQUIRE(writeJson(profile / "setup-file.json", randomSetup(40)));

    const uint16_t tlcs_port = fcg::test::freePort();
    HeadlessBroadcast broadcast;
    broadcast.tlcs_port   = tlcs_port;
    broadcast.live_dir    = (profile / "live").string();
    broadcast.end_wait_ms = 2000;  // the live files are written once a second: time for the last of them

    std::atomic_int code{-1};
    std::thread play([&] {
        code = runHeadless((profile / "setup-file.json").string(), storage, topologyFromCores({{0, 0}, {0, 1}}),
                           broadcast);
    });

    // A viewer: logs on until the server answers, then acknowledges and keeps what it receives.
    net::UdpSocket client;
    REQUIRE(client.bind(fcg::test::freePort()).empty());
    const net::Endpoint to{0x7F000001, tlcs_port};
    std::vector<std::string> received;
    bool logged_on   = false;
    const auto until = std::chrono::steady_clock::now() + 60s;
    auto next_logon  = std::chrono::steady_clock::now();
    while (std::chrono::steady_clock::now() < until && (code < 0 || !logged_on)) {
        if (!logged_on && std::chrono::steady_clock::now() >= next_logon) {
            client.send(to, "LOGONv15:tester");
            next_logon = std::chrono::steady_clock::now() + 100ms;
        }
        net::Endpoint from;
        const auto msg = client.receive(from, 50);
        if (!msg) continue;
        if (*msg == "LOGON SUCCESSFUL") logged_on = true;
        if (msg->front() == '<') {
            const auto close = msg->find('>');
            client.send(to, "ACK: " + msg->substr(1, close - 1));
            received.push_back(msg->substr(close + 1));
        } else {
            received.push_back(*msg);
        }
    }
    play.join();
    CHECK(code == 0);
    CHECK(logged_on);
    for (;;) {  // what is still on its way
        net::Endpoint from;
        const auto msg = client.receive(from, 200);
        if (!msg) break;
        const auto close = msg->front() == '<' ? msg->find('>') : std::string::npos;
        received.push_back(close == std::string::npos ? *msg : msg->substr(close + 1));
    }

    const auto count = [&](const std::string& prefix) {
        return std::count_if(received.begin(), received.end(),
                             [&](const std::string& m) { return m.rfind(prefix, 0) == 0; });
    };
    CHECK(count("WPLAYER: ") > 0);
    CHECK(count("WMOVE: ") > 0);
    // Random games last a few milliseconds, several end between two snapshots: the last one is told at least.
    CHECK(count("result: ") > 0);
    CHECK(count("CT: total games = ") > 0);

    // The live files describe the finished tournament.
    std::ifstream json(profile / "live" / "tournament.json");
    const std::string text((std::istreambuf_iterator<char>(json)), std::istreambuf_iterator<char>());
    CHECK(text.find("\"finished\":true") != std::string::npos);
    CHECK(fs::is_regular_file(profile / "live" / "standings.html"));
}

TEST_CASE("quick test: ten games against the engine itself, then a report on its health and its clock") {
    if (!fs::is_regular_file(randomMover())) {
        MESSAGE("random mover not available on this platform, skipped");
        return;
    }

    const auto root = fs::temp_directory_path() / "fcg-run-tests-quick";
    fcg::test::removeAll(root);

    auto library     = randomEngines();
    auto engines     = library;
    const auto setup = quickTestSetup(library[0], "", root / "quick-test.epd", engines);
    REQUIRE(engines.size() == 3);  // a copy of the engine, to play itself
    CHECK(setup.engine_b == "random-a (2)");
    CHECK(fs::is_regular_file(root / "quick-test.epd"));

    Harness h;
    REQUIRE(h.run.start(setup, engines, topologyFromCores({{0, 0}, {0, 1}, {0, 2}, {0, 3}}), root).empty());
    REQUIRE(h.waitFinished());
    CHECK(h.run.error().empty());
    CHECK(h.games.size() == 10);

    const auto* t     = h.run.tournament();
    const auto totals = h.run.observer()->totals();
    const auto report = quickTestReport(t->spec().participants.at(0), t->results(), totals, true);
    CHECK(report.ok);
    CHECK(report.message.find("10 games") != std::string::npos);
    CHECK(report.message.find("0 lost on time, 0 crashes, 0 illegal moves") != std::string::npos);
}

TEST_CASE("a read or a check interrupted for a start ends at once instead of waiting for a slow engine") {
    if (!fs::is_regular_file(randomMover())) {
        MESSAGE("random mover not available on this platform, skipped");
        return;
    }
    if (!fastchess::config::TournamentConfig)
        fastchess::config::TournamentConfig = std::make_unique<fastchess::config::Tournament>();
    // The engine takes 20 s to answer uci, like one loading a large network.
    const ScopedEnv slow_uciok("FCG_MOCK_SLOW_UCIOK", "20000");

    EngineEntry entry;
    entry.name = "slow";
    entry.cmd  = randomMover();
    // Interrupted once it waits for the engine: its result, and how long it took to end once its engine was ended.
    const auto interrupt = [](auto job, std::atomic_bool& interrupted) {
        auto running = std::async(std::launch::async, job);
        CHECK(running.wait_for(1s) == std::future_status::timeout);  // it waits for the engine
        const auto t0 = std::chrono::steady_clock::now();
        interrupted   = true;
        interruptEngineProcesses();
        // Ended again until it is over, as the GUI does at every frame: it may have been starting one.
        while (running.wait_for(50ms) != std::future_status::ready) interruptEngineProcesses();
        const auto took = std::chrono::steady_clock::now() - t0;
        return std::make_pair(running.get(), took);
    };

    // A read finding out the protocol: given up, rather than starting the engine again to read its options.
    std::atomic_bool interrupted{false};
    const auto [read, read_took] = interrupt([&] { return probeEngine(entry, &interrupted); }, interrupted);
    CHECK_FALSE(read.ok);
    CHECK(read.error == "interrupted");
    CHECK(read_took < 5s);

    // A read of an engine whose protocol is known, and a check: they fail as if the engine had stopped.
    entry.protocol                 = "uci";
    interrupted                    = false;
    const auto [known, known_took] = interrupt([&] { return probeEngine(entry, &interrupted); }, interrupted);
    CHECK_FALSE(known.ok);
    CHECK(known_took < 5s);
    interrupted                    = false;
    const auto [check, check_took] = interrupt([&] { return checkEngine(entry, &interrupted); }, interrupted);
    CHECK_FALSE(check.ok);
    CHECK(check_took < 5s);
    CHECK(engineProcesses() == 0);

#ifndef _WIN32
    // An engine behind a wrapper script that does not exec: the script's own child keeps the engine's output open,
    // and would go on running. Both are ended, at once.
    const auto dir = fs::temp_directory_path() / "fcg-interrupt-wrapper";
    fs::create_directories(dir);
    const auto script = dir / "slow.sh";
    const auto pidof  = dir / "pid";
    fs::remove(pidof);
    {
        std::ofstream out(script);
        out << "#!/bin/sh\necho $$ > '" << pidof.string() << "'\n'" << randomMover() << "' \"$@\"\n";
    }
    fs::permissions(script, fs::perms::owner_all);
    entry.cmd    = script.string();
    interrupted  = false;
    auto wrapped = std::async(std::launch::async, [&] { return probeEngine(entry, &interrupted); });
    CHECK(wrapped.wait_for(1s) == std::future_status::timeout);
    int shell = 0;
    std::ifstream(pidof) >> shell;
    REQUIRE(shell > 0);
    const auto engines = childProcesses(shell);
    REQUIRE(engines.size() == 1);  // the engine the script started
    const auto t0 = std::chrono::steady_clock::now();
    interrupted   = true;
    interruptEngineProcesses();
    while (wrapped.wait_for(50ms) != std::future_status::ready) interruptEngineProcesses();
    CHECK(std::chrono::steady_clock::now() - t0 < 5s);
    CHECK_FALSE(wrapped.get().ok);
    CHECK(engineProcesses() == 0);
    // Given to init when the script was killed, and reaped by it.
    bool gone = false;
    for (int i = 0; i < 40 && !gone; ++i) {
        gone = kill(engines[0], 0) == -1 && errno == ESRCH;
        if (!gone) std::this_thread::sleep_for(50ms);
    }
    CHECK(gone);
    fcg::test::removeAll(dir);
#endif

    setEnv("FCG_MOCK_SLOW_UCIOK", nullptr);
}

#ifndef _WIN32
TEST_CASE("a process tree is ended only from a child of ours not reaped yet, never from a pid that may be reused") {
    if (!fs::is_regular_file(randomMover())) {
        MESSAGE("random mover not available on this platform, skipped");
        return;
    }
    // fastchess reaps an engine that ended when it next looks at it (alive()), and takes it off the process list
    // only later: meanwhile its pid may be given to another process, which must not be signalled.
    fastchess::engine::process::Process process;
    REQUIRE(process.init("", randomMover(), "", "reaped"));
    const auto pid = static_cast<int>(process.pid());
    REQUIRE(pid > 0);
    CHECK(process.writeInput("quit\n"));
    bool ended = false;
    for (int i = 0; i < 100 && !ended; ++i) {
        ended = !process.alive();
        if (!ended) std::this_thread::sleep_for(50ms);
    }
    REQUIRE(ended);
    CHECK(engineProcesses() == 1);  // reaped, still listed
    CHECK_FALSE(killProcessTree(pid));
    CHECK_FALSE(killProcessTree(getppid()));  // never a child of ours
    process.terminate();
    CHECK(engineProcesses() == 0);

    // A child of ours that runs: ended, with nothing it started left.
    fastchess::engine::process::Process running;
    REQUIRE(running.init("", randomMover(), "", "running"));
    CHECK(killProcessTree(static_cast<int>(running.pid())));
    ended = false;
    for (int i = 0; i < 100 && !ended; ++i) {
        ended = !running.alive();
        if (!ended) std::this_thread::sleep_for(20ms);
    }
    CHECK(ended);
}
#endif

TEST_CASE("EPD suite runs: every engine on every position, the totals, CSV and saved runs") {
    if (!fs::is_regular_file(randomMover())) {
        MESSAGE("random mover not available on this platform, skipped");
        return;
    }
    if (!fastchess::config::TournamentConfig)
        fastchess::config::TournamentConfig = std::make_unique<fastchess::config::Tournament>();

    // One legal move in both: found in the first, avoided in vain in the second.
    tour::Suite suite;
    suite.positions.resize(2);
    REQUIRE(tour::parseSuiteLine("k7/8/8/8/8/8/1q6/K7 w - - bm Kxb2; id \"forced\";", suite.positions[0]));
    REQUIRE(tour::parseSuiteLine("k7/8/8/8/8/8/1q6/K7 w - - am Kxb2;", suite.positions[1]));
    suite.positions[1].id = "#2";

    std::vector<fastchess::EngineConfiguration> engines(2);
    for (int i = 0; i < 2; ++i) {
        engines[i].name = "random" + std::to_string(i);
        engines[i].cmd  = randomMover();
    }
    SuiteSetup setup;
    setup.move_s = 0.05;
    SuiteRunner runner;
    runner.start(suite, engines, setup, 3);
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(30);
    while (runner.running() && std::chrono::steady_clock::now() < deadline) {
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    REQUIRE_FALSE(runner.running());
    CHECK(runner.answered() == 4);

    const auto columns = runner.columns();
    REQUIRE(columns.size() == 2);
    for (const auto& c : columns) {
        REQUIRE(c.answers.size() == 2);
        REQUIRE(c.answers[0]);
        CHECK(c.answers[0]->solved);
        CHECK(c.answers[0]->move == "Kxb2");
        CHECK_FALSE(c.answers[1]->solved);
        const auto t = c.totals();
        CHECK(t.answered == 2);
        CHECK(t.solved == 1);
    }

    const auto csv = suiteCsv(suite, columns);
    CHECK(csv.rfind("id,solution,random0,random0 ms,random1,random1 ms\n", 0) == 0);
    CHECK(csv.find("forced,Kxb2,Kxb2 ✓,") != std::string::npos);
    CHECK(csv.find("total,,1/2,") != std::string::npos);

    // Kept, then found again for the same suite only, and read back.
    const auto dir = fs::temp_directory_path() / "fcg-suite-runs";
    fcg::test::removeAll(dir);
    const auto saved = saveSuiteRun(dir, "/books/bk.epd", 2, columns);
    REQUIRE_FALSE(saved.empty());
    CHECK(savedSuiteRuns(dir, "/elsewhere/bk.epd", 2).size() == 1);
    CHECK(savedSuiteRuns(dir, "/books/bk.epd", 3).empty());
    CHECK(savedSuiteRuns(dir, "/books/wac.epd", 2).empty());
    const auto back = loadSuiteRun(saved);
    REQUIRE(back.size() == 2);
    CHECK(back[1].engine == "random1");
    CHECK_FALSE(back[1].when.empty());
    REQUIRE(back[1].answers[0]);
    CHECK(back[1].answers[0]->move == "Kxb2");
    fcg::test::removeAll(dir);
}

#ifdef _WIN32
TEST_CASE("on Windows, what an engine starts is in the engine's job and ends with it") {
    // A .bat that starts the engine: cmd.exe is the process started, the engine its child. The engine is this program
    // (see main.cpp), which reads nothing, leaves its console and tells once it runs: the random mover, found as soon
    // as cmd.exe created it, could still be starting when cmd.exe was killed, attached to the console cmd.exe owned
    // and reading the input cmd.exe passed on, and once ended with it on GitHub's runners (#111).
    std::error_code ec;
    const auto dir = fs::temp_directory_path() / "fcg-job-tests";
    fs::remove_all(dir, ec);
    fs::create_directories(dir);
    const auto pid_file = dir / "engine.pid";
    std::ofstream(dir / "engine.bat") << "@\"" << self().string() << "\" --job-child \"" << pid_file.string()
                                      << "\"\r\n";

    char system_dir[MAX_PATH];
    const auto n   = GetSystemDirectoryA(system_dir, MAX_PATH);
    const auto cmd = (fs::path(std::string(system_dir, n)) / "cmd.exe").string();

    HANDLE engine = nullptr;
    {
        fastchess::engine::process::Process process;
        process.setRealtimeLogging(false);
        REQUIRE(process.init(dir.string(), cmd, "/c \"" + (dir / "engine.bat").string() + "\"", "job"));
        const HANDLE started = OpenProcess(SYNCHRONIZE, FALSE, static_cast<DWORD>(process.pid()));
        REQUIRE(started);

        // The engine, once it runs: it still does then, so its id is not another process'.
        DWORD engine_pid = 0;
        for (int i = 0; i < 300 && !engine_pid; ++i) {
            std::ifstream(pid_file) >> engine_pid;
            if (!engine_pid) std::this_thread::sleep_for(50ms);
        }
        REQUIRE(engine_pid != 0);
        engine = OpenProcess(SYNCHRONIZE | PROCESS_QUERY_INFORMATION, FALSE, engine_pid);
        REQUIRE(engine);

        // Started by cmd.exe, and in the job.
        DWORD parent          = 0;
        const HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
        PROCESSENTRY32 entry{};
        entry.dwSize = sizeof(entry);
        for (BOOL more = Process32First(snapshot, &entry); more; more = Process32Next(snapshot, &entry)) {
            if (entry.th32ProcessID == engine_pid) parent = entry.th32ParentProcessID;
        }
        CloseHandle(snapshot);
        CHECK(static_cast<int64_t>(parent) == process.pid());
        BOOL in_job = FALSE;
        CHECK_MESSAGE(IsProcessInJob(engine, nullptr, &in_job), GetLastError());
        CHECK(in_job);

        // cmd.exe ended abruptly: the engine it started still runs, until the process is ended.
        process.forceKill();
        CHECK(WaitForSingleObject(started, 5000) == WAIT_OBJECT_0);
        CloseHandle(started);
        DWORD code = 0;
        CHECK_MESSAGE(WaitForSingleObject(engine, 500) == WAIT_TIMEOUT,
                      "engine exit code: " << (GetExitCodeProcess(engine, &code), code));
    }
    CHECK(WaitForSingleObject(engine, 5000) == WAIT_OBJECT_0);
    CloseHandle(engine);
    fs::remove_all(dir, ec);
}
#endif

#ifndef _WIN32
#    include <signal.h>
#    include <spawn.h>
#    include <sys/wait.h>
extern char** environ;

TEST_CASE("killProcessTree ends a shell and the process it started, though the shell was stopped first") {
    // macOS's waitid also reports a child that stopped: the shell, frozen first, was taken for ended, and what it
    // started was left running.
    pid_t shell = 0;
    char sh[] = "/bin/sh", c[] = "-c", cmd[] = "sleep 30; true";
    char* argv[] = {sh, c, cmd, nullptr};
    REQUIRE(posix_spawn(&shell, sh, nullptr, nullptr, argv, environ) == 0);
    std::vector<int> children;
    for (int i = 0; i < 100 && children.empty(); ++i) {
        std::this_thread::sleep_for(20ms);
        children = childProcesses(shell);
    }
    REQUIRE(children.size() == 1);
    CHECK(killProcessTree(shell));
    int status = 0;
    CHECK(waitpid(shell, &status, 0) == shell);
    CHECK((WIFSIGNALED(status) && WTERMSIG(status) == SIGKILL));
    // Given to init when the shell ended, and reaped by it.
    const auto until = std::chrono::steady_clock::now() + 5s;
    while (kill(children[0], 0) == 0 && std::chrono::steady_clock::now() < until) std::this_thread::sleep_for(20ms);
    CHECK(kill(children[0], 0) != 0);
    kill(children[0], SIGKILL);
}
#endif
