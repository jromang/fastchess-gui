// Tournaments played in a process of their own (fastchess-gui --run <folder> --control stdio), driven as the window
// drives them, with fastchess' random mover engine.

#include <doctest/doctest.hpp>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <memory>
#include <set>
#include <string>
#include <thread>

#include "../../tournament/tests/self_path.hpp"
#include "child_process.hpp"
#include "console.hpp"
#include "local_socket.hpp"
#include "remote_run.hpp"
#include "run.hpp"
#include "storage.hpp"

#ifdef _WIN32
#    include <windows.h>
#endif

using namespace fcg;
namespace fs = std::filesystem;
using namespace std::chrono_literals;

namespace {

std::string randomMover() { return (fcg::test::selfPath().parent_path() / FCG_RANDOM_MOVER).string(); }
// The program a tournament plays in: where the build put it, else beside the tests (copied to another machine).
std::string guiProgram() {
    const fs::path built(FCG_GUI_PROGRAM);
    std::error_code ec;
    if (fs::is_regular_file(built, ec)) return built.string();
    return (fcg::test::selfPath().parent_path() / built.filename()).string();
}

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

std::vector<EngineEntry> engines(int n) {
    std::vector<EngineEntry> out(static_cast<std::size_t>(n));
    for (int i = 0; i < n; ++i) {
        out[static_cast<std::size_t>(i)].name = "random-" + std::string(1, char('a' + i));
        out[static_cast<std::size_t>(i)].cmd  = randomMover();
    }
    return out;
}

MatchSetup roundRobin(int players, int cycles) {
    MatchSetup setup;
    setup.format = TournamentFormat::RoundRobin;
    setup.name   = "remote test";
    for (int i = 0; i < players; ++i) {
        ParticipantSetup p;
        p.name = "random-" + std::string(1, char('a' + i));
        setup.participants.push_back(p);
    }
    setup.cycles           = cycles;
    setup.limit            = LimitKind::Nodes;
    setup.nodes            = 1;
    setup.concurrency_auto = false;
    setup.concurrency      = 2;
    setup.notify           = false;
    // Games of random moves can last hundreds of plies, each a timer tick on Windows with FCG_MOCK_MOVE_MS: these
    // tests are about the tournament's process, not the length of its games, which end as draws after 40 moves.
    setup.maxmoves_enabled = true;
    setup.maxmoves         = 40;
    return setup;
}

// A tournament folder made as the window makes it before it starts its process.
fs::path makeTournament(const fs::path& profile, const MatchSetup& setup, int players) {
    fs::remove_all(profile);
    fs::create_directories(profile);
    const Storage storage(profile);
    storage.saveEngines(engines(players));
    const auto dir = storage.runsDir() / makeTournamentDirName(setup.name);
    const auto run = buildRun(setup, engines(players), topologyFromCores({{0, 0}, {0, 1}, {0, 2}, {0, 3}}), dir);
    (void)tour::TournamentState::create(dir, run.spec);  // closed at once: the process opens it
    return dir;
}

struct Harness {
    RemoteRun run;
    std::vector<GameRecord> games;
    std::vector<fastchess::Stats> stats;
    int most_running = 0;  // the most games seen being played at once since `watch_from`
    bool watching    = false;
    bool saw_moves   = false;

    void pump() {
        run.update();
        if (auto* obs = run.observer()) {
            // Its copy opened again, or caught up with games no window was told of: the lists start over from it, as
            // the window's do (App::pollRun()).
            if (run.takeReopened() && run.tournament()) games = obs->records(run.tournament()->results());
            obs->drain(games, stats);
            for (int i = 0; i < obs->slotCount(); ++i) {
                SlotState slot;
                if (obs->copySlot(i, slot) && slot.active && !slot.moves.empty()) saw_moves = true;
            }
        }
        if (watching) most_running = std::max(most_running, run.runningGames());
    }

    template <typename F>
    bool waitFor(F done, std::chrono::milliseconds timeout = 60s) {  // Windows starts processes slowly
        const auto end = std::chrono::steady_clock::now() + timeout;
        while (std::chrono::steady_clock::now() < end) {
            pump();
            if (done()) return true;
            std::this_thread::sleep_for(5ms);
        }
        return false;
    }
};

// A link the test holds and the window reaches while it is there, cut as a network or a busy machine does: closed,
// then let go once the window saw it end, which ends it for the process too (on Windows a named pipe's end closes
// with its handle).
class SharedLink final : public Link {
   public:
    explicit SharedLink(const std::shared_ptr<Link>& link) : link_(link) {}
    long read(char* buffer, std::size_t size) override {
        const auto link = link_.lock();
        return link ? link->read(buffer, size) : 0;
    }
    bool write(const std::string& data) override {
        const auto link = link_.lock();
        return link && link->write(data);
    }
    void close() override {
        if (const auto link = link_.lock()) link->close();
    }
    void finish() override {
        if (const auto link = link_.lock()) link->finish();
    }

