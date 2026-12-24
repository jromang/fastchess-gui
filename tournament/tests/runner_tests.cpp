// Real games with fastchess' random mover engine, through the Runner.

#include <doctest/doctest.hpp>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <mutex>
#include <set>
#include <thread>

#include <core/config/config.hpp>
#include <core/globals/globals.hpp>
#include <core/memory/cache.hpp>
#include <core/observer.hpp>
#include <engine/uci_engine.hpp>

#include <tour/runner.hpp>

#include "own_temp.hpp"
#include "self_path.hpp"

#ifdef _WIN32
#    include <windows.h>
#else
#    include <signal.h>
#    include <unistd.h>
#endif

using namespace fcg::tour;
namespace fs = std::filesystem;
using namespace std::chrono_literals;

namespace {

std::string randomMover() { return (fcg::test::selfPath().parent_path() / FCG_RANDOM_MOVER).string(); }

TournamentSpec spec(Format format, int players, int cycles, uint64_t max_games = 0) {
    TournamentSpec s;
    s.name                   = "runner test";
    s.format                 = format;
    s.cycles                 = cycles;
    s.max_games              = max_games;
    s.conditions.concurrency = 3;
    s.conditions.recover     = true;
    for (int i = 0; i < players; ++i) {
        Participant p;
        p.id                 = i;
        p.engine.name        = "random" + std::to_string(i);
        p.engine.cmd         = randomMover();
        p.engine.limit.nodes = 1;
        s.participants.push_back(p);
    }
    return s;
}

// Plays `state` on this thread, as the GUI's run thread does. With `stop_after`, stops abruptly once that many
// games are recorded, without waiting for the running ones. `downstream` is told what the runner is told.
std::string play(TournamentState& state, std::size_t stop_after = 0, RecordListener* listener = nullptr,
                 fastchess::observer::GameObserver* downstream = nullptr) {
    auto config         = state.spec().conditions;
    config.games        = 2;
    config.opening.file = "";
    config.pgn.file     = "";
    config.config_name  = "";
    config.output       = fastchess::OutputType::NONE;

    std::vector<fastchess::EngineConfiguration> engines;
    for (const auto& p : state.spec().participants) engines.push_back(p.engine);

    fastchess::atomic::stop                 = false;
    fastchess::atomic::abnormal_termination = false;
    fastchess::config::TournamentConfig     = std::make_unique<fastchess::config::Tournament>(config);
    fastchess::config::EngineConfigs        = std::make_unique<std::vector<fastchess::EngineConfiguration>>(engines);
    fastchess::observer::PauseGate::instance().reset();

    std::atomic_bool done{false};
    std::thread killer;
    if (stop_after > 0) {
        killer = std::thread([&] {
            while (!done && state.results().size() < stop_after) std::this_thread::sleep_for(1ms);
            fastchess::atomic::stop = true;
        });
    }

    std::string error;
    {
        Runner runner(state, downstream, listener);
        runner.start();
        error = runner.error();
    }
    done = true;
    if (killer.joinable()) killer.join();
    fastchess::stopProcesses();
    return error;
}

// Sets an environment variable of the engines started from now on; nullptr removes it.
void setEnv(const char* name, const char* value) {
#ifdef _WIN32
    SetEnvironmentVariableA(name, value);
#else
    if (value) {
        setenv(name, value, 1);
    } else {
        unsetenv(name);
    }
#endif
}

// A variable of the mock engine for the time of a test, unset however the test ends: a REQUIRE that fails must not
// leave it to the next tests.
struct ScopedEnv {
    ScopedEnv(const char* name, const char* value) : name_(name) { setEnv(name, value); }
    ~ScopedEnv() { setEnv(name_, nullptr); }
    ScopedEnv(const ScopedEnv&)            = delete;
    ScopedEnv& operator=(const ScopedEnv&) = delete;

   private:
    const char* name_;
};

std::string readFile(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}

std::size_t countOf(const std::string& text, const std::string& what) {
    std::size_t n = 0;
    for (auto pos = text.find(what); pos != std::string::npos; pos = text.find(what, pos + 1)) ++n;
    return n;
}

// What the runner told about the engines that cannot start; `hook` is called with each event, on the runner's thread.
struct StartEvents final : RecordListener {
    void onRecorded(const GameResult&, const fastchess::MatchData&, const std::optional<fastchess::Stats>&) override {}
    void onStartFailure(const StartFailureEvent& event) override {
        {
            std::lock_guard<std::mutex> lock(mutex);
            kinds.push_back(event.kind);
        }
        if (hook) hook(event);
    }
    [[nodiscard]] std::size_t count(StartFailureEvent::Kind kind) {
        std::lock_guard<std::mutex> lock(mutex);
        return static_cast<std::size_t>(std::count(kinds.begin(), kinds.end(), kind));
    }

    std::mutex mutex;
    std::vector<StartFailureEvent::Kind> kinds;
    std::function<void(const StartFailureEvent&)> hook;
};

std::size_t countGames(const fs::path& pgn) {
    std::ifstream in(pgn, std::ios::binary);
    const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    std::size_t n = 0;
    for (auto pos = text.find("[Event "); pos != std::string::npos; pos = text.find("[Event ", pos + 1)) ++n;
    return n;
}

}  // namespace

TEST_CASE("runner: a round robin plays every encounter, both colours, once") {
    if (!fs::is_regular_file(randomMover())) {
        MESSAGE("random mover not available, skipped");
        return;
    }

    const auto dir = fs::temp_directory_path() / "fcg-tour-runner-rr";
    fcg::test::removeAll(dir);
    auto s                = spec(Format::RoundRobin, 4, 2);
    s.participants[0].elo = 3500;
    auto state            = TournamentState::create(dir, s);

    CHECK(play(*state).empty());
    CHECK(state->finished());

    const auto results = state->results();
    CHECK(results.size() == 6u * 2u * 2u);

    std::set<uint64_t> numbers;
    std::map<std::pair<int, int>, int> colours;
    for (const auto& r : results) {
        CHECK(numbers.insert(r.number()).second);
        colours[{r.white, r.black}]++;
    }
    // 2 cycles x 2 games: every ordered pair has White twice.
    CHECK(colours.size() == 12);
    for (const auto& [pair, n] : colours) CHECK(n == 2);

    CHECK(countGames(dir / "runner test.pgn") == results.size());
    CHECK(countGames(dir / "runner test-chessbase.pgn") == results.size());

    // The rated engine's Elo in both files, after the Result tag; nothing for the others. 3 opponents x 4 games.
    for (const auto* name : {"runner test.pgn", "runner test-chessbase.pgn"}) {
        std::ifstream in(dir / name, std::ios::binary);
        const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        std::size_t tags = 0;
        for (auto pos = text.find("Elo \""); pos != std::string::npos; pos = text.find("Elo \"", pos + 1)) ++tags;
        CHECK(tags == 12);
        CHECK(text.find("\"]\n[WhiteElo \"3500\"]\n") != std::string::npos);
        const auto white = text.find("[White \"random0\"]");
        REQUIRE(white != std::string::npos);
        CHECK(text.find("[WhiteElo \"3500\"]", white) > text.find("[Result ", white));
    }
    state.reset();
    CHECK(TournamentState::open(dir)->spec().participants[0].elo == 3500);
}

