#include <doctest/doctest.hpp>

#include <atomic>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <set>
#include <thread>

#include <fmt/include/fmt/format.h>
#include <imgui.h>
#include <implot.h>

#include <core/config/config.hpp>
#include <core/globals/globals.hpp>
#include <core/observer.hpp>
#include <engine/uci_engine.hpp>
#include <game/pgn/pgn_builder.hpp>
#include <matchmaking/elo/elo_pentanomial.hpp>
#include <matchmaking/elo/elo_wdl.hpp>
#include <matchmaking/match/match.hpp>
#include <matchmaking/sprt/sprt.hpp>

#include "app.hpp"
#include "board_view.hpp"
#include "cpu_time.hpp"
#include "engine_import.hpp"
#include "engines.hpp"
#include "live.hpp"
#include "pgn_store.hpp"
#include "run.hpp"
#include "stats.hpp"
#include "storage.hpp"
#include "topology.hpp"
#include "ui.hpp"

#ifdef _WIN32
#    include <windows.h>
#else
#    include <unistd.h>
#endif

using namespace fcg;
namespace fs = std::filesystem;

namespace {

fs::path tempDir(const char* name) {
    auto dir = fs::temp_directory_path() /
               fmt::format("fcg-tests-{}-{}", name, std::chrono::steady_clock::now().time_since_epoch().count());
    fs::create_directories(dir);
    return dir;
}

// A small finished game: 1. e4 e5 2. Qh5 Nc6 3. Bc4 Nf6 4. Qxf7#, with scores from the mover's point of view.
fastchess::MatchData sampleGame(bool timed) {
    fastchess::MatchData data(chess::constants::STARTPOS);

    const char* moves[]   = {"e2e4", "e7e5", "d1h5", "b8c6", "f1c4", "g8f6", "h5f7"};
    const int64_t cp[]    = {35, -20, 50, -80, 150, -300, 0};
    const bool mate[]     = {false, false, false, false, false, false, true};
    const int64_t mates[] = {0, 0, 0, 0, 0, 0, 1};

    for (int i = 0; i < 7; ++i) {
        fastchess::MoveData m(moves[i]);
        m.depth          = 10 + i;
        m.elapsed_millis = 1234 + i;
        m.timeleft       = 59000 - i * 1000;
        m.score          = mate[i] ? fastchess::Score{fastchess::ScoreType::MATE, mates[i]}
                                   : fastchess::Score{fastchess::ScoreType::CP, cp[i]};
        data.moves.push_back(m);
    }

    data.players.white.config.name = "A";
    data.players.black.config.name = "B";
    if (timed) {
        data.players.white.config.limit.tc.time = 60000;
        data.players.black.config.limit.tc.time = 60000;
    }
    data.players.white.result = chess::GameResult::WIN;
    data.players.black.result = chess::GameResult::LOSE;
    data.termination          = fastchess::MatchTermination::NORMAL;
    data.reason               = "White mates";
    return data;
}

}  // namespace

TEST_CASE("topology: physical cores are distinct (package, core) pairs") {
    std::vector<std::pair<int, int>> cpus;
    for (int smt = 0; smt < 2; ++smt) {
        for (int core = 0; core < 16; ++core) cpus.emplace_back(0, core);
    }

    const auto t = topologyFromCores(cpus);
    CHECK(t.logical == 32);
    CHECK(t.physical == 16);
    CHECK(t.defaultConcurrency(true) == 32);
    CHECK(t.defaultConcurrency(false) == 15);

    // Two sockets reuse core ids.
    const auto two = topologyFromCores({{0, 0}, {0, 1}, {1, 0}, {1, 1}});
    CHECK(two.physical == 4);

    CHECK(topologyFromCores({{0, 0}}).defaultConcurrency(false) == 1);
    CHECK(detectTopology().logical >= 1);
}

TEST_CASE("uci option lines") {
    auto spin = parseUciOption("option name Hash type spin default 16 min 1 max 33554432");
    REQUIRE(spin);
    CHECK(spin->name == "Hash");
    CHECK(spin->type == "spin");
    CHECK(spin->default_value == "16");
    CHECK(spin->min == "1");
    CHECK(spin->max == "33554432");

    auto combo = parseUciOption("option name Numa Policy type combo default auto var auto var none var hardware");
    REQUIRE(combo);
    CHECK(combo->name == "Numa Policy");
    CHECK(combo->vars == std::vector<std::string>{"auto", "none", "hardware"});

    auto str = parseUciOption("option name SyzygyPath type string default <empty>");
    REQUIRE(str);
    CHECK(str->default_value.empty());

    auto spaced = parseUciOption("option name Debug Log File type string default C:/my logs/a b.txt");
    REQUIRE(spaced);
    CHECK(spaced->name == "Debug Log File");
    CHECK(spaced->default_value == "C:/my logs/a b.txt");

    auto button = parseUciOption("option name Clear Hash type button");
    REQUIRE(button);
    CHECK(button->type == "button");

    CHECK_FALSE(parseUciOption("id name Foo"));
    CHECK_FALSE(parseUciOption("option name type spin"));
}

TEST_CASE("pruneOptions keeps only values that differ from the engine default") {
    EngineEntry e;
    e.uci_options = {{"Hash", "spin", "16", "1", "1024", {}}, {"Clear Hash", "button", "", "", "", {}}};
    e.options     = {{"Hash", "16"}, {"Clear Hash", "false"}, {"Gone", "1"}};
    pruneOptions(e);
    CHECK(e.options.empty());

    e.options = {{"Hash", "64"}, {"Clear Hash", "true"}};
    pruneOptions(e);
    CHECK(e.options.size() == 2);
    CHECK(e.threads() == 1);
}

TEST_CASE("UCI_ShowWDL is switched on for a new engine that has it, and left as it was set") {
    EngineEntry e;
    showWdlByDefault(e);
    CHECK(e.options.empty());
    e.uci_options = {{"UCI_ShowWDL", "check", "false", "", "", {}}};
    showWdlByDefault(e);
    REQUIRE(e.options.size() == 1);
    CHECK(e.options[0] == std::pair<std::string, std::string>{"UCI_ShowWDL", "true"});
    e.options[0].second = "false";
    showWdlByDefault(e);
    CHECK(e.options.size() == 1);
    CHECK(e.options[0].second == "false");
}

TEST_CASE("an engine's program: taken as it is, then noticed when rebuilt, moved, or without its folder") {
    const auto dir     = tempDir("program");
    const auto program = dir / "engine";
    std::ofstream(program) << "build 1";

    EngineEntry e;
    e.cmd = program.string();
    CHECK(refreshProgram(e));  // fingerprinted, to be saved
    CHECK(e.program_state == ProgramState::Ok);
    CHECK(e.program.size == 7);
    CHECK_FALSE(refreshProgram(e));

    // Copied over with the same contents: still the same program, under a new date.
    fs::last_write_time(program, fs::last_write_time(program) + std::chrono::seconds(5));
    CHECK(refreshProgram(e));
    CHECK(e.program_state == ProgramState::Ok);

    std::ofstream(program) << "build 2";
    CHECK_FALSE(refreshProgram(e));
    CHECK(e.program_state == ProgramState::Changed);

    e.dir = (dir / "gone").string();
    (void)refreshProgram(e);
    CHECK(e.program_state == ProgramState::MissingDir);

    fs::remove(program);
    (void)refreshProgram(e);
    CHECK(e.program_state == ProgramState::Missing);
}

TEST_CASE("an engine's program is fingerprinted in two parts, its CRC read only when the file system cannot tell") {
    const auto dir     = tempDir("program-crc");
    const auto program = dir / "engine";
    std::ofstream(program) << "build 1";

    EngineEntry e;
    e.cmd = program.string();
    REQUIRE(programNeedsCrc(e));  // never fingerprinted
    CHECK(applyFingerprint(e, tour::fingerprint(e.cmd)));
    CHECK(e.program_state == ProgramState::Ok);
    CHECK_FALSE(programNeedsCrc(e));  // same size, same date

    // Another size: rebuilt, without reading it.
    std::ofstream(program) << "build 10";
    CHECK_FALSE(programNeedsCrc(e));
    CHECK(e.program_state == ProgramState::Changed);

    // The same size under another date: only the CRC tells.
    std::ofstream(program) << "build 1";
    fs::last_write_time(program, fs::last_write_time(program) + std::chrono::seconds(5));
    e.program_state = ProgramState::Unknown;
    REQUIRE(programNeedsCrc(e));
    CHECK(applyFingerprint(e, tour::fingerprint(e.cmd)));  // the new date, to save
    CHECK(e.program_state == ProgramState::Ok);
    std::ofstream(program) << "build 2";
    fs::last_write_time(program, fs::last_write_time(program) + std::chrono::seconds(10));
    REQUIRE(programNeedsCrc(e));
    CHECK_FALSE(applyFingerprint(e, tour::fingerprint(e.cmd)));
    CHECK(e.program_state == ProgramState::Changed);
    fs::remove_all(dir);
}

TEST_CASE("openings: PGN tags, and the Games filter by ECO code, range or words of the name") {
    const std::string pgn =
        "[Event \"x\"]\n[ECO \"B90\"]\n[Opening \"Sicilian Defense: Najdorf Variation\"]\n\n"
        "1. e4 {[ECO \"A00\"]} c5 1-0\n";
    CHECK(pgnTag(pgn, "ECO") == "B90");
    CHECK(pgnTag(pgn, "Opening") == "Sicilian Defense: Najdorf Variation");
    CHECK(pgnTag(pgn, "EC").empty());
    CHECK(pgnTag(pgn, "Round").empty());

    const std::string eco = "B90", name = "Sicilian Defense: Najdorf Variation";
    CHECK(openingMatches(eco, name, ""));
    CHECK(openingMatches(eco, name, "B"));
    CHECK(openingMatches(eco, name, "b9"));
    CHECK(openingMatches(eco, name, "B90"));
    CHECK_FALSE(openingMatches(eco, name, "B91"));
    CHECK(openingMatches(eco, name, "B20-B99"));
    CHECK(openingMatches(eco, name, "b20 - b99"));
    CHECK_FALSE(openingMatches(eco, name, "C00-C99"));
    CHECK(openingMatches(eco, name, "najdorf sicilian"));
    CHECK_FALSE(openingMatches(eco, name, "sicilian dragon"));
}

TEST_CASE("evaluation facts: a disagreement, a swing, the loser's best score, and where they happen") {
    const std::string pgn =
        "[Event \"x\"]\n[Result \"0-1\"]\n\n"
        "1. e4 {book} e5 {book} 2. Nf3 {+0.30/10 0.1s} Nc6 {+2.50/10 0.1s} 3. Bb5 {+0.40/10 0.1s} "
        "a6 {+2.60/10 0.1s} 4. Ba4 {+0.50/10 0.1s} Nf6 {+2.70/10 0.1s} 5. O-O {+6.00/10 0.1s} "
        "Be7 {+M3/12 0.1s} 0-1\n";
    const auto facts = evalFacts(pgn, -1);
    CHECK(facts.disagreement == doctest::Approx(3.0f));  // plies 4 to 9: 3.0, 3.1, 3.2, 8.7, 16
    CHECK(facts.disagree_ply == 4);
    CHECK(facts.swing == doctest::Approx(7.3f));  // Black: -2.7 for White, then a mate, -10
    CHECK(facts.swing_ply == 9);
    CHECK(facts.loser_best == doctest::Approx(6.0f));
    CHECK(facts.loser_ply == 8);

    const auto draw = evalFacts(pgn, 0);
    CHECK(draw.loser_ply == -1);
}

TEST_CASE("processor use: our own process is measured; too many cores or thinking on the other's time is told") {
#ifdef _WIN32
    const auto self = static_cast<int64_t>(GetCurrentProcessId());
#else
    const auto self = static_cast<int64_t>(getpid());
#endif
    const auto tree = processTree(self);
    REQUIRE_FALSE(tree.empty());
    CHECK(tree.front() == self);
    const auto before = cpuTimeMs(tree);
    REQUIRE(before >= 0);
    // Busy until 100 ms of processor time are measured: on a machine busy with other tests, 300 ms of the clock may
    // give less. Ten seconds at most.
    volatile uint64_t x = 0;
    const auto end      = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    while (cpuTimeMs(tree) < before + 100 && std::chrono::steady_clock::now() < end) {
        for (int i = 0; i < 1'000'000; ++i) x = x + 1;
    }
    CHECK(cpuTimeMs(tree) >= before + 100);
    CHECK(cpuTimeMs({}) == -1);

    EngineTotals t;
    t.own_wall_ms = t.wait_wall_ms = 60'000;
    t.own_cpu_ms                   = 60'000;  // one core while it thinks
    CHECK(cpuProblem(t, 1).empty());
    t.own_cpu_ms = 180'000;  // three
    CHECK(cpuProblem(t, 1).find("3.0 cores") != std::string::npos);
    CHECK(cpuProblem(t, 4).empty());
    t.own_cpu_ms  = 60'000;
    t.wait_cpu_ms = 30'000;  // half a core while waiting
    CHECK(cpuProblem(t, 1).find("50 %") != std::string::npos);
    t.wait_wall_ms = 5'000;  // too little measured to tell
    CHECK(cpuProblem(t, 1).empty());
}

TEST_CASE("search per engine: averages over the moves that told each figure, none before") {
    EngineTotals t;
    auto a = searchAverage(t);
    CHECK_FALSE(a.depth);
    CHECK_FALSE(a.nps);
    CHECK_FALSE(a.time_ms);
    CHECK_FALSE(a.decision_ms);

    // Four moves searched, two of them with their nps, one with when it was decided.
    t.moves            = 4;
    t.depth_sum        = 50;
    t.time_ms          = 2'000;
    t.nps_sum          = 3e6;
    t.nps_samples      = 2;
    t.decision_ms      = 120;
    t.decision_samples = 1;
    a                  = searchAverage(t);
    CHECK(a.depth == doctest::Approx(12.5));
    CHECK(a.time_ms == doctest::Approx(500));
    CHECK(a.nps == doctest::Approx(1.5e6));
    CHECK(a.decision_ms == doctest::Approx(120));
}

