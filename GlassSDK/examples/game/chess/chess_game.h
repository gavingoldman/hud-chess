/* Game record on top of chess_rules: legal-move cache, game result,
 * undo history and threefold-repetition detection. No UI code here. */
#ifndef CHESS_GAME_H
#define CHESS_GAME_H

#include "chess_rules.h"

/* 300 plies (150 moves) of undo/repetition history: 300 x 48 B = 14.4 KB of
 * static RAM. When it fills up the oldest entry is dropped; repetition only
 * ever needs the last 100 plies (the fifty-move window). */
#define CHESS_HISTORY_MAX 300U
#define CHESS_SAN_MAX 8U

typedef struct {
    uint8_t packed[CHESS_PACKED_SIZE]; /* position after the move */
    char san[CHESS_SAN_MAX];           /* move that led here, "" for the start */
    chess_move_t move;                 /* CHESS_NO_MOVE for the start entry */
} chess_history_entry_t;

typedef struct {
    chess_position_t position;
    chess_move_t legal[CHESS_MAX_MOVES];
    chess_move_t scratch[CHESS_MAX_MOVES];
    uint16_t legal_count;
    uint16_t history_count;
    chess_result_t result;
    uint8_t winner; /* CHESS_WHITE / CHESS_BLACK after checkmate */
    bool in_check;
    chess_history_entry_t history[CHESS_HISTORY_MAX];
} chess_game_t;

void chess_game_new(chess_game_t *game);
/* Start from a packed position (Phase 2: the phone sends the live board).
 * Returns false and leaves the game unchanged if the position is invalid. */
bool chess_game_load(chess_game_t *game, const uint8_t packed[CHESS_PACKED_SIZE]);
/* Play `move` if it is legal in the current position. */
bool chess_game_play(chess_game_t *game, chess_move_t move);
/* Take back the last ply. Returns false at the start of the record. */
bool chess_game_undo(chess_game_t *game);
bool chess_game_over(const chess_game_t *game);

/* Last move played, or NULL before the first move. */
const chess_history_entry_t *chess_game_last(const chess_game_t *game);
/* Move number and mover of the last move, e.g. 12 and CHESS_BLACK for
 * "12... Nf6". Valid only when chess_game_last() is not NULL. */
uint16_t chess_game_last_number(const chess_game_t *game, uint8_t *mover);

#endif
