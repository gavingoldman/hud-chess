/* HUD Chess for MemoMind One (Phase 1): offline pass-and-play chess.
 *
 * Draws with the GlassSDK LVGL API (boxes, labels and 4-bit indexed piece
 * images) and uses two helpers that ship with the SDK's examples: the
 * phone-call overlay (examples/common/call_ui.h) and the hold-to-exit overlay
 * (examples/game/common/firmware_exit.h). Head turns come from raw gyro
 * samples (or, failing that, the glasses' own turn gestures). The startup
 * checks and lifecycle wiring follow the pattern the SDK's example plugins
 * use.
 *
 * Controls (every input the SDK and Studio offer is mapped to five actions):
 *   NEXT / PREV  ring swipe, accessory arrows, scroll wheel, head turn
 *   SELECT       glasses button single click, ring tap/pinch, Select, click
 *   CANCEL       double click, ring double-tap, Back, right click
 *   MENU         triple click, Menu key, or CANCEL with nothing selected
 *   EXIT         hold the glasses button for 2 seconds (or Menu > Exit)
 */
#include "../../common/call_ui.h"
#include "../common/firmware_exit.h"
#include "gm_plugin_input.h"
#include "gm_plugin_lvgl_api.h"

#include "chess_assets.h"
#include "chess_game.h"

/* The plugin links without libc: stop GCC from turning copy loops into
 * memcpy()/memset() calls that would fail to link. */
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC optimize("no-tree-loop-distribute-patterns")
#endif

/* ---- Layout (pixels) ---------------------------------------------------- */
#define SQUARE_PX 40
#define BOARD_PX (8 * SQUARE_PX)
#define PIECE_INSET ((SQUARE_PX - (int)CHESS_SPRITE_SIZE) / 2)
#define BOARD_LEFT 10
#define PANEL_GAP 14
#define PANEL_RIGHT_MARGIN 6
#define MIN_PANEL_WIDTH 180
#define LINE_FALLBACK 34
#define LINE_MIN 18
#define LINE_MAX 44
#define DOT_PX 10
#define RING_PX 36
#define CURSOR_ARM 12
#define CURSOR_THICK 3
#define PROMO_SLOT 44
#define MENU_WIDTH 270

/* ---- Brightness, 0 (off / see-through) .. 15 (full green) --------------- */
#define LEVEL_DARK_SQUARE 3
#define LEVEL_LIGHT_SQUARE 0
#define LEVEL_LAST_DARK 6
#define LEVEL_LAST_LIGHT 2
#define LEVEL_CHECK 8
#define LEVEL_BOARD_FRAME 4
#define LEVEL_TARGET 10
#define LEVEL_SELECTED 12
#define LEVEL_CURSOR 15
#define LEVEL_TEXT 15
#define LEVEL_TEXT_DIM 7
#define LEVEL_HELP 8
#define LEVEL_PANEL_BORDER 9

/* ---- Head turns from raw gyro samples (see sample_head) ----------------- */
#define TURN_NOISE 15          /* gyro rate below this counts as holding still */
#define TURN_FIRE 1200         /* rate x milliseconds a turn must sweep */
#define TURN_SETTLE_MS 120U    /* stillness needed before the next turn */
#define TURN_MAX_STEP_MS 100U  /* longest time step counted after a slow loop */

/* ---- Relative (air-mouse) movement: counts per cursor step ------------- */
#define REL_STEP 160
#define REL_IDLE_RESET_MS 300U

#define NO_CELL 0xFFU
#define MAX_TARGETS 32U
#define DOT_COUNT 28U
#define RING_COUNT 8U
#define LABEL_TEXT_MAX 40U
#define CLOCK_MAX_MS (99U * 3600U * 1000U)

typedef enum {
    MODE_PICK_PIECE,
    MODE_PICK_TARGET,
    MODE_PROMOTION,
    MODE_GAME_OVER
} chess_mode_t;

typedef enum {
    ACTION_NONE,
    ACTION_NEXT,
    ACTION_PREV,
    ACTION_SELECT,
    ACTION_CANCEL,
    ACTION_MENU
} chess_action_t;

enum {
    LABEL_TURN,
    LABEL_CLOCK_WHITE,
    LABEL_CLOCK_BLACK,
    LABEL_STATUS,
    LABEL_LAST,
    LABEL_INFO,
    LABEL_HELP_1,
    LABEL_HELP_2,
    LABEL_COUNT
};

enum {
    MENU_RESUME,
    MENU_UNDO,
    MENU_FLIP,
    MENU_COORDS,
    MENU_HEAD,
    MENU_NEW,
    MENU_EXIT,
    MENU_COUNT
};

enum { HEAD_OFF, HEAD_RAW, HEAD_GESTURES };

typedef struct {
    const gm_plugin_host_api_t *host;
    const gm_plugin_lvgl_api_t *ui;
    const gm_plugin_input_extension_api_t *input;

    /* LVGL objects: valid from on_start until on_stop. */
    gm_plugin_lvgl_obj_t *root;
    gm_plugin_lvgl_obj_t *board;
    gm_plugin_lvgl_obj_t *last_marks[2];
    gm_plugin_lvgl_obj_t *check_mark;
    gm_plugin_lvgl_obj_t *pieces[64];      /* one image per screen cell */
    gm_plugin_lvgl_obj_t *rank_glyphs[8];  /* left column, by screen row */
    gm_plugin_lvgl_obj_t *file_glyphs[8];  /* bottom row, by screen column */
    gm_plugin_lvgl_obj_t *dots[DOT_COUNT];
    gm_plugin_lvgl_obj_t *rings[RING_COUNT];
    gm_plugin_lvgl_obj_t *selection;
    gm_plugin_lvgl_obj_t *cursor;
    gm_plugin_lvgl_obj_t *labels[LABEL_COUNT];
    gm_plugin_lvgl_obj_t *promo_panel;
    gm_plugin_lvgl_obj_t *promo_images[4];
    gm_plugin_lvgl_obj_t *promo_frame;
    gm_plugin_lvgl_obj_t *menu_panel;
    gm_plugin_lvgl_obj_t *menu_labels[MENU_COUNT];
    gm_plugin_lvgl_obj_t *menu_frame;
    firmware_exit_t exit_ui;
    int16_t line_height;
    int16_t menu_item_height;

    /* What is currently on screen, so render() only changes differences. */
    uint8_t shown_piece[64];
    uint8_t shown_last[2];
    uint8_t shown_check;
    uint8_t shown_cursor;
    uint8_t shown_selection;
    uint8_t shown_dots[DOT_COUNT];
    uint8_t shown_rings[RING_COUNT];
    uint8_t shown_glyphs;      /* 0 hidden, 1 normal, 2 flipped */
    uint8_t shown_promo;       /* selected slot, NO_CELL when hidden */
    uint8_t shown_promo_color;
    uint8_t shown_menu;        /* highlighted item, NO_CELL when hidden */
    uint8_t shown_level[LABEL_COUNT];
    uint8_t shown_menu_level[MENU_COUNT];
    char shown_text[LABEL_COUNT][LABEL_TEXT_MAX];
    char shown_menu_text[MENU_COUNT][LABEL_TEXT_MAX];

    /* Game and interaction state. Kept across stop/start while loaded. */
    chess_game_t game;
    bool game_ready;
    chess_mode_t mode;
    bool menu_open;
    bool menu_armed; /* "New game" / "Exit" waiting for a second click */
    uint8_t menu_index;
    uint8_t pick_squares[64];
    uint8_t pick_count;
    uint8_t pick_index;
    uint8_t selected_from;
    uint8_t target_squares[MAX_TARGETS];
    uint8_t target_count;
    uint8_t target_index;
    uint8_t promo_index;
    uint8_t remembered[2]; /* last cursor square per side */
    bool flipped;
    bool show_coords;
    bool head_control;
    uint32_t clock_ms[2];
    uint32_t shown_seconds[2];

    /* Runtime state of the visible cycle. */
    bool running;
    bool suspended;
    bool exiting;
    bool input_active;
    bool head_raw_ok;      /* Host offers raw gyro samples */
    bool head_gestures_ok; /* Host offers its own head-turn gestures */
    bool head_available;   /* either of the two */
    uint8_t head_source;   /* HEAD_OFF, HEAD_RAW or HEAD_GESTURES */
    bool turn_latched;     /* a turn counted; waiting for the head to settle */
    uint16_t turn_still_ms;
    int32_t turn_sweep;    /* signed rate x ms of the turn in progress */
    int32_t rel_x;
    int32_t rel_y;
    uint32_t rel_idle_ms;
    int8_t stick_state[2];
} chess_app_t;

static chess_app_t s_app;
static example_call_ui_t s_call_ui;

#define number gm_plugin_lvgl_style_number

/* ---- Small helpers ------------------------------------------------------ */

static gm_plugin_lvgl_style_value_t level_color(uint8_t level)
{
    return gm_plugin_lvgl_style_color((uint8_t)(level * 17U));
}

static void set_style(chess_app_t *app, gm_plugin_lvgl_obj_t *object,
                      gm_plugin_lvgl_style_prop_t property,
                      gm_plugin_lvgl_style_value_t value)
{
    app->ui->style_set(object, property, value, GM_PLUGIN_LVGL_SELECTOR_MAIN);
}

