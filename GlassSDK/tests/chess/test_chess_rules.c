/* Native tests for the HUD Chess rules: perft node counts on the standard
 * test positions, SAN, draw rules, packing and the game record.
 *
 * Build and run from GlassSDK/:
 *   cc -std=c11 -O2 -Wall -Wextra -Werror -fsanitize=address,undefined \
 *      -I examples/game/chess tests/chess/test_chess_rules.c -o /tmp/chess_rules
 *   /tmp/chess_rules          (add --deep for the slower depth-5 counts)
 */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../../examples/game/chess/chess_rules.c"
#include "../../examples/game/chess/chess_game.c"

static int failures;

#define CHECK(condition) do { \
    if (!(condition)) { \
        fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #condition); \
        ++failures; \
    } \
} while (0)

/* Test-only FEN reader. */
static int load_fen(chess_position_t *pos, const char *fen)
{
    int rank = 7, file = 0;
    const char *p = fen;
    memset(pos, 0, sizeof(*pos));
    pos->ep = CHESS_NO_SQUARE;
    for (; *p && *p != ' '; ++p) {
        if (*p == '/') { --rank; file = 0; continue; }
        if (*p >= '1' && *p <= '8') { file += *p - '0'; continue; }
        {
            const char *letters = "pnbrqk";
            const char *hit = strchr(letters, *p >= 'a' ? *p : *p - 'A' + 'a');
            uint8_t type, color;
            if (!hit || file > 7 || rank < 0) return 0;
            type = (uint8_t)(hit - letters + 1);
            color = (*p >= 'a') ? CHESS_BLACK : CHESS_WHITE;
            pos->board[CHESS_SQUARE(file, rank)] = CHESS_PIECE(color, type);
            if (type == CHESS_KING) pos->king[color] = CHESS_SQUARE(file, rank);
            ++file;
        }
    }
    if (*p++ != ' ') return 0;
    pos->side = *p == 'b' ? CHESS_BLACK : CHESS_WHITE;
    p += 2;
    for (; *p && *p != ' '; ++p) {
        if (*p == 'K') pos->castling |= CHESS_CASTLE_WK;
        if (*p == 'Q') pos->castling |= CHESS_CASTLE_WQ;
        if (*p == 'k') pos->castling |= CHESS_CASTLE_BK;
        if (*p == 'q') pos->castling |= CHESS_CASTLE_BQ;
    }
    ++p;
    if (*p != '-') {
        pos->ep = CHESS_SQUARE(p[0] - 'a', p[1] - '1');
        p += 2;
    } else {
        ++p;
    }
    {
        int halfmove = 0, fullmove = 1;
        if (sscanf(p, " %d %d", &halfmove, &fullmove) >= 1) {
            pos->halfmove = (uint8_t)halfmove;
            pos->fullmove = (uint16_t)fullmove;
        } else {
            pos->fullmove = 1;
        }
    }
    return 1;
}

static uint64_t packed_checks;

static uint64_t perft(const chess_position_t *pos, int depth)
{
    chess_move_t moves[CHESS_MAX_MOVES];
    uint16_t count = chess_legal_moves(pos, moves);
    uint64_t nodes = 0;
    uint16_t i;
    if (depth == 1) return count;
    for (i = 0; i < count; ++i) {
        chess_position_t next;
        chess_copy(&next, pos);
        chess_make_move(&next, moves[i]);
        if (depth == 2) {
            /* Round-trip every visited position through the 37-byte wire format. */
            uint8_t packed[CHESS_PACKED_SIZE];
            chess_position_t back;
            chess_pack(&next, packed);
            if (!chess_unpack(&back, packed) ||
                memcmp(back.board, next.board, 64) != 0 ||
                back.side != next.side || back.castling != next.castling ||
                back.ep != next.ep || back.halfmove != next.halfmove ||
                back.fullmove != next.fullmove ||
                back.king[0] != next.king[0] || back.king[1] != next.king[1]) {
                fprintf(stderr, "pack round trip failed\n");
                ++failures;
            }
            ++packed_checks;
        }
        nodes += perft(&next, depth - 1);
    }
    return nodes;
}

typedef struct {
    const char *name;
    const char *fen;
    uint64_t nodes[6]; /* depth 1..6, 0 = not checked */
} perft_case_t;

