/* Chess rules: legal move generation, check, mate, draws, SAN and packing.
 * See chess_rules.h for the data formats. */
#include "chess_rules.h"

/* The plugin links without libc. Keep GCC from turning the simple copy
 * loops below into memcpy()/memset() calls that would not resolve. */
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC optimize("no-tree-loop-distribute-patterns")
#endif

static const int8_t knight_df[8] = {1, 2, 2, 1, -1, -2, -2, -1};
static const int8_t knight_dr[8] = {2, 1, -1, -2, -2, -1, 1, 2};
static const int8_t king_df[8] = {1, 1, 0, -1, -1, -1, 0, 1};
static const int8_t king_dr[8] = {0, 1, 1, 1, 0, -1, -1, -1};
/* Directions 0..3 are diagonal, 4..7 are orthogonal. */
static const int8_t ray_df[8] = {1, 1, -1, -1, 1, -1, 0, 0};
static const int8_t ray_dr[8] = {1, -1, 1, -1, 0, 0, 1, -1};

static bool on_board(int file, int rank)
{
    return file >= 0 && file < 8 && rank >= 0 && rank < 8;
}

void chess_copy(chess_position_t *destination, const chess_position_t *source)
{
    uint8_t index;
    for (index = 0U; index < 64U; ++index)
        destination->board[index] = source->board[index];
    destination->side = source->side;
    destination->castling = source->castling;
    destination->ep = source->ep;
    destination->halfmove = source->halfmove;
    destination->fullmove = source->fullmove;
    destination->king[0] = source->king[0];
    destination->king[1] = source->king[1];
}

void chess_setup_start(chess_position_t *position)
{
    static const uint8_t back_rank[8] = {
        CHESS_ROOK, CHESS_KNIGHT, CHESS_BISHOP, CHESS_QUEEN,
        CHESS_KING, CHESS_BISHOP, CHESS_KNIGHT, CHESS_ROOK
    };
    uint8_t file;
    uint8_t index;
    for (index = 0U; index < 64U; ++index) position->board[index] = CHESS_EMPTY;
    for (file = 0U; file < 8U; ++file) {
        position->board[CHESS_SQUARE(file, 0U)] =
            CHESS_PIECE(CHESS_WHITE, back_rank[file]);
        position->board[CHESS_SQUARE(file, 1U)] =
            CHESS_PIECE(CHESS_WHITE, CHESS_PAWN);
        position->board[CHESS_SQUARE(file, 6U)] =
            CHESS_PIECE(CHESS_BLACK, CHESS_PAWN);
        position->board[CHESS_SQUARE(file, 7U)] =
            CHESS_PIECE(CHESS_BLACK, back_rank[file]);
    }
    position->side = CHESS_WHITE;
    position->castling = CHESS_CASTLE_WK | CHESS_CASTLE_WQ |
                         CHESS_CASTLE_BK | CHESS_CASTLE_BQ;
    position->ep = CHESS_NO_SQUARE;
    position->halfmove = 0U;
    position->fullmove = 1U;
    position->king[CHESS_WHITE] = CHESS_SQUARE(4U, 0U);
    position->king[CHESS_BLACK] = CHESS_SQUARE(4U, 7U);
}