/* Theme-independent box: every visible property is set explicitly. */
static void style_box(chess_app_t *app, gm_plugin_lvgl_obj_t *object,
                      uint8_t fill_level, bool filled, uint8_t border,
                      uint8_t border_level, uint8_t radius)
{
    set_style(app, object, GM_PLUGIN_LVGL_STYLE_BG_COLOR, level_color(fill_level));
    set_style(app, object, GM_PLUGIN_LVGL_STYLE_BG_OPA,
              number(filled ? GM_PLUGIN_LVGL_OPA_COVER : GM_PLUGIN_LVGL_OPA_TRANSPARENT));
    set_style(app, object, GM_PLUGIN_LVGL_STYLE_BORDER_COLOR, level_color(border_level));
    set_style(app, object, GM_PLUGIN_LVGL_STYLE_BORDER_OPA, number(GM_PLUGIN_LVGL_OPA_COVER));
    set_style(app, object, GM_PLUGIN_LVGL_STYLE_BORDER_WIDTH, number(border));
    set_style(app, object, GM_PLUGIN_LVGL_STYLE_RADIUS, number(radius));
    set_style(app, object, GM_PLUGIN_LVGL_STYLE_PAD_TOP, number(0));
    set_style(app, object, GM_PLUGIN_LVGL_STYLE_PAD_BOTTOM, number(0));
    set_style(app, object, GM_PLUGIN_LVGL_STYLE_PAD_LEFT, number(0));
    set_style(app, object, GM_PLUGIN_LVGL_STYLE_PAD_RIGHT, number(0));
    app->ui->obj_clear_flag(object, GM_PLUGIN_LVGL_FLAG_SCROLLABLE);
}

static gm_plugin_lvgl_obj_t *make_box(chess_app_t *app,
                                      gm_plugin_lvgl_obj_t *parent,
                                      int16_t x, int16_t y, int16_t width,
                                      int16_t height, uint8_t fill_level,
                                      bool filled, uint8_t border,
                                      uint8_t border_level, uint8_t radius)
{
    gm_plugin_lvgl_obj_t *object = app->ui->obj_create(parent);
    if (object == 0) return 0;
    app->ui->obj_set_pos(object, x, y);
    app->ui->obj_set_size(object, width, height);
    style_box(app, object, fill_level, filled, border, border_level, radius);
    return object;
}

static gm_plugin_lvgl_obj_t *make_label(chess_app_t *app,
                                        gm_plugin_lvgl_obj_t *parent,
                                        int16_t x, int16_t y, int16_t width,
                                        int16_t height, uint8_t level)
{
    gm_plugin_lvgl_style_value_t font;
    gm_plugin_lvgl_obj_t *label = app->ui->label_create(parent);
    if (label == 0) return 0;
    font.num = 0;
    font.ptr = app->ui->font_default;
    app->ui->obj_set_pos(label, x, y);
    app->ui->obj_set_size(label, width, height);
    app->ui->label_set_long_mode(label, GM_PLUGIN_LVGL_LABEL_DOT);
    if (font.ptr != 0) set_style(app, label, GM_PLUGIN_LVGL_STYLE_TEXT_FONT, font);
    set_style(app, label, GM_PLUGIN_LVGL_STYLE_TEXT_COLOR, level_color(level));
    set_style(app, label, GM_PLUGIN_LVGL_STYLE_TEXT_ALIGN,
              number(GM_PLUGIN_LVGL_TEXT_ALIGN_LEFT));
    set_style(app, label, GM_PLUGIN_LVGL_STYLE_BG_OPA,
              number(GM_PLUGIN_LVGL_OPA_TRANSPARENT));
    app->ui->label_set_text(label, "");
    return label;
}

static void sprite_source(gm_plugin_lvgl_image_dsc_t *image, uint8_t piece)
{
    const uint8_t index = (uint8_t)(CHESS_COLOR_OF(piece) * 6U +
                                    CHESS_TYPE_OF(piece) - 1U);
    image->struct_size = (uint16_t)sizeof(*image);
    image->width = (uint16_t)CHESS_SPRITE_SIZE;
    image->height = (uint16_t)CHESS_SPRITE_SIZE;
    image->format = GM_PLUGIN_LVGL_IMAGE_INDEXED_4BIT;
    image->reserved = 0U;
    image->data = chess_sprite_pixels[index < 12U ? index : 0U];
    image->data_size = CHESS_SPRITE_BYTES;
}

static void glyph_source(gm_plugin_lvgl_image_dsc_t *image, uint8_t glyph)
{
    image->struct_size = (uint16_t)sizeof(*image);
    image->width = (uint16_t)CHESS_GLYPH_WIDTH;
    image->height = (uint16_t)CHESS_GLYPH_HEIGHT;
    image->format = GM_PLUGIN_LVGL_IMAGE_INDEXED_4BIT;
    image->reserved = 0U;
    image->data = chess_glyph_pixels[glyph & 15U];
    image->data_size = CHESS_GLYPH_BYTES;
}

static void show(chess_app_t *app, gm_plugin_lvgl_obj_t *object, bool visible)
{
    if (visible) app->ui->obj_clear_flag(object, GM_PLUGIN_LVGL_FLAG_HIDDEN);
    else app->ui->obj_add_flag(object, GM_PLUGIN_LVGL_FLAG_HIDDEN);
}

/* Bounded text builder (the plugin has no snprintf). */
typedef struct {
    char *buffer;
    uint8_t length;
    uint8_t capacity;
} text_t;

static void text_begin(text_t *text, char *buffer, uint8_t capacity)
{
    text->buffer = buffer;
    text->length = 0U;
    text->capacity = capacity;
    buffer[0] = '\0';
}

static void text_char(text_t *text, char c)
{
    if ((uint8_t)(text->length + 1U) >= text->capacity) return;
    text->buffer[text->length++] = c;
    text->buffer[text->length] = '\0';
}

static void text_add(text_t *text, const char *string)
{
    while (*string != '\0') text_char(text, *string++);
}

static void text_number(text_t *text, uint32_t value, uint8_t min_digits)
{
    char digits[10];
    uint8_t count = 0U;
    do {
        digits[count++] = (char)('0' + value % 10U);
        value /= 10U;
    } while (value != 0U && count < 10U);
    while (count < min_digits && count < 10U) digits[count++] = '0';
    while (count > 0U) text_char(text, digits[--count]);
}

static void text_square(text_t *text, uint8_t square)
{
    text_char(text, (char)('a' + CHESS_FILE_OF(square)));
    text_char(text, (char)('1' + CHESS_RANK_OF(square)));
}

static bool same_text(const char *a, const char *b)
{
    while (*a != '\0' && *a == *b) {
        ++a;
        ++b;
    }
    return *a == *b;
}

static void copy_text(char *destination, const char *source, uint8_t capacity)
{
    uint8_t index = 0U;
    while (source[index] != '\0' && (uint8_t)(index + 1U) < capacity) {
        destination[index] = source[index];
        ++index;
    }
    destination[index] = '\0';
}

static const char *piece_name(uint8_t type)
{
    switch (type) {
    case CHESS_PAWN: return "Pawn";
    case CHESS_KNIGHT: return "Knight";
    case CHESS_BISHOP: return "Bishop";
    case CHESS_ROOK: return "Rook";
    case CHESS_QUEEN: return "Queen";
    case CHESS_KING: return "King";
    default: return "";
    }
}

/* Promotion choices in picker order. */
static uint8_t promo_type(uint8_t index)
{
    switch (index) {
    case 1U: return CHESS_ROOK;
    case 2U: return CHESS_BISHOP;
    case 3U: return CHESS_KNIGHT;
    default: return CHESS_QUEEN;
    }
}

/* ---- Board geometry: logical squares vs. screen cells ------------------- */

static uint8_t cell_of(const chess_app_t *app, uint8_t square)
{
    const uint8_t file = CHESS_FILE_OF(square);
    const uint8_t rank = CHESS_RANK_OF(square);
    const uint8_t column = app->flipped ? (uint8_t)(7U - file) : file;
    const uint8_t row = app->flipped ? rank : (uint8_t)(7U - rank);
    return (uint8_t)(row * 8U + column);
}

static uint8_t square_of(const chess_app_t *app, uint8_t cell)
{
    const uint8_t row = (uint8_t)(cell / 8U);
    const uint8_t column = (uint8_t)(cell % 8U);
    const uint8_t file = app->flipped ? (uint8_t)(7U - column) : column;
    const uint8_t rank = app->flipped ? row : (uint8_t)(7U - row);
    return CHESS_SQUARE(file, rank);
}

static int16_t cell_x(uint8_t cell) { return (int16_t)((cell % 8U) * SQUARE_PX); }
static int16_t cell_y(uint8_t cell) { return (int16_t)((cell / 8U) * SQUARE_PX); }
static bool cell_dark(uint8_t cell) { return ((cell / 8U + cell % 8U) & 1U) != 0U; }

/* Move an object to a cell (plus offset), or hide it for NO_CELL. */
static void place(chess_app_t *app, gm_plugin_lvgl_obj_t *object,
                  uint8_t *shown, uint8_t cell, int16_t offset)
{
    if (*shown == cell) return;
    if (cell == NO_CELL) {
        show(app, object, false);
    } else {
        app->ui->obj_set_pos(object, (int16_t)(cell_x(cell) + offset),
                             (int16_t)(cell_y(cell) + offset));
        if (*shown == NO_CELL) show(app, object, true);
    }
    *shown = cell;
}

/* ---- Candidate lists (sorted in screen reading order) ------------------ */

static uint8_t distance(uint8_t a, uint8_t b)
{
    const int df = (int)CHESS_FILE_OF(a) - (int)CHESS_FILE_OF(b);
    const int dr = (int)CHESS_RANK_OF(a) - (int)CHESS_RANK_OF(b);
    const int x = df < 0 ? -df : df;
    const int y = dr < 0 ? -dr : dr;
    return (uint8_t)(x > y ? x : y);
}

static void build_pick_list(chess_app_t *app)
{
    uint32_t movable[2] = {0U, 0U};
    uint16_t index;
    uint8_t cell;
    for (index = 0U; index < app->game.legal_count; ++index) {
        const uint8_t from = CHESS_MOVE_FROM(app->game.legal[index]);
        movable[from >> 5] |= UINT32_C(1) << (from & 31U);
    }
    app->pick_count = 0U;
    for (cell = 0U; cell < 64U; ++cell) {
        const uint8_t square = square_of(app, cell);
        if ((movable[square >> 5] & (UINT32_C(1) << (square & 31U))) != 0U)
            app->pick_squares[app->pick_count++] = square;
    }
}