TEST_CASE("runner: a match stopped abruptly resumes to exactly its number of games") {
    if (!fs::is_regular_file(randomMover())) {
        MESSAGE("random mover not available, skipped");
        return;
    }

    const auto dir = fs::temp_directory_path() / "fcg-tour-runner-resume";
    fcg::test::removeAll(dir);

    {
        auto state = TournamentState::create(dir, spec(Format::Match, 2, 1, 60));
        CHECK(play(*state, 9).empty());
        CHECK_FALSE(state->finished());
        CHECK(state->results().size() >= 9);
        CHECK(state->results().size() < 60);
    }

    // Twice, to resume a resumed tournament too.
    {
        auto state = TournamentState::open(dir);
        CHECK(play(*state, state->results().size() + 7).empty());
    }

    auto state = TournamentState::open(dir);
    CHECK(play(*state).empty());
    CHECK(state->finished());

    const auto results = state->results();
    CHECK(results.size() == 60);
    std::set<uint64_t> numbers;
    for (const auto& r : results) numbers.insert(r.number());
    CHECK(numbers.size() == 60);
    CHECK(*numbers.rbegin() == 59);

    // Complete pairs only, both colours of each opening.
    const auto stats = state->pairStats(0, 1);
    CHECK(stats.sum() == 60);
    CHECK(stats.penta_WW + stats.penta_WD + stats.penta_WL + stats.penta_DD + stats.penta_LD + stats.penta_LL == 30);

    CHECK(countGames(dir / "runner test.pgn") == 60);
}

TEST_CASE("runner: a game whose pair partner was played before leaves no pair open in the pause gate") {
    if (!fs::is_regular_file(randomMover())) {
        MESSAGE("random mover not available, skipped");
        return;
    }

    const auto dir = fs::temp_directory_path() / "fcg-tour-runner-lone";
    fcg::test::removeAll(dir);
    auto state = TournamentState::create(dir, spec(Format::Match, 2, 1, 2));

    // Game 1 of the only encounter, as if played before a stop; the runner plays game 2 alone.
    const auto first = state->claimNext();
    REQUIRE(first);
    fastchess::MatchData data(chess::constants::STARTPOS);
    data.players     = {fastchess::MatchData::PlayerInfo(first->white, chess::GameResult::DRAW),
                        fastchess::MatchData::PlayerInfo(first->black, chess::GameResult::DRAW)};
    data.termination = fastchess::MatchTermination::NORMAL;
    data.duration    = "00:00:01";
    state->complete(*first, data);

    CHECK(play(*state).empty());
    CHECK(state->finished());
    // "Stop when idle" waits for open pairs: one left open would never let it stop.
    CHECK(fastchess::observer::PauseGate::instance().openPairs() == 0);
}

#ifndef _WIN32
TEST_CASE("runner: an engine that fails to start once is tried again, and the tournament goes on") {
    if (!fs::is_regular_file(randomMover())) {
        MESSAGE("random mover not available, skipped");
        return;
    }

    const auto dir = fs::temp_directory_path() / "fcg-tour-runner-retry";
    fcg::test::removeAll(dir);
    fs::create_directories(dir);

    // Exits at once the first time it is started, then is the random mover.
    const auto script = dir / "flaky.sh";
    {
        std::ofstream out(script);
        out << "#!/bin/sh\nif [ ! -e \"" << (dir / "started").string() << "\" ]; then touch \""
            << (dir / "started").string() << "\"; exit 1; fi\nexec \"" << randomMover() << "\"\n";
    }
    fs::permissions(script, fs::perms::owner_all);

    auto s                       = spec(Format::Match, 2, 1, 2);
    s.conditions.concurrency     = 1;
    s.participants[1].engine.cmd = script.string();
    auto state                   = TournamentState::create(dir / "t", s);
    CHECK(play(*state).empty());
    CHECK_FALSE(fastchess::atomic::abnormal_termination);
    CHECK(state->finished());
    CHECK(state->results().size() == 2u);
}

TEST_CASE("runner: a game whose engine fails to start is given up quietly once its participant is withdrawn") {
    if (!fs::is_regular_file(randomMover())) {
        MESSAGE("random mover not available, skipped");
        return;
    }

    const auto dir = fs::temp_directory_path() / "fcg-tour-runner-withdrawn";
    fcg::test::removeAll(dir);
    fs::create_directories(dir);

    // Never starts; tells that it was tried.
    const auto started = dir / "started";
    const auto script  = dir / "broken.sh";
    {
        std::ofstream out(script);
        out << "#!/bin/sh\ntouch \"" << started.string() << "\"\nexit 1\n";
    }
    fs::permissions(script, fs::perms::owner_all);

    auto s                       = spec(Format::RoundRobin, 3, 1);
    s.conditions.concurrency     = 1;
    s.participants[2].engine.cmd = script.string();
    auto state                   = TournamentState::create(dir / "t", s);

    // Withdrawn during the pause before its engine is tried again.
    std::thread withdraw([&] {
        while (!fs::exists(started)) std::this_thread::sleep_for(10ms);
        Edit edit;
        edit.kind        = Edit::Kind::Withdraw;
        edit.participant = 2;
        state->applyEdit(edit);
    });
    const auto begun = std::chrono::steady_clock::now();
    const auto error = play(*state);
    withdraw.join();

    CHECK(error.empty());
    CHECK_FALSE(fastchess::atomic::abnormal_termination);
    CHECK(state->finished());
    CHECK(state->results().size() == 2u);  // the games of 0 and 1
    CHECK(std::chrono::steady_clock::now() - begun < fastchess::BaseTournament::ENGINE_START_RETRY_PAUSE);
}

