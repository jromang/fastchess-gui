#pragma once

// Plain data the GUI persists between sessions: the engine list and the last match setup.

#include <algorithm>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <json.hpp>

#include <tour/model.hpp>

namespace fcg {

// Whether an engine's program is where its entry says, and still the one last read.
enum class ProgramState { Unknown, Ok, Changed, Missing, MissingDir };

// One "option name ..." line of an engine's uci output.
struct UciOptionInfo {
    std::string name;
    std::string type;  // spin, check, combo, string, button
    std::string default_value;
    std::string min;
    std::string max;
    std::vector<std::string> vars;
};
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(UciOptionInfo, name, type, default_value, min, max, vars)

// One option whose description changed when the engine's program was rebuilt or replaced (see engine_changes.hpp).
struct OptionChange {
    std::string name;
    UciOptionInfo before;  // as the read before found it; its name empty: the option is new
    UciOptionInfo after;   // as the new read found it; its name empty: the option is gone
    std::string value;     // the library's value of it when the new read came (has_value)
    bool has_value = false;
    int choice     = 0;  // 0: not decided, 1: the value played with kept, 2: the new default taken
};
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(OptionChange, name, before, after, value, has_value, choice)

// What the new read of a rebuilt or replaced program found against the read before, until the user dismisses it.
struct ProgramChanges {
    std::string when;  // the date of the read that found them
    std::string id_name_before, id_name_after;
    std::string id_author_before, id_author_after;
    std::vector<OptionChange> options;

    [[nodiscard]] bool nameChanged() const { return id_name_before != id_name_after; }
    [[nodiscard]] bool authorChanged() const { return id_author_before != id_author_after; }
    [[nodiscard]] bool empty() const { return options.empty() && !nameChanged() && !authorChanged(); }
};
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(ProgramChanges, when, id_name_before, id_name_after, id_author_before,
                                                id_author_after, options)

struct EngineEntry {
    std::string name;  // unique, also the name fastchess and the PGN use
    std::string cmd;   // absolute path to the binary (on its machine, for an engine that runs on one)
    std::string args;
    std::string dir;  // working directory, empty = the binary's directory
    // The machine it runs on (Settings > Machines; machines.hpp), by its id: `cmd` and `dir` are then the program and
    // the folder there, mirrored in the machine's list of engines, and it is started through the engine hub of the
    // process that plays it (engine_hub.hpp). Empty: this computer. Saved only when set.
    std::string machine;
    // This computer's program and folder while it runs on a machine: for when it comes back here, and to copy or
    // compare its build. Saved only when set.
    std::string local_cmd;
    std::string local_dir;
    // On a machine: the SHA-256 of the program there when it was last read (another one there: it was rebuilt), and
    // the round trip to the machine as the last check measured it (milliseconds). Saved only when set.
    std::string remote_sha;
    double round_trip_ms = 0;
    bool restart = false;
    std::string protocol;  // "uci", "xboard" (WinBoard), empty = not known yet: found out by the next probe

    // Seconds the engine may take to answer uciok when started, and the isready of each new game; 0 = the default,
    // ENGINE_STARTUP_TIME. Saved only when set.
    int start_timeout = 0;

    // Only the options whose value differs from the engine default.
    std::vector<std::pair<std::string, std::string>> options;

    // What the last probe reported, and the program it read (to notice a rebuild).
    tour::FileFingerprint program;
    std::string id_name;
    std::string id_author;
    std::vector<UciOptionInfo> uci_options;
    std::string read_by;  // the fastchess-gui version that last read them: each version reads an empty list once
    // The program id_name, id_author and uci_options were read from, when a read of a new program failed since
    // (`program` is then the new one, so that it is not read again at every focus change); size 0 otherwise. The
    // next read that works compares with them. Saved only when set.
    tour::FileFingerprint read_from;
    // What changed when the program was last rebuilt or replaced, shown on the engine card until dismissed. Saved
    // only when there is a notice.
    std::optional<ProgramChanges> changes;

    // Organisation.
    std::vector<std::string> groups;  // e.g. a pool, a rating list
    int elo = 0;                      // reference rating, 0 = none
    std::string notes;                // free text of the user's, found by the engine searches
    // The names the user said the PGN files of the ratings give this engine (a player "Stockfish 17 64-bit"): their
    // games are the engine's. Saved only when there are some.
    std::vector<std::string> aliases;
    // Kept in the library, but out of the engine pickers and of the checks of the whole library. A tournament that
    // has it already plays it as before.
    bool inactive = false;
    // It plays on a GPU (a network engine such as Lc0): no more such engines play at once than the GPUs of Settings.
    // Saved only when set.
    bool gpu = false;
    // Its logo: a file name in the profile's logos folder (Storage::logosDir), a copy of the picture chosen, so that
    // the original can move and the profile be moved whole. Saved only when set.
    std::string logo;