static uint8_t pick_index_near(const chess_app_t *app, uint8_t square)
{
    uint8_t best = 0U;
    uint8_t best_distance = 0xFFU;
    uint8_t index;
    for (index = 0U; index < app->pick_count; ++index) {
        const uint8_t d = distance(app->pick_squares[index], square);
        if (d < best_distance) {
            best_distance = d;
            best = index;
        }
    }
    return best;
}

static void build_target_list(chess_app_t *app)
{
    uint32_t targets[2] = {0U, 0U};
    uint16_t index;
    uint8_t cell;
    for (index = 0U; index < app->game.legal_count; ++index) {
        const chess_move_t move = app->game.legal[index];
        if (CHESS_MOVE_FROM(move) != app->selected_from) continue;
        targets[CHESS_MOVE_TO(move) >> 5] |=
            UINT32_C(1) << (CHESS_MOVE_TO(move) & 31U);
    }
    app->target_count = 0U;
    for (cell = 0U; cell < 64U && app->target_count < MAX_TARGETS; ++cell) {
        const uint8_t square = square_of(app, cell);
        if ((targets[square >> 5] & (UINT32_C(1) << (square & 31U))) != 0U)
            app->target_squares[app->target_count++] = square;
    }
}

/* Start on the most central destination; ties go to the most forward one.
 * Gives e2-e4, Ng1-f3 and Bc1-f4 as the first suggestion. */
static uint8_t first_target(const chess_app_t *app)
{
    const uint8_t side = app->game.position.side;
    uint8_t best = 0U;
    int best_center = 99;
    int best_forward = -1;
    uint8_t index;
    for (index = 0U; index < app->target_count; ++index) {
        const uint8_t square = app->target_squares[index];
        const int fx = 2 * (int)CHESS_FILE_OF(square) - 7;
        const int ry = 2 * (int)CHESS_RANK_OF(square) - 7;
        const int ax = fx < 0 ? -fx : fx;
        const int ay = ry < 0 ? -ry : ry;
        const int center = ax > ay ? ax : ay;
        const int forward = side == CHESS_WHITE
            ? (int)CHESS_RANK_OF(square) : 7 - (int)CHESS_RANK_OF(square);
        if (center < best_center ||
            (center == best_center && forward > best_forward)) {
            best_center = center;
            best_forward = forward;
            best = index;
        }
    }
    return best;
}

static bool is_promotion(const chess_app_t *app, uint8_t from, uint8_t to)
{
    uint16_t index;
    for (index = 0U; index < app->game.legal_count; ++index) {
        const chess_move_t move = app->game.legal[index];
        if (CHESS_MOVE_FROM(move) == from && CHESS_MOVE_TO(move) == to &&
            CHESS_MOVE_PROMO(move) != 0U)
            return true;
    }
    return false;
}

static uint8_t cursor_square(const chess_app_t *app)
{
    switch (app->mode) {
    case MODE_PICK_PIECE:
        return app->pick_count != 0U ? app->pick_squares[app->pick_index]
                                     : CHESS_NO_SQUARE;
    case MODE_PICK_TARGET:
    case MODE_PROMOTION:
        return app->target_count != 0U ? app->target_squares[app->target_index]
                                       : CHESS_NO_SQUARE;
    default:
        return CHESS_NO_SQUARE;
    }
}

/* ---- Game flow ----------------------------------------------------------- */

static void enter_turn(chess_app_t *app)
{
    app->selected_from = CHESS_NO_SQUARE;
    app->target_count = 0U;
    app->target_index = 0U;
    app->promo_index = 0U;
    app->pick_count = 0U;
    app->pick_index = 0U;
    if (chess_game_over(&app->game)) {
        app->mode = MODE_GAME_OVER;
        return;
    }
    app->mode = MODE_PICK_PIECE;
    build_pick_list(app);
    app->pick_index = pick_index_near(app,
                                      app->remembered[app->game.position.side]);
}

static void new_game(chess_app_t *app)
{
    chess_game_new(&app->game);
    app->remembered[CHESS_WHITE] = CHESS_SQUARE(4U, 1U); /* e2 */
    app->remembered[CHESS_BLACK] = CHESS_SQUARE(4U, 6U); /* e7 */
    app->clock_ms[0] = 0U;
    app->clock_ms[1] = 0U;
    app->menu_open = false;
    app->menu_armed = false;
    enter_turn(app);
}

static void play(chess_app_t *app, uint8_t promo)
{
    const uint8_t mover = app->game.position.side;
    const uint8_t to = app->target_squares[app->target_index];
    const chess_move_t move = CHESS_MOVE(app->selected_from, to, promo);
    if (!chess_game_play(&app->game, move)) return;
    app->remembered[mover] = to;
    app->host->log("chess: %s", chess_game_last(&app->game)->san);
    enter_turn(app);
}

static void request_exit(chess_app_t *app)
{
    app->exiting = true;
    app->exit_ui.active = false;
    app->exit_ui.committed = true;
    if (app->exit_ui.overlay != 0) {
        show(app, app->exit_ui.ring, false);
        show(app, app->exit_ui.ring_full, true);
        show(app, app->exit_ui.overlay, true);
    }
    /* The Host may stop the plugin soon after; touch nothing afterwards. */
    app->host->app_exit();
}

static void start_head(chess_app_t *app);
static void stop_head(chess_app_t *app);

static void open_menu(chess_app_t *app, uint8_t index)
{
    app->menu_open = true;
    app->menu_armed = false;
    app->menu_index = index;
}

static void menu_select(chess_app_t *app)
{
    switch (app->menu_index) {
    case MENU_RESUME:
        app->menu_open = false;
        break;
    case MENU_UNDO:
        if (chess_game_undo(&app->game)) enter_turn(app);
        app->menu_open = false;
        break;
    case MENU_FLIP: {
        const uint8_t keep = cursor_square(app);
        uint8_t index;
        app->flipped = !app->flipped;
        if (app->mode == MODE_PICK_PIECE) {
            build_pick_list(app);
            for (index = 0U; index < app->pick_count; ++index)
                if (app->pick_squares[index] == keep) app->pick_index = index;
        } else if (app->mode != MODE_GAME_OVER) {
            build_target_list(app);
            for (index = 0U; index < app->target_count; ++index)
                if (app->target_squares[index] == keep) app->target_index = index;
        }
        app->menu_open = false;
        break;
    }
    case MENU_COORDS:
        app->show_coords = !app->show_coords;
        break;
    case MENU_HEAD:
        if (app->head_available) {
            app->head_control = !app->head_control;
            if (app->head_control) start_head(app);
            else stop_head(app);
        }
        break;
    case MENU_NEW:
        if (!app->menu_armed) {
            app->menu_armed = true;
        } else {
            new_game(app);
        }
        break;
    case MENU_EXIT:
        if (!app->menu_armed) app->menu_armed = true;
        else request_exit(app);
        break;
    default:
        app->menu_open = false;
        break;
    }
}

static uint8_t step(uint8_t index, uint8_t count, bool forward)
{
    if (count == 0U) return 0U;
    if (forward) return (uint8_t)((index + 1U) % count);
    return (uint8_t)(index == 0U ? count - 1U : index - 1U);
}

static void render(chess_app_t *app);

static void handle_action(chess_app_t *app, chess_action_t action)
{
    const bool forward = action == ACTION_NEXT;
    if (action == ACTION_NONE || !app->running || app->exiting ||
        app->exit_ui.active || app->exit_ui.committed)
        return;

    if (app->menu_open) {
        if (action == ACTION_NEXT || action == ACTION_PREV) {
            app->menu_index = step(app->menu_index, MENU_COUNT, forward);
            app->menu_armed = false;
        } else if (action == ACTION_SELECT) {
            menu_select(app);
            if (app->exiting) return;
        } else {
            app->menu_open = false; /* CANCEL or MENU closes it */
        }
        render(app);
        return;
    }

    switch (app->mode) {
    case MODE_PICK_PIECE:
        if (action == ACTION_NEXT || action == ACTION_PREV) {
            app->pick_index = step(app->pick_index, app->pick_count, forward);
        } else if (action == ACTION_SELECT && app->pick_count != 0U) {
            app->selected_from = app->pick_squares[app->pick_index];
            build_target_list(app);
            app->target_index = first_target(app);
            app->mode = MODE_PICK_TARGET;
        } else if (action == ACTION_CANCEL || action == ACTION_MENU) {
            open_menu(app, MENU_RESUME);
        }
        break;
    case MODE_PICK_TARGET:
        if (action == ACTION_NEXT || action == ACTION_PREV) {
            app->target_index = step(app->target_index, app->target_count, forward);
        } else if (action == ACTION_SELECT && app->target_count != 0U) {
            if (is_promotion(app, app->selected_from,
                             app->target_squares[app->target_index])) {
                app->promo_index = 0U;
                app->mode = MODE_PROMOTION;
            } else {
                play(app, 0U);
            }
        } else if (action == ACTION_CANCEL) {
            const uint8_t from = app->selected_from;
            uint8_t index;
            app->mode = MODE_PICK_PIECE;
            app->selected_from = CHESS_NO_SQUARE;
            for (index = 0U; index < app->pick_count; ++index)
                if (app->pick_squares[index] == from) app->pick_index = index;
        } else if (action == ACTION_MENU) {
            open_menu(app, MENU_RESUME);
        }
        break;
    case MODE_PROMOTION:
        if (action == ACTION_NEXT || action == ACTION_PREV) {
            app->promo_index = step(app->promo_index, 4U, forward);
        } else if (action == ACTION_SELECT) {
            play(app, promo_type(app->promo_index));
        } else if (action == ACTION_CANCEL) {
            app->mode = MODE_PICK_TARGET;
        } else if (action == ACTION_MENU) {
            open_menu(app, MENU_RESUME);
        }
        break;
    case MODE_GAME_OVER:
    default:
        if (action == ACTION_SELECT || action == ACTION_CANCEL ||
            action == ACTION_MENU)
            open_menu(app, MENU_NEW);
        break;
    }
    render(app);
}

/* ---- Rendering ------------------------------------------------------------ */

