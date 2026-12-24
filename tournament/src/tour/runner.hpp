#pragma once

// Plays the games of a TournamentState with fastchess.
//
// Runner derives from fastchess' BaseTournament like RoundRobin does, and reuses its thread pool, engine cache,
// CPU affinity and playGame() (time control, adjudication, crash recovery). It asks the TournamentState which
// game to play next instead of a fastchess Scheduler.
//
// While it runs, the runner is also fastchess' game observer: it records every scored game in the state, keeps
// the engine log of the games that end badly (see engine_log.hpp), then forwards each callback to `downstream`
// (the GUI), which may be null. A game the operator ends while it is played (TournamentState::requestEnd()) is
// recorded, and forwarded, with their result.
//
// An engine that fails to start does not stop the tournament (unless spec().stop_on_start_failure): its game is given
// up at once, and the runner tries the engine again itself while its other games are set aside (start_failures.hpp).
// It learns which engine failed, and why, from the line fastchess logs about it, on the game's thread.
//
// The caller sets fastchess' global configuration first (config::TournamentConfig with an empty opening file,
// pgn file and config name; config::EngineConfigs with the participants), as for any fastchess tournament.

#include <atomic>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>

#include <core/observer.hpp>
#include <matchmaking/tournament/base/tournament.hpp>

#include "budget.hpp"
#include "engine_log.hpp"
#include "state.hpp"

namespace fcg::tour {

// What the runner tells about the engines that cannot start.
struct StartFailureEvent {
    enum class Kind {
        Retry,         // a try failed; the engine is tried again in StartFailures::RETRY_PAUSE
        SetAside,      // its tries are used up: its games are set aside, the others go on
        StillFailing,  // another try of an engine set aside failed
        Stopped,       // its tries are used up and the tournament stops (spec().stop_on_start_failure)
        Started,       // it started after failing: its games are played again
        Stalled,       // no game is left to play without the engines set aside: the tournament stops
    };
    Kind kind = Kind::Retry;
    // The engine, as StartFailures had it after the event (Started: before); Stalled: every engine set aside.
    std::vector<StartFailures::Engine> engines;
};

// Told about every game the runner records, on the tournament thread that played it.
class RecordListener {
   public:
    virtual ~RecordListener() = default;

    // `pair` is set when the game completed its encounter: the statistics of the two participants from the
    // point of view of the lower id, after this encounter.
    virtual void onRecorded(const GameResult& result, const fastchess::MatchData& data,
                            const std::optional<fastchess::Stats>& pair) = 0;

    // An engine failed to start, or started again (on a tournament thread), or the tournament stops for want of
    // engines that start (on the thread running Runner::start()).
    virtual void onStartFailure(const StartFailureEvent& /*event*/) {}
};

class Runner final : public fastchess::BaseTournament, public fastchess::observer::GameObserver {
   public:
    Runner(TournamentState& state, fastchess::observer::GameObserver* downstream, RecordListener* listener);
    ~Runner() override;

    // Plays until the tournament is finished or fastchess::atomic::stop is set, or until no game is left to play
    // without the engines that cannot start (stalled()), and returns once every game thread has ended. Errors stop
    // the tournament and are reported by error().
    void start() override;

    [[nodiscard]] std::string error() const;
    [[nodiscard]] bool stalled() const noexcept { return state_.startFailures().stalled(); }

    // What the tournament may use of the machine (budget.hpp): a game starts only when the games in flight and it fit,
    // or none is in flight and the allowance lets one game always play. From any thread, before or while it plays: a
    // larger allowance starts games at once, a smaller one at the next game (no game is interrupted).
    void setAllowance(const Allowance& allowance);
    [[nodiscard]] Allowance allowance() const;
    // What the games in flight take, and how many they are.
    [[nodiscard]] GameCost inFlight() const;
    [[nodiscard]] int gamesInFlight() const;
    // What held the next game back the last time one was looked for: Wait::None when nothing did (it started, or no
    // game was left to start).
    [[nodiscard]] Wait waiting() const noexcept { return waiting_.load(); }
    // The machine waited for when waiting() is Wait::Machine: its id.
    [[nodiscard]] std::string waitingMachine() const;

   protected:
    void startNext() override;
    // While an engine fails to start: the game is still to be played, and the tournament is not stopping once the
    // running games are over. It is otherwise given up, to be played again later if needed. Once fastchess said which
    // engine failed, it is given up too: the runner tries the engine again itself (startFailed()).
    [[nodiscard]] bool gameWanted(std::size_t game_id) const override;
    // While the tournament is paused: the next try of the engine waits for the resume.
    [[nodiscard]] bool gameHeld(std::size_t game_id) const override;

   private:
    void play(const GameTask& task, const GameCost& cost);
    void fail(const std::string& message);
    // An engine of `task` failed to start (fastchess logged `failure`): counted, its engine log written, reported.
    void startFailed(const GameTask& task, const StartFailureLine& failure);
    // Nothing is running and nothing can be claimed but games of engines that cannot start, whose tries are over (a
    // last one first): the tournament stops.
    bool stall();
    void report(StartFailureEvent::Kind kind, std::vector<StartFailures::Engine> engines);
    void report(StartFailureEvent::Kind kind, const std::optional<StartFailures::Engine>& engine);
    void closeSettledPairs();  // forgets the pause gate's pairs with no game left to start
    EngineLog& log(int slot);
    void writeLog(int slot, uint64_t game_number, const fastchess::MatchData& data);

    // fastchess::observer::GameObserver
    void onGameStart(const fastchess::observer::GameStart& info) override;
    void onEngineProcesses(int slot, int64_t white_pid, int64_t black_pid) override;
    void onThinking(int slot, chess::Color stm, int64_t time_left_ms) override;
    void onEngineLine(int slot, chess::Color side, std::string_view line) override;
    void onEngineError(int slot, chess::Color side, std::string_view line) override;
    void onEngineInput(int slot, chess::Color side, std::string_view line) override;
    void onMove(int slot, chess::Color mover, const fastchess::MoveData& move, const std::string& san,
                int64_t white_time_left, int64_t black_time_left) override;
    void onGameEnd(int slot, std::size_t game_id, std::size_t round_id, const fastchess::MatchData& data,
                   bool counted) override;

    TournamentState& state_;
    fastchess::observer::GameObserver* downstream_;
    RecordListener* listener_;
    fastchess::observer::GameObserver* previous_ = nullptr;

    mutable std::mutex mutex_;
    int in_flight_ = 0;  // games handed to the pool and not finished
    GameCost in_flight_cost_;
    Allowance allowance_;
    std::atomic_bool allowance_changed_{false};
    std::atomic_bool held_by_stop_{false};  // startNext() started nothing: the tournament stops once idle
    std::atomic<Wait> waiting_{Wait::None};
    std::string waiting_machine_;  // under mutex_

    mutable std::mutex error_mutex_;
    std::string error_;

    const bool log_every_game_;
    std::mutex logs_mutex_;
    std::map<int, std::unique_ptr<EngineLog>> logs_;  // by worker slot
};

}  // namespace fcg::tour