TEST_CASE("Ctrl and the mouse wheel zoom the interface, not the chart under the mouse") {
    auto* context      = ImGui::CreateContext();
    auto* plot_context = ImPlot::CreateContext();
    auto& io           = ImGui::GetIO();
    io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures;
    io.IniFilename = nullptr;
    io.DisplaySize = ImVec2(800, 600);
    io.DeltaTime   = 1.0f / 60.0f;
    // On macOS Dear ImGui swaps Ctrl and Cmd by default: the Ctrl events below are meant as Ctrl.
    io.ConfigMacOSXBehaviors = false;

    // A frame with a chart filling the window, the wheel taken first or not, as the window does; the x range shown.
    int step         = 0;
    const auto frame = [&](bool take) {
        ImGui::NewFrame();
        step = take ? ui::takeCtrlWheel() : 0;
        ImGui::SetNextWindowPos(ImVec2(0, 0));
        ImGui::SetNextWindowSize(io.DisplaySize);
        ImGui::Begin("charts");
        ImPlotRange range;
        if (ImPlot::BeginPlot("##chart", ImVec2(-1, -1))) {
            ImPlot::SetupAxesLimits(0, 10, 0, 10);
            const double xs[] = {0, 10};
            ImPlot::PlotLine("line", xs, xs, 2);
            range = ImPlot::GetPlotLimits().X;
            ImPlot::EndPlot();
        }
        ImGui::End();
        ImGui::Render();
        return range;
    };
    const auto zoomed = [](const ImPlotRange& r) { return std::abs(r.Min) > 1e-6 || std::abs(r.Max - 10) > 1e-6; };

    io.AddMousePosEvent(400, 300);
    for (int i = 0; i < 3; ++i) frame(true);
    CHECK_FALSE(zoomed(frame(true)));

    // With Ctrl held, the wheel is the interface's: the chart under the mouse stays as it was.
    io.AddKeyEvent(ImGuiMod_Ctrl, true);
    frame(true);
    io.AddMouseWheelEvent(0, 1);
    frame(true);
    CHECK(step == 1);
    CHECK_FALSE(zoomed(frame(true)));
    io.AddMouseWheelEvent(0, -1);
    frame(true);
    CHECK(step == -1);
    CHECK_FALSE(zoomed(frame(true)));

    // ImPlot leaves the wheel alone with Ctrl only (its "override" modifier), but not with Ctrl and Shift, which
    // zoom the interface too: there, a wheel not taken would zoom the chart as well.
    io.AddKeyEvent(ImGuiMod_Shift, true);
    frame(true);
    io.AddMouseWheelEvent(0, 1);
    frame(true);
    CHECK(step == 1);
    CHECK_FALSE(zoomed(frame(true)));
    io.AddMouseWheelEvent(0, 1);
    frame(false);
    CHECK(zoomed(frame(false)));

    // Without Ctrl, the wheel is left to the chart.
    io.AddKeyEvent(ImGuiMod_Shift, false);
    io.AddKeyEvent(ImGuiMod_Ctrl, false);
    frame(true);
    const auto before = frame(true);
    io.AddMouseWheelEvent(0, -1);
    frame(true);
    CHECK(step == 0);
    const auto after = frame(true);
    CHECK(after.Size() > before.Size());

    ImPlot::DestroyContext(plot_context);
    ImGui::DestroyContext(context);
}

TEST_CASE("number fields take arithmetic: + - * / and parentheses") {
    CHECK(ui::evaluate("40*60") == 2400);
    CHECK(ui::evaluate("15+10") == 25);
    CHECK(ui::evaluate(" 2 + 3 * 4 ") == 14);
    CHECK(ui::evaluate("(2+3)*4") == 20);
    CHECK(ui::evaluate("100-30-20") == 50);
    CHECK(ui::evaluate("60/4/3") == 5);
    CHECK(ui::evaluate("-5+-(3)") == -8);
    CHECK(ui::evaluate("0,5*3") == 1.5);  // a decimal comma
    CHECK(ui::evaluate(".25") == 0.25);
    CHECK(ui::evaluate("1024") == 1024);
    CHECK_FALSE(ui::evaluate(""));
    CHECK_FALSE(ui::evaluate("1/0"));
    CHECK_FALSE(ui::evaluate("2*"));
    CHECK_FALSE(ui::evaluate("(1+2"));
    CHECK_FALSE(ui::evaluate("1+2)"));
    CHECK_FALSE(ui::evaluate("1.2.3"));
    CHECK_FALSE(ui::evaluate("abc"));
    CHECK_FALSE(ui::evaluate(std::string(200, '(') + "1" + std::string(200, ')')));

    // Typed in a field, the value is applied by Enter, rounded for an integer; Escape puts it back.
    auto* context = ImGui::CreateContext();
    auto& io      = ImGui::GetIO();
    io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures;
    io.IniFilename   = nullptr;
    io.DisplaySize   = ImVec2(800, 600);
    io.DeltaTime     = 1.0f / 60.0f;
    int value        = 10;
    double seconds   = 1.5;
    bool changed     = false;
    const auto frame = [&](int focus) {
        ImGui::NewFrame();
        ImGui::Begin("fields");
        if (focus == 1) ImGui::SetKeyboardFocusHere();
        changed |= ui::inputInt("##int", &value);
        if (focus == 2) ImGui::SetKeyboardFocusHere();
        changed |= ui::inputDouble("##double", &seconds, "%.2f");
        ImGui::End();
        ImGui::Render();
    };
    const auto type = [&](int field, const char* text, ImGuiKey key) {
        frame(field);
        frame(0);
        io.AddInputCharactersUTF8(text);
        frame(0);
        io.AddKeyEvent(key, true);
        frame(0);
        io.AddKeyEvent(key, false);
        frame(0);
        frame(0);
    };
    frame(0);
    type(1, "40*60", ImGuiKey_Enter);
    CHECK(value == 2400);
    CHECK(changed);
    type(1, "10/4", ImGuiKey_Enter);
    CHECK(value == 3);  // 2.5 rounded away from zero
    changed = false;
    type(1, "7*7", ImGuiKey_Escape);
    CHECK(value == 3);
    CHECK_FALSE(changed);
    type(1, "x9a", ImGuiKey_Enter);  // the letters are not taken
    CHECK(value == 9);
    type(2, "(15+10)/10", ImGuiKey_Enter);
    CHECK(seconds == 2.5);
    ImGui::DestroyContext(context);
}

TEST_CASE("ChessBase comments give White's point of view, clocks and move times") {
    fastchess::config::Pgn config;
    const auto data = sampleGame(true);
    const auto pgn  = fastchess::pgn::PgnBuilder(config, data, 1, fastchess::pgn::CommentStyle::ChessBase).get();

    CHECK(pgn.find("1. e4 {[%eval 0.35,10] [%clk 0:00:59.000] [%emt 0:00:01.234]}") != std::string::npos);
    // Black's -0.20 is +0.20 for White.
    CHECK(pgn.find("e5 {[%eval 0.20,11] [%clk 0:00:58.000] [%emt 0:00:01.235]}") != std::string::npos);
    CHECK(pgn.find("Nf6 {[%eval 3.00,15]") != std::string::npos);
    CHECK(pgn.find("Qxf7# {[%eval #1,16]") != std::string::npos);
    CHECK(pgn.find("White mates}") != std::string::npos);

    // Without a clock there is no %clk.
    const auto untimed =
        fastchess::pgn::PgnBuilder(config, sampleGame(false), 1, fastchess::pgn::CommentStyle::ChessBase).get();
    CHECK(untimed.find("%clk") == std::string::npos);
    CHECK(untimed.find("[%emt 0:00:01.234]") != std::string::npos);

    // The default style is untouched.
    const auto classic = fastchess::pgn::PgnBuilder(config, data, 1).get();
    CHECK(classic.find("1. e4 {+0.35/10 1.234s}") != std::string::npos);
    CHECK(classic.find("e5 {-0.20/11 1.235s}") != std::string::npos);

    // WDL, read from the info line, written when asked and known.
    const auto info = fastchess::engine::UciEngine::parseInfo(
        "info depth 10 seldepth 14 score cp 30 wdl 120 830 50 nodes 1000 pv e2e4 e7e5");
    REQUIRE(info.wdl);
    CHECK(*info.wdl == std::array<int64_t, 3>{120, 830, 50});
    CHECK(info.nodes == 1000u);
    CHECK_FALSE(fastchess::engine::UciEngine::parseInfo("info depth 10 score cp 30 wdl 120 830").wdl);
    auto with_wdl         = data;
    with_wdl.moves[0].wdl = info.wdl;
    config.track_wdl      = true;
    const auto wdl        = fastchess::pgn::PgnBuilder(config, with_wdl, 1).get();
    CHECK(wdl.find("1. e4 {+0.35/10 1.234s, wdl=120/830/50}") != std::string::npos);
    CHECK(wdl.find("e5 {-0.20/11 1.235s}") != std::string::npos);
    const auto wdl_cb = fastchess::pgn::PgnBuilder(config, with_wdl, 1, fastchess::pgn::CommentStyle::ChessBase).get();
    CHECK(wdl_cb.find("[%emt 0:00:01.234], wdl=120/830/50}") != std::string::npos);
}

TEST_CASE("fastchess comments parse back") {
    ReplayMove m;
    parseFastchessComment("+0.35/18 1.234s, n=1000", m);
    REQUIRE(m.score);
    CHECK(m.score->type == fastchess::ScoreType::CP);
    CHECK(m.score->value == 35);
    CHECK(m.depth == 18);
    CHECK(m.time_ms == 1234);

    ReplayMove neg;
    parseFastchessComment("-1.07/9 0.050s", neg);
    CHECK(neg.score->value == -107);
    CHECK(neg.time_ms == 50);

    // fastchess prints mates in plies.
    ReplayMove mate;
    parseFastchessComment("+M5/30 0.1s", mate);
    CHECK(mate.score->type == fastchess::ScoreType::MATE);
    CHECK(mate.score->value == 3);

    ReplayMove mated;
    parseFastchessComment("-M4/30 0.1s", mated);
    CHECK(mated.score->value == -2);

    // Numbers out of range, as a PGN file from elsewhere may hold: no overflow.
    ReplayMove far_mate;
    parseFastchessComment("+M2147483647/1 0.1s", far_mate);
    CHECK(far_mate.score->value == 1073741824);
    ReplayMove huge;
    parseFastchessComment("+1e300/1 0.1s", huge);
    CHECK(huge.score->value == 100000000000000000);
    ReplayMove nan;
    parseFastchessComment("-nan/1 0.1s", nan);
    CHECK(nan.score->value == 0);

    ReplayMove zero;
    parseFastchessComment("0.00/12 0.5s", zero);
    CHECK(zero.score->value == 0);

    ReplayMove book;
    parseFastchessComment("book", book);
    CHECK(book.book);

    ReplayMove wdl;
    parseFastchessComment("+0.35/18 1.234s, nps=900000, wdl=120/830/50", wdl);
    REQUIRE(wdl.wdl);
    CHECK(*wdl.wdl == std::array<int64_t, 3>{120, 830, 50});
    CHECK(wdl.nps == 900000);
    ReplayMove cut;
    parseFastchessComment("+0.35/18 1.234s, wdl=120/830", cut);
    CHECK_FALSE(cut.wdl);
}

TEST_CASE("WDL: from the mover's point of view to White's, after the plies that have it") {
    std::vector<ReplayMove> moves(3);
    moves[0].book  = true;
    moves[1].mover = chess::Color::BLACK;
    moves[1].wdl   = std::array<int64_t, 3>{600, 300, 100};  // Black wins 60 %
    moves[2].wdl   = std::array<int64_t, 3>{200, 700, 100};
    const auto s   = wdlSeries(moves);
    REQUIRE(s.ply.size() == 2);
    CHECK(s.ply[0] == 2);
    CHECK(s.win[0] == doctest::Approx(0.1));
    CHECK(s.not_lost[0] == doctest::Approx(0.4));
    CHECK(s.win[1] == doctest::Approx(0.2));
    CHECK(s.not_lost[1] == doctest::Approx(0.9));
}

TEST_CASE("board details: the 50-move counter, the material difference and the pieces left") {
    chess::Board board;
    auto info = boardInfo(board);
    CHECK(info.halfmoves == 0);
    CHECK(info.pieces == 32);
    CHECK(info.balance == 0);

    // Three pawns and a rook against a queen, a knight each.
    board.setFen("4k3/1q6/8/8/3n4/8/PPP5/1R2K1N1 w - - 37 60");
    info = boardInfo(board);
    CHECK(info.halfmoves == 37);
    CHECK(info.pieces == 9);
    CHECK(info.surplus == std::array<int, 5>{3, 0, 0, 1, -1});
    CHECK(info.balance == 3 + 5 - 9);
}

TEST_CASE("board details: the material row's pieces, on a backing of the dark squares' colour in the dark theme") {
    // A queen to Black; a rook and three pawns to White.
    const auto info = boardInfo(chess::Board("4k3/1q6/8/8/3n4/8/PPP5/1R2K1N1 w - - 37 60"));
    const auto bare = materialRow(info, 20.0f, false);
    REQUIRE(bare.pieces.size() == 5);
    CHECK(bare.pieces[0].piece == chess::Piece(chess::PieceType::QUEEN, chess::Color::BLACK));
    CHECK(bare.pieces[1].piece == chess::Piece(chess::PieceType::ROOK, chess::Color::WHITE));
    CHECK(bare.pieces[4].piece == chess::Piece(chess::PieceType::PAWN, chess::Color::WHITE));
    CHECK(bare.pieces[0].x == 0.0f);
    CHECK(bare.pieces[3].x - bare.pieces[2].x == doctest::Approx(12.0f));  // pawns overlap
    CHECK(bare.backing == 0.0f);
    CHECK(bare.width == doctest::Approx(bare.pieces[4].x + 12.0f + 10.0f));

    // The same pieces in the same order, every one on the backing, the balance after it.
    const auto backed = materialRow(info, 20.0f, true);
    REQUIRE(backed.pieces.size() == bare.pieces.size());
    for (std::size_t i = 0; i < backed.pieces.size(); ++i) {
        CHECK(backed.pieces[i].piece == bare.pieces[i].piece);
        CHECK(backed.pieces[i].x > 0.0f);
        CHECK(backed.pieces[i].x + 20.0f < backed.backing);
    }
    CHECK(backed.width > backed.backing);

    // Even material: no piece, no backing, nothing before the balance.
    const auto even = materialRow(boardInfo(chess::Board()), 20.0f, true);
    CHECK(even.pieces.empty());
    CHECK(even.backing == 0.0f);
    CHECK(even.width == 0.0f);
}

TEST_CASE("live arrows: the legal start of a PV, between the centres of its squares, the board turned or not") {
    chess::Board board;
    // e2e4 e7e5, then a move that is not legal there: the arrows stop before it.
    const auto moves = legalPrefix(board, {"e2e4", "e7e5", "e1e3", "g1f3"}, 5);
    REQUIRE(moves.size() == 2);
    CHECK(chess::uci::moveToUci(moves[0]) == "e2e4");
    CHECK(chess::uci::moveToUci(moves[1]) == "e7e5");
    CHECK(legalPrefix(board, {"e2e4", "e7e5", "g1f3"}, 2).size() == 2);
    CHECK(legalPrefix(board, {"e7e5"}, 2).empty());  // not White's move

    // A board 800 wide at (100, 50): squares of 100.
    const ImVec2 origin(100, 50);
    const auto a1 = squareCentre(chess::Square::SQ_A1, origin, 800, false);
    CHECK(a1.x == doctest::Approx(150));
    CHECK(a1.y == doctest::Approx(800));
    const auto h8 = squareCentre(chess::Square::SQ_H8, origin, 800, false);
    CHECK(h8.x == doctest::Approx(850));
    CHECK(h8.y == doctest::Approx(100));
    // Turned: a1 at the top right, h8 at the bottom left.
    const auto a1_turned = squareCentre(chess::Square::SQ_A1, origin, 800, true);
    CHECK(a1_turned.x == doctest::Approx(850));
    CHECK(a1_turned.y == doctest::Approx(100));
    const auto e4_turned = squareCentre(chess::Square::SQ_E4, origin, 800, true);
    CHECK(e4_turned.x == doctest::Approx(100 + 3.5 * 100));
    CHECK(e4_turned.y == doctest::Approx(50 + 3.5 * 100));
}