static const perft_case_t perft_cases[] = {
    {"start", "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1",
     {20, 400, 8902, 197281, 4865609, 0}},
    {"kiwipete", "r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1",
     {48, 2039, 97862, 4085603, 0, 0}},
    {"position 3", "8/2p5/3p4/KP5r/1R3p1k/8/4P1P1/8 w - - 0 1",
     {14, 191, 2812, 43238, 674624, 0}},
    {"position 4", "r3k2r/Pppp1ppp/1b3nbN/nP6/BBP1P3/q4N2/Pp1P2PP/R2Q1RK1 w kq - 0 1",
     {6, 264, 9467, 422333, 0, 0}},
    {"position 4 mirrored", "r2q1rk1/pP1p2pp/Q4n2/bbp1p3/Np6/1B3NBn/pPPP1PPP/R3K2R b KQ - 0 1",
     {6, 264, 9467, 422333, 0, 0}},
    {"position 5", "rnbq1k1r/pp1Pbppp/2p5/8/2B5/8/PPP1NnPP/RNBQK2R w KQ - 1 8",
     {44, 1486, 62379, 2103487, 0, 0}},
    {"position 6", "r4rk1/1pp1qppp/p1np1n2/2b1p1B1/2B1P1b1/P1NP1N2/1PP1QPPP/R4RK1 w - - 0 10",
     {46, 2079, 89890, 3894594, 0, 0}},
};

static void run_perft(int deep)
{
    size_t c;
    for (c = 0; c < sizeof(perft_cases) / sizeof(perft_cases[0]); ++c) {
        chess_position_t pos;
        int depth;
        CHECK(load_fen(&pos, perft_cases[c].fen));
        for (depth = 1; depth <= 6; ++depth) {
            uint64_t expected = perft_cases[c].nodes[depth - 1];
            uint64_t got;
            if (expected == 0) continue;
            if (!deep && expected > 500000) continue;
            got = perft(&pos, depth);
            printf("perft %-20s depth %d: %10llu %s\n", perft_cases[c].name, depth,
                   (unsigned long long)got, got == expected ? "ok" : "MISMATCH");
            if (got != expected) ++failures;
        }
    }
}

static chess_move_t uci(const chess_position_t *pos, const char *text)
{
    chess_move_t moves[CHESS_MAX_MOVES];
    uint16_t count = chess_legal_moves(pos, moves);
    return chess_parse_uci(text, moves, count);
}

static void check_san(const char *fen, const char *move_text, const char *expected)
{
    chess_position_t pos;
    chess_move_t moves[CHESS_MAX_MOVES], scratch[CHESS_MAX_MOVES];
    uint16_t count;
    chess_move_t move;
    char san[16];
    CHECK(load_fen(&pos, fen));
    count = chess_legal_moves(&pos, moves);
    move = chess_parse_uci(move_text, moves, count);
    CHECK(move != CHESS_NO_MOVE);
    if (move == CHESS_NO_MOVE) return;
    chess_move_san(&pos, move, moves, count, scratch, san, (uint8_t)sizeof(san));
    if (strcmp(san, expected) != 0) {
        fprintf(stderr, "SAN for %s in %s: got %s, expected %s\n",
                move_text, fen, san, expected);
        ++failures;
    }
}

static void test_san(void)
{
    const char *start = "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1";
    check_san(start, "e2e4", "e4");
    check_san(start, "g1f3", "Nf3");
    check_san("4k3/8/8/8/8/5N2/8/1N2K3 w - - 0 1", "b1d2", "Nbd2");
    check_san("4k3/8/8/8/8/5N2/8/1N2K3 w - - 0 1", "f3d2", "Nfd2");
    check_san("4k3/8/8/R7/8/8/8/R3K3 w - - 0 1", "a1a3", "R1a3");
    check_san("4k3/8/8/R7/8/8/8/R3K3 w - - 0 1", "a5a3", "R5a3");
    check_san("4k3/8/8/8/8/Q7/8/Q1Q1K3 w - - 0 1", "a1b2", "Qa1b2");
    check_san("4k3/8/8/8/8/Q7/8/Q1Q1K3 w - - 0 1", "a3b2", "Q3b2");
    check_san("4k3/8/8/8/8/Q7/8/Q1Q1K3 w - - 0 1", "c1b2", "Qcb2");
    check_san("3r3k/4P3/8/8/8/8/8/4K3 w - - 0 1", "e7d8q", "exd8=Q+");
    check_san("3r3k/4P3/8/8/8/8/8/4K3 w - - 0 1", "e7e8n", "e8=N");
    check_san("3r3k/4P3/8/8/8/8/8/4K3 w - - 0 1", "e7e8r", "e8=R+");
    check_san("4k3/8/8/3pP3/8/8/8/4K3 w - d6 0 1", "e5d6", "exd6");
    check_san("r3k2r/8/8/8/8/8/8/R3K2R w KQkq - 0 1", "e1g1", "O-O");
    check_san("r3k2r/8/8/8/8/8/8/R3K2R w KQkq - 0 1", "e1c1", "O-O-O");
    check_san("r3k2r/8/8/8/8/8/8/R3K2R b KQkq - 0 1", "e8c8", "O-O-O");
    check_san("rnbqkbnr/pppp1ppp/8/4p3/6P1/5P2/PPPPP2P/RNBQKBNR b KQkq g3 0 2", "d8h4", "Qh4#");
    check_san("6k1/5ppp/8/8/8/8/8/R5K1 w - - 0 1", "a1a8", "Ra8#");
    check_san("4k3/8/8/8/8/8/8/R3K2R w KQ - 0 1", "e1g1", "O-O");
    check_san("5k2/8/8/8/8/8/8/4K2R w K - 0 1", "e1g1", "O-O+");
}

