/* Simulated MemoMind Host for HUD Chess.
 *
 * Runs the real plugin source natively against a recording LVGL and Host
 * table (the same approach as GlassSDK/tests/test_game_parity.c), drives it
 * with scripted button, accessory, touch and head-motion input, checks the
 * behavior, and optionally writes screen dumps that render_scene.py turns
 * into PNG previews.
 *
 * This checks plugin logic, layout and lifecycle. It does not emulate the
 * firmware's real LVGL drawing, fonts or timing: use Studio for that.
 *
 *   cc -std=c11 -g -Wall -Wextra -Werror -fsanitize=address,undefined \
 *      -I include tests/chess/sim_host.c -o /tmp/sim_host
 *   /tmp/sim_host [dump-directory]
 */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "gm_plugin_lvgl_api.h"
#include "gm_plugin_system_events.h"
#include "gm_plugin_input.h"

/* ---- Recording LVGL ------------------------------------------------------- */

enum { KIND_OBJ, KIND_LABEL, KIND_IMAGE };

struct _lv_obj_t {
    struct _lv_obj_t *parent;
    int kind;
    int32_t x, y, w, h;
    int sized;
    gm_plugin_lvgl_align_t alignment;
    uint32_t flags;
    gm_plugin_lvgl_style_value_t style[128];
    char text[256];
    gm_plugin_lvgl_image_dsc_t image;
};

struct _lv_font_t { int unused; };

#define MAX_OBJECTS 4096
static struct _lv_obj_t objects[MAX_OBJECTS];
static unsigned object_count = 1; /* objects[0] is the Host-owned root */
static unsigned fail_at;
static unsigned image_failures;
static const struct _lv_font_t fake_font = {0};
static int failures;

#define CHECK(condition) do { \
    if (!(condition)) { \
        fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #condition); \
        ++failures; \
    } \
} while (0)

/* The plugin under test. Its statics (s_app) are visible to the checks. */
#include "../../examples/game/chess/chess_rules.c"
#include "../../examples/game/chess/chess_game.c"
#include "../../examples/game/chess/chess_plugin.c"

static int valid_object(const gm_plugin_lvgl_obj_t *object)
{
    return object >= &objects[0] && object < &objects[object_count];
}

static gm_plugin_lvgl_obj_t *root_get(void) { return &objects[0]; }

static gm_plugin_lvgl_obj_t *create_kind(gm_plugin_lvgl_obj_t *parent, int kind)
{
    gm_plugin_lvgl_obj_t *object;
    if (!valid_object(parent)) { CHECK(!"create with invalid parent"); return NULL; }
    if (fail_at != 0 && object_count >= fail_at) return NULL;
    if (object_count >= MAX_OBJECTS) { CHECK(!"too many objects"); return NULL; }
    object = &objects[object_count++];
    memset(object, 0, sizeof(*object));
    object->parent = parent;
    object->kind = kind;
    object->w = 100;  /* LVGL's default lv_obj size; labels size to content */
    object->h = 100;
    /* Default theme padding/border/background that a careless plugin would
     * inherit; the renderer shows it, so the plugin must override it. */
    object->style[GM_PLUGIN_LVGL_STYLE_PAD_LEFT].num = kind == KIND_OBJ ? 8 : 0;
    object->style[GM_PLUGIN_LVGL_STYLE_PAD_TOP].num = kind == KIND_OBJ ? 8 : 0;
    object->style[GM_PLUGIN_LVGL_STYLE_BG_OPA].num = kind == KIND_OBJ ? 255 : 0;
    object->style[GM_PLUGIN_LVGL_STYLE_BG_COLOR].color.full = kind == KIND_OBJ ? 0xFF : 0;
    object->style[GM_PLUGIN_LVGL_STYLE_BORDER_WIDTH].num = kind == KIND_OBJ ? 2 : 0;
    object->style[GM_PLUGIN_LVGL_STYLE_BORDER_COLOR].color.full = 0x80;
    object->style[GM_PLUGIN_LVGL_STYLE_TEXT_COLOR].color.full = 0xFF;
    return object;
}

static gm_plugin_lvgl_obj_t *obj_create(gm_plugin_lvgl_obj_t *parent) { return create_kind(parent, KIND_OBJ); }
static gm_plugin_lvgl_obj_t *label_create(gm_plugin_lvgl_obj_t *parent) { return create_kind(parent, KIND_LABEL); }
static void obj_clean(gm_plugin_lvgl_obj_t *object) { CHECK(object == root_get()); object_count = 1; }
static void obj_set_pos(gm_plugin_lvgl_obj_t *o, gm_plugin_lvgl_coord_t x, gm_plugin_lvgl_coord_t y)
{ CHECK(valid_object(o)); o->x = x; o->y = y; o->alignment = 0; }
static void obj_set_size(gm_plugin_lvgl_obj_t *o, gm_plugin_lvgl_coord_t w, gm_plugin_lvgl_coord_t h)
{ CHECK(valid_object(o) && w >= 0 && h >= 0); o->w = w; o->h = h; o->sized = 1; }
static void obj_align(gm_plugin_lvgl_obj_t *o, gm_plugin_lvgl_align_t a, gm_plugin_lvgl_coord_t x, gm_plugin_lvgl_coord_t y)
{ CHECK(valid_object(o)); o->alignment = a; o->x = x; o->y = y; }
static void obj_add_flag(gm_plugin_lvgl_obj_t *o, gm_plugin_lvgl_flag_t f) { CHECK(valid_object(o)); o->flags |= f; }
static void obj_clear_flag(gm_plugin_lvgl_obj_t *o, gm_plugin_lvgl_flag_t f) { CHECK(valid_object(o)); o->flags &= ~f; }
static void style_set(gm_plugin_lvgl_obj_t *o, gm_plugin_lvgl_style_prop_t p,
                      gm_plugin_lvgl_style_value_t v, gm_plugin_lvgl_selector_t s)
{ CHECK(valid_object(o) && p < 128); (void)s; o->style[p] = v; }
static void label_set_text(gm_plugin_lvgl_obj_t *o, const char *text)
{
    CHECK(valid_object(o) && o->kind == KIND_LABEL && text != NULL);
    if (text == NULL) return;
    CHECK(strlen(text) < sizeof(o->text));
    snprintf(o->text, sizeof(o->text), "%s", text);
}
static void label_set_long_mode(gm_plugin_lvgl_obj_t *o, gm_plugin_lvgl_label_mode_t m)
{ CHECK(valid_object(o) && o->kind == KIND_LABEL); (void)m; }
static gm_plugin_lvgl_coord_t font_line_height(const gm_plugin_lvgl_font_t *f) { (void)f; return 34; }