TEST_CASE("live: a gauntlet's board is turned to the seed's side, its replacement's too") {
    tour::TournamentSpec spec;
    spec.format = tour::Format::Gauntlet;
    spec.seeds  = 1;
    for (const auto* name : {"Seed", "A", "B", "Heir"}) {
        tour::Participant p;
        p.id          = static_cast<int>(spec.participants.size()) + 1;
        p.engine.name = name;
        spec.participants.push_back(p);
    }
    CHECK(seedHasBlack(spec, "Seed", "A") == false);
    CHECK(seedHasBlack(spec, "A", "Seed") == true);
    CHECK_FALSE(seedHasBlack(spec, "A", "B").has_value());

    // Replaced: its games go on with the engine that took its place.
    spec.participants[0].active      = false;
    spec.participants[0].replaced_by = 4;
    CHECK(seedHasBlack(spec, "B", "Heir") == true);

    // Two seeds meeting: no side to prefer.
    spec.seeds = 2;
    CHECK_FALSE(seedHasBlack(spec, "Heir", "A").has_value());
    CHECK(seedHasBlack(spec, "B", "A") == true);

    // Only gauntlets have seeds.
    spec.format = tour::Format::RoundRobin;
    CHECK_FALSE(seedHasBlack(spec, "A", "Seed").has_value());
}

TEST_CASE("tablebase adjudication: its own limit, or the largest tables in its folders") {
    namespace fs   = std::filesystem;
    const auto dir = fs::temp_directory_path() / "fcg-gui-syzygy";
    fs::remove_all(dir);
    fs::create_directories(dir / "a");
    fs::create_directories(dir / "b");
    // Syzygy files are 16 bytes more than a multiple of 64 long: one of another size is left out.
    for (const auto* f : {"a/KQvK.rtbw", "a/KQvK.rtbz", "b/KRPvKR.rtbw", "b/KRPPvKRP.rtbz", "b/readme.txt"}) {
        std::ofstream(dir / f) << std::string(16, 'x');
    }
    std::ofstream(dir / "b/KRPPvKR.rtbw") << "x";
    fastchess::config::TbAdjudication tb;
    tb.syzygy_dirs = (dir / "a").string();
    CHECK(tablebasePieces(tb) == 0);  // off
    tb.enabled = true;
    CHECK(tablebasePieces(tb) == 3);
#ifdef _WIN32
    tb.syzygy_dirs += ";" + (dir / "b").string();
#else
    tb.syzygy_dirs += ":" + (dir / "b").string();
#endif
    CHECK(tablebasePieces(tb) == 5);  // the WDL tables decide, not the larger DTZ one nor the damaged WDL one
    tb.max_pieces = 4;
    CHECK(tablebasePieces(tb) == 4);
    fs::remove_all(dir);
}

TEST_CASE("a Chess960 game replays, castling included") {
    const auto game = parseReplay(R"([White "A"]
[Black "B"]
[Result "*"]
[SetUp "1"]
[FEN "brnbnkqr/pppppppp/8/8/8/8/PPPPPPPP/BRNBNKQR w HBhb - 0 1"]
[Variant "Chess960"]

1. c3 f6 2. b3 c5 3. Bc2 Ned6 4. c4 Kf7 5. d4 cxd4 6. f3 e5 7. e3 Qe8 8. exd4 Ne7 9. Ne2 b5 10. c5 Nb7
11. dxe5 Nxc5 12. Qxc5 Bd5 13. exf6 Rc8 14. Qxa7 Rxc2 15. Nxc2 Bxf3 16. gxf3 gxf6 17. h4 Nf5 18. O-O-O Be7 *
)");
    REQUIRE(game);
    REQUIRE(game->moves.size() == 36);
    const auto& castle = game->moves[34];
    CHECK(castle.san == "O-O-O");
    CHECK(castle.move.typeOf() == chess::Move::CASTLING);
    CHECK(chess::uci::moveToUci(castle.move, true) == "f1b1");  // king takes the b1 rook
}