TEST_CASE("runner: a pause holds the next try of an engine that failed to start, without using it up") {
    if (!fs::is_regular_file(randomMover())) {
        MESSAGE("random mover not available, skipped");
        return;
    }

    const auto dir = fs::temp_directory_path() / "fcg-tour-runner-retry-pause";
    fcg::test::removeAll(dir);
    fs::create_directories(dir);

    // Exits at once the first time it is started, then is the random mover.
    const auto started = dir / "started";
    const auto script  = dir / "flaky.sh";
    {
        std::ofstream out(script);
        out << "#!/bin/sh\nif [ ! -e \"" << started.string() << "\" ]; then touch \"" << started.string()
            << "\"; exit 1; fi\nexec \"" << randomMover() << "\"\n";
    }
    fs::permissions(script, fs::perms::owner_all);

    auto s                       = spec(Format::Match, 2, 1, 2);
    s.conditions.concurrency     = 1;
    s.participants[1].engine.cmd = script.string();
    auto state                   = TournamentState::create(dir / "t", s);

    // Paused while the engine waits for its next try: nothing is played during the pause, the try comes after it.
    // The game waiting for the try is set aside, so it does not count as running meanwhile (a paused tournament
    // shows no game finishing); claimed again for the try, once resumed, it counts again.
    constexpr auto held = 3s;
    std::atomic_int running_paused{-1}, running_resumed{-1};
    std::thread pauser([&] {
        auto& gate             = fastchess::observer::PauseGate::instance();
        const auto waitRunning = [&](int n, std::chrono::milliseconds within) {
            for (auto waited = 0ms; waited < within && gate.running() != n; waited += 10ms)
                std::this_thread::sleep_for(10ms);
            return gate.running();
        };
        while (!fs::exists(started)) std::this_thread::sleep_for(10ms);
        gate.setPaused(true);
        running_paused = waitRunning(0, 2s);
        std::this_thread::sleep_for(held);
        CHECK(state->results().empty());
        gate.setPaused(false);
        running_resumed = waitRunning(1, StartFailures::RETRY_PAUSE + 5s);
    });
    const auto begun = std::chrono::steady_clock::now();
    const auto error = play(*state);
    pauser.join();

    CHECK(error.empty());
    CHECK_FALSE(fastchess::atomic::abnormal_termination);
    CHECK(state->finished());
    CHECK(state->results().size() == 2u);
    CHECK(std::chrono::steady_clock::now() - begun >= fastchess::BaseTournament::ENGINE_START_RETRY_PAUSE + held);
    CHECK(running_paused.load() == 0);
    CHECK(running_resumed.load() == 1);
    CHECK(fastchess::observer::PauseGate::instance().running() == 0);
}

TEST_CASE("runner: \"stop when idle\" gives up at once a game whose engine waits for its next try") {
    if (!fs::is_regular_file(randomMover())) {
        MESSAGE("random mover not available, skipped");
        return;
    }

    // The stop comes while the engine waits for its next try, or before its first failure is known.
    std::string before_exit;
    SUBCASE("after its first failure") {}
    SUBCASE("before its first failure") { before_exit = "sleep 1\n"; }

    const auto dir = fs::temp_directory_path() / "fcg-tour-runner-retry-idle";
    fcg::test::removeAll(dir);
    fs::create_directories(dir);

    // Never starts; tells that it was tried.
    const auto started = dir / "started";
    const auto script  = dir / "broken.sh";
    {
        std::ofstream out(script);
        out << "#!/bin/sh\ntouch \"" << started.string() << "\"\n" << before_exit << "exit 1\n";
    }
    fs::permissions(script, fs::perms::owner_all);

    auto s                       = spec(Format::Match, 2, 1, 2);
    s.conditions.concurrency     = 1;
    s.participants[1].engine.cmd = script.string();
    auto state                   = TournamentState::create(dir / "t", s);

    // As the GUI does: stops once no game runs.
    std::thread stopper([&] {
        while (!fs::exists(started)) std::this_thread::sleep_for(10ms);
        auto& gate = fastchess::observer::PauseGate::instance();
        gate.stopWhenIdle();
        while (gate.running() > 0) std::this_thread::sleep_for(10ms);
        fastchess::atomic::stop = true;
    });
    const auto begun = std::chrono::steady_clock::now();
    const auto error = play(*state);
    stopper.join();

    CHECK(error.empty());
    CHECK_FALSE(fastchess::atomic::abnormal_termination);
    CHECK(state->results().empty());
    // The game did not begin its pair: left open, a later pause would let its games through.
    CHECK(fastchess::observer::PauseGate::instance().openPairs() == 0);
    CHECK(std::chrono::steady_clock::now() - begun < fastchess::BaseTournament::ENGINE_START_RETRY_PAUSE);
}

TEST_CASE("runner: an engine whose game was given up while it failed to start is started anew for its next game") {
    if (!fs::is_regular_file(randomMover())) {
        MESSAGE("random mover not available, skipped");
        return;
    }

    const auto dir = fs::temp_directory_path() / "fcg-tour-runner-retry-anew";
    fcg::test::removeAll(dir);
    fs::create_directories(dir);

    // Fails to start the first time, slowly enough for the game to be given up at its first failure; then is the
    // random mover.
    const auto started = dir / "started";
    const auto script  = dir / "flaky.sh";
    {
        std::ofstream out(script);
        out << "#!/bin/sh\nif [ ! -e \"" << started.string() << "\" ]; then touch \"" << started.string()
            << "\"; sleep 1; exit 1; fi\nexec \"" << randomMover() << "\"\n";
    }
    fs::permissions(script, fs::perms::owner_all);

    auto s                       = spec(Format::Match, 2, 1, 2);
    s.conditions.concurrency     = 1;
    s.participants[1].engine.cmd = script.string();
    auto state                   = TournamentState::create(dir / "t", s);

    // "Stop when idle" gives the game up; a resume then cancels it, and the games are played.
    std::thread resumer([&] {
        while (!fs::exists(started)) std::this_thread::sleep_for(10ms);
        auto& gate = fastchess::observer::PauseGate::instance();
        gate.stopWhenIdle();
        std::this_thread::sleep_for(2s);
        gate.setPaused(false);
    });
    const auto error = play(*state);
    resumer.join();

    CHECK(error.empty());
    CHECK(state->finished());
    REQUIRE(state->results().size() == 2u);
    // Not lost at once by disconnection to the process that never started.
    for (const auto& r : state->results()) CHECK(r.termination != fastchess::MatchTermination::DISCONNECT);
}