static int image_valid(const gm_plugin_lvgl_image_dsc_t *d)
{
    return d != NULL && d->struct_size >= GM_PLUGIN_LVGL_IMAGE_DSC_MIN_SIZE &&
           d->format == GM_PLUGIN_LVGL_IMAGE_INDEXED_4BIT && d->reserved == 0 &&
           d->width > 0 && d->height > 0 && d->data != NULL &&
           ((uintptr_t)d->data & 3U) == 0 &&
           d->data_size == 64U + ((d->width + 1U) / 2U) * d->height;
}
static gm_plugin_lvgl_obj_t *image_create(gm_plugin_lvgl_obj_t *parent, const gm_plugin_lvgl_image_dsc_t *d)
{
    gm_plugin_lvgl_obj_t *o;
    if (!image_valid(d)) { ++image_failures; return NULL; }
    o = create_kind(parent, KIND_IMAGE);
    if (o == NULL) return NULL;
    o->image = *d;
    o->w = d->width;
    o->h = d->height;
    o->style[GM_PLUGIN_LVGL_STYLE_BG_OPA].num = 0;
    o->style[GM_PLUGIN_LVGL_STYLE_BORDER_WIDTH].num = 0;
    o->style[GM_PLUGIN_LVGL_STYLE_PAD_LEFT].num = 0;
    o->style[GM_PLUGIN_LVGL_STYLE_PAD_TOP].num = 0;
    return o;
}
static gm_plugin_result_t image_set_source(gm_plugin_lvgl_obj_t *o, const gm_plugin_lvgl_image_dsc_t *d)
{
    if (!valid_object(o) || o->kind != KIND_IMAGE || !image_valid(d)) {
        ++image_failures;
        return GM_PLUGIN_EINVAL;
    }
    o->image = *d;
    return GM_PLUGIN_OK;
}

static gm_plugin_lvgl_api_t ui = {
    .struct_size = sizeof(gm_plugin_lvgl_api_t),
    .api_version = GM_PLUGIN_LVGL_API_VERSION,
    .root_get = root_get, .obj_create = obj_create, .obj_clean = obj_clean,
    .obj_set_pos = obj_set_pos, .obj_set_size = obj_set_size, .obj_align = obj_align,
    .obj_add_flag = obj_add_flag, .obj_clear_flag = obj_clear_flag,
    .style_set = style_set, .label_create = label_create,
    .label_set_text = label_set_text, .label_set_long_mode = label_set_long_mode,
    .font_default = &fake_font, .font_large = &fake_font,
    .font_get_line_height = font_line_height,
    .image_create = image_create, .image_set_source = image_set_source,
};

/* ---- Host services ------------------------------------------------------------ */

static uint32_t clock_ms = 1000;
static unsigned exits;
static uint16_t display_w = 600, display_h = 350;
static gm_plugin_imu_modes_t imu_mode;
static gm_plugin_imu_sample_t imu_sample;
static int deny_imu;
static char last_log[256];
static unsigned log_count;
static int verbose;

static void host_log(const char *format, ...)
{
    va_list args;
    va_start(args, format);
    vsnprintf(last_log, sizeof(last_log), format, args);
    va_end(args);
    ++log_count;
    if (verbose) printf("  [log] %s\n", last_log);
}
static uint32_t monotonic(void) { return clock_ms; }
static gm_plugin_result_t display_info(gm_plugin_display_info_t *info)
{
    memset(info, 0, sizeof(*info));
    info->width = display_w;
    info->height = display_h;
    info->refresh_hz = 30;
    info->pixel_format = GM_PLUGIN_PIXEL_GRAY_4;
    info->logical_display_count = 1;
    return GM_PLUGIN_OK;
}
static gm_plugin_result_t imu_enable(gm_plugin_imu_modes_t modes)
{
    if (deny_imu && modes != 0) return GM_PLUGIN_EIO;
    imu_mode = modes;
    return GM_PLUGIN_OK;
}
static gm_plugin_result_t imu_read(gm_plugin_imu_sample_t *sample)
{
    if ((imu_mode & GM_PLUGIN_IMU_ENABLE_RAW) == 0) return GM_PLUGIN_ESTATE;
    *sample = imu_sample;
    return GM_PLUGIN_OK;
}
static void app_exit(void) { ++exits; }

/* System events (phone-call overlay). */
static gm_plugin_system_event_callback_t call_callback;
static void *call_context;
static bool call_active;
static void send_call(bool active)
{
    gm_plugin_system_event_t event;
    memset(&event, 0, sizeof(event));
    event.struct_size = sizeof(event);
    event.type = GM_PLUGIN_SYSTEM_EVENT_CALL_UI;
    event.active = active;
    call_active = active;
    if (call_callback) call_callback(call_context, &event);
}
static gm_plugin_result_t events_subscribe(gm_plugin_system_event_callback_t cb, void *ctx)
{ call_callback = cb; call_context = ctx; send_call(call_active); return GM_PLUGIN_OK; }
static void events_unsubscribe(void) { call_callback = NULL; }
static const gm_plugin_system_events_extension_api_t events_api = {events_subscribe, events_unsubscribe};

/* Input extension (ID 4). */
static gm_plugin_input_callback_t input_callback;
static void *input_context;
static gm_plugin_input_classes_t input_classes;
static int input_available = 1;
static gm_plugin_result_t input_subscribe(gm_plugin_input_classes_t classes,
                                          gm_plugin_input_callback_t cb, void *ctx)
{
    if (classes == 0 || classes > GM_PLUGIN_INPUT_CLASS_ALL || cb == NULL) return GM_PLUGIN_EINVAL;
    input_classes = classes; input_callback = cb; input_context = ctx;
    return GM_PLUGIN_OK;
}
static void input_unsubscribe(void) { input_callback = NULL; input_classes = 0; }
static const gm_plugin_input_extension_api_t input_api = {input_subscribe, input_unsubscribe};

static gm_plugin_result_t extension_get(gm_plugin_extension_id_t id, const void **api)
{
    *api = NULL;
    if (id == GM_PLUGIN_EXTENSION_SYSTEM_EVENTS) *api = &events_api;
    if (id == GM_PLUGIN_EXTENSION_INPUT && input_available) *api = &input_api;
    return *api ? GM_PLUGIN_OK : GM_PLUGIN_ENOTSUP;
}

static gm_plugin_host_api_t host;
static gm_plugin_descriptor_t plugin;