TEST_CASE("pgn file offsets read games back, and replay parses them") {
    const auto dir = tempDir("pgn");
    {
        tour::PgnFile file(dir / "games.pgn");

        fastchess::config::Pgn config;
        const auto first  = fastchess::pgn::PgnBuilder(config, sampleGame(true), 1).get();
        const auto second = fastchess::pgn::PgnBuilder(config, sampleGame(false), 2).get();

        const auto s1 = file.append(first);
        const auto s2 = file.append(second);
        CHECK(s1.offset == 0);
        CHECK(s2.offset == first.size());

        REQUIRE(tour::readSpan(file.path(), s2));
        CHECK(*tour::readSpan(file.path(), s2) == second);

        const auto replay = parseReplay(*tour::readSpan(file.path(), s1));
        REQUIRE(replay);
        REQUIRE(replay->moves.size() == 7);
        CHECK(replay->moves[0].san == "e4");
        CHECK(replay->moves[0].score->value == 35);
        CHECK(replay->moves[1].mover == chess::Color::BLACK);
        CHECK(replay->moves[1].score->value == -20);
        CHECK(replay->moves[6].san == "Qxf7#");
        CHECK(replay->moves[6].score->type == fastchess::ScoreType::MATE);
        CHECK(replay->result == "1-0");
        CHECK(replay->header("White") == "A");
        CHECK(replay->final_comment == "White mates");

        const auto out = dir / "export.pgn";
        CHECK(exportSpans(file.path(), {s2}, out).empty());
        std::ifstream in(out, std::ios::binary);
        const std::string exported((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        CHECK(exported == second);

        // Never onto the tournament's own files: the export would empty them.
        const auto size = fs::file_size(file.path());
        CHECK_FALSE(exportSpans(file.path(), {s1, s2}, file.path()).empty());
        CHECK_FALSE(exportSpans(out, {s1}, dir / "." / "games.pgn", {file.path()}).empty());
        CHECK(fs::file_size(file.path()) == size);
        CHECK(fs::file_size(out) == second.size());
    }

    // Windows refuses to delete open files, hence the scope above.
    fs::remove_all(dir);
}

TEST_CASE("pause gate holds new pairs and lets running games and their pair finish") {
    using fastchess::observer::PauseGate;
    auto& gate = PauseGate::instance();

    fastchess::atomic::stop = false;
    gate.reset();

    {
        const auto running = gate.enter(1, 2);
        CHECK(gate.running() == 1);

        gate.setPaused(true);
        std::atomic_bool passed{false};
        // The second game of pair 1 may still start: its partner is running.
        {
            const auto partner = gate.enter(1, 2);
            CHECK(gate.running() == 2);
        }

        std::thread waiter([&] {
            const auto ticket = gate.enter(2, 2);
            passed            = true;
        });

        std::this_thread::sleep_for(std::chrono::milliseconds(250));
        CHECK_FALSE(passed);
        CHECK(gate.running() == 1);  // the game that was already running is still counted

        gate.setPaused(false);
        waiter.join();
        CHECK(passed);
    }
    CHECK(gate.running() == 0);

    // Stopping releases a paused gate.
    gate.setPaused(true);
    std::atomic_bool released{false};
    std::thread waiter([&] {
        const auto ticket = gate.enter(3, 2);
        released          = true;
    });
    std::this_thread::sleep_for(std::chrono::milliseconds(150));
    CHECK_FALSE(released);
    fastchess::atomic::stop = true;
    gate.wakeAll();
    waiter.join();
    CHECK(released);

    fastchess::atomic::stop = false;
    gate.reset();
}

TEST_CASE("displayed statistics are fastchess' own") {
    fastchess::Stats stats(3, 20, 15, 40, 18, 4);  // LL LD WL DD WD WW
    stats.wins   = 90;
    stats.losses = 70;
    stats.draws  = 40;

    const fastchess::SPRT sprt(0.05, 0.05, 0.0, 5.0, "normalized", true);
    const auto p = computeStats(stats, true, &sprt);

    const fastchess::elo::EloPentanomial reference(stats);
    CHECK(p.valid);
    CHECK(p.elo == doctest::Approx(reference.diff()));
    CHECK(p.elo_err == doctest::Approx(reference.error()));
    CHECK(p.nelo == doctest::Approx(reference.nEloDiff()));
    CHECK(p.llr == doctest::Approx(sprt.getLLR(stats, true)));
    CHECK(p.games == 200);
    // The likelihood of superiority: fastchess's figure, before its rounding to two decimals.
    CHECK(std::abs(p.los - std::stod(reference.los())) <= 0.005);
    CHECK(computeStats(stats, false, nullptr).los ==
          doctest::Approx(std::stod(fastchess::elo::EloWDL(stats).los())).epsilon(0.0001));

    // Rounded once (#249 of RookStudio): +2 =17 -1 over 10 pairs is 72.147 %, which fastchess writes "72.15 %" and
    // which, read back from that text, showed 72.2 %.
    fastchess::Stats close(0, 1, 0, 7, 2, 0);  // LL LD WL DD WD WW
    close.wins   = 2;
    close.draws  = 17;
    close.losses = 1;
    const auto c = computeStats(close, true, nullptr);
    CHECK(c.los == doctest::Approx(72.147).epsilon(0.00001));
    CHECK(fmt::format("{:.1f} %", c.los) == "72.1 %");

    // No result yet, or no variance: nothing to show, but no NaN either.
    CHECK_FALSE(computeStats(fastchess::Stats{}, true, &sprt).valid);
    fastchess::Stats draws;
    draws.draws    = 4;
    draws.penta_DD = 2;
    CHECK_FALSE(computeStats(draws, true, &sprt).valid);
}

TEST_CASE("the setup becomes a sanitized fastchess configuration") {
    // The topology below has four hardware threads, and fastchess refuses a concurrency beyond the machine's own.
    if (std::thread::hardware_concurrency() < 4) {
        MESSAGE("needs four hardware threads, skipped");
        return;
    }
    const auto dir = tempDir("run");
    // fastchess appends .exe to extension-less commands on Windows.
    const auto binary = dir / "engine.exe";
    std::ofstream(binary) << "x";

    std::vector<EngineEntry> engines(2);
    engines[0].name          = "new";
    engines[0].cmd           = binary.string();
    engines[1].name          = "old";
    engines[1].cmd           = binary.string();
    engines[1].options       = {{"Hash", "64"}};
    engines[1].elo           = 3200;
    engines[1].start_timeout = 120;

    MatchSetup setup;
    setup.engine_a    = "new";
    setup.engine_b    = "old";
    setup.mode        = MatchMode::Fixed;
    setup.fixed_games = 101;
    setup.limit       = LimitKind::Nodes;
    setup.nodes       = 5000;

    const auto topology = topologyFromCores({{0, 0}, {0, 1}, {0, 0}, {0, 1}});

    auto run = buildRun(setup, engines, topology, dir);
    // Every field the charts of the Games tab read back from the PGN, by default.
    CHECK(run.tournament.pgn.track_nodes);
    CHECK(run.tournament.pgn.track_seldepth);
    CHECK(run.tournament.pgn.track_nps);
    CHECK(run.tournament.pgn.track_pv);
    CHECK(run.tournament.pgn.track_tbhits);
    CHECK(run.tournament.pgn.track_decision);
    CHECK(run.tournament.pgn.track_wdl);
    // Every one of them off: a move's comment keeps its score, depth and time only (wdl= too can be left out).
    {
        auto bare           = setup;
        bare.pgn_nodes      = false;
        bare.pgn_seldepth   = false;
        bare.pgn_nps        = false;
        bare.pgn_pv         = false;
        bare.pgn_tbhits     = false;
        bare.pgn_decision   = false;
        bare.pgn_wdl        = false;
        const auto bare_run = buildRun(bare, engines, topology, dir);
        CHECK_FALSE(bare_run.tournament.pgn.track_pv);
        CHECK_FALSE(bare_run.tournament.pgn.track_wdl);
        CHECK_FALSE(bare_run.tournament.pgn.track_decision);
    }
    CHECK(run.tournament.rounds == 51);
    CHECK(run.tournament.games == 2);
    CHECK(run.tournament.startup_time == ENGINE_STARTUP_TIME);
    CHECK(run.tournament.concurrency == 4);  // every hardware thread at fixed nodes
    CHECK(run.engines[0].name == "new");
    CHECK(run.engines[0].limit.nodes == 5000);
    CHECK(run.engines[0].dir == dir.string());
    CHECK(run.engines[1].options.size() == 1);
    CHECK(run.tournament.pgn.file.empty());
    CHECK(run.tournament.config_name.empty());  // results are kept by the tournament layer
    CHECK(run.spec.format == tour::Format::Match);
    CHECK(run.spec.max_games == 102);
    REQUIRE(run.spec.participants.size() == 2);
    CHECK(run.spec.participants[1].engine.name == "old");
    CHECK(run.spec.participants[1].elo == 3200);
    CHECK(run.engines[0].start_timeout_ms == 0);
    CHECK(run.spec.participants[1].engine.start_timeout_ms == 120000);
    // The start timeout is saved in engines.json only when set.
    CHECK_FALSE(nlohmann::json(engines[0]).contains("start_timeout"));
    CHECK(nlohmann::json(engines[1]).get<EngineEntry>().start_timeout == 120);
    CHECK(run.info.limit_text == "5000 nodes");
    CHECK(run.info.total_games == 102);

    setup.limit     = LimitKind::Time;
    setup.tc_base_s = 10;
    setup.tc_inc_s  = 0.1;
    setup.mode      = MatchMode::Sprt;
    run             = buildRun(setup, engines, topology, dir);
    CHECK(run.tournament.concurrency == 1);  // physical cores - 1
    CHECK(run.engines[1].limit.tc.time == 10000);
    CHECK(run.engines[1].limit.tc.increment == 100);
    CHECK(run.engines[1].limit.nodes == 0);
    CHECK(run.tournament.sprt.enabled);
    CHECK(run.info.total_games == 0);
    CHECK(run.info.limit_text == "10+0.1");
    CHECK(run.spec.sprt_bias == 0);
    CHECK(run.spec.sprt_min_games == 0);

    // An Elo bias moves both bounds the SPRT is given; the minimum of games is the tournament's.
    setup.sprt_bias      = 5;
    setup.sprt_min_games = 2000;
    run                  = buildRun(setup, engines, topology, dir);
    CHECK(run.tournament.sprt.elo0 == setup.sprt_elo0 + 5);
    CHECK(run.tournament.sprt.elo1 == setup.sprt_elo1 + 5);
    CHECK(run.spec.sprt_bias == 5);
    CHECK(run.spec.sprt_min_games == 2000);
    CHECK(run.info.elo0 - run.info.sprt_bias == setup.sprt_elo0);
    CHECK(run.info.sprt_min_games == 2000);
    setup.sprt_bias      = 0;
    setup.sprt_min_games = 0;

    // A time per move, and a depth: like a node count, it does not depend on the machine's speed.
    setup.limit        = LimitKind::MoveTime;
    setup.move_s       = 0.5;
    setup.tc_margin_ms = 50;
    run                = buildRun(setup, engines, topology, dir);
    CHECK(run.engines[0].limit.tc.fixed_time == 500);
    CHECK(run.engines[0].limit.tc.timemargin == 50);
    CHECK(run.engines[0].limit.tc.time == 0);
    CHECK(run.info.limit == LimitKind::MoveTime);
    CHECK(run.info.limit_text == "0.5 s/move");
    setup.limit = LimitKind::Depth;
    setup.depth = 12;
    run         = buildRun(setup, engines, topology, dir);
    CHECK(run.engines[1].limit.plies == 12);
    CHECK(run.engines[1].limit.tc.fixed_time == 0);
    CHECK(run.tournament.concurrency == 4);
    CHECK(run.info.limit == LimitKind::Depth);
    CHECK(run.info.limit_text == "depth 12");
    setup.depth = 0;
    CHECK_THROWS((void)buildRun(setup, engines, topology, dir));
    setup.limit        = LimitKind::Time;
    setup.tc_margin_ms = 0;

    // Affinity is off by default; a multi-threaded engine turns it off when asked. macOS has none.
    CHECK_FALSE(buildRun(setup, engines, topology, dir).tournament.affinity);
    setup.affinity     = true;
    engines[0].options = {{"Threads", "4"}};
    CHECK_FALSE(buildRun(setup, engines, topology, dir).tournament.affinity);
    engines[0].options.clear();
    CHECK(buildRun(setup, engines, topology, dir).tournament.affinity == AFFINITY_SUPPORTED);

    setup.engine_b = "missing";
    CHECK_THROWS((void)buildRun(setup, engines, topology, dir));

    // A round robin: common Hash, an engine's own Threads, time odds; the engine without a Hash option keeps none.
    engines[0].uci_options = {{"Hash", "spin", "16", "1", "1024"}, {"Threads", "spin", "1", "1", "64"}};
    engines[1].uci_options = {{"Threads", "spin", "1", "1", "64"}};
    setup.format           = TournamentFormat::RoundRobin;
    setup.participants     = {{"new", 0, 4, 50}, {"old"}};
    setup.common_hash      = 256;
    setup.cycles           = 3;
    setup.limit            = LimitKind::Time;
    setup.tc_base_s        = 60;
    setup.tc_inc_s         = 1;
    run                    = buildRun(setup, engines, topology, dir);
    REQUIRE(run.engines.size() == 2);
    CHECK(run.spec.format == tour::Format::RoundRobin);
    CHECK(run.spec.cycles == 3);
    CHECK_FALSE(run.tournament.sprt.enabled);
    CHECK(run.info.total_games == 6);
    const auto option = [](const fastchess::EngineConfiguration& c, const std::string& name) -> std::string {
        for (const auto& [k, v] : c.options) {
            if (k == name) return v;
        }
        return "";
    };
    CHECK(option(run.engines[0], "Hash") == "256");
    CHECK(option(run.engines[0], "Threads") == "4");
    CHECK(option(run.engines[1], "Hash") == "64");  // its own value: it has no Hash option to force
    CHECK(run.engines[0].limit.tc.time == 30000);
    CHECK(run.engines[0].limit.tc.increment == 500);
    CHECK(run.engines[1].limit.tc.time == 60000);

    // Chess960: every engine plays it, the 960 positions when there is no book.
    setup.chess960 = true;
    CHECK_THROWS((void)buildRun(setup, engines, topology, dir));  // neither has UCI_Chess960
    engines[0].uci_options.push_back({"UCI_Chess960", "check", "false"});
    engines[1].uci_options.push_back({"UCI_Chess960", "check", "false"});
    run = buildRun(setup, engines, topology, dir);
    CHECK(run.tournament.variant == fastchess::VariantType::FRC);
    CHECK(run.engines[0].variant == fastchess::VariantType::FRC);
    CHECK(fs::path(run.tournament.opening.file).filename() == "chess960.epd");
    CHECK(fs::is_regular_file(run.tournament.opening.file));
    setup.chess960 = false;

    setup.participants = {{"new"}, {"new"}};
    CHECK_THROWS((void)buildRun(setup, engines, topology, dir));
    setup.participants = {{"new"}};
    CHECK_THROWS((void)buildRun(setup, engines, topology, dir));

    // A Polyglot book: its lines become positions in the tournament folder.
    setup.participants = {{"new"}, {"old"}};
    {
        const auto bin = dir / "tiny.bin";
        std::ofstream out(bin, std::ios::binary);
        const auto put = [&](uint64_t v, int bytes) {
            for (int i = bytes - 1; i >= 0; --i) out.put(static_cast<char>((v >> (8 * i)) & 0xff));
        };
        for (const uint16_t move : {uint16_t(0x031c), uint16_t(0x02db)}) {  // e2e4, d2d4
            put(chess::Board().hash(), 8);
            put(move, 2);
            put(10, 2);
            put(0, 4);
        }
        out.close();
        setup.book       = bin.string();
        setup.book_plies = 1;
        run              = buildRun(setup, engines, topology, dir / "polyglot");
        CHECK(run.tournament.opening.format == fastchess::FormatType::EPD);
        CHECK(fs::path(run.tournament.opening.file) == dir / "polyglot" / "tiny-1plies.epd");
        std::ifstream epd(run.tournament.opening.file);
        int lines = 0;
        for (std::string line; std::getline(epd, line);) ++lines;
        CHECK(lines == 2);
        // In random order, drawn in order already from the seed: played in that order. The book, its depth and the
        // randomness are kept for the line under the standings.
        CHECK(run.tournament.opening.order == fastchess::OrderType::SEQUENTIAL);
        CHECK(run.spec.polyglot_book == bin.string());
        CHECK(run.spec.polyglot_plies == 1);
        CHECK(run.spec.book_randomness == 0);
        CHECK(run.spec.unbalanced_cp == 0);  // not looked for unless asked
        setup.unbalanced_enabled = true;
        setup.unbalanced_replace = true;
        run                      = buildRun(setup, engines, topology, dir / "polyglot-unbalanced");
        CHECK(run.spec.unbalanced_cp == 200);
        CHECK(run.spec.unbalanced_moves == 4);
        CHECK(run.spec.unbalanced_replace);
        setup.unbalanced_enabled = false;
        // The best move only: one line (both moves weigh the same here, so both stay); clamped beyond the limits.
        setup.book_randomness = -300;
        run                   = buildRun(setup, engines, topology, dir / "polyglot-best");
        CHECK(run.spec.book_randomness == -100);
        // The same seed draws the same order.
        setup.seed            = 12;
        setup.book_randomness = 0;
        const auto first      = buildRun(setup, engines, topology, dir / "polyglot-a");
        const auto second     = buildRun(setup, engines, topology, dir / "polyglot-b");
        const auto read       = [](const std::string& path) {
            std::ifstream in(path);
            return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        };
        CHECK(read(first.tournament.opening.file) == read(second.tournament.opening.file));
        setup.seed = 0;
        setup.book.clear();
        setup.book_plies = -1;
    }

    // A program that is not there any more.
    engines[1].cmd = (dir / "moved.exe").string();
    CHECK_THROWS_WITH((void)buildRun(setup, engines, topology, dir),
                      doctest::Contains("The program of old is not found"));

    fs::remove_all(dir);
}

TEST_CASE("the 960 Chess960 starting positions: 518 is the usual one, all different and legal") {
    CHECK(chess960Fen(518) == "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1");
    CHECK(chess960Fen(0) == "bbqnnrkr/pppppppp/8/8/8/8/PPPPPPPP/BBQNNRKR w KQkq - 0 1");
    std::set<std::string> seen;
    for (int n = 0; n < 960; ++n) {
        const auto fen  = chess960Fen(n);
        const auto rank = fen.substr(fen.rfind('/') + 1, 8);
        seen.insert(rank);
        // Bishops on squares of both colours, the king between the rooks.
        const auto b1 = rank.find('B'), b2 = rank.rfind('B');
        CHECK((b1 + b2) % 2 == 1);
        const auto r1 = rank.find('R'), k = rank.find('K'), r2 = rank.rfind('R');
        CHECK((r1 < k && k < r2));
        chess::Board board(fen, true);
        CHECK(board.getFen(false).substr(0, 8) == fen.substr(0, 8));
    }
    CHECK(seen.size() == 960);
}

TEST_CASE("engine lists of ChessGUI, cutechess and Arena are imported") {
    const auto dir = tempDir("import");
    fs::create_directories(dir / "engines" / "fruit");
    std::ofstream(dir / "engines" / "fruit" / "fruit.exe") << "x";

    // ChessGUI: ChsGUI_Eng.TXT and the UCI options in ChsGUI_Cfg.ini, Windows paths.
    std::ofstream(dir / "ChsGUI_Eng.TXT")
        << "[Fruit 2.1]\r\nMyName=Fruit 2.1\r\nEngineFile=engines\\fruit\\fruit.exe\r\n"
           "CommandLine=\r\nEngineCode=1 0 0\r\n\r\n[Human_1]\r\nMyName=Human_1\r\n";
    std::ofstream(dir / "ChsGUI_Cfg.ini") << "[Fruit 2.1]\r\nHash=64\r\nOwnBook=false\r\n";
    auto result = importEngineList(dir / "ChsGUI_Eng.TXT");
    REQUIRE(result.engines.size() == 1);
    CHECK(result.engines[0].name == "Fruit 2.1");
    CHECK(result.engines[0].protocol.empty());  // ChessGUI does not say: the probe finds out
    CHECK(fs::path(result.engines[0].cmd) == (dir / "engines" / "fruit" / "fruit.exe").lexically_normal());
    REQUIRE(result.engines[0].options.size() == 2);
    CHECK(result.engines[0].options[0] == std::make_pair(std::string("Hash"), std::string("64")));

    // cutechess: engines.json, with a WinBoard engine.
    std::ofstream(dir / "engines.json") << R"([
        {"name": "Fruit", "command": "fruit.exe", "workingDirectory": "engines/fruit", "protocol": "uci",
         "options": [{"name": "Hash", "type": "spin", "default": 16, "value": 128}]},
        {"name": "Crafty", "command": "crafty", "protocol": "xboard"}])";
    result = importEngineList(dir / "engines.json");
    REQUIRE(result.engines.size() == 2);
    CHECK(result.engines[0].name == "Fruit");
    CHECK(result.engines[0].protocol == "uci");
    CHECK(fs::path(result.engines[0].cmd).filename() == "fruit.exe");
    REQUIRE(result.engines[0].options.size() == 1);
    CHECK(result.engines[0].options[0].second == "128");
    CHECK(result.engines[1].name == "Crafty");
    CHECK(result.engines[1].protocol == "xboard");
    // The JSON lists too say which programs are not there.
    REQUIRE(result.notes.size() == 1);
    CHECK(result.notes[0].find("Crafty") != std::string::npos);

    // An INI list with Command= and Type= (Arena style).
    std::ofstream(dir / "arena.cfg")
        << "[Fruit]\nCommand=engines/fruit/fruit.exe\nType=UCI\n[Old]\nCommand=old.exe\nType=Winboard\n";
    result = importEngineList(dir / "arena.cfg");
    REQUIRE(result.engines.size() == 2);
    CHECK(result.engines[0].name == "Fruit");
    CHECK(result.engines[0].protocol == "uci");
    CHECK(result.engines[1].protocol == "xboard");

    fs::remove_all(dir);
}

TEST_CASE("Arena's ArenaENG.cfg is imported: program, arguments, type, folder and UCI options") {
    const auto dir = tempDir("import-arena");
    for (const char* program :
         {"Engines/Stockfish/stockfish-windows-x86-64-avx2.exe", "Engines/Crafty 25.2/crafty-25.2-x64.exe",
          "Engines/cray_blitz_49h_uci_ja/Data/CrayBlitz_49h_uci.exe", "Engines/Spike/Spike1.4.exe",
          "Engines/H\xC3\xA9l\xC3\xA8ne/h\xC3\xA9l\xC3\xA8ne.exe"}) {
        fs::create_directories((dir / program).parent_path());
        std::ofstream(dir / program) << "x";
    }

    // As Arena writes it: Windows paths from its folder, CRLF, Windows-1252, a section per engine after the list.
    std::ofstream(dir / "ArenaENG.cfg", std::ios::binary)
        << "[Engines]\r\n"
           "Stockfish 17=%ArenaPath%\\Engines\\Stockfish\\stockfish-windows-x86-64-avx2.exe||8|the Stockfish "
           "developers|1||Norway||100|0|0|0|||||0|||\r\n"
           "Crafty 25.2=%ArenaPath%\\Engines\\Crafty 25.2\\crafty-25.2-x64.exe|xboard|9|Robert Hyatt|2|%ArenaPath%"
           "\\Engines\\Crafty 25.2\\|USA||100|0|0|0|||||0|||\r\n"
           "CrayBlitz_49h_uci=%ArenaPath%\\Engines\\cray_blitz_49h_uci_ja\\Data\\CrayBlitz_49h_uci.exe||37||0||||100|"
           "0|0|0|||||0|||\r\n"
           "Spike 1.4=%arenapath%\\Engines\\Spike\\Spike1.4.exe||6|V. B\xF6hm & R. Sch\xE4"
           "fer|1||Germany||100|0|0|0|||||0||Bundle,Arena Partner|\r\n"
           "Rybka 2.3.2a 32 bit=%ArenaPath%\\Engines\\Rybka\\Rybkav2.3.2a.mp.w32.exe||0|Vasik Rajlich|1||USA||100|0|0|"
           "0|||||0||Bundle|\r\n"
           "Sunfish=%ArenaDrive%\\Users\\Jean\\sunfish\\sunfish.bat||15||3||||100|0|0|0|||||0|||\r\n"
           "H\xE9l\xE8ne 1.0=%ArenaPath%\\Engines\\H\xE9l\xE8ne\\h\xE9l\xE8ne.exe||10||1||France||100|0|0|0|||||"
           "0|2200||\r\n"
           "\r\n"
           "[Stockfish 17]\r\nDebug Log File=<empty>\r\nThreads=2\r\nHash=256\r\nSyzygyPath=%ArenaPath%\\TB\r\n\r\n"
           "[Crafty 25.2]\r\nInitString=<empty>\r\nLevelType=1\r\nProtocol=2\r\n\r\n"
           "[CrayBlitz_49h_uci]\r\nProgram=CrayBlitz.exe\r\nInitString=<empty>\r\nHash=2\r\nProtocol=2\r\n";

    const auto result = importEngineList(dir / "ArenaENG.cfg");
    REQUIRE(result.engines.size() == 5);
    const auto& stockfish = result.engines[0];
    CHECK(stockfish.name == "Stockfish 17");
    CHECK(fs::path(stockfish.cmd) == dir / "Engines" / "Stockfish" / "stockfish-windows-x86-64-avx2.exe");
    CHECK(stockfish.protocol == "uci");
    CHECK(stockfish.args.empty());
    CHECK(stockfish.dir.empty());
    REQUIRE(stockfish.options.size() == 4);
    CHECK(stockfish.options[0] == std::make_pair(std::string("Debug Log File"), std::string()));
    CHECK(stockfish.options[2] == std::make_pair(std::string("Hash"), std::string("256")));
    CHECK(stockfish.options[3].second == dir.string() + "\\TB");

    // A WinBoard engine with arguments and a folder (spaces in both paths); its section is Arena's, not options.
    const auto& crafty = result.engines[1];
    CHECK(crafty.name == "Crafty 25.2");
    CHECK(fs::path(crafty.cmd) == dir / "Engines" / "Crafty 25.2" / "crafty-25.2-x64.exe");
    CHECK(crafty.args == "xboard");
    CHECK(crafty.protocol == "xboard");
    CHECK(fs::path(crafty.dir) == dir / "Engines" / "Crafty 25.2");
    CHECK(crafty.options.empty());

    // Type 0, Arena finds out: the probe after the import does.
    CHECK(result.engines[2].name == "CrayBlitz_49h_uci");
    CHECK(result.engines[2].protocol.empty());
    CHECK(result.engines[2].options.empty());

    CHECK(result.engines[3].name == "Spike 1.4");
    CHECK(fs::path(result.engines[3].cmd) == dir / "Engines" / "Spike" / "Spike1.4.exe");

    // Windows-1252 names and paths become UTF-8.
    CHECK(result.engines[4].name == "H\xC3\xA9l\xC3\xA8ne 1.0");
    CHECK(fs::path(result.engines[4].cmd) == dir / "Engines" / "H\xC3\xA9l\xC3\xA8ne" / "h\xC3\xA9l\xC3\xA8ne.exe");

    // Programs that are not there are left out, and said.
    REQUIRE(result.notes.size() == 2);
    CHECK(result.notes[0].find("Rybka") != std::string::npos);
    CHECK(result.notes[1].find("Sunfish") != std::string::npos);
    CHECK(result.notes[1].find("sunfish.bat") != std::string::npos);

    // A file with no engine in it gives none, and no note.
    std::ofstream(dir / "empty.cfg") << "[Engines]\r\n\r\n[Options]\r\nHash=64\r\n";
    const auto empty = importEngineList(dir / "empty.cfg");
    CHECK(empty.engines.empty());
    CHECK(empty.notes.empty());

    fs::remove_all(dir);
}

