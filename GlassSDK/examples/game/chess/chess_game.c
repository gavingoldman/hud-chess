/* Game record: results, undo and repetition on top of chess_rules. */
#include "chess_game.h"

#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC optimize("no-tree-loop-distribute-patterns")
#endif

static void copy_entry(chess_history_entry_t *destination,
                       const chess_history_entry_t *source)
{
    uint8_t index;
    for (index = 0U; index < CHESS_PACKED_SIZE; ++index)
        destination->packed[index] = source->packed[index];
    for (index = 0U; index < CHESS_SAN_MAX; ++index)
        destination->san[index] = source->san[index];
    destination->move = source->move;
}

/* Count earlier occurrences of the current position. Only positions since the
 * last capture or pawn move can repeat, and the side to move must match, so
 * step back two plies at a time inside the halfmove window. */
static uint8_t repetitions(const chess_game_t *game)
{
    const chess_history_entry_t *current;
    uint16_t window = game->position.halfmove;
    uint16_t back = 2U;
    uint8_t count = 0U;
    if (game->history_count == 0U) return 0U;
    current = &game->history[game->history_count - 1U];
    while (back <= window && back < game->history_count) {
        if (chess_same_key(game->history[game->history_count - 1U - back].packed,
                           current->packed))
            ++count;
        back = (uint16_t)(back + 2U);
    }
    return count;
}

static void refresh(chess_game_t *game)
{
    game->legal_count = chess_legal_moves(&game->position, game->legal);
    game->in_check = chess_in_check(&game->position);
    game->winner = CHESS_WHITE;
    if (game->legal_count == 0U) {
        if (game->in_check) {
            game->result = CHESS_RESULT_CHECKMATE;
            game->winner = (uint8_t)(game->position.side ^ 1U);
        } else {
            game->result = CHESS_RESULT_STALEMATE;
        }
    } else if (chess_insufficient_material(&game->position)) {
        game->result = CHESS_RESULT_INSUFFICIENT;
    } else if (game->position.halfmove >= 100U) {
        game->result = CHESS_RESULT_FIFTY_MOVES;
    } else if (repetitions(game) >= 2U) {
        game->result = CHESS_RESULT_REPETITION; /* third occurrence */
    } else {
        game->result = CHESS_RESULT_ONGOING;
    }
}

static void start_record(chess_game_t *game)
{
    chess_history_entry_t *entry = &game->history[0];
    chess_pack(&game->position, entry->packed);
    entry->san[0] = '\0';
    entry->move = CHESS_NO_MOVE;
    game->history_count = 1U;
    refresh(game);
}

void chess_game_new(chess_game_t *game)
{
    chess_setup_start(&game->position);
    start_record(game);
}

bool chess_game_load(chess_game_t *game, const uint8_t packed[CHESS_PACKED_SIZE])
{
    chess_position_t position;
    if (!chess_unpack(&position, packed)) return false;
    chess_copy(&game->position, &position);
    start_record(game);
    return true;
}

bool chess_game_over(const chess_game_t *game)
{
    return game->result != CHESS_RESULT_ONGOING;
}

bool chess_game_play(chess_game_t *game, chess_move_t move)
{
    chess_history_entry_t *entry;
    uint16_t index;
    bool legal = false;
    if (chess_game_over(game)) return false;
    for (index = 0U; index < game->legal_count; ++index)
        if (game->legal[index] == move) legal = true;
    if (!legal) return false;

    if (game->history_count == CHESS_HISTORY_MAX) {
        /* Drop the oldest entry; it is far outside the repetition window. */
        for (index = 1U; index < CHESS_HISTORY_MAX; ++index)
            copy_entry(&game->history[index - 1U], &game->history[index]);
        --game->history_count;
    }
    entry = &game->history[game->history_count];
    (void)chess_move_san(&game->position, move, game->legal,
                         game->legal_count, game->scratch, entry->san,
                         CHESS_SAN_MAX);
    chess_make_move(&game->position, move);
    chess_pack(&game->position, entry->packed);
    entry->move = move;
    ++game->history_count;
    refresh(game);
    return true;
}

bool chess_game_undo(chess_game_t *game)
{
    chess_position_t position;
    if (game->history_count < 2U) return false;
    if (!chess_unpack(&position,
                      game->history[game->history_count - 2U].packed))
        return false;
    --game->history_count;
    chess_copy(&game->position, &position);
    refresh(game);
    return true;
}

const chess_history_entry_t *chess_game_last(const chess_game_t *game)
{
    const chess_history_entry_t *entry;
    if (game->history_count == 0U) return 0;
    entry = &game->history[game->history_count - 1U];
    return entry->move == CHESS_NO_MOVE ? 0 : entry;
}

uint16_t chess_game_last_number(const chess_game_t *game, uint8_t *mover)
{
    /* The current position knows who is to move now; the mover of the last
     * ply is the other side, and Black's moves keep the same number. */
    const uint8_t side = game->position.side;
    uint16_t number = game->position.fullmove;
    if (side == CHESS_WHITE && number > 1U) --number; /* Black just moved */
    if (mover != 0) *mover = (uint8_t)(side ^ 1U);
    return number;
}