static void test_rules(void)
{
    chess_position_t pos;
    chess_move_t moves[CHESS_MAX_MOVES];

    /* Castling through or out of check is illegal. */
    CHECK(load_fen(&pos, "4k3/8/8/8/8/8/5r2/R3K2R w KQ - 0 1"));
    CHECK(uci(&pos, "e1g1") == CHESS_NO_MOVE); /* the f2 rook attacks f1 */
    CHECK(uci(&pos, "e1c1") != CHESS_NO_MOVE);
    CHECK(load_fen(&pos, "4k3/8/8/8/8/8/4r3/R3K2R w KQ - 0 1"));
    CHECK(uci(&pos, "e1g1") == CHESS_NO_MOVE); /* in check */
    CHECK(uci(&pos, "e1c1") == CHESS_NO_MOVE);
    /* Queenside: b1 may be attacked, c1/d1 may not. */
    CHECK(load_fen(&pos, "4k3/8/8/8/8/8/1r6/R3K3 w Q - 0 1"));
    CHECK(uci(&pos, "e1c1") != CHESS_NO_MOVE);
    CHECK(load_fen(&pos, "4k3/8/8/8/8/8/2r5/R3K3 w Q - 0 1"));
    CHECK(uci(&pos, "e1c1") == CHESS_NO_MOVE);

    /* En passant that would expose the king along the rank is illegal. */
    CHECK(load_fen(&pos, "8/8/8/K2pP2r/8/8/8/7k w - d6 0 1"));
    CHECK(uci(&pos, "e5d6") == CHESS_NO_MOVE);
    CHECK(load_fen(&pos, "8/8/8/3pP3/8/8/8/K6k w - d6 0 1"));
    CHECK(uci(&pos, "e5d6") != CHESS_NO_MOVE);
    {
        chess_move_t move = uci(&pos, "e5d6");
        chess_make_move(&pos, move);
        CHECK(pos.board[CHESS_SQUARE(3, 4)] == CHESS_EMPTY); /* d5 pawn removed */
        CHECK(pos.board[CHESS_SQUARE(3, 5)] == CHESS_PIECE(CHESS_WHITE, CHESS_PAWN));
    }

    /* A double push only records en passant when a capture is possible. */
    chess_setup_start(&pos);
    chess_make_move(&pos, uci(&pos, "e2e4"));
    CHECK(pos.ep == CHESS_NO_SQUARE);
    CHECK(load_fen(&pos, "4k3/8/8/8/3p4/8/4P3/4K3 w - - 0 1"));
    chess_make_move(&pos, uci(&pos, "e2e4"));
    CHECK(pos.ep == CHESS_SQUARE(4, 2));

    /* Checkmate and stalemate positions. */
    CHECK(load_fen(&pos, "rnb1kbnr/pppp1ppp/8/4p3/6Pq/5P2/PPPPP2P/RNBQKBNR w KQkq - 1 3"));
    CHECK(chess_in_check(&pos) && chess_legal_moves(&pos, moves) == 0);
    CHECK(load_fen(&pos, "7k/5Q2/6K1/8/8/8/8/8 b - - 0 1"));
    CHECK(!chess_in_check(&pos) && chess_legal_moves(&pos, moves) == 0);

    /* Promotion choices and the rook moving when the king castles. */
    CHECK(load_fen(&pos, "8/P6k/8/8/8/8/8/K7 w - - 0 1"));
    CHECK(chess_legal_moves(&pos, moves) == 4 + 3);
    CHECK(load_fen(&pos, "r3k2r/8/8/8/8/8/8/R3K2R w KQkq - 0 1"));
    chess_make_move(&pos, uci(&pos, "e1c1"));
    CHECK(pos.board[CHESS_SQUARE(3, 0)] == CHESS_PIECE(CHESS_WHITE, CHESS_ROOK));
    CHECK(pos.board[CHESS_SQUARE(0, 0)] == CHESS_EMPTY);
    CHECK((pos.castling & (CHESS_CASTLE_WK | CHESS_CASTLE_WQ)) == 0);
    CHECK((pos.castling & (CHESS_CASTLE_BK | CHESS_CASTLE_BQ)) ==
          (CHESS_CASTLE_BK | CHESS_CASTLE_BQ));
    /* Capturing a rook on its home square removes that castling right. */
    CHECK(load_fen(&pos, "r3k2r/8/8/8/8/8/8/R3K2R w KQkq - 0 1"));
    chess_make_move(&pos, uci(&pos, "a1a8"));
    CHECK((pos.castling & CHESS_CASTLE_BQ) == 0 && (pos.castling & CHESS_CASTLE_WQ) == 0);
    CHECK((pos.castling & CHESS_CASTLE_BK) != 0);

    /* Insufficient material. */
    CHECK(load_fen(&pos, "8/8/8/8/8/8/8/K6k w - - 0 1") && chess_insufficient_material(&pos));
    CHECK(load_fen(&pos, "8/8/8/8/8/8/8/KB5k w - - 0 1") && chess_insufficient_material(&pos));
    CHECK(load_fen(&pos, "8/8/8/8/8/8/8/KN5k w - - 0 1") && chess_insufficient_material(&pos));
    CHECK(load_fen(&pos, "8/8/8/8/8/8/8/KB3b1k w - - 0 1") && chess_insufficient_material(&pos));
    CHECK(load_fen(&pos, "8/8/8/8/8/8/8/KB4bk w - - 0 1") && !chess_insufficient_material(&pos));
    CHECK(load_fen(&pos, "8/8/8/8/8/8/8/KNN4k w - - 0 1") && !chess_insufficient_material(&pos));
    CHECK(load_fen(&pos, "8/8/8/8/8/8/P7/K6k w - - 0 1") && !chess_insufficient_material(&pos));

    /* UCI text. */
    {
        char text[6];
        chess_move_uci(CHESS_MOVE(CHESS_SQUARE(4, 6), CHESS_SQUARE(4, 7), CHESS_QUEEN), text);
        CHECK(strcmp(text, "e7e8q") == 0);
        chess_move_uci(CHESS_MOVE(CHESS_SQUARE(6, 0), CHESS_SQUARE(5, 2), 0), text);
        CHECK(strcmp(text, "g1f3") == 0);
    }
}