TEST_CASE("runner: a round robin of more engines than games at a time starts each engine once") {
    if (!fs::is_regular_file(randomMover())) {
        MESSAGE("random mover not available, skipped");
        return;
    }

    const auto dir = fs::temp_directory_path() / "fcg-tour-runner-starts";
    fcg::test::removeAll(dir);
    fs::create_directories(dir);

    // The random mover, writing a line to `starts` each time it is started.
    const auto starts = dir / "starts";
    const auto script = dir / "counted.sh";
    {
        std::ofstream out(script);
        out << "#!/bin/sh\necho started >> \"" << starts.string() << "\"\nexec \"" << randomMover() << "\"\n";
    }
    fs::permissions(script, fs::perms::owner_all);

    auto s                   = spec(Format::RoundRobin, 7, 1);
    s.conditions.concurrency = 1;
    for (auto& p : s.participants) p.engine.cmd = script.string();
    auto state = TournamentState::create(dir / "t", s);
    CHECK(play(*state).empty());
    CHECK(state->results().size() == 42u);

    std::ifstream in(starts);
    std::size_t lines = 0;
    for (std::string line; std::getline(in, line);) ++lines;
    CHECK(lines == 7u);
}

TEST_CASE("runner: an engine that cannot start has its games set aside; the tournament stops once only they are left") {
    if (!fs::is_regular_file(randomMover())) {
        MESSAGE("random mover not available, skipped");
        return;
    }

    const auto dir = fs::temp_directory_path() / "fcg-tour-runner-set-aside";
    fs::remove_all(dir);
    fs::create_directories(dir);

    auto s                       = spec(Format::RoundRobin, 3, 1);
    s.conditions.concurrency     = 2;
    s.participants[2].engine.cmd = (dir / "no-such-engine").string();
    auto state                   = TournamentState::create(dir / "t", s);
    state->startFailures().setWaits(200ms, 1h);

    StartEvents events;
    const auto begun = std::chrono::steady_clock::now();
    const auto error = play(*state, 0, &events);

    CHECK(error.empty());
    CHECK_FALSE(fastchess::atomic::abnormal_termination);
    CHECK_FALSE(state->finished());
    CHECK(state->startFailures().stalled());
    // The games of the two others are played, those of the third set aside.
    REQUIRE(state->results().size() == 2u);
    for (const auto& r : state->results()) CHECK((r.white != 2 && r.black != 2));
    // Its tries, then one last try once nothing else was left: an hour was not waited.
    CHECK(std::chrono::steady_clock::now() - begun < 30s);
    const auto engines = state->startFailures().engines();
    REQUIRE(engines.size() == 1u);
    CHECK(engines[0].participant == 2);
    CHECK(engines[0].name == "random2");
    CHECK(engines[0].failed);
    CHECK(engines[0].tries == StartFailures::TRIES + 1);
    CHECK_FALSE(engines[0].error.empty());
    // Its engine log names the program and the error.
    REQUIRE(fs::is_regular_file(engines[0].log));
    const auto log = readFile(engines[0].log);
    CHECK(log.find("start of random2") != std::string::npos);
    CHECK(log.find("no-such-engine") != std::string::npos);
    CHECK(log.find("Error: " + engines[0].error) != std::string::npos);

    using Kind = StartFailureEvent::Kind;
    CHECK(events.count(Kind::Retry) == StartFailures::TRIES - 1);
    CHECK(events.count(Kind::SetAside) == 1u);
    CHECK(events.count(Kind::StillFailing) == 1u);
    CHECK(events.count(Kind::Stalled) == 1u);
    CHECK(events.kinds.back() == Kind::Stalled);
    // No pair waits for a game of it: "stop when idle" would not wait for them.
    CHECK(fastchess::observer::PauseGate::instance().openPairs() == 0u);

    // A resume tries it anew.
    state.reset();
    state = TournamentState::open(dir / "t");
    CHECK(state->startFailures().empty());
}

TEST_CASE("runner: an engine set aside is tried again when asked, and its games are played once it starts") {
    if (!fs::is_regular_file(randomMover())) {
        MESSAGE("random mover not available, skipped");
        return;
    }

    const auto dir = fs::temp_directory_path() / "fcg-tour-runner-back";
    fs::remove_all(dir);
    fs::create_directories(dir);

    // Exits at once while `broken` exists, then is the random mover.
    const auto broken = dir / "broken";
    const auto script = dir / "flaky.sh";
    {
        std::ofstream out(script);
        out << "#!/bin/sh\nif [ -e \"" << broken.string() << "\" ]; then exit 1; fi\nexec \"" << randomMover()
            << "\"\n";
    }
    fs::permissions(script, fs::perms::owner_all);
    std::ofstream(broken).put('x');

    auto s                       = spec(Format::RoundRobin, 3, 1);
    s.conditions.concurrency     = 2;
    s.participants[2].engine.cmd = script.string();
    auto state                   = TournamentState::create(dir / "t", s);
    state->startFailures().setWaits(100ms, 1h);

    // Repaired as soon as it is set aside, then tried again at once, as with Try again.
    StartEvents events;
    events.hook = [&](const StartFailureEvent& event) {
        if (event.kind != StartFailureEvent::Kind::SetAside) return;
        fs::remove(broken);
        CHECK(state->startFailures().tryNow(2, StartFailures::Clock::now()));
    };
    const auto error = play(*state, 0, &events);

    CHECK(error.empty());
    CHECK(state->finished());
    CHECK(state->results().size() == 6u);
    CHECK(state->startFailures().empty());
    CHECK_FALSE(state->startFailures().stalled());
    CHECK(events.count(StartFailureEvent::Kind::SetAside) == 1u);
    // Back once, or twice: with two games at a time, the other game may have started the engine just before the
    // repair, and that start failed too (a second failure, mended at its first try).
    const auto back = events.count(StartFailureEvent::Kind::Started);
    CHECK(back >= 1u);
    CHECK(back <= 2u);
}

