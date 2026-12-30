#include "run.hpp"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cmath>
#include <ctime>
#include <fstream>
#include <string_view>

#include <cli/sanitize.hpp>
#include <core/config/config.hpp>
#include <core/globals/globals.hpp>
#include <core/observer.hpp>
#include <core/rand.hpp>
#include <core/threading/thread_vector.hpp>
#include <matchmaking/syzygy.hpp>
#include <types/exception.hpp>

#include <tour/pgn_book.hpp>
#include <tour/pgn_lines.hpp>
#include <tour/polyglot.hpp>
#include <tour/runner.hpp>
#include <tour/sprt_rules.hpp>

#include "console.hpp"
#include "cores.hpp"
#include "engines.hpp"
#include "i18n.hpp"
#include "keep_awake.hpp"
#include "participants.hpp"
#include "proc_tree.hpp"
#include "setup_checks.hpp"
#include "tablebases.hpp"

namespace fastchess {
// The engine processes started (see core/globals/globals.cpp).
extern util::ThreadVector<ProcessInformation> process_list;
}  // namespace fastchess

namespace fcg {

namespace fs = std::filesystem;
using fastchess::fastchess_exception;

namespace {

constexpr std::size_t UNBOUNDED_ROUNDS = 500'000'000;

const EngineEntry* findEngine(const std::vector<EngineEntry>& engines, const std::string& name) {
    for (const auto& e : engines) {
        if (e.name == name) return &e;
    }
    return nullptr;
}

std::string formatSeconds(double s) {
    if (std::fabs(s - std::round(s)) < 1e-9) return fmt::format("{}", static_cast<int64_t>(std::round(s)));
    return fmt::format("{:g}", s);
}

bool hasOption(const EngineEntry& entry, const std::string& name) {
    for (const auto& o : entry.uci_options) {
        if (o.name == name) return true;
    }
    return false;
}

void setOption(fastchess::EngineConfiguration& config, const std::string& name, const std::string& value) {
    for (auto& [k, v] : config.options) {
        if (k == name) {
            v = value;
            return;
        }
    }
    config.options.emplace_back(name, value);
}

// The participant's own setting, else the common one, else what the engine entry says.
void overrideOption(fastchess::EngineConfiguration& config, const EngineEntry& entry, const std::string& name, int own,
                    int common) {
    const int value = own > 0 ? own : common;
    if (value <= 0) return;
    // An engine that does not have the option would print an error for it.
    if (!entry.uci_options.empty() && !hasOption(entry, name)) return;
    setOption(config, name, std::to_string(value));
}

// The limit of a participant with `participant`'s settings (time odds, its own nodes or depth).
fastchess::Limit setupLimit(const MatchSetup& setup, const ParticipantSetup& participant) {
    fastchess::Limit limit;
    const double share = std::max(1, participant.time_percent) / 100.0;
    switch (setup.limit) {
        case LimitKind::Time:
            limit.tc.time       = static_cast<int64_t>(std::llround(setup.tc_base_s * 1000.0 * share));
            limit.tc.increment  = static_cast<int64_t>(std::llround(setup.tc_inc_s * 1000.0 * share));
            limit.tc.moves      = setup.tc_moves;
            limit.tc.timemargin = setup.tc_margin_ms;
            break;
        case LimitKind::MoveTime:
            limit.tc.fixed_time = std::max<int64_t>(1, std::llround(setup.move_s * 1000.0 * share));
            limit.tc.timemargin = setup.tc_margin_ms;
            break;
        case LimitKind::Nodes:
            limit.nodes = participant.nodes > 0 ? participant.nodes : setup.nodes;
            break;
        case LimitKind::Depth:
            limit.plies = static_cast<uint64_t>(participant.depth > 0 ? participant.depth : setup.depth);
            break;
    }
    return limit;
}

// The tournament's `limit` with a participant's own share of the time, nodes or depth.
fastchess::Limit ownLimit(fastchess::Limit limit, const ParticipantSetup& own) {
    if (limit.nodes > 0) {
        if (own.nodes > 0) limit.nodes = own.nodes;
        return limit;
    }
    if (limit.plies > 0) {
        if (own.depth > 0) limit.plies = static_cast<uint64_t>(own.depth);
        return limit;
    }
    if (own.time_percent == 100) return limit;
    const double share = std::max(1, own.time_percent) / 100.0;
    const auto scaled = [&](int64_t ms) { return static_cast<int64_t>(std::llround(static_cast<double>(ms) * share)); };
    limit.tc.time     = scaled(limit.tc.time);
    limit.tc.increment = scaled(limit.tc.increment);
    if (limit.tc.fixed_time > 0) limit.tc.fixed_time = std::max<int64_t>(1, scaled(limit.tc.fixed_time));
    return limit;
}

fastchess::EngineConfiguration toConfig(const EngineEntry& entry, const MatchSetup& setup,
                                        const ParticipantSetup& participant = {}) {
    fastchess::EngineConfiguration config;
    const auto start = engineStart(entry);
    config.name      = entry.name;
    config.cmd       = start.cmd;
    config.args      = start.args;
    config.dir       = start.dir;
    config.restart   = entry.restart;
    config.options  = entry.options;
    config.protocol = entry.protocol;
    config.variant  = setup.chess960 ? fastchess::VariantType::FRC : fastchess::VariantType::STANDARD;

    config.start_timeout_ms = entry.start_timeout * 1000LL;

    overrideOption(config, entry, "Hash", participant.hash, setup.common_hash);
    overrideOption(config, entry, "Threads", participant.threads, setup.common_threads);
    // Only on the engines known to have them: these are not options every engine has.
    if (setup.engine_syzygy && hasOption(entry, "SyzygyPath")) setOption(config, "SyzygyPath", setup.tb_paths);
    if (setup.engine_ownbook_off && hasOption(entry, "OwnBook")) setOption(config, "OwnBook", "false");

    config.limit = setupLimit(setup, participant);
    return config;
}

std::string timestamp() {
    const auto now = std::time(nullptr);
    std::tm tm{};
#ifdef _WIN32
    localtime_s(&tm, &now);
#else
    localtime_r(&now, &tm);
#endif
    char stamp[32];
    std::strftime(stamp, sizeof(stamp), "%Y%m%d-%H%M%S", &tm);
    return stamp;
}

// The name of a PGN book written to the tournament folder, <stem>.pgn, or with a number after it when that is the name
// of one of the folder's PGN files of games, which are named after the tournament (namePgnFiles()): a tournament named
// after its book would otherwise append its games to its openings.
// `text` in lower case, ASCII's letters only.
std::string lowerAscii(std::string text) {
    for (auto& c : text)
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    return text;
}

std::string folderPgnName(const MatchSetup& setup, const std::string& stem) {
    tour::TournamentSpec named;
    named.name = setup.name.empty() ? defaultTournamentName(setup) : setup.name;
    tour::namePgnFiles(named);
    // Letter case aside, as Windows and macOS name files.
    const auto taken = [&](const std::string& file) {
        return lowerAscii(file) == lowerAscii(named.pgnFile()) ||
               lowerAscii(file) == lowerAscii(named.chessbasePgnFile());
    };
    auto file = stem + ".pgn";
    for (int n = 2; taken(file); ++n) file = fmt::format("{}-{}.pgn", stem, n);
    return file;
}

// The lines of a PGN book with its variations (#154): <book>-lines.pgn.
std::string linesPgnName(const MatchSetup& setup, const std::string& book) {
    return folderPgnName(setup, fs::path(book).stem().string() + "-lines");
}

}  // namespace

std::string limitText(const fastchess::Limit& limit) {
    if (limit.nodes > 0) return trf("{} nodes", limit.nodes);
    if (limit.plies > 0) return trf("depth {}", limit.plies);
    const auto& tc = limit.tc;
    if (tc.fixed_time > 0) return trf("{} s/move", formatSeconds(tc.fixed_time / 1000.0));
    return fmt::format("{}{}+{}", tc.moves > 0 ? fmt::format("{}/", tc.moves) : "", formatSeconds(tc.time / 1000.0),
                       formatSeconds(tc.increment / 1000.0));
}

RunInfo runInfo(const tour::TournamentSpec& spec, const fs::path& dir) {
    const auto& t = spec.conditions;

    RunInfo info;
    info.format       = spec.format;
    info.name         = spec.name;
    info.participants = static_cast<int>(spec.participants.size());
    info.engine_a     = spec.participants.at(0).engine.name;
    info.engine_b     = spec.participants.at(1).engine.name;
    info.dir          = dir;
    info.mode         = t.sprt.enabled ? MatchMode::Sprt : spec.max_games > 0 ? MatchMode::Fixed : MatchMode::Infinite;
    const auto& limit     = spec.limit();
    info.limit        = limit.nodes > 0           ? LimitKind::Nodes
                        : limit.plies > 0         ? LimitKind::Depth
                        : limit.tc.fixed_time > 0 ? LimitKind::MoveTime
                                                  : LimitKind::Time;
    info.limit_text   = limitText(limit);
    const auto encounters = tour::Schedule(spec).size();
    info.total_games      = encounters ? uint64_t{*encounters} * 2 : 0;
    info.concurrency      = t.concurrency;
    info.affinity         = t.affinity;
    info.cores            = spec.cores;
    info.sprt             = t.sprt.enabled;
    info.elo0             = t.sprt.elo0;
    info.elo1             = t.sprt.elo1;
    info.alpha            = t.sprt.alpha;
    info.beta             = t.sprt.beta;
    info.model            = t.sprt.model;
    info.sprt_bias        = spec.sprt_bias;
    info.sprt_min_games   = spec.sprt_min_games;
    info.colours          = spec.format == tour::Format::Match ? spec.colours : tour::Colours::Alternate;
    info.penta            = true;
    return info;
}

tour::Defaults tournamentDefaults(const tour::TournamentSpec& spec) {
    if (spec.defaults) return *spec.defaults;
    tour::Defaults d;
    if (spec.participants.empty()) return d;
    const auto& first = spec.participants.front().engine;
    d.limit           = first.limit;
    for (const auto& [name, value] : first.options) {
        int n                  = 0;
        const auto [end, fail] = std::from_chars(value.data(), value.data() + value.size(), n);
        if (fail != std::errc() || end != value.data() + value.size() || n <= 0) continue;
        if (name == "Hash") d.hash = n;
        if (name == "Threads") d.threads = n;
    }
    return d;
}

fastchess::EngineConfiguration participantConfig(const EngineEntry& entry, const tour::TournamentSpec& spec,
                                                 const ParticipantSetup& own) {
    fastchess::EngineConfiguration config;
    const auto start = engineStart(entry);
    config.name      = entry.name;
    config.cmd       = start.cmd;
    config.args      = start.args;
    config.dir       = start.dir;
    config.restart   = entry.restart;
    config.options  = entry.options;
    config.protocol = entry.protocol;

    config.start_timeout_ms = entry.start_timeout * 1000LL;
    if (spec.participants.empty()) return config;

    const auto settings = tournamentDefaults(spec);
    config.variant      = spec.participants.front().engine.variant;
    config.limit        = ownLimit(settings.limit, own);
    overrideOption(config, entry, "Hash", own.hash, settings.hash);
    overrideOption(config, entry, "Threads", own.threads, settings.threads);
    // SyzygyPath and OwnBook, if the setup forced them (they are not options every engine has). Never taken from
    // another participant: its options are also its own, which this engine keeps.
    for (const auto& [name, value] : spec.forced_options) {
        if (hasOption(entry, name)) setOption(config, name, value);
    }
    return config;
}

std::optional<tour::Summary> unfinishedMatch(const fs::path& runs_root) {
    const auto dirs = tour::tournamentDirs(runs_root);
    if (dirs.empty()) return std::nullopt;

    auto summary = tour::summarize(dirs.front());
    if (!summary || summary->finished) return std::nullopt;
    if (summary->total && summary->played >= *summary->total) return std::nullopt;
    return summary;
}

std::string chess960Fen(int n) {
    std::string rank(8, ' ');
    const auto place = [&](char piece, int nth_empty) {
        for (auto& c : rank) {
            if (c != ' ') continue;
            if (nth_empty-- == 0) {
                c = piece;
                return;
            }
        }
    };
    n                   = std::clamp(n, 0, 959);
    rank[n % 4 * 2 + 1] = 'B';  // light squares: b, d, f, h
    n /= 4;
    rank[n % 4 * 2] = 'B';  // dark squares: a, c, e, g
    n /= 4;
    place('Q', n % 6);
    n /= 6;
    static constexpr int KNIGHTS[10][2] = {{0, 1}, {0, 2}, {0, 3}, {0, 4}, {1, 2},
                                           {1, 3}, {1, 4}, {2, 3}, {2, 4}, {3, 4}};
    place('N', KNIGHTS[n][1]);  // the second one first: the first one's index still counts the same squares
    place('N', KNIGHTS[n][0]);
    place('R', 0);
    place('K', 0);
    place('R', 0);

    std::string black = rank;
    for (auto& c : black) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return black + "/pppppppp/8/8/8/8/PPPPPPPP/" + rank + " w KQkq - 0 1";
}

void writeChess960Book(const fs::path& path) {
    if (fs::is_regular_file(path)) return;
    fs::create_directories(path.parent_path());
    const auto tmp = path.string() + ".tmp";
    {
        std::ofstream out(tmp, std::ios::binary);
        for (int n = 0; n < 960; ++n) {
            const auto fen = chess960Fen(n);
            out << fen.substr(0, fen.size() - 4) << "\n";  // EPD: no move counters
        }
    }
    fs::rename(tmp, path);
}

std::string cleanName(std::string s) {
    for (auto& c : s) {
        const bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' ||
                        c == '.' || c == '_';
        if (!ok) c = '_';
    }
    return s.substr(0, 60);
}

std::string makeRunDirName(const std::string& a, const std::string& b) {
    return fmt::format("{}_{}_vs_{}", timestamp(), cleanName(a).substr(0, 40), cleanName(b).substr(0, 40));
}

std::string makeTournamentDirName(const std::string& name) {
    return fmt::format("{}_{}", timestamp(), cleanName(name));
}

std::vector<ParticipantSetup> setupParticipants(const MatchSetup& setup) {
    if (setup.format != TournamentFormat::Match) return setup.participants;
    ParticipantSetup a, b;
    a.name = setup.engine_a;
    a.book = setup.book_a;
    b.name = setup.engine_b;
    b.book = setup.book_b;
    return {a, b};
}

std::string ownBookName(const OwnBook& book) {
    if (book.empty()) return {};
    return book.name.empty() ? fs::path(book.path).stem().string() : book.name;
}

std::string ownBookProblem(const std::string& path) {
    try {
        (void)tour::PolyglotBook(path);
    } catch (const tour::UnsortedPolyglotBook&) {
        return TR(
            "its entries are not sorted by key, as those of a Polyglot book must be, and it is too large to be "
            "sorted in memory: have a Polyglot tool write it again");
    } catch (const std::exception& e) {
        return e.what();
    }
    return {};
}

std::string pgnBookProblem(const std::string& path, int depth, bool chess960, bool variations) {
    try {
        (void)tour::preparePgnBook(path, depth, chess960, variations);
    } catch (const std::exception& e) {
        return e.what();
    }
    return {};
}

std::vector<OwnBookNeed> pgnBookNeeds(const MatchSetup& setup) {
    const auto people = setupParticipants(setup);
    const auto names  = participantNames(setup);
    std::vector<OwnBookNeed> needs;
    for (std::size_t i = 0; i < people.size(); ++i) {
        const auto& book = people[i].book;
        if (!book.empty() && tour::isPgnBook(book.path))
            needs.push_back({names[i], book.path, book.depth, setup.chess960, setup.book_variations});
    }
    return needs;
}

std::vector<OwnBookNeed> pgnBookNeeds(const tour::TournamentSpec& spec) {
    std::vector<OwnBookNeed> needs;
    for (const auto& p : spec.participants) {
        if (p.active && !p.book.empty() && tour::isPgnBook(p.book)) {
            needs.push_back({p.engine.name, p.book, p.book_depth,
                             spec.conditions.variant == fastchess::VariantType::FRC, spec.own_book_variations});
        }
    }
    return needs;
}

std::string ownBookText(const std::string& name, int depth) {
    return depth > 0 ? trn("own book {}, {} ply", "own book {}, {} plies", static_cast<uint64_t>(depth), name, depth)
                     : trf("own book {}, all of it", name);
}

std::vector<std::string> participantNames(const MatchSetup& setup) {
    const auto people = setupParticipants(setup);
    std::vector<std::string> names;
    for (const auto& p : people) {
        const auto same = std::count_if(people.begin(), people.end(), [&](const auto& q) { return q.name == p.name; });
        names.push_back(same > 1 && !p.book.empty() ? fmt::format("{} ({})", p.name, ownBookName(p.book)) : p.name);
    }
    return names;
}

std::string defaultTournamentName(const MatchSetup& setup) {
    const auto n = setup.participants.size();
    switch (setup.format) {
        case TournamentFormat::Match: {
            const auto names = participantNames(setup);
            return fmt::format("{} vs {}", names[0], names[1]);
        }
        case TournamentFormat::RoundRobin:
            return trf("Round robin, {} engines", n);
        case TournamentFormat::Gauntlet:
            return setup.participants.empty() ? std::string(TR("Gauntlet"))
                                              : trf("Gauntlet {} vs {} engines", setup.participants[0].name,
                                                    n > 0 ? n - std::min<std::size_t>(n, std::max(1, setup.seeds)) : 0);
        case TournamentFormat::Swiss:
            return trf("Swiss, {} engines", n);
        case TournamentFormat::Knockout:
            return trf("Knockout, {} engines", n);
        case TournamentFormat::TeamMatch:
            return trf("{} vs {}", setup.team_a.empty() ? std::string(TR("Team A")) : setup.team_a,
                       setup.team_b.empty() ? std::string(TR("Team B")) : setup.team_b);
    }
    return {};
}

std::string teamLabel(const tour::TournamentSpec& spec, int team) {
    const auto& name = spec.team_names[team == 1 ? 1 : 0];
    if (!name.empty()) return name;
    return team == 1 ? TR("Team B") : TR("Team A");
}

BuiltRun buildRun(const MatchSetup& setup, const std::vector<EngineEntry>& engines, const CpuTopology& topology,
                  const fs::path& run_dir) {
    // The participants, in order, with their own settings, and the names they play under: the same engine may
    // play twice, with books of its own that tell it apart.
    std::vector<std::pair<const EngineEntry*, ParticipantSetup>> people;
    const auto names = participantNames(setup);
    if (setup.format == TournamentFormat::Match) {
        const auto* a = findEngine(engines, setup.engine_a);
        const auto* b = findEngine(engines, setup.engine_b);
        if (!a || !b) throw fastchess_exception(TR("Choose two engines (A and B) from the engine list."));
        if (names[0] == names[1])
            throw fastchess_exception(TR("Choose two different engines, or give them books of their own."));
        const auto both = setupParticipants(setup);
        people          = {{a, both[0]}, {b, both[1]}};
    } else {
        for (std::size_t i = 0; i < setup.participants.size(); ++i) {
            const auto& p = setup.participants[i];
            const auto* e = findEngine(engines, p.name);
            if (!e) throw fastchess_exception(trf("Unknown engine: {}", p.name));
            if (std::find(names.begin(), names.begin() + static_cast<std::ptrdiff_t>(i), names[i]) !=
                names.begin() + static_cast<std::ptrdiff_t>(i)) {
                throw fastchess_exception(trf("{} is twice in the list of participants.", names[i]));
            }
            people.emplace_back(e, p);
        }
        if (people.size() < 2) throw fastchess_exception(TR("Choose at least two engines."));
        if (setup.format == TournamentFormat::Gauntlet && setup.seeds >= static_cast<int>(people.size())) {
            throw fastchess_exception(TR("A gauntlet needs at least one engine besides the tested ones."));
        }
        if (setup.format == TournamentFormat::TeamMatch) {
            const auto [a, b] = teamSizes(setup);
            if (a == 0 || b == 0) {
                throw fastchess_exception(
                    TR("A team match needs an engine in each team: put one in the other team (the participant's ⋯)."));
            }
            if (setup.team_boards && a != b) {
                throw fastchess_exception(
                    trf("Board by board needs two teams of the same size, not {} and {}: move an engine to the other "
                        "team, or play every engine against every engine of the other team.",
                        a, b));
            }
        }
    }

    if (setup.limit == LimitKind::Time && setup.tc_base_s <= 0 && setup.tc_inc_s <= 0)
        throw fastchess_exception(TR("The time control needs a base time or an increment."));
    if (setup.limit == LimitKind::Nodes && setup.nodes == 0)
        throw fastchess_exception(TR("The number of nodes must be positive."));
    if (setup.limit == LimitKind::MoveTime && setup.move_s <= 0)
        throw fastchess_exception(TR("The time per move must be positive."));
    if (setup.limit == LimitKind::Depth && setup.depth <= 0)
        throw fastchess_exception(TR("The depth must be positive."));
    if (setup.engine_syzygy && setup.tb_paths.empty())
        throw fastchess_exception(TR("Give the Syzygy tablebase directory."));

    BuiltRun run;
    auto& t = run.tournament;

    t.games          = 2;
    t.report_penta   = true;
    t.output         = fastchess::OutputType::FASTCHESS;
    t.recover        = setup.recover;
    t.check_mate_pvs = setup.check_mate_pvs;
    t.seed           = setup.seed != 0 ? setup.seed : fastchess::random::random_uint64();
    t.startup_time   = ENGINE_STARTUP_TIME;
    // The tournament layer keeps the results (tournament.json, journal.jsonl): no fastchess config.json.
    t.config_name = "";

    // The game count of a round robin or a gauntlet comes from its schedule; the match settings do not apply.
    const bool match = setup.format == TournamentFormat::Match;
    switch (match ? setup.mode : MatchMode::Fixed) {
        case MatchMode::Fixed:
            t.rounds = static_cast<std::size_t>(std::max(1, (setup.fixed_games + 1) / 2));
            break;
        case MatchMode::Infinite:
            t.rounds = UNBOUNDED_ROUNDS;
            break;
        case MatchMode::Sprt:
            t.rounds =
                setup.sprt_max_games > 0 ? static_cast<std::size_t>((setup.sprt_max_games + 1) / 2) : UNBOUNDED_ROUNDS;
            t.sprt.enabled = true;
            // The bounds moved by the bias; the minimum of games is the tournament layer's (spec below).
            t.sprt.elo0    = tour::biasedBounds(setup.sprt_elo0, setup.sprt_elo1, setup.sprt_bias).elo0;
            t.sprt.elo1    = tour::biasedBounds(setup.sprt_elo0, setup.sprt_elo1, setup.sprt_bias).elo1;
            t.sprt.alpha   = setup.sprt_alpha;
            t.sprt.beta    = setup.sprt_beta;
            t.sprt.model   = setup.sprt_model;
            break;
    }

    t.concurrency = setupConcurrency(setup, topology);

    run.engines.clear();
    for (std::size_t i = 0; i < people.size(); ++i) {
        const auto& [entry, participant] = people[i];
        if (entry->machine.empty() && !fs::is_regular_file(entry->cmd)) {
            throw fastchess_exception(trf("The program of {} is not found: {}", entry->name, entry->cmd));
        }
        // An engine without UCI_Chess960 (a WinBoard one: without the fischerandom variant) would play other
        // games than the GUI. Not known before the engine was read.
        if (setup.chess960 && !entry->uci_options.empty() && !hasOption(*entry, "UCI_Chess960")) {
            throw fastchess_exception(trf("{} does not play Chess960.", entry->name));
        }
        // Its own book, read now rather than by its first game.
        if (const auto& book = participant.book; !book.empty()) {
            const bool pgn = tour::isPgnBook(book.path);
            if (!pgn && !tour::isPolyglot(book.path)) {
                throw fastchess_exception(
                    trf("The book of {} is neither a Polyglot book (.bin) nor a PGN book: {}", names[i], book.path));
            }
            if (!fs::is_regular_file(book.path)) {
                throw fastchess_exception(trf("The book of {} is not found: {}", names[i], book.path));
            }
            // A PGN book: turned into a Polyglot book, here when the window did not do it before (or a --run).
            const auto problem = pgn ? pgnBookProblem(book.path, book.depth, setup.chess960, setup.book_variations)
                                     : ownBookProblem(book.path);
            if (!problem.empty()) {
                throw fastchess_exception(trf("The book of {} cannot be used: {}", names[i], problem));
            }
        }
        run.engines.push_back(toConfig(*entry, setup, participant));
        run.engines.back().name = names[i];
    }
    t.variant = setup.chess960 ? fastchess::VariantType::FRC : fastchess::VariantType::STANDARD;

    // fastchess pins each game, both engines included, to one CPU, which only makes sense for single threaded
    // engines (and not at all on macOS). An engine not given Threads plays with its own, its default perhaps.
    bool single = true;
    for (std::size_t i = 0; i < run.engines.size(); ++i) {
        const auto& options = run.engines[i].options;
        const bool given =
            std::any_of(options.begin(), options.end(), [](const auto& o) { return o.first == "Threads"; });
        single &= (given ? configThreads(run.engines[i]) : people[i].first->threads()) == 1;
    }
    t.affinity = AFFINITY_SUPPORTED && setup.affinity && single;

    // Chess960 without a book: every starting position, in random order.
    auto book        = setup.book;
    auto book_random = setup.book_random;
    if (setup.chess960 && book.empty()) {
        book = (run_dir.parent_path() / "chess960.epd").string();
        writeChess960Book(book);
        book_random = true;
    }

    // A Polyglot book becomes the positions its lines lead to, kept in the tournament folder. In random order, they
    // are written in the order they are drawn, the likelier lines (by their moves' weights, as the randomness makes
    // them) the sooner, from the tournament's seed: then played in that order.
    auto book_plies      = setup.book_plies;
    const int randomness = std::clamp(setup.book_randomness, -tour::RANDOMNESS_LIMIT, tour::RANDOMNESS_LIMIT);
    std::string polyglot = {};
    int polyglot_plies   = 0;
    if (!book.empty() && tour::isPolyglot(book)) {
        if (!fs::is_regular_file(book)) throw fastchess_exception(trf("Opening book not found: {}", book));
        tour::PolyglotWalk walk;
        walk.plies      = book_plies > 0 ? book_plies : POLYGLOT_PLIES;
        walk.randomness = randomness;
        std::error_code ec;
        fs::create_directories(run_dir, ec);
        const auto epd = run_dir / fmt::format("{}-{}plies.epd", fs::path(book).stem().string(), walk.plies);
        try {
            (void)tour::polyglotToEpd(book, epd, walk, book_random ? std::optional<uint64_t>(t.seed) : std::nullopt);
        } catch (const std::exception& e) {
            throw fastchess_exception(e.what());
        }
        polyglot       = book;
        polyglot_plies = walk.plies;
        book           = epd.string();
        book_plies     = -1;
        book_random    = false;  // drawn in order already
    }

    // A PGN book whose variations are played (#154) becomes the PGN book of its lines, kept in the tournament folder
    // as a Polyglot book's: each game's main line, then each of its variations, cut at the plies. An earlier version
    // resumes it as any PGN book.
    std::string variations = {};
    int variations_plies   = -1;
    if (setup.book_variations && !book.empty() && tour::isPgnBook(book)) {
        if (!fs::is_regular_file(book)) throw fastchess_exception(trf("Opening book not found: {}", book));
        std::error_code ec;
        fs::create_directories(run_dir, ec);
        const auto pgn = run_dir / linesPgnName(setup, book);
        try {
            (void)tour::variationLinesToPgn(book, pgn, book_plies, setup.chess960);
        } catch (const std::exception& e) {
            throw fastchess_exception(e.what());
        }
        variations       = book;
        variations_plies = book_plies > 0 ? book_plies : -1;
        book             = pgn.string();
        book_plies       = -1;  // cut already
    }

    if (!book.empty()) {
        t.opening.file = book;
        auto ext       = fs::path(book).extension().string();
        for (auto& c : ext) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        if (ext == ".pgn")
            t.opening.format = fastchess::FormatType::PGN;
        else if (ext == ".epd")
            t.opening.format = fastchess::FormatType::EPD;
        else
            throw fastchess_exception(TR("The opening book must be an .epd, .pgn or .bin (Polyglot) file."));

        if (!fs::is_regular_file(book)) throw fastchess_exception(trf("Opening book not found: {}", book));

        t.opening.order = book_random ? fastchess::OrderType::RANDOM : fastchess::OrderType::SEQUENTIAL;
        t.opening.plies = book_plies;
        t.opening.start = std::max(1, setup.book_start);
    }

    t.draw.enabled     = setup.draw_enabled;
    t.draw.move_number = static_cast<uint32_t>(std::max(0, setup.draw_movenumber));
    t.draw.move_count  = std::max(1, setup.draw_movecount);
    t.draw.score       = std::max(0, setup.draw_score);

    t.resign.enabled    = setup.resign_enabled;
    t.resign.move_count = std::max(1, setup.resign_movecount);
    t.resign.score      = std::max(0, setup.resign_score);
    t.resign.twosided   = setup.resign_twosided;

    t.maxmoves.enabled    = setup.maxmoves_enabled;
    t.maxmoves.move_count = std::max(1, setup.maxmoves);

    if (setup.tb_enabled) {
        if (setup.tb_paths.empty()) throw fastchess_exception(TR("Give the Syzygy tablebase directory."));
        t.tb_adjudication.enabled             = true;
        t.tb_adjudication.syzygy_dirs         = setup.tb_paths;
        t.tb_adjudication.max_pieces          = std::max(0, setup.tb_pieces);
        t.tb_adjudication.ignore_50_move_rule = setup.tb_ignore50;
        t.tb_adjudication.result_type =
            static_cast<fastchess::config::TbAdjudication::ResultType>(std::clamp(setup.tb_result, 1, 3));
    }

    t.pgn.event_name     = setup.pgn_event.empty() ? "fastchess-gui" : setup.pgn_event;
    t.pgn.site           = "?";
    t.pgn.track_nodes    = setup.pgn_nodes;
    t.pgn.track_seldepth = setup.pgn_seldepth;
    t.pgn.track_nps      = setup.pgn_nps;
    t.pgn.track_wdl      = setup.pgn_wdl;  // only written for the engines that report it
    t.pgn.track_pv       = setup.pgn_pv;
    t.pgn.track_tbhits   = setup.pgn_tbhits;
    t.pgn.track_decision = setup.pgn_decision;

    // Without a book, fastchess warns on stdout (and in the log) at every start: the setup already says it, in the
    // language of the interface. Its only checks of the opening are those warnings, so it is shown a stand-in.
    const auto opening = t.opening;
    if (t.opening.file.empty() && t.variant != fastchess::VariantType::FRC) {
        t.opening.file   = "-";
        t.opening.format = fastchess::FormatType::EPD;
    }
    fastchess::cli::sanitize(t);
    t.opening = opening;
    fastchess::cli::sanitize(run.engines);

    if (!match) t.sprt.enabled = false;

    auto& spec  = run.spec;
    spec.name   = setup.name.empty() ? defaultTournamentName(setup) : setup.name;
    spec.format = static_cast<tour::Format>(setup.format);
    spec.cycles = setup.format == TournamentFormat::Swiss ? 1 : std::max(1, setup.cycles);
    spec.rounds = setup.format == TournamentFormat::Swiss ? std::max(1, setup.cycles) : 0;
    spec.seeds  = std::max(1, setup.seeds);
    if (match) spec.max_games = t.rounds >= UNBOUNDED_ROUNDS ? 0 : t.rounds * t.games;
    if (match) spec.colours = setup.colours;
    if (t.sprt.enabled) {
        spec.sprt_bias      = setup.sprt_bias;
        spec.sprt_min_games = static_cast<uint64_t>(std::max(0, setup.sprt_min_games));
    }
    spec.log_every_game    = setup.log_every_game;
    spec.opening_per_round = setup.opening_per_round && !match && setup.format != TournamentFormat::Knockout;
    // Its cores, on this computer only (a machine of Settings has its own).
    spec.cores = setup.machine.empty() ? specCores(coreChoiceFrom(setup.cores), setup.cores_list) : std::string{};
    spec.pgn_out           = setup.pgn_out;
    spec.pgn_out_chessbase = setup.export_style == PgnStyle::ChessBase;
    spec.conditions        = t;
    spec.polyglot_book         = polyglot;
    spec.polyglot_plies        = polyglot_plies;
    spec.variations_book       = variations;
    spec.variations_plies      = variations_plies;
    // The participants' own PGN books count their variations too, as the tournament's book plays them.
    spec.own_book_variations   = setup.book_variations && !pgnBookNeeds(setup).empty();
    spec.book_randomness       = randomness;
    spec.unbalanced_cp         = setup.unbalanced_enabled ? std::max(1, setup.unbalanced_cp) : 0;
    spec.unbalanced_moves      = std::max(1, setup.unbalanced_moves);
    spec.unbalanced_replace    = setup.unbalanced_enabled && setup.unbalanced_replace;
    spec.stop_on_start_failure = setup.stop_on_start_failure;
    if (setup.engine_syzygy) spec.forced_options.emplace_back("SyzygyPath", setup.tb_paths);
    if (setup.engine_ownbook_off) spec.forced_options.emplace_back("OwnBook", "false");
    spec.defaults =
        tour::Defaults{setupLimit(setup, {}), std::max(0, setup.common_hash), std::max(0, setup.common_threads)};
    const bool teams = setup.format == TournamentFormat::TeamMatch;
    if (teams) {
        spec.team_boards = setup.team_boards;
        spec.team_names  = {setup.team_a, setup.team_b};
    }
    const auto team_of = teams ? setupTeams(setup) : std::vector<int>();
    for (std::size_t i = 0; i < run.engines.size(); ++i) {
        tour::Participant p;
        p.id     = static_cast<int>(i);
        p.engine     = run.engines[i];
        p.elo        = people[i].first->elo;
        p.gpu        = people[i].first->gpu;
        p.remote     = remoteEngine(*people[i].first);
        p.book       = people[i].second.book.path;
        p.book_depth = std::max(0, people[i].second.book.depth);
        if (teams && i < team_of.size()) p.team = team_of[i];
        spec.participants.push_back(p);
    }

    run.info = runInfo(spec, run_dir);

    return run;
}

uint64_t plannedGames(const MatchSetup& setup) {
    const auto n      = static_cast<uint64_t>(setup.participants.size());
    const auto cycles = static_cast<uint64_t>(std::max(1, setup.cycles));
    switch (setup.format) {
        case TournamentFormat::Match:
            if (setup.mode == MatchMode::Fixed) return static_cast<uint64_t>((setup.fixed_games + 1) / 2 * 2);
            if (setup.mode == MatchMode::Sprt && setup.sprt_max_games > 0)
                return static_cast<uint64_t>((setup.sprt_max_games + 1) / 2 * 2);
            return 0;
        case TournamentFormat::RoundRobin:
            return n >= 2 ? n * (n - 1) / 2 * 2 * cycles : 0;
        case TournamentFormat::Gauntlet: {
            const auto seeds = static_cast<uint64_t>(std::clamp(setup.seeds, 1, std::max(1, static_cast<int>(n) - 1)));
            return n >= 2 ? seeds * (n - seeds) * 2 * cycles : 0;
        }
        case TournamentFormat::Swiss:
            return n / 2 * 2 * cycles;
        case TournamentFormat::Knockout:
            return n >= 2 ? (n - 1) * 2 * cycles : 0;
        case TournamentFormat::TeamMatch: {
            const auto [a, b] = teamSizes(setup);
            if (setup.team_boards) return a == b ? static_cast<uint64_t>(a) * 2 * cycles : 0;
            return static_cast<uint64_t>(a) * static_cast<uint64_t>(b) * 2 * cycles;
        }
    }
    return 0;
}

std::optional<double> plannedSeconds(const MatchSetup& setup, const CpuTopology& topology) {
    const auto games = plannedGames(setup);
    if (games == 0 || clockFree(setup.limit)) return std::nullopt;
    const int concurrency = setupConcurrency(setup, topology);
    const double game_s =
        setup.limit == LimitKind::MoveTime ? 120.0 * setup.move_s : 2.0 * (setup.tc_base_s + 60.0 * setup.tc_inc_s);
    return static_cast<double>(games) * game_s / std::max(1, concurrency);
}

int engineProcesses() {
    fastchess::process_list.lock();
    const auto n = std::distance(fastchess::process_list.begin(), fastchess::process_list.end());
    fastchess::process_list.unlock();
    return static_cast<int>(n);
}

void interruptEngineProcesses() {
    // Under the list's lock, so that its processes are not closed meanwhile. Unlike fastchess::stopProcesses, the
    // handles stay open: their threads close them. This may be called again and again while the reads end.
    fastchess::process_list.lock();
    for (const auto& process : fastchess::process_list) {
#ifdef _WIN64  // as ProcessInformation
        // What the engine started is ended with its job, when its thread closes it; the read ends with the engine.
        TerminateProcess(process.identifier, 1);
#else
        // With what it started: the engine behind a wrapper script that does not exec, or behind the WinBoard
        // adapter, would keep the read waiting, and be left running. A process still listed may have been reaped
        // already (fastchess reaps an engine that ended when it next looks at it, and takes it off the list later):
        // its pid may be another process's by now, so nothing is signalled unless it is still a child of ours.
        (void)killProcessTree(process.identifier);
#endif
    }
    fastchess::process_list.unlock();
}

RunController::~RunController() {
    if (thread_.joinable()) {
        fastchess::atomic::stop = true;
        fastchess::observer::PauseGate::instance().setPaused(false);
        thread_.join();
    }
}

int configThreads(const fastchess::EngineConfiguration& config) {
    for (const auto& [k, v] : config.options) {
        if (k == "Threads") {
            try {
                return std::max(1, std::stoi(v));
            } catch (...) {
            }
        }
    }
    return 1;
}

int tablebasePieces(const fastchess::config::TbAdjudication& tb) {
    if (!tb.enabled) return 0;
    if (tb.max_pieces > 0) return tb.max_pieces;
    // The largest WDL tables found, as fastchess finds them: a file of the wrong size is left out.
    return checkTablebases(tb.syzygy_dirs).largest;
}

MatchSetup quickTestSetup(const EngineEntry& engine, const std::string& opponent, const fs::path& book,
                          std::vector<EngineEntry>& engines, bool periodic) {
    // Five openings, one with an en passant capture available: every game sets a position with moves.
    static constexpr const char* POSITIONS[] = {
        "rnbqkbnr/pp1ppppp/8/2p5/4P3/5N2/PPPP1PPP/RNBQKB1R b KQkq -",
        "rnbqkb1r/pppp1ppp/5n2/4p3/2P5/2N5/PP1PPPPP/R1BQKBNR w KQkq -",
        "r1bqkbnr/pppp1ppp/2n5/1B2p3/4P3/5N2/PPPP1PPP/RNBQK2R b KQkq -",
        "rnbqkb1r/ppp1pppp/5n2/3p4/2PP4/8/PP2PPPP/RNBQKBNR w KQkq -",
        "rnbqkbnr/ppp1p1pp/8/3pPp2/8/8/PPPP1PPP/RNBQKBNR w KQkq f6",
    };
    {
        std::error_code ec;
        fs::create_directories(book.parent_path(), ec);
        std::ofstream out(book, std::ios::binary | std::ios::trunc);
        for (const auto* p : POSITIONS) out << p << '\n';
    }

    MatchSetup s;
    s.format   = TournamentFormat::Match;
    s.name     = trf("Quick test: {}", engine.name);
    s.engine_a = engine.name;
    if (opponent.empty() || opponent == engine.name) {
        auto copy = engine;
        // A saved duplicate can already have the name "Engine (2)" and different settings.
        for (int n = 2;; ++n) {
            copy.name = fmt::format("{} ({})", engine.name, n);
            if (!findEngine(engines, copy.name)) break;
        }
        s.engine_b = copy.name;
        engines.push_back(std::move(copy));
    } else {
        s.engine_b = opponent;
    }
    s.mode             = MatchMode::Fixed;
    s.fixed_games      = static_cast<int>(2 * std::size(POSITIONS));
    s.limit            = LimitKind::Time;
    s.tc_base_s        = periodic ? 20 : 10;
    s.tc_moves         = periodic ? 40 : 0;
    s.tc_inc_s         = periodic ? 0 : 0.1;
    s.concurrency_auto = false;
    s.concurrency      = 2;
    s.book             = book.string();
    s.book_random      = false;
    s.recover          = true;  // a crash is reported, the test goes on
    s.check_mate_pvs   = true;
    s.maxmoves_enabled = true;  // games that would go on forever end, as draws
    s.maxmoves         = 150;
    s.notify           = false;
    s.pgn_event        = s.name;
    // An engine that cannot start leaves nothing to test: said at once, rather than after the other engine's games.
    s.stop_on_start_failure = true;
    return s;
}

QuickTestReport quickTestReport(const tour::Participant& a, const std::vector<tour::GameResult>& results,
                                const std::vector<EngineTotals>& totals, bool self) {
    const auto id = a.id;
    int wins = 0, draws = 0, losses = 0, timeouts = 0, crashes = 0, illegal = 0, games = 0;
    for (const auto& r : results) {
        if (r.voided || (r.white != id && r.black != id)) continue;
        games++;
        const double score = r.scoreOf(id);
        (score == 1 ? wins : score == 0 ? losses : draws)++;
        if (!self && score != 0) continue;
        using T = fastchess::MatchTermination;
        if (r.termination == T::TIMEOUT) timeouts++;
        if (r.termination == T::DISCONNECT || r.termination == T::STALL) crashes++;
        if (r.termination == T::ILLEGAL_MOVE) illegal++;
    }

    uint64_t time = 0, moves = 0;
    for (std::size_t i = 0; i < totals.size() && i < (self ? 2u : 1u); ++i) {
        time += totals[i].time_ms;
        moves += totals[i].moves;
    }
    const auto& tc = a.engine.limit.tc;
    QuickTestReport report;
    report.ok      = games > 0 && timeouts == 0 && crashes == 0 && illegal == 0;
    report.message = limitText(a.engine.limit) + " · " +
                     trf("{} games +{} ={} -{} · {} lost on time, {} crashes, {} illegal moves", games, wins, draws,
                         losses, timeouts, crashes, illegal);
    // Repeating periods refill separately in each game. A total move count cannot tell how often.
    if (tc.moves > 0) {
        report.message += fmt::format(" · {} {:.1f} s", TR("Time used"), time / 1000.0);
    } else {
        const double clock =
            games * (self ? 2 : 1) * static_cast<double>(tc.time) + moves * static_cast<double>(tc.increment);
        report.message += " · " + trf("{:.0f} % of its clock used", clock > 0 ? 100.0 * time / clock : 0);
    }
    return report;
}

std::string RunController::start(const MatchSetup& setup, const std::vector<EngineEntry>& engines,
                                 const CpuTopology& topology, const fs::path& runs_root) {
    if (state_ == State::Running) return TR("A match is already running.");
    if (g_probes_in_flight > 0) return TR("An engine is being read, try again in a moment.");

    const auto dir =
        setup.format == TournamentFormat::Match
            ? runs_root / makeRunDirName(setup.engine_a.empty() ? "A" : setup.engine_a,
                                         setup.engine_b.empty() ? "B" : setup.engine_b)
            : runs_root / makeTournamentDirName(setup.name.empty() ? defaultTournamentName(setup) : setup.name);

    std::unique_ptr<tour::TournamentState> tournament;
    try {
        const auto run = buildRun(setup, engines, topology, dir);
        tournament     = tour::TournamentState::create(dir, run.spec);
    } catch (const std::exception& e) {
        return e.what();
    }

    return launch(std::move(tournament));
}

std::string RunController::resume(const fs::path& dir) {
    if (state_ == State::Running) return TR("A match is already running.");
    if (g_probes_in_flight > 0) return TR("An engine is being read, try again in a moment.");

    std::unique_ptr<tour::TournamentState> tournament;
    try {
        tournament = tour::TournamentState::open(dir);
    } catch (const std::exception& e) {
        return trf("Cannot resume the match: {}", e.what());
    }
    if (tournament->finished()) return TR("This match is already finished.");
    // Its PGN books in the cache again, made again if their files changed (the window has done it already).
    for (const auto& need : pgnBookNeeds(tournament->spec())) {
        if (const auto problem = pgnBookProblem(need.path, need.depth, need.chess960, need.variations);
            !problem.empty()) {
            return trf("Cannot resume the match: {}",
                       trf("The book of {} cannot be used: {}", need.participant, problem));
        }
    }

    for (const auto& warning : tournament->warnings()) Console::instance().add(warning, true);
    return launch(std::move(tournament));
}

std::string RunController::view(const fs::path& dir) {
    if (state_ == State::Running) return TR("A match is already running.");
    if (thread_.joinable()) thread_.join();

    std::unique_ptr<tour::TournamentState> tournament;
    try {
        try {
            tournament = tour::TournamentState::open(dir);
        } catch (const tour::FolderBusy&) {
            // Played by another program (a --run in a terminal...): shown as it stands, without touching it.
            tournament = tour::TournamentState::open(dir, true);
            Console::instance().add(
                trf("{} is open in another program: it is only shown here, as it was when opened.", dir.string()),
                true);
        }
    } catch (const std::exception& e) {
        return trf("Cannot open the tournament: {}", e.what());
    }

    info_         = runInfo(tournament->spec(), tournament->dir());
    info_.started = info_.finished = Clock::now();
    info_.total_games              = tournament->totalGames().value_or(0);
    observer_       = std::make_unique<GuiObserver>(tournament->spec().conditions.concurrency, *tournament);
    tournament_     = std::move(tournament);
    stop_requested_ = false;
    stop_when_idle_ = false;
    finished_event_ = false;
    state_          = State::Finished;
    {
        std::lock_guard<std::mutex> lock(outcome_mutex_);
        error_.clear();
    }
    return {};
}

void RunController::letGoOfFolder() {
    if (state_ != State::Running && tournament_) tournament_->letGo();
}

std::string RunController::applyEdit(const tour::Edit& edit) {
    if (!tournament_) return TR("No tournament is open.");
    try {
        tournament_->applyEdit(edit);
    } catch (const std::exception& e) {
        return e.what();
    }
    afterEdit();
    return {};
}

std::string RunController::undoEdit() {
    if (!tournament_) return TR("No tournament is open.");
    try {
        tournament_->undoEdit();
    } catch (const std::exception& e) {
        return e.what();
    }
    afterEdit();
    return {};
}

void stopEngineProcess(int64_t pid) {
    fastchess::process_list.lock();
    for (const auto& process : fastchess::process_list) {
#ifdef _WIN64  // as ProcessInformation
        if (static_cast<int64_t>(GetProcessId(process.identifier)) == pid) TerminateProcess(process.identifier, 1);
#else
        if (process.identifier == pid) (void)killProcessTree(process.identifier);
#endif
    }
    fastchess::process_list.unlock();
}

std::string RunController::endGame(int slot, uint64_t number, const std::string& result, const std::string& why) {
    if (!running() || !tournament_ || !observer_) return TR("No game is being played.");
    // Without it, fastchess stops the tournament when an engine disconnects.
    if (!tournament_->spec().conditions.recover) {
        return TR(
            "This tournament was started without \"Restart an engine that crashes\" (setup, PGN and misc): "
            "ending a game stops the engine on move, which would stop the tournament. Set the result once the "
            "game is over, in the Games tab.");
    }
    if (!tournament_->requestEnd(number, result, why)) return TR("This game is over already.");
    if (!observer_->stopEngineOnMove(slot, static_cast<std::size_t>(number + 1), stopEngineProcess)) {
        // Over meanwhile, or its engines not started yet. A request the runner took already applies.
        if (tournament_->takeEnd(number)) {
            return TR("This game is not being played: it is over, or its engines are still starting.");
        }
    }
    return {};
}

void RunController::afterEdit() {
    // The views know the participants by index: new ones get a name and counters.
    if (observer_) observer_->updateParticipants(tournament_->spec());
    info_.total_games  = tournament_->totalGames().value_or(0);
    info_.participants = static_cast<int>(tournament_->spec().participants.size());
}

std::string RunController::launch(std::unique_ptr<tour::TournamentState> tournament) {
    if (thread_.joinable()) thread_.join();

    const auto& spec  = tournament->spec();
    info_             = runInfo(spec, tournament->dir());
    info_.total_games = tournament->totalGames().value_or(0);  // a Swiss or a knockout plans more than it paired
    info_.started     = Clock::now();

    // The observer queues the games a resumed match already has.
    observer_   = std::make_unique<GuiObserver>(spec.conditions.concurrency, *tournament);
    tournament_ = std::move(tournament);

    {
        std::lock_guard<std::mutex> lock(outcome_mutex_);
        error_.clear();
    }

    stop_requested_ = false;
    stop_when_idle_ = false;
    finished_event_ = false;
    thread_done_    = false;
    state_          = State::Running;

    // The globals are replaced here, on the GUI thread, while nothing else reads them.
    configureFastchess(spec);

    thread_ = std::thread(&RunController::threadMain, this);
    return {};
}

void configureFastchess(const tour::TournamentSpec& spec) {
    // fastchess plays the games the runner gives it: no opening book, PGN or config file of its own.
    auto config         = spec.conditions;
    config.games        = 2;
    config.opening.file = "";
    config.pgn.file     = "";
    config.config_name  = "";
    config.output       = fastchess::OutputType::FASTCHESS;
    // fastchess does not store the timeouts in JSON: tournament.json brought back its defaults.
    config.startup_time = ENGINE_STARTUP_TIME;
    // CPU affinity among the cores chosen, which fastchess takes in their order: one game per core first.
    if (config.affinity && !spec.cores.empty()) {
        const auto cores = resolveSpecCores(detectTopology(), spec.cores);
        if (!cores.whole) config.affinity_cpus = cores.processors;
    }

    std::vector<fastchess::EngineConfiguration> engines;
    for (const auto& p : spec.participants) engines.push_back(p.engine);

    fastchess::atomic::stop                 = false;
    fastchess::atomic::abnormal_termination = false;
    fastchess::config::TournamentConfig     = std::make_unique<fastchess::config::Tournament>(config);
    fastchess::config::EngineConfigs        = std::make_unique<std::vector<fastchess::EngineConfiguration>>(engines);
    fastchess::observer::PauseGate::instance().reset();
}

std::string playTournament(tour::TournamentState& tournament, fastchess::observer::GameObserver* observer,
                           tour::RecordListener* listener, const std::function<void(tour::Runner*)>& on_runner) {
    // A tournament left to play through the night is not stopped by the machine's sleep; the display still sleeps.
    const KeepAwake awake(TR("A tournament is running"));
    std::string error;
    try {
        const auto& tb = fastchess::config::TournamentConfig->tb_adjudication;
        if (tb.enabled) {
            const auto lock = lockSyzygy();  // the window may be probing the tables, which this replaces
            if (fastchess::initSyzygy(tb.syzygy_dirs) == 0) {
                throw fastchess_exception(TR("Cannot load the Syzygy tablebases from ") + tb.syzygy_dirs);
            }
        }

        // The runner is fastchess' observer while it plays, and forwards everything to ours.
        tour::Runner runner(tournament, observer, listener);
        struct Told {
            const std::function<void(tour::Runner*)>& on_runner;
            ~Told() {
                if (on_runner) on_runner(nullptr);
            }
        } told{on_runner};
        if (on_runner) on_runner(&runner);
        runner.start();
        error = runner.error();
    } catch (const std::exception& e) {
        error = e.what();
    }

    // The tournament has joined its workers: no callback can arrive any more.
    {
        const auto lock = lockSyzygy();
        fastchess::tearDownSyzygy();
    }
    fastchess::stopProcesses();

    // The runner sets fastchess' stop flag to interrupt the games still running when it ends (SPRT decided, or
    // stopped); left set, it would make the engine probes that follow give up at once (fastchess' Windows process
    // reader checks it).
    fastchess::atomic::stop = false;
    return error;
}

void RunController::threadMain() {
    const auto error = playTournament(*tournament_, observer_.get(), observer_.get());

    {
        std::lock_guard<std::mutex> lock(outcome_mutex_);
        error_ = error;
    }

    thread_done_ = true;
}

void RunController::setPaused(bool paused) {
    if (state_ != State::Running) return;
    if (!paused && !stop_requested_) stop_when_idle_ = false;  // a resume takes the stop back too
    fastchess::observer::PauseGate::instance().setPaused(paused);
}

bool RunController::paused() const { return fastchess::observer::PauseGate::instance().paused(); }

bool RunController::tryEngineAgain(int participant) {
    if (state_ != State::Running || stop_requested_ || !tournament_) return false;
    return tournament_->startFailures().tryNow(participant, tour::StartFailures::Clock::now());
}

void RunController::stopNow() {
    if (state_ != State::Running) return;

    stop_requested_         = true;
    fastchess::atomic::stop = true;
    fastchess::observer::PauseGate::instance().wakeAll();
}

void RunController::stopWhenIdle() {
    if (state_ != State::Running) return;

    stop_when_idle_ = true;
    fastchess::observer::PauseGate::instance().stopWhenIdle();
}

int RunController::runningGames() const {
    return state_ == State::Running ? fastchess::observer::PauseGate::instance().running() : 0;
}

void RunController::update() {
    if (state_ != State::Running) return;

    // The running games are over, their results kept; a pair begun is completed by the tournament's resume.
    if (stop_when_idle_ && !stop_requested_ && runningGames() == 0) stopNow();

    if (thread_done_) {
        thread_.join();
        state_          = State::Finished;
        info_.finished  = Clock::now();
        finished_event_ = true;
        fastchess::observer::PauseGate::instance().setPaused(false);
    }
}

std::string RunController::error() const {
    std::lock_guard<std::mutex> lock(outcome_mutex_);
    return error_;
}

bool RunController::abnormal() const { return fastchess::atomic::abnormal_termination; }

bool RunController::takeFinishedEvent() {
    const bool event = finished_event_;
    finished_event_  = false;
    return event;
}

}  // namespace fcg