   private:
    std::weak_ptr<Link> link_;
};

}  // namespace

TEST_CASE("remote: a tournament in a process of its own; its copy follows; pause, edits, allowance, stop when idle") {
    if (!fs::is_regular_file(randomMover())) {
        MESSAGE("random mover not available on this platform, skipped");
        return;
    }
    const ScopedEnv mock_move_ms("FCG_MOCK_MOVE_MS", "2");
    const auto profile = fs::temp_directory_path() / "fcg-remote-tests";
    const auto setup   = roundRobin(3, 4);
    const auto dir     = makeTournament(profile, setup, 3);
    const auto marked  = Console::instance().added();

    Harness h;
    RemoteStart start;
    start.program = guiProgram();
    start.profile = profile;
    start.dir     = dir;
    REQUIRE(h.run.start(start).empty());
    CHECK(h.run.remote());
    CHECK(h.run.running());
    REQUIRE(h.run.tournament());
    CHECK(h.run.tournament()->readOnly());
    CHECK(h.run.info().total_games == 24);
    REQUIRE(h.run.observer());
    CHECK(h.run.observer()->slotCount() == 2);

    // Games come, with their moves while they are played.
    REQUIRE(h.waitFor([&] { return h.games.size() >= 3; }));
    CHECK(h.saw_moves);
    CHECK(h.run.tournament()->results().size() >= 3);
    CHECK(h.run.pid() > 0);

    // Paused: the running games end, and none starts.
    h.run.setPaused(true);
    CHECK(h.run.paused());
    REQUIRE(h.waitFor(
        [&] { return h.run.status().paused && h.run.runningGames() == 0 && h.run.status().open_pairs == 0; }));
    const auto at_pause = h.run.tournament()->results().size();
    std::this_thread::sleep_for(600ms);
    h.pump();
    CHECK(h.run.tournament()->results().size() == at_pause);

    // A change while paused: the copy has it when applyEdit() returns; it can be undone until a game starts.
    tour::Edit cycles;
    cycles.kind   = tour::Edit::Kind::SetCycles;
    cycles.cycles = 5;
    CHECK(h.run.applyEdit(cycles).empty());
    CHECK(h.run.tournament()->totalGames() == 30);
    CHECK(h.run.info().total_games == 30);
    REQUIRE(h.waitFor([&] { return h.run.tournament()->canUndo(); }, 5s));
    CHECK(h.run.undoEdit().empty());
    CHECK(h.run.takeReopened());
    CHECK(h.run.tournament()->totalGames() == 24);
    // One that cannot be made is refused at once.
    tour::Edit bad = cycles;
    bad.cycles     = 0;
    CHECK_FALSE(h.run.applyEdit(bad).empty());
    CHECK(h.run.applyEdit(cycles).empty());

    // One game at a time: a game of single-thread engines takes 1 thread.
    tour::Allowance one;
    one.threads         = 1;
    one.one_game_always = false;
    h.run.setAllowance(one);
    h.run.setPaused(false);
    REQUIRE(h.waitFor([&] { return h.run.status().allowance == one && !h.run.status().paused; }, 5s));
    REQUIRE(h.waitFor([&] { return h.run.tournament()->results().size() >= at_pause + 3; }));
    // The two games let through before the allowance (they waited at the pause gate) may still be in the last state
    // the process sent: it sends one every 200 ms, as it stood then, and fast games end three results earlier. Watched
    // from a state with one game at most, which every later one is.
    REQUIRE(h.waitFor([&] { return h.run.runningGames() <= 1; }, 5s));
    h.watching = true;
    REQUIRE(h.waitFor([&] { return h.run.tournament()->results().size() >= at_pause + 6; }));
    CHECK(h.most_running <= 1);
    CHECK(h.run.status().in_flight.threads <= 1);

    // Stopped once the running games are over, then resumed before they are: it goes on.
    h.run.stopWhenIdle();
    CHECK(h.run.stoppingWhenIdle());
    h.run.setPaused(false);
    const auto at_resume = h.run.tournament()->results().size();
    REQUIRE(h.waitFor([&] { return h.run.tournament()->results().size() >= at_resume + 4; }));
    CHECK_FALSE(h.run.stoppingWhenIdle());

    // Stopped once the running games are over: nothing is lost.
    h.run.stopWhenIdle();
    CHECK(h.run.stoppingWhenIdle());
    REQUIRE(h.waitFor([&] { return h.run.state() == Run::State::Finished; }));
    CHECK(h.run.takeFinishedEvent());
    CHECK(h.run.stoppedByUser());
    CHECK(h.run.error().empty());
    CHECK(h.run.end().exit_code == 3);
    CHECK_FALSE(h.run.end().finished);

    // The copy holds what the files hold, and the window's lists every game.
    const auto fresh = tour::TournamentState::open(dir, true);
    REQUIRE(fresh->results().size() == h.run.tournament()->results().size());
    CHECK(fresh->totalGames() == 30);
    CHECK(h.games.size() == fresh->results().size());
    for (std::size_t i = 0; i < fresh->results().size(); ++i)
        CHECK(fresh->results()[i].pgn.offset == h.run.tournament()->results()[i].pgn.offset);
    // The process measured its engines (processor.tsv), and the window counted it.
    std::ifstream tsv(dir / "processor.tsv", std::ios::binary);
    std::size_t lines = 0;
    for (std::string line; std::getline(tsv, line);) lines += parseGameCpuLine(line) ? 1 : 0;
    CHECK(lines == fresh->results().size());
    const auto totals = h.run.observer()->totals();
    REQUIRE(totals.size() == 3);
    CHECK(totals[0].moves > 0);
    // Its log reached the window's, under the tournament's name.
    bool logged = false;
    std::vector<Console::Line> console;
    uint64_t version = 0;
    Console::instance().copy(console, version);
    for (const auto& line : console) logged = logged || line.source == "remote test";
    CHECK(logged);
    CHECK(Console::instance().added() > marked);
    setEnv("FCG_MOCK_MOVE_MS", nullptr);

    // Once its process ended, a change is made here, and can be undone.
    tour::Edit more = cycles;
    more.cycles     = 6;
    CHECK(h.run.applyEdit(more).empty());
    CHECK(h.run.tournament()->totalGames() == 36);
    CHECK_FALSE(h.run.tournament()->readOnly());
    CHECK(h.run.undoEdit().empty());
    CHECK(h.run.tournament()->totalGames() == 30);
}