TEST_CASE("runner: set to, an engine that cannot start stops the tournament once its tries are used up") {
    if (!fs::is_regular_file(randomMover())) {
        MESSAGE("random mover not available, skipped");
        return;
    }

    const auto dir = fs::temp_directory_path() / "fcg-tour-runner-stop-at-once";
    fs::remove_all(dir);
    fs::create_directories(dir);

    auto s                       = spec(Format::RoundRobin, 3, 1);
    s.conditions.concurrency     = 1;
    s.stop_on_start_failure      = true;
    s.participants[2].engine.cmd = (dir / "no-such-engine").string();
    auto state                   = TournamentState::create(dir / "t", s);
    state->startFailures().setWaits(100ms, 1h);

    StartEvents events;
    const auto error = play(*state, 0, &events);

    CHECK(error.find("random2 cannot start: ") == 0);
    CHECK(fastchess::atomic::abnormal_termination);
    CHECK_FALSE(state->finished());
    CHECK_FALSE(state->startFailures().stalled());
    CHECK(events.count(StartFailureEvent::Kind::Retry) == StartFailures::TRIES - 1);
    CHECK(events.count(StartFailureEvent::Kind::Stopped) == 1u);
    CHECK(events.count(StartFailureEvent::Kind::SetAside) == 0u);

    // Kept in tournament.json.
    state.reset();
    CHECK(TournamentState::open(dir / "t")->spec().stop_on_start_failure);
}
#endif

TEST_CASE("engine start: an engine slow to start fails in the usual time, and starts within its own timeout") {
    if (!fs::is_regular_file(randomMover())) {
        MESSAGE("random mover not available, skipped");
        return;
    }

    // The usual timeouts, short for the test: 1.5 s for uciok and for the isready of a new game, enough for an engine
    // to start on a machine busy with other tests.
    fastchess::atomic::stop                              = false;
    fastchess::config::TournamentConfig                  = std::make_unique<fastchess::config::Tournament>();
    fastchess::config::TournamentConfig->startup_time    = 1500ms;
    fastchess::config::TournamentConfig->ucinewgame_time = 1500ms;

    fastchess::EngineConfiguration config;
    config.name            = "slow";
    config.cmd             = randomMover();
    auto timed             = config;
    timed.start_timeout_ms = 10000;

    // uciok after 3 s.
    setEnv("FCG_MOCK_SLOW_UCIOK", "3000");
    {
        fastchess::engine::UciEngine engine(config, false);
        const auto started = engine.start(std::nullopt);
        REQUIRE_FALSE(started);
        CHECK(started.error().find("uciok") != std::string::npos);
    }
    {
        fastchess::engine::UciEngine engine(timed, false);
        CHECK(engine.start(std::nullopt));
    }
    setEnv("FCG_MOCK_SLOW_UCIOK", nullptr);

    // readyok after 3 s: the isready of a new game, once the options are set.
    setEnv("FCG_MOCK_SLOW_READY", "3000");
    {
        fastchess::engine::UciEngine engine(config, false);
        REQUIRE(engine.start(std::nullopt));
        CHECK_FALSE(engine.refreshUci());
    }
    {
        fastchess::engine::UciEngine engine(timed, false);
        REQUIRE(engine.start(std::nullopt));
        CHECK(engine.refreshUci());
    }
    setEnv("FCG_MOCK_SLOW_READY", nullptr);
}

TEST_CASE("runner: the start timeout of a participant reaches its engine, and is kept in tournament.json") {
    if (!fs::is_regular_file(randomMover())) {
        MESSAGE("random mover not available, skipped");
        return;
    }

    const auto dir = fs::temp_directory_path() / "fcg-tour-runner-start-timeout";
    fcg::test::removeAll(dir);
    fs::create_directories(dir);

    // Both engines answer uciok after 1.5 s, beyond the tournament's 500 ms but within their own 5 s.
    auto s                                    = spec(Format::Match, 2, 1, 2);
    s.conditions.concurrency                  = 1;
    s.conditions.startup_time                 = 500ms;
    s.participants[0].engine.start_timeout_ms = 5000;
    s.participants[1].engine.start_timeout_ms = 5000;
    {
        auto state = TournamentState::create(dir / "t", s);
        const ScopedEnv slow_uciok("FCG_MOCK_SLOW_UCIOK", "1500");
        const auto error = play(*state);
        setEnv("FCG_MOCK_SLOW_UCIOK", nullptr);
        CHECK(error.empty());
        CHECK_FALSE(fastchess::atomic::abnormal_termination);
        CHECK(state->results().size() == 2u);
    }

    const auto reopened = TournamentState::open(dir / "t", true);
    CHECK(reopened->spec().participants[1].engine.start_timeout_ms == 5000);

    // Written only when set.
    CHECK_FALSE(nlohmann::json(fastchess::EngineConfiguration{}).contains("start_timeout_ms"));
}

TEST_CASE("runner: engine logs, of every game when asked, with both directions of both engines") {
    if (!fs::is_regular_file(randomMover())) {
        MESSAGE("random mover not available, skipped");
        return;
    }

    const auto dir = fs::temp_directory_path() / "fcg-tour-runner-logs";
    fcg::test::removeAll(dir);
    auto s           = spec(Format::Match, 2, 1, 4);
    s.log_every_game = true;
    auto state       = TournamentState::create(dir, s);
    CHECK(play(*state).empty());
    REQUIRE(state->results().size() == 4u);

    for (uint64_t n = 1; n <= 4; ++n) {
        std::ifstream in(engineLogPath(dir, n), std::ios::binary);
        const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        CHECK(text.find(fmt::format("engine log, game {}", n)) != std::string::npos);
        CHECK(text.find("W> ucinewgame") != std::string::npos);
        CHECK(text.find("B> go ") != std::string::npos);
        CHECK(text.find("W< bestmove ") != std::string::npos);
    }
}