bool chess_attacked(const chess_position_t *position, uint8_t square,
                    uint8_t by_side)
{
    const int file = (int)CHESS_FILE_OF(square);
    const int rank = (int)CHESS_RANK_OF(square);
    const uint8_t pawn = CHESS_PIECE(by_side, CHESS_PAWN);
    const uint8_t knight = CHESS_PIECE(by_side, CHESS_KNIGHT);
    const uint8_t bishop = CHESS_PIECE(by_side, CHESS_BISHOP);
    const uint8_t rook = CHESS_PIECE(by_side, CHESS_ROOK);
    const uint8_t queen = CHESS_PIECE(by_side, CHESS_QUEEN);
    const uint8_t king = CHESS_PIECE(by_side, CHESS_KING);
    /* A white pawn attacks upward, so it stands one rank below the target. */
    const int pawn_rank = by_side == CHESS_WHITE ? rank - 1 : rank + 1;
    int index;

    if (pawn_rank >= 0 && pawn_rank < 8) {
        if (file > 0 &&
            position->board[CHESS_SQUARE(file - 1, pawn_rank)] == pawn)
            return true;
        if (file < 7 &&
            position->board[CHESS_SQUARE(file + 1, pawn_rank)] == pawn)
            return true;
    }
    for (index = 0; index < 8; ++index) {
        int f = file + knight_df[index];
        int r = rank + knight_dr[index];
        if (on_board(f, r) && position->board[CHESS_SQUARE(f, r)] == knight)
            return true;
        f = file + king_df[index];
        r = rank + king_dr[index];
        if (on_board(f, r) && position->board[CHESS_SQUARE(f, r)] == king)
            return true;
    }
    for (index = 0; index < 8; ++index) {
        const uint8_t slider = index < 4 ? bishop : rook;
        int f = file + ray_df[index];
        int r = rank + ray_dr[index];
        while (on_board(f, r)) {
            const uint8_t piece = position->board[CHESS_SQUARE(f, r)];
            if (piece != CHESS_EMPTY) {
                if (piece == slider || piece == queen) return true;
                break;
            }
            f += ray_df[index];
            r += ray_dr[index];
        }
    }
    return false;
}

bool chess_in_check(const chess_position_t *position)
{
    return chess_attacked(position, position->king[position->side],
                          (uint8_t)(position->side ^ 1U));
}

static uint16_t push(chess_move_t *moves, uint16_t count, uint8_t from,
                     uint8_t to, uint8_t promo)
{
    if (count >= CHESS_MAX_MOVES) return count;
    moves[count] = CHESS_MOVE(from, to, promo);
    return (uint16_t)(count + 1U);
}

static uint16_t push_pawn(chess_move_t *moves, uint16_t count, uint8_t from,
                          uint8_t to)
{
    const uint8_t rank = CHESS_RANK_OF(to);
    if (rank == 0U || rank == 7U) {
        count = push(moves, count, from, to, CHESS_QUEEN);
        count = push(moves, count, from, to, CHESS_ROOK);
        count = push(moves, count, from, to, CHESS_BISHOP);
        return push(moves, count, from, to, CHESS_KNIGHT);
    }
    return push(moves, count, from, to, 0U);
}

static uint16_t pawn_moves(const chess_position_t *position, uint8_t from,
                           chess_move_t *moves, uint16_t count)
{
    const uint8_t side = position->side;
    const int file = (int)CHESS_FILE_OF(from);
    const int rank = (int)CHESS_RANK_OF(from);
    const int step = side == CHESS_WHITE ? 1 : -1;
    const int start_rank = side == CHESS_WHITE ? 1 : 6;
    const int next = rank + step;
    int df;
    if (next < 0 || next > 7) return count; /* cannot happen in a valid game */
    if (position->board[CHESS_SQUARE(file, next)] == CHESS_EMPTY) {
        count = push_pawn(moves, count, from, CHESS_SQUARE(file, next));
        if (rank == start_rank &&
            position->board[CHESS_SQUARE(file, next + step)] == CHESS_EMPTY)
            count = push(moves, count, from,
                         CHESS_SQUARE(file, next + step), 0U);
    }
    for (df = -1; df <= 1; df += 2) {
        const int f = file + df;
        uint8_t to;
        uint8_t target;
        if (f < 0 || f > 7) continue;
        to = CHESS_SQUARE(f, next);
        target = position->board[to];
        if (target != CHESS_EMPTY) {
            if (CHESS_COLOR_OF(target) != side)
                count = push_pawn(moves, count, from, to);
        } else if (to == position->ep) {
            count = push(moves, count, from, to, 0U);
        }
    }
    return count;
}

static uint16_t step_moves(const chess_position_t *position, uint8_t from,
                           const int8_t *df, const int8_t *dr,
                           chess_move_t *moves, uint16_t count)
{
    const int file = (int)CHESS_FILE_OF(from);
    const int rank = (int)CHESS_RANK_OF(from);
    int index;
    for (index = 0; index < 8; ++index) {
        const int f = file + df[index];
        const int r = rank + dr[index];
        uint8_t target;
        if (!on_board(f, r)) continue;
        target = position->board[CHESS_SQUARE(f, r)];
        if (target == CHESS_EMPTY || CHESS_COLOR_OF(target) != position->side)
            count = push(moves, count, from, CHESS_SQUARE(f, r), 0U);
    }
    return count;
}