    // Last health check: -1 never, 0 failed, 1 passed.
    int check_ok = -1;
    std::string check_message;
    std::string check_when;
    std::string check_report;  // the UCI compliance steps

    // Last quick test (a short match): -1 never, 0 something went wrong, 1 passed.
    int test_ok = -1;
    std::string test_message;
    std::string test_when;

    ProgramState program_state = ProgramState::Unknown;  // not saved: refreshProgram() finds it out

    [[nodiscard]] const std::string* option(const std::string& key) const {
        for (const auto& [k, v] : options) {
            if (k == key) return &v;
        }
        return nullptr;
    }

    void setOption(const std::string& key, const std::string& value) {
        for (auto& [k, v] : options) {
            if (k == key) {
                v = value;
                return;
            }
        }
        options.emplace_back(key, value);
    }

    void clearOption(const std::string& key) {
        std::erase_if(options, [&](const auto& kv) { return kv.first == key; });
    }

    // The Threads it plays with when a tournament does not give them: its setting, else its default (some engines
    // take every core), else 1.
    [[nodiscard]] int threads() const {
        const std::string* value = option("Threads");
        for (const auto& o : uci_options) {
            if (!value && o.name == "Threads") value = &o.default_value;
        }
        if (value) {
            try {
                return std::max(1, std::stoi(*value));
            } catch (...) {
            }
        }
        return 1;
    }
};
#define FCG_ENGINE_ENTRY_FIELDS                                                                                       \
    name, cmd, args, dir, restart, protocol, options, program, id_name, id_author, uci_options, read_by, groups, elo, \
        notes, inactive, check_ok, check_message, check_when, check_report, test_ok, test_message, test_when
template <typename BasicJsonType,
          nlohmann::detail::enable_if_t<nlohmann::detail::is_basic_json<BasicJsonType>::value, int> = 0>
void to_json(BasicJsonType& nlohmann_json_j, const EngineEntry& nlohmann_json_t) {
    NLOHMANN_JSON_EXPAND(NLOHMANN_JSON_PASTE(NLOHMANN_JSON_TO, FCG_ENGINE_ENTRY_FIELDS))
    if (nlohmann_json_t.start_timeout > 0) nlohmann_json_j["start_timeout"] = nlohmann_json_t.start_timeout;
    if (!nlohmann_json_t.aliases.empty()) nlohmann_json_j["aliases"] = nlohmann_json_t.aliases;
    if (!nlohmann_json_t.logo.empty()) nlohmann_json_j["logo"] = nlohmann_json_t.logo;
    if (nlohmann_json_t.read_from.size > 0) nlohmann_json_j["read_from"] = nlohmann_json_t.read_from;
    if (nlohmann_json_t.changes) nlohmann_json_j["changes"] = *nlohmann_json_t.changes;
    if (nlohmann_json_t.gpu) nlohmann_json_j["gpu"] = true;
    if (!nlohmann_json_t.machine.empty()) nlohmann_json_j["machine"] = nlohmann_json_t.machine;
    if (!nlohmann_json_t.local_cmd.empty()) nlohmann_json_j["local_cmd"] = nlohmann_json_t.local_cmd;
    if (!nlohmann_json_t.local_dir.empty()) nlohmann_json_j["local_dir"] = nlohmann_json_t.local_dir;
    if (!nlohmann_json_t.remote_sha.empty()) nlohmann_json_j["remote_sha"] = nlohmann_json_t.remote_sha;
    if (nlohmann_json_t.round_trip_ms > 0) nlohmann_json_j["round_trip_ms"] = nlohmann_json_t.round_trip_ms;
}
template <typename BasicJsonType,
          nlohmann::detail::enable_if_t<nlohmann::detail::is_basic_json<BasicJsonType>::value, int> = 0>
void from_json(const BasicJsonType& nlohmann_json_j, EngineEntry& nlohmann_json_t) {
    const EngineEntry nlohmann_json_default_obj{};
    NLOHMANN_JSON_EXPAND(NLOHMANN_JSON_PASTE(NLOHMANN_JSON_FROM_WITH_DEFAULT, FCG_ENGINE_ENTRY_FIELDS))
    NLOHMANN_JSON_FROM_WITH_DEFAULT(start_timeout)
    NLOHMANN_JSON_FROM_WITH_DEFAULT(aliases)
    NLOHMANN_JSON_FROM_WITH_DEFAULT(logo)
    NLOHMANN_JSON_FROM_WITH_DEFAULT(read_from)
    NLOHMANN_JSON_FROM_WITH_DEFAULT(gpu)
    NLOHMANN_JSON_FROM_WITH_DEFAULT(machine)
    NLOHMANN_JSON_FROM_WITH_DEFAULT(local_cmd)
    NLOHMANN_JSON_FROM_WITH_DEFAULT(local_dir)
    NLOHMANN_JSON_FROM_WITH_DEFAULT(remote_sha)
    NLOHMANN_JSON_FROM_WITH_DEFAULT(round_trip_ms)
    if (const auto it = nlohmann_json_j.find("changes"); it != nlohmann_json_j.end() && it->is_object())
        nlohmann_json_t.changes = it->template get<ProgramChanges>();
}
#undef FCG_ENGINE_ENTRY_FIELDS

// An opening book of the library: registered once, chosen by name in the setup.
struct BookEntry {
    std::string name;
    std::string path;
    std::string description;
    int plies = -1;  // PGN: plies kept, -1 all; Polyglot: depth, -1 the default
    bool variations = false;  // PGN: each variation of its games an opening of its own too (#154)

