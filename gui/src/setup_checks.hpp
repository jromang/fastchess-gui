#pragma once

// What could go wrong with a tournament's setup, said before it starts: notices that name the engine (and its option
// or file), the resource and the fix. The setup summary shows them; see notice.hpp.

#include <optional>
#include <string>
#include <vector>

#include <tour/budget.hpp>
#include <tour/pgn_lines.hpp>

#include "cores.hpp"
#include "machines.hpp"
#include "memory.hpp"
#include "model.hpp"
#include "notice.hpp"
#include "tablebases.hpp"
#include "topology.hpp"

namespace fcg {

// The processors a setup's engines may use on this computer (cores.hpp): every one when it plays on a machine of
// Settings.
[[nodiscard]] CoreSet setupCores(const MatchSetup& setup, const CpuTopology& topology);
// The games it plays at a time: the automatic choice on its cores, or the number given, within what they allow.
[[nodiscard]] int setupConcurrency(const MatchSetup& setup, const CpuTopology& topology);

// The threads each engine of a game may use without slowing down the other games: the hardware threads (the
// physical cores with a clock and several games at once) shared by the games played at once, as buildRun() sets
// their number. A game alone has every hardware thread, its two engines thinking in turn (#152). At least 1.
[[nodiscard]] int threadsPerGame(const MatchSetup& setup, const CpuTopology& topology);

// The Threads a participant plays with, and where they come from: its own in the setup, the setup's common ones
// (on an engine that has the option, or whose options are not known yet), else the engine's own (its setting, else
// its default).
struct ParticipantThreads {
    enum class From { Participant, Common, Engine };
    int threads = 1;
    From from   = From::Engine;
};
[[nodiscard]] ParticipantThreads participantThreads(const MatchSetup& setup, const ParticipantSetup& participant,
                                                    const EngineEntry& engine);

// What the heaviest game of a setup takes of the machine (tour::GameCost): the larger Threads of its participants as
// they will play, their two largest Hashes with what each engine process takes besides, and its engines that use a GPU
// (EngineEntry::gpu), at most two.
[[nodiscard]] tour::GameCost setupGameCost(const MatchSetup& setup, const std::vector<EngineEntry>& engines);

// What the machine's budget (Settings) lets a setup play at once, and why fewer than its concurrency: the memory, the
// GPUs. Empty `why` when the budget allows them all. The cores are not counted: a tournament alone plays its
// concurrency, the cores being shared between tournaments.
struct BudgetLimit {
    int games     = 0;  // at a time, by the memory
    int gpu_games = 0;  // of them with an engine that uses a GPU
    std::string why;
    bool warn = false;  // the games may share a GPU, or one game needs more GPUs than there are
};
[[nodiscard]] BudgetLimit budgetLimit(const MatchSetup& setup, const std::vector<EngineEntry>& engines,
                                      const tour::Budget& budget, int concurrency);

// Participant `index` of setupParticipants(setup) plays with too many threads: its engine's own Threads (some engines
// take every core by default) above threadsPerGame() or, with several games at once, above half the hardware threads;
// or Threads the setup gives above threadsPerGame(). With Lower Threads (where they come from), for the engine's own
// Open the engine, and Play one game at a time when one game would hold them.
[[nodiscard]] std::optional<Notice> threadNotice(const MatchSetup& setup, std::size_t index,
                                                 const std::vector<EngineEntry>& engines, const CpuTopology& topology);

// threadNotice() of every participant: one for an engine that plays twice, one for the common setting.
[[nodiscard]] std::vector<Notice> threadNotices(const MatchSetup& setup, const std::vector<EngineEntry>& engines,
                                                const CpuTopology& topology);

// The engines of the setup whose program or working directory is not found, with Open the engine and Locate….
[[nodiscard]] std::vector<Notice> programNotices(const MatchSetup& setup, const std::vector<EngineEntry>& engines);

// The option values an engine of the setup refuses, its own or those the setup gives (Hash, Threads): out of its
// range, not among its choices, or an option it does not have. fastchess does not send them, and the engine plays
// with its default. Only for the engines whose options were read.
[[nodiscard]] std::vector<Notice> optionNotices(const MatchSetup& setup, const std::vector<EngineEntry>& engines);

// The memory the hash tables of the setup take (`need`, see setupMemory()), and the engine with the largest Hash: an
// error above the memory installed (the tournament cannot start), a warning above the free memory. With Open the
// engine when that Hash is the engine's own.
[[nodiscard]] Notice memoryNotice(const MatchSetup& setup, const std::vector<EngineEntry>& engines,
                                  const MemoryNeed& need);

// The engines of the setup that run on a machine (their card's Runs on): their machine gone or never tested (an
// error, with Test), the setup run on another machine (an error: an engine on a machine plays from this computer, or
// on its own machine), and the round trip to their machine against the clock: a warning above 5 % of the increment,
// or of the time a move has without one, with Set a margin of twice the round trip; a line for each otherwise.
[[nodiscard]] std::vector<Notice> remoteNotices(const MatchSetup& setup, const std::vector<EngineEntry>& engines,
                                                const std::vector<Machine>& machines);
// The margin a round trip asks for on the clock: twice it, in whole tens of milliseconds.
[[nodiscard]] int marginFor(double round_trip_ms);

// The setup's opening book, given and not found, with Locate…; nullopt otherwise.
[[nodiscard]] std::optional<Notice> bookNotice(const MatchSetup& setup);

// The setup's PGN book has variations (`count`, tour::countVariations()) it would not play, Variations as lines of
// their own not ticked: only the main line of each game is (#154). With Play its variations.
[[nodiscard]] std::optional<Notice> variationsNotice(const MatchSetup& setup, const tour::VariationCount& count);

// The engine that could not start, as fastchess says it in the log when it gives up and stops the tournament
// ("Fatal; Alpha engine startup failure: \"…\""): its name and why. The last one of `lines`; nullopt when none says.
struct StartupFailure {
    std::string engine;
    std::string reason;
};
[[nodiscard]] std::optional<StartupFailure> startupFailure(const std::vector<std::string>& lines);

// The library engine a participant plays: its own name, or the engine's when it plays as "<engine> (<book>)"; empty
// when none of `engines`.
[[nodiscard]] std::string libraryEngine(const std::vector<EngineEntry>& engines, const std::string& participant);

// A tablebase path the setup uses, and who uses it: the tablebase adjudication, the SyzygyPath of engines.
struct TablebaseUse {
    std::string paths;  // folders separated as splitTablebasePath() reads them, relative ones made absolute
    bool adjudication = false;
    int pieces        = 0;  // the adjudication's Max pieces, 0 = what the tables cover
    std::vector<std::string> engines;

    bool operator==(const TablebaseUse&) const = default;
};

// The tablebase paths of a setup: the adjudication's, when it is on, and the SyzygyPath of each engine (the setup's
// when it gives the engines its tablebases, else the engine's setting or default), a relative folder taken from the
// engine's working directory. One per path, in that order.
[[nodiscard]] std::vector<TablebaseUse> tablebaseUses(const MatchSetup& setup, const std::vector<EngineEntry>& engines);

// The tablebase adjudication on without a folder, which the tournament cannot start with, with Locate…; nullopt
// otherwise.
[[nodiscard]] std::optional<Notice> adjudicationFolderNotice(const MatchSetup& setup);

// What is wrong with the files of a tablebase path, from the check of its folders: folders not found or without a
// tablebase file, the adjudication above the tables found, the WDL tables missing up to the pieces used, damaged
// files. Warnings, but for an adjudication without any file: fastchess cannot start the tournament then. With
// Open the folder, Lower to N pieces, Open the engine. When all is well, a line for the adjudication.
[[nodiscard]] std::vector<Notice> tablebaseNotices(const TablebaseUse& use, const TablebaseCheck& check);

}  // namespace fcg
