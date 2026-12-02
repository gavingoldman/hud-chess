/* Chess rules for the HUD Chess glasses plugin.
 *
 * Plain C99 with no libc, no heap and no recursion, so it fits the GM plugin
 * rules (1 KB per-function stack frame, shared 8 KB display-task stack).
 * The same file compiles natively for the perft tests in GlassSDK/tests/chess.
 */
#ifndef CHESS_RULES_H
#define CHESS_RULES_H

#include <stdbool.h>
#include <stdint.h>

/* A piece fits in 4 bits: bits 0-2 = type, bit 3 = black. 0 = empty square.
 * White pieces are 1..6 and black pieces are 9..14. */
#define CHESS_EMPTY 0U
#define CHESS_PAWN 1U
#define CHESS_KNIGHT 2U
#define CHESS_BISHOP 3U
#define CHESS_ROOK 4U
#define CHESS_QUEEN 5U
#define CHESS_KING 6U
#define CHESS_BLACK_FLAG 8U

#define CHESS_WHITE 0U
#define CHESS_BLACK 1U

#define CHESS_PIECE(color, type) \
    ((uint8_t)(((color) != 0U ? CHESS_BLACK_FLAG : 0U) | (uint8_t)(type)))
#define CHESS_TYPE_OF(piece) ((uint8_t)((piece) & 7U))
#define CHESS_COLOR_OF(piece) ((uint8_t)(((piece) >> 3) & 1U))

/* Squares: a1 = 0, b1 = 1 ... h1 = 7, a2 = 8 ... h8 = 63. */
#define CHESS_SQUARE(file, rank) ((uint8_t)((rank) * 8U + (file)))
#define CHESS_FILE_OF(square) ((uint8_t)((square) & 7U))
#define CHESS_RANK_OF(square) ((uint8_t)((square) >> 3))
#define CHESS_NO_SQUARE 64U

#define CHESS_CASTLE_WK 1U /* white O-O   */
#define CHESS_CASTLE_WQ 2U /* white O-O-O */
#define CHESS_CASTLE_BK 4U /* black O-O   */
#define CHESS_CASTLE_BQ 8U /* black O-O-O */

/* A move is 16 bits: from (6) | to (6) << 6 | promotion piece type (3) << 12.
 * Castling is the king moving two files; en passant is a pawn moving
 * diagonally onto the en passant square. Both are detected from the board. */
typedef uint16_t chess_move_t;
#define CHESS_MOVE(from, to, promo) \
    ((chess_move_t)((uint16_t)(from) | ((uint16_t)(to) << 6) | \
                    ((uint16_t)(promo) << 12)))
#define CHESS_MOVE_FROM(move) ((uint8_t)((move) & 63U))
#define CHESS_MOVE_TO(move) ((uint8_t)(((move) >> 6) & 63U))
#define CHESS_MOVE_PROMO(move) ((uint8_t)(((move) >> 12) & 7U))
#define CHESS_NO_MOVE ((chess_move_t)0xFFFFU)

/* Capacity of a move list. A legal position never has more than 218 legal
 * moves; pseudo-legal moves are filtered in place inside this buffer. */
#define CHESS_MAX_MOVES 320U

typedef struct {
    uint8_t board[64];  /* piece code per square, a1..h8 */
    uint8_t side;       /* CHESS_WHITE or CHESS_BLACK to move */
    uint8_t castling;   /* CHESS_CASTLE_* bits */
    uint8_t ep;         /* en passant target square, or CHESS_NO_SQUARE */
    uint8_t halfmove;   /* plies since the last capture or pawn move */
    uint16_t fullmove;  /* starts at 1, increments after Black moves */
    uint8_t king[2];    /* cached king squares, indexed by color */
} chess_position_t;

/* Compact wire/history format (37 bytes):
 *   0..31  squares, two per byte. Byte k holds square 2k in the HIGH nibble
 *          and square 2k+1 in the LOW nibble (same order as GRAY_4 pixels).
 *   32     bit 0 side to move (1 = black), bits 1..4 = castling WK WQ BK BQ
 *   33     en passant target square 0..63, or 255 for none
 *   34     halfmove clock (saturates at 255)
 *   35..36 fullmove number, little-endian
 * Bytes 0..33 identify a position for threefold-repetition checks. */
#define CHESS_PACKED_SIZE 37U
#define CHESS_PACKED_KEY_SIZE 34U

typedef enum {
    CHESS_RESULT_ONGOING = 0,
    CHESS_RESULT_CHECKMATE,
    CHESS_RESULT_STALEMATE,
    CHESS_RESULT_FIFTY_MOVES,
    CHESS_RESULT_INSUFFICIENT,
    CHESS_RESULT_REPETITION
} chess_result_t;

void chess_copy(chess_position_t *destination, const chess_position_t *source);
void chess_setup_start(chess_position_t *position);

/* True when `by_side` attacks `square`. */
bool chess_attacked(const chess_position_t *position, uint8_t square,
                    uint8_t by_side);
/* True when the side to move is in check. */
bool chess_in_check(const chess_position_t *position);

/* Write every legal move into `moves` (CHESS_MAX_MOVES entries) and return
 * the count. Order: board order of the moving piece, then generation order. */
uint16_t chess_legal_moves(const chess_position_t *position,
                           chess_move_t *moves);

/* Apply a legal move. Updates castling rights, en passant, both clocks. */
void chess_make_move(chess_position_t *position, chess_move_t move);

bool chess_insufficient_material(const chess_position_t *position);

void chess_pack(const chess_position_t *position,
                uint8_t packed[CHESS_PACKED_SIZE]);
/* Validate and unpack. Returns false for an impossible position (bad piece
 * codes, missing kings, pawns on the back ranks, side not to move in check).
 * Castling and en passant fields that disagree with the board are cleared. */
bool chess_unpack(chess_position_t *position,
                  const uint8_t packed[CHESS_PACKED_SIZE]);
bool chess_same_key(const uint8_t a[CHESS_PACKED_SIZE],
                    const uint8_t b[CHESS_PACKED_SIZE]);

/* Standard algebraic notation for `move` played from `position`.
 * `legal` must hold the legal moves of `position`; `scratch` is a
 * CHESS_MAX_MOVES buffer used to detect checkmate for the '#' suffix.
 * Returns the string length (at most 7: "exd8=Q+"). */
uint8_t chess_move_san(const chess_position_t *position, chess_move_t move,
                       const chess_move_t *legal, uint16_t legal_count,
                       chess_move_t *scratch, char *out, uint8_t capacity);

/* UCI text such as "e2e4" or "e7e8q". `out` needs 6 bytes. */
uint8_t chess_move_uci(chess_move_t move, char out[6]);
/* Find the legal move matching UCI text, or CHESS_NO_MOVE. */
chess_move_t chess_parse_uci(const char *text, const chess_move_t *legal,
                             uint16_t legal_count);

#endif