    // What the last reading found; positions is 0 until the book has been read.
    tour::FileFingerprint file;
    uint64_t positions = 0;
    uint64_t problems  = 0;  // illegal, duplicate, mirrored or finished positions
    bool chess960      = false;
};
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(BookEntry, name, path, description, plies, variations, file, positions,
                                                problems, chess960)

enum class MatchMode { Fixed = 0, Infinite = 1, Sprt = 2 };
enum class TournamentFormat { Match = 0, RoundRobin = 1, Gauntlet = 2, Swiss = 3, Knockout = 4, TeamMatch = 5 };

// A participant's own opening book: a Polyglot book of the library, which plays for the engine while the game is
// in it (see tour/book_adapter.hpp). The tournament's openings, if any, come first.
struct OwnBook {
    std::string path;  // empty: none, the engine plays every move
    std::string name;  // the library's name for it when it was chosen: the participant's name tells it apart
    int depth = 0;     // plies from the start of the game, the opening's included; 0 = the whole book

    [[nodiscard]] bool empty() const noexcept { return path.empty(); }
};
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(OwnBook, path, name, depth)

// One engine of a round robin or gauntlet, with what it does differently from the others.
struct ParticipantSetup {
    std::string name;        // engine list entry
    int hash         = 0;    // MB, 0 = the common setting (or the engine's own)
    int threads      = 0;    // 0 = the common setting (or the engine's own)
    int time_percent = 100;  // time odds: share of the time control it gets
    uint64_t nodes   = 0;    // fixed nodes: 0 = the common value
    int depth        = 0;    // fixed depth: 0 = the common value
    OwnBook book     = {};
    // A team match: 1 team A, 2 team B, 0 not chosen (see setupTeams(): the upper half of the list against the lower
    // half, or the smaller team when some were chosen).
    int team = 0;
};
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(ParticipantSetup, name, hash, threads, time_percent, nodes, depth, book,
                                                team)
enum class LimitKind { Time = 0, Nodes = 1, MoveTime = 2, Depth = 3 };
// A node count or a depth: the same moves however fast the machine, so no clock to share fairly.
inline bool clockFree(LimitKind limit) { return limit == LimitKind::Nodes || limit == LimitKind::Depth; }
enum class PgnStyle { Fastchess = 0, ChessBase = 1 };

struct MatchSetup {
    // 1: the PGN fields the charts of the Games tab read are on by default (0.5.6). A setup saved before, with all of
    // them off (the old default), is read with them on: see from_json.
    int revision = 1;

    TournamentFormat format = TournamentFormat::Match;
    std::string name;  // tournament name, empty = made from the engines
    // The profile each section came from (profiles.hpp), by section key ("time"...); a section changed since plays
    // its own values. Saved only when there are some.
    std::map<std::string, std::string> profiles;

    std::string engine_a;  // match: the engine under test, statistics are from its point of view
    std::string engine_b;  // match: the reference
    OwnBook book_a = {};   // match: their own books
    OwnBook book_b = {};

    std::vector<ParticipantSetup> participants;  // round robin and gauntlet, seeds first
    // Round robin, gauntlet: every pairing is played 2 x cycles times; Swiss: number of rounds; knockout: game
    // pairs per match.
    int cycles         = 1;
    int seeds          = 1;  // gauntlet: the first `seeds` participants play all the others
    // Team match: board by board rather than every engine of a team against every engine of the other; the teams'
    // names, empty for "Team A" and "Team B".
    bool team_boards = false;
    std::string team_a;
    std::string team_b;
    int common_hash    = 0;  // MB, forced on every participant unless overridden; 0 = each engine's own
    int common_threads = 0;
    // Forced on the engines that have the option: SyzygyPath = tb_paths, OwnBook = false.
    bool engine_syzygy      = false;
    bool engine_ownbook_off = false;