TEST_CASE("string options that hold a file or a folder are told by their name") {
    const auto kind = [](const char* name, const char* type = "string") {
        UciOptionInfo o;
        o.name = name;
        o.type = type;
        return optionPath(o);
    };
    CHECK(kind("EvalFile") == OptionPath::File);
    CHECK(kind("BookFile") == OptionPath::File);
    CHECK(kind("WeightsFile") == OptionPath::File);
    CHECK(kind("SyzygyPath") == OptionPath::Folder);
    CHECK(kind("NalimovPath") == OptionPath::Folder);
    CHECK(kind("Book Path") == OptionPath::Folder);
    CHECK(kind("UCI_Opponent") == OptionPath::None);
    CHECK(kind("OwnBook", "check") == OptionPath::None);
}

TEST_CASE("an engine imported again is known by its program and arguments, not by its options") {
    EngineEntry known;
    known.cmd     = "/engines/sf/stockfish";
    known.options = {{"UCI_ShowWDL", "true"}};  // what its first read added
    EngineEntry again;
    again.cmd     = "/engines/sf/stockfish";
    again.options = {{"Hash", "16"}};
    CHECK(sameEngine(known, again));
    again.args = "--large-pages";
    CHECK_FALSE(sameEngine(known, again));
    again.args = "";
    again.cmd  = "/engines/SF/Stockfish";
#ifdef _WIN32
    CHECK(sameEngine(known, again));
#else
    CHECK_FALSE(sameEngine(known, again));
#endif
}

TEST_CASE("the engine searches find the name, the name reported, the author, the program and the notes") {
    namespace fs = std::filesystem;
    EngineEntry e;
    e.name      = "SF dev";
    e.id_name   = "Stockfish 250101";
    e.id_author = "the Stockfish developers";
    e.cmd       = "/engines/sf/stockfish-avx2";
    e.notes     = "Strong at blitz.\nLoses on time at 1+0.01 with Hash 4096.";
    CHECK(engineMatches(e, ""));
    CHECK(engineMatches(e, "sf DEV"));
    CHECK(engineMatches(e, "250101"));
    CHECK(engineMatches(e, "developers"));
    CHECK(engineMatches(e, "avx2"));
    CHECK(engineMatches(e, "BLITZ"));
    CHECK(engineMatches(e, "loses on time"));
    CHECK_FALSE(engineMatches(e, "komodo"));

    // The notes are kept in engines.json.
    const auto dir = fs::temp_directory_path() / "fcg-notes-test";
    fs::remove_all(dir);
    Storage storage(dir);
    storage.saveEngines({e});
    const auto engines = storage.loadEngines();
    REQUIRE(engines.size() == 1);
    CHECK(engines[0].notes == e.notes);
    fs::remove_all(dir);
}

TEST_CASE("opponents are suggested around a rating, among the active engines that work, the closest first") {
    const auto engine = [](std::string name, int elo, int check_ok = 1) {
        EngineEntry e;
        e.name     = std::move(name);
        e.elo      = elo;
        e.check_ok = check_ok;
        return e;
    };
    std::vector<EngineEntry> library = {
        engine("Seed", 3000),          engine("Near", 3040),     engine("Below", 2950),   engine("Tie A", 3100),
        engine("Tie B", 2900),         engine("Far", 3200),      engine("No Elo", 0),     engine("Failed", 3010, 0),
        engine("Unchecked", 3005, -1), engine("Inactive", 3001), engine("Rebuilt", 3002), engine("Gone", 3003)};
    library[9].inactive       = true;
    library[10].program_state = ProgramState::Changed;
    library[11].program_state = ProgramState::Missing;

    CHECK(engineWorks(library[0]));
    CHECK_FALSE(engineWorks(library[7]));
    CHECK_FALSE(engineWorks(library[8]));
    CHECK_FALSE(engineWorks(library[10]));
    CHECK_FALSE(engineWorks(library[11]));

    CHECK(suggestOpponents(library, 3000, 150, 8, {"Seed"}) ==
          std::vector<std::string>{"Near", "Below", "Tie A", "Tie B"});
    CHECK(suggestOpponents(library, 3000, 150, 2, {"Seed"}) == std::vector<std::string>{"Near", "Below"});
    CHECK(suggestOpponents(library, 3000, 250, 8, {"Seed", "Near"}) ==
          std::vector<std::string>{"Below", "Tie A", "Tie B", "Far"});
    CHECK(suggestOpponents(library, 3000, 10, 8, {"Seed"}).empty());
}

TEST_CASE("a folder is opened by a file URL that spaces, accents and # cannot break") {
    CHECK(ui::fileUrl("/home/user/runs/2026_RR") == "file:///home/user/runs/2026_RR");
    CHECK(ui::fileUrl(std::filesystem::path(u8"/home/Hélène/Mes tournois #2")) ==
          "file:///home/H%C3%A9l%C3%A8ne/Mes%20tournois%20%232");
    CHECK(ui::fileUrl("C:/Users/x") == "file:///C:/Users/x");
}

TEST_CASE("text that is not UTF-8 is read as Windows-1252, and never stops engines.json from being written") {
    namespace fs = std::filesystem;
    CHECK(toUtf8("G\xC3\xA9za") == "G\xC3\xA9za");                    // already UTF-8
    CHECK(toUtf8("G\xE9za") == "G\xC3\xA9za");                        // Latin-1
    CHECK(toUtf8("\x80 \x99") == "\xE2\x82\xAC \xE2\x84\xA2");        // Windows-1252: euro, trade mark
    CHECK(toUtf8("\xC0\xAF") == "\xC3\x80\xC2\xAF");                  // an overlong form is not UTF-8
    CHECK(toUtf8("\xED\xA0\x80") == "\xC3\xAD\xC2\xA0\xE2\x82\xAC");  // nor a surrogate
    CHECK(toUtf8("caf\xC3") == "caf\xC3\x83");                        // nor a sequence cut short

    // An engine list written by a Windows program, accents in Windows-1252.
    const auto dir = fs::temp_directory_path() / "fcg-utf8-test";
    fs::remove_all(dir);
    fs::create_directories(dir);
    std::ofstream(dir / "arena.cfg") << "[R\xE9sum\xE9]\nCommand=engines/r\xE9sum\xE9.exe\nType=UCI\n";
    const auto imported = importEngineList(dir / "arena.cfg");
    REQUIRE(imported.engines.size() == 1);
    CHECK(imported.engines[0].name == "R\xC3\xA9sum\xC3\xA9");

    // Whatever an engine wrote is saved, with U+FFFD for what is not UTF-8.
    Storage storage(dir / "profile");
    EngineEntry e;
    e.name      = "Old";
    e.id_author = "G\xE9za";
    storage.saveEngines({e});
    const auto engines = storage.loadEngines();
    REQUIRE(engines.size() == 1);
    CHECK(engines[0].id_author == "G\xEF\xBF\xBDza");
    fs::remove_all(dir);
}

TEST_CASE("the tournaments folder is kept in settings.json, the default restored by an empty path") {
    namespace fs     = std::filesystem;
    const auto root  = fs::temp_directory_path() / "fcg-storage-test";
    const auto other = fs::temp_directory_path() / "fcg-storage-test-elsewhere";
    fs::remove_all(root);

    {
        Storage storage(root);
        CHECK(storage.runsDir() == root / "runs");
        storage.setRunsDir(other);
        CHECK(storage.runsDir() == other);
    }
    Storage reopened(root);
    CHECK(reopened.runsDir() == other);  // headless mode reads it too

    reopened.setRunsDir({});
    CHECK(reopened.runsDir() == root / "runs");
    CHECK(Storage(root).runsDir() == root / "runs");
}

TEST_CASE("the engine folder is remembered in settings.json; an engine is active unless marked inactive") {
    namespace fs    = std::filesystem;
    const auto root = fs::temp_directory_path() / "fcg-storage-engine-folder";
    fs::remove_all(root);
    fs::create_directories(root);
    {
        Storage storage(root);
        CHECK(storage.engineFolder().empty());
        storage.setEngineFolder(root / "engines");
        storage.setRunsDir(root / "elsewhere");  // the other settings stay
    }
    Storage storage(root);
    CHECK(storage.engineFolder() == root / "engines");
    CHECK(storage.runsDir() == root / "elsewhere");

    // engines.json of an earlier version: no "inactive", every engine active.
    std::ofstream(root / "engines.json") << R"([{"name": "Old", "cmd": "/e/old"}])";
    auto engines = storage.loadEngines();
    REQUIRE(engines.size() == 1);
    CHECK_FALSE(engines[0].inactive);
    engines[0].inactive = true;
    storage.saveEngines(engines);
    CHECK(storage.loadEngines().at(0).inactive);
    fs::remove_all(root);
}

TEST_CASE("the library engine chosen for a PGN player is kept with the engine, in engines.json") {
    namespace fs    = std::filesystem;
    const auto root = fs::temp_directory_path() / "fcg-storage-aliases";
    fs::remove_all(root);
    fs::create_directories(root);
    Storage storage(root);

    // engines.json of an earlier version: no "aliases".
    std::ofstream(root / "engines.json")
        << R"([{"name": "Stockfish 17", "cmd": "/e/sf"}, {"name": "Stockfish 16", "cmd": "/e/sf16"}])";
    auto engines = storage.loadEngines();
    REQUIRE(engines.size() == 2);
    CHECK(engines[0].aliases.empty());
    CHECK(libraryAliases(engines).empty());

    // A choice, then another engine for the same player, letter case and spaces aside: it moves.
    CHECK(setLibraryAlias(engines, "Stockfish 17 64-bit", "Stockfish 16"));
    CHECK(setLibraryAlias(engines, "stockfish 17  64-BIT", "Stockfish 17"));
    CHECK_FALSE(setLibraryAlias(engines, "Stockfish 17 64-bit", "Stockfish 17"));  // already so
    CHECK(engines[1].aliases.empty());
    CHECK(engines[0].aliases == std::vector<std::string>{"stockfish 17  64-BIT"});
    CHECK(libraryAlias(engines, "Stockfish 17 64-bit") == "Stockfish 17");
    CHECK(libraryAlias(engines, "Stockfish 17") == "");
    CHECK(setLibraryAlias(engines, "SF 16", "Stockfish 16"));

    // Kept in engines.json, and read back as the map the games are read with.
    storage.saveEngines(engines);
    const auto back = storage.loadEngines();
    REQUIRE(back.size() == 2);
    CHECK(back[0].aliases == engines[0].aliases);
    CHECK(libraryAliases(back) ==
          std::map<std::string, std::string>{{"stockfish 17  64-BIT", "Stockfish 17"}, {"SF 16", "Stockfish 16"}});
    {
        std::ifstream in(root / "engines.json");
        const std::string text(std::istreambuf_iterator<char>(in), {});
        CHECK(text.find("aliases") != std::string::npos);
    }

    // A separate engine again: the name is dropped, and an engine without names writes none.
    auto edited = back;
    CHECK(setLibraryAlias(edited, "Stockfish 17 64-bit", ""));
    CHECK(edited[0].aliases.empty());
    CHECK(nlohmann::json(edited[0]).count("aliases") == 0);
    fs::remove_all(root);
}

TEST_CASE("PGN players: one the user left a separate engine is neither warned about nor offered again") {
    namespace fs    = std::filesystem;
    const auto root = fs::temp_directory_path() / "fcg-separate-players";
    fs::remove_all(root);
    fs::create_directories(root);
    // settings.json of an earlier version: none.
    std::ofstream(root / "settings.json") << R"({"rating_pgns": ["/p/list.pgn"]})";
    Storage storage(root);
    auto separate = storage.separatePlayers();
    CHECK(separate.empty());

    // Letter case and spaces aside, as the aliases.
    CHECK(setSeparatePlayer(separate, "Stockfish 17 64-bit", true));
    CHECK_FALSE(setSeparatePlayer(separate, "stockfish 17  64-BIT", true));  // already so
    CHECK(isSeparatePlayer(separate, "STOCKFISH 17 64-bit"));
    CHECK_FALSE(isSeparatePlayer(separate, "Stockfish 17"));
    CHECK(setSeparatePlayer(separate, "Komodo", true));
    storage.setSeparatePlayers(separate);
    CHECK(Storage(root).separatePlayers() == std::vector<std::string>{"Stockfish 17 64-bit", "Komodo"});
    CHECK(Storage(root).ratingPgns().size() == 1);  // the other settings kept
    // A library engine chosen for it afterwards: no longer separate.
    CHECK(setSeparatePlayer(separate, "komodo", false));
    CHECK_FALSE(setSeparatePlayer(separate, "komodo", false));
    CHECK(separate == std::vector<std::string>{"Stockfish 17 64-bit"});

    // After a PGN file is added: shown only for a player the library engines may be, undecided, and new.
    using Player = tour::GameDb::Player;
    const Player hinted{"Stockfish 17 64-bit", "", {"Stockfish 17"}, false};
    const Player ambiguous{"Lc0", "", {"LC0", "lc0"}, true};
    const Player chosen{"SF dev", "Stockfish 17", {}, false};
    const Player unknown{"Rybka", "", {}, false};
    CHECK_FALSE(reviewPgnPlayers({hinted}, {}, separate));  // said separate
    CHECK(reviewPgnPlayers({hinted}, {}, {}));
    CHECK(reviewPgnPlayers({ambiguous}, {}, separate));
    CHECK_FALSE(reviewPgnPlayers({ambiguous}, {"lc0"}, separate));  // offered before the file was added
    CHECK_FALSE(reviewPgnPlayers({chosen, unknown}, {}, {}));
    fs::remove_all(root);
}