static void set_label(chess_app_t *app, uint8_t index, const char *text,
                      uint8_t level)
{
    gm_plugin_lvgl_obj_t *label = app->labels[index];
    if (label == 0) return;
    if (!same_text(app->shown_text[index], text)) {
        app->ui->label_set_text(label, text);
        copy_text(app->shown_text[index], text, LABEL_TEXT_MAX);
    }
    if (app->shown_level[index] != level) {
        set_style(app, label, GM_PLUGIN_LVGL_STYLE_TEXT_COLOR, level_color(level));
        app->shown_level[index] = level;
    }
}

static void render_pieces(chess_app_t *app)
{
    uint8_t cell;
    for (cell = 0U; cell < 64U; ++cell) {
        const uint8_t piece = app->game.position.board[square_of(app, cell)];
        if (app->shown_piece[cell] == piece) continue;
        if (piece == CHESS_EMPTY) {
            show(app, app->pieces[cell], false);
        } else {
            gm_plugin_lvgl_image_dsc_t image;
            sprite_source(&image, piece);
            if (app->ui->image_set_source(app->pieces[cell], &image) != GM_PLUGIN_OK)
                continue; /* retry on the next render */
            if (app->shown_piece[cell] == CHESS_EMPTY ||
                app->shown_piece[cell] == NO_CELL)
                show(app, app->pieces[cell], true);
        }
        app->shown_piece[cell] = piece;
    }
}

static void render_glyphs(chess_app_t *app)
{
    const uint8_t mode = app->show_coords ? (app->flipped ? 2U : 1U) : 0U;
    uint8_t index;
    if (app->shown_glyphs == mode) return;
    for (index = 0U; index < 8U; ++index) {
        if (mode != 0U) {
            gm_plugin_lvgl_image_dsc_t image;
            /* Row 0 is rank 8 (or rank 1 when flipped); column 0 is file a
             * (or h). Glyphs 0..7 are a..h and 8..15 are 1..8. */
            glyph_source(&image, (uint8_t)(8U + (mode == 2U ? index : 7U - index)));
            (void)app->ui->image_set_source(app->rank_glyphs[index], &image);
            glyph_source(&image, mode == 2U ? (uint8_t)(7U - index) : index);
            (void)app->ui->image_set_source(app->file_glyphs[index], &image);
        }
        show(app, app->rank_glyphs[index], mode != 0U);
        show(app, app->file_glyphs[index], mode != 0U);
    }
    app->shown_glyphs = mode;
}

static void render_marks(chess_app_t *app)
{
    const chess_history_entry_t *last = chess_game_last(&app->game);
    uint8_t index;
    for (index = 0U; index < 2U; ++index) {
        uint8_t cell = NO_CELL;
        if (last != 0)
            cell = cell_of(app, index == 0U ? CHESS_MOVE_FROM(last->move)
                                            : CHESS_MOVE_TO(last->move));
        if (cell != app->shown_last[index] && cell != NO_CELL)
            set_style(app, app->last_marks[index], GM_PLUGIN_LVGL_STYLE_BG_COLOR,
                      level_color(cell_dark(cell) ? LEVEL_LAST_DARK
                                                  : LEVEL_LAST_LIGHT));
        place(app, app->last_marks[index], &app->shown_last[index], cell, 0);
    }
    place(app, app->check_mark, &app->shown_check,
          app->game.in_check
              ? cell_of(app, app->game.position.king[app->game.position.side])
              : NO_CELL,
          0);
}

static void render_selection(chess_app_t *app)
{
    const uint8_t cursor = cursor_square(app);
    const bool choosing = app->mode == MODE_PICK_TARGET ||
                          app->mode == MODE_PROMOTION;
    uint8_t dots = 0U;
    uint8_t rings = 0U;
    uint8_t index;
    place(app, app->cursor, &app->shown_cursor,
          cursor == CHESS_NO_SQUARE ? NO_CELL : cell_of(app, cursor), 0);
    place(app, app->selection, &app->shown_selection,
          choosing ? cell_of(app, app->selected_from) : NO_CELL, 0);
    if (choosing) {
        for (index = 0U; index < app->target_count; ++index) {
            const uint8_t square = app->target_squares[index];
            const uint8_t cell = cell_of(app, square);
            if (app->game.position.board[square] != CHESS_EMPTY) {
                if (rings < RING_COUNT)
                    place(app, app->rings[rings], &app->shown_rings[rings], cell,
                          (SQUARE_PX - RING_PX) / 2);
                ++rings;
            } else {
                if (dots < DOT_COUNT)
                    place(app, app->dots[dots], &app->shown_dots[dots], cell,
                          (SQUARE_PX - DOT_PX) / 2);
                ++dots;
            }
        }
    }
    for (index = dots; index < DOT_COUNT; ++index)
        place(app, app->dots[index], &app->shown_dots[index], NO_CELL, 0);
    for (index = rings; index < RING_COUNT; ++index)
        place(app, app->rings[index], &app->shown_rings[index], NO_CELL, 0);
}

static void clock_text(text_t *text, const char *name, uint32_t ms, bool active)
{
    const uint32_t seconds = ms / 1000U;
    text_add(text, active ? "> " : "  ");
    text_add(text, name);
    text_add(text, "  ");
    if (seconds >= 3600U) {
        text_number(text, seconds / 3600U, 1U);
        text_char(text, ':');
        text_number(text, (seconds / 60U) % 60U, 2U);
    } else {
        text_number(text, seconds / 60U, 1U);
    }
    text_char(text, ':');
    text_number(text, seconds % 60U, 2U);
}

static void render_clocks(chess_app_t *app)
{
    char buffer[LABEL_TEXT_MAX];
    text_t text;
    const bool running = !chess_game_over(&app->game);
    const uint8_t side = app->game.position.side;
    uint8_t color;
    for (color = 0U; color < 2U; ++color) {
        const bool active = running && side == color;
        text_begin(&text, buffer, (uint8_t)sizeof(buffer));
        clock_text(&text, color == CHESS_WHITE ? "White" : "Black",
                   app->clock_ms[color], active);
        set_label(app, (uint8_t)(LABEL_CLOCK_WHITE + color), buffer,
                  active ? LEVEL_TEXT : LEVEL_TEXT_DIM);
        app->shown_seconds[color] = app->clock_ms[color] / 1000U;
    }
}

static const char *result_reason(chess_result_t result)
{
    switch (result) {
    case CHESS_RESULT_CHECKMATE: return "by checkmate";
    case CHESS_RESULT_STALEMATE: return "Stalemate";
    case CHESS_RESULT_FIFTY_MOVES: return "50-move rule";
    case CHESS_RESULT_INSUFFICIENT: return "Not enough material";
    case CHESS_RESULT_REPETITION: return "Threefold repetition";
    default: return "";
    }
}

static void render_panel(chess_app_t *app)
{
    char buffer[LABEL_TEXT_MAX];
    text_t text;
    const chess_game_t *game = &app->game;
    const chess_history_entry_t *last = chess_game_last(game);
    const char *help_1 = "";
    const char *help_2 = "";

    if (chess_game_over(game)) {
        if (game->result == CHESS_RESULT_CHECKMATE)
            set_label(app, LABEL_TURN,
                      game->winner == CHESS_WHITE ? "White wins" : "Black wins",
                      LEVEL_TEXT);
        else
            set_label(app, LABEL_TURN, "Draw", LEVEL_TEXT);
        set_label(app, LABEL_STATUS, result_reason(game->result), LEVEL_TEXT);
    } else {
        set_label(app, LABEL_TURN,
                  game->position.side == CHESS_WHITE ? "White to move"
                                                     : "Black to move",
                  LEVEL_TEXT);
        set_label(app, LABEL_STATUS, game->in_check ? "Check!" : "", LEVEL_TEXT);
    }
    render_clocks(app);

    text_begin(&text, buffer, (uint8_t)sizeof(buffer));
    text_add(&text, "Last: ");
    if (last != 0) {
        uint8_t mover;
        text_number(&text, chess_game_last_number(game, &mover), 1U);
        text_add(&text, mover == CHESS_WHITE ? ". " : "... ");
        text_add(&text, last->san);
    } else {
        text_add(&text, "-");
    }
    set_label(app, LABEL_LAST, buffer, LEVEL_TEXT_DIM);

    text_begin(&text, buffer, (uint8_t)sizeof(buffer));
    switch (app->mode) {
    case MODE_PICK_PIECE:
        if (app->pick_count != 0U) {
            const uint8_t square = app->pick_squares[app->pick_index];
            text_add(&text, piece_name(CHESS_TYPE_OF(game->position.board[square])));
            text_char(&text, ' ');
            text_square(&text, square);
        }
        help_1 = "< >  choose piece";
        help_2 = "Click pick   2x menu";
        break;
    case MODE_PICK_TARGET: {
        const uint8_t to = app->target_squares[app->target_index];
        text_add(&text, piece_name(CHESS_TYPE_OF(game->position.board[app->selected_from])));
        text_char(&text, ' ');
        text_square(&text, app->selected_from);
        text_add(&text, game->position.board[to] != CHESS_EMPTY ? " x " : " > ");
        text_square(&text, to);
        help_1 = "< >  choose square";
        help_2 = "Click move   2x back";
        break;
    }
    case MODE_PROMOTION:
        text_add(&text, "Promote to ");
        text_add(&text, piece_name(promo_type(app->promo_index)));
        help_1 = "< >  choose piece";
        help_2 = "Click OK   2x back";
        break;
    default:
        help_1 = "Click  menu";
        help_2 = "Hold button  exit";
        break;
    }
    set_label(app, LABEL_INFO, buffer, LEVEL_TEXT);
    if (app->menu_open) {
        help_1 = "< >  choose item";
        help_2 = "Click OK   2x close";
    }
    set_label(app, LABEL_HELP_1, help_1, LEVEL_HELP);
    set_label(app, LABEL_HELP_2, help_2, LEVEL_HELP);
}