TEST_CASE("runner: engine logs keep the engines' error output, marked apart, even more than a pipe holds") {
    if (!fs::is_regular_file(randomMover())) {
        MESSAGE("random mover not available, skipped");
        return;
    }

    const auto dir = fs::temp_directory_path() / "fcg-tour-runner-stderr";
    fcg::test::removeAll(dir);
    auto s           = spec(Format::Match, 2, 1, 2);
    s.log_every_game = true;
    auto state       = TournamentState::create(dir, s);

    const ScopedEnv stderr_text("FCG_MOCK_STDERR", "on stderr:");
    // About 100 KB on each engine's error output before it answers "uci", more than a pipe holds (64 KB on Linux,
    // 4 KB on Windows), in few enough lines that both engines' fit in the first lines of the log: the middle of a
    // long game's log is left out.
    const ScopedEnv stderr_flood("FCG_MOCK_STDERR_FLOOD", "100");
    const auto error = play(*state);
    setEnv("FCG_MOCK_STDERR", nullptr);
    setEnv("FCG_MOCK_STDERR_FLOOD", nullptr);

    CHECK(error.empty());
    REQUIRE(state->results().size() == 2u);

    // Both engines started for the first game.
    const auto text = readFile(engineLogPath(dir, 1));
    CHECK(text.find("! read from its error output") != std::string::npos);
    CHECK(text.find("W! flood ...") != std::string::npos);
    CHECK(text.find("B! flood ...") != std::string::npos);
    // None lost.
    CHECK(countOf(text, "W! flood ...") == 100u);
    CHECK(countOf(text, "B! flood ...") == 100u);
    CHECK(text.find("W! on stderr: ") != std::string::npos);
    CHECK(text.find("B! on stderr: ") != std::string::npos);
    CHECK(text.find("< on stderr: ") == std::string::npos);
    CHECK(text.find("W< bestmove ") != std::string::npos);
}

TEST_CASE("runner: an engine's last words on its error output, before it ends, are all in the engine log") {
    if (!fs::is_regular_file(randomMover())) {
        MESSAGE("random mover not available, skipped");
        return;
    }

    const auto dir = fs::temp_directory_path() / "fcg-tour-runner-last-words";
    fcg::test::removeAll(dir);
    auto s           = spec(Format::Match, 2, 1, 1);
    s.log_every_game = true;
    auto state       = TournamentState::create(dir, s);

    // White's engine writes about 50 KB on its error output at its first move, at once, and ends: its end is seen
    // when most of it is still to read.
    const ScopedEnv stderr_crash("FCG_MOCK_STDERR_CRASH", "50");
    (void)play(*state);
    setEnv("FCG_MOCK_STDERR_CRASH", nullptr);

    REQUIRE_FALSE(state->results().empty());
    const auto text = readFile(engineLogPath(dir, 1));
    CHECK(text.find("W< info string crashing") != std::string::npos);
    CHECK(countOf(text, "W! crash report ") == 50u);
    CHECK(text.find("W! crash report 50/50 ") != std::string::npos);
}

namespace {

// The random mover, started with `variable` set to `value` in its environment, its error output read into `errors`.
struct MockProcess {
    MockProcess(const char* variable, const char* value) {
        fastchess::engine::process::capture_stderr = true;
        fastchess::atomic::stop                    = false;  // left set by the games played before
        process.setErrorLineCallback([this](const std::string& line) { errors.push_back(line); });
        setEnv(variable, value);
        started = process.init(fs::path(randomMover()).parent_path().string(), randomMover(), "", "mock").code ==
                  fastchess::engine::process::Status::OK;
        setEnv(variable, nullptr);
        process.setupRead();
    }
    // Ended at once, rather than after the minute an engine is given to end.
    ~MockProcess() {
        if (started) (void)process.writeInput("quit\n");
    }
    MockProcess(const MockProcess&)            = delete;
    MockProcess& operator=(const MockProcess&) = delete;

    fastchess::engine::process::Process process;
    std::vector<std::string> errors;
    bool started = false;
};

}  // namespace

TEST_CASE("engine process: what an engine wrote on its error output before it ended is read before its end") {
    if (!fs::is_regular_file(randomMover())) {
        MESSAGE("random mover not available, skipped");
        return;
    }
    using fastchess::engine::process::Status;

    // About 50 KB on its error output at once, then the engine ends, all before anything is read: its end (that
    // of its output) and its last words are there together.
    MockProcess mock("FCG_MOCK_STDERR_CRASH", "50");
    REQUIRE(mock.started);
    CHECK(mock.process.writeInput("go\n").code == Status::OK);
    std::this_thread::sleep_for(500ms);

    std::vector<fastchess::engine::process::Line> lines;
    const auto begun = std::chrono::steady_clock::now();
    CHECK(mock.process.readOutput(lines, "bestmove", 5000ms).code == Status::ERR);
    CHECK(std::chrono::steady_clock::now() - begun < 2s);
    REQUIRE(mock.errors.size() == 50u);
    CHECK(mock.errors.front().rfind("crash report 1/50 ", 0) == 0);
    CHECK(mock.errors.back().rfind("crash report 50/50 ", 0) == 0);
    CHECK(std::count_if(lines.begin(), lines.end(),
                        [](const auto& line) { return line.std == fastchess::engine::process::Standard::ERR; }) == 50);
}

TEST_CASE("engine process: what an engine wrote on its error output before the line awaited comes with it") {
    if (!fs::is_regular_file(randomMover())) {
        MESSAGE("random mover not available, skipped");
        return;
    }
    using fastchess::engine::process::Status;

    // "on stderr: <move> ..." longer than a read takes at once, then its bestmove, all before anything is read:
    // the read ends on the bestmove, which may be the last move of a game, and the engine's next read is in the
    // next game.
    const ScopedEnv stderr_pad("FCG_MOCK_STDERR_PAD", "6000");
    MockProcess mock("FCG_MOCK_STDERR", "on stderr:");
    setEnv("FCG_MOCK_STDERR_PAD", nullptr);
    REQUIRE(mock.started);
    CHECK(mock.process.writeInput("go\n").code == Status::OK);
    std::this_thread::sleep_for(500ms);

    std::vector<fastchess::engine::process::Line> lines;
    REQUIRE(mock.process.readOutput(lines, "bestmove", 5000ms).code == Status::OK);
    REQUIRE(mock.errors.size() == 1u);
    CHECK(mock.errors.front().rfind("on stderr: ", 0) == 0);
    CHECK(mock.errors.front().size() > 6000u);
}