    MatchMode mode         = MatchMode::Sprt;
    int fixed_games        = 1000;
    double sprt_elo0       = 0.0;
    double sprt_elo1       = 3.0;
    double sprt_alpha      = 0.05;
    double sprt_beta       = 0.05;
    std::string sprt_model = "normalized";
    int sprt_max_games     = 0;  // 0 = no limit
    // Added to both bounds given to the SPRT (a version known to be stronger or weaker by that much), and no decision
    // before this many games, the LLR still shown (tour/sprt_rules.hpp); 0: none.
    double sprt_bias   = 0;
    int sprt_min_games = 0;
    // A match: A and B in turn with White, or always the same one (tour::TournamentSpec::colours).
    tour::Colours colours = tour::Colours::Alternate;
    // The SPRT calculator's guesses about the games to come; fishtest's values for its openings by default.
    double sprt_draw_ratio = 0.49;
    double sprt_rms_bias   = 191;  // Elo

    LimitKind limit  = LimitKind::Nodes;
    double tc_base_s = 10.0;
    double tc_inc_s  = 0.1;
    int tc_moves     = 0;  // moves per period, 0 = whole game
    int tc_margin_ms = 0;  // clock and time per move
    uint64_t nodes   = 200000;
    double move_s    = 1.0;  // time per move
    int depth        = 10;   // plies

    bool concurrency_auto = true;
    int concurrency       = 1;
    bool affinity         = false;
    // The processors its engines may use (cores.hpp): "all", "p", "e", or "chosen" ones, `cores_list` (taskset -c's
    // list), kept while another choice is made.
    std::string cores = "all";
    std::string cores_list;

    std::string book;
    bool book_random       = true;
    int book_plies         = -1;
    // A PGN book: each variation of its games an opening of its own too, not only their main lines (#154).
    bool book_variations   = false;
    int book_start         = 1;
    bool chess960          = false;  // Fischer random; without a book, the 960 starting positions
    bool opening_per_round = false;  // round robin, gauntlet, Swiss: one opening for every pair of a round
    uint64_t seed          = 0;      // 0 = new seed for every run
    // How the moves of the Polyglot books are chosen, the tournament's and the participants' own: -100 the best move
    // only, 0 by their weights, 100 every move alike (tour::choiceWeights()).
    int book_randomness = 0;
    // Unbalanced openings flagged as the games end (tour/unbalanced.hpp): both engines beyond unbalanced_cp for the
    // same side for their first unbalanced_moves moves after the book; with unbalanced_replace, the pair is voided and
    // played again from another opening.
    bool unbalanced_enabled = false;
    int unbalanced_cp       = 200;
    int unbalanced_moves    = 4;
    bool unbalanced_replace = false;

    bool draw_enabled   = false;
    int draw_movenumber = 40;
    int draw_movecount  = 8;
    int draw_score      = 10;

    bool resign_enabled  = false;
    int resign_movecount = 3;
    int resign_score     = 600;
    bool resign_twosided = false;

    bool maxmoves_enabled = false;
    int maxmoves          = 200;

    bool tb_enabled = false;
    std::string tb_paths;
    int tb_pieces    = 0;  // 0 = every piece count the tables cover
    bool tb_ignore50 = false;
    int tb_result    = 3;  // 1 win/loss, 2 draw, 3 both

    std::string pgn_event = "fastchess-gui";
    PgnStyle export_style = PgnStyle::ChessBase;
    // The extra fields of the move comments. The charts of the Games tab read them back from the PGN.
    bool pgn_nodes    = true;
    bool pgn_seldepth = true;
    bool pgn_nps      = true;
    bool pgn_pv       = true;
    bool pgn_tbhits   = true;
    bool pgn_decision = true;  // dt=: when the engine settled on its move
    bool pgn_wdl      = true;  // wdl=W/D/L, for the engines that report it
    std::string pgn_out;       // a PGN file every tournament also appends its games to; empty = none

    bool recover        = true;
    bool log_every_game = false;  // the engine log of every game, not only of those that end badly
    // An engine that cannot start stops the tournament, rather than have its games set aside while the others go on.
    bool stop_on_start_failure = false;
    bool check_mate_pvs = false;  // fastchess' -check-mate-pvs: a mate score's PV must end in mate
    bool notify         = true;
    bool resume_at_launch = true;  // the tournament running when the program ended, then the queue