TEST_CASE("remote: a game ended by the operator, then the window going away stops the tournament, resumable") {
    if (!fs::is_regular_file(randomMover())) {
        MESSAGE("random mover not available on this platform, skipped");
        return;
    }
    const ScopedEnv mock_move_ms("FCG_MOCK_MOVE_MS", "30");
    const auto profile = fs::temp_directory_path() / "fcg-remote-tests-end";
    auto setup         = roundRobin(2, 2);
    setup.format       = TournamentFormat::Match;
    setup.engine_a     = "random-a";
    setup.engine_b     = "random-b";
    setup.mode         = MatchMode::Fixed;
    setup.fixed_games  = 20;
    setup.recover      = true;
    fs::remove_all(profile);
    fs::create_directories(profile);
    const Storage storage(profile);
    storage.saveEngines(engines(2));
    const auto dir = storage.runsDir() / makeRunDirName("random-a", "random-b");
    (void)tour::TournamentState::create(dir,
                                        buildRun(setup, engines(2), topologyFromCores({{0, 0}, {0, 1}}), dir).spec);

    int64_t pid = 0;
    {
        Harness h;
        RemoteStart start;
        start.program = guiProgram();
        start.profile = profile;
        start.dir     = dir;
        REQUIRE(h.run.start(start).empty());
        pid = h.run.pid();

        // A game with a few moves played: ended as a draw by the operator.
        SlotState slot;
        int playing = -1;
        REQUIRE(h.waitFor([&] {
            for (int i = 0; i < h.run.observer()->slotCount(); ++i) {
                if (h.run.observer()->copySlot(i, slot) && slot.active && slot.moves.size() >= 4) {
                    playing = i;
                    return true;
                }
            }
            return false;
        }));
        const auto number = slot.game_id - 1;
        CHECK(h.run.endGame(playing, number, "1/2-1/2", "a test").empty());
        REQUIRE(h.waitFor([&] {
            const auto r = h.run.tournament()->resultOf(number);
            return r && r->set;
        }));
        CHECK(h.run.tournament()->resultOf(number)->result == "1/2-1/2");
        CHECK(h.run.tournament()->resultOf(number)->set->why == "a test");
        // The window goes away: its process stops.
    }
    CHECK(pid > 0);
    setEnv("FCG_MOCK_MOVE_MS", nullptr);

    // The folder is free again, and the tournament can be resumed.
    const auto reopened = tour::TournamentState::open(dir);
    CHECK_FALSE(reopened->finished());
    CHECK(reopened->results().size() < 20);
}