TEST_CASE("engine cache: the idle entries used the longest ago make room; retired ones go at once") {
    struct Engine {
        explicit Engine(int* alive) : alive_(alive) { ++*alive_; }
        ~Engine() { --*alive_; }
        int* alive_;
    };
    int alive = 0;
    fastchess::util::CachePool<Engine, std::string> cache(3);

    const auto use = [&](const std::string& name) {
        auto it = cache.getEntry(name, &alive);
        fastchess::util::ScopeGuard guard(&*it);
    };
    use("a");
    use("b");
    use("c");
    CHECK(alive == 3);
    use("a");  // reused, and now the most recent
    use("d");  // b goes
    CHECK(alive == 3);
    use("a");
    use("c");
    CHECK(alive == 3);
    use("b");  // d goes, a and c stay
    CHECK(alive == 3);

    // Entries in use are never taken away, even past the limit.
    {
        auto e1 = cache.getEntry("e", &alive);
        auto e2 = cache.getEntry("e", &alive);
        auto e3 = cache.getEntry("e", &alive);
        auto e4 = cache.getEntry("e", &alive);
        CHECK(alive == 4);
        fastchess::util::ScopeGuard g1(&*e1), g2(&*e2), g3(&*e3), g4(&*e4);
    }

    // Handed over to be destroyed outside the pool's lock.
    auto retired = cache.evictIdle([](const std::string& name) { return name == "e"; });
    CHECK(alive == 4);
    retired.clear();
    CHECK(alive == 0);
}

TEST_CASE("engine cache: one idle process per engine left in moderate fields, a cap in big ones") {
    using fastchess::BaseTournament;
    constexpr auto cap = BaseTournament::MAX_IDLE_ENGINES;

    // A round robin of 10 at concurrency 1: the two playing, and every engine kept for its next game.
    CHECK(BaseTournament::engineCacheSize(10, 1, 1) == 12u);
    // At concurrency 8, never fewer idle processes than in 0.4.11 (two per game).
    CHECK(BaseTournament::engineCacheSize(10, 8, 1) == 32u);
    // Hundreds of engines: the cap.
    CHECK(BaseTournament::engineCacheSize(500, 1, 1) == 2 + cap);
    CHECK(BaseTournament::engineCacheSize(500, 4, 1) == 8 + cap);
    // With affinity, a cache per game thread shares the cap with the others.
    CHECK(BaseTournament::engineCacheSize(10, 1, 4) == 2 + cap / 4);
    CHECK(BaseTournament::engineCacheSize(500, 1, 64) == 4u);
    CHECK(BaseTournament::engineCacheSize(0, 0, 0) == 4u);

    // A new size applies from the next entry made.
    struct Engine {
        explicit Engine(int* alive) : alive_(alive) { ++*alive_; }
        ~Engine() { --*alive_; }
        int* alive_;
    };
    int alive = 0;
    fastchess::util::CachePool<Engine, std::string> cache(2);
    const auto use = [&](const std::string& name) {
        auto it = cache.getEntry(name, &alive);
        fastchess::util::ScopeGuard guard(&*it);
    };
    use("a");
    use("b");
    use("c");
    CHECK(alive == 2);
    cache.setMaxSize(3);
    use("a");
    CHECK(alive == 3);
    cache.setMaxSize(1);
    CHECK(alive == 3);
    use("d");
    CHECK(alive == 1);
}

TEST_CASE("engine log: the first and the last lines of a long game; which endings keep it") {
    EngineLog log;
    log.start();
    const auto total = EngineLog::HEAD_LINES + EngineLog::TAIL_LINES + 10;
    for (std::size_t i = 0; i < total; ++i) {
        log.add(chess::Color::WHITE, i % 2 == 0 ? EngineLog::Stream::Input : EngineLog::Stream::Output,
                fmt::format("line {}", i));
    }
    fastchess::MatchData data("startpos");
    const auto text = log.text(7, data);
    CHECK(text.find("W> line 0\n") != std::string::npos);
    CHECK(text.find("... 10 lines left out ...") != std::string::npos);
    CHECK(text.find(fmt::format("line {}\n", EngineLog::HEAD_LINES + 5)) == std::string::npos);
    CHECK(text.find(fmt::format("line {}\n", total - 1)) != std::string::npos);

    CHECK(endsBadly(fastchess::MatchTermination::TIMEOUT));
    CHECK(endsBadly(fastchess::MatchTermination::DISCONNECT));
    CHECK(endsBadly(fastchess::MatchTermination::ILLEGAL_MOVE));
    CHECK_FALSE(endsBadly(fastchess::MatchTermination::NORMAL));
    CHECK_FALSE(endsBadly(fastchess::MatchTermination::ADJUDICATION));
}

TEST_CASE("engine log: each engine keeps its start, whatever the other prints first; merged in the order of the game") {
    EngineLog log;
    log.start();
    // Black's engine floods its error output before White's has started; then the game is long enough to drop lines
    // from the middle.
    for (std::size_t i = 0; i < EngineLog::HEAD_LINES + 10; ++i) {
        log.add(chess::Color::BLACK, EngineLog::Stream::Error, fmt::format("flood {}", i));
    }
    log.add(chess::Color::WHITE, EngineLog::Stream::Input, "uci");
    log.add(chess::Color::WHITE, EngineLog::Stream::Output, "id name White");
    log.add(chess::Color::WHITE, EngineLog::Stream::Input, "position startpos");
    for (std::size_t i = 0; i < EngineLog::TAIL_LINES; ++i) {
        log.add(chess::Color::BLACK, EngineLog::Stream::Output, fmt::format("late {}", i));
    }
    // White's head is not full: its lines go there, even after the tail started dropping lines.
    log.add(chess::Color::WHITE, EngineLog::Stream::Output, "bestmove e2e4");
    log.add(chess::Color::BLACK, EngineLog::Stream::Output, "the end");

    fastchess::MatchData data("startpos");
    const auto text = log.text(1, data);
    const auto at   = [&](const std::string& s) { return text.find(s); };
    // Black's start, the flood lines past its head left out, White's start, then the end of the game.
    REQUIRE(at("B! flood 0\n") != std::string::npos);
    CHECK(at(fmt::format("B! flood {}\n", EngineLog::HEAD_LINES - 1)) != std::string::npos);
    CHECK(at(fmt::format("B! flood {}\n", EngineLog::HEAD_LINES)) == std::string::npos);
    CHECK(at("B! flood 0\n") < at("... 10 lines left out ..."));
    CHECK(at("... 10 lines left out ...") < at("W> uci\n"));
    CHECK(at("W> uci\n") < at("W< id name White\n"));
    CHECK(at("W< id name White\n") < at("W> position startpos\n"));
    // The tail dropped Black's first late line to make room for its last line; White's went to its head.
    CHECK(at("W> position startpos\n") < at("... 1 line left out ..."));
    CHECK(at("B< late 0\n") == std::string::npos);
    CHECK(at("... 1 line left out ...") < at("B< late 1\n"));
    CHECK(at(fmt::format("B< late {}\n", EngineLog::TAIL_LINES - 1)) < at("W< bestmove e2e4\n"));
    CHECK(at("W< bestmove e2e4\n") < at("B< the end\n"));
}

