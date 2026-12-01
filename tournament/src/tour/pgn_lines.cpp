#include "pgn_lines.hpp"

#include <fstream>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>

#include <fmt/include/fmt/format.h>
#include <chess.hpp>

#include <game/pgn/pgn_gen.hpp>

namespace fcg::tour {

namespace fs = std::filesystem;

namespace {

// The lines of each game of a PGN book, as fastchess' reader gives its main line (app/src/game/book/pgn_reader.cpp,
// whose rules it keeps: a game whose FEN cannot be played is left out; a line stops at a move it cannot read or that
// ends the game, and at the plies), then each of its variations: the moves before the variation, then its own.
class LinesVisitor : public chess::pgn::Visitor {
   public:
    LinesVisitor(std::vector<fastchess::book::Opening>& out, int plies, bool frc)
        : out_(out), plies_(plies), frc_(frc) {}

    void startPgn() override {
        line_ = Line();
        line_.board.set960(frc_);
        line_.board.setFen(chess::constants::STARTPOS);
        fen_     = std::string(chess::constants::STARTPOS);
        invalid_ = false;
        saved_.clear();
        variations_.clear();
    }

    void header(std::string_view key, std::string_view value) override {
        if (key != "FEN") return;
        fen_ = value;
        // a game from a position that cannot be played is left out
        if (!fastchess::book::setPlayablePosition(line_.board, value)) {
            invalid_ = true;
            skipPgn(true);
        }
    }

    void startMoves() override {}

    void move(std::string_view move, std::string_view) override {
        // a comment before the first move comes without a move
        if (move.empty()) return;

        // what a variation that starts after this move replaces it with: the line as it was before it
        line_.before = Before{line_.board, line_.moves.size(), line_.plies, line_.stopped};
        ++line_.own;

        if (line_.stopped) return;
        if (line_.plies++ >= plies_ && plies_ != -1) return;

        chess::Move parsed = chess::Move::NO_MOVE;
        try {
            parsed = chess::uci::parseSan(line_.board, move);
        } catch (const std::exception&) {
        }
        if (parsed == chess::Move::NO_MOVE) {
            line_.stopped = true;
            return;
        }
        line_.board.makeMove<true>(parsed);
        if (line_.board.isGameOver().second != chess::GameResult::NONE) {
            line_.stopped = true;
            return;
        }
        line_.moves.push_back(parsed);
    }

    // A variation replaces the move before it: it is played from the position before that move, then the line it
    // left goes on (the next variation replacing the same move). Its line keeps the place its start gives it.
    void startVariation() override {
        saved_.push_back(line_);
        if (line_.before) {
            line_.board = line_.before->board;
            line_.moves.resize(line_.before->moves);
            line_.plies   = line_.before->plies;
            line_.stopped = line_.before->stopped;
        } else {
            line_.stopped = true;  // a variation before any move: nothing it replaces
        }
        line_.before.reset();
        line_.own  = 0;
        line_.slot = variations_.size();
        variations_.emplace_back();
    }

    void endVariation() override {
        if (saved_.empty()) return;
        // a variation without a move of its own gives no line
        if (line_.own > 0) variations_[line_.slot] = line_.moves;
        line_ = std::move(saved_.back());
        saved_.pop_back();
    }

    void endPgn() override {
        if (invalid_) {
            ++skipped_;
            return;
        }
        // variations left open by the end of the game
        while (!saved_.empty()) endVariation();
        ++games_;

        // the main line, then the variations in the order they start, each line once (a cut can make two lines one)
        const auto first = out_.size();
        const auto add   = [&](std::vector<chess::Move> moves) {
            for (auto i = first; i < out_.size(); ++i) {
                if (out_[i].moves == moves) return;
            }
            fastchess::book::Opening opening;
            opening.fen_epd = fen_;
            opening.moves   = std::move(moves);
            out_.push_back(std::move(opening));
        };
        add(std::move(line_.moves));
        for (auto& moves : variations_) {
            if (!moves.empty()) add(std::move(moves));
        }
    }

    [[nodiscard]] std::size_t skipped() const noexcept { return skipped_; }
    [[nodiscard]] std::size_t games() const noexcept { return games_; }

   private:
    // A line as it was before its last move.
    struct Before {
        chess::Board board;
        std::size_t moves = 0;
        int plies         = 0;
        bool stopped      = false;
    };

    // A line being read: the game's main line, or a variation.
    struct Line {
        chess::Board board;
        std::vector<chess::Move> moves;  // kept: within the plies, before a move that could not be read or ends it
        int plies        = 0;            // moves read, kept or not
        bool stopped     = false;        // a move could not be read, or the game is over
        int own          = 0;            // moves read since the variation started
        std::size_t slot = 0;            // its place among the game's variations
        std::optional<Before> before;    // what a variation starting now would start from
    };