    std::string language = "auto";       // "auto" (system), "en" or "fr"
    std::string theme    = "light";      // "light", "dark" or "system"
    int ui_zoom          = 100;          // size of the interface, in percent of the default (on top of the screen's)
    bool tile_info       = false;        // live mosaic: the 50-move counter, material and pieces under every board
    bool live_seed_side  = true;         // live boards of a gauntlet turned to the seed's side
    bool live_arrows     = true;         // live board: the PV move of the side to move and the reply it expects
    bool nav_buttons     = true;         // first, previous, next, last and Flip under the boards that show a game
    bool live_white_score = false;        // live game: the engines' scores from White's side, not the side to move's
    std::map<std::string, float> panes;  // the list's share of the width on list + detail pages, by page
    // Big screen: the size of its text (on top of what the window gives), what it follows (BigFollow: this game,
    // every game in turn, the most interesting) and how many seconds a game stays before the next one is chosen.
    float big_scale = 1.0f;
    int big_follow  = 0;
    int big_seconds = 20;
    bool big_lines  = true;  // big screen: the engines' principal variations under the search

    // Broadcast.
    bool broadcast_files = false;  // live.pgn, standings.html, tournament.json
    std::string broadcast_dir;     // empty = "live" in the tournament folder
    bool broadcast_tlcs    = false;
    int tlcs_port          = 16001;
    bool tlcs_lanes        = false;  // a port per concurrent game, from tlcs_port on
    bool broadcast_web     = false;
    int web_port           = 8080;
    // Where the web page's viewers talk: a chat's https link (a Discord invite, a Twitch channel, a forum thread),
    // and the Discord server whose widget the page shows; empty for none.
    std::string web_chat_link;
    std::string web_discord_id;
    int broadcast_follow   = 0;  // TLCS game: 0 automatic, 1 the game shown in the Live tab
    bool broadcast_lichess = false;
    std::string lichess_round;    // a round's URL or id; empty: a new broadcast named after the tournament
    bool lichess_listed = false;  // among lichess' community broadcasts, rather than for those with the link
    // The web page on the internet, through an SSH tunnel while a tournament runs: 0 localhost.run, 1 another SSH
    // server (host, port, user, port forwarded on the server).
    bool broadcast_tunnel  = false;
    int tunnel_service     = 0;
    std::string tunnel_host;
    int tunnel_port        = 22;
    std::string tunnel_user;
    int tunnel_remote_port = 80;