TEST_CASE("engine log: a quiet engine's lines deep in the game are left out with the chatty one's around them") {
    EngineLog log;
    log.start();
    log.add(chess::Color::BLACK, EngineLog::Stream::Input, "uci");
    log.add(chess::Color::BLACK, EngineLog::Stream::Output, "uciok");
    // White's engine is chatty, Black's says a line now and then: its head is far from full at the end.
    const std::size_t total = EngineLog::TAIL_LINES * 3;
    for (std::size_t i = 0; i < total; ++i) {
        log.add(chess::Color::WHITE, EngineLog::Stream::Output, fmt::format("info {}", i));
        if (i % 100 == 99) log.add(chess::Color::BLACK, EngineLog::Stream::Output, fmt::format("bestmove {}", i));
    }

    fastchess::MatchData data("startpos");
    const auto text  = log.text(1, data);
    std::size_t gaps = 0;
    for (auto at = text.find("left out"); at != std::string::npos; at = text.find("left out", at + 1)) ++gaps;
    // The heads up to White's head being full, Black's lines while the tail took its first lines (the start), then
    // the end of the game: not a gap between every line of Black's.
    CHECK(gaps <= 3);
    CHECK(text.find("B> uci\n") < text.find("left out"));
    CHECK(text.find("B< bestmove 299\n") < text.find("left out"));
    CHECK(text.find("B< bestmove 999\n") == std::string::npos);
    CHECK(text.find(fmt::format("B< bestmove {}\n", total / 2 - 1)) == std::string::npos);
    CHECK(text.find(fmt::format("B< bestmove {}\n", total - 1)) != std::string::npos);
    CHECK(text.find(fmt::format("W< info {}\n", total - 1)) != std::string::npos);
}

#ifndef _WIN32
TEST_CASE("runner: a game the operator ends while it is played counts with their result; the next game plays") {
    if (!fs::is_regular_file(randomMover())) {
        MESSAGE("random mover not available, skipped");
        return;
    }

    const auto dir = fs::temp_directory_path() / "fcg-tour-runner-end";
    fs::remove_all(dir);
    auto s                   = spec(Format::Match, 2, 1, 2);
    s.conditions.concurrency = 1;
    auto state               = TournamentState::create(dir, s);

    // The processes of the game being played, and who is to move, as the GUI's observer knows them.
    struct Watch : fastchess::observer::GameObserver {
        std::mutex mutex;
        std::size_t game = 0;
        int64_t pids[2]  = {0, 0};
        int moves        = 0;
        chess::Color stm = chess::Color::WHITE;
        void onGameStart(const fastchess::observer::GameStart& info) override {
            std::lock_guard<std::mutex> lock(mutex);
            game  = info.game_id;
            moves = 0;
        }
        void onEngineProcesses(int, int64_t white, int64_t black) override {
            std::lock_guard<std::mutex> lock(mutex);
            pids[0] = white;
            pids[1] = black;
        }
        void onMove(int, chess::Color mover, const fastchess::MoveData&, const std::string&, int64_t,
                    int64_t) override {
            std::lock_guard<std::mutex> lock(mutex);
            ++moves;
            stm = ~mover;
        }
    } watch;

    // A few moves into the first game: a draw, asked for, and the engine on move stopped as the GUI does.
    const ScopedEnv move_ms("FCG_MOCK_MOVE_MS", "20");
    bool asked = false;
    std::thread ender([&] {
        for (int i = 0; i < 2000; ++i) {
            {
                std::lock_guard<std::mutex> lock(watch.mutex);
                if (watch.game == 1 && watch.moves >= 6) {
                    asked = state->requestEnd(0, "1/2-1/2", "a test");
                    if (asked)
                        ::kill(static_cast<pid_t>(watch.pids[watch.stm == chess::Color::WHITE ? 0 : 1]), SIGKILL);
                    return;
                }
            }
            std::this_thread::sleep_for(5ms);
        }
    });
    const auto error = play(*state, 0, nullptr, &watch);
    ender.join();
    setEnv("FCG_MOCK_MOVE_MS", nullptr);

    CHECK(error.empty());
    REQUIRE(asked);
    const auto results = state->results();
    REQUIRE(results.size() == 2);
    const auto first = state->resultOf(0);
    REQUIRE(first);
    CHECK(first->result == "1/2-1/2");
    CHECK(first->termination == fastchess::MatchTermination::ADJUDICATION);
    REQUIRE(first->set);
    CHECK(first->set->played_result == "*");
    CHECK(first->set->why == "a test");
    // The other game, played by the engine started anew, ends as games do.
    const auto second = state->resultOf(1);
    REQUIRE(second);
    CHECK_FALSE(second->set);
    CHECK(second->termination != fastchess::MatchTermination::DISCONNECT);

    // Its text: the result in the PGN file; as it counts, with the operator's termination and reason.
    const auto text = readSpan(state->pgnPath(), first->pgn);
    REQUIRE(text);
    CHECK(text->find("[Result \"1/2-1/2\"]") != std::string::npos);
    const auto counted = countedPgn(*text, *first);
    CHECK(counted.find("[Termination \"adjudicated by the operator\"]") != std::string::npos);
    CHECK(counted.find("{Adjudicated by the operator during the game: a test} 1/2-1/2") != std::string::npos);

    // After a reopen too.
    state.reset();
    state = TournamentState::open(dir);
    REQUIRE(state->resultOf(0));
    REQUIRE(state->resultOf(0)->set);
    CHECK(state->resultOf(0)->set->played_result == "*");
}
#endif