static void setup_host(void)
{
    memset(&host, 0, sizeof(host));
    host.struct_size = sizeof(host);
    host.abi_version = GM_PLUGIN_ABI_VERSION;
    host.capabilities = GM_PLUGIN_CAP_DISPLAY_BITMAP | GM_PLUGIN_CAP_BUTTON |
                        GM_PLUGIN_CAP_IMU_EVENTS | GM_PLUGIN_CAP_IMU_RAW |
                        GM_PLUGIN_CAP_BLUETOOTH | GM_PLUGIN_CAP_LOCALE;
    host.log = host_log;
    host.monotonic_ms = monotonic;
    host.display_get_info = display_info;
    host.graphics.lvgl = &ui;
    host.imu_enable = imu_enable;
    host.imu_read = imu_read;
    host.app_exit = app_exit;
    host.extension_get = extension_get;
}

static gm_plugin_result_t load_plugin(void)
{
    memset(&plugin, 0, sizeof(plugin));
    plugin.struct_size = sizeof(plugin);
    return gm_plugin_entry(&host, &plugin);
}

/* ---- Input helpers ---------------------------------------------------------- */

static void button(gm_plugin_button_t b, gm_plugin_button_action_t a)
{
    gm_plugin_event_t event;
    memset(&event, 0, sizeof(event));
    event.struct_size = sizeof(event);
    event.type = GM_PLUGIN_EVENT_BUTTON;
    event.timestamp_ms = clock_ms;
    event.data.button.button = b;
    event.data.button.action = a;
    (void)plugin.on_event(plugin.context, &event);
}
static bool gesture(gm_plugin_imu_gesture_t g, bool active)
{
    gm_plugin_event_t event;
    memset(&event, 0, sizeof(event));
    event.struct_size = sizeof(event);
    event.type = GM_PLUGIN_EVENT_IMU_GESTURE;
    event.timestamp_ms = clock_ms;
    event.data.imu_gesture.gesture = g;
    event.data.imu_gesture.active = active;
    return plugin.on_event(plugin.context, &event);
}
static void click(void) { button(GM_PLUGIN_BUTTON_PRIMARY, GM_PLUGIN_BUTTON_ACTION_SINGLE); }
static void double_click(void) { button(GM_PLUGIN_BUTTON_PRIMARY, GM_PLUGIN_BUTTON_ACTION_DOUBLE); }
static void next(void) { button(GM_PLUGIN_BUTTON_RIGHT, GM_PLUGIN_BUTTON_ACTION_TRIGGER); }
static void prev(void) { button(GM_PLUGIN_BUTTON_LEFT, GM_PLUGIN_BUTTON_ACTION_TRIGGER); }

static void raw_input(gm_plugin_input_key_t key, gm_plugin_input_phase_t phase,
                      gm_plugin_input_source_t source, gm_plugin_input_axis_t axis,
                      int32_t value)
{
    gm_plugin_input_event_t event;
    memset(&event, 0, sizeof(event));
    event.struct_size = sizeof(event);
    event.key = key; event.phase = phase; event.source = source;
    event.axis = axis; event.value = value; event.norm_value = value;
    event.timestamp_ms = clock_ms;
    CHECK(input_callback != NULL);
    if (input_callback) input_callback(input_context, &event);
}

static void tick(uint32_t ms)
{
    while (ms > 0) {
        uint32_t step = ms > 20 ? 20 : ms;
        clock_ms += step;
        plugin.on_loop(plugin.context, step);
        ms -= step;
    }
}

static uint8_t sq(const char *name) { return CHESS_SQUARE(name[0] - 'a', name[1] - '1'); }

/* Press NEXT until the cursor reaches `name` (as a user cycling would). */
static int go_to(const char *name)
{
    int presses;
    for (presses = 0; presses < 70; ++presses) {
        if (cursor_square(&s_app) == sq(name)) return presses;
        next();
    }
    fprintf(stderr, "cursor never reached %s\n", name);
    ++failures;
    return -1;
}

static void move(const char *from, const char *to)
{
    go_to(from);
    click();
    CHECK(s_app.mode == MODE_PICK_TARGET || s_app.mode == MODE_PROMOTION);
    go_to(to);
    click();
}

static const char *label(int index) { return s_app.labels[index]->text; }
static int hidden(const gm_plugin_lvgl_obj_t *o)
{
    for (; o != NULL; o = o->parent)
        if (o->flags & GM_PLUGIN_LVGL_FLAG_HIDDEN) return 1;
    return 0;
}

/* Every screen cell shows exactly the piece on its logical square. */
static void verify_board(void)
{
    uint8_t cell;
    for (cell = 0; cell < 64; ++cell) {
        const uint8_t piece = s_app.game.position.board[square_of(&s_app, cell)];
        const gm_plugin_lvgl_obj_t *image = s_app.pieces[cell];
        if (piece == CHESS_EMPTY) {
            CHECK(image->flags & GM_PLUGIN_LVGL_FLAG_HIDDEN);
        } else {
            const uint8_t index = (uint8_t)(CHESS_COLOR_OF(piece) * 6 + CHESS_TYPE_OF(piece) - 1);
            CHECK(!(image->flags & GM_PLUGIN_LVGL_FLAG_HIDDEN));
            CHECK(image->image.data == chess_sprite_pixels[index]);
            CHECK(image->x == cell_x(cell) + PIECE_INSET && image->y == cell_y(cell) + PIECE_INSET);
        }
    }
}

/* ---- Scene dump for render_scene.py ---------------------------------------- */

static const char *dump_dir;

static void absolute(const gm_plugin_lvgl_obj_t *o, int32_t *x, int32_t *y)
{
    int32_t px = 0, py = 0, pw = display_w, ph = display_h, inset = 0, pad = 0;
    int32_t rx = o->x, ry = o->y;
    if (o->parent != NULL) {
        absolute(o->parent, &px, &py);
        /* The Host root fills the display; the fake never sizes objects[0]. */
        pw = o->parent == &objects[0] ? display_w : o->parent->w;
        ph = o->parent == &objects[0] ? display_h : o->parent->h;
        inset = o->parent->style[GM_PLUGIN_LVGL_STYLE_BORDER_WIDTH].num;
        pad = o->parent->style[GM_PLUGIN_LVGL_STYLE_PAD_LEFT].num;
    } else {
        *x = 0; *y = 0;
        return;
    }
    if (o->alignment == GM_PLUGIN_LVGL_ALIGN_CENTER) {
        rx += (pw - 2 * inset - 2 * pad - o->w) / 2;
        ry += (ph - 2 * inset - 2 * pad - o->h) / 2;
    } else if (o->alignment == GM_PLUGIN_LVGL_ALIGN_BOTTOM_MID) {
        rx += (pw - 2 * inset - 2 * pad - o->w) / 2;
        ry += ph - 2 * inset - 2 * pad - o->h;
    }
    /* LVGL 8 places children inside the parent's border and padding. */
    *x = px + inset + pad + rx;
    *y = py + inset + o->parent->style[GM_PLUGIN_LVGL_STYLE_PAD_TOP].num + ry;
}