    std::vector<fastchess::book::Opening>& out_;
    const int plies_;
    const bool frc_;
    Line line_;
    std::string fen_;
    bool invalid_ = false;
    std::vector<Line> saved_;                           // the lines the open variations left
    std::vector<std::vector<chess::Move>> variations_;  // the game's variations
    std::size_t skipped_ = 0;
    std::size_t games_   = 0;
};

}  // namespace

PgnLines readPgnLines(const fs::path& book, int plies, bool frc) {
    std::ifstream in(book, std::ios::binary);
    if (!in) throw std::runtime_error(fmt::format("Failed to open file: {}", book.string()));
    PgnLines lines;
    LinesVisitor visitor(lines.openings, plies, frc);
    chess::pgn::StreamParser parser(in);
    parser.setParseVariations(true);
    (void)parser.readGames(visitor);
    lines.skipped = visitor.skipped();
    lines.games   = visitor.games();
    if (lines.openings.empty()) throw std::runtime_error(fmt::format("No openings found in file: {}", book.string()));
    return lines;
}

std::size_t writeOpeningsPgn(const std::vector<fastchess::book::Opening>& openings, const fs::path& pgn, bool frc) {
    std::ofstream out(pgn, std::ios::binary | std::ios::trunc);
    for (const auto& opening : openings) {
        // The seven tags of an opening suite, unknown: of the tags, fastchess reads FEN only, but its reader begins
        // a game at a tag.
        fastchess::pgn::PGNGenerator game;
        game.addHeader("Event", "?");
        game.addHeader("Site", "?");
        game.addHeader("Date", "????.??.??");
        game.addHeader("Round", "?");
        game.addHeader("White", "?");
        game.addHeader("Black", "?");
        game.setResult("*");

        chess::Board board;
        board.set960(frc);
        const bool start = opening.fen_epd.empty() || opening.fen_epd == chess::constants::STARTPOS;
        if (!start) {
            board.setFen(opening.fen_epd);
            game.addHeader("SetUp", "1");
            game.addHeader("FEN", board.getFen());
            if (frc) game.addHeader("Variant", "Chess960");
            // The generator counts plies, as fastchess' PGN builder gives it the number.
            const bool black = board.sideToMove() == chess::Color::BLACK;
            game.setStartMoveNumber(static_cast<int>(black) + 2 * static_cast<int>(board.fullMoveNumber()) - 1);
            game.setBlackStarts(black);
        } else if (frc) {
            game.addHeader("Variant", "Chess960");
        }
        for (const auto& move : opening.moves) {
            game.addMove(chess::uci::moveToSan(board, move));
            board.makeMove<true>(move);
        }
        out << game.generate() << "\n\n";
    }
    out.close();
    if (!out) throw std::runtime_error(fmt::format("cannot write {}", pgn.string()));
    return openings.size();
}

std::size_t variationLinesToPgn(const fs::path& book, const fs::path& pgn, int plies, bool frc) {
    return writeOpeningsPgn(readPgnLines(book, plies, frc).openings, pgn, frc);
}

VariationCount countVariations(const fs::path& book) {
    std::ifstream in(book, std::ios::binary);
    if (!in) throw std::runtime_error(fmt::format("cannot read {}", book.string()));

    VariationCount count;
    bool in_game = false;  // moves were read since the last tags
    bool counted = false;  // the game is counted among those with a variation
    bool comment = false;  // inside { }
    std::string line;
    while (std::getline(in, line)) {
        if (!comment) {
            // A tag starts a game once moves were read; an escape line is no move text.
            if (!line.empty() && line[0] == '%') continue;
            const auto first = line.find_first_not_of(" \t\r");
            if (first != std::string::npos && line[first] == '[') {
                if (in_game) {
                    in_game = false;
                    counted = false;
                }
                continue;
            }
        }
        for (std::size_t i = 0; i < line.size(); ++i) {
            const char c = line[i];
            if (comment) {
                if (c == '}') comment = false;
                continue;
            }
            if (c == '{') {
                comment = true;
            } else if (c == ';') {
                break;  // a comment to the end of the line
            } else if (c == '(') {
                ++count.variations;
                if (!counted) {
                    counted = true;
                    ++count.games;
                }
            } else if (c != ')' && c != ' ' && c != '\t' && c != '\r') {
                in_game = true;
            }
        }
    }
    return count;
}

}  // namespace fcg::tour