TEST_CASE("an engine list that cannot be read is set aside, not replaced by an empty one") {
    namespace fs    = std::filesystem;
    const auto root = fs::temp_directory_path() / "fcg-storage-unreadable";
    fs::remove_all(root);
    fs::create_directories(root);
    std::ofstream(root / "engines.json") << "[{\"name\": \"Stockfish\", ";  // cut short

    Storage storage(root);
    CHECK(storage.loadEngines().empty());
    REQUIRE(fs::exists(root / "engines.json.unreadable"));
    storage.saveEngines({});  // what quitting does
    {
        std::ifstream in(root / "engines.json.unreadable");  // closed before the folder is removed (Windows)
        CHECK(std::string(std::istreambuf_iterator<char>(in), {}).find("Stockfish") != std::string::npos);
    }

    // A second unreadable list does not replace the first one set aside.
    std::ofstream(root / "engines.json") << "garbage";
    CHECK(storage.loadEngines().empty());
    CHECK(fs::exists(root / "engines.json.unreadable2"));
    fs::remove_all(root);
}

TEST_CASE("the engine list before its last change is kept, and used when engines.json is lost") {
    namespace fs    = std::filesystem;
    const auto root = fs::temp_directory_path() / "fcg-storage-backup";
    fs::remove_all(root);

    Storage storage(root);
    EngineEntry a, b;
    a.name = "A";
    b.name = "B";
    storage.saveEngines({a});
    storage.saveEngines({a, b});
    CHECK(storage.loadEngines().size() == 2);

    // Emptied by a power cut on a disk that did not keep its promise.
    std::ofstream(root / "engines.json", std::ios::trunc).close();
    const auto engines = storage.loadEngines();
    REQUIRE(engines.size() == 1);
    CHECK(engines[0].name == "A");
    fs::remove_all(root);
}

#ifndef _WIN32
TEST_CASE("settings.json stays readable by its owner only once it holds the lichess token") {
    namespace fs    = std::filesystem;
    const auto root = fs::temp_directory_path() / "fcg-storage-token";
    fs::remove_all(root);

    Storage storage(root);
    storage.setLichessToken("lip_secret");
    const auto owner_only = fs::perms::owner_read | fs::perms::owner_write;
    CHECK(fs::status(root / "settings.json").permissions() == owner_only);
    // Other settings rewrite the file.
    storage.setRunsDir(root / "elsewhere");
    storage.setRatingPgns({root / "a.pgn"});
    CHECK(fs::status(root / "settings.json").permissions() == owner_only);
    CHECK(storage.lichessToken() == "lip_secret");
    fs::remove_all(root);
}
#endif

TEST_CASE("a settings.json of another shape is taken as empty, at start and when a setting is saved") {
    namespace fs    = std::filesystem;
    const auto root = fs::temp_directory_path() / "fcg-storage-settings";
    for (const char* text : {"[]", "null", "\"x\"", "{\"tournaments_dir\": 5, \"lichess_token\": null}"}) {
        CAPTURE(text);
        fs::remove_all(root);
        fs::create_directories(root);
        std::ofstream(root / "settings.json") << text;
        Storage storage(root);
        CHECK(storage.runsDir() == root / "runs");
        CHECK(storage.lichessToken().empty());
        CHECK(storage.ratingPgns().empty());
        storage.setLichessToken("token");
        CHECK(storage.lichessToken() == "token");
    }
    fs::remove_all(root);
}

#ifndef _WIN32
TEST_CASE("checking an engine in a folder that cannot be searched says so, it does not throw") {
    namespace fs   = std::filesystem;
    const auto dir = fs::temp_directory_path() / "fcg-check-locked";
    fs::remove_all(dir);
    fs::create_directories(dir);
    fs::permissions(dir, fs::perms::none);
    EngineEntry entry;
    entry.cmd = (dir / "engine").string();
    CheckResult result;
    CHECK_NOTHROW(result = checkEngine(entry));
    CHECK_FALSE(result.ok);
    fs::permissions(dir, fs::perms::owner_all);
    fs::remove_all(dir);
}
#endif

TEST_CASE("names that cannot be file names are made fit for one") {
    CHECK(cleanName("Hiarcs \xDC 15/x:y") == "Hiarcs___15_x_y");
    CHECK(cleanName("Stockfish-17.1_dev") == "Stockfish-17.1_dev");

    // A template's name keeps what Windows allows.
    CHECK(fileNameOf("Blitz 3+2 été") == "Blitz 3+2 été");
    CHECK(fileNameOf("a<b>c:d\"e/f\\g|h?i*j\tk") == "a_b_c_d_e_f_g_h_i_j_k");
    CHECK(fileNameOf("gauntlet. ") == "gauntlet__");
    CHECK(fileNameOf("con") == "_con");
    CHECK(fileNameOf("COM1.json") == "_COM1.json");
    CHECK(fileNameOf("COM10") == "COM10");
    CHECK(fileNameOf("Console") == "Console");
}

TEST_CASE("a name from a remote machine's listing is taken only when it stays a file of the folder") {
    for (const char* name : {"game.pgn", "Blitz 3+2 Ã©tÃ©.pgn", "start-Gaia 4.4.4.log", "journal.jsonl", ".hidden"}) {
        CAPTURE(name);
        CHECK(tour::plainFileName(name));
    }
    for (const char* name : {"", ".", "..", "../games.pgn", "..\\games.pgn", "logs/game-1.log", "C:games.pgn",
                             "games.pgn:stream", "a\nb.pgn"}) {
        CAPTURE(name);
        CHECK_FALSE(tour::plainFileName(name));
    }
}

TEST_CASE("search statistics are read back from the move comments, without replaying the moves") {
    fastchess::config::Pgn config;
    config.track_nps = true;
    auto data        = sampleGame(true);
    for (std::size_t i = 0; i < data.moves.size(); ++i) data.moves[i].nps = 1000 * (i + 1);
    const auto pgn = fastchess::pgn::PgnBuilder(config, data, 1).get();

    int white = 0, black = 0, depth = 0;
    int64_t time = 0, nps = 0;
    forEachMoveComment(pgn, [&](bool white_moved, const ReplayMove& move) {
        (white_moved ? white : black)++;
        depth += move.depth;
        time += move.time_ms;
        nps += move.nps;
    });
    CHECK(white == 4);
    CHECK(black == 3);
    CHECK(depth == 10 + 11 + 12 + 13 + 14 + 15 + 16);
    CHECK(time == 7 * 1234 + 21);
    CHECK(nps == 1000 * 28);

    // Black first from a FEN.
    const auto fen = "[FEN \"8/8/8/8/8/8/8/k6K b - - 0 1\"]\n\n1... Ka2 {+0.00/5 0.100s} 2. Kh2 {+0.00/6 0.200s}";
    std::vector<bool> movers;
    forEachMoveComment(fen, [&](bool white_moved, const ReplayMove&) { movers.push_back(white_moved); });
    CHECK(movers == std::vector<bool>{false, true});
}

TEST_CASE("SPRT calculator: fishtest's pass probabilities and expected games") {
    // Reference values from fishtest's own sprt.js.
    const auto normalized = sprtPlan(0.05, 0.05, 0, 2, "normalized", 0.49, 191);
    REQUIRE(normalized.valid);
    CHECK(normalized.elo0 == doctest::Approx(0.0));
    CHECK(normalized.elo1 == doctest::Approx(1.019165186));
    CHECK(normalized.at(normalized.elo0).pass == doctest::Approx(0.05));
    CHECK(normalized.at(normalized.elo1).pass == doctest::Approx(0.95));
    CHECK(normalized.at(normalized.elo1).games == doctest::Approx(159942.4222));
    CHECK(normalized.at(1).pass == doctest::Approx(0.9444699991));
    CHECK(normalized.at(1).games == doctest::Approx(164150.5039));
    CHECK(normalized.at(-1).pass == doctest::Approx(0.0001628401842).epsilon(1e-6));
    CHECK(normalized.at(-1).games == doctest::Approx(59970.45852));

    const auto logistic = sprtPlan(0.05, 0.05, 0, 3, "logistic", 0.6, 0);
    REQUIRE(logistic.valid);
    CHECK(logistic.elo1 == doctest::Approx(3.0));
    CHECK(logistic.at(1).pass == doctest::Approx(0.2726068841));
    CHECK(logistic.at(1).games == doctest::Approx(43109.00216));
    CHECK(logistic.at(0).games == doctest::Approx(28435.62173));

    const auto regression = sprtPlan(0.05, 0.05, -1.75, 0.25, "normalized", 0.49, 191);
    CHECK(regression.elo0 == doctest::Approx(-0.8917689382));
    CHECK(regression.at(0).pass == doctest::Approx(0.9009949893));
    CHECK(regression.at(0).games == doctest::Approx(190032.9181));

    // BayesElo: bounds in BayesElo, larger than logistic ones for the same scores.
    const auto bayes = sprtPlan(0.05, 0.05, 0, 5, "bayesian", 0.5, 0);
    REQUIRE(bayes.valid);
    CHECK(bayes.elo1 > 0);
    CHECK(bayes.elo1 < 5);
    CHECK(bayes.at(bayes.elo1).pass == doctest::Approx(0.95));

    // A bias the draw ratio cannot hold, and bounds in the wrong order.
    CHECK_FALSE(sprtPlan(0.05, 0.05, 0, 2, "normalized", 0.9, 191).valid);
    CHECK_FALSE(sprtPlan(0.05, 0.05, 2, 0, "logistic", 0.5, 0).valid);
}

TEST_CASE("match statistics: fishtest's numbers, from the games and from the pairs") {
    fastchess::Stats s(120, 80, 600);
    s.penta_LL = 2, s.penta_LD = 50, s.penta_WL = 30, s.penta_DD = 250, s.penta_WD = 60, s.penta_WW = 8;
    const auto m = matchStatistics(s, nullptr);

    // Reference values from fishtest's formulas (template_helpers.py).
    CHECK(m.games.count == 800);
    CHECK(m.games.draw_ratio == doctest::Approx(0.75));
    CHECK(m.games.score.value == doctest::Approx(0.525));
    CHECK(m.games.score.low == doctest::Approx(0.5077630388));
    CHECK(m.games.stdev == doctest::Approx(0.2487468593));
    CHECK(m.games.nelo.value == doctest::Approx(34.9185901817));
    CHECK(m.games.nelo.low == doctest::Approx(10.8777251228));
    CHECK(m.games.nelo.high == doctest::Approx(58.9594552406));
    CHECK(m.pairs.count == 400);
    CHECK(m.pairs.draw_ratio == doctest::Approx(0.7));
    CHECK(m.pairs.score.value == doctest::Approx(0.51375));
    CHECK(m.pairs.stdev == doctest::Approx(0.2156313405));
    CHECK(m.pairs.nelo.value == doctest::Approx(22.1546612388));
    CHECK(m.pairs.nelo.low == doctest::Approx(-1.6100760439));
    CHECK(m.variance_ratio == doctest::Approx(0.7514646465));
    CHECK(m.rms_bias == doctest::Approx(88.0050419444));
    CHECK(m.bayeselo == doctest::Approx(40.1829685561));
    CHECK(m.drawelo == doctest::Approx(341.5140352196));
    CHECK(m.pairs_ratio == doctest::Approx(1.3076923077));
    CHECK(m.two_draws == doctest::Approx(0.625));
    CHECK(m.win_and_loss == doctest::Approx(0.075));
    CHECK(std::isnan(m.games.llr));

    // The LLR of both counts with the match's SPRT.
    const fastchess::SPRT sprt(0.05, 0.05, 0, 5, "normalized", true);
    const auto with_sprt = matchStatistics(s, &sprt);
    CHECK(with_sprt.games.llr == doctest::Approx(sprt.getLLR(s, false)));
    CHECK(with_sprt.pairs.llr == doctest::Approx(sprt.getLLR(s, true)));
    CHECK(statisticsText(with_sprt).find("RMS bias: 88.0 Elo") != std::string::npos);

    // Nothing played: nothing defined, nothing thrown.
    const auto empty = matchStatistics(fastchess::Stats{}, nullptr);
    CHECK(empty.games.count == 0);
    CHECK(std::isnan(empty.games.nelo.value));
    CHECK(std::isnan(empty.rms_bias));
}

TEST_CASE("decision time: when the first PV move last changed, from the lines of the search") {
    using fastchess::decisionTime;
    const std::vector<std::string_view> lines = {
        "info depth 1 time 5 score cp 10 pv e2e4",
        "info depth 2 time 20 score cp 15 pv d2d4 d7d5",
        "info depth 3 multipv 2 time 30 score cp 5 pv e2e4",    // not the main line
        "info depth 3 time 35 score cp 40 lowerbound pv c2c4",  // a bound, not a PV yet
        "info depth 3 time 50 score cp 16 pv d2d4 d7d5 c2c4",
        "info depth 4 time 90 score cp 17 pv d2d4",
    };
    CHECK(decisionTime(lines, "d2d4", 100) == 20);
    CHECK(decisionTime(lines, "e2e4", 100) == 100);  // played against its last PV: decided at the end
    CHECK_FALSE(decisionTime({"info depth 1 score cp 10 pv e2e4"}, "e2e4", 100));  // no time in the lines
    CHECK_FALSE(decisionTime(lines, "", 100));

    ReplayMove m;
    parseFastchessComment("+0.17/4 0.100s, n=12345, sd=9, tbhits=7, pv=\"d2d4 d7d5\", dt=0.020s", m);
    CHECK(m.nodes == 12345u);
    CHECK(m.seldepth == 9);
    CHECK(m.tbhits == 7u);
    CHECK(m.pv == "d2d4 d7d5");
    CHECK(m.decision_ms == 20);
    CHECK(m.time_ms == 100);
    CHECK(m.fields == (PGN_NODES | PGN_SELDEPTH | PGN_TBHITS | PGN_PV | PGN_DECISION));
}