static uint16_t slide_moves(const chess_position_t *position, uint8_t from,
                            int first_ray, int last_ray, chess_move_t *moves,
                            uint16_t count)
{
    const int file = (int)CHESS_FILE_OF(from);
    const int rank = (int)CHESS_RANK_OF(from);
    int ray;
    for (ray = first_ray; ray <= last_ray; ++ray) {
        int f = file + ray_df[ray];
        int r = rank + ray_dr[ray];
        while (on_board(f, r)) {
            const uint8_t target = position->board[CHESS_SQUARE(f, r)];
            if (target != CHESS_EMPTY) {
                if (CHESS_COLOR_OF(target) != position->side)
                    count = push(moves, count, from, CHESS_SQUARE(f, r), 0U);
                break;
            }
            count = push(moves, count, from, CHESS_SQUARE(f, r), 0U);
            f += ray_df[ray];
            r += ray_dr[ray];
        }
    }
    return count;
}

static uint16_t castle_moves(const chess_position_t *position,
                             chess_move_t *moves, uint16_t count)
{
    const uint8_t side = position->side;
    const uint8_t enemy = (uint8_t)(side ^ 1U);
    const uint8_t rank = side == CHESS_WHITE ? 0U : 7U;
    const uint8_t king_square = CHESS_SQUARE(4U, rank);
    const uint8_t rook = CHESS_PIECE(side, CHESS_ROOK);
    const uint8_t short_right = side == CHESS_WHITE ? CHESS_CASTLE_WK
                                                    : CHESS_CASTLE_BK;
    const uint8_t long_right = side == CHESS_WHITE ? CHESS_CASTLE_WQ
                                                   : CHESS_CASTLE_BQ;
    const uint8_t *board = position->board;
    if (board[king_square] != CHESS_PIECE(side, CHESS_KING) ||
        (position->castling & (short_right | long_right)) == 0U ||
        chess_attacked(position, king_square, enemy))
        return count;
    if ((position->castling & short_right) != 0U &&
        board[CHESS_SQUARE(7U, rank)] == rook &&
        board[CHESS_SQUARE(5U, rank)] == CHESS_EMPTY &&
        board[CHESS_SQUARE(6U, rank)] == CHESS_EMPTY &&
        !chess_attacked(position, CHESS_SQUARE(5U, rank), enemy) &&
        !chess_attacked(position, CHESS_SQUARE(6U, rank), enemy))
        count = push(moves, count, king_square, CHESS_SQUARE(6U, rank), 0U);
    if ((position->castling & long_right) != 0U &&
        board[CHESS_SQUARE(0U, rank)] == rook &&
        board[CHESS_SQUARE(1U, rank)] == CHESS_EMPTY &&
        board[CHESS_SQUARE(2U, rank)] == CHESS_EMPTY &&
        board[CHESS_SQUARE(3U, rank)] == CHESS_EMPTY &&
        !chess_attacked(position, CHESS_SQUARE(3U, rank), enemy) &&
        !chess_attacked(position, CHESS_SQUARE(2U, rank), enemy))
        count = push(moves, count, king_square, CHESS_SQUARE(2U, rank), 0U);
    return count;
}

static uint16_t pseudo_moves(const chess_position_t *position,
                             chess_move_t *moves)
{
    uint16_t count = 0U;
    uint8_t square;
    for (square = 0U; square < 64U; ++square) {
        const uint8_t piece = position->board[square];
        if (piece == CHESS_EMPTY || CHESS_COLOR_OF(piece) != position->side)
            continue;
        switch (CHESS_TYPE_OF(piece)) {
        case CHESS_PAWN:
            count = pawn_moves(position, square, moves, count);
            break;
        case CHESS_KNIGHT:
            count = step_moves(position, square, knight_df, knight_dr,
                               moves, count);
            break;
        case CHESS_BISHOP:
            count = slide_moves(position, square, 0, 3, moves, count);
            break;
        case CHESS_ROOK:
            count = slide_moves(position, square, 4, 7, moves, count);
            break;
        case CHESS_QUEEN:
            count = slide_moves(position, square, 0, 7, moves, count);
            break;
        case CHESS_KING:
            count = step_moves(position, square, king_df, king_dr,
                               moves, count);
            count = castle_moves(position, moves, count);
            break;
        default:
            break;
        }
    }
    return count;
}

