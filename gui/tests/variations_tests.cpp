// A PGN book's variations in the setup (#154): the PGN book of its lines in the tournament folder, and the notice of
// the variations it would not play.

#include <doctest/doctest.hpp>

#include <filesystem>
#include <fstream>
#include <string>

#include <chess.hpp>

#include <game/book/pgn_reader.hpp>
#include <tour/standings.hpp>

#include "guide.hpp"
#include "profiles.hpp"
#include "run.hpp"
#include "setup_checks.hpp"

using namespace fcg;
namespace fs = std::filesystem;

namespace {

// A folder of the test case's own under the temporary folder, emptied first and removed at the end.
struct ScratchDir {
    explicit ScratchDir(const std::string& name) : path(fs::temp_directory_path() / ("fcg-" + name)) {
        std::error_code ec;
        fs::remove_all(path, ec);
        fs::create_directories(path, ec);
    }
    ~ScratchDir() {
        std::error_code ec;
        fs::remove_all(path, ec);
    }
    ScratchDir(const ScratchDir&)            = delete;
    ScratchDir& operator=(const ScratchDir&) = delete;
    fs::path operator/(const std::string& name) const { return path / name; }
    fs::path path;
};

// The candidate moves of a position as the variations of one game, and a game without any.
const char* const CANDIDATES =
    "[Event \"?\"]\n\n1. e4 e5 2. Nf3 Nc6 3. Bb5 a6 (3... Nf6) (3... d6) (3... f5) (3... Bc5) *\n\n"
    "[Event \"?\"]\n\n1. d4 d5 *\n";

}  // namespace

TEST_CASE("variations: a PGN book's variations become the PGN book of its lines in the tournament folder") {
    const ScratchDir dir("variations");
    const auto binary = dir / "engine.exe";
    std::ofstream(binary) << "x";
    const auto book = dir / "candidates.pgn";
    std::ofstream(book, std::ios::binary) << CANDIDATES;

    std::vector<EngineEntry> engines(2);
    engines[0].name = "new";
    engines[0].cmd  = binary.string();
    engines[1].name = "old";
    engines[1].cmd  = binary.string();

    MatchSetup setup;
    setup.engine_a         = "new";
    setup.engine_b         = "old";
    setup.mode             = MatchMode::Fixed;
    setup.fixed_games      = 12;
    setup.limit            = LimitKind::Nodes;
    setup.nodes            = 5000;
    setup.concurrency_auto = false;
    setup.concurrency      = 1;
    setup.book             = book.string();
    setup.book_random      = false;
    const auto topology    = topologyFromCores({{0, 0}, {0, 1}});

    // Without them: the book itself, its main lines.
    auto run = buildRun(setup, engines, topology, dir / "main");
    CHECK(fs::path(run.tournament.opening.file) == book);
    CHECK(run.spec.variations_book.empty());

    // With them: the lines in the order of the book, each candidate after the main line's move.
    setup.book_variations = true;
    run                   = buildRun(setup, engines, topology, dir / "lines");
    CHECK(run.tournament.opening.format == fastchess::FormatType::PGN);
    CHECK(fs::path(run.tournament.opening.file) == dir / "lines" / "candidates-lines.pgn");
    CHECK(run.tournament.opening.plies == -1);
    CHECK(run.tournament.opening.order == fastchess::OrderType::SEQUENTIAL);
    CHECK(run.spec.variations_book == book.string());
    CHECK(run.spec.variations_plies == -1);
    CHECK(tour::bookText(run.spec) == "candidates.pgn (variations)");
    {
        const fastchess::book::PgnReader reader(run.tournament.opening.file);
        REQUIRE(reader.get().size() == 6);
        const char* last[] = {"a7a6", "g8f6", "d7d6", "f7f5", "f8c5"};
        for (int i = 0; i < 5; ++i) {
            REQUIRE(reader.get()[i].moves.size() == 6);
            CHECK(chess::uci::moveToUci(reader.get()[i].moves.back()) == last[i]);
        }
        CHECK(reader.get()[5].moves.size() == 2);
    }

    // Cut at 5 plies: the five candidates are one line, given once.
    setup.book_plies = 5;
    run              = buildRun(setup, engines, topology, dir / "cut");
    CHECK(run.spec.variations_plies == 5);
    CHECK(run.tournament.opening.plies == -1);
    CHECK(tour::bookText(run.spec) == "candidates.pgn (5 plies, variations)");
    CHECK(fastchess::book::PgnReader(run.tournament.opening.file).get().size() == 2);

    // An EPD book has no variations: played as it is.
    setup.book_plies = -1;
    const auto epd   = dir / "positions.epd";
    std::ofstream(epd) << "rnbqkbnr/pppppppp/8/8/4P3/8/PPPP1PPP/RNBQKBNR b KQkq -\n";
    setup.book = epd.string();
    run        = buildRun(setup, engines, topology, dir / "epd");
    CHECK(fs::path(run.tournament.opening.file) == epd);
    CHECK(run.spec.variations_book.empty());
}