TEST_CASE("replay charts: the fields a PGN has are told apart from zeros, and from those it was written without") {
    // A zero written is a field the tournament had on: the engine reported none.
    ReplayMove zeros;
    parseFastchessComment("+0.17/4 0.100s, n=0, sd=0, nps=0, tbhits=0, pv=\"\"", zeros);
    CHECK(zeros.fields == (PGN_NODES | PGN_SELDEPTH | PGN_NPS | PGN_TBHITS | PGN_PV));
    ReplayMove plain;
    parseFastchessComment("+0.17/4 0.100s", plain);
    CHECK(plain.fields == 0);
    ReplayMove book;
    parseFastchessComment("book", book);
    CHECK(book.fields == 0);

    // The game has the fields of any of its moves.
    const auto game = parseReplay(R"([White "A"]
[Black "B"]
[Result "*"]

1. e4 {book} e5 {-0.20/12 0.500s} 2. Nf3 {+0.30/14 0.400s, n=5000, nps=10000} *
)");
    REQUIRE(game);
    CHECK(game->fields == (PGN_NODES | PGN_NPS));
    CHECK(game->moves[1].fields == 0);

    // What each chart needs, and the setup's option that writes it.
    CHECK(chartField(GraphChart::Nodes) == PGN_NODES);
    CHECK(chartField(GraphChart::Speed) == PGN_NPS);
    CHECK(chartField(GraphChart::TbHits) == PGN_TBHITS);
    CHECK(chartField(GraphChart::Predicted) == PGN_PV);
    CHECK(chartField(GraphChart::Time) == 0);  // always written
    CHECK(chartField(GraphChart::Depth) == 0);
    CHECK(chartField(GraphChart::Eval) == 0);
    CHECK(chartExtraField(GraphChart::Time) == PGN_DECISION);
    CHECK(chartExtraField(GraphChart::Depth) == PGN_SELDEPTH);
    CHECK(chartExtraField(GraphChart::Nodes) == 0);
    CHECK(std::string(pgnFieldOption(PGN_NPS)) == "nps");
    CHECK(std::string(pgnFieldOption(PGN_PV)) == "pv");
    // A field missing with its option on (the decision time, which the engines' lines may not tell) does not
    // blame the option.
    fastchess::config::Pgn pgn;
    pgn.track_decision = true;
    CHECK(pgnFieldOn(pgn, PGN_DECISION));
    CHECK_FALSE(pgnFieldOn(pgn, PGN_SELDEPTH));
    CHECK(missingPgnFieldTip(PGN_DECISION, true).find("was on") != std::string::npos);
    CHECK(missingPgnFieldTip(PGN_SELDEPTH, false) ==
          "Written when \"seldepth\" is on in the PGN options of the setup.");
    CHECK(missingPgnFieldTip(PGN_DECISION, std::nullopt).find("the engines give") != std::string::npos);
    const auto nodes = buildGameGraph(*game, false, GraphChart::Nodes, {}, {});
    CHECK_FALSE(nodes.players[0].x.empty());
    CHECK_FALSE(nodes.available[static_cast<std::size_t>(GraphChart::Predicted)]);
}

TEST_CASE("move charts: each side's values at its plies, and how far the PVs agree") {
    CHECK(pvAgreement("e2e4 e7e5 g1f3 b8c6", "e7e5 g1f3 g8f6") == 2);
    CHECK(pvAgreement("e2e4 e7e5", "c7c5") == 0);
    CHECK(pvAgreement("", "e7e5") == 0);

    std::vector<LiveMove> moves(4);
    moves[0].book = true;
    for (std::size_t i = 1; i < moves.size(); ++i) {
        moves[i].mover   = i % 2 ? chess::Color::BLACK : chess::Color::WHITE;
        moves[i].time_ms = static_cast<int64_t>(i) * 1000;
        moves[i].depth   = static_cast<int64_t>(10 + i);
    }
    moves[1].decision_ms = 250;
    moves[1].pv          = "e7e5 g1f3 b8c6";
    moves[2].pv          = "g1f3 b8c6 f1b5";
    moves[3].pv          = "b8c6 a2a3";

    // A live game, as the graph reads it.
    SlotState st;
    st.white        = "W";
    st.black        = "B";
    st.moves        = moves;
    const auto game = replayOfSlot(st);
    REQUIRE(game.moves.size() == 4);

    const auto time = buildGameGraph(game, false, GraphChart::Time, {}, {});
    REQUIRE(time.players[1].x.size() == 2);  // Black's moves: plies 2 and 4
    CHECK(time.players[1].x[0] == 2);
    CHECK(time.players[1].y[0] == doctest::Approx(1.0));
    CHECK(time.players[1].extra[0] == doctest::Approx(0.25));
    CHECK(std::isnan(time.players[1].extra[1]));
    CHECK(time.players[0].x.size() == 1);

    const auto agreement = buildGameGraph(game, false, GraphChart::Predicted, {}, {});
    REQUIRE(agreement.players[0].x.size() == 1);
    CHECK(agreement.players[0].y[0] == 2);  // White's g1f3 b8c6 after Black's e7e5 g1f3 b8c6
    CHECK(agreement.players[1].y[0] == 1);
    CHECK_FALSE(agreement.available[static_cast<std::size_t>(GraphChart::TbHits)]);
}

TEST_CASE("live: an edit while a resumed tournament's games are read leaves the lists as a fresh open shows them") {
    const auto dir = tempDir("records-loading");
    tour::TournamentSpec spec;
    spec.name      = "records";
    spec.format    = tour::Format::Match;
    spec.max_games = 1600;
    for (int i = 0; i < 2; ++i) {
        tour::Participant p;
        p.id          = i;
        p.engine.name = i == 0 ? "A" : "B";
        spec.participants.push_back(p);
    }
    const auto game = sampleGame(false);
    {
        auto state = tour::TournamentState::create(dir / "t", spec);
        for (int i = 0; i < 1500; ++i) state->complete(*state->claimNext(), game);
    }

    // Opened again: its games are read on the observer's thread while games are voided, one of them played again.
    auto state = tour::TournamentState::open(dir / "t");
    GuiObserver obs(1, *state);
    tour::Edit edit;
    edit.kind  = tour::Edit::Kind::VoidGames;
    edit.games = {{0, 0}, {300, 1}, {700, 0}};
    state->applyEdit(edit);
    auto games = obs.records(state->results());

    const auto replay = state->claimNext();
    REQUIRE(replay);
    CHECK(replay->number() == 0);
    const auto recorded = state->complete(*replay, game);
    obs.onRecorded(recorded.result, game, recorded.pair);

    std::vector<fastchess::Stats> stats;
    for (int i = 0; i < 1000 && obs.loading(); ++i) std::this_thread::sleep_for(std::chrono::milliseconds(10));
    REQUIRE_FALSE(obs.loading());
    obs.drain(games, stats);

    std::vector<std::pair<uint64_t, uint64_t>> shown, expected;  // (game id, PGN offset)
    for (const auto& g : games) shown.emplace_back(g.game_id, g.fastchess_span.offset);
    for (const auto& r : state->results()) {
        if (!r.voided) expected.emplace_back(r.number() + 1, r.pgn.offset);
    }
    CHECK(expected.size() == 1500 - 3 + 1);
    CHECK(shown == expected);
}

TEST_CASE("live: a move the slot's board already has, or cannot play, is left out and the slots asked again") {
    const auto dir = tempDir("resync");
    tour::TournamentSpec spec;
    spec.name      = "resync";
    spec.format    = tour::Format::Match;
    spec.max_games = 10;
    for (int i = 0; i < 2; ++i) {
        tour::Participant p;
        p.id          = i;
        p.engine.name = i == 0 ? "A" : "B";
        spec.participants.push_back(p);
    }
    auto state = tour::TournamentState::create(dir / "t", spec);
    GuiObserver obs(1, *state);
    fastchess::observer::GameStart start;
    start.slot      = 0;
    start.white     = "A";
    start.black     = "B";
    start.start_fen = chess::constants::STARTPOS;
    obs.onGameStart(start);
    const auto move = [&](chess::Color mover, const char* uci) {
        fastchess::MoveData data;
        data.move = uci;
        obs.onMove(0, mover, data, uci, 0, 0);
    };
    move(chess::Color::WHITE, "e2e4");
    CHECK_FALSE(obs.takeResync());
    // From another process, a snapshot of the slot taken between the move and its event: the move comes twice, and
    // the board has it already.
    move(chess::Color::WHITE, "e2e4");
    CHECK_FALSE(obs.takeResync());
    move(chess::Color::BLACK, "e7e5");
    move(chess::Color::WHITE, "a1a8");  // not a move here
    CHECK(obs.takeResync());
    CHECK_FALSE(obs.takeResync());  // once
    SlotState slot;
    REQUIRE(obs.copySlot(0, slot));
    REQUIRE(slot.moves.size() == 2);
    CHECK(slot.moves[0].san == "e2e4");
    CHECK(slot.moves[1].san == "e7e5");
    std::error_code ec;
    fs::remove_all(dir, ec);
}

TEST_CASE("live: a game recorded while the lists start over is counted once in the search totals") {
    const auto dir = tempDir("totals-once");
    tour::TournamentSpec spec;
    spec.name      = "totals";
    spec.format    = tour::Format::Match;
    spec.max_games = 100;
    for (int i = 0; i < 2; ++i) {
        tour::Participant p;
        p.id          = i;
        p.engine.name = i == 0 ? "A" : "B";
        spec.participants.push_back(p);
    }
    const auto game = sampleGame(false);  // 7 moves
    {
        auto state = tour::TournamentState::create(dir / "t", spec);
        for (int i = 0; i < 10; ++i) state->complete(*state->claimNext(), game);
    }

    auto state = tour::TournamentState::open(dir / "t");
    GuiObserver obs(1, *state);
    const auto loaded = [&] {
        for (int i = 0; i < 1000 && obs.loading(); ++i) std::this_thread::sleep_for(std::chrono::milliseconds(10));
        return !obs.loading();
    };
    const auto moves = [&] {
        const auto totals = obs.totals();
        return totals[0].moves + totals[1].moves;
    };
    REQUIRE(loaded());
    CHECK(moves() == 7 * 10);

    // A game is recorded, and the lists start over (an edit) before the observer is told: the reader counts it
    // from its PGN, then the observer is told about it.
    const auto recorded = state->complete(*state->claimNext(), game);
    auto games          = obs.records(state->results());
    REQUIRE(loaded());
    obs.onRecorded(recorded.result, game, recorded.pair);
    CHECK(moves() == 7 * 11);

    // The other way round: told first, then the lists start over.
    const auto next = state->complete(*state->claimNext(), game);
    obs.onRecorded(next.result, game, next.pair);
    games = obs.records(state->results());
    REQUIRE(loaded());
    CHECK(moves() == 7 * 12);
}

TEST_CASE("live: the nodes of each move count in the search totals, from a game recorded and from its PGN") {
    const auto dir = tempDir("totals-nodes");
    tour::TournamentSpec spec;
    spec.name                       = "nodes";
    spec.format                     = tour::Format::Match;
    spec.max_games                  = 10;
    spec.conditions.pgn.track_nodes = true;
    for (int i = 0; i < 2; ++i) {
        tour::Participant p;
        p.id          = i;
        p.engine.name = i == 0 ? "A" : "B";
        spec.participants.push_back(p);
    }
    auto game = sampleGame(false);  // 7 moves: A has White, 4 of them
    for (std::size_t i = 0; i < game.moves.size(); ++i) game.moves[i].nodes = 1000 * (i + 1);
    game.moves[6].nodes = 0;  // a move that did not tell
    const auto check    = [](const std::vector<std::pair<std::string, EngineTotals>>& totals) {
        REQUIRE(totals.size() == 2);
        CHECK(totals[0].first == "A");
        CHECK(totals[0].second.nodes_samples == 3);
        CHECK(totals[0].second.nodes_sum == 1000 + 3000 + 5000);
        CHECK(totals[1].first == "B");
        CHECK(totals[1].second.nodes_samples == 3);
        CHECK(totals[1].second.nodes_sum == 2000 + 4000 + 6000);
    };
    {
        auto state = tour::TournamentState::create(dir / "t", spec);
        GuiObserver obs(1, *state);
        const auto recorded = state->complete(*state->claimNext(), game);
        obs.onRecorded(recorded.result, game, recorded.pair);
        check(obs.namedTotals());
    }

    auto state = tour::TournamentState::open(dir / "t");
    GuiObserver obs(1, *state);
    for (int i = 0; i < 1000 && obs.loading(); ++i) std::this_thread::sleep_for(std::chrono::milliseconds(10));
    REQUIRE_FALSE(obs.loading());
    check(obs.namedTotals());
}

TEST_CASE("processor use: a game voided while the games are read has its figures when the edit is undone") {
    const auto dir = tempDir("processor-undo");
    tour::TournamentSpec spec;
    spec.name      = "cpu undo";
    spec.format    = tour::Format::Match;
    spec.max_games = 1600;
    for (int i = 0; i < 2; ++i) {
        tour::Participant p;
        p.id          = i;
        p.engine.name = i == 0 ? "A" : "B";
        spec.participants.push_back(p);
    }
    const auto game = sampleGame(false);
    {
        auto state = tour::TournamentState::create(dir / "t", spec);
        for (int i = 0; i < 1500; ++i) state->complete(*state->claimNext(), game);
        // Each game's engines used 1 ms of processor each, while thinking.
        std::ofstream out(dir / "t" / "processor.tsv", std::ios::binary);
        for (const auto& r : state->results()) {
            GameCpuLine line;
            line.offset          = r.pgn.offset;
            line.finished_at     = r.finished_at;
            line.cpu.own_cpu_ms  = {1, 1};
            line.cpu.own_wall_ms = {2, 2};
            out << gameCpuLine(line);
        }
    }

    // Opened again: the last game is voided while the games are read (before they are all read), then the edit
    // undone once they are.
    auto state = tour::TournamentState::open(dir / "t");
    GuiObserver obs(1, *state);
    const auto loaded = [&] {
        for (int i = 0; i < 1000 && obs.loading(); ++i) std::this_thread::sleep_for(std::chrono::milliseconds(10));
        return !obs.loading();
    };
    tour::Edit edit;
    edit.kind   = tour::Edit::Kind::VoidGames;
    edit.games  = {{749, 1}};
    edit.replay = false;
    state->applyEdit(edit);
    auto games = obs.records(state->results());
    REQUIRE(loaded());

    REQUIRE(state->canUndo());
    state->undoEdit();
    games = obs.records(state->results());
    REQUIRE(loaded());
    // The last game comes back through drain() when the loader had not read it before the edit, through records()
    // when it had (a fast machine reads 1500 games before the edit is made): every game once either way.
    std::vector<GameRecord> loaded_since;
    std::vector<fastchess::Stats> stats;
    obs.drain(loaded_since, stats);
    CHECK(games.size() + loaded_since.size() == 1500);

    const auto totals = obs.totals();
    REQUIRE(totals.size() == 2);
    CHECK(totals[0].own_cpu_ms + totals[1].own_cpu_ms == 2 * 1500);
    CHECK(totals[0].own_wall_ms + totals[1].own_wall_ms == 4 * 1500);
    std::error_code ec;
    fs::remove_all(dir, ec);
}