    // Run on: the id of a remote machine of Settings (machines.hpp) the tournament plays on, empty for this computer.
    // Saved only when set.
    std::string machine;
};

// Gives `next`, a setup loaded from a template or started from the queue, the settings of the program that `current`
// has: its look (language, theme, size, panes, live boards, big screen), the notifications and the resume at launch.
// These follow the settings, not a stored setup.
inline void keepProgramSettings(MatchSetup& next, const MatchSetup& current) {
    next.language         = current.language;
    next.theme            = current.theme;
    next.ui_zoom          = current.ui_zoom;
    next.tile_info        = current.tile_info;
    next.live_seed_side   = current.live_seed_side;
    next.live_arrows      = current.live_arrows;
    next.nav_buttons      = current.nav_buttons;
    next.big_scale        = current.big_scale;
    next.big_follow       = current.big_follow;
    next.big_seconds      = current.big_seconds;
    next.big_lines        = current.big_lines;
    next.live_white_score = current.live_white_score;
    next.panes            = current.panes;
    next.notify           = current.notify;
    next.resume_at_launch = current.resume_at_launch;
}
// More fields than NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT takes (64): its expansion, in two halves.
#define FCG_MATCH_SETUP_FIELDS_1                                                                                    \
    revision, format, name, engine_a, engine_b, participants, cycles, seeds, common_hash, common_threads, mode,     \
        fixed_games, sprt_elo0, sprt_elo1, sprt_alpha, sprt_beta, sprt_model, sprt_max_games, sprt_draw_ratio,      \
        sprt_rms_bias, limit, tc_base_s, tc_inc_s, tc_moves, tc_margin_ms, nodes, move_s, depth, concurrency_auto,  \
        concurrency, affinity, cores, cores_list, book, book_random, book_plies, book_start, chess960,              \
        opening_per_round, seed, pgn_out, engine_syzygy, engine_ownbook_off, book_a, book_b, big_scale, big_follow, \
        big_seconds, book_randomness, unbalanced_enabled, unbalanced_cp, unbalanced_moves, unbalanced_replace,      \
        sprt_bias, sprt_min_games
#define FCG_MATCH_SETUP_FIELDS_2                                                                                       \
    draw_enabled, draw_movenumber, draw_movecount, draw_score, resign_enabled, resign_movecount, resign_score,         \
        resign_twosided, maxmoves_enabled, maxmoves, tb_enabled, tb_paths, tb_pieces, tb_ignore50, tb_result,          \
        pgn_event, export_style, pgn_nodes, pgn_seldepth, pgn_nps, pgn_pv, pgn_tbhits, pgn_decision, pgn_wdl, recover, \
        log_every_game, stop_on_start_failure, check_mate_pvs, notify, language, theme, ui_zoom, tile_info,            \
        live_seed_side, live_arrows, nav_buttons, panes, broadcast_files, broadcast_dir, broadcast_tlcs, tlcs_port,    \
        tlcs_lanes, broadcast_web, web_port, broadcast_follow, broadcast_lichess, lichess_round, lichess_listed,       \
        resume_at_launch, broadcast_tunnel, tunnel_service, tunnel_host, tunnel_port, tunnel_user, tunnel_remote_port, \
        web_chat_link, web_discord_id
template <typename BasicJsonType,
          nlohmann::detail::enable_if_t<nlohmann::detail::is_basic_json<BasicJsonType>::value, int> = 0>
void to_json(BasicJsonType& nlohmann_json_j, const MatchSetup& nlohmann_json_t) {
    NLOHMANN_JSON_EXPAND(NLOHMANN_JSON_PASTE(NLOHMANN_JSON_TO, FCG_MATCH_SETUP_FIELDS_1))
    NLOHMANN_JSON_EXPAND(NLOHMANN_JSON_PASTE(NLOHMANN_JSON_TO, FCG_MATCH_SETUP_FIELDS_2))
    if (!nlohmann_json_t.profiles.empty()) nlohmann_json_j["profiles"] = nlohmann_json_t.profiles;
    NLOHMANN_JSON_TO(team_boards)
    NLOHMANN_JSON_TO(team_a)
    NLOHMANN_JSON_TO(team_b)
    NLOHMANN_JSON_TO(colours)
    NLOHMANN_JSON_TO(live_white_score)
    NLOHMANN_JSON_TO(big_lines)
    NLOHMANN_JSON_TO(book_variations)
    if (!nlohmann_json_t.machine.empty()) nlohmann_json_j["machine"] = nlohmann_json_t.machine;
}
template <typename BasicJsonType,
          nlohmann::detail::enable_if_t<nlohmann::detail::is_basic_json<BasicJsonType>::value, int> = 0>
void from_json(const BasicJsonType& nlohmann_json_j, MatchSetup& nlohmann_json_t) {
    const MatchSetup nlohmann_json_default_obj{};
    NLOHMANN_JSON_EXPAND(NLOHMANN_JSON_PASTE(NLOHMANN_JSON_FROM_WITH_DEFAULT, FCG_MATCH_SETUP_FIELDS_1))
    NLOHMANN_JSON_EXPAND(NLOHMANN_JSON_PASTE(NLOHMANN_JSON_FROM_WITH_DEFAULT, FCG_MATCH_SETUP_FIELDS_2))
    NLOHMANN_JSON_FROM_WITH_DEFAULT(profiles)
    NLOHMANN_JSON_FROM_WITH_DEFAULT(team_boards)
    NLOHMANN_JSON_FROM_WITH_DEFAULT(team_a)
    NLOHMANN_JSON_FROM_WITH_DEFAULT(team_b)
    NLOHMANN_JSON_FROM_WITH_DEFAULT(colours)
    NLOHMANN_JSON_FROM_WITH_DEFAULT(live_white_score)
    NLOHMANN_JSON_FROM_WITH_DEFAULT(big_lines)
    NLOHMANN_JSON_FROM_WITH_DEFAULT(book_variations)
    NLOHMANN_JSON_FROM_WITH_DEFAULT(machine)
}
#undef FCG_MATCH_SETUP_FIELDS_1
#undef FCG_MATCH_SETUP_FIELDS_2

// `setup`, read from `saved`, a setup the program saved in the profile (setup.json, the queue, a template) before
// revision 1, when the PGN fields the charts read were off by default: with none of them on, they were most likely
// never chosen, and the charts of the games to come would stay empty, so they are turned on. One turned on is a
// choice, kept. A field `saved` does not have was added since (tbhits, decision time) and was off then too. A setup
// file the user wrote, given to --run, is taken as it is.
inline void upgradeSavedSetup(const nlohmann::json& saved, MatchSetup& setup) {
    if (!saved.is_object() || saved.contains("revision")) return;
    const auto on = [&](const char* key, bool value) { return value && saved.contains(key); };
    if (on("pgn_nodes", setup.pgn_nodes) || on("pgn_seldepth", setup.pgn_seldepth) || on("pgn_nps", setup.pgn_nps) ||
        on("pgn_pv", setup.pgn_pv) || on("pgn_tbhits", setup.pgn_tbhits) || on("pgn_decision", setup.pgn_decision)) {
        return;
    }
    setup.pgn_nodes = setup.pgn_seldepth = setup.pgn_nps = setup.pgn_pv = setup.pgn_tbhits = setup.pgn_decision = true;
}

// A tournament waiting to be started after the running one.
struct QueuedTournament {
    std::string label;
    MatchSetup setup;
};
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(QueuedTournament, label, setup)

// A tournament the window plays, kept while it plays (running.json lists them), so that one still there when the
// program starts again was interrupted: by a crash, a power cut, a reboot, or by quitting while it ran; or plays on
// without the window (detached), which connects to it again.
struct RunningMarker {
    std::string dir;
    bool paused = false;  // the user paused it: it waits for them at the next launch too
    // Resumed at launch and not yet seen playing for a while: if the program ends meanwhile (the resume crashed
    // it), the next launch does not resume it again.
    bool resuming = false;
    double weight = 1;  // its share of the machine against the others' (budget.hpp)
};
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(RunningMarker, dir, paused, resuming, weight)

// The marker names the tournament in `dir`: another window of the profile may have written its own since.
[[nodiscard]] inline bool markerNames(const std::optional<RunningMarker>& marker, const std::string& dir) {
    return marker && marker->dir == dir;
}

// What the tournaments may use of the machine together (Settings): engine threads, memory, GPUs. 0 is the default:
// the physical cores less one (one left to the window and the system), MEMORY_SHARE percent of the installed memory,
// and no GPU counted.
struct MachineBudget {
    int cores     = 0;
    int memory_mb = 0;
    int gpus      = 0;
    // The processors of the engines started outside tournaments (cores.hpp): "all", "p", "e" or "chosen", with the
    // list of those chosen.
    std::string outside_cores = "all";
    std::string outside_cores_list;
    // The queue starts its next tournament as soon as the budget has cores no tournament playing can take, rather than
    // once the tournament playing ended.
    bool queue_when_free              = false;
    static constexpr int MEMORY_SHARE = 75;