static void render_promo(chess_app_t *app)
{
    const bool visible = app->mode == MODE_PROMOTION && !app->menu_open;
    const uint8_t side = app->game.position.side;
    uint8_t index;
    if (!visible) {
        if (app->shown_promo != NO_CELL) show(app, app->promo_panel, false);
        app->shown_promo = NO_CELL;
        return;
    }
    if (app->shown_promo_color != side) {
        for (index = 0U; index < 4U; ++index) {
            gm_plugin_lvgl_image_dsc_t image;
            sprite_source(&image, CHESS_PIECE(side, promo_type(index)));
            (void)app->ui->image_set_source(app->promo_images[index], &image);
        }
        app->shown_promo_color = side;
    }
    if (app->shown_promo != app->promo_index) {
        app->ui->obj_set_pos(app->promo_frame,
                             (int16_t)(6 + app->promo_index * PROMO_SLOT),
                             (int16_t)(app->line_height + 2));
        if (app->shown_promo == NO_CELL) show(app, app->promo_panel, true);
        app->shown_promo = app->promo_index;
    }
}

static void render_menu(chess_app_t *app)
{
    char buffer[LABEL_TEXT_MAX];
    text_t text;
    uint8_t index;
    if (!app->menu_open) {
        if (app->shown_menu != NO_CELL) show(app, app->menu_panel, false);
        app->shown_menu = NO_CELL;
        return;
    }
    for (index = 0U; index < MENU_COUNT; ++index) {
        const bool selected = index == app->menu_index;
        const bool armed = selected && app->menu_armed;
        const uint8_t level = selected ? LEVEL_TEXT : LEVEL_TEXT_DIM;
        text_begin(&text, buffer, (uint8_t)sizeof(buffer));
        switch (index) {
        case MENU_RESUME: text_add(&text, "Resume"); break;
        case MENU_UNDO: text_add(&text, "Undo move"); break;
        case MENU_FLIP: text_add(&text, "Flip board"); break;
        case MENU_COORDS:
            text_add(&text, app->show_coords ? "Coordinates: On" : "Coordinates: Off");
            break;
        case MENU_HEAD:
            text_add(&text, !app->head_available ? "Head turns: n/a"
                            : app->head_control ? "Head turns: On"
                                                : "Head turns: Off");
            break;
        case MENU_NEW:
            text_add(&text, armed ? "New game? Click again" : "New game");
            break;
        default:
            text_add(&text, armed ? "Exit? Click again" : "Exit");
            break;
        }
        if (!same_text(app->shown_menu_text[index], buffer)) {
            app->ui->label_set_text(app->menu_labels[index], buffer);
            copy_text(app->shown_menu_text[index], buffer, LABEL_TEXT_MAX);
        }
        if (app->shown_menu_level[index] != level) {
            set_style(app, app->menu_labels[index], GM_PLUGIN_LVGL_STYLE_TEXT_COLOR,
                      level_color(level));
            app->shown_menu_level[index] = level;
        }
    }
    if (app->shown_menu != app->menu_index) {
        app->ui->obj_set_pos(app->menu_frame, 4,
            (int16_t)(6 + (app->menu_index + 1) * app->menu_item_height - 2));
        if (app->shown_menu == NO_CELL) show(app, app->menu_panel, true);
        app->shown_menu = app->menu_index;
    }
}

static void render(chess_app_t *app)
{
    if (!app->running || app->exiting || app->root == 0) return;
    render_pieces(app);
    render_glyphs(app);
    render_marks(app);
    render_selection(app);
    render_panel(app);
    render_promo(app);
    render_menu(app);
}

/* ---- UI construction --------------------------------------------------------- */

static void forget_ui(chess_app_t *app)
{
    uint8_t index;
    app->root = 0;
    app->board = 0;
    app->exit_ui.overlay = 0;
    app->exit_ui.ring = 0;
    app->exit_ui.ring_full = 0;
    app->exit_ui.active = false;
    app->exit_ui.committed = false;
    for (index = 0U; index < LABEL_COUNT; ++index) app->labels[index] = 0;
}

static void reset_shown(chess_app_t *app)
{
    uint8_t index;
    for (index = 0U; index < 64U; ++index) app->shown_piece[index] = NO_CELL;
    app->shown_last[0] = NO_CELL;
    app->shown_last[1] = NO_CELL;
    app->shown_check = NO_CELL;
    app->shown_cursor = NO_CELL;
    app->shown_selection = NO_CELL;
    for (index = 0U; index < DOT_COUNT; ++index) app->shown_dots[index] = NO_CELL;
    for (index = 0U; index < RING_COUNT; ++index) app->shown_rings[index] = NO_CELL;
    app->shown_glyphs = NO_CELL;
    app->shown_promo = NO_CELL;
    app->shown_promo_color = NO_CELL;
    app->shown_menu = NO_CELL;
    for (index = 0U; index < LABEL_COUNT; ++index) {
        app->shown_text[index][0] = '\0';
        app->shown_level[index] = NO_CELL;
    }
    for (index = 0U; index < MENU_COUNT; ++index) {
        app->shown_menu_text[index][0] = '\x01'; /* never equal to real text */
        app->shown_menu_text[index][1] = '\0';
        app->shown_menu_level[index] = NO_CELL;
    }
    app->shown_seconds[0] = 0xFFFFFFFFU;
    app->shown_seconds[1] = 0xFFFFFFFFU;
}

static gm_plugin_result_t create_cursor(chess_app_t *app)
{
    /* Four corner brackets drawn as eight thin bars inside a 40x40 frame. */
    static const int8_t bars[8][4] = {
        {0, 0, CURSOR_ARM, CURSOR_THICK},
        {0, 0, CURSOR_THICK, CURSOR_ARM},
        {SQUARE_PX - CURSOR_ARM, 0, CURSOR_ARM, CURSOR_THICK},
        {SQUARE_PX - CURSOR_THICK, 0, CURSOR_THICK, CURSOR_ARM},
        {0, SQUARE_PX - CURSOR_THICK, CURSOR_ARM, CURSOR_THICK},
        {0, SQUARE_PX - CURSOR_ARM, CURSOR_THICK, CURSOR_ARM},
        {SQUARE_PX - CURSOR_ARM, SQUARE_PX - CURSOR_THICK, CURSOR_ARM, CURSOR_THICK},
        {SQUARE_PX - CURSOR_THICK, SQUARE_PX - CURSOR_ARM, CURSOR_THICK, CURSOR_ARM},
    };
    uint8_t index;
    app->cursor = make_box(app, app->board, 0, 0, SQUARE_PX, SQUARE_PX,
                           0U, false, 0U, 0U, 0U);
    if (app->cursor == 0) return GM_PLUGIN_ENOMEM;
    for (index = 0U; index < 8U; ++index)
        if (make_box(app, app->cursor, bars[index][0], bars[index][1],
                     bars[index][2], bars[index][3], LEVEL_CURSOR, true,
                     0U, 0U, 0U) == 0)
            return GM_PLUGIN_ENOMEM;
    show(app, app->cursor, false);
    return GM_PLUGIN_OK;
}

static gm_plugin_result_t create_board(chess_app_t *app, int16_t board_x,
                                       int16_t board_y)
{
    gm_plugin_lvgl_image_dsc_t image;
    uint8_t cell;
    uint8_t index;
    /* A dim frame shows the board edge where light squares are see-through. */
    if (make_box(app, app->root, (int16_t)(board_x - 2), (int16_t)(board_y - 2),
                 BOARD_PX + 4, BOARD_PX + 4, 0U, false, 1U,
                 LEVEL_BOARD_FRAME, 0U) == 0)
        return GM_PLUGIN_ENOMEM;
    app->board = make_box(app, app->root, board_x, board_y, BOARD_PX, BOARD_PX,
                          LEVEL_LIGHT_SQUARE, true, 0U, 0U, 0U);
    if (app->board == 0) return GM_PLUGIN_ENOMEM;
    for (cell = 0U; cell < 64U; ++cell)
        if (cell_dark(cell) &&
            make_box(app, app->board, cell_x(cell), cell_y(cell), SQUARE_PX,
                     SQUARE_PX, LEVEL_DARK_SQUARE, true, 0U, 0U, 0U) == 0)
            return GM_PLUGIN_ENOMEM;
    /* Highlights sit above the squares and below the pieces. */
    for (index = 0U; index < 2U; ++index) {
        app->last_marks[index] = make_box(app, app->board, 0, 0, SQUARE_PX,
            SQUARE_PX, LEVEL_LAST_DARK, true, 0U, 0U, 0U);
        if (app->last_marks[index] == 0) return GM_PLUGIN_ENOMEM;
        show(app, app->last_marks[index], false);
    }
    app->check_mark = make_box(app, app->board, 0, 0, SQUARE_PX, SQUARE_PX,
                               LEVEL_CHECK, true, 0U, 0U, 4U);
    if (app->check_mark == 0) return GM_PLUGIN_ENOMEM;
    show(app, app->check_mark, false);

    sprite_source(&image, CHESS_PIECE(CHESS_WHITE, CHESS_PAWN));
    for (cell = 0U; cell < 64U; ++cell) {
        app->pieces[cell] = app->ui->image_create(app->board, &image);
        if (app->pieces[cell] == 0) return GM_PLUGIN_ENOMEM;
        app->ui->obj_set_pos(app->pieces[cell],
                             (int16_t)(cell_x(cell) + PIECE_INSET),
                             (int16_t)(cell_y(cell) + PIECE_INSET));
        show(app, app->pieces[cell], false);
    }
    glyph_source(&image, 0U);
    for (index = 0U; index < 8U; ++index) {
        app->rank_glyphs[index] = app->ui->image_create(app->board, &image);
        app->file_glyphs[index] = app->ui->image_create(app->board, &image);
        if (app->rank_glyphs[index] == 0 || app->file_glyphs[index] == 0)
            return GM_PLUGIN_ENOMEM;
        app->ui->obj_set_pos(app->rank_glyphs[index], 2,
                             (int16_t)(index * SQUARE_PX + 2));
        app->ui->obj_set_pos(app->file_glyphs[index],
            (int16_t)(index * SQUARE_PX + SQUARE_PX - 2 - (int)CHESS_GLYPH_WIDTH),
            (int16_t)(BOARD_PX - 2 - (int)CHESS_GLYPH_HEIGHT));
        show(app, app->rank_glyphs[index], false);
        show(app, app->file_glyphs[index], false);
    }
    for (index = 0U; index < DOT_COUNT; ++index) {
        app->dots[index] = make_box(app, app->board, 0, 0, DOT_PX, DOT_PX,
                                    LEVEL_TARGET, true, 0U, 0U, DOT_PX / 2);
        if (app->dots[index] == 0) return GM_PLUGIN_ENOMEM;
        show(app, app->dots[index], false);
    }
    for (index = 0U; index < RING_COUNT; ++index) {
        app->rings[index] = make_box(app, app->board, 0, 0, RING_PX, RING_PX,
                                     0U, false, 3U, LEVEL_TARGET, RING_PX / 2);
        if (app->rings[index] == 0) return GM_PLUGIN_ENOMEM;
        show(app, app->rings[index], false);
    }
    app->selection = make_box(app, app->board, 0, 0, SQUARE_PX, SQUARE_PX,
                              0U, false, 2U, LEVEL_SELECTED, 0U);
    if (app->selection == 0) return GM_PLUGIN_ENOMEM;
    show(app, app->selection, false);
    return create_cursor(app);
}