uint16_t chess_legal_moves(const chess_position_t *position,
                           chess_move_t *moves)
{
    chess_position_t trial;
    const uint16_t pseudo_count = pseudo_moves(position, moves);
    const uint8_t side = position->side;
    uint16_t legal_count = 0U;
    uint16_t index;
    for (index = 0U; index < pseudo_count; ++index) {
        const chess_move_t move = moves[index];
        chess_copy(&trial, position);
        chess_make_move(&trial, move);
        if (!chess_attacked(&trial, trial.king[side], (uint8_t)(side ^ 1U)))
            moves[legal_count++] = move;
    }
    return legal_count;
}

/* Castling rights that survive a move touching each square. */
static uint8_t castle_mask(uint8_t square)
{
    switch (square) {
    case 0U: return (uint8_t)~CHESS_CASTLE_WQ & 15U;                  /* a1 */
    case 4U: return (uint8_t)~(CHESS_CASTLE_WK | CHESS_CASTLE_WQ) & 15U; /* e1 */
    case 7U: return (uint8_t)~CHESS_CASTLE_WK & 15U;                  /* h1 */
    case 56U: return (uint8_t)~CHESS_CASTLE_BQ & 15U;                 /* a8 */
    case 60U: return (uint8_t)~(CHESS_CASTLE_BK | CHESS_CASTLE_BQ) & 15U; /* e8 */
    case 63U: return (uint8_t)~CHESS_CASTLE_BK & 15U;                 /* h8 */
    default: return 15U;
    }
}

void chess_make_move(chess_position_t *position, chess_move_t move)
{
    const uint8_t from = CHESS_MOVE_FROM(move);
    const uint8_t to = CHESS_MOVE_TO(move);
    const uint8_t promo = CHESS_MOVE_PROMO(move);
    const uint8_t side = position->side;
    const uint8_t piece = position->board[from];
    const uint8_t type = CHESS_TYPE_OF(piece);
    bool capture = position->board[to] != CHESS_EMPTY;

    if (type == CHESS_PAWN && to == position->ep &&
        CHESS_FILE_OF(from) != CHESS_FILE_OF(to) && !capture) {
        /* En passant: the captured pawn sits beside the moving pawn. */
        position->board[CHESS_SQUARE(CHESS_FILE_OF(to),
                                     CHESS_RANK_OF(from))] = CHESS_EMPTY;
        capture = true;
    }
    position->board[to] = promo != 0U ? CHESS_PIECE(side, promo) : piece;
    position->board[from] = CHESS_EMPTY;

    if (type == CHESS_KING) {
        position->king[side] = to;
        if (CHESS_FILE_OF(from) == 4U && CHESS_FILE_OF(to) == 6U) {
            position->board[to + 1U] = CHESS_EMPTY;          /* h-file rook */
            position->board[to - 1U] = CHESS_PIECE(side, CHESS_ROOK);
        } else if (CHESS_FILE_OF(from) == 4U && CHESS_FILE_OF(to) == 2U) {
            position->board[to - 2U] = CHESS_EMPTY;          /* a-file rook */
            position->board[to + 1U] = CHESS_PIECE(side, CHESS_ROOK);
        }
    }
    position->castling &= (uint8_t)(castle_mask(from) & castle_mask(to));

    position->ep = CHESS_NO_SQUARE;
    if (type == CHESS_PAWN &&
        (from > to ? from - to : to - from) == 16U) {
        /* Record the en passant square only when an enemy pawn could take,
         * so identical positions compare equal for repetition. */
        const uint8_t enemy_pawn = CHESS_PIECE(side ^ 1U, CHESS_PAWN);
        const uint8_t file = CHESS_FILE_OF(to);
        if ((file > 0U && position->board[to - 1U] == enemy_pawn) ||
            (file < 7U && position->board[to + 1U] == enemy_pawn))
            position->ep = (uint8_t)((from + to) / 2U);
    }

    if (type == CHESS_PAWN || capture) position->halfmove = 0U;
    else if (position->halfmove < 255U) ++position->halfmove;
    if (side == CHESS_BLACK && position->fullmove < 0xFFFFU)
        ++position->fullmove;
    position->side = (uint8_t)(side ^ 1U);
}