static void test_unpack_rejects(void)
{
    chess_position_t pos, out;
    uint8_t packed[CHESS_PACKED_SIZE];
    chess_setup_start(&pos);
    chess_pack(&pos, packed);
    CHECK(packed[0] == ((CHESS_PIECE(CHESS_WHITE, CHESS_ROOK) << 4) |
                        CHESS_PIECE(CHESS_WHITE, CHESS_KNIGHT)));
    CHECK(packed[32] == (0 | (15 << 1)) && packed[33] == 255);
    CHECK(packed[35] == 1 && packed[36] == 0);
    CHECK(chess_unpack(&out, packed));

    packed[0] = 0x7F; /* piece codes 7 and 15 do not exist */
    CHECK(!chess_unpack(&out, packed));
    chess_pack(&pos, packed);
    packed[28] = (uint8_t)((CHESS_PIECE(CHESS_BLACK, CHESS_PAWN) << 4) | (packed[28] & 15)); /* pawn on a8 */
    CHECK(!chess_unpack(&out, packed));
    chess_pack(&pos, packed);
    packed[2] = (uint8_t)((packed[2] & 0xF0) | CHESS_PIECE(CHESS_WHITE, CHESS_KING)); /* 2nd white king on f1 */
    CHECK(!chess_unpack(&out, packed));
    /* Side not to move in check: black to move while White's king is attacked. */
    CHECK(load_fen(&pos, "4k3/8/8/8/8/8/4q3/4K3 b - - 0 1"));
    chess_pack(&pos, packed);
    CHECK(!chess_unpack(&out, packed));
    /* Inconsistent castling rights are cleared rather than trusted. */
    CHECK(load_fen(&pos, "4k3/8/8/8/8/8/8/4K3 w KQkq - 0 1"));
    chess_pack(&pos, packed);
    CHECK(chess_unpack(&out, packed) && out.castling == 0);
}

static void play_uci(chess_game_t *game, const char *text)
{
    chess_move_t move = chess_parse_uci(text, game->legal, game->legal_count);
    CHECK(move != CHESS_NO_MOVE);
    CHECK(chess_game_play(game, move));
}

static chess_game_t game; /* large: keep off the stack */