static void dump_scene(const char *name)
{
    char path[512];
    FILE *file;
    unsigned i;
    if (dump_dir == NULL) return;
    snprintf(path, sizeof(path), "%s/%s.json", dump_dir, name);
    file = fopen(path, "w");
    if (file == NULL) { perror(path); ++failures; return; }
    fprintf(file, "{\"width\":%u,\"height\":%u,\"objects\":[\n", display_w, display_h);
    for (i = 0; i < object_count; ++i) {
        gm_plugin_lvgl_obj_t *o = &objects[i];
        int32_t x, y, w = o->w, h = o->h;
        const char *t;
        absolute(o, &x, &y);
        if (i == 0) { w = display_w; h = display_h; }
        if (o->kind == KIND_LABEL && !o->sized) { w = (int32_t)strlen(o->text) * 10; h = 34; }
        fprintf(file, "%s{\"id\":%u,\"parent\":%d,\"kind\":%d,\"x\":%d,\"y\":%d,\"w\":%d,\"h\":%d,"
                "\"hidden\":%d,\"bg\":%u,\"bg_opa\":%d,\"border\":%d,\"border_color\":%u,"
                "\"radius\":%d,\"text_color\":%u,\"text\":\"",
                i ? "," : "", i, o->parent ? (int)(o->parent - objects) : -1, o->kind,
                (int)x, (int)y, (int)w, (int)h, (o->flags & GM_PLUGIN_LVGL_FLAG_HIDDEN) ? 1 : 0,
                o->style[GM_PLUGIN_LVGL_STYLE_BG_COLOR].color.full,
                o->style[GM_PLUGIN_LVGL_STYLE_BG_OPA].num,
                o->style[GM_PLUGIN_LVGL_STYLE_BORDER_WIDTH].num,
                o->style[GM_PLUGIN_LVGL_STYLE_BORDER_COLOR].color.full,
                o->style[GM_PLUGIN_LVGL_STYLE_RADIUS].num,
                o->style[GM_PLUGIN_LVGL_STYLE_TEXT_COLOR].color.full);
        for (t = o->text; *t; ++t) {
            if (*t == '"' || *t == '\\') fputc('\\', file);
            if (*t == '\n') { fputs("\\n", file); continue; }
            fputc(*t, file);
        }
        fputs("\",\"image\":\"", file);
        if (o->kind == KIND_IMAGE) {
            uint32_t b;
            for (b = 0; b < o->image.data_size; ++b) fprintf(file, "%02x", o->image.data[b]);
        }
        fprintf(file, "\",\"image_w\":%u,\"image_h\":%u}\n",
                o->kind == KIND_IMAGE ? o->image.width : 0,
                o->kind == KIND_IMAGE ? o->image.height : 0);
    }
    fputs("]}\n", file);
    fclose(file);
    printf("  wrote %s\n", path);
}

/* ---- Scenarios ---------------------------------------------------------------- */

static void test_entry_rejects_incompatible_hosts(void)
{
    gm_plugin_capabilities_t caps;
    ui.api_version = GM_PLUGIN_LVGL_API_MIN_VERSION;  /* LVGL 1.0: no images */
    CHECK(load_plugin() == GM_PLUGIN_EVERSION);
    ui.api_version = GM_PLUGIN_LVGL_API_VERSION;
    ui.struct_size = GM_PLUGIN_LVGL_API_MIN_SIZE;
    CHECK(load_plugin() == GM_PLUGIN_EVERSION);
    ui.struct_size = sizeof(ui);
    ui.image_set_source = NULL;
    CHECK(load_plugin() == GM_PLUGIN_EVERSION);
    ui.image_set_source = image_set_source;
    caps = host.capabilities;
    host.capabilities &= ~GM_PLUGIN_CAP_BUTTON;
    CHECK(load_plugin() == GM_PLUGIN_EVERSION);
    host.capabilities = caps;
    CHECK(object_count == 1);
}

static void test_opening_and_navigation(void)
{
    CHECK(load_plugin() == GM_PLUGIN_OK);
    CHECK(plugin.on_start(plugin.context) == GM_PLUGIN_OK);
    CHECK(input_callback != NULL && input_classes == GM_PLUGIN_INPUT_CLASS_ALL);
    CHECK(imu_mode == GM_PLUGIN_IMU_ENABLE_RAW);
    CHECK(s_app.mode == MODE_PICK_PIECE && s_app.pick_count == 10);
    CHECK(cursor_square(&s_app) == sq("e2"));
    CHECK(strcmp(label(LABEL_TURN), "White to move") == 0);
    CHECK(strcmp(label(LABEL_INFO), "Pawn e2") == 0);
    CHECK(strcmp(label(LABEL_LAST), "Last: -") == 0);
    CHECK(image_failures == 0);
    verify_board();
    dump_scene("01_start");

    /* Screen reading order: a2..h2 then b1, g1. */
    next(); CHECK(cursor_square(&s_app) == sq("f2"));
    prev(); prev(); CHECK(cursor_square(&s_app) == sq("d2"));
    go_to("g1");
    click();
    CHECK(s_app.mode == MODE_PICK_TARGET && s_app.target_count == 2);
    CHECK(cursor_square(&s_app) == sq("f3"));       /* central first */
    CHECK(strcmp(label(LABEL_INFO), "Knight g1 > f3") == 0);
    CHECK(!hidden(s_app.selection) && !hidden(s_app.dots[0]) && !hidden(s_app.dots[1]));
    CHECK(hidden(s_app.dots[2]) && hidden(s_app.rings[0]));
    dump_scene("02_knight_selected");
    double_click();                                   /* cancel */
    CHECK(s_app.mode == MODE_PICK_PIECE && cursor_square(&s_app) == sq("g1"));
    CHECK(hidden(s_app.selection) && hidden(s_app.dots[0]));

    go_to("e2"); click();
    CHECK(cursor_square(&s_app) == sq("e4"));
    click();
    CHECK(strcmp(last_log, "chess: e4") == 0);
    CHECK(s_app.game.position.side == CHESS_BLACK);
    CHECK(strcmp(label(LABEL_TURN), "Black to move") == 0);
    CHECK(strcmp(label(LABEL_LAST), "Last: 1. e4") == 0);
    CHECK(cursor_square(&s_app) == sq("e7"));
    CHECK(!hidden(s_app.last_marks[0]) && !hidden(s_app.last_marks[1]));
    verify_board();
}