bool chess_insufficient_material(const chess_position_t *position)
{
    uint8_t knights = 0U;
    uint8_t light_bishops = 0U;
    uint8_t dark_bishops = 0U;
    uint8_t square;
    for (square = 0U; square < 64U; ++square) {
        const uint8_t type = CHESS_TYPE_OF(position->board[square]);
        if (type == CHESS_PAWN || type == CHESS_ROOK || type == CHESS_QUEEN)
            return false;
        if (type == CHESS_KNIGHT) ++knights;
        if (type == CHESS_BISHOP) {
            if (((CHESS_FILE_OF(square) + CHESS_RANK_OF(square)) & 1U) != 0U)
                ++light_bishops;
            else
                ++dark_bishops;
        }
    }
    if ((unsigned int)knights + light_bishops + dark_bishops <= 1U)
        return true;
    return knights == 0U && (light_bishops == 0U || dark_bishops == 0U);
}

void chess_pack(const chess_position_t *position,
                uint8_t packed[CHESS_PACKED_SIZE])
{
    uint8_t index;
    for (index = 0U; index < 32U; ++index)
        packed[index] = (uint8_t)((position->board[index * 2U] << 4) |
                                  (position->board[index * 2U + 1U] & 15U));
    packed[32] = (uint8_t)((position->side & 1U) |
                           ((position->castling & 15U) << 1));
    packed[33] = position->ep < 64U ? position->ep : 255U;
    packed[34] = position->halfmove;
    packed[35] = (uint8_t)(position->fullmove & 0xFFU);
    packed[36] = (uint8_t)(position->fullmove >> 8);
}