static void test_game(void)
{
    uint8_t mover;
    chess_game_new(&game);
    CHECK(game.legal_count == 20 && game.result == CHESS_RESULT_ONGOING);
    CHECK(chess_game_last(&game) == NULL);

    /* Fool's mate. */
    play_uci(&game, "f2f3"); play_uci(&game, "e7e5");
    play_uci(&game, "g2g4"); play_uci(&game, "d8h4");
    CHECK(game.result == CHESS_RESULT_CHECKMATE && game.winner == CHESS_BLACK);
    CHECK(strcmp(chess_game_last(&game)->san, "Qh4#") == 0);
    CHECK(chess_game_last_number(&game, &mover) == 2 && mover == CHESS_BLACK);
    CHECK(!chess_game_play(&game, game.legal_count ? game.legal[0] : 0));
    CHECK(chess_game_undo(&game));
    CHECK(game.result == CHESS_RESULT_ONGOING && game.position.side == CHESS_BLACK);
    CHECK(chess_game_last_number(&game, &mover) == 2 && mover == CHESS_WHITE);
    CHECK(strcmp(chess_game_last(&game)->san, "g4") == 0);

    /* Threefold repetition by knight shuffles. */
    chess_game_new(&game);
    play_uci(&game, "g1f3"); play_uci(&game, "g8f6");
    play_uci(&game, "f3g1"); play_uci(&game, "f6g8");
    CHECK(game.result == CHESS_RESULT_ONGOING); /* second occurrence */
    play_uci(&game, "g1f3"); play_uci(&game, "g8f6");
    play_uci(&game, "f3g1");
    CHECK(game.result == CHESS_RESULT_ONGOING);
    play_uci(&game, "f6g8");
    CHECK(game.result == CHESS_RESULT_REPETITION);
    CHECK(chess_game_undo(&game) && game.result == CHESS_RESULT_ONGOING);

    /* Fifty-move rule. */
    {
        chess_position_t pos;
        uint8_t packed[CHESS_PACKED_SIZE];
        CHECK(load_fen(&pos, "4k3/8/8/8/8/8/8/R3K3 w - - 99 80"));
        chess_pack(&pos, packed);
        CHECK(chess_game_load(&game, packed));
        CHECK(game.result == CHESS_RESULT_ONGOING);
        play_uci(&game, "a1a2");
        CHECK(game.result == CHESS_RESULT_FIFTY_MOVES);
        /* Checkmate on the hundredth ply beats the fifty-move rule. */
        CHECK(load_fen(&pos, "6k1/5ppp/8/8/8/8/8/R5K1 w - - 99 80"));
        chess_pack(&pos, packed);
        CHECK(chess_game_load(&game, packed));
        play_uci(&game, "a1a8");
        CHECK(game.result == CHESS_RESULT_CHECKMATE && game.winner == CHESS_WHITE);
    }

    /* Insufficient material after a capture, and stalemate. */
    {
        chess_position_t pos;
        uint8_t packed[CHESS_PACKED_SIZE];
        CHECK(load_fen(&pos, "4k3/8/8/8/8/8/3r4/4K3 w - - 0 1"));
        chess_pack(&pos, packed);
        CHECK(chess_game_load(&game, packed));
        play_uci(&game, "e1d2");
        CHECK(game.result == CHESS_RESULT_INSUFFICIENT);
        CHECK(load_fen(&pos, "7k/5K2/8/8/6Q1/8/8/8 w - - 0 1"));
        chess_pack(&pos, packed);
        CHECK(chess_game_load(&game, packed));
        play_uci(&game, "g4g6");
        CHECK(game.result == CHESS_RESULT_STALEMATE);
    }

    /* A long game keeps working after the history buffer wraps. */
    {
        int i;
        chess_game_new(&game);
        for (i = 0; i < 400 && !chess_game_over(&game); ++i) {
            /* Any legal sequence; it stops at the first mate or draw. */
            CHECK(chess_game_play(&game, game.legal[(unsigned)i % game.legal_count]));
        }
        CHECK(game.history_count <= CHESS_HISTORY_MAX);
        while (chess_game_undo(&game)) {}
        CHECK(game.history_count == 1);
    }
}

int main(int argc, char **argv)
{
    int deep = argc > 1 && strcmp(argv[1], "--deep") == 0;
    run_perft(deep);
    printf("pack/unpack round trips: %llu\n", (unsigned long long)packed_checks);
    test_san();
    test_rules();
    test_unpack_rejects();
    test_game();
    if (failures) {
        fprintf(stderr, "%d failure(s)\n", failures);
        return 1;
    }
    puts("chess rules: all tests passed");
    return 0;
}