    bool operator==(const MachineBudget&) const = default;
};

// What to do at launch about the tournament running when the program ended.
enum class LaunchResume {
    Nothing,  // it waits for the user, the marker removed
    Resume,
    Queue,    // it is over: the queue starts, the marker removed
    Busy,     // another window plays it: its marker, left alone
    Crashed,  // the program ended while it resumed it at the last launch: it waits for the user, the marker removed
};

// Resume it when the setting allows and it was not paused, unless --autostart starts the setup; when it is over or
// gone (it ended as the program did), the queue starts instead. `busy`: another program holds its folder.
[[nodiscard]] inline LaunchResume launchResume(bool enabled, bool autostart, const std::optional<RunningMarker>& marker,
                                               bool unfinished, bool queue_empty, bool busy = false) {
    if (!marker) return LaunchResume::Nothing;
    if (busy) return LaunchResume::Busy;
    if (!enabled || autostart || marker->paused) return LaunchResume::Nothing;
    if (unfinished) return marker->resuming ? LaunchResume::Crashed : LaunchResume::Resume;
    return queue_empty ? LaunchResume::Nothing : LaunchResume::Queue;
}

// Whether the marker stays when the run ends: only when the window quits while it runs, to be resumed at the next
// launch. A stop the user asked for removes it, even if they quit before the engines stopped.
[[nodiscard]] inline bool keepMarkerAtEnd(bool quitting, bool stopped_by_user) { return quitting && !stopped_by_user; }

// What a start (of a tournament, a resume, the queue, a quick test) does about the engine read and the check in flight.
// Both read fastchess' configuration, which the start replaces, so neither may go on while it starts. The start waits
// only for what it needs: the read of an engine it plays from the library (`needs`), whose options, protocol and name
// come from that read; a read still queued for one of them is done first. Any other read, and any check, is
// interrupted and done again later. A resume needs nothing from the library: it plays the engines copied in its
// folder. While a test suite runs, it waits for its end: the suite's searches read that configuration too, and the
// end of a tournament ends every engine process, the suite's with them. It also waits for the participants' PGN books
// being turned into Polyglot books (book_jobs.hpp), which involve no engine.
struct StartGate {
    enum class Action {
        Start,      // nothing to wait for
        Wait,       // for the read (or the check) of `engine`, for a book being prepared, or for the test suite
        Read,       // reads `engine` first, then waits for it
        Interrupt,  // ends the read and/or the check in flight, which are done again later
    };
    Action action = Action::Start;
    std::string engine;
    bool check           = false;  // Wait: `engine` is being checked, not read
    bool book            = false;  // Wait: for the book of the participant `engine`, being prepared
    bool suite           = false;  // Wait: for the test suite
    bool interrupt_read  = false;
    bool interrupt_check = false;
};

// The library engines a setup plays: A and B of a match, the participants otherwise.
[[nodiscard]] inline std::vector<std::string> enginesOfSetup(const MatchSetup& setup) {
    if (setup.format == TournamentFormat::Match) return {setup.engine_a, setup.engine_b};
    std::vector<std::string> names;
    for (const auto& p : setup.participants) names.push_back(p.name);
    return names;
}

// `reading` and `checking`: the engines being read and checked, empty when none; `queued`: those waiting to be read;
// `books`: the participants whose PGN books the start needs and that are still being turned into Polyglot books.
[[nodiscard]] inline StartGate startGate(const std::vector<std::string>& needs, const std::string& reading,
                                         const std::string& checking, const std::vector<std::string>& queued,
                                         bool suite_running, const std::vector<std::string>& books = {}) {
    const auto needed = [&](const std::string& name) {
        return std::find(needs.begin(), needs.end(), name) != needs.end();
    };
    StartGate gate;
    // Nothing is interrupted meanwhile: an interruption would end the suite's engines too.
    if (suite_running) {
        gate.action = StartGate::Action::Wait;
        gate.suite  = true;
        return gate;
    }
    if (!reading.empty() && needed(reading)) {
        gate.action = StartGate::Action::Wait;
        gate.engine = reading;
        return gate;
    }
    // A read it needs, while nothing is read nor checked: started now, the books go on meanwhile.
    if (reading.empty() && checking.empty()) {
        if (const auto it = std::find_if(queued.begin(), queued.end(), needed); it != queued.end()) {
            gate.action = StartGate::Action::Read;
            gate.engine = *it;
            return gate;
        }
    }
    // A book being prepared: the reads and checks in flight may end meanwhile, rather than be interrupted for
    // nothing.
    if (!books.empty()) {
        gate.action = StartGate::Action::Wait;
        gate.engine = books.front();
        gate.book   = true;
        return gate;
    }
    // Ended only when nothing it needs is in flight: an interruption ends every engine process of the reads and checks.
    if (!reading.empty() || !checking.empty()) {
        gate.action          = StartGate::Action::Interrupt;
        gate.interrupt_read  = !reading.empty();
        gate.interrupt_check = !checking.empty();
    }
    return gate;
}

// A PGN book a start needs turned into a Polyglot book first (tour/pgn_book.hpp): a participant's own book.
struct OwnBookNeed {
    std::string participant;  // the name it plays under
    std::string path;
    int depth       = 0;
    bool chess960   = false;
    bool variations = false;  // its games' variations counted too (#154)
};

// A start put off (see startGate). `key` names what it starts: "start", "queue", "resume:" and the folder, "test:"
// and the engine of a quick test; `needs`: the engines whose reads it waits for; `books`: the PGN books it waits for.
struct StartRequest {
    std::string key;
    std::vector<std::string> needs;
    std::vector<OwnBookNeed> books;

