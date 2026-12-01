#pragma once

// Openings written as the games of a PGN book, and the variations of a PGN book (#154): fastchess' reader plays the
// main line of each game only; read here, each variation is a line of its own. A tournament
// that plays them is given the PGN book of its lines, written once to its folder, as a Polyglot book's lines are
// (polyglot.hpp): an earlier version resumes it as it would any PGN book. The Board's position becomes a book of its
// own the same way (#153).

#include <cstddef>
#include <filesystem>
#include <vector>

#include <game/book/opening.hpp>

namespace fcg::tour {

// `openings` written to `pgn` as the games of a PGN book, in their order: each after the seven tags of an opening
// suite, with SetUp and FEN when it does not start from the initial position, its moves in SAN numbered from that
// position. Returns how many. Throws std::runtime_error when `pgn` cannot be written.
std::size_t writeOpeningsPgn(const std::vector<fastchess::book::Opening>& openings, const std::filesystem::path& pgn,
                             bool frc = false);

// The lines of the PGN book `book`: the main line of each game, as fastchess' reader gives it, then each of its
// variations (nested ones too), each an opening of its own: the moves before the variation, then its moves to its
// end. Each line is cut at `plies` (-1: every move); a line the cut makes one already given by its game is given
// once. Read here, not by fastchess, which reads the main line only: a tournament plays the PGN book of these lines
// (variationLinesToPgn()). Throws std::runtime_error when the book cannot be read or gives no opening.
struct PgnLines {
    std::vector<fastchess::book::Opening> openings;
    std::size_t skipped = 0;  // games left out, their FEN not playable
    std::size_t games   = 0;  // games read, those left out aside: fewer than the openings when they have variations
};
[[nodiscard]] PgnLines readPgnLines(const std::filesystem::path& book, int plies, bool frc = false);

// The lines of the PGN book `book` (readPgnLines()), written to `pgn` with writeOpeningsPgn(). Returns how many.
// Throws std::runtime_error with a readable message (the book unreadable or without an opening, `pgn` not written).
std::size_t variationLinesToPgn(const std::filesystem::path& book, const std::filesystem::path& pgn, int plies,
                                bool frc = false);

// The variations of a PGN file, read as text: each parenthesis that opens one outside comments, tags and escape lines,
// nested ones included, and the games that have any. Without its variations read, a tournament plays none of them.
struct VariationCount {
    std::size_t variations = 0;
    std::size_t games      = 0;  // with at least one
};
// Throws std::runtime_error when the file cannot be read.
[[nodiscard]] VariationCount countVariations(const std::filesystem::path& book);

}  // namespace fcg::tour