static void test_scholars_mate(void)
{
    move("e7", "e5");
    move("f1", "c4");
    move("b8", "c6");
    move("d1", "h5");
    move("g8", "f6");
    CHECK(strcmp(label(LABEL_LAST), "Last: 3... Nf6") == 0);
    go_to("h5"); click();
    CHECK(s_app.mode == MODE_PICK_TARGET);
    /* Captures on e5, f7 and h7 are drawn as rings, the rest as dots. */
    CHECK(!hidden(s_app.rings[0]) && !hidden(s_app.rings[1]) &&
          !hidden(s_app.rings[2]) && hidden(s_app.rings[3]));
    dump_scene("03_queen_targets");
    go_to("f7"); click();
    CHECK(s_app.game.result == CHESS_RESULT_CHECKMATE && s_app.mode == MODE_GAME_OVER);
    CHECK(strcmp(label(LABEL_TURN), "White wins") == 0);
    CHECK(strcmp(label(LABEL_STATUS), "by checkmate") == 0);
    CHECK(strcmp(label(LABEL_LAST), "Last: 4. Qxf7#") == 0);
    CHECK(!hidden(s_app.check_mark) && hidden(s_app.cursor));
    verify_board();
    dump_scene("04_checkmate");

    /* Game over: click opens the menu on "New game", which needs two clicks. */
    click();
    CHECK(s_app.menu_open && s_app.menu_index == MENU_NEW);
    click();
    CHECK(s_app.menu_open && strcmp(s_app.menu_labels[MENU_NEW]->text, "New game? Click again") == 0);
    dump_scene("05_menu_confirm");
    click();
    CHECK(!s_app.menu_open && s_app.game.history_count == 1 && s_app.mode == MODE_PICK_PIECE);
    CHECK(s_app.clock_ms[0] == 0 && s_app.clock_ms[1] == 0);
    verify_board();
}

static void test_menu_undo_flip_and_toggles(void)
{
    unsigned objects_before;
    move("d2", "d4");
    move("d7", "d5");
    move("c2", "c4");
    CHECK(s_app.game.history_count == 4);
    objects_before = object_count;

    double_click();                                   /* nothing selected: menu */
    CHECK(s_app.menu_open && s_app.menu_index == MENU_RESUME && !hidden(s_app.menu_panel));
    next();                                           /* Undo move */
    click();
    CHECK(!s_app.menu_open && s_app.game.history_count == 3);
    CHECK(s_app.game.position.side == CHESS_WHITE);
    verify_board();
    move("c2", "c4");

    double_click(); next(); next(); click();          /* Flip board */
    CHECK(s_app.flipped && !s_app.menu_open);
    verify_board();
    CHECK(s_app.pieces[0]->image.data == chess_sprite_pixels[3]); /* top-left is h1: white rook */
    dump_scene("06_flipped");

    double_click(); next(); next(); next(); click();  /* Coordinates: Off */
    CHECK(s_app.menu_open && !s_app.show_coords && hidden(s_app.rank_glyphs[0]));
    CHECK(strcmp(s_app.menu_labels[MENU_COORDS]->text, "Coordinates: Off") == 0);
    click();                                          /* back On */
    CHECK(s_app.show_coords && !hidden(s_app.rank_glyphs[0]));
    next(); click();                                  /* Head turns: Off */
    CHECK(!s_app.head_control && imu_mode == 0);
    click();
    CHECK(s_app.head_control && imu_mode == GM_PLUGIN_IMU_ENABLE_RAW);
    double_click();                                   /* close menu */
    CHECK(!s_app.menu_open && hidden(s_app.menu_panel));
    double_click(); next(); next(); click();          /* flip back */
    CHECK(!s_app.flipped);
    verify_board();
    CHECK(object_count == objects_before);            /* no objects leak */
}

static void test_promotion(void)
{
    chess_position_t position;
    uint8_t packed[CHESS_PACKED_SIZE];
    unsigned i;
    for (i = 0; i < 64; ++i) position.board[i] = CHESS_EMPTY;
    position.board[sq("e1")] = CHESS_PIECE(CHESS_WHITE, CHESS_KING);
    position.board[sq("b7")] = CHESS_PIECE(CHESS_WHITE, CHESS_PAWN);
    position.board[sq("h8")] = CHESS_PIECE(CHESS_BLACK, CHESS_KING);
    position.board[sq("a8")] = CHESS_PIECE(CHESS_BLACK, CHESS_KNIGHT);
    position.board[sq("h7")] = CHESS_PIECE(CHESS_BLACK, CHESS_PAWN);
    position.side = CHESS_WHITE; position.castling = 0; position.ep = CHESS_NO_SQUARE;
    position.halfmove = 0; position.fullmove = 40;
    position.king[CHESS_WHITE] = sq("e1"); position.king[CHESS_BLACK] = sq("h8");
    chess_pack(&position, packed);
    /* Phase 2 will load boards from the phone exactly like this. */
    CHECK(chess_game_load(&s_app.game, packed));
    enter_turn(&s_app);
    render(&s_app);
    verify_board();
    go_to("b7"); click();
    CHECK(s_app.target_count == 2);                   /* a8 capture, b8 push */
    CHECK(!hidden(s_app.rings[0]) && !hidden(s_app.dots[0]));
    go_to("b8"); click();
    CHECK(s_app.mode == MODE_PROMOTION && !hidden(s_app.promo_panel));
    CHECK(strcmp(label(LABEL_INFO), "Promote to Queen") == 0);
    next();
    CHECK(strcmp(label(LABEL_INFO), "Promote to Rook") == 0);
    dump_scene("07_promotion");
    double_click();                                   /* back to squares */
    CHECK(s_app.mode == MODE_PICK_TARGET && hidden(s_app.promo_panel));
    click(); next(); click();                         /* promote to rook */
    CHECK(strcmp(chess_game_last(&s_app.game)->san, "b8=R+") == 0);
    CHECK(s_app.game.in_check && !hidden(s_app.check_mark));
    CHECK(strcmp(label(LABEL_STATUS), "Check!") == 0);
    verify_board();
    dump_scene("08_check");
}

