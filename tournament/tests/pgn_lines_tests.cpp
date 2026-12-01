// A PGN book's variations as lines of their own, and openings written as a PGN book (#154, #153).

#include <doctest/doctest.hpp>

#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include <chess.hpp>

#include <game/book/pgn_reader.hpp>
#include <tour/pgn_lines.hpp>

using namespace fcg::tour;
namespace fs = std::filesystem;

namespace {

fs::path write(const std::string& name, const std::string& text) {
    const auto path = fs::temp_directory_path() / name;
    std::ofstream(path, std::ios::binary | std::ios::trunc) << text;
    return path;
}

std::string read(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    std::ostringstream out;
    out << in.rdbuf();
    return out.str();
}

// An opening's moves in UCI, separated by spaces.
std::string uci(const fastchess::book::Opening& opening) {
    std::string out;
    for (const auto& move : opening.moves) out += (out.empty() ? "" : " ") + chess::uci::moveToUci(move);
    return out;
}

std::vector<std::string> lines(const std::vector<fastchess::book::Opening>& openings) {
    std::vector<std::string> out;
    for (const auto& opening : openings) out.push_back(uci(opening));
    return out;
}

const std::string TAGS =
    "[Event \"?\"]\n[Site \"?\"]\n[Date \"????.??.??\"]\n[Round \"?\"]\n[White \"?\"]\n"
    "[Black \"?\"]\n[Result \"*\"]\n";

}  // namespace

TEST_CASE("pgn lines: each variation a line of its own, after the main line, nested ones too") {
    const auto book = write("fcg-lines.pgn", TAGS + "\n1. e4 e5 (1... c5 2. Nf3 (2. Nc3) d6) (1... e6) 2. Nf3 *\n\n" +
                                                 TAGS + "\n1. d4 d5 *\n");

    // As fastchess reads a PGN book: the main lines.
    const fastchess::book::PgnReader main(book.string());
    CHECK(lines(main.get()) == std::vector<std::string>{"e2e4 e7e5 g1f3", "d2d4 d7d5"});

    const auto all = readPgnLines(book, -1);
    CHECK(lines(all.openings) == std::vector<std::string>{"e2e4 e7e5 g1f3", "e2e4 c7c5 g1f3 d7d6", "e2e4 c7c5 b1c3",
                                                          "e2e4 e7e6", "d2d4 d7d5"});
    CHECK(all.games == 2);
    CHECK(all.skipped == 0);
    for (const auto& opening : all.openings) CHECK(opening.fen_epd == chess::constants::STARTPOS);

    // Cut at 2 plies: 2.Nc3 is beyond, and its line is the one of 1...c5, given once.
    const auto cut = readPgnLines(book, 2);
    CHECK(lines(cut.openings) == std::vector<std::string>{"e2e4 e7e5", "e2e4 c7c5", "e2e4 e7e6", "d2d4 d7d5"});
}

TEST_CASE("pgn lines: the candidate moves of a position, in the order of the game") {
    // The main line's move first, then each alternative to it, as five games would give them.
    const auto book =
        write("fcg-candidates.pgn",
              TAGS + "\n1. e4 e5 2. Nf3 Nc6 3. Bb5 a6 (3... Nf6) (3... d6 {the Steinitz}) (3... f5) (3... Bc5) *\n");
    const auto read = readPgnLines(book, -1);
    REQUIRE(read.openings.size() == 5);
    const std::string prefix = "e2e4 e7e5 g1f3 b8c6 f1b5 ";
    CHECK(lines(read.openings) == std::vector<std::string>{prefix + "a7a6", prefix + "g8f6", prefix + "d7d6",
                                                           prefix + "f7f5", prefix + "f8c5"});
}

TEST_CASE("pgn lines: from a FEN, after a mate, a variation without moves, a move that cannot be read") {
    // Black to move, after 1.e4.
    const std::string fen = "rnbqkbnr/pppppppp/8/8/4P3/8/PPPP1PPP/RNBQKBNR b KQkq - 0 1";
    const auto book = write("fcg-lines-edges.pgn",
                            TAGS + "[SetUp \"1\"]\n[FEN \"" + fen + "\"]\n\n1... e5 (1... c5) 2. Nf3 *\n\n" +
                                // The mate is no book move: the line stops before it, and its variation replaces it.
                                TAGS + "\n1. f3 e5 2. g4 Qh4# (2... d5) *\n\n" +
                                // An empty variation gives no line; a move that cannot be read stops its line only.
                                TAGS + "\n1. c4 () e5 (1... Zz9 2. Nc3) 2. Nc3 *\n");
    const auto read = readPgnLines(book, -1);
    CHECK(lines(read.openings) == std::vector<std::string>{"e7e5 g1f3", "c7c5", "f2f3 e7e5 g2g4", "f2f3 e7e5 g2g4 d7d5",
                                                           "c2c4 e7e5 b1c3", "c2c4"});
    CHECK(read.openings[0].fen_epd == fen);
    CHECK(read.openings[1].fen_epd == fen);
    CHECK(read.games == 3);

    // A game whose position cannot be played is left out and counted; a book without an opening is refused.
    const auto unplayable =
        write("fcg-lines-unplayable.pgn", TAGS +
                                              "[SetUp \"1\"]\n[FEN \"8/8/8/8/8/8/8/8 w - - 0 1\"]\n\n"
                                              "1. e4 *\n\n" +
                                              TAGS + "\n1. d4 (1. c4) *\n");
    const auto some = readPgnLines(unplayable, -1);
    CHECK(lines(some.openings) == std::vector<std::string>{"d2d4", "c2c4"});
    CHECK(some.skipped == 1);
    CHECK(some.games == 1);
    CHECK_THROWS_AS((void)readPgnLines(write("fcg-lines-empty.pgn", ""), -1), std::runtime_error);
}