TEST_CASE("remote: a tournament on its socket plays on without the window, which connects to it again") {
    if (!fs::is_regular_file(randomMover())) {
        MESSAGE("random mover not available on this platform, skipped");
        return;
    }
    const ScopedEnv mock_move_ms("FCG_MOCK_MOVE_MS", "15");
    const auto profile = fs::temp_directory_path() / "fcg-remote-tests-detach";
    // Long enough to play on until the window connects again, however slowly the processes start on a busy machine
    // (the games take their time, the processes the processor's): it is stopped once idle, not played to its end.
    const auto dir = makeTournament(profile, roundRobin(3, 30), 3);

    std::size_t seen = 0;
    Clock::time_point played_by{};  // the process played already then
    {
        Harness h;
        RemoteStart start;
        start.program  = guiProgram();
        start.profile  = profile;
        start.dir      = dir;
        start.detached = true;
        REQUIRE(h.run.start(start).empty());
        REQUIRE(h.waitFor([&] { return h.games.size() >= 2; }, 60s));
        played_by = Clock::now();
        CHECK_FALSE(h.run.connecting());
        CHECK(h.run.pid() > 0);
        seen = h.games.size();
        // The window goes away: its process plays on.
        h.run.disconnect();
    }
    const auto control = local::readControlFile(dir);
    REQUIRE(control);
    const auto size  = fs::file_size(dir / "journal.jsonl");
    const auto until = std::chrono::steady_clock::now() + 30s;
    while (fs::file_size(dir / "journal.jsonl") == size && std::chrono::steady_clock::now() < until)
        std::this_thread::sleep_for(50ms);
    CHECK(fs::file_size(dir / "journal.jsonl") > size);

    // A script talks with it through --attach: the process's hello, then the journal lines after the one it gives.
    {
        ChildProcess attach;
        std::string error;
        REQUIRE(attach.start(guiProgram(), {"--attach", dir.string()}, error));
        REQUIRE(attach.write("{\"hello\":{\"protocol\":1,\"version\":\"test\",\"journal\":0}}\n"));
        std::string got;
        char buffer[4096];
        while (got.find("\"journal\"") == std::string::npos || got.find("\"hello\"") == std::string::npos) {
            const long n = attach.read(buffer, sizeof buffer);
            if (n <= 0) break;
            got.append(buffer, static_cast<std::size_t>(n));
        }
        CHECK(got.find("\"hello\"") != std::string::npos);
        CHECK(got.find("\"journal\"") != std::string::npos);
        attach.kill();
        (void)attach.wait();
    }

    // The window connects again: its copy has every game, and the games in progress as they stand. The script's
    // connection may still be closing: the connection refused, or turned away as busy while the process has not seen
    // the script go yet (a busy machine schedules its thread late), is tried again a moment.
    std::unique_ptr<Harness> again;
    std::string error;
    const auto give_up = std::chrono::steady_clock::now() + 60s;
    const auto played = [&] { return again && again->games.size() > seen + 2 && again->saw_moves; };
    while (!played() && std::chrono::steady_clock::now() < give_up) {
        auto link = local::connect(control->endpoint, error);
        if (!link) {
            std::this_thread::sleep_for(100ms);
            continue;
        }
        again = std::make_unique<Harness>();
        REQUIRE(again->run.attach(dir, std::move(link)).empty());
        const auto left =
            std::chrono::duration_cast<std::chrono::milliseconds>(give_up - std::chrono::steady_clock::now());
        again->waitFor([&] { return again->run.elsewhere() || played(); }, left);
        if (again->run.elsewhere()) std::this_thread::sleep_for(100ms);
    }
    REQUIRE(again);
    auto& h = *again;
    // What the window and the process were doing, told only if it failed.
    const auto state_then = [&] {
        std::ifstream in(dir / "fastchess-gui.log", std::ios::binary);
        std::string log((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        if (log.size() > 3000) log = log.substr(log.size() - 3000);
        std::size_t on_disk = 0;
        try {
            on_disk = tour::TournamentState::open(dir, true)->results().size();
        } catch (const std::exception&) {
        }
        return "seen " + std::to_string(seen) + ", games since " + std::to_string(h.games.size()) +
               ", moves seen " + std::to_string(h.saw_moves) + ", connecting " + std::to_string(h.run.connecting()) +
               ", elsewhere " + std::to_string(h.run.elsewhere()) + ", running games " +
               std::to_string(h.run.runningGames()) + ", error '" + h.run.error() + "', results on disk " +
               std::to_string(on_disk) + "\nthe process's log ends with:\n" + log;
    };
    INFO(state_then());
    REQUIRE(played());
    CHECK(h.run.pid() == control->pid);
    // Its time counts from the process's start, told in its hello, not from this connection.
    CHECK(h.run.info().started < played_by);

    // A second window is turned away: one window at a time talks with a tournament.
    {
        Harness other;
        auto second = local::connect(control->endpoint, error);
        REQUIRE(second);
        REQUIRE(other.run.attach(dir, std::move(second)).empty());
        CHECK(other.waitFor([&] { return other.run.elsewhere(); }, 60s));
    }

    h.run.stopWhenIdle();
    REQUIRE(h.waitFor([&] { return h.run.state() == Run::State::Finished; }, 60s));
    CHECK(h.run.error().empty());
    CHECK(h.run.end().exit_code == 3);
    CHECK_FALSE(local::readControlFile(dir));
    const auto fresh = tour::TournamentState::open(dir, true);
    CHECK(fresh->results().size() == h.run.tournament()->results().size());
    CHECK(h.games.size() == fresh->results().size());
    setEnv("FCG_MOCK_MOVE_MS", nullptr);

    // Nothing plays it now: --attach says so.
    ChildProcess attach;
    REQUIRE(attach.start(guiProgram(), {"--attach", dir.string()}, error));
    attach.closeInput();
    CHECK(attach.wait() == 2);
}

TEST_CASE("remote: a window whose connection broke connects again, and lists the games played meanwhile") {
    const ScopedEnv mock_move_ms("FCG_MOCK_MOVE_MS", "15");
    const auto profile = fs::temp_directory_path() / "fcg-remote-tests-cut";
    const auto dir     = makeTournament(profile, roundRobin(3, 30), 3);

    // The window reaches the process through links the test can cut; while `away`, it does not get through again.
    std::shared_ptr<Link> link;
    bool away       = false;
    int connections = 0;
    Harness h;
    h.run.setReconnect([&](std::string&) -> std::unique_ptr<Link> {
        if (away) return nullptr;
        const auto file = local::readControlFile(dir);
        std::string error;
        auto made = local::connect(file ? file->endpoint : local::endpointFor(dir), error);
        if (!made) return nullptr;
        link = std::shared_ptr<Link>(std::move(made));
        ++connections;
        return std::make_unique<SharedLink>(link);
    });
    RemoteStart start;
    start.program  = guiProgram();
    start.profile  = profile;
    start.dir      = dir;
    start.detached = true;
    REQUIRE(h.run.start(start).empty());
    REQUIRE(h.waitFor([&] { return h.games.size() >= 2; }, 60s));
    REQUIRE(connections == 1);

    // The connection breaks: the tournament plays on, three games more, while the window tries to connect again.
    away = true;
    link->close();
    REQUIRE(h.waitFor([&] { return h.run.connecting(); }, 60s));
    link.reset();  // the window read its end: let go
    const auto seen    = h.run.tournament()->results().size();
    const auto on_disk = [&] {
        try {
            return tour::TournamentState::open(dir, true)->results().size();
        } catch (const std::exception&) {
            return std::size_t{0};
        }
    };
    const auto until = std::chrono::steady_clock::now() + 60s;
    while (on_disk() < seen + 3 && std::chrono::steady_clock::now() < until)
        (void)h.waitFor([] { return false; }, 100ms);
    REQUIRE(on_disk() >= seen + 3);

    // It gets through: its copy catches up with the journal, and its lists with the games played meanwhile.
    away = false;
    REQUIRE(h.waitFor(
        [&] { return connections == 2 && !h.run.connecting() && h.run.tournament()->results().size() >= seen + 3; },
        60s));
    CHECK(h.run.state() == Run::State::Running);
    h.run.stopWhenIdle();
    REQUIRE(h.waitFor([&] { return h.run.state() == Run::State::Finished; }, 60s));
    CHECK(h.run.error().empty());
    REQUIRE(h.waitFor([&] { return !h.run.observer()->loading(); }, 60s));
    h.pump();

    // Every game once in its list, those played while it was away among them.
    const auto fresh = tour::TournamentState::open(dir, true);
    REQUIRE(fresh->results().size() == h.run.tournament()->results().size());
    std::set<uint64_t> ids;
    for (const auto& g : h.games) ids.insert(g.game_id);
    CHECK(ids.size() == h.games.size());
    CHECK(h.games.size() == fresh->results().size());
}