static void test_accessory_and_touch_input(void)
{
    uint8_t before;
    new_game(&s_app);
    render(&s_app);
    before = cursor_square(&s_app);
    raw_input(GM_PLUGIN_INPUT_KEY_TOUCH_SWIPE_RIGHT, GM_PLUGIN_INPUT_PHASE_DOWN,
              GM_PLUGIN_INPUT_SOURCE_DIGITIZER, 0, 0);
    CHECK(cursor_square(&s_app) == sq("f2"));
    raw_input(GM_PLUGIN_INPUT_KEY_TOUCH_SWIPE_RIGHT, GM_PLUGIN_INPUT_PHASE_UP,
              GM_PLUGIN_INPUT_SOURCE_DIGITIZER, 0, 0);       /* no double step */
    CHECK(cursor_square(&s_app) == sq("f2"));
    raw_input(GM_PLUGIN_INPUT_KEY_TOUCH_SWIPE_UP, GM_PLUGIN_INPUT_PHASE_DOWN,
              GM_PLUGIN_INPUT_SOURCE_DIGITIZER, 0, 0);
    CHECK(cursor_square(&s_app) == before);
    raw_input(GM_PLUGIN_INPUT_KEY_TOUCH_TAP, GM_PLUGIN_INPUT_PHASE_DOWN,
              GM_PLUGIN_INPUT_SOURCE_DIGITIZER, 0, 0);
    CHECK(s_app.mode == MODE_PICK_TARGET);
    CHECK(strstr(last_log, "-> select") != NULL);
    raw_input(GM_PLUGIN_INPUT_KEY_TOUCH_DOUBLE_TAP, GM_PLUGIN_INPUT_PHASE_DOWN,
              GM_PLUGIN_INPUT_SOURCE_DIGITIZER, 0, 0);
    CHECK(s_app.mode == MODE_PICK_PIECE);
    /* A pinch that the App maps to Select, a mouse click or gamepad A. */
    raw_input(GM_PLUGIN_INPUT_KEY_SELECT, GM_PLUGIN_INPUT_PHASE_DOWN,
              GM_PLUGIN_INPUT_SOURCE_KEYBOARD, 0, 0);
    CHECK(s_app.mode == MODE_PICK_TARGET);
    raw_input(GM_PLUGIN_INPUT_KEY_SELECT, GM_PLUGIN_INPUT_PHASE_REPEAT,
              GM_PLUGIN_INPUT_SOURCE_KEYBOARD, 0, 0);       /* held: no repeat */
    CHECK(s_app.mode == MODE_PICK_TARGET);
    raw_input(GM_PLUGIN_INPUT_KEY_BACK, GM_PLUGIN_INPUT_PHASE_DOWN,
              GM_PLUGIN_INPUT_SOURCE_CONSUMER, 0, 0);
    CHECK(s_app.mode == MODE_PICK_PIECE);
    raw_input(GM_PLUGIN_INPUT_KEY_MOUSE_LEFT, GM_PLUGIN_INPUT_PHASE_DOWN,
              GM_PLUGIN_INPUT_SOURCE_MOUSE, 0, 0);
    CHECK(s_app.mode == MODE_PICK_TARGET);
    raw_input(GM_PLUGIN_INPUT_KEY_MOUSE_RIGHT, GM_PLUGIN_INPUT_PHASE_DOWN,
              GM_PLUGIN_INPUT_SOURCE_MOUSE, 0, 0);
    CHECK(s_app.mode == MODE_PICK_PIECE);
    /* Held arrow keys repeat; the wheel and air-mouse motion also step. */
    raw_input(GM_PLUGIN_INPUT_KEY_RIGHT, GM_PLUGIN_INPUT_PHASE_DOWN,
              GM_PLUGIN_INPUT_SOURCE_KEYBOARD, 0, 0);
    raw_input(GM_PLUGIN_INPUT_KEY_RIGHT, GM_PLUGIN_INPUT_PHASE_REPEAT,
              GM_PLUGIN_INPUT_SOURCE_KEYBOARD, 0, 0);
    CHECK(cursor_square(&s_app) == sq("g2"));
    raw_input(GM_PLUGIN_INPUT_KEY_REL_WHEEL, GM_PLUGIN_INPUT_PHASE_MOVE,
              GM_PLUGIN_INPUT_SOURCE_MOUSE, GM_PLUGIN_INPUT_AXIS_WHEEL, 1);
    CHECK(cursor_square(&s_app) == sq("f2"));
    raw_input(GM_PLUGIN_INPUT_KEY_REL_X, GM_PLUGIN_INPUT_PHASE_MOVE,
              GM_PLUGIN_INPUT_SOURCE_MOUSE, GM_PLUGIN_INPUT_AXIS_X, 100);
    CHECK(cursor_square(&s_app) == sq("f2"));
    raw_input(GM_PLUGIN_INPUT_KEY_REL_X, GM_PLUGIN_INPUT_PHASE_MOVE,
              GM_PLUGIN_INPUT_SOURCE_MOUSE, GM_PLUGIN_INPUT_AXIS_X, 100);
    CHECK(cursor_square(&s_app) == sq("g2"));
    raw_input(GM_PLUGIN_INPUT_KEY_REL_X, GM_PLUGIN_INPUT_PHASE_MOVE,
              GM_PLUGIN_INPUT_SOURCE_MOUSE, GM_PLUGIN_INPUT_AXIS_X, -100);
    tick(400);                                                /* drift decays */
    raw_input(GM_PLUGIN_INPUT_KEY_REL_X, GM_PLUGIN_INPUT_PHASE_MOVE,
              GM_PLUGIN_INPUT_SOURCE_MOUSE, GM_PLUGIN_INPUT_AXIS_X, -100);
    CHECK(cursor_square(&s_app) == sq("g2"));
    /* Unknown keys do nothing but are logged for discovery. */
    raw_input(GM_PLUGIN_INPUT_KEY_VOL_UP, GM_PLUGIN_INPUT_PHASE_DOWN,
              GM_PLUGIN_INPUT_SOURCE_CONSUMER, 0, 0);
    CHECK(strstr(last_log, "key=11") && strstr(last_log, "unmapped"));
    CHECK(cursor_square(&s_app) == sq("g2"));
    /* Gamepad stick: one step per push. */
    raw_input(GM_PLUGIN_INPUT_KEY_ABS_X, GM_PLUGIN_INPUT_PHASE_MOVE,
              GM_PLUGIN_INPUT_SOURCE_GAMEPAD, GM_PLUGIN_INPUT_AXIS_X, 900);
    raw_input(GM_PLUGIN_INPUT_KEY_ABS_X, GM_PLUGIN_INPUT_PHASE_MOVE,
              GM_PLUGIN_INPUT_SOURCE_GAMEPAD, GM_PLUGIN_INPUT_AXIS_X, 950);
    CHECK(cursor_square(&s_app) == sq("h2"));
    raw_input(GM_PLUGIN_INPUT_KEY_ABS_X, GM_PLUGIN_INPUT_PHASE_MOVE,
              GM_PLUGIN_INPUT_SOURCE_GAMEPAD, GM_PLUGIN_INPUT_AXIS_X, 0);
    raw_input(GM_PLUGIN_INPUT_KEY_ABS_X, GM_PLUGIN_INPUT_PHASE_MOVE,
              GM_PLUGIN_INPUT_SOURCE_GAMEPAD, GM_PLUGIN_INPUT_AXIS_X, -900);
    CHECK(cursor_square(&s_app) == sq("g2"));
}

