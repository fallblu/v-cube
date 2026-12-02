#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace vcube {

// Every layer or rotation that a 3x3 move can turn. Face turns come first
// in Kociemba's U R F D L B order so that `static_cast<int>(type) < 6` means
// "outer face turn".
// clang-format off
enum class MoveType : std::uint8_t {
  U, R, F, D, L, B,       // outer faces
  Uw, Rw, Fw, Dw, Lw, Bw, // wide (two layers)
  M, E, S,                // slices
  X, Y, Z,                // whole-cube rotations
};
// clang-format on

inline constexpr int kMoveTypeCount = 18;

// One move: a layer type turned 1 (clockwise), 2 (half) or 3 (counter-
// clockwise) quarter turns, which is all that applying it uses. `written`
// keeps how it was written when that isn't the plain spelling: R2' turns the
// cube as R2 does but counterclockwise, and R3 as R' does but as three
// clockwise quarter turns. `==` compares the spelling too; sameTurn compares
// the effect only. Invariant: `written` is 0 or congruent to `amount` mod 4.
struct Move {
  MoveType type = MoveType::U;
  std::uint8_t amount = 1;  // 1, 2 or 3
  std::int16_t written = 0; // signed quarter turns as written; 0 = the plain
                            // spelling (R=+1, R'=-1, R2=+2)

  friend constexpr bool operator==(Move, Move) = default;
};

using Alg = std::vector<Move>;

// The moves [b, e) of `alg`.
inline Alg slice(const Alg &alg, std::size_t b, std::size_t e) {
  return Alg(alg.begin() + static_cast<std::ptrdiff_t>(b),
             alg.begin() + static_cast<std::ptrdiff_t>(e));
}

constexpr bool isFaceTurn(MoveType t) { return static_cast<int>(t) < 6; }
constexpr bool isRotation(MoveType t) {
  return t == MoveType::X || t == MoveType::Y || t == MoveType::Z;
}

// 0 = x (R/L), 1 = y (U/D), 2 = z (F/B).
int moveAxis(MoveType t);

// The quarter turns a move is written with, signed: R +1, R' -1, R2 +2,
// R2' -2, R3 +3, R3' -3.
int writtenTurns(Move m);
// The quarter turns a move is written with, unsigned: 1 for R and R', 2 for
// R2 and R2', 3 for R3 and R3'.
int quarterTurns(Move m);

// The same type and amount, the spelling ignored (R2 and R2', R3 and R').
bool sameTurn(Move a, Move b);
bool sameTurns(const Alg &a, const Alg &b);

// The same turns written plainly, with the fewest quarter turns (R2' as R2,
// R3 as R'): for generated algs and keys compared by effect.
Move plainSpelling(Move m);
Alg plainSpelling(const Alg &alg);

// "U", "Rw" is written "r", "M", "x" ...
std::string_view moveTypeName(MoveType t);
// Writes each move as it was written (R2', R3, R3').
std::string toString(Move m);
std::string toString(const Alg &alg);

// Error from parseAlg, with the offset where parsing failed in characters
// (Unicode code points, not bytes).
struct ParseError {
  std::string message;
  std::size_t position = 0;
};

// Parses standard 3x3 notation:
//   - faces U R F D L B, wide moves as Rw or r, slices M E S, rotations x y z
//     (X Y Z accepted too), suffixes 2, ', 2' and '2, with the primes and
//     spaces that copied text uses (’ ‘ ′ ´, no-break and zero-width spaces);
//   - other counts as that many quarter turns: R3 is three clockwise, and
//     keeps them in Move::written, as R2' keeps its direction;
//   - grouping with optional repetition: (R U R' U')3, (R U)2', also
//     written (R U R' U')x2, *2 or ×2;
//   - at most 10000 moves once repetitions are expanded, brackets at most
//     64 deep and counts at most 1000;
//   - commutators [A, B] = A B A' B' and conjugates [A: B] = A B A';
//   - comments from "//" to end of line; "." and "*" are ignored.
// AUF parentheses such as "(U) R U R'" are simply a group.
struct ParseResult {
  Alg alg;
  std::optional<ParseError> error;
  explicit operator bool() const { return !error.has_value(); }
};
// The longest alg parseAlg reads, in moves.
inline constexpr std::size_t kMaxAlgMoves = 10000;
ParseResult parseAlg(std::string_view text);

// Parses or returns an empty alg on error.
Alg parseAlgOrEmpty(std::string_view text);

// The length in bytes of the prime mark `text` starts with, 0 if it starts
// with none: ' and ` and the Unicode primes that parseAlg accepts.
std::size_t primeLength(std::string_view text);
// The length in bytes of the count and prime `text` starts with, as parseAlg
// reads them after a move: "2", "'", "2'" or "'2", with any prime mark.
std::size_t amountLength(std::string_view text);

// Alg text as typed or pasted, with the Unicode spaces and the primes (`
// too) that parseAlg accepts written as plain spaces and ', and the ends
// trimmed, so that it can be stored and shown as plain text.
std::string cleanAlgText(std::string_view text);

// The inverse, its moves written with as many quarter turns the other way
// (R2 -> R2', R3 -> R3').
Alg invert(const Alg &alg);

// Mirrors left-right (across the M plane): R <-> L', U -> U', R2 -> L2',
// ... (each move's written direction flipped as invert flips it).
Alg mirrorM(const Alg &alg);
// Mirrors front-back (across the S plane): F <-> B', U -> U', ...
Alg mirrorS(const Alg &alg);

// The same turns done without rotations, the centres kept still: each
// rotation is taken out and the turns after it renamed for the faces they
// then turn. A wide turn becomes its opposite face's turn and a slice turn
// the two outer faces' (each with the rotation it implies), so that only
// face turns (U R F D L B) are left. Each move keeps its spelling.
Alg fixedFrame(const Alg &alg);

// Merges consecutive moves of the same type (R R -> R2, R R' -> nothing) and
// moves of the same type separated only by moves on the parallel axis that
// commute with them (U D U -> U2 D). A merged move has the fewest quarter
// turns; a move that isn't merged keeps its spelling.
Alg simplify(const Alg &alg);

// Number of moves in HTM, the one count used everywhere: a turn of an outer
// layer (a face or a wide turn) is one move, a slice turn (M, E, S) is two
// and rotations are free.
int htmCount(const Alg &alg);

} // namespace vcube