    // An engine renamed while it waits (the first read of an engine gives it its id name): what it needs follows, and
    // so does the quick test of that engine. True when the key changed: the start must then find the engine under
    // its new name.
    bool rename(const std::string& old, const std::string& now) {
        for (auto& name : needs)
            if (name == old) name = now;
        if (key != "test:" + old) return false;
        key = "test:" + now;
        return true;
    }
};

// What a start asked for does while another one waits (`waiting`, the key of the start put off, empty when none).
enum class StartAsked {
    Go,       // nothing waits: it starts, or waits for what it needs itself
    Waiting,  // the same start, asked again: it goes on waiting, as it was
    Refused,  // another start waits: it is not dropped for this one, which does not start (Cancel it first)
};
[[nodiscard]] inline StartAsked startAsked(const std::string& waiting, const std::string& key) {
    if (waiting.empty()) return StartAsked::Go;
    return waiting == key ? StartAsked::Waiting : StartAsked::Refused;
}

// A test suite starts only when no tournament (nor quick test) runs and no start waits: it would replace nothing,
// but a tournament's end ends every engine process, the suite's too, and a start waiting for the suite would wait
// for it.
[[nodiscard]] inline bool suiteMayStart(bool tournament_running, bool start_waiting) {
    return !tournament_running && !start_waiting;
}

// The queue starts its tournaments one by one, the first it can from `from` on. A start waits only for the reads of
// the engines of the one it is about to start, never for those of the tournaments after it.
[[nodiscard]] inline std::vector<std::string> queueNeeds(const std::vector<QueuedTournament>& queue,
                                                         std::size_t index) {
    return index < queue.size() ? enginesOfSetup(queue[index].setup) : std::vector<std::string>{};
}

// After the tournament at `index` could not start (the options of one of its engines cannot be read, or the start
// refused it): it stays in the queue, and a queue going on by itself tries the next one; "Start now" tries only the
// first. None when nothing is left to try.
[[nodiscard]] inline std::optional<std::size_t> queueNextAfterFailure(std::size_t index, std::size_t size, bool go_on) {
    if (!go_on || index + 1 >= size) return std::nullopt;
    return index + 1;
}

}  // namespace fcg