TEST_CASE("processor use: kept with each game, so that a resumed tournament starts from it") {
    // A line of processor.tsv, and lines that are not one (cut short by a crash).
    GameCpuLine line;
    line.offset           = 1234;
    line.finished_at      = 1700000000123;
    line.cpu.own_cpu_ms   = {1, 5};
    line.cpu.own_wall_ms  = {2, 6};
    line.cpu.wait_cpu_ms  = {3, 7};
    line.cpu.wait_wall_ms = {4, 8};
    const auto text       = gameCpuLine(line);
    REQUIRE(text.back() == '\n');
    const auto back = parseGameCpuLine(std::string_view(text).substr(0, text.size() - 1));
    REQUIRE(back);
    CHECK(back->offset == 1234);
    CHECK(back->finished_at == 1700000000123);
    CHECK(back->cpu.own_cpu_ms == std::array<uint64_t, 2>{1, 5});
    CHECK(back->cpu.own_wall_ms == std::array<uint64_t, 2>{2, 6});
    CHECK(back->cpu.wait_cpu_ms == std::array<uint64_t, 2>{3, 7});
    CHECK(back->cpu.wait_wall_ms == std::array<uint64_t, 2>{4, 8});
    CHECK(parseGameCpuLine(std::string_view(text).substr(0, text.size() - 2)) == std::nullopt);
    CHECK(parseGameCpuLine("") == std::nullopt);
    CHECK(parseGameCpuLine("1\t2\t3") == std::nullopt);
    CHECK(parseGameCpuLine("1\t2\t3\t4\t5\t6\t7\t8\t9\t10\t11") == std::nullopt);
    CHECK(parseGameCpuLine("1\t2\t3\t4\t5\t6\t7\t8\t9\t-10") == std::nullopt);
    CHECK(parseGameCpuLine("1\t2\t3\t4\t5\t6\t7\t8\t9\t10\r"));

    // Games played by our own process as both engines, as the window plays them, then the tournament opened again.
#ifdef _WIN32
    const auto self = static_cast<int64_t>(GetCurrentProcessId());
#else
    const auto self = static_cast<int64_t>(getpid());
#endif
    const auto dir = tempDir("processor-use");
    tour::TournamentSpec spec;
    spec.name      = "cpu";
    spec.format    = tour::Format::Match;
    spec.max_games = 10;
    for (int i = 0; i < 2; ++i) {
        tour::Participant p;
        p.id          = i;
        p.engine.name = i == 0 ? "A" : "B";
        spec.participants.push_back(p);
    }
    const auto game = sampleGame(false);
    const auto burn = [] {
        volatile uint64_t x = 0;
        const auto end      = std::chrono::steady_clock::now() + std::chrono::milliseconds(20);
        while (std::chrono::steady_clock::now() < end) x = x + 1;
    };
    const auto cpuOf = [](const std::vector<EngineTotals>& totals) {
        std::vector<std::array<uint64_t, 4>> out;
        for (const auto& t : totals) out.push_back({t.own_cpu_ms, t.own_wall_ms, t.wait_cpu_ms, t.wait_wall_ms});
        return out;
    };

    std::vector<std::array<uint64_t, 4>> played;
    {
        auto state = tour::TournamentState::create(dir / "t", spec);
        GuiObserver obs(1, *state);
        for (int g = 0; g < 3; ++g) {
            const auto task = state->claimNext();
            REQUIRE(task);
            const int white = task->game == 0 ? task->encounter.first : task->encounter.second;
            fastchess::observer::GameStart info;
            info.slot      = 0;
            info.white     = white == 0 ? "A" : "B";
            info.black     = white == 0 ? "B" : "A";
            info.start_fen = chess::constants::STARTPOS;
            obs.onGameStart(info);
            obs.onEngineProcesses(0, self, self);
            for (std::size_t i = 0; i < game.moves.size(); ++i) {
                const auto mover = i % 2 == 0 ? chess::Color::WHITE : chess::Color::BLACK;
                obs.onThinking(0, mover, 60000);
                burn();
                obs.onMove(0, mover, game.moves[i], "?", 60000, 60000);
            }
            obs.onGameEnd(0, 0, 0, game, true);
            const auto recorded = state->complete(*task, game);
            obs.onRecorded(recorded.result, game, recorded.pair);
        }
        played = cpuOf(obs.totals());
    }
    REQUIRE(played.size() == 2);
    CHECK(played[0][0] > 0);
    CHECK(played[0][1] >= 11 * 20);  // A thought for 4 + 3 + 4 moves (colours alternate) of 20 ms or more
    CHECK(played[1][3] >= 11 * 20);  // and B waited as long

    // Opened again: the processor use of the games played before is there, read with the games.
    {
        auto state = tour::TournamentState::open(dir / "t");
        GuiObserver obs(1, *state);
        for (int i = 0; i < 1000 && obs.loading(); ++i) std::this_thread::sleep_for(std::chrono::milliseconds(10));
        REQUIRE_FALSE(obs.loading());
        CHECK(cpuOf(obs.totals()) == played);
    }

    // A line cut short by a crash is ignored, and the next game's line does not get glued to it.
    std::string tail;
    {
        std::ofstream(dir / "t" / "processor.tsv", std::ios::binary | std::ios::app) << "12\t34";
        auto state = tour::TournamentState::open(dir / "t");
        GuiObserver obs(1, *state);
        for (int i = 0; i < 1000 && obs.loading(); ++i) std::this_thread::sleep_for(std::chrono::milliseconds(10));
        CHECK(cpuOf(obs.totals()) == played);

        const auto task = state->claimNext();
        REQUIRE(task);
        fastchess::observer::GameStart info;
        info.slot      = 0;
        info.white     = "A";
        info.black     = "B";
        info.start_fen = chess::constants::STARTPOS;
        obs.onGameStart(info);
        obs.onEngineProcesses(0, self, self);
        obs.onThinking(0, chess::Color::WHITE, 60000);
        burn();
        obs.onMove(0, chess::Color::WHITE, game.moves[0], "?", 60000, 60000);
        obs.onGameEnd(0, 0, 0, game, true);
        const auto recorded = state->complete(*task, game);
        obs.onRecorded(recorded.result, game, recorded.pair);
    }
    std::ifstream in(dir / "t" / "processor.tsv", std::ios::binary);
    std::vector<std::string> lines;
    for (std::string l; std::getline(in, l);) lines.push_back(l);
    REQUIRE(lines.size() == 5);
    CHECK(lines[3] == "12\t34");
    CHECK(parseGameCpuLine(lines[4]));
    std::error_code ec;
    fs::remove_all(dir, ec);
}

TEST_CASE("processor use: the games a window was told nothing of are read when its lists start over, with theirs") {
    // A tournament played in a process of its own, which keeps the processor use of each game in processor.tsv (here
    // an observer measuring our own process as both engines), and the window's observer, opened on a copy after the
    // first game: the next ones reach the copy as journal lines only, and the lists start over from it (#201).
#ifdef _WIN32
    const auto self = static_cast<int64_t>(GetCurrentProcessId());
#else
    const auto self = static_cast<int64_t>(getpid());
#endif
    const auto dir = tempDir("processor-use-away");
    tour::TournamentSpec spec;
    spec.name      = "cpu";
    spec.format    = tour::Format::Match;
    spec.max_games = 10;
    for (int i = 0; i < 2; ++i) {
        tour::Participant p;
        p.id          = i;
        p.engine.name = i == 0 ? "A" : "B";
        spec.participants.push_back(p);
    }
    const auto game  = sampleGame(false);
    const auto state = tour::TournamentState::create(dir / "t", spec);
    GuiObserver process(1, *state);
    const auto play = [&] {
        const auto task = state->claimNext();
        REQUIRE(task);
        const int white = task->game == 0 ? task->encounter.first : task->encounter.second;
        fastchess::observer::GameStart info;
        info.slot      = 0;
        info.white     = white == 0 ? "A" : "B";
        info.black     = white == 0 ? "B" : "A";
        info.start_fen = chess::constants::STARTPOS;
        process.onGameStart(info);
        process.onEngineProcesses(0, self, self);
        for (std::size_t i = 0; i < game.moves.size(); ++i) {
            const auto mover = i % 2 == 0 ? chess::Color::WHITE : chess::Color::BLACK;
            process.onThinking(0, mover, 60000);
            volatile uint64_t x = 0;
            const auto end      = std::chrono::steady_clock::now() + std::chrono::milliseconds(10);
            while (std::chrono::steady_clock::now() < end) x = x + 1;
            process.onMove(0, mover, game.moves[i], "?", 60000, 60000);
        }
        process.onGameEnd(0, 0, 0, game, true);
        const auto recorded = state->complete(*task, game);
        process.onRecorded(recorded.result, game, recorded.pair);
    };
    const auto loaded = [](GuiObserver& obs) {
        for (int i = 0; i < 1000 && obs.loading(); ++i) std::this_thread::sleep_for(std::chrono::milliseconds(10));
        return !obs.loading();
    };
    const auto cpuOf = [](const std::vector<EngineTotals>& totals) {
        std::vector<std::array<uint64_t, 4>> out;
        for (const auto& t : totals) out.push_back({t.own_cpu_ms, t.own_wall_ms, t.wait_cpu_ms, t.wait_wall_ms});
        return out;
    };

    play();
    std::vector<GameRecord> games;
    std::vector<fastchess::Stats> stats;
    {
        const auto copy = tour::TournamentState::open(dir / "t", true);
        GuiObserver window(1, *copy, false);
        REQUIRE(loaded(window));
        window.drain(games, stats);
        CHECK(games.size() == 1);
        CHECK(cpuOf(window.totals()) == cpuOf(process.totals()));

        play();
        play();
        const auto caught_up = tour::TournamentState::open(dir / "t", true);

        // Its lists start over from its copy, caught up: the two games are read with the processor use the files keep.
        games = window.records(caught_up->results());
        REQUIRE(loaded(window));
        window.drain(games, stats);
        CHECK(games.size() == 3);
        const auto played = cpuOf(process.totals());
        REQUIRE(played.size() == 2);
        CHECK(played[0][1] >= 11 * 10);  // A thought for 4 + 3 + 4 moves of 10 ms or more
        CHECK(cpuOf(window.totals()) == played);
    }
    std::error_code ec;
    fs::remove_all(dir, ec);
}

TEST_CASE("processor use: a process tree takes each process once, a parent id reused into a cycle included") {
    // 10 started 11 and 12, 12 started 13; 14 names 13 as its parent, and 13 names 14: a process id reused.
    const std::vector<std::pair<int64_t, int64_t>> parents{{11, 10}, {12, 10}, {13, 12}, {14, 13}, {13, 14}, {0, 0},
                                                           {20, 1}};
    CHECK(descendants(10, parents) == std::vector<int64_t>{10, 11, 12, 13, 14});
    CHECK(descendants(20, parents) == std::vector<int64_t>{20});
    CHECK(descendants(0, parents).empty());
    // A process that starts processes without end: bounded.
    std::vector<std::pair<int64_t, int64_t>> chain;
    for (int64_t p = 1; p < 10000; ++p) chain.emplace_back(p + 1, p);
    CHECK(descendants(1, chain).size() == MAX_PROCESS_TREE);
}

TEST_CASE("live: the game's opening named by its deepest known position, and where its book ended") {
    SlotState st;
    st.start_fen = "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1";
    chess::Board board(st.start_fen);
    const auto play = [&](const char* uci, bool book) {
        LiveMove m;
        m.move  = chess::uci::uciToMove(board, uci);
        m.san   = chess::uci::moveToSan(board, m.move);
        m.mover = board.sideToMove();
        m.book  = book;
        board.makeMove<true>(m.move);
        st.moves.push_back(m);
    };
    CHECK(liveOpening(st, false).last_book == -1);
    // The book to 4...Nf6, the engines then: 5.Nc3 a6 is the Najdorf, named after the book.
    for (const char* uci : {"e2e4", "c7c5", "g1f3", "d7d6", "d2d4", "c5d4", "f3d4", "g8f6"}) play(uci, true);
    play("b1c3", false);
    play("a7a6", false);
    auto opening = liveOpening(st, false);
    REQUIRE(opening.name);
    CHECK(opening.name->eco == "B90");
    CHECK(opening.name->name == "Sicilian Defense: Najdorf Variation");
    CHECK(opening.last_book == 7);
    CHECK(numberedSan(st, 7) == "4…Nf6");
    CHECK(numberedSan(st, 8) == "5.Nc3");
    CHECK(numberedSan(st, 99).empty());
    // A deeper line named, 6.Be3; then a move no table names keeps it.
    play("c1e3", false);
    CHECK(liveOpening(st, false).name->name == "Sicilian Defense: Najdorf Variation, English Attack");
    play("h7h6", false);
    play("e1d2", false);
    CHECK(liveOpening(st, false).name->name == "Sicilian Defense: Najdorf Variation, English Attack");
    CHECK(slotBoard(st, 10).getFen() == "rnbqkb1r/1p2pppp/p2p1n2/8/3NP3/2N5/PPP2PPP/R1BQKB1R w KQkq - 0 6");
    // Chess960: no name, the book's end still told.
    CHECK_FALSE(liveOpening(st, true).name);
    CHECK(liveOpening(st, true).last_book == 7);

    // From a position after Black's move: its numbers.
    SlotState black;
    black.start_fen = "rnbqkbnr/pppppppp/8/8/4P3/8/PPPP1PPP/RNBQKBNR b KQkq - 0 1";
    chess::Board b(black.start_fen);
    LiveMove m;
    m.move  = chess::uci::uciToMove(b, "c7c5");
    m.san   = "c5";
    m.mover = chess::Color::BLACK;
    black.moves.push_back(m);
    CHECK(numberedSan(black, 0) == "1…c5");
    CHECK(liveOpening(black, false).name->eco == "B20");
}

TEST_CASE("live view: a card for each slot that played, which keeps its last game (#196)") {
    // The last four games of a tournament on 32 threads, in slots 3, 9, 17 and 30; slots 5 and 6 ended theirs and have
    // no game left to play, the others never played (fewer games than threads).
    std::vector<SlotSeen> slots(32);
    for (const int i : {3, 9, 17, 30}) slots[static_cast<std::size_t>(i)] = {true, true};
    slots[5] = {false, true};
    slots[6] = {false, true};
    CHECK(shownSlots(slots, 0) == std::vector<int>{3, 5, 6, 9, 17, 30});
    // The last games end: their cards stay, each with its final position, in their places.
    for (const int i : {3, 9, 17}) slots[static_cast<std::size_t>(i)] = {false, true};
    CHECK(shownSlots(slots, 30) == std::vector<int>{3, 5, 6, 9, 17, 30});
    slots[30] = {false, true};
    CHECK(shownSlots(slots, 0) == std::vector<int>{3, 5, 6, 9, 17, 30});
    // No game yet: the slot followed alone.
    CHECK(shownSlots(std::vector<SlotSeen>(32), 4) == std::vector<int>{4});
}