static gm_plugin_result_t create_panel(chess_app_t *app, int16_t x,
                                       int16_t width, int16_t height)
{
    const int16_t line = app->line_height;
    gm_plugin_lvgl_image_dsc_t image;
    gm_plugin_lvgl_obj_t *title;
    uint8_t index;
    for (index = 0U; index < LABEL_COUNT; ++index) {
        /* Six rows from the top, the two help rows pinned to the bottom. */
        const int16_t y = index < LABEL_HELP_1
            ? (int16_t)(8 + index * line)
            : (int16_t)(height - 8 - (LABEL_COUNT - index) * line);
        app->labels[index] = make_label(app, app->root, x, y, width, line,
                                        LEVEL_TEXT);
        if (app->labels[index] == 0) return GM_PLUGIN_ENOMEM;
    }

    /* Promotion picker covers the status/last/info rows while open. */
    app->promo_panel = make_box(app, app->root, (int16_t)(x - 4),
                                (int16_t)(8 + LABEL_STATUS * line - 2),
                                (int16_t)(width + 4), (int16_t)(3 * line + 4),
                                0U, true, 1U, LEVEL_PANEL_BORDER, 4U);
    if (app->promo_panel == 0) return GM_PLUGIN_ENOMEM;
    title = make_label(app, app->promo_panel, 6, 0, (int16_t)(width - 8), line,
                       LEVEL_TEXT);
    if (title == 0) return GM_PLUGIN_ENOMEM;
    app->ui->label_set_text(title, "Promote to:");
    sprite_source(&image, CHESS_PIECE(CHESS_WHITE, CHESS_QUEEN));
    for (index = 0U; index < 4U; ++index) {
        app->promo_images[index] = app->ui->image_create(app->promo_panel, &image);
        if (app->promo_images[index] == 0) return GM_PLUGIN_ENOMEM;
        app->ui->obj_set_pos(app->promo_images[index],
                             (int16_t)(6 + index * PROMO_SLOT + PIECE_INSET),
                             (int16_t)(line + 2 + PIECE_INSET));
    }
    app->promo_frame = make_box(app, app->promo_panel, 6, (int16_t)(line + 2),
                                SQUARE_PX, SQUARE_PX, 0U, false, 2U,
                                LEVEL_CURSOR, 3U);
    if (app->promo_frame == 0) return GM_PLUGIN_ENOMEM;
    show(app, app->promo_panel, false);
    return GM_PLUGIN_OK;
}

static gm_plugin_result_t create_menu(chess_app_t *app, int16_t board_x,
                                      int16_t screen_height)
{
    int16_t item = app->line_height;
    int16_t height;
    gm_plugin_lvgl_obj_t *title;
    uint8_t index;
    if ((MENU_COUNT + 1) * item + 16 > screen_height - 8)
        item = (int16_t)((screen_height - 24) / (MENU_COUNT + 1));
    app->menu_item_height = item;
    height = (int16_t)((MENU_COUNT + 1) * item + 16);
    app->menu_panel = make_box(app, app->root,
                               (int16_t)(board_x + (BOARD_PX - MENU_WIDTH) / 2),
                               (int16_t)((screen_height - height) / 2),
                               MENU_WIDTH, height, 0U, true, 2U,
                               LEVEL_PANEL_BORDER, 6U);
    if (app->menu_panel == 0) return GM_PLUGIN_ENOMEM;
    title = make_label(app, app->menu_panel, 12, 6, MENU_WIDTH - 24, item,
                       LEVEL_HELP);
    if (title == 0) return GM_PLUGIN_ENOMEM;
    app->ui->label_set_text(title, "Menu");
    app->menu_frame = make_box(app, app->menu_panel, 4, 0, MENU_WIDTH - 12,
                               item, 0U, false, 1U, LEVEL_SELECTED, 4U);
    if (app->menu_frame == 0) return GM_PLUGIN_ENOMEM;
    for (index = 0U; index < MENU_COUNT; ++index) {
        app->menu_labels[index] = make_label(app, app->menu_panel, 12,
            (int16_t)(6 + (index + 1) * item), MENU_WIDTH - 28, item,
            LEVEL_TEXT_DIM);
        if (app->menu_labels[index] == 0) return GM_PLUGIN_ENOMEM;
    }
    show(app, app->menu_panel, false);
    return GM_PLUGIN_OK;
}

static gm_plugin_result_t create_ui(chess_app_t *app)
{
    gm_plugin_display_info_t display;
    gm_plugin_lvgl_obj_t *host_root = app->ui->root_get();
    int16_t board_y;
    int16_t panel_x;
    int16_t panel_width;
    gm_plugin_result_t result;
    if (host_root == 0 || app->host->display_get_info(&display) != GM_PLUGIN_OK)
        return GM_PLUGIN_ESTATE;
    panel_x = BOARD_LEFT + BOARD_PX + PANEL_GAP;
    panel_width = (int16_t)((int)display.width - panel_x - PANEL_RIGHT_MARGIN);
    if (display.height < BOARD_PX + 4 || panel_width < MIN_PANEL_WIDTH)
        return GM_PLUGIN_ENOTSUP;
    board_y = (int16_t)(((int)display.height - BOARD_PX) / 2);

    app->line_height = LINE_FALLBACK;
    if (app->ui->font_get_line_height != 0 && app->ui->font_default != 0) {
        const gm_plugin_lvgl_coord_t height =
            app->ui->font_get_line_height(app->ui->font_default);
        if (height >= LINE_MIN && height <= LINE_MAX)
            app->line_height = (int16_t)height;
    }
    if (app->line_height * LABEL_COUNT + 16 > (int)display.height)
        app->line_height = (int16_t)(((int)display.height - 16) / LABEL_COUNT);

    app->ui->obj_clean(host_root);
    reset_shown(app);
    app->root = make_box(app, host_root, 0, 0, (int16_t)display.width,
                         (int16_t)display.height, 0U, true, 0U, 0U, 0U);
    if (app->root == 0) return GM_PLUGIN_ENOMEM;
    /* Like the SDK games: center the full-screen root in the Host root. */
    app->ui->obj_align(app->root, GM_PLUGIN_LVGL_ALIGN_CENTER, 0, 0);
    result = create_board(app, BOARD_LEFT, board_y);
    if (result == GM_PLUGIN_OK)
        result = create_panel(app, panel_x, panel_width, (int16_t)display.height);
    if (result == GM_PLUGIN_OK)
        result = create_menu(app, BOARD_LEFT, (int16_t)display.height);
    if (result == GM_PLUGIN_OK)
        result = firmware_exit_create(&app->exit_ui, app->ui, app->root,
                                      (int16_t)display.width,
                                      (int16_t)display.height, "Hold to exit");
    return result;
}

/* ---- Head turns ------------------------------------------------------------- */
/* A turn to the right steps forward through the current list and a turn to
 * the left steps back. There are two possible sources, and only one is ever
 * switched on, so a single turn can't count twice:
 *   - raw gyro samples (preferred: Studio's head-motion stick drives these),
 *     read in on_loop and turned into steps by sample_head() below;
 *   - otherwise, the glasses' own LEFT/RIGHT head-gesture events. */

static void start_head(chess_app_t *app)
{
    app->head_source = HEAD_OFF;
    app->turn_sweep = 0;
    app->turn_still_ms = 0U;
    app->turn_latched = false;
    if (!app->head_control || !app->running || app->suspended) return;
    if (app->head_raw_ok &&
        app->host->imu_enable(GM_PLUGIN_IMU_ENABLE_RAW) == GM_PLUGIN_OK)
        app->head_source = HEAD_RAW;
    else if (app->head_gestures_ok &&
             app->host->imu_enable(GM_PLUGIN_IMU_ENABLE_GESTURES) == GM_PLUGIN_OK)
        app->head_source = HEAD_GESTURES;
}

static void stop_head(chess_app_t *app)
{
    if (app->head_source != HEAD_OFF)
        (void)app->host->imu_enable(GM_PLUGIN_IMU_ENABLE_NONE);
    app->head_source = HEAD_OFF;
}

static void head_turn(chess_app_t *app, bool right)
{
    if (app->exit_ui.active) return; /* the hold-to-exit ring is showing */
    app->host->log("chess: input head turn %s -> %s",
                   right ? "right" : "left", right ? "next" : "previous");
    handle_action(app, right ? ACTION_NEXT : ACTION_PREV);
}

static int32_t magnitude(int32_t value) { return value < 0 ? -value : value; }