static void set_gyro(int16_t x, int16_t y, int16_t z)
{
    imu_sample.gyro_raw[0] = x; imu_sample.gyro_raw[1] = y; imu_sample.gyro_raw[2] = z;
}

static void settle(void) { set_gyro(0, 0, 0); tick(200); }

/* Raw gyro: sideways rate is gyro X - gyro Y, nods are gyro Z. */
static void test_head_turns(void)
{
    const uint8_t start = cursor_square(&s_app);                /* g2 */
    CHECK(s_app.head_source == HEAD_RAW && imu_mode == GM_PLUGIN_IMU_ENABLE_RAW);
    settle();
    set_gyro(10, -3, 4); tick(1000);                 /* sensor jitter */
    set_gyro(14, 0, 0); tick(2000);                  /* drift under the noise floor */
    CHECK(cursor_square(&s_app) == start);

    set_gyro(60, 0, 0); tick(20);                    /* a turn to the right */
    CHECK(cursor_square(&s_app) == sq("h2"));
    CHECK(strstr(last_log, "head turn right -> next") != NULL);
    tick(300);                                       /* still turning: counts once */
    set_gyro(-60, 0, 0); tick(100);                  /* swing back: swallowed */
    set_gyro(0, 0, 0); tick(100);                    /* not settled yet ... */
    set_gyro(-60, 0, 0); tick(20);                   /* ... so this doesn't count */
    CHECK(cursor_square(&s_app) == sq("h2"));
    settle();
    set_gyro(0, 40, 0); tick(20);                    /* slower turn left: */
    CHECK(cursor_square(&s_app) == sq("h2"));        /* not far enough yet */
    tick(20);
    CHECK(cursor_square(&s_app) == start);
    CHECK(strstr(last_log, "head turn left -> previous") != NULL);
    settle();

    set_gyro(30, 0, 80); tick(200);                  /* a nod with some sideways */
    settle();
    set_gyro(40, 0, 0); tick(20);                    /* a wobble that reverses */
    set_gyro(-40, 0, 0); tick(20);
    settle();
    CHECK(cursor_square(&s_app) == start);

    /* The firmware's own turn gestures would count the same turn twice. */
    CHECK(gesture(GM_PLUGIN_IMU_GESTURE_RIGHT, true));
    CHECK(cursor_square(&s_app) == start);
    CHECK(!gesture(GM_PLUGIN_IMU_GESTURE_NOD, true));

    /* Head turns also step through target squares. */
    click();                                                   /* pick up g2 */
    CHECK(s_app.mode == MODE_PICK_TARGET);
    {
        const uint8_t target = s_app.target_index;
        set_gyro(60, 0, 0); tick(20);
        CHECK(s_app.target_index != target);
        settle();
        set_gyro(-60, 0, 0); tick(20);
        CHECK(s_app.target_index == target);
        settle();
    }
    double_click();                                            /* put it back */
    CHECK(s_app.mode == MODE_PICK_PIECE && cursor_square(&s_app) == start);

    /* Switched off in the menu: the IMU is off and turns do nothing. */
    double_click(); next(); next(); next(); next(); click();   /* Head turns: Off */
    CHECK(!s_app.head_control && imu_mode == 0 && s_app.head_source == HEAD_OFF);
    double_click();                                            /* close menu */
    set_gyro(60, 0, 0); tick(100);
    CHECK(!gesture(GM_PLUGIN_IMU_GESTURE_RIGHT, true));
    CHECK(cursor_square(&s_app) == start);
    settle();
    double_click(); next(); next(); next(); next(); click();   /* back On */
    CHECK(s_app.head_control && imu_mode == GM_PLUGIN_IMU_ENABLE_RAW);
    double_click();
    CHECK(!s_app.menu_open);

    /* While the hold-to-exit ring is showing, turns are swallowed. */
    button(GM_PLUGIN_BUTTON_PRIMARY, GM_PLUGIN_BUTTON_ACTION_LONG);
    CHECK(s_app.exit_ui.active);
    set_gyro(60, 0, 0); tick(20);
    CHECK(cursor_square(&s_app) == start);
    button(GM_PLUGIN_BUTTON_PRIMARY, GM_PLUGIN_BUTTON_ACTION_RELEASE);
    CHECK(!s_app.exit_ui.active);
    settle();
}

/* A Host with head gestures but no raw gyro uses the firmware's gestures. */
static void test_head_gesture_fallback(void)
{
    const uint32_t caps = host.capabilities;
    uint8_t start;
    plugin.on_stop(plugin.context);
    host.capabilities &= ~(uint32_t)GM_PLUGIN_CAP_IMU_RAW;
    CHECK(load_plugin() == GM_PLUGIN_OK);
    CHECK(plugin.on_start(plugin.context) == GM_PLUGIN_OK);
    CHECK(s_app.head_source == HEAD_GESTURES &&
          imu_mode == GM_PLUGIN_IMU_ENABLE_GESTURES);
    CHECK(strstr(last_log, "head turns on, gestures") != NULL);
    start = cursor_square(&s_app);
    set_gyro(60, 0, 0); tick(100);                   /* raw data isn't read */
    CHECK(cursor_square(&s_app) == start);
    set_gyro(0, 0, 0);
    CHECK(gesture(GM_PLUGIN_IMU_GESTURE_RIGHT, true));
    CHECK(cursor_square(&s_app) != start);
    {
        const uint8_t moved = cursor_square(&s_app);
        CHECK(gesture(GM_PLUGIN_IMU_GESTURE_RIGHT, false));   /* release: no step */
        CHECK(cursor_square(&s_app) == moved);
    }
    CHECK(gesture(GM_PLUGIN_IMU_GESTURE_LEFT, true));
    CHECK(cursor_square(&s_app) == start);
    CHECK(!gesture(GM_PLUGIN_IMU_GESTURE_NOD, true));
    CHECK(!gesture(GM_PLUGIN_IMU_GESTURE_SHAKE, true));
    plugin.on_stop(plugin.context);
    CHECK(imu_mode == 0);
    host.capabilities = caps;
    CHECK(load_plugin() == GM_PLUGIN_OK);
    CHECK(plugin.on_start(plugin.context) == GM_PLUGIN_OK);
    CHECK(s_app.head_source == HEAD_RAW);
    CHECK(strstr(last_log, "head turns on, gyro") != NULL);
}