TEST_CASE("variations: the participants' own PGN books count their variations with the same option") {
    const ScratchDir dir("variations-own");
    const auto binary = dir / "engine.exe";
    std::ofstream(binary) << "x";
    const auto own = dir / "own.pgn";
    std::ofstream(own, std::ios::binary) << CANDIDATES;

    std::vector<EngineEntry> engines(2);
    engines[0].name = "new";
    engines[0].cmd  = binary.string();
    engines[1].name = "old";
    engines[1].cmd  = binary.string();

    MatchSetup setup;
    setup.engine_a         = "new";
    setup.engine_b         = "old";
    setup.mode             = MatchMode::Fixed;
    setup.fixed_games      = 2;
    setup.limit            = LimitKind::Nodes;
    setup.nodes            = 5000;
    setup.concurrency_auto = false;
    setup.concurrency      = 1;
    setup.book_a.path      = own.string();
    const auto topology    = topologyFromCores({{0, 0}, {0, 1}});

    // Without the option: the main lines, as before.
    auto needs = pgnBookNeeds(setup);
    REQUIRE(needs.size() == 1);
    CHECK_FALSE(needs[0].variations);
    auto run = buildRun(setup, engines, topology, dir / "main");
    CHECK_FALSE(run.spec.own_book_variations);
    CHECK_FALSE(nlohmann::json(run.spec).contains("own_book_variations"));

    // With it, though the tournament has no book of its own: the spec says so, and reads back the same.
    setup.book_variations = true;
    needs                 = pgnBookNeeds(setup);
    REQUIRE(needs.size() == 1);
    CHECK(needs[0].variations);
    run = buildRun(setup, engines, topology, dir / "lines");
    CHECK(run.spec.own_book_variations);
    CHECK(run.spec.variations_book.empty());
    const auto back = nlohmann::json(run.spec).get<tour::TournamentSpec>();
    CHECK(back.own_book_variations);
    const auto again = pgnBookNeeds(back);
    REQUIRE(again.size() == 1);
    CHECK(again[0].variations);
    CHECK(sectionSummary(setup, SetupSection::Openings, {}).find("own books with their variations") !=
          std::string::npos);
}

TEST_CASE("variations: the notice of a PGN book's variations not played, with Play its variations") {
    MatchSetup setup;
    setup.book = "/books/candidates.pgn";
    const tour::VariationCount count{4, 1};

    auto notice = variationsNotice(setup, count);
    REQUIRE(notice.has_value());
    CHECK(notice->level == Notice::Level::Warning);
    CHECK(notice->text ==
          "4 variations of the book are not played (in 1 of its games): only the main line of each game is.");
    REQUIRE(notice->fixes.size() == 1);
    CHECK(notice->fixes[0].kind == Fix::Kind::PlayVariations);
    CHECK(std::string(noticeTopic(*notice)) == std::string(guide::topics::Openings));

    notice = variationsNotice(setup, {1, 1});
    REQUIRE(notice.has_value());
    CHECK(notice->text ==
          "1 variation of the book is not played (in 1 of its games): only the main line of each game is.");

    CHECK_FALSE(variationsNotice(setup, {}).has_value());  // none
    setup.book_variations = true;
    CHECK_FALSE(variationsNotice(setup, count).has_value());  // played
    setup.book_variations = false;
    setup.book            = "/books/positions.epd";
    CHECK_FALSE(variationsNotice(setup, count).has_value());  // not a PGN book
}