/* Raw source. The sideways turn rate is gyro X minus gyro Y and the nod rate
 * is gyro Z: the axes the SDK's IMU example plots. While the head turns, the
 * rate is added up over time into a signed "sweep"; once the sweep passes
 * TURN_FIRE in either direction the turn counts, once. After that nothing
 * counts until the head has been still for TURN_SETTLE_MS, which also
 * swallows the swing back to the centre. Stillness, a mostly-vertical
 * movement (a nod) or a change of direction starts the sweep over. */
static void sample_head(chess_app_t *app, uint32_t elapsed_ms)
{
    gm_plugin_imu_sample_t sample;
    int32_t side;
    int32_t nod;
    bool still;
    if (app->host->imu_read(&sample) != GM_PLUGIN_OK) return;
    if (elapsed_ms > TURN_MAX_STEP_MS) elapsed_ms = TURN_MAX_STEP_MS;
    side = (int32_t)sample.gyro_raw[0] - (int32_t)sample.gyro_raw[1];
    nod = sample.gyro_raw[2];
    still = magnitude(side) < TURN_NOISE && magnitude(nod) < TURN_NOISE;

    if (app->turn_latched) {
        if (!still) {
            app->turn_still_ms = 0U;
        } else {
            const uint32_t quiet = app->turn_still_ms + elapsed_ms;
            app->turn_still_ms = (uint16_t)(quiet > TURN_SETTLE_MS
                                            ? TURN_SETTLE_MS : quiet);
        }
        if (app->turn_still_ms >= TURN_SETTLE_MS) {
            app->turn_latched = false;
            app->turn_sweep = 0;
        }
        return;
    }
    if (still || magnitude(side) <= magnitude(nod) ||
        (side > 0 && app->turn_sweep < 0) || (side < 0 && app->turn_sweep > 0))
        app->turn_sweep = 0;
    if (still || magnitude(side) <= magnitude(nod)) return;
    app->turn_sweep += side * (int32_t)elapsed_ms;
    if (magnitude(app->turn_sweep) >= TURN_FIRE) {
        app->turn_latched = true;
        app->turn_still_ms = 0U;
        head_turn(app, app->turn_sweep > 0);
    }
}

/* Gesture source. Only the start of a gesture counts, so one turn moves the
 * cursor exactly once. While the raw source is on, the firmware's turn
 * gestures describe the same movement, so they are swallowed. Nods, shakes
 * and raise/lower are not used. Returns whether the event was handled. */
static bool on_head_gesture(chess_app_t *app, gm_plugin_imu_gesture_t gesture,
                            bool started)
{
    const bool right = gesture == GM_PLUGIN_IMU_GESTURE_RIGHT;
    if (app->head_source == HEAD_OFF ||
        (!right && gesture != GM_PLUGIN_IMU_GESTURE_LEFT))
        return false;
    if (app->head_source == HEAD_GESTURES && started) head_turn(app, right);
    return true;
}

/* ---- Accessory input (Input extension ID 4) -------------------------------- */

static chess_action_t key_action(gm_plugin_input_key_t key, bool repeat)
{
    switch (key) {
    case GM_PLUGIN_INPUT_KEY_UP:
    case GM_PLUGIN_INPUT_KEY_LEFT:
    case GM_PLUGIN_INPUT_KEY_PREV:
    case GM_PLUGIN_INPUT_KEY_PAGE_UP:
    case GM_PLUGIN_INPUT_KEY_SCROLL_UP:
    case GM_PLUGIN_INPUT_KEY_GAMEPAD_L1:
        return ACTION_PREV;
    case GM_PLUGIN_INPUT_KEY_DOWN:
    case GM_PLUGIN_INPUT_KEY_RIGHT:
    case GM_PLUGIN_INPUT_KEY_NEXT:
    case GM_PLUGIN_INPUT_KEY_PAGE_DOWN:
    case GM_PLUGIN_INPUT_KEY_SCROLL_DOWN:
    case GM_PLUGIN_INPUT_KEY_GAMEPAD_R1:
        return ACTION_NEXT;
    default:
        break;
    }
    if (repeat) return ACTION_NONE; /* only navigation keys auto-repeat */
    switch (key) {
    case GM_PLUGIN_INPUT_KEY_SELECT:
    case GM_PLUGIN_INPUT_KEY_PLAY_PAUSE:
    case GM_PLUGIN_INPUT_KEY_MOUSE_LEFT:
    case GM_PLUGIN_INPUT_KEY_GAMEPAD_A:
        return ACTION_SELECT;
    case GM_PLUGIN_INPUT_KEY_BACK:
    case GM_PLUGIN_INPUT_KEY_MOUSE_RIGHT:
    case GM_PLUGIN_INPUT_KEY_GAMEPAD_B:
    case GM_PLUGIN_INPUT_KEY_DOUBLE:
        return ACTION_CANCEL;
    case GM_PLUGIN_INPUT_KEY_MENU:
    case GM_PLUGIN_INPUT_KEY_GAMEPAD_START:
    case GM_PLUGIN_INPUT_KEY_GAMEPAD_SELECT:
    case GM_PLUGIN_INPUT_KEY_LONG:
        return ACTION_MENU;
    default:
        return ACTION_NONE;
    }
}

static chess_action_t touch_action(gm_plugin_input_key_t key)
{
    switch (key) {
    case GM_PLUGIN_INPUT_KEY_TOUCH_SWIPE_RIGHT:
    case GM_PLUGIN_INPUT_KEY_TOUCH_SWIPE_DOWN:
        return ACTION_NEXT;
    case GM_PLUGIN_INPUT_KEY_TOUCH_SWIPE_LEFT:
    case GM_PLUGIN_INPUT_KEY_TOUCH_SWIPE_UP:
        return ACTION_PREV;
    case GM_PLUGIN_INPUT_KEY_TOUCH_TAP:
        return ACTION_SELECT;
    case GM_PLUGIN_INPUT_KEY_TOUCH_DOUBLE_TAP:
        return ACTION_CANCEL;
    case GM_PLUGIN_INPUT_KEY_TOUCH_LONG_PRESS:
        return ACTION_MENU;
    default:
        return ACTION_NONE;
    }
}

/* Air-mouse style rings send relative motion: every REL_STEP counts along
 * the dominant axis moves the cursor one step (right/down = next). */
static chess_action_t relative_action(chess_app_t *app,
                                      const gm_plugin_input_event_t *event)
{
    const int32_t value = event->value;
    if (event->axis == GM_PLUGIN_INPUT_AXIS_WHEEL && value != 0)
        return value > 0 ? ACTION_PREV : ACTION_NEXT; /* positive = scroll up */
    if (event->axis == GM_PLUGIN_INPUT_AXIS_HWHEEL && value != 0)
        return value > 0 ? ACTION_NEXT : ACTION_PREV;
    if (event->axis == GM_PLUGIN_INPUT_AXIS_X) app->rel_x += value;
    else if (event->axis == GM_PLUGIN_INPUT_AXIS_Y) app->rel_y += value;
    else return ACTION_NONE;
    app->rel_idle_ms = 0U;
    if (app->rel_x >= REL_STEP || app->rel_y >= REL_STEP) {
        app->rel_x = 0;
        app->rel_y = 0;
        return ACTION_NEXT;
    }
    if (app->rel_x <= -REL_STEP || app->rel_y <= -REL_STEP) {
        app->rel_x = 0;
        app->rel_y = 0;
        return ACTION_PREV;
    }
    return ACTION_NONE;
}

/* Gamepad sticks and hats: one step per push past half travel. */
static chess_action_t stick_action(chess_app_t *app,
                                   const gm_plugin_input_event_t *event)
{
    const int32_t value = event->norm_value;
    int8_t state;
    uint8_t axis;
    if (event->source != GM_PLUGIN_INPUT_SOURCE_GAMEPAD) return ACTION_NONE;
    if (event->axis == GM_PLUGIN_INPUT_AXIS_X || event->axis == GM_PLUGIN_INPUT_AXIS_HAT_X)
        axis = 0U;
    else if (event->axis == GM_PLUGIN_INPUT_AXIS_Y || event->axis == GM_PLUGIN_INPUT_AXIS_HAT_Y)
        axis = 1U;
    else
        return ACTION_NONE;
    state = value > 500 ? 1 : value < -500 ? -1 :
            (value > -300 && value < 300) ? 0 : app->stick_state[axis];
    if (state == app->stick_state[axis]) return ACTION_NONE;
    app->stick_state[axis] = state;
    if (state > 0) return ACTION_NEXT;
    if (state < 0) return ACTION_PREV;
    return ACTION_NONE;
}

static void on_input(void *context, const gm_plugin_input_event_t *event)
{
    chess_app_t *app = context;
    chess_action_t action = ACTION_NONE;
    gm_plugin_input_classes_t category;
    bool discrete = false;
    if (app == 0 || event == 0 || event->struct_size < sizeof(*event) ||
        !app->input_active || app->exiting)
        return;
    category = gm_plugin_input_event_class(event);
    if (category == GM_PLUGIN_INPUT_CLASS_KEY) {
        if (event->phase == GM_PLUGIN_INPUT_PHASE_DOWN ||
            event->phase == GM_PLUGIN_INPUT_PHASE_REPEAT) {
            action = key_action(event->key,
                                event->phase == GM_PLUGIN_INPUT_PHASE_REPEAT);
            discrete = event->phase == GM_PLUGIN_INPUT_PHASE_DOWN;
        }
    } else if (category == GM_PLUGIN_INPUT_CLASS_TOUCH) {
        /* Host-recognized gestures arrive as a DOWN pulse. Raw contacts and
         * movement are ignored so a swipe never also counts as a tap. */
        if (event->phase == GM_PLUGIN_INPUT_PHASE_DOWN) {
            action = touch_action(event->key);
            discrete = event->key != GM_PLUGIN_INPUT_KEY_TOUCH_DOWN;
        }
    } else if (category == GM_PLUGIN_INPUT_CLASS_REL) {
        if (event->phase == GM_PLUGIN_INPUT_PHASE_MOVE)
            action = relative_action(app, event);
    } else if (category == GM_PLUGIN_INPUT_CLASS_ABS) {
        if (event->phase == GM_PLUGIN_INPUT_PHASE_MOVE)
            action = stick_action(app, event);
    }
    /* Log button-like inputs so you can see what your ring actually sends
     * in Studio's glasses log (and adjust key_action/touch_action). */
    if (discrete)
        app->host->log("chess: input key=%u source=%u usage=%u:%u -> %s",
                       (unsigned int)event->key, (unsigned int)event->source,
                       (unsigned int)event->usage_page,
                       (unsigned int)event->usage_id,
                       action == ACTION_NEXT ? "next" :
                       action == ACTION_PREV ? "previous" :
                       action == ACTION_SELECT ? "select" :
                       action == ACTION_CANCEL ? "cancel" :
                       action == ACTION_MENU ? "menu" : "unmapped");
    handle_action(app, action);
}