static void test_clock_and_lifecycle(void)
{
    uint32_t before = s_app.clock_ms[CHESS_WHITE];
    tick(3000);
    CHECK(s_app.clock_ms[CHESS_WHITE] >= before + 3000);
    CHECK(strstr(label(LABEL_CLOCK_WHITE), "> White") != NULL);
    double_click();                                   /* menu pauses clocks */
    before = s_app.clock_ms[CHESS_WHITE];
    tick(2000);
    CHECK(s_app.clock_ms[CHESS_WHITE] == before);
    double_click();

    /* Suspend/resume (overlay) drops and restores input and IMU. */
    plugin.on_suspend(plugin.context);
    CHECK(imu_mode == 0 && !s_app.input_active);
    plugin.on_resume(plugin.context);
    CHECK(imu_mode == GM_PLUGIN_IMU_ENABLE_RAW && s_app.input_active);

    /* Stop and start again: the game continues where it was. */
    move("e2", "e4");
    plugin.on_stop(plugin.context);
    CHECK(object_count == 1 && input_callback == NULL && call_callback == NULL && imu_mode == 0);
    CHECK(plugin.on_start(plugin.context) == GM_PLUGIN_OK);
    CHECK(s_app.game.position.side == CHESS_BLACK && strcmp(label(LABEL_LAST), "Last: 1. e4") == 0);
    verify_board();

    /* Phone-call UI hides the plugin root and restores it afterwards. */
    send_call(true);
    CHECK(objects[0].flags & GM_PLUGIN_LVGL_FLAG_HIDDEN);
    send_call(false);
    CHECK(!(objects[0].flags & GM_PLUGIN_LVGL_FLAG_HIDDEN));
}

static void test_hold_to_exit(void)
{
    button(GM_PLUGIN_BUTTON_PRIMARY, GM_PLUGIN_BUTTON_ACTION_LONG);
    CHECK(s_app.exit_ui.active && !hidden(s_app.exit_ui.overlay));
    tick(1000);
    next();                                           /* ignored while holding */
    button(GM_PLUGIN_BUTTON_PRIMARY, GM_PLUGIN_BUTTON_ACTION_RELEASE);
    CHECK(!s_app.exit_ui.active && hidden(s_app.exit_ui.overlay) && exits == 0);
    button(GM_PLUGIN_BUTTON_PRIMARY, GM_PLUGIN_BUTTON_ACTION_LONG);
    tick(2100);
    CHECK(exits == 1 && s_app.exit_ui.committed && !hidden(s_app.exit_ui.overlay));
    click(); next(); tick(500);                       /* nothing happens now */
    CHECK(exits == 1);
    plugin.on_stop(plugin.context);
    CHECK(object_count == 1);

    /* Menu > Exit asks for a second click. */
    exits = 0;
    CHECK(plugin.on_start(plugin.context) == GM_PLUGIN_OK);
    double_click();
    prev();                                           /* wraps to Exit */
    CHECK(s_app.menu_index == MENU_EXIT);
    click();
    CHECK(exits == 0 && strcmp(s_app.menu_labels[MENU_EXIT]->text, "Exit? Click again") == 0);
    click();
    CHECK(exits == 1 && s_app.exiting);
    plugin.on_stop(plugin.context);
}

static void test_failures_and_fallbacks(void)
{
    unsigned full;
    unsigned i;
    CHECK(plugin.on_start(plugin.context) == GM_PLUGIN_OK);
    full = object_count;
    plugin.on_stop(plugin.context);
    /* Every partial UI build fails cleanly and releases what it took. */
    for (i = 1; i < full; ++i) {
        fail_at = i;
        CHECK(plugin.on_start(plugin.context) == GM_PLUGIN_ENOMEM);
        CHECK(object_count == 1 && call_callback == NULL && input_callback == NULL);
    }
    fail_at = 0;
    printf("  allocation failure checked at %u object creations\n", full - 1);

    /* No Input extension and no IMU: the glasses button still works. */
    input_available = 0;
    deny_imu = 1;
    CHECK(load_plugin() == GM_PLUGIN_OK);
    CHECK(plugin.on_start(plugin.context) == GM_PLUGIN_OK);
    CHECK(!s_app.input_active && s_app.head_source == HEAD_OFF && input_callback == NULL);
    click();
    CHECK(s_app.mode == MODE_PICK_TARGET);
    double_click();
    plugin.on_stop(plugin.context);
    input_available = 1;
    deny_imu = 0;

    /* A Host with no head input at all: the menu says so, the IMU stays off. */
    {
        const uint32_t caps = host.capabilities;
        host.capabilities &= ~(uint32_t)(GM_PLUGIN_CAP_IMU_EVENTS | GM_PLUGIN_CAP_IMU_RAW);
        CHECK(load_plugin() == GM_PLUGIN_OK);
        CHECK(plugin.on_start(plugin.context) == GM_PLUGIN_OK);
        CHECK(!s_app.head_available && s_app.head_source == HEAD_OFF && imu_mode == 0);
        CHECK(!gesture(GM_PLUGIN_IMU_GESTURE_RIGHT, true));
        double_click();                                       /* open menu */
        CHECK(strcmp(s_app.menu_labels[MENU_HEAD]->text, "Head turns: n/a") == 0);
        next(); next(); next(); next(); click();             /* no effect */
        CHECK(imu_mode == 0);
        double_click();
        plugin.on_stop(plugin.context);
        host.capabilities = caps;
        CHECK(load_plugin() == GM_PLUGIN_OK);
    }

    /* A display that cannot fit the board is refused, not mangled. */
    display_h = 300;
    CHECK(plugin.on_start(plugin.context) == GM_PLUGIN_ENOTSUP);
    CHECK(object_count == 1 && call_callback == NULL);
    display_h = 350;
}

int main(int argc, char **argv)
{
    dump_dir = argc > 1 ? argv[1] : NULL;
    verbose = getenv("SIM_VERBOSE") != NULL;
    setup_host();
    test_entry_rejects_incompatible_hosts();
    test_opening_and_navigation();
    test_scholars_mate();
    test_menu_undo_flip_and_toggles();
    test_promotion();
    test_accessory_and_touch_input();
    test_head_turns();
    test_head_gesture_fallback();
    test_clock_and_lifecycle();
    test_hold_to_exit();
    test_failures_and_fallbacks();
    printf("  objects in a full UI: %u, log lines: %u\n", object_count, log_count);
    if (failures) {
        fprintf(stderr, "%d failure(s)\n", failures);
        return 1;
    }
    puts("HUD Chess simulated-host tests passed");
    return 0;
}