bool chess_unpack(chess_position_t *position,
                  const uint8_t packed[CHESS_PACKED_SIZE])
{
    chess_position_t result;
    uint8_t kings[2] = {0U, 0U};
    uint8_t index;
    uint8_t castling;
    uint8_t ep;
    result.king[0] = 0U;
    result.king[1] = 0U;
    for (index = 0U; index < 64U; ++index) {
        const uint8_t byte = packed[index / 2U];
        const uint8_t piece = (index & 1U) == 0U ? (uint8_t)(byte >> 4)
                                                 : (uint8_t)(byte & 15U);
        const uint8_t type = CHESS_TYPE_OF(piece);
        if (piece != CHESS_EMPTY && (type == 0U || type == 7U)) return false;
        if (type == CHESS_PAWN &&
            (CHESS_RANK_OF(index) == 0U || CHESS_RANK_OF(index) == 7U))
            return false;
        if (type == CHESS_KING) {
            const uint8_t color = CHESS_COLOR_OF(piece);
            if (kings[color]++ != 0U) return false;
            result.king[color] = index;
        }
        result.board[index] = piece;
    }
    if (kings[0] != 1U || kings[1] != 1U || (packed[32] & 0xE0U) != 0U)
        return false;
    result.side = (uint8_t)(packed[32] & 1U);

    /* Keep only castling rights whose king and rook are still at home. */
    castling = (uint8_t)((packed[32] >> 1) & 15U);
    if (result.board[4] != CHESS_PIECE(CHESS_WHITE, CHESS_KING))
        castling &= (uint8_t)~(CHESS_CASTLE_WK | CHESS_CASTLE_WQ);
    if (result.board[7] != CHESS_PIECE(CHESS_WHITE, CHESS_ROOK))
        castling &= (uint8_t)~CHESS_CASTLE_WK;
    if (result.board[0] != CHESS_PIECE(CHESS_WHITE, CHESS_ROOK))
        castling &= (uint8_t)~CHESS_CASTLE_WQ;
    if (result.board[60] != CHESS_PIECE(CHESS_BLACK, CHESS_KING))
        castling &= (uint8_t)~(CHESS_CASTLE_BK | CHESS_CASTLE_BQ);
    if (result.board[63] != CHESS_PIECE(CHESS_BLACK, CHESS_ROOK))
        castling &= (uint8_t)~CHESS_CASTLE_BK;
    if (result.board[56] != CHESS_PIECE(CHESS_BLACK, CHESS_ROOK))
        castling &= (uint8_t)~CHESS_CASTLE_BQ;
    result.castling = castling;

    /* An en passant square must sit behind an enemy pawn that just moved
     * two squares, with a pawn of the side to move beside it (the same rule
     * chess_make_move uses). Anything else is dropped. */
    ep = packed[33];
    result.ep = CHESS_NO_SQUARE;
    if (ep < 64U) {
        const uint8_t expected_rank = result.side == CHESS_WHITE ? 5U : 2U;
        const uint8_t own_pawn = CHESS_PIECE(result.side, CHESS_PAWN);
        if (CHESS_RANK_OF(ep) == expected_rank &&
            result.board[ep] == CHESS_EMPTY) {
            const uint8_t pawn_square = result.side == CHESS_WHITE
                ? (uint8_t)(ep - 8U) : (uint8_t)(ep + 8U);
            const uint8_t file = CHESS_FILE_OF(ep);
            if (result.board[pawn_square] ==
                    CHESS_PIECE(result.side ^ 1U, CHESS_PAWN) &&
                ((file > 0U && result.board[pawn_square - 1U] == own_pawn) ||
                 (file < 7U && result.board[pawn_square + 1U] == own_pawn)))
                result.ep = ep;
        }
    }
    result.halfmove = packed[34];
    result.fullmove = (uint16_t)(packed[35] | ((uint16_t)packed[36] << 8));
    if (result.fullmove == 0U) result.fullmove = 1U;

    /* The side that just moved may not be left in check. */
    if (chess_attacked(&result, result.king[result.side ^ 1U], result.side))
        return false;
    chess_copy(position, &result);
    return true;
}

bool chess_same_key(const uint8_t a[CHESS_PACKED_SIZE],
                    const uint8_t b[CHESS_PACKED_SIZE])
{
    uint8_t index;
    for (index = 0U; index < CHESS_PACKED_KEY_SIZE; ++index)
        if (a[index] != b[index]) return false;
    return true;
}

static uint8_t put_char(char *out, uint8_t length, uint8_t capacity, char c)
{
    if ((uint8_t)(length + 1U) < capacity) out[length++] = c;
    return length;
}

static char piece_letter(uint8_t type)
{
    static const char letters[8] = {'?', 'P', 'N', 'B', 'R', 'Q', 'K', '?'};
    return letters[type & 7U];
}