static void subscribe_input(chess_app_t *app)
{
    app->input_active = false;
    app->rel_x = 0;
    app->rel_y = 0;
    app->stick_state[0] = 0;
    app->stick_state[1] = 0;
    if (app->input != 0 &&
        app->input->subscribe(GM_PLUGIN_INPUT_CLASS_ALL, on_input, app) ==
            GM_PLUGIN_OK)
        app->input_active = true;
}

/* ---- Lifecycle ------------------------------------------------------------- */

static gm_plugin_result_t plugin_start(void *context)
{
    chess_app_t *app = context;
    gm_plugin_result_t result = example_call_ui_start(&s_call_ui);
    if (result != GM_PLUGIN_OK) return result;
    if (!app->game_ready) {
        app->show_coords = true;
        app->head_control = true;
        app->flipped = false;
        new_game(app);
        app->game_ready = true;
    }
    app->exiting = false;
    app->suspended = false;
    app->menu_armed = false;
    forget_ui(app);
    result = create_ui(app);
    if (result != GM_PLUGIN_OK) {
        gm_plugin_lvgl_obj_t *host_root = app->ui->root_get();
        if (host_root != 0) app->ui->obj_clean(host_root);
        forget_ui(app);
        example_call_ui_stop(&s_call_ui);
        return result;
    }
    app->running = true;
    start_head(app);
    subscribe_input(app);
    render(app);
    app->host->log("chess: started (input extension %s, head turns %s)",
                   app->input_active ? "on" : "off",
                   app->head_source == HEAD_RAW ? "on, gyro" :
                   app->head_source == HEAD_GESTURES ? "on, gestures" : "off");
    return GM_PLUGIN_OK;
}

static void tick_clock(chess_app_t *app, uint32_t elapsed_ms)
{
    uint8_t side;
    if (app->menu_open || app->suspended || chess_game_over(&app->game)) return;
    side = app->game.position.side;
    if (app->clock_ms[side] < CLOCK_MAX_MS) app->clock_ms[side] += elapsed_ms;
    if (app->clock_ms[side] / 1000U != app->shown_seconds[side])
        render_clocks(app);
}

static void plugin_loop(void *context, uint32_t elapsed_ms)
{
    chess_app_t *app = context;
    if (!app->running || app->exiting || app->exit_ui.committed) return;
    if (firmware_exit_complete(&app->exit_ui, app->ui,
                               app->host->monotonic_ms())) {
        request_exit(app);
        return;
    }
    if (elapsed_ms > 250U) elapsed_ms = 250U;
    tick_clock(app, elapsed_ms);
    app->rel_idle_ms += elapsed_ms;
    if (app->rel_idle_ms >= REL_IDLE_RESET_MS) {
        app->rel_x = 0;
        app->rel_y = 0;
        app->rel_idle_ms = 0U;
    }
    if (app->head_source == HEAD_RAW) sample_head(app, elapsed_ms);
}

static bool plugin_event(void *context, const gm_plugin_event_t *event)
{
    chess_app_t *app = context;
    gm_plugin_button_action_t action;
    gm_plugin_button_t button;
    if (event == 0) return false;
    if (event->type == GM_PLUGIN_EVENT_IMU_GESTURE) {
        if (!app->running || app->exiting || app->exit_ui.committed) return false;
        return on_head_gesture(app, event->data.imu_gesture.gesture,
                               event->data.imu_gesture.active);
    }
    if (event->type != GM_PLUGIN_EVENT_BUTTON) return false;
    if (!app->running || app->exiting || app->exit_ui.committed) return true;
    action = event->data.button.action;
    button = event->data.button.button;
    if (button == GM_PLUGIN_BUTTON_PRIMARY) {
        switch (action) {
        case GM_PLUGIN_BUTTON_ACTION_LONG:
        case GM_PLUGIN_BUTTON_ACTION_VERY_LONG:
            firmware_exit_begin(&app->exit_ui, app->ui, app->host->monotonic_ms());
            return true;
        case GM_PLUGIN_BUTTON_ACTION_RELEASE:
            firmware_exit_cancel(&app->exit_ui, app->ui);
            return true;
        case GM_PLUGIN_BUTTON_ACTION_SINGLE:
            handle_action(app, ACTION_SELECT);
            return true;
        case GM_PLUGIN_BUTTON_ACTION_DOUBLE:
            handle_action(app, ACTION_CANCEL);
            return true;
        case GM_PLUGIN_BUTTON_ACTION_TRIPLE:
            handle_action(app, ACTION_MENU);
            return true;
        default:
            return false;
        }
    }
    if (action != GM_PLUGIN_BUTTON_ACTION_TRIGGER) return false;
    switch (button) {
    case GM_PLUGIN_BUTTON_UP:
    case GM_PLUGIN_BUTTON_LEFT:
    case GM_PLUGIN_BUTTON_PAGE_UP:
    case GM_PLUGIN_BUTTON_SCROLL_UP:
        handle_action(app, ACTION_PREV);
        return true;
    case GM_PLUGIN_BUTTON_DOWN:
    case GM_PLUGIN_BUTTON_RIGHT:
    case GM_PLUGIN_BUTTON_PAGE_DOWN:
    case GM_PLUGIN_BUTTON_SCROLL_DOWN:
        handle_action(app, ACTION_NEXT);
        return true;
    case GM_PLUGIN_BUTTON_BACK:
        handle_action(app, ACTION_CANCEL);
        return true;
    default:
        return false; /* HOME and unknown buttons stay with the system */
    }
}

static void plugin_suspend(void *context)
{
    chess_app_t *app = context;
    if (app->exit_ui.committed) return;
    firmware_exit_cancel(&app->exit_ui, app->ui);
    app->suspended = true;
    app->input_active = false; /* the Host pauses the subscription */
    stop_head(app);
}

static void plugin_resume(void *context)
{
    chess_app_t *app = context;
    if (app->exit_ui.committed) return;
    app->suspended = false;
    subscribe_input(app);
    start_head(app);
}

static void plugin_stop(void *context)
{
    chess_app_t *app = context;
    gm_plugin_lvgl_obj_t *host_root;
    example_call_ui_stop(&s_call_ui);
    app->running = false;
    app->input_active = false;
    if (app->input != 0) app->input->unsubscribe();
    stop_head(app);
    host_root = app->ui->root_get();
    if (host_root != 0) app->ui->obj_clean(host_root);
    forget_ui(app);
    app->menu_open = false;
    app->exiting = false;
}

gm_plugin_result_t gm_plugin_entry(const gm_plugin_host_api_t *host,
                                   gm_plugin_descriptor_t *plugin)
{
    const gm_plugin_lvgl_api_t *ui;
    chess_app_t *app = &s_app;
    if (host == 0 || plugin == 0 ||
        host->struct_size < GM_PLUGIN_HOST_API_MIN_SIZE ||
        !GM_PLUGIN_VERSION_COMPATIBLE(host->abi_version,
                                      GM_PLUGIN_ABI_MIN_VERSION) ||
        plugin->struct_size < GM_PLUGIN_DESCRIPTOR_MIN_SIZE ||
        (host->capabilities & GM_PLUGIN_CAP_BUTTON) == 0U ||
        host->graphics.lvgl == 0 || host->display_get_info == 0 ||
        host->monotonic_ms == 0 || host->app_exit == 0 || host->log == 0)
        return GM_PLUGIN_EVERSION;
    ui = host->graphics.lvgl;
    /* Piece sprites need the LVGL 1.1 indexed-image entries. Check the table
     * size before reading any 1.1 function pointer. */
    if (ui->struct_size < GM_PLUGIN_LVGL_API_1_1_SIZE ||
        !GM_PLUGIN_VERSION_COMPATIBLE(ui->api_version, GM_PLUGIN_VERSION(1U, 1U)) ||
        ui->root_get == 0 || ui->obj_create == 0 || ui->obj_clean == 0 ||
        ui->obj_set_pos == 0 || ui->obj_set_size == 0 || ui->obj_align == 0 ||
        ui->obj_add_flag == 0 || ui->obj_clear_flag == 0 ||
        ui->style_set == 0 || ui->label_create == 0 ||
        ui->label_set_text == 0 || ui->label_set_long_mode == 0 ||
        ui->image_create == 0 || ui->image_set_source == 0)
        return GM_PLUGIN_EVERSION;
    app->host = host;
    app->ui = ui;
    (void)gm_plugin_input_get(host, &app->input);
    app->head_raw_ok = (host->capabilities & GM_PLUGIN_CAP_IMU_RAW) != 0U &&
                       host->imu_enable != 0 && host->imu_read != 0;
    app->head_gestures_ok = (host->capabilities & GM_PLUGIN_CAP_IMU_EVENTS) != 0U &&
                            host->imu_enable != 0;
    app->head_available = app->head_raw_ok || app->head_gestures_ok;
    plugin->abi_version = GM_PLUGIN_ABI_MIN_VERSION;
    plugin->context = app;
    s_call_ui.host = host;
    plugin->on_start = plugin_start;
    plugin->on_resume = plugin_resume;
    plugin->on_loop = plugin_loop;
    plugin->on_event = plugin_event;
    plugin->on_suspend = plugin_suspend;
    plugin->on_stop = plugin_stop;
    return GM_PLUGIN_OK;
}