TEST_CASE("pgn lines: openings written as a PGN book, read back the same") {
    const std::string fen = "r1bqkbnr/1ppp1ppp/p1n5/1B2p3/4P3/5N2/PPPP1PPP/RNBQK2R w KQkq - 0 4";
    std::vector<fastchess::book::Opening> openings(3);
    // From the initial position.
    openings[0].fen_epd = std::string(chess::constants::STARTPOS);
    chess::Board board;
    for (const auto* m : {"e2e4", "e7e5"}) {
        const auto move = chess::uci::uciToMove(board, m);
        openings[0].moves.push_back(move);
        board.makeMove<true>(move);
    }
    // From a position, White to move at move 4, then Black's move.
    openings[1].fen_epd = fen;
    board.setFen(fen);
    for (const auto* m : {"b5a4", "g8f6"}) {
        const auto move = chess::uci::uciToMove(board, m);
        openings[1].moves.push_back(move);
        board.makeMove<true>(move);
    }
    // The position alone: Black to move.
    openings[2].fen_epd = "r1bqkbnr/1ppp1ppp/p1n5/4p3/B3P3/5N2/PPPP1PPP/RNBQK2R b KQkq - 1 4";

    const auto pgn = fs::temp_directory_path() / "fcg-openings-out.pgn";
    CHECK(writeOpeningsPgn(openings, pgn) == 3);
    const auto text = read(pgn);
    CHECK(text.find("1. e4 e5 *") != std::string::npos);
    CHECK(text.find("[FEN \"" + fen + "\"]") != std::string::npos);
    CHECK(text.find("[SetUp \"1\"]") != std::string::npos);
    CHECK(text.find("4. Ba4 Nf6 *") != std::string::npos);

    const fastchess::book::PgnReader reader(pgn.string());
    REQUIRE(reader.get().size() == 3);
    for (std::size_t i = 0; i < 3; ++i) {
        CHECK(reader.get()[i].moves == openings[i].moves);
        CHECK(chess::Board(reader.get()[i].fen_epd).hash() == chess::Board(openings[i].fen_epd).hash());
    }
}

TEST_CASE("pgn lines: a book's lines written to a PGN book of their own") {
    const auto book = write("fcg-lines-in.pgn", TAGS + "\n1. e4 e5 (1... c5) (1... e6) 2. Nf3 *\n");
    const auto pgn  = fs::temp_directory_path() / "fcg-lines-out.pgn";
    CHECK(variationLinesToPgn(book, pgn, -1) == 3);
    // Played as any PGN book, without its variations read: the same three lines.
    const fastchess::book::PgnReader reader(pgn.string());
    CHECK(lines(reader.get()) == std::vector<std::string>{"e2e4 e7e5 g1f3", "e2e4 c7c5", "e2e4 e7e6"});
    CHECK(variationLinesToPgn(book, pgn, 1) == 1);  // cut at the first move: one line

    CHECK_THROWS_AS((void)variationLinesToPgn(fs::temp_directory_path() / "fcg-no-such-book.pgn", pgn, -1),
                    std::runtime_error);
}

TEST_CASE("pgn lines: the variations counted, not the parentheses of comments, tags and escape lines") {
    const auto book  = write("fcg-lines-count.pgn",
                             "[Event \"Open (Rapid)\"]\n\n"
                             "1. e4 {a comment (not a variation)} e5 (1... c5 (1... c6)) 2. Nf3 *\n\n"
                             "[Event \"?\"]\n\n"
                             "% (an escape line)\n"
                             "1. d4 ; (a comment to the end of the line)\nd5 *\n\n"
                             "[Event \"?\"]\n\n"
                             "1. c4 {a comment\nover two lines (still one)} e5 (1... c5) *\n");
    const auto count = countVariations(book);
    CHECK(count.variations == 3);
    CHECK(count.games == 2);

    CHECK(countVariations(write("fcg-lines-none.pgn", TAGS + "\n1. e4 e5 *\n")).variations == 0);
    CHECK_THROWS_AS((void)countVariations(fs::temp_directory_path() / "fcg-no-such-book.pgn"), std::runtime_error);
}