uint8_t chess_move_san(const chess_position_t *position, chess_move_t move,
                       const chess_move_t *legal, uint16_t legal_count,
                       chess_move_t *scratch, char *out, uint8_t capacity)
{
    const uint8_t from = CHESS_MOVE_FROM(move);
    const uint8_t to = CHESS_MOVE_TO(move);
    const uint8_t promo = CHESS_MOVE_PROMO(move);
    const uint8_t type = CHESS_TYPE_OF(position->board[from]);
    chess_position_t next;
    uint8_t length = 0U;
    if (capacity == 0U) return 0U;

    if (type == CHESS_KING && CHESS_FILE_OF(from) == 4U &&
        (CHESS_FILE_OF(to) == 6U || CHESS_FILE_OF(to) == 2U)) {
        length = put_char(out, length, capacity, 'O');
        length = put_char(out, length, capacity, '-');
        length = put_char(out, length, capacity, 'O');
        if (CHESS_FILE_OF(to) == 2U) {
            length = put_char(out, length, capacity, '-');
            length = put_char(out, length, capacity, 'O');
        }
    } else {
        const bool capture = position->board[to] != CHESS_EMPTY ||
            (type == CHESS_PAWN && CHESS_FILE_OF(from) != CHESS_FILE_OF(to));
        if (type != CHESS_PAWN) {
            bool ambiguous = false;
            bool same_file = false;
            bool same_rank = false;
            uint16_t index;
            length = put_char(out, length, capacity, piece_letter(type));
            for (index = 0U; index < legal_count; ++index) {
                const uint8_t other = CHESS_MOVE_FROM(legal[index]);
                if (CHESS_MOVE_TO(legal[index]) != to || other == from ||
                    CHESS_TYPE_OF(position->board[other]) != type)
                    continue;
                ambiguous = true;
                if (CHESS_FILE_OF(other) == CHESS_FILE_OF(from))
                    same_file = true;
                if (CHESS_RANK_OF(other) == CHESS_RANK_OF(from))
                    same_rank = true;
            }
            if (ambiguous && (!same_file || same_rank))
                length = put_char(out, length, capacity,
                                  (char)('a' + CHESS_FILE_OF(from)));
            if (ambiguous && same_file)
                length = put_char(out, length, capacity,
                                  (char)('1' + CHESS_RANK_OF(from)));
        } else if (capture) {
            length = put_char(out, length, capacity,
                              (char)('a' + CHESS_FILE_OF(from)));
        }
        if (capture) length = put_char(out, length, capacity, 'x');
        length = put_char(out, length, capacity,
                          (char)('a' + CHESS_FILE_OF(to)));
        length = put_char(out, length, capacity,
                          (char)('1' + CHESS_RANK_OF(to)));
        if (promo != 0U) {
            length = put_char(out, length, capacity, '=');
            length = put_char(out, length, capacity, piece_letter(promo));
        }
    }

    chess_copy(&next, position);
    chess_make_move(&next, move);
    if (chess_in_check(&next))
        length = put_char(out, length, capacity,
                          chess_legal_moves(&next, scratch) == 0U ? '#' : '+');
    out[length] = '\0';
    return length;
}

uint8_t chess_move_uci(chess_move_t move, char out[6])
{
    const uint8_t from = CHESS_MOVE_FROM(move);
    const uint8_t to = CHESS_MOVE_TO(move);
    const uint8_t promo = CHESS_MOVE_PROMO(move);
    static const char promo_letters[8] = {0, 0, 'n', 'b', 'r', 'q', 0, 0};
    uint8_t length = 4U;
    out[0] = (char)('a' + CHESS_FILE_OF(from));
    out[1] = (char)('1' + CHESS_RANK_OF(from));
    out[2] = (char)('a' + CHESS_FILE_OF(to));
    out[3] = (char)('1' + CHESS_RANK_OF(to));
    if (promo_letters[promo] != 0) out[length++] = promo_letters[promo];
    out[length] = '\0';
    return length;
}

chess_move_t chess_parse_uci(const char *text, const chess_move_t *legal,
                             uint16_t legal_count)
{
    uint8_t from;
    uint8_t to;
    uint8_t promo = 0U;
    uint16_t index;
    if (text == 0 || text[0] < 'a' || text[0] > 'h' || text[1] < '1' ||
        text[1] > '8' || text[2] < 'a' || text[2] > 'h' || text[3] < '1' ||
        text[3] > '8')
        return CHESS_NO_MOVE;
    from = CHESS_SQUARE((uint8_t)(text[0] - 'a'), (uint8_t)(text[1] - '1'));
    to = CHESS_SQUARE((uint8_t)(text[2] - 'a'), (uint8_t)(text[3] - '1'));
    switch (text[4]) {
    case 'q': promo = CHESS_QUEEN; break;
    case 'r': promo = CHESS_ROOK; break;
    case 'b': promo = CHESS_BISHOP; break;
    case 'n': promo = CHESS_KNIGHT; break;
    case '\0': break;
    default: return CHESS_NO_MOVE;
    }
    for (index = 0U; index < legal_count; ++index)
        if (legal[index] == CHESS_MOVE(from, to, promo)) return legal[index];
    return CHESS_NO_MOVE;
}
