// SPDX-License-Identifier: MIT
#include "runtime/scene.h"
#include "runtime/textures.h"
#include "runtime/render.h"
#include "generated/grandleon_scene.h"
#include "game_bridge.h"
#include "text_paging.h"
#include <grandleon/view/brand_logo.h>
#include <grandleon/view/console_text.h>
#include <grandleon/view/console_starfield.h>
#include <grandleon/view/ps1_font.h>

#include <psxgpu.h>
#include <string.h>

/* The renderer's only font call is an overflow diagnostic.  The compact UI
 * is textured, so keep that optional call from pulling printf/font support. */
int FntPrint(int stream, const char* format, ...) {
    (void)stream;
    (void)format;
    return 0;
}

const ps1_entity* ps1_scene_entity(unsigned int index) {
    return index < g_ps1_scene.entity_count ? &g_ps1_scene.entities[index] : 0;
}

const ps1_entity* ps1_scene_source_entity(unsigned int index) {
    return ps1_scene_entity(index);
}

int ps1_scene_camera_index(void) {
    return g_ps1_scene.camera_entity_index;
}

static void draw_box_depth(
    uint32_t* ordering_table, char** next_packet, const char* packet_end,
    int x, int y, int width, int height, uint8_t red, uint8_t green, uint8_t blue,
    int depth
) {
    TILE* tile;
    if ((const char*)(*next_packet + sizeof(TILE)) > packet_end) return;
    tile = (TILE*)*next_packet;
    setTile(tile);
    setXY0(tile, x, y);
    setWH(tile, width, height);
    setRGB0(tile, red, green, blue);
    addPrim(ordering_table + depth, tile);
    *next_packet = (char*)(tile + 1);
}

static void draw_box(
    uint32_t* ordering_table, char** next_packet, const char* packet_end,
    int x, int y, int width, int height, uint8_t red, uint8_t green, uint8_t blue
) {
    draw_box_depth(
        ordering_table, next_packet, packet_end,
        x, y, width, height, red, green, blue, 2
    );
}

static void emit_abr_tpage(
    uint32_t* ot, char** next, const char* end, int depth, int abr, int dtd
) {
    DR_TPAGE* state;
    if ((const char*)(*next + sizeof(DR_TPAGE)) > end) return;
    state = (DR_TPAGE*)*next;
    setDrawTPage(state, 1, dtd, getTPage(0, abr, 0, 0));
    addPrim(ot + depth, state);
    *next = (char*)(state + 1);
}

static void draw_gradient_quad(
    uint32_t* ot, char** next, const char* end,
    int x0, int y0, int x1, int y1,
    uint8_t tr, uint8_t tg, uint8_t tb,
    uint8_t br, uint8_t bg, uint8_t bb,
    int depth, int semi_trans, int abr
) {
    POLY_G4* quad;
    if ((const char*)(*next + sizeof(POLY_G4) + (semi_trans ? sizeof(DR_TPAGE) : 0u)) > end) return;
    quad = (POLY_G4*)*next;
    setPolyG4(quad);
    setXY4(quad, x0, y0, x1, y0, x0, y1, x1, y1);
    setRGB0(quad, tr, tg, tb);
    setRGB1(quad, tr, tg, tb);
    setRGB2(quad, br, bg, bb);
    setRGB3(quad, br, bg, bb);
    if (semi_trans) setSemiTrans(quad, 1);
    addPrim(ot + depth, quad);
    *next = (char*)(quad + 1);
    /* OT buckets execute LIFO: emit DR_TPAGE after quad so it runs first. */
    if (semi_trans) emit_abr_tpage(ot, next, end, depth, abr, 1);
}

static void draw_panel(
    uint32_t* ordering_table, char** next_packet, const char* packet_end,
    int x, int y, int width, int height
) {
    /* Ornamental PS1 RPG slate-glass window: soft offset drop shadow, hardware
     * ABR=0 dithered vertical indigo gradient, double-bevel gold/bronze frame,
     * sunlit top rim, and golden corner rivets. */
    draw_box_depth(ordering_table, next_packet, packet_end, x + 2, y + 3, width, height, 6, 10, 18, 3);
    draw_gradient_quad(
        ordering_table, next_packet, packet_end,
        x, y, x + width, y + height,
        28, 44, 68, 10, 18, 34,
        3, 1, 0
    );
    /* Crisp outer bronze/gold border + sunlit inner highlight & dark bottom rim. */
    draw_box(ordering_table, next_packet, packet_end, x, y, width, 2, 198, 164, 96);
    draw_box(ordering_table, next_packet, packet_end, x + 2, y + 2, width - 4, 1, 96, 120, 148);
    draw_box(ordering_table, next_packet, packet_end, x, y + height - 1, width, 1, 118, 98, 64);
    draw_box(ordering_table, next_packet, packet_end, x, y, 1, height, 134, 112, 74);
    draw_box(ordering_table, next_packet, packet_end, x + width - 1, y, 1, height, 118, 98, 64);
    /* Four ornamental gold corner studs with bright brass caps. */
    draw_box(ordering_table, next_packet, packet_end, x, y, 4, 4, 242, 208, 126);
    draw_box(ordering_table, next_packet, packet_end, x + width - 4, y, 4, 4, 214, 178, 104);
    draw_box(ordering_table, next_packet, packet_end, x, y + height - 4, 4, 4, 214, 178, 104);
    draw_box(ordering_table, next_packet, packet_end, x + width - 4, y + height - 4, 4, 4, 198, 164, 96);
}

/* UI fills live below all font sprites. The narrow inset and corner caps make
 * the focus legible without relying on team colour alone. */
static void draw_focus(uint32_t* ot, char** next, const char* end,
                       int x, int y, int width, int height) {
    draw_box(ot, next, end, x, y, 3, height, 226, 190, 111);
    draw_box(ot, next, end, x + 3, y, width - 3, height, 44, 58, 73);
}

static void draw_glyph(
    uint32_t* ordering_table, char** next_packet, const char* packet_end,
    int x, int y, char character, uint8_t red, uint8_t green, uint8_t blue
) {
    const unsigned int texture = g_grandleon_ui_texture_index;
    const uint8_t base_u = ps1_texture_u_offset(texture);
    const uint8_t base_v = ps1_texture_v_offset(texture);
    unsigned int slot;
    uint8_t u;
    uint8_t v;
    SPRT* glyph;
    slot = grandleon_ps1_glyph_slot((unsigned char)character);
    u = (uint8_t)(base_u + (slot % 8u) * 8u);
    v = (uint8_t)(base_v + (slot / 8u) * 12u);
    if ((const char*)(*next_packet + sizeof(SPRT)) > packet_end) return;
    glyph = (SPRT*)*next_packet;
    setSprt(glyph);
    setXY0(glyph, x, y);
    setWH(glyph, 8, 12);
    setUV0(glyph, u, v);
    setRGB0(glyph, red, green, blue);
    setShadeTex(glyph, 0);
    glyph->clut = ps1_texture_clut(texture);
    addPrim(ordering_table + 1, glyph);
    *next_packet = (char*)(glyph + 1);
}

static void activate_ui_tpage(
    uint32_t* ordering_table, char** next_packet, const char* packet_end
) {
    DR_TPAGE* state;
    if ((const char*)(*next_packet + sizeof(DR_TPAGE)) > packet_end) return;
    state = (DR_TPAGE*)*next_packet;
    setDrawTPage(state, 0, 0, ps1_texture_tpage(g_grandleon_ui_texture_index));
    addPrim(ordering_table + 1, state);
    *next_packet = (char*)(state + 1);
}

static void draw_text(
    uint32_t* ordering_table, char** next_packet, const char* packet_end,
    int x, int y, const char* text, uint8_t red, uint8_t green, uint8_t blue
) {
    while (*text) {
        draw_glyph(ordering_table, next_packet, packet_end, x, y, grandleon_text_next(&text), red, green, blue);
        x += 7;
    }
}

static void draw_short_name(uint32_t* ot, char** next, const char* end, int x, int y, const char* name) {
    for (int i = 0; i < 18 && *name; ++i)
        draw_glyph(ot, next, end, x + i * 7, y, grandleon_text_next(&name), 247, 239, 209);
}

static int draw_badge(uint32_t* ot, char** next, const char* end,
                      int x, int y, const char* key) {
    const int width = (int)strlen(key) * 7 + 6;
    int r = 68, g = 82, b = 98;
    if (!strcmp(key, "X")) { r = 54; g = 76; b = 148; }
    else if (!strcmp(key, "O")) { r = 136; g = 48; b = 58; }
    else if (!strcmp(key, "TRI")) { r = 35; g = 105; b = 75; }
    else if (!strcmp(key, "SQR")) { r = 116; g = 52; b = 105; }
    draw_box(ot, next, end, x + 1, y + 1, width - 2, 11, r, g, b);
    draw_box(ot, next, end, x, y, width, 13, 181, 149, 86);
    draw_text(ot, next, end, x + 3, y, key, 247, 239, 209);
    return width;
}

static void draw_button(uint32_t* ot, char** next, const char* end,
                        int x, int y, char button, unsigned label) {
    const char single[] = {button, 0};
    const char* key = button == 'S' ? "START" : single;
    const int width = draw_badge(ot, next, end, x, y, key);
    draw_text(ot, next, end, x + width + 4, y, grandleon_game_text(label), 226, 232, 236);
}

/* Wrapped rows already contain decoded Latin-1 console glyphs. Sending these
 * bytes through the UTF-8 decoder again would turn ç/ã/ñ into question marks. */
static void draw_console_glyphs(
    uint32_t* ot, char** next, const char* end, int x, int y,
    const char* text, uint8_t red, uint8_t green, uint8_t blue
) {
    while (*text) {
        draw_glyph(ot, next, end, x, y, *text++, red, green, blue);
        x += 7;
    }
}

static void draw_wrapped_text_box(
    uint32_t* ordering_table, char** next_packet, const char* packet_end,
    int x, int y, const char* text, uint8_t red, uint8_t green, uint8_t blue,
    int columns, int rows
) {
    char line[35];
    int row = 0;
    while (*text && row < rows) {
        grandleon_text_wrap_line(&text, line, (unsigned)columns);
        draw_console_glyphs(ordering_table, next_packet, packet_end,
                  x, y + row * 13, line, red, green, blue);
        ++row;
    }
}

static void draw_wrapped_text(
    uint32_t* ot, char** next, const char* end, int x, int y,
    const char* text, uint8_t r, uint8_t g, uint8_t b
) {
    draw_wrapped_text_box(ot, next, end, x, y, text, r, g, b, 34, 3);
}

static void draw_logo(uint32_t* ot, char** next, const char* end, int x, int y, int scale) {
    for (unsigned index = 0; index < GRANDLEON_LOGO_RECT_COUNT; ++index) {
        const grandleon_logo_rect* run = &grandleon_logo_rects[index];
        draw_box_depth(ot, next, end, x + run->x * scale, y + run->y * scale,
            run->width * scale, run->height * scale, run->r, run->g, run->b, 1);
    }
}

static void draw_number(
    uint32_t* ordering_table, char** next_packet, const char* packet_end,
    int x, int y, int value, uint8_t red, uint8_t green, uint8_t blue
) {
    char digits[7];
    unsigned int count = 0;
    unsigned int number;
    if (value < 0) {
        draw_glyph(ordering_table, next_packet, packet_end, x, y, '-', red, green, blue);
        x += 7;
        number = (unsigned int)(-value);
    } else {
        number = (unsigned int)value;
    }
    do {
        digits[count++] = (char)('0' + number % 10u);
        number /= 10u;
    } while (number && count < sizeof(digits));
    while (count) {
        draw_glyph(ordering_table, next_packet, packet_end, x, y, digits[--count], red, green, blue);
        x += 7;
    }
}

static void draw_portrait(uint32_t* ot, char** next, const char* end,
                          const grandleon_ui_state* state, int x, int y) {
    const unsigned texture = state->portrait_texture;
    if (!texture || (const char*)(*next + sizeof(POLY_FT4)) > end) return;
    ps1_texture_ensure_resident(texture);
    POLY_FT4* portrait = (POLY_FT4*)*next;
    const int v = ps1_texture_v_offset(texture);
    const int width = ps1_texture_width(texture);
    const int height = ps1_texture_height(texture);
    int u, w, h;
    if (width == 48 && height == 64) {
        /* Dedicated 48x64 4bpp painted hero bust portrait: sample full frame. */
        u = ps1_texture_u_offset(texture);
        w = 47;
        h = 63;
    } else {
        /* Fallback: sample portrait-sized upper-body window from board sprite. */
        h = height * 3 / 4 - 1;
        w = h * 3 / 4;
        u = ps1_texture_u_offset(texture) + (width - 1 - w) / 2;
    }
    const int lift = state->talking_phase;
    setPolyFT4(portrait);
    setXY4(portrait, x, y - lift, x + 48, y - lift, x, y + 64, x + 48, y + 64);
    setUV4(portrait, u, v, u + w, v, u, v + h, u + w, v + h);
    setRGB0(portrait, 128, 128, 128);
    portrait->clut = ps1_texture_clut(texture);
    portrait->tpage = ps1_texture_tpage(texture);
    // Draw before the font tpage at depth one. A textured portrait changes
    // GPU page state and must not split earlier/later text in the same list.
    addPrim(ot + 2, portrait);
    *next = (char*)(portrait + 1);
    /* Ornamental gilded portrait frame with vertical indigo gradient backing
     * in OT[3] beneath the character bust. */
    draw_gradient_quad(ot, next, end, x - 1, y - 1, x + 49, y + 65,
                       34, 54, 84, 12, 20, 36, 3, 0, 0);
    draw_box_depth(ot, next, end, x - 2, y - 2, 52, 68, 192, 158, 92, 3);
    draw_box_depth(ot, next, end, x - 2, y - 2, 4, 4, 244, 212, 132, 2);
    draw_box_depth(ot, next, end, x + 46, y - 2, 4, 4, 244, 212, 132, 2);
    draw_box_depth(ot, next, end, x - 2, y + 62, 4, 4, 214, 178, 104, 2);
    draw_box_depth(ot, next, end, x + 46, y + 62, 4, 4, 214, 178, 104, 2);
}

static void panel_position(int width, int height, int bottom, int* x, int* y) {
    struct { int left, right, top, bottom; } bounds[2];
    unsigned count = 0;
    for (unsigned focus = 0; focus < 2; ++focus) {
        int32_t wx, wy, wz, depth;
        if (!grandleon_game_focus_point(focus, &wx, &wy, &wz)) continue;
        const int32_t floor = wy - 65536 + 3072;
        int left = 32767, right = -32768, top = 32767, foot = -32768;
        for (unsigned corner = 0; corner < 4; ++corner) {
            int16_t sx, sy;
            const int32_t xx = wx + ((corner & 1) ? 1 : -1) * (GRANDLEON_BOARD_UNIT_SCALE_X / 2);
            const int32_t yy = floor + ((corner & 2) ? GRANDLEON_BOARD_UNIT_SCALE_Y : 0);
            if (!ps1_render_project_world(xx, yy, wz, &sx, &sy, &depth)) continue;
            if (sx < left) left = sx;
            if (sx > right) right = sx;
            if (sy < top) top = sy;
            if (sy > foot) foot = sy;
        }
        if (left > right) continue;
        bounds[count].left = left - 5;
        bounds[count].right = right + 5;
        bounds[count].top = top - 5;
        bounds[count++].bottom = foot + 8;
    }
    int best = 0x7fffffff;
    for (int candidate = 0; candidate < 4; ++candidate) {
        const int px = candidate & 1 ? 314 - width : 6;
        const int py = candidate & 2 ? bottom - height : 8;
        int score = 0;
        for (unsigned focus = 0; focus < count; ++focus) {
            if (bounds[focus].right >= px && bounds[focus].left <= px + width &&
                bounds[focus].bottom >= py && bounds[focus].top <= py + height) score += 100;
            const int centre = (bounds[focus].left + bounds[focus].right) / 2;
            if (centre >= px && centre <= px + width) score += 2;
        }
        if (score < best) { best = score; *x = px; *y = py; }
    }
}

static int panel_slide(const grandleon_ui_state* state) {
    static unsigned previous_mode;
    static uint8_t started;
    const unsigned mode = (state->mode == GRANDLEON_UI_ATTACK || state->mode == GRANDLEON_UI_ABILITY) &&
        !state->camera_settled ? GRANDLEON_UI_BROWSE : state->mode;
    if (mode != previous_mode) {
        previous_mode = mode;
        started = state->motion_tick;
    }
    const unsigned age = (uint8_t)(state->motion_tick - started);
    // Saturate the timer so wraparound can never replay the panel entrance.
    if (age >= 8) started = state->motion_tick - 8;
    if (state->reduced_motion || age >= 8) return 0;
    return (8 - age) * (8 - age) / 6;
}

static int draw_board_edge(uint32_t* ot, char** next, const char* end,
                           int x0, int y0, int x1, int y1, uint32_t rgb) {
    // Let the draw area clip partial edges. Reject invisible lines and
    // coordinates outside the GPU's signed 11-bit fields before packing.
    if ((x0 < 0 && x1 < 0) || (x0 >= 320 && x1 >= 320) ||
        (y0 < 0 && y1 < 0) || (y0 >= 240 && y1 >= 240) ||
        (unsigned)(x0 + 1024) >= 2048 || (unsigned)(x1 + 1024) >= 2048 ||
        (unsigned)(y0 + 1024) >= 2048 || (unsigned)(y1 + 1024) >= 2048) return 1;
    if (*next + sizeof(LINE_F2) > end) return 0;
    LINE_F2* line = (LINE_F2*)*next;
    setLineF2(line);
    setXY2(line, x0, y0, x1, y1);
    setRGB0(line, rgb >> 16, (rgb >> 8) & 255, rgb & 255);
    addPrim(ot, line);
    *next = (char*)(line + 1);
    return 1;
}

enum board_range { MOVEMENT_RANGE, THREAT_RANGE, ABILITY_AREA };

static void draw_board_range(uint32_t* ot, char** next, const char* end,
                             const grandleon_ui_state* state, enum board_range range) {
    const unsigned count = range == ABILITY_AREA ? state->area_tile_count :
        range == THREAT_RANGE ? state->threat_tile_count : state->movement_tile_count;
    const int half_extent = range == THREAT_RANGE ? 56320 : 65536;
    const uint32_t rgb = range == ABILITY_AREA ? (state->forecast_heals ? 0x99f4a4 : 0xdb9cff) :
        range == THREAT_RANGE ? 0xf97763 : state->local_player == 2 ? 0x48dcff : 0xffe130;
    const int fill_abr = (range == THREAT_RANGE) ? 0 : 1;
    for (unsigned tile = 0; tile < count; ++tile) {
        int32_t wx, wy, wz, depth;
        const unsigned edges = range == ABILITY_AREA ? grandleon_game_area_tile(tile, &wx, &wy, &wz) :
            range == THREAT_RANGE ? grandleon_game_threat_edges(tile) : grandleon_game_movement_edges(tile);
        int16_t sx[4], sy[4];
        static const int offsets[4][2] = {{-1,-1},{1,-1},{-1,1},{1,1}};
        unsigned visible = 0;
        if (range == THREAT_RANGE && !grandleon_game_threat_tile(tile, &wx, &wy, &wz)) continue;
        if (range == MOVEMENT_RANGE && !grandleon_game_movement_tile(tile, &wx, &wy, &wz)) continue;
        for (unsigned corner = 0; corner < 4; ++corner) {
            if (ps1_render_project_world(wx + offsets[corner][0] * half_extent,
                wy, wz + offsets[corner][1] * half_extent, &sx[corner], &sy[corner], &depth)) {
                visible |= 1U << corner;
            }
        }
        /* Emit a soft semi-transparent PS1 hardware ABR tile wash directly on the
         * ground plane (behind units and trees, in front of terrain) so fighters
         * stand ON TOP of highlighted tactical zones like Final Fantasy Tactics. */
        if (visible == 0xFU && (end - *next) >= 2240 + (int)(sizeof(POLY_F4) + sizeof(DR_TPAGE))) {
            int32_t center_depth = depth;
            int16_t cx, cy;
            (void)ps1_render_project_world(wx, wy, wz, &cx, &cy, &center_depth);
            int wash_otz = (int)(center_depth >> 3) + 2;
            if (wash_otz < 8) wash_otz = 8;
            if (wash_otz >= PS1_RENDER_OT_LEN - 2) wash_otz = PS1_RENDER_OT_LEN - 2;
            POLY_F4* fill = (POLY_F4*)*next;
            setPolyF4(fill);
            setXY4(fill, sx[0], sy[0], sx[1], sy[1], sx[2], sy[2], sx[3], sy[3]);
            const uint8_t fr = (uint8_t)((rgb >> 16) & 0xFFu);
            const uint8_t fg = (uint8_t)((rgb >> 8) & 0xFFu);
            const uint8_t fb = (uint8_t)(rgb & 0xFFu);
            if (fill_abr == 1) setRGB0(fill, fr >> 2, fg >> 2, fb >> 2);
            else setRGB0(fill, fr >> 1, fg >> 1, fb >> 1);
            setSemiTrans(fill, 1);
            addPrim(ot + wash_otz, fill);
            *next = (char*)(fill + 1);
            emit_abr_tpage(ot, next, end, wash_otz, fill_abr, 1);
        }
        if (!edges) continue;
        uint32_t* depth_bucket = ot + (range == ABILITY_AREA ? 4 : 3);
        static const unsigned order[4] = {0,1,3,2};
        for (unsigned edge = 0; edge < 4; ++edge) {
            if (!(edges & (1U << edge))) continue;
            const unsigned a = order[edge], b = order[(edge + 1) & 3];
            const unsigned pair = (1U << a) | (1U << b);
            if ((visible & pair) == pair &&
                !draw_board_edge(depth_bucket, next, end, sx[a], sy[a], sx[b], sy[b], rgb)) break;
        }
    }
}

static void draw_arrow(uint32_t* bucket, char** next, const char* end,
                       int x, int y, int dx, int dy, int size, uint8_t red, uint8_t green, uint8_t blue) {
    if ((const char*)(*next + sizeof(POLY_F3)) > end) return;
    const int length = (dx < 0 ? -dx : dx) + (dy < 0 ? -dy : dy);
    if (!length) return;
    dx = dx * size / length;
    dy = dy * size / length;
    POLY_F3* arrow = (POLY_F3*)*next;
    setPolyF3(arrow);
    setXY3(arrow, x, y, x - dx - dy / 2, y - dy + dx / 2,
                       x - dx + dy / 2, y - dy - dx / 2);
    setRGB0(arrow, red, green, blue);
    addPrim(bucket, arrow);
    *next = (char*)(arrow + 1);
}

static void draw_route(uint32_t* ot, char** next, const char* end,
                       const grandleon_ui_state* state) {
    int16_t previous_x = 0, previous_y = 0;
    int previous = 0;
    const unsigned pulse = state->reduced_motion ? state->route_count + 1 :
        (state->motion_tick / 6) % state->route_count + 1;
    for (unsigned i = 0; i <= state->route_count; ++i) {
        int32_t x, y, z, depth;
        int16_t sx, sy;
        const int visible = grandleon_game_route_point(i, &x, &y, &z) &&
            ps1_render_project_world(x, y, z, &sx, &sy, &depth);
        if (visible && previous) {
            const unsigned colour = i == pulse ? 0xfcf6cc :
                state->local_player == 2 ? 0x48dcff : 0xffe130;
            const int dx = sx - previous_x, dy = sy - previous_y;
            const int across_x = (dx < 0 ? -dx : dx) < (dy < 0 ? -dy : dy);
            const int across_y = !across_x;
            draw_box_depth(ot, next, end, sx - 1, sy - 1, 3, 3,
                colour >> 16, colour >> 8, colour, 4);
            if (!draw_board_edge(ot + 4, next, end, previous_x, previous_y, sx, sy, colour) ||
                !draw_board_edge(ot + 4, next, end, previous_x + across_x, previous_y + across_y,
                    sx + across_x, sy + across_y, colour) ||
                !draw_board_edge(ot + 4, next, end, previous_x + 2 * across_x, previous_y + 2 * across_y,
                    sx + 2 * across_x, sy + 2 * across_y, 0x1b1b25)) return;
            if (i == state->route_count)
                draw_arrow(ot + 4, next, end, sx, sy, sx - previous_x, sy - previous_y, 10,
                           state->local_player == 2 ? 72 : 255, state->local_player == 2 ? 220 : 225,
                           state->local_player == 2 ? 255 : 48);
        }
        if (visible) {
            previous_x = sx;
            previous_y = sy;
        }
        previous = visible;
    }
}

static void draw_legal_tiles(uint32_t* ot, char** next, const char* end,
                            const grandleon_ui_state* state) {
    static const uint8_t strike[] = {249, 133, 103};
    static const uint8_t cast[] = {206, 157, 249};
    static const uint8_t restore[] = {153, 244, 164};
    static const uint8_t talk[] = {101, 221, 184};
    static const uint8_t deploy[] = {253, 217, 109};
    const uint8_t* colour = state->mode == GRANDLEON_UI_ATTACK ? strike :
        state->mode == GRANDLEON_UI_ABILITY ? (state->forecast_heals ? restore : cast) :
        state->mode == GRANDLEON_UI_TALK ? talk : deploy;
    for (unsigned i = 0; i < state->legal_tile_count; ++i) {
        // A broad casting band can span the whole board. Leave space for the
        // forecast and controls that follow the marker pass.
        if (end - *next < 2048 + 2 * (int)sizeof(TILE)) break;
        int32_t x, y, z, depth;
        int16_t sx, sy;
        if (grandleon_game_legal_tile(i, &x, &y, &z) &&
            ps1_render_project_world(x, y, z, &sx, &sy, &depth) &&
            sx >= 3 && sx < 317 && sy >= 2 && sy < 238) {
            draw_box_depth(ot, next, end, sx - 3, sy - 1, 7, 3,
                           colour[0], colour[1], colour[2], 4);
            if (state->mode == GRANDLEON_UI_ABILITY && state->forecast_heals)
                draw_box_depth(ot, next, end, sx - 1, sy - 3, 3, 7, restore[0], restore[1], restore[2], 4);
        }
    }
}

static void draw_threat_hint(uint32_t* ot, char** next, const char* end,
                             int x, int y, unsigned hint) {
    const int w = draw_badge(ot, next, end, x, y, "R1");
    draw_text(ot, next, end, x + w + 4, y,
              grandleon_game_text(hint == 1 ? GRANDLEON_TEXT_PIN_THREAT
                                            : GRANDLEON_TEXT_UNPIN_THREAT), 247, 239, 209);
}

/* Grounded corner brackets identify the actor and legal target even when their
 * team colours are difficult to distinguish. They use the live board camera. */
static void draw_unit_brackets(uint32_t* ot, char** next, const char* end,
                               unsigned focus, unsigned player, int target) {
    int32_t x, y, z, depth;
    int16_t sx[4], sy[4];
    static const int dx[] = {-1, 1, 1, -1};
    static const int dz[] = {-1, -1, 1, 1};
    if (!grandleon_game_focus_point(focus, &x, &y, &z)) return;
    y -= 61440;
    unsigned visible = 0;
    for (unsigned c = 0; c < 4; ++c)
        if (ps1_render_project_world(x + dx[c] * 57344, y, z + dz[c] * 57344,
                                     &sx[c], &sy[c], &depth)) visible |= 1U << c;
    const uint32_t rgb = target ? 0xf4896d : player == 2 ? 0x48dcff : 0xffe130;
    for (unsigned c = 0; c < 4; ++c) {
        // The target's inward tips distinguish it from the actor without
        // relying on red versus yellow, including at the edge of the view.
        if (target) {
            const unsigned opposite = (c + 2) & 3;
            const unsigned diagonal = (1U << c) | (1U << opposite);
            if ((visible & diagonal) == diagonal && !draw_board_edge(ot + 4, next, end, sx[c], sy[c],
                sx[c] + (sx[opposite] - sx[c]) / 6, sy[c] + (sy[opposite] - sy[c]) / 6, rgb)) return;
        }
        for (unsigned side = 0; side < 2; ++side) {
            unsigned neighbour = (c + (side ? 3 : 1)) % 4;
            const unsigned pair = (1U << c) | (1U << neighbour);
            if ((visible & pair) == pair && !draw_board_edge(ot + 4, next, end, sx[c], sy[c],
                sx[c] + (sx[neighbour] - sx[c]) / 3, sy[c] + (sy[neighbour] - sy[c]) / 3, rgb)) return;
        }
    }
}

static int project_focus_head(unsigned focus, int16_t* sx, int16_t* sy) {
    int32_t x, y, z, depth;
    return grandleon_game_focus_point(focus, &x, &y, &z) &&
           ps1_render_project_world(x, y - 65536 + 3072 + GRANDLEON_BOARD_UNIT_SCALE_Y,
                                    z, sx, sy, &depth);
}

static void draw_actor_marker(uint32_t* ot, char** next, const char* end, unsigned player) {
    int16_t sx, sy;
    if ((const char*)(*next + 2 * sizeof(POLY_F3)) > end ||
        !project_focus_head(0, &sx, &sy) || sx < 7 || sx > 312 || sy < 18 || sy > 239) return;

    // The HUD marker stays legible over foliage and clears the on-board HP bar.
    POLY_F3* marker = (POLY_F3*)*next;
    setPolyF3(marker);
    setXY3(marker, sx - 4, sy - 16, sx + 4, sy - 16, sx, sy - 11);
    if (player == 2) setRGB0(marker, 72, 220, 255);
    else setRGB0(marker, 255, 225, 48);
    addPrim(ot + 4, marker);
    POLY_F3* border = marker + 1;
    setPolyF3(border);
    setXY3(border, sx - 7, sy - 18, sx + 7, sy - 18, sx, sy - 9);
    setRGB0(border, 20, 29, 40);
    addPrim(ot + 4, border);
    *next = (char*)(border + 1);
}

static void draw_health_change(uint32_t* ot, char** next, const char* end,
                               int left, int top, int width, int height, int depth,
                               int health, int maximum, int after) {
    int current = (health * width + maximum - 1) / maximum;
    int projected = (after * width + maximum - 1) / maximum;
    if (current == projected && health != after) {
        // A real change should still read when both values round to one pixel.
        if (after > health) --current;
        else --projected;
    }
    const int kept = projected < current ? projected : current;
    if (kept > 0) {
        if (height >= 4) draw_box_depth(ot, next, end, left, top, kept, 1, 214, 246, 224, depth);
        draw_box_depth(ot, next, end, left, top, kept, height, 105, 194, 167, depth);
    }
    if (projected > current) draw_box_depth(ot, next, end, left + current, top,
        projected - current, height, 153, 244, 164, depth);
    if (current > projected) draw_box_depth(ot, next, end, left + projected, top,
        current - projected, height, 240, 139, 105, depth);
}

static void draw_projected_health(uint32_t* ot, char** next, const char* end,
                                  int x, int y, int health, int maximum, int after) {
    if (maximum <= 0 || health == after || x < 18 || x > 302 || y < 9 || y > 233) return;
    draw_health_change(ot, next, end, x - 14, y - 7, 28, 3, 4, health, maximum, after);
    draw_box_depth(ot, next, end, x - 15, y - 8, 30, 5,
                   after ? 20 : 235, after ? 29 : 192, after ? 40 : 85, 4);
}

static void draw_health_preview(uint32_t* ot, char** next, const char* end,
                                unsigned focus, int health, int maximum, int after) {
    int16_t sx, sy;
    if (health != after && project_focus_head(focus, &sx, &sy))
        draw_projected_health(ot, next, end, sx, sy, health, maximum, after);
}

static int inset(int value, int low, int high) {
    return value < low ? low : value > high ? high : value;
}

static void draw_bust(uint32_t* ot, char** next, const char* end, unsigned texture, int x, int y);
static void draw_additive_flare(uint32_t* ot, char** next, const char* end,
                                int x, int y, int rx, int ry,
                                uint8_t r, uint8_t g, uint8_t b, int depth);

static void draw_close_fighters(uint32_t* ot, char** next, const char* end,
                                const grandleon_ui_state* state) {
    const int y = state->show_fps ? 22 : 8;
    for (unsigned side = 0; side < 2; ++side) {
        grandleon_close_fighter fighter;
        if (!grandleon_game_close_fighter(side, &fighter)) continue;
        const int x = side ? 168 : 4;
        const int age = fighter.impact_age;
        const int hp = age < 0 ? fighter.hp.health : fighter.hp.after;
        const int trail = age >= 0 && age < 12 && !state->reduced_motion
            ? hp + (fighter.hp.health - hp) * (12 - age) / 12 : hp;
        const int hit_flash = (age >= 0 && age < 5 && !state->reduced_motion);
        /* Translucent hardware Gouraud slate-glass fighter nameplate (148 px wide
         * so 15-character names like "SER ROWAN VALE" render cleanly in full). */
        draw_panel(ot, next, end, x, y, 148, 34);
        draw_box(ot, next, end, side ? x + 143 : x + 1, y + 2, 4, 30,
                 side ? 214 : 68, side ? 86 : 162, side ? 72 : 228);
        if (hit_flash) {
            draw_box(ot, next, end, x, y, 148, 2, 255, 224, 128);
            draw_box(ot, next, end, x, y + 32, 148, 2, 255, 224, 128);
        }
        if (age >= 0 && age < 2 && !state->reduced_motion) {
            /* Real 2-tick ABR=1 additive white/gold impact flash over struck fighter. */
            const int fx = side ? 204 : 116;
            draw_additive_flare(ot, next, end, fx, 126, 26, 36, 220, 210, 175, 3);
            if (fighter.hp.after <= 0) {
                /* Lethal screen-edge crimson/gold vignette flash. */
                draw_additive_flare(ot, next, end, 160, 120, 158, 118, 96, 48, 22, 3);
            }
        }
        if (fighter.portrait_texture) draw_bust(ot, next, end, fighter.portrait_texture, x + 7, y + 5);
        draw_wrapped_text_box(ot, next, end, x + 36, y + 5, fighter.name, 247, 239, 209, 15, 1);
        draw_number(ot, next, end, x + 36, y + 19, hp, 247, 239, 209);
        for (int quarter = 1; quarter <= 3; ++quarter)
            draw_box_depth(ot, next, end, x + 66 + 72 * quarter / 4, y + 26,
                           1, 2, 14, 23, 38, 0);
        draw_box(ot, next, end, x + 66, y + 22, 72, 6, 38, 53, 67);
        if (fighter.hp.maximum > 0)
            draw_health_change(ot, next, end, x + 66, y + 22, 72, 6, 1,
                               trail, fighter.hp.maximum, hp);
    }
    if (state->combat_callout && *state->combat_callout) {
        unsigned cells = 0;
        for (const char* p = state->combat_callout; *p && cells < 24; ++cells)
            (void)grandleon_text_next(&p);
        const int width = 14 + (int)cells * 7;
        const int x = (320 - width) / 2;
        draw_panel(ot, next, end, x, 210, width, 22);
        draw_wrapped_text_box(ot, next, end, x + 7, 216, state->combat_callout,
                              253, 221, 144, cells, 1);
    }
}

static void draw_additive_flare(uint32_t* ot, char** next, const char* end,
                                int x, int y, int rx, int ry,
                                uint8_t r, uint8_t g, uint8_t b, int depth) {
    if ((const char*)(*next + sizeof(POLY_G4) + sizeof(DR_TPAGE)) > end) return;
    POLY_G4* flare = (POLY_G4*)*next;
    setPolyG4(flare);
    setXY4(flare, x, y - ry, x + rx, y, x - rx, y, x, y + ry);
    setRGB0(flare, r, g, b);
    setRGB1(flare, r >> 2, g >> 2, b >> 2);
    setRGB2(flare, r >> 2, g >> 2, b >> 2);
    setRGB3(flare, r, g, b);
    setSemiTrans(flare, 1);
    addPrim(ot + depth, flare);
    *next = (char*)(flare + 1);
    emit_abr_tpage(ot, next, end, depth, 1, 1);
}

/* 3D-projected spinning ground magic ring using PS1 hardware ABR=1 additive Gouraud strips. */
static void draw_magic_ring(uint32_t* ot, char** next, const char* end,
                            int32_t wx, int32_t wy, int32_t wz,
                            int radius_q16, int spin_step,
                            uint8_t r, uint8_t g, uint8_t b) {
    /* 16-entry Q8 unit circle table for smooth spinning octagram ring. */
    static const int16_t kCos16[16] = {
        256, 236, 181, 98, 0, -98, -181, -236,
        -256, -236, -181, -98, 0, 98, 181, 236
    };
    const int32_t inner_r = radius_q16 * 3 / 4;
    int emitted = 0;
    for (int s = 0; s < 8; ++s) {
        if ((const char*)(*next + sizeof(POLY_G4) + sizeof(DR_TPAGE)) > end) break;
        const int a0 = (s * 2 + spin_step) & 15;
        const int a1 = (a0 + 2) & 15;
        const int32_t ox0 = wx + (radius_q16 * kCos16[a0] >> 8);
        const int32_t oz0 = wz + (radius_q16 * kCos16[(a0 + 12) & 15] >> 8);
        const int32_t ox1 = wx + (radius_q16 * kCos16[a1] >> 8);
        const int32_t oz1 = wz + (radius_q16 * kCos16[(a1 + 12) & 15] >> 8);
        const int32_t ix0 = wx + (inner_r * kCos16[a0] >> 8);
        const int32_t iz0 = wz + (inner_r * kCos16[(a0 + 12) & 15] >> 8);
        const int32_t ix1 = wx + (inner_r * kCos16[a1] >> 8);
        const int32_t iz1 = wz + (inner_r * kCos16[(a1 + 12) & 15] >> 8);
        int16_t px[4], py[4];
        int32_t d;
        if (!ps1_render_project_world(ox0, wy, oz0, &px[0], &py[0], &d) ||
            !ps1_render_project_world(ox1, wy, oz1, &px[1], &py[1], &d) ||
            !ps1_render_project_world(ix0, wy, iz0, &px[2], &py[2], &d) ||
            !ps1_render_project_world(ix1, wy, iz1, &px[3], &py[3], &d)) continue;
        POLY_G4* seg = (POLY_G4*)*next;
        setPolyG4(seg);
        setXY4(seg, px[0], py[0], px[1], py[1], px[2], py[2], px[3], py[3]);
        setRGB0(seg, r, g, b);
        setRGB1(seg, r, g, b);
        setRGB2(seg, r >> 2, g >> 2, b >> 2);
        setRGB3(seg, r >> 2, g >> 2, b >> 2);
        setSemiTrans(seg, 1);
        addPrim(ot + 4, seg);
        *next = (char*)(seg + 1);
        emitted = 1;
    }
    if (emitted) emit_abr_tpage(ot, next, end, 4, 1, 1);
}

/* Tall rising translucent ABR=1 energy pillar for spells and healing rites. */
static void draw_light_pillar(uint32_t* ot, char** next, const char* end,
                              int x, int base_y, int half_w, int height,
                              uint8_t r, uint8_t g, uint8_t b) {
    if (half_w <= 0 || height <= 4) return;
    if ((const char*)(*next + sizeof(POLY_G4) * 2u + sizeof(DR_TPAGE)) > end) return;
    const int top_y = base_y - height < 0 ? 0 : base_y - height;
    POLY_G4* outer = (POLY_G4*)*next;
    setPolyG4(outer);
    setXY4(outer, x - half_w, top_y, x + half_w, top_y, x - half_w, base_y, x + half_w, base_y);
    setRGB0(outer, 0, 0, 0);
    setRGB1(outer, 0, 0, 0);
    setRGB2(outer, r, g, b);
    setRGB3(outer, r, g, b);
    setSemiTrans(outer, 1);
    addPrim(ot + 4, outer);
    *next = (char*)(outer + 1);
    if (half_w >= 3) {
        const int cw = half_w / 2;
        POLY_G4* core = (POLY_G4*)*next;
        setPolyG4(core);
        setXY4(core, x - cw, top_y, x + cw, top_y, x - cw, base_y, x + cw, base_y);
        setRGB0(core, r >> 3, g >> 3, b >> 3);
        setRGB1(core, r >> 3, g >> 3, b >> 3);
        setRGB2(core, 224, 240, 255);
        setRGB3(core, 224, 240, 255);
        setSemiTrans(core, 1);
        addPrim(ot + 4, core);
        *next = (char*)(core + 1);
    }
    emit_abr_tpage(ot, next, end, 4, 1, 1);
}

/* Curved 4-segment sweeping blade slash crescent using ABR=1 additive ribbons. */
static void draw_slash_ribbon(uint32_t* ot, char** next, const char* end,
                              int cx, int cy, int age, int dir,
                              uint8_t r, uint8_t g, uint8_t b) {
    static const int8_t kArcX[5] = {-16, -9, 0, 9, 15};
    static const int8_t kArcY[5] = {-14, -5, 2, 7, 13};
    static const int8_t kThick[5] = {1, 4, 6, 4, 1};
    int emitted = 0;
    const int max_seg = age < 3 ? age + 2 : 4;
    for (int s = 0; s < max_seg && s < 4; ++s) {
        if ((const char*)(*next + sizeof(POLY_G4) + sizeof(DR_TPAGE)) > end) break;
        const int x0 = cx + kArcX[s] * dir;
        const int y0 = cy + kArcY[s];
        const int x1 = cx + kArcX[s + 1] * dir;
        const int y1 = cy + kArcY[s + 1];
        const int t0 = kThick[s];
        const int t1 = kThick[s + 1];
        POLY_G4* seg = (POLY_G4*)*next;
        setPolyG4(seg);
        setXY4(seg, x0, y0 - t0, x1, y1 - t1, x0 - dir * t0, y0 + t0, x1 - dir * t1, y1 + t1);
        setRGB0(seg, 245, 248, 225);
        setRGB1(seg, 245, 248, 225);
        setRGB2(seg, r, g, b);
        setRGB3(seg, r, g, b);
        setSemiTrans(seg, 1);
        addPrim(ot + 4, seg);
        *next = (char*)(seg + 1);
        emitted = 1;
    }
    if (emitted) emit_abr_tpage(ot, next, end, 4, 1, 1);
}

static void draw_heal_cross(uint32_t* ot, char** next, const char* end, int x, int y) {
    draw_box_depth(ot, next, end, x - 3, y - 1, 7, 3, 113, 217, 149, 4);
    draw_box_depth(ot, next, end, x - 1, y - 3, 3, 7, 169, 247, 177, 4);
    draw_additive_flare(ot, next, end, x, y, 8, 8, 96, 210, 128, 4);
}

/* Emit one textured ABR=1 additive VFX quad from our 64x64 4bpp VFX atlas
 * (no separate DR_TPAGE needed — tpage & clut live right inside POLY_FT4). */
static void draw_vfx_quad(uint32_t* ot, char** next, const char* end,
                          int cx, int cy, int hw, int hh,
                          int u0, int v0, int uw, int vh,
                          uint8_t r, uint8_t g, uint8_t b, int flip_x, int depth) {
    const unsigned int tex = g_grandleon_vfx_texture_index;
    if (!tex || hw < 1 || hh < 1 || (const char*)(*next + sizeof(POLY_FT4)) > end) return;
    const int bu = ps1_texture_u_offset(tex) + u0;
    const int bv = ps1_texture_v_offset(tex) + v0;
    const int u_l = flip_x ? (bu + uw - 1) : bu;
    const int u_r = flip_x ? bu : (bu + uw - 1);
    POLY_FT4* q = (POLY_FT4*)*next;
    setPolyFT4(q);
    setSemiTrans(q, 1);
    setXY4(q, cx - hw, cy - hh, cx + hw, cy - hh, cx - hw, cy + hh, cx + hw, cy + hh);
    setUV4(q, u_l, bv, u_r, bv, u_l, bv + vh - 1, u_r, bv + vh - 1);
    setRGB0(q, r, g, b);
    q->tpage = (uint16_t)((ps1_texture_tpage(tex) & ~(3u << 5u)) | (1u << 5u));
    q->clut = ps1_texture_clut(tex);
    addPrim(ot + depth, q);
    *next = (char*)(q + 1);
}

static void draw_projectile(uint32_t* ot, char** next, const char* end,
                             const grandleon_battle_impact* impact, int x, int y) {
    int16_t sx, sy;
    int32_t depth;
    if (!ps1_render_project_world(
        impact->from[0], impact->from[1], impact->from[2], &sx, &sy, &depth)) return;
    const int progress = impact->age + 10;
    /* Cast-side spinning textured rune circle under caster during spells & heals */
    if (impact->style == 5u || impact->style == 6u || impact->style == 7u) {
        const int rw = 10 + progress;
        const int rh = 4 + progress / 3;
        const uint8_t cr = impact->style == 7u ? 110u : 156u;
        const uint8_t cg = impact->style == 7u ? 228u : 148u;
        const uint8_t cb = impact->style == 7u ? 168u : 244u;
        draw_vfx_quad(ot, next, end, sx, sy + 12, rw, rh, 0, 0, 32, 32, cr, cg, cb, 0, 4);
    }
    if (!impact->projectile) return;
    const int px = sx + (x - sx) * progress / 10;
    const int py = sy + (y + 8 - sy) * progress / 10 - progress * (10 - progress) / 3;
    if (impact->projectile == GRANDLEON_PROJECTILE_ARROW) {
        const int flip = x < sx ? 1 : 0;
        const int tail = progress > 2 ? progress - 2 : 0;
        const int tx = sx + (x - sx) * tail / 10;
        const int ty = sy + (y + 8 - sy) * tail / 10 - tail * (10 - tail) / 3;
        draw_board_edge(ot + 4, next, end, px, py, tx, ty, 0xffe4a0);
        if (g_grandleon_vfx_texture_index) {
            draw_vfx_quad(ot, next, end, px, py, 14, 7, 32, 48, 32, 16, 244, 212, 136, flip, 4);
        } else {
            const int dx = (x - sx) * 3;
            const int dy = (y + 8 - sy) * 3 + (2 * progress - 10) * 10;
            draw_arrow(ot + 4, next, end, px, py, dx, dy, 8, 255, 215, 125);
        }
    }
    else if (impact->projectile == GRANDLEON_PROJECTILE_HEAL) {
        draw_vfx_quad(ot, next, end, px, py, 10, 10, 32, 32, 32, 16, 132, 240, 168, 0, 4);
        draw_heal_cross(ot, next, end, px, py);
    }
    else {
        const int tail = progress > 2 ? progress - 2 : 0;
        const int tx = sx + (x - sx) * tail / 10;
        const int ty = sy + (y + 8 - sy) * tail / 10 - tail * (10 - tail) / 3;
        draw_board_edge(ot + 4, next, end, px, py, tx, ty, 0xa381dc);
        if (g_grandleon_vfx_texture_index) {
            draw_vfx_quad(ot, next, end, px, py, 12, 12, 32, 32, 32, 16, 178, 152, 248, 0, 4);
            draw_vfx_quad(ot, next, end, tx, ty, 7, 7, 32, 32, 32, 16, 118, 198, 248, 0, 4);
        } else {
            draw_additive_flare(ot, next, end, px, py, 9, 9, 148, 112, 232, 4);
        }
    }
}

static void draw_battle_impact(uint32_t* ot, char** next, const char* end,
                               const grandleon_ui_state* state) {
    grandleon_battle_impact impact;
    int16_t x, y;
    int32_t depth;
    if (!grandleon_game_battle_impact(&impact) || !ps1_render_project_world(
        impact.to[0], impact.to[1], impact.to[2], &x, &y, &depth) ||
        x < -12 || x > 331 || y < -12 || y > 246) return;
    const int age = impact.age;
    const int reduced_motion = state->reduced_motion;
    if (!state->combat_view_active && impact.maximum > 0 && impact.before != impact.health) {
        const int remaining = age < 0 ? 12 : age < 12 && !reduced_motion ? 12 - age : 0;
        const int shown = impact.health + (impact.before - impact.health) * remaining / 12;
        const int left = inset(x - 18, 3, 281);
        const int bar_y = inset(y - 7, 17, 233);
        draw_health_change(ot, next, end, left, bar_y, 36, 4, 4,
                           shown, impact.maximum,
                           age >= 0 ? impact.health : shown);
        draw_box_depth(ot, next, end, left - 1, bar_y - 1, 38, 6, 20, 29, 40, 4);
    }
    if (age < 0) {
        if (!reduced_motion) draw_projectile(ot, next, end, &impact, x, y);
        return;
    }
    const char* miss = impact.missed ? grandleon_game_text(GRANDLEON_TEXT_MISS) : 0;
    int cells = 1;
    if (miss) {
        cells = 0;
        for (const char* cursor = miss; *cursor; ++cells) (void)grandleon_text_next(&cursor);
    } else {
        int magnitude = impact.amount < 0 ? -impact.amount : impact.amount;
        for (; magnitude >= 10; magnitude /= 10) ++cells;
        cells += impact.amount != 0;
    }
    const int width = cells * 7 + 5;
    const int left = inset(x - width / 2, 2, 318 - width);
    const int bounce = age < 14 ? age * (14 - age) / 4 : 0;
    const int top = inset(y - 22 - (reduced_motion ? 0 : age / 3 + bounce), 2, 220);
    draw_box_depth(ot, next, end, left, top, width, 13, 14, 23, 38, 2);
    draw_box_depth(ot, next, end, left - 1, top - 1, width + 2, 15, 169, 119, 69, 2);
    if (!impact.missed && impact.health <= 0 && impact.amount < 0) {
        const int ko_x = inset(left + width + 2, 2, 294);
        draw_badge(ot, next, end, ko_x, top, "KO");
    }
    if (miss) {
        draw_text(ot, next, end, left + 2, top, miss, 210, 222, 237);
        if (!reduced_motion && age < 8) {
            int dx = 4 + age / 2;
            draw_board_edge(ot + 4, next, end, x + dx, y + 7, x + dx + 4, y + 3, 0xa2c4d9);
            draw_board_edge(ot + 4, next, end, x + dx + 4, y + 9, x + dx + 7, y + 6, 0xd2deed);
        }
    }
    else {
        if (impact.amount > 0) draw_glyph(ot, next, end, left + 2, top, '+', 153, 244, 164);
        draw_number(ot, next, end, left + (impact.amount > 0 ? 9 : 2), top, impact.amount,
                    impact.amount > 0 ? 153 : 252, impact.amount > 0 ? 244 : 183,
                    impact.amount > 0 ? 164 : 116);
        if (!reduced_motion && age < 11) {
            const uint8_t bright = (uint8_t)(224 - age * 18);
            const int32_t ring_y = impact.to[1] - GRANDLEON_BOARD_UNIT_SCALE_Y + 4096;
            const int32_t ring_r = 44000 + age * 4600;
            /* Real ABR=1 additive impact flash over struck/healed fighter (age 0..2/3) */
            if (age <= (impact.high_impact || impact.amount > 0 ? 3 : 2)) {
                const uint8_t fa = (uint8_t)(190 - age * 44);
                const uint8_t fr = impact.amount > 0 ? (uint8_t)(fa * 3 / 5) : fa;
                const uint8_t fg = impact.amount > 0 ? fa : (uint8_t)(fa * 9 / 10);
                const uint8_t fb = impact.amount > 0 ? (uint8_t)(fa * 3 / 4) : (uint8_t)(fa * 2 / 3);
                draw_additive_flare(ot, next, end, x, y + 4, 15, 20, fr, fg, fb, 4);
            }
            if (impact.amount > 0) {
                /* Emerald-gold textured sanctuary rune circle + feathered light column! */
                if (g_grandleon_vfx_texture_index) {
                    draw_vfx_quad(ot, next, end, x, y + 16, 14 + age * 2, 6 + age / 2, 0, 0, 32, 32,
                                  (uint8_t)(bright / 2), bright, (uint8_t)(bright * 3 / 4), 0, 4);
                    draw_vfx_quad(ot, next, end, x, y - 6, 14 - age, 26 + age * 2, 0, 32, 32, 32,
                                  (uint8_t)(bright * 3 / 5), bright, (uint8_t)(bright * 4 / 5), 0, 4);
                } else {
                    draw_magic_ring(ot, next, end, impact.to[0], ring_y, impact.to[2],
                                    ring_r, age, (uint8_t)(bright / 2), bright, (uint8_t)(bright * 3 / 4));
                    draw_light_pillar(ot, next, end, x, y + 18, 12 - age, 36 + age * 4,
                                      (uint8_t)(bright * 3 / 5), bright, (uint8_t)(bright * 4 / 5));
                }
                if (age < 7) draw_heal_cross(ot, next, end, x + 5 + age, y + 6 - age);
            } else if (impact.projectile == GRANDLEON_PROJECTILE_MAGIC || impact.style == 5u || impact.style == 6u) {
                /* Textured arcane rune circle + feathered lightning/astral beam + starburst! */
                if (g_grandleon_vfx_texture_index) {
                    draw_vfx_quad(ot, next, end, x, y + 16, 15 + age * 2, 6 + age / 2, 0, 0, 32, 32,
                                  (uint8_t)(bright * 3 / 4), (uint8_t)(bright * 3 / 5), bright, 0, 4);
                    draw_vfx_quad(ot, next, end, x, y - 8, (impact.style == 6u ? 18 : 13) - age, 28 + age * 2, 0, 32, 32, 32,
                                  (uint8_t)(bright * 2 / 3), (uint8_t)(bright * 4 / 5), bright, 0, 4);
                    draw_vfx_quad(ot, next, end, x, y + 4, 12 + age * 2, 10 + age, 32, 32, 32, 16,
                                  bright, (uint8_t)(bright * 9 / 10), bright, 0, 4);
                } else {
                    draw_magic_ring(ot, next, end, impact.to[0], ring_y, impact.to[2],
                                    ring_r, age * 2, (uint8_t)(bright * 3 / 4), (uint8_t)(bright / 2), bright);
                    draw_light_pillar(ot, next, end, x, y + 18, 11 - age, 42 + age * 4,
                                      (uint8_t)(bright * 2 / 3), (uint8_t)(bright * 3 / 4), bright);
                }
            } else if (age < 8) {
                /* Textured curved blade slash / twin X-slash / polearm lance / heavy cleave! */
                const int dir = impact.from[0] <= impact.to[0] ? 1 : -1;
                if (g_grandleon_vfx_texture_index) {
                    if (impact.style == 2u) {
                        /* Polearm piercing lance */
                        draw_vfx_quad(ot, next, end, x, y + 4, 22 + age * 2, 9, 32, 48, 32, 16,
                                      (uint8_t)(bright * 9 / 10), bright, bright, dir < 0, 4);
                    } else {
                        const int sz = impact.style == 3u ? 22 + age * 2 : 16 + age;
                        draw_vfx_quad(ot, next, end, x, y + 4, sz, sz, 32, 0, 32, 32,
                                      bright, (uint8_t)(bright * 4 / 5), (uint8_t)(bright * 2 / 5), dir < 0, 4);
                        if (impact.style == 1u && age >= 2) {
                            draw_vfx_quad(ot, next, end, x, y + 4, sz - 2, sz - 2, 32, 0, 32, 32,
                                          bright, (uint8_t)(bright * 9 / 10), (uint8_t)(bright * 2 / 3), dir > 0, 4);
                        }
                    }
                    if (impact.style == 3u || impact.high_impact) {
                        draw_vfx_quad(ot, next, end, x, y + 16, 15 + age * 2, 6 + age / 2, 0, 0, 32, 32,
                                      bright, (uint8_t)(bright * 3 / 4), (uint8_t)(bright / 3), 0, 4);
                    }
                    draw_vfx_quad(ot, next, end, x, y + 4, 12 + age * 2, 9 + age, 32, 32, 32, 16,
                                  bright, (uint8_t)(bright * 9 / 10), (uint8_t)(bright * 4 / 5), 0, 4);
                } else {
                    draw_slash_ribbon(ot, next, end, x, y + 6, age, dir,
                                      bright, (uint8_t)(bright * 3 / 4), (uint8_t)(bright / 3));
                    draw_magic_ring(ot, next, end, impact.to[0], ring_y, impact.to[2],
                                    ring_r, age, bright, (uint8_t)(bright * 4 / 5), (uint8_t)(bright / 3));
                }
            }
        }
    }
}

static void draw_settings_rows(uint32_t* ot, char** next, const char* end,
                               const grandleon_ui_state* state, int x, int y) {
    const unsigned labels[] = {GRANDLEON_TEXT_CLOSE_VIEW, GRANDLEON_TEXT_SHOW_FPS,
        GRANDLEON_TEXT_MUSIC, GRANDLEON_TEXT_EFFECTS, GRANDLEON_TEXT_LANGUAGE};
    const int offsets[] = {0, 16, 32, 58, 84, 100, 116};
    for (unsigned row = 0; row < state->settings_menu_count; ++row) {
        const int line = y + offsets[row];
        const int zoom = row + 1 == state->settings_menu_count;
        const int reduced = row + 2 == state->settings_menu_count;
        const int audio = row == 2 || row == 3;
        if (row == state->settings_menu_index) {
            draw_focus(ot, next, end, x - 9, line - 2, 195, audio ? 25 : 15);
            draw_glyph(ot, next, end, x - 6, line, '>', 226, 190, 111);
        }
        draw_text(ot, next, end, x, line,
                  grandleon_game_text(zoom ? GRANDLEON_TEXT_BOARD_ZOOM :
                                      reduced ? GRANDLEON_TEXT_REDUCED_MOTION : labels[row]), 247, 239, 209);
        if (audio) {
            const unsigned value = row == 2 ? state->music_volume : state->effects_volume;
            draw_box_depth(ot, next, end, x + 5 + (int)(value * 120 / 100), line + 15, 3, 10, 247, 239, 209, 1);
            if (value) draw_box_depth(ot, next, end, x + 5, line + 18, (int)(value * 120 / 100), 4, 226, 190, 111, 1);
            draw_box_depth(ot, next, end, x + 5, line + 18, 123, 4, 31, 46, 57, 1);
            draw_number(ot, next, end, x + 147, line + 12, value, 226, 190, 111);
            draw_text(ot, next, end, x + 169, line + 12, "%", 226, 190, 111);
        } else if (zoom) {
            draw_text(ot, next, end, x + 143, line,
                      grandleon_game_text(GRANDLEON_TEXT_ZOOM_CLOSE + state->board_zoom), 94, 206, 227);
        } else {
            const int enabled = reduced ? state->reduced_motion : row == 0 ? state->close_combat : state->show_fps;
            draw_text(ot, next, end, x + 143, line, row == 4 && !reduced ? state->language_code
                : grandleon_game_text(enabled ? GRANDLEON_TEXT_ON : GRANDLEON_TEXT_OFF), 94, 206, 227);
        }
    }
}

static void draw_overview_map(uint32_t* ot, char** next, const char* end,
                              const grandleon_ui_state* state) {
    static const uint8_t colours[][3] = {
        {64,126,167}, {59,99,71}, {128,118,109}, {194,166,128},
        {131,155,96}, {198,177,105}, {202,216,223}, {48,54,70}
    };
    const int scale = 64 / GRANDLEON_OVERVIEW_COLUMNS < 48 / GRANDLEON_OVERVIEW_ROWS
        ? 64 / GRANDLEON_OVERVIEW_COLUMNS : 48 / GRANDLEON_OVERVIEW_ROWS;
    const int cell = scale > 8 ? 8 : scale;
    const int w = cell * GRANDLEON_OVERVIEW_COLUMNS, h = cell * GRANDLEON_OVERVIEW_ROWS;
    const int left = 9, top = 231 - h;
    for (unsigned player = 0; player < state->overview_players; ++player) {
        const int x = left + (state->overview_start_x[player] + GRANDLEON_OVERVIEW_WIDTH)
            * w / (2 * GRANDLEON_OVERVIEW_WIDTH);
        const int y = top + (GRANDLEON_OVERVIEW_HEIGHT - state->overview_start_z[player])
            * h / (2 * GRANDLEON_OVERVIEW_HEIGHT);
        draw_box_depth(ot, next, end, x - 1, y - 1, 3, 3,
                       player ? 72 : 255, player ? 220 : 225, player ? 255 : 48, 1);
        draw_box_depth(ot, next, end, x - 2, y - 2, 5, 5, 15, 24, 34, 2);
    }
#ifdef GRANDLEON_MIPSYNC_SIGHT
    for (int row = 0; row < GRANDLEON_OVERVIEW_ROWS; ++row) {
        for (int column = 0; column < GRANDLEON_OVERVIEW_COLUMNS;) {
            const uint8_t sample = grandleon_game_overview_ink(column, row);
            const uint8_t* ink = colours[sample & 7U];
            const unsigned shade = (sample & 8U) ? 3U : 5U;
            int end_column = column + 1;
            while (end_column < GRANDLEON_OVERVIEW_COLUMNS &&
                   grandleon_game_overview_ink(end_column, row) == sample) ++end_column;
            draw_box_depth(ot, next, end, left + column * cell, top + row * cell,
                           (end_column - column) * cell, cell,
                           ink[0] * shade / 5U, ink[1] * shade / 5U, ink[2] * shade / 5U, 3);
            column = end_column;
        }
    }
#else
    const uint8_t* run = g_grandleon_overview_runs;
    for (int row = 0; row < GRANDLEON_OVERVIEW_ROWS; ++row) {
        for (int column = 0; column < GRANDLEON_OVERVIEW_COLUMNS;) {
            const uint8_t* ink = colours[*run >> 5];
            int length = (*run++ & 31) + 1;
            draw_box_depth(ot, next, end, left + column * cell, top + row * cell,
                           length * cell, cell, ink[0], ink[1], ink[2], 3);
            column += length;
        }
    }
#endif
    for (int corner = 0; corner < 4; ++corner) {
        draw_box_depth(ot, next, end, (corner & 1) ? left + w : left - 3,
            (corner & 2) ? top + h : top - 3, 3, 3, 232, 193, 109, 3);
    }
    draw_box_depth(ot, next, end, left - 1, top - 1, w + 2, h + 2, 164, 126, 65, 4);
    draw_box_depth(ot, next, end, left - 3, top - 3, w + 6, h + 6, 23, 32, 45, 4);
    draw_box_depth(ot, next, end, left - 1, top, w + 6, h + 6, 5, 9, 17, 4);
}

static void draw_overview_guides(uint32_t* ot, char** next, const char* end,
                                 const grandleon_ui_state* state) {
    if (!state->overview_width) return;
    const int32_t width = state->overview_width * 65536;
    const int32_t height = state->overview_height * 65536;
    const int32_t corners[][2] = {{-width, -height}, {width, -height},
                                  {width, height}, {-width, height}};
    int16_t x[4], y[4];
    int32_t depth;
    unsigned visible = 0;
    for (unsigned corner = 0; corner < 4; ++corner) {
        if (ps1_render_project_world(corners[corner][0], 0, corners[corner][1],
                                     &x[corner], &y[corner], &depth)) {
            visible |= 1U << corner;
        }
    }
    for (unsigned edge = 0; edge < 4; ++edge) {
        const unsigned last = (edge + 1) % 4;
        const unsigned pair = (1U << edge) | (1U << last);
        if ((visible & pair) == pair &&
            !draw_board_edge(ot + 3, next, end, x[edge], y[edge], x[last], y[last], 0xedd598)) return;
    }
    for (unsigned player = 0; player < state->overview_players; ++player) {
        int16_t start_x, start_y;
        if (!ps1_render_project_world(state->overview_start_x[player] * 65536, 0,
                                      state->overview_start_z[player] * 65536,
                                      &start_x, &start_y, &depth)) continue;
        draw_box_depth(ot, next, end, start_x - 2, start_y - 2, 5, 5,
                       player ? 72 : 255, player ? 220 : 225, player ? 255 : 48, 3);
        draw_box_depth(ot, next, end, start_x - 3, start_y - 3, 7, 7, 27, 30, 27, 3);
    }
}

static void draw_menu_row(
    uint32_t* ordering_table, char** next_packet, const char* packet_end,
    int x, int y, const char* label, int selected
) {
    if (selected) {
        draw_focus(ordering_table, next_packet, packet_end, x, y - 2, 124, 16);
        draw_glyph(ordering_table, next_packet, packet_end, x + 2, y, '>', 255, 205, 68);
    }
    draw_text(ordering_table, next_packet, packet_end, x + 11, y, label,
              selected ? 255 : 210, selected ? 239 : 218, selected ? 162 : 228);
}

#ifdef GRANDLEON_MIPSYNC_MERCHANT
static int merchant_position(int16_t* sx, int16_t* sy) {
    int32_t x, y, z, depth;
    return grandleon_game_merchant_tile(&x, &y, &z) && ps1_render_project_world(x, y, z, sx, sy, &depth);
}
#endif

static void draw_ground_equipment(uint32_t* ot, char** next, const char* end,
                                  const grandleon_ui_state* state) {
    if (state->combat_view_active || state->mode == GRANDLEON_UI_STAGE_OVERVIEW) return;
#ifdef GRANDLEON_MIPSYNC_MERCHANT
    int16_t shop_x, shop_y;
    if (merchant_position(&shop_x, &shop_y) && shop_x >= 9 && shop_x <= 310 && shop_y >= 13 && shop_y <= 231) {
        for (int stripe = -6; stripe <= 4; stripe += 5)
            draw_box(ot, next, end, shop_x + stripe, shop_y - 11, 3, 5, 122, 46, 62);
        draw_box(ot, next, end, shop_x - 7, shop_y - 11, 15, 5, 246, 204, 129);
        draw_box(ot, next, end, shop_x - 5, shop_y - 3, 11, 2, 194, 140, 74);
        draw_box(ot, next, end, shop_x - 5, shop_y - 6, 11, 5, 103, 56, 39);
        draw_box(ot, next, end, shop_x - 8, shop_y - 12, 17, 13, 28, 30, 36);
    }
#endif
    for (unsigned index = 0; index < grandleon_game_ground_count(); ++index) {
        int32_t x, y, z, depth;
        int16_t sx, sy;
        if (!grandleon_game_ground_tile((uint16_t)index, &x, &y, &z) ||
            !ps1_render_project_world(x, y, z, &sx, &sy, &depth) ||
            sx < 0 || sx > 320 || sy < 0 || sy > 240) continue;
        /* A small closed chest marks a tile, never an unseen room. */
        // The ordering table prepends packets. Submit the latch first.
        draw_box(ot, next, end, sx - 1, sy - 5, 3, 4, 255, 221, 115);
        draw_box(ot, next, end, sx - 6, sy - 7, 13, 3, 193, 134, 72);
        draw_box(ot, next, end, sx - 5, sy - 5, 11, 6, 100, 63, 39);
    }
    for (unsigned index = 0; index < grandleon_game_glint_count(); ++index) {
        int32_t x, y, z, depth;
        int16_t sx, sy;
        if (!grandleon_game_glint_tile((uint16_t)index, &x, &y, &z) ||
            !ps1_render_project_world(x, y, z, &sx, &sy, &depth) ||
            sx < 5 || sx > 315 || sy < 5 || sy > 235) continue;
        draw_box(ot, next, end, sx - 3, sy, 7, 1, 242, 207, 119);
        draw_box(ot, next, end, sx, sy - 3, 1, 7, 255, 235, 179);
        draw_box(ot, next, end, sx - 4, sy - 1, 9, 3, 56, 37, 20);
        draw_box(ot, next, end, sx - 1, sy - 4, 3, 9, 56, 37, 20);
    }
}

static int draw_discovery_notice(uint32_t* ot, char** next, const char* end, int x) {
    const char* notice = grandleon_game_discovery_notice();
    if (!*notice) return 0;
    const char* pack_full = grandleon_game_discovery_pack_full();
    draw_panel(ot, next, end, x, 8, 168, *pack_full ? 49 : 34);
    draw_text(ot, next, end, x + 8, 13, grandleon_game_discovery_heading(), 94, 206, 227);
    draw_text(ot, next, end, x + 8, 27, notice, 255, 222, 139);
    if (*pack_full) draw_text(ot, next, end, x + 8, 41, pack_full, 230, 215, 185);
    return 1;
}

static void draw_bust(uint32_t* ot, char** next, const char* end, unsigned texture, int x, int y) {
    if (!texture || (const char*)(*next + sizeof(POLY_FT4)) > end) return;
    ps1_texture_ensure_resident(texture);
    POLY_FT4* bust = (POLY_FT4*)*next;
    const int h = ps1_texture_height(texture) / 2 - 1;
    const int u = ps1_texture_u_offset(texture) + (ps1_texture_width(texture) - h) / 2;
    const int v = ps1_texture_v_offset(texture);
    setPolyFT4(bust);
    setXY4(bust, x, y, x + 24, y, x, y + 24, x + 24, y + 24);
    setUV4(bust, u, v, u + h, v, u, v + h, u + h, v + h);
    setRGB0(bust, 128, 128, 128);
    bust->clut = ps1_texture_clut(texture);
    bust->tpage = ps1_texture_tpage(texture);
    addPrim(ot + 2, bust);
    *next = (char*)(bust + 1);
    draw_box_depth(ot, next, end, x - 1, y - 1, 26, 26, 201, 166, 93, 3);
}

static void draw_inspector(uint32_t* ot, char** next, const char* end,
                           const grandleon_ui_state* state) {
    const int x = state->cursor_on_left ? 160 : 6;
    static const uint8_t colours[][3] = {{161,179,193},{255,225,48},{72,220,255},{244,137,109},{133,152,170}};
    const uint8_t* colour = colours[state->inspector_kind];
    draw_panel(ot, next, end, x, 8, 154, 40);
    draw_box(ot, next, end, x + 2, 11, 3, 34, colour[0], colour[1], colour[2]);
    const int has_bust = state->inspector_kind && state->portrait_texture;
    const int label = has_bust ? 37 : 9;
    draw_wrapped_text_box(ot, next, end, x + label, 12, state->inspector,
                          247, 239, 209, has_bust ? 15 : 19, 1);
    if (state->inspector_kind) {
        if (has_bust) draw_bust(ot, next, end, state->portrait_texture, x + 9, 16);
        draw_text(ot, next, end, x + label, 24, "HP", 168, 181, 196);
        draw_number(ot, next, end, x + label + 18, 24, state->actor_health, 247, 239, 209);
        draw_glyph(ot, next, end, x + label + 40, 24, '/', 168, 181, 196);
        draw_number(ot, next, end, x + label + 47, 24, state->actor_maximum, 205, 214, 224);
        draw_text(ot, next, end, x + label + 74, 24,
            state->inspector_kind == 4 ? "DONE" : state->inspector_kind == 3 ? "FOE" : "RDY",
            colour[0], colour[1], colour[2]);
        if (state->actor_maximum > 0) {
            const int bar_w = has_bust ? 106 : 134;
            int fill = (bar_w * state->actor_health + state->actor_maximum - 1) / state->actor_maximum;
            if (fill > bar_w) fill = bar_w;
            if (fill < 0) fill = 0;
            if (fill > 0) {
                draw_box_depth(ot, next, end, x + label, 37, fill, 1, 251, 243, 197, 1);
                draw_box_depth(ot, next, end, x + label, 37, fill, 4, colour[0], colour[1], colour[2], 1);
            }
            draw_box_depth(ot, next, end, x + label, 37, bar_w, 4, 34, 46, 58, 2);
            draw_box_depth(ot, next, end, x + label - 1, 36, bar_w + 2, 6, 12, 18, 29, 2);
        }
    } else {
        draw_text(ot, next, end, x + 9, 27, "MV", 168, 181, 196);
        draw_number(ot, next, end, x + 28, 27, state->inspector_move_cost, 247, 239, 209);
        draw_text(ot, next, end, x + 56, 27, "ELV", 168, 181, 196);
        draw_number(ot, next, end, x + 82, 27, state->inspector_elev, 247, 239, 209);
    }
}

static void draw_board_unit_overlays(uint32_t* ot, char** next, const char* end,
                                     const grandleon_ui_state* state) {
    if (state->mode == GRANDLEON_UI_STAGE_OVERVIEW ||
        state->mode >= GRANDLEON_UI_TITLE) return;
    grandleon_board_unit_marker units[24];
    const unsigned count = grandleon_game_board_units(units, 24U);
    if (!count) return;
    /* 1. True ground-plane ABR=2 subtractive contact shadows anchored at terrain
     * height so shadows stay glued to the ground even when units hop or lunge. */
    static const int32_t sx_off[4] = {0, 44000, -44000, 0};
    static const int32_t sz_off[4] = {-34000, 0, 0, 34000};
    for (unsigned i = 0; i < count; ++i) {
        if ((end - *next) < 2600) break;
        int16_t px[4], py[4];
        int32_t depth = 0, center_depth = 0;
        int16_t cx, cy;
        if (!ps1_render_project_world(units[i].foot[0], units[i].foot[1], units[i].foot[2],
                                      &cx, &cy, &center_depth)) continue;
        if (cx < -24 || cx > 344 || cy < -24 || cy > 264) continue;
        int otz = (int)(center_depth >> 3) + 2;
        if (otz < 8) otz = 8;
        if (otz >= PS1_RENDER_OT_LEN - 2) otz = PS1_RENDER_OT_LEN - 2;
        if (state->combat_view_active) {
            /* Flat horizontal screen-space feathered ABR=2 contact ellipse under
             * close-combat boots (eliminates steep-perspective downward triangles). */
            if ((const char*)(*next + sizeof(POLY_G4) + sizeof(DR_TPAGE)) <= end) {
                POLY_G4* sh = (POLY_G4*)*next;
                setPolyG4(sh);
                setXY4(sh, cx - 22, cy - 3, cx + 22, cy - 3, cx - 26, cy + 5, cx + 26, cy + 5);
                setRGB0(sh, 36, 32, 24);
                setRGB1(sh, 36, 32, 24);
                setRGB2(sh, 54, 48, 36);
                setRGB3(sh, 54, 48, 36);
                setSemiTrans(sh, 1);
                addPrim(ot + otz, sh);
                *next = (char*)(sh + 1);
                emit_abr_tpage(ot, next, end, otz, 2, 1);
            }
            continue;
        }
        unsigned vis = 0U;
        for (unsigned c = 0; c < 4U; ++c) {
            if (ps1_render_project_world(units[i].foot[0] + sx_off[c], units[i].foot[1],
                                         units[i].foot[2] + sz_off[c], &px[c], &py[c], &depth)) {
                vis |= 1U << c;
            }
        }
        if (vis != 0xFU) continue;
        /* Subtractive ABR=2 shadow diamond (Back - Fore): subtracting slightly more
         * warm red/green than blue leaves a natural cool shadow on textured ground. */
        if ((const char*)(*next + sizeof(POLY_G4) + sizeof(DR_TPAGE)) <= end) {
            POLY_G4* sh = (POLY_G4*)*next;
            setPolyG4(sh);
            setXY4(sh, px[0], py[0], px[1], py[1], px[2], py[2], px[3], py[3]);
            setRGB0(sh, 38, 34, 26);
            setRGB1(sh, 46, 40, 30);
            setRGB2(sh, 46, 40, 30);
            setRGB3(sh, 34, 30, 22);
            setSemiTrans(sh, 1);
            addPrim(ot + otz, sh);
            *next = (char*)(sh + 1);
            emit_abr_tpage(ot, next, end, otz, 2, 1);
        }
    }
    if (state->combat_view_active) return;
    /* 2. Crisp persistent on-board micro HP bars above living visible units. */
    if (state->mode == GRANDLEON_UI_BROWSE || state->mode == GRANDLEON_UI_MOVE ||
        state->mode == GRANDLEON_UI_ACTION || state->mode == GRANDLEON_UI_ATTACK ||
        state->mode == GRANDLEON_UI_ABILITY || state->mode == GRANDLEON_UI_OPPONENT ||
        state->mode == GRANDLEON_UI_DEPLOYMENT) {
        for (unsigned i = 0; i < count; ++i) {
            if ((end - *next) < 2200) break;
            if (units[i].maximum <= 0) continue;
            int16_t hx, hy;
            int32_t hdepth;
            if (!ps1_render_project_world(units[i].head[0], units[i].head[1], units[i].head[2],
                                          &hx, &hy, &hdepth)) continue;
            if (hx < 12 || hx > 308 || hy < 14 || hy > 224) continue;
            const int bar_x = hx - 8;
            const int bar_y = hy - 5;
            int fill = (16 * units[i].health + units[i].maximum - 1) / units[i].maximum;
            if (fill < 1 && units[i].health > 0) fill = 1;
            if (fill > 16) fill = 16;
            uint8_t r = 112, g = 236, b = 128;
            if (units[i].team == 2U) {
                r = 242; g = 96; b = 82;
            } else if (units[i].team == 1U) {
                r = 78; g = 220; b = 250;
            } else if (units[i].health * 3 <= units[i].maximum) {
                r = 255; g = 186; b = 64;
            }
            if (!units[i].acted && units[i].team < 2)
                draw_box_depth(ot, next, end, bar_x - 4, bar_y, 2, 2, 252, 208, 104, 4);
            if (units[i].acted) {
                r = (uint8_t)(r * 3u / 5u);
                g = (uint8_t)(g * 3u / 5u);
                b = (uint8_t)(b * 3u / 5u);
            }
            /* OT bucket 4 executes LIFO: submit fill first, then track, then frame. */
            if (fill > 0) draw_box_depth(ot, next, end, bar_x, bar_y, fill, 2, r, g, b, 4);
            draw_box_depth(ot, next, end, bar_x, bar_y, 16, 2, 34, 46, 58, 4);
            draw_box_depth(ot, next, end, bar_x - 1, bar_y - 1, 18, 4, 12, 18, 28, 4);
        }
    }
}

static void draw_board_atmosphere(uint32_t* ot, char** next, const char* end,
                                  const grandleon_ui_state* state) {
    if (state->combat_view_active || state->mode == GRANDLEON_UI_STAGE_OVERVIEW ||
        state->mode >= GRANDLEON_UI_TITLE) return;
    if ((end - *next) < 2800) return;
    /* Infer biome particle palette from scene fog RGB (zero extra scene bytes). */
    const uint8_t fr = g_ps1_scene.fog_r;
    const uint8_t fg = g_ps1_scene.fog_g;
    const uint8_t fb = g_ps1_scene.fog_b;
    const int is_watch = (fr > fb + 22);
    const int is_forest = (!is_watch && fg >= fr && fg >= fb);
    const int is_keep = (!is_watch && !is_forest && fb > fr + 8);
    const unsigned tick = state->reduced_motion ? 24u : (unsigned)state->motion_tick;
    for (unsigned i = 0; state->board_width && i < g_grandleon_beacon_count; ++i) {
        const unsigned tile = g_grandleon_beacon_tiles[i];
        const int tx = (int)(tile % state->board_width);
        const int ty = (int)(tile / state->board_width);
        int16_t sx, sy;
        int32_t depth;
        const int32_t x = (tx * 2 + 1 - state->board_width) * 65536;
        const int32_t z = (state->board_height - ty * 2 - 1) * 65536;
        const int32_t y = g_grandleon_terrain_surface_y_q16[tile] + 32768;
        if (!ps1_render_project_world(x, y, z, &sx, &sy, &depth) ||
            sx < -10 || sx > 329 || sy < 0 || sy > 239) continue;
        const unsigned pulse = (tick + i * 7u) & 7u;
        int beacon_otz = (int)(depth >> 3);
        if (beacon_otz < 8) beacon_otz = 8;
        if (beacon_otz >= PS1_RENDER_OT_LEN - 3) beacon_otz = PS1_RENDER_OT_LEN - 3;
        draw_additive_flare(ot, next, end, sx, sy, 5 + pulse / 2u, 4, 96 + pulse * 7u, 49, 14, beacon_otz);
        if (!state->reduced_motion) {
            draw_box_depth(ot, next, end, sx - 2, sy - 4 - pulse, 2, 2, 232, 140, 56, beacon_otz);
            draw_box_depth(ot, next, end, sx + 3, sy - 9 - pulse, 1, 2, 246, 178, 72, beacon_otz);
        }
    }
    int emitted = 0;
    for (unsigned i = 0; i < 10U; ++i) {
        if ((const char*)(*next + sizeof(POLY_G4) + sizeof(DR_TPAGE)) > end) break;
        const uint32_t seed = (i * 2654435761u) ^ 0x5A17C3D1u;
        const int base_x = (int)(seed % 320u);
        const int base_y = 22 + (int)((seed >> 9) % 188u);
        int x, y;
        if (is_watch) {
            /* Slowly rising warm embers */
            x = (base_x + (int)((tick / 2u + ((seed >> 4) & 31u)) & 15u) - 8) % 320;
            y = 216 - ((base_y + (int)(tick + (seed >> 16))) % 196);
        } else if (is_forest) {
            /* Gently bobbing subtle sunlit fireflies */
            const int phase = (int)((tick + (seed & 63u)) & 63u);
            const int wave = phase < 32 ? (phase - 16) : (48 - phase);
            x = (base_x + wave / 2 + 320) % 320;
            y = base_y + (wave * 3) / 8;
        } else {
            /* Drifting sunlit orchard petals / highland dust motes */
            const int phase = (int)((tick + (seed & 31u)) & 31u);
            const int sway = phase < 16 ? (phase - 8) : (24 - phase);
            x = (base_x + (int)(tick / 2u) + sway) % 320;
            y = 18 + ((base_y + (int)(tick / 3u)) % 198);
        }
        uint8_t r = 74, g = 66, b = 44;
        int w = 1, h = 1;
        if (is_watch) {
            r = 112; g = (uint8_t)(58 + (i & 1u) * 24u); b = 18;
            w = 1; h = 2;
        } else if (is_forest) {
            const int pulse = (int)((tick * 2u + (seed & 63u)) & 63u);
            const int glow = pulse < 32 ? pulse : (64 - pulse);
            if (glow < 10) continue;
            r = (uint8_t)(42 + glow);
            g = (uint8_t)(54 + glow);
            b = (uint8_t)(24 + glow / 2);
            w = 1; h = 1;
        } else if (is_keep) {
            r = 52; g = 60; b = 74;
            w = 1; h = 1;
        } else {
            /* Delicate 1px warm sunlit dust mote */
            r = (i & 1u) ? 76 : 64;
            g = (i & 1u) ? 66 : 56;
            b = (i & 1u) ? 42 : 36;
            w = 1; h = 1;
        }
        /* Delicate 1-pixel additive glint (never oversized blocky squares). */
        POLY_G4* mote = (POLY_G4*)*next;
        setPolyG4(mote);
        setXY4(mote, x, y, x + w, y, x, y + h, x + w, y + h);
        setRGB0(mote, r, g, b);
        setRGB1(mote, r, g, b);
        setRGB2(mote, r, g, b);
        setRGB3(mote, r, g, b);
        setSemiTrans(mote, 1);
        addPrim(ot + 5, mote);
        *next = (char*)(mote + 1);
        emitted = 1;
    }
    if (emitted) emit_abr_tpage(ot, next, end, 5, 1, 1);
}

void ps1_ui_render(uint32_t* ordering_table, char** next_packet, const char* packet_end) {
    grandleon_ui_state state;
    int x, discovery = 0;
    grandleon_world_packet_cache_capture(ordering_table, next_packet);
    grandleon_game_ui_state(&state);
    if (state.toast) {
        const int toast_y = (state.inspector || state.turn_banner) ? 52 : 8;
        draw_panel(ordering_table, next_packet, packet_end, 99, toast_y, 122, 20);
        draw_text(ordering_table, next_packet, packet_end, 107, toast_y + 4, state.toast, 242, 216, 132);
    }
    if (state.yaw_step && (state.mode == GRANDLEON_UI_BROWSE || state.mode == GRANDLEON_UI_MOVE)) {
        const int cy = state.initiative ? 196 : 216;
        const char* dirs[] = {"N", "CAM E", "CAM S", "CAM W"};
        draw_badge(ordering_table, next_packet, packet_end, 140, cy, dirs[state.yaw_step & 3]);
    }
    draw_board_unit_overlays(ordering_table, next_packet, packet_end, &state);
    const int slide = panel_slide(&state);
    const int panel_bottom = state.initiative ? 211 : 232;
    draw_board_range(ordering_table, next_packet, packet_end, &state, MOVEMENT_RANGE);
    draw_board_range(ordering_table, next_packet, packet_end, &state, THREAT_RANGE);
    if (state.area_tile_count) {
        draw_board_range(ordering_table, next_packet, packet_end, &state, ABILITY_AREA);
        for (unsigned i = 0; i < state.area_target_count && packet_end - *next_packet >= 2048; ++i) {
            int32_t point[3], depth;
            int16_t sx, sy;
            grandleon_health_preview hp;
            if (grandleon_game_area_target(i, point, &hp) &&
                ps1_render_project_world(point[0], point[1], point[2], &sx, &sy, &depth))
                draw_projected_health(ordering_table, next_packet, packet_end,
                                      sx, sy, hp.health, hp.maximum, hp.after);
        }
    }
    if (state.route_count) draw_route(ordering_table, next_packet, packet_end, &state);
    if (state.legal_tile_count && state.camera_settled)
        draw_legal_tiles(ordering_table, next_packet, packet_end, &state);
    draw_ground_equipment(ordering_table, next_packet, packet_end, &state);
    if (!state.combat_view_active && (state.mode == GRANDLEON_UI_BROWSE ||
        state.mode == GRANDLEON_UI_MOVE))
        discovery = draw_discovery_notice(ordering_table, next_packet, packet_end, 6);
    if (state.mode == GRANDLEON_UI_MOVE || state.mode == GRANDLEON_UI_ACTION ||
        state.mode == GRANDLEON_UI_ATTACK || state.mode == GRANDLEON_UI_ABILITY) {
        draw_unit_brackets(ordering_table, next_packet, packet_end, 0, state.local_player, 0);
        if (state.forecast_valid && state.camera_settled &&
            (state.mode == GRANDLEON_UI_ATTACK || state.mode == GRANDLEON_UI_ABILITY)) {
            draw_unit_brackets(ordering_table, next_packet, packet_end, 1, state.local_player, 1);
            draw_health_preview(ordering_table, next_packet, packet_end, 1,
                state.target_health, state.target_maximum, state.target_health_after);
            if (state.counter) draw_health_preview(ordering_table, next_packet, packet_end, 0,
                state.actor_health, state.actor_maximum, state.actor_health_after);
        }
    }
    if (state.camera_settled && (state.mode == GRANDLEON_UI_ATTACK || state.mode == GRANDLEON_UI_ABILITY))
        draw_actor_marker(ordering_table, next_packet, packet_end, state.local_player);

    int has_dialogue_plate = 0;
#if GRANDLEON_HAS_DIALOGUE_PLATES
    if (state.dialogue_backdrop < sizeof(g_grandleon_dialogue_plate_indices)) {
        const unsigned texture = g_grandleon_dialogue_plate_indices[state.dialogue_backdrop];
        if (texture && *next_packet + sizeof(POLY_FT4) <= packet_end) {
            const int u = ps1_texture_u_offset(texture);
            const int v = ps1_texture_v_offset(texture);
            const int pw = ps1_texture_width(texture) > 1 ? ps1_texture_width(texture) - 1 : 95;
            const int ph = ps1_texture_height(texture) > 1 ? ps1_texture_height(texture) - 1 : 71;
            POLY_FT4* plate = (POLY_FT4*)*next_packet;
            setPolyFT4(plate);
            setXY4(plate, 0, 0, 320, 0, 0, 240, 320, 240);
            setUV4(plate, u, v, u + pw, v, u, v + ph, u + pw, v + ph);
            setRGB0(plate, 128, 128, 128);
            setShadeTex(plate, 1);
            plate->tpage = ps1_texture_tpage(texture);
            plate->clut = ps1_texture_clut(texture);
            addPrim(ordering_table + 5, plate);
            *next_packet = (char*)(plate + 1);
            has_dialogue_plate = 1;
        }
    }
#endif
    int has_combat_plate = 0;
    const int title_family = state.mode == GRANDLEON_UI_TITLE ||
        state.mode == GRANDLEON_UI_PLAYERS || state.mode == GRANDLEON_UI_TITLE_HELP ||
        state.mode == GRANDLEON_UI_TITLE_SETTINGS || state.mode == GRANDLEON_UI_NAME;
    if ((state.combat_view_active || title_family || state.mode == GRANDLEON_UI_SHOP) && g_grandleon_combat_plate_indices[0]) {
        const int pan = state.combat_view_active ? (int)state.combat_pan_x : 0;
        const int origin = state.combat_view_active ? -8 : 0;
        const int stride = state.combat_view_active ? 84 : 80;
        unsigned int strip;
        for (strip = 0; strip < 4; ++strip) {
            const unsigned int texture = g_grandleon_combat_plate_indices[strip];
            const int x0 = origin + (int)strip * stride + pan;
            const int x1 = origin + (int)(strip + 1) * stride + pan;
            POLY_FT4* plate;
            int u = ps1_texture_u_offset(texture);
            int v = ps1_texture_v_offset(texture);
            if ((const char*)(*next_packet + sizeof(POLY_FT4)) > packet_end) break;
            plate = (POLY_FT4*)*next_packet;
            setPolyFT4(plate);
            setXY4(plate, x0, 0, x1, 0, x0, 240, x1, 240);
            setUV4(plate, u, v, u + 79, v, u, v + 239, u + 79, v + 239);
            setRGB0(plate, 128, 128, 128);
            setShadeTex(plate, 1);
            plate->tpage = ps1_texture_tpage(texture);
            plate->clut = ps1_texture_clut(texture);
            addPrim(ordering_table + PS1_RENDER_OT_LEN - 1, plate);
            *next_packet = (char*)(plate + 1);
        }
        has_combat_plate = 1;
        if (state.combat_view_active) {
            /* Crisp gold-trimmed cinematic letterbox bars during close combat */
            draw_box_depth(ordering_table, next_packet, packet_end, 0, 6, 320, 1, 186, 152, 84, 4);
            draw_box_depth(ordering_table, next_packet, packet_end, 0, 0, 320, 6, 4, 8, 16, 4);
            draw_box_depth(ordering_table, next_packet, packet_end, 0, 233, 320, 1, 186, 152, 84, 4);
            draw_box_depth(ordering_table, next_packet, packet_end, 0, 234, 320, 6, 4, 8, 16, 4);
        }
    }
    /* Hardware-dithered Gouraud sky/horizon gradient + subtle distant mountain
     * ridge silhouettes behind the 3D board, blending seamlessly into fog_r/g/b. */
    if (!has_combat_plate && !has_dialogue_plate && state.mode != GRANDLEON_UI_TITLE) {
        const uint8_t fr = g_ps1_scene.fog_r;
        const uint8_t fg = g_ps1_scene.fog_g;
        const uint8_t fb = g_ps1_scene.fog_b;
        const uint8_t zr = (uint8_t)(fr * 2u / 5u);
        const uint8_t zg = (uint8_t)(fg * 3u / 5u);
        const uint8_t zb = (uint8_t)(fb < 200u ? (fb * 4u / 5u + 24u) : fb);
        const uint8_t mr = (uint8_t)((fr * 4u + 36u) / 5u);
        const uint8_t mg = (uint8_t)((fg * 4u + 30u) / 5u);
        const uint8_t mb = (uint8_t)((fb * 4u + 24u) / 5u);
        /* OT is LIFO: submit nearer midground peaks FIRST (faster wrapped parallax),
         * then lighter distant peaks SECOND (slower wrapped parallax), then sky quads LAST. */
        const uint8_t pr = (uint8_t)((zr + fr * 2u) / 3u);
        const uint8_t pg = (uint8_t)((zg + fg * 2u) / 3u);
        const uint8_t pb = (uint8_t)((zb + fb * 2u) / 3u);
        int near_shift = (state.sky_parallax_x / 2) % 384;
        if (near_shift < 0) near_shift += 384;
        for (unsigned p = 0; p < 5U; ++p) {
            if ((const char*)(*next_packet + sizeof(POLY_G3)) > packet_end) break;
            POLY_G3* ridge = (POLY_G3*)*next_packet;
            int x = ((int)p * 77 + near_shift) % 384 - 64;
            setPolyG3(ridge);
            setXY3(ridge, x + 48, 56 + 3 * (p & 1), x, 105, x + 104, 105);
            setRGB0(ridge, pr * 3 / 4, pg * 4 / 5, pb * 4 / 5);
            setRGB1(ridge, fr, fg, fb);
            setRGB2(ridge, fr, fg, fb);
            addPrim(ordering_table + PS1_RENDER_OT_LEN - 1, ridge);
            *next_packet = (char*)(ridge + 1);
        }
        static const int16_t peaks[7][3] = {
            {0, 46, 102}, {48, 34, 150}, {112, 42, 204}, {168, 30, 264},
            {224, 44, 310}, {270, 36, 352}, {80, 50, 228}
        };
        int far_shift = (state.sky_parallax_x / 4) % 384;
        if (far_shift < 0) far_shift += 384;
        for (unsigned p = 0; p < 7U; ++p) {
            if ((const char*)(*next_packet + sizeof(POLY_G3)) > packet_end) break;
            POLY_G3* ridge = (POLY_G3*)*next_packet;
            const int span = peaks[p][2] - peaks[p][0];
            const int x0 = ((int)peaks[p][0] + far_shift) % 384 - 64;
            const int apex_y = peaks[p][1];
            const int x1 = x0 + span;
            const int mid_x = (x0 + x1) / 2;
            setPolyG3(ridge);
            setXY3(ridge, mid_x, apex_y, x0, 92, x1, 92);
            setRGB0(ridge, pr, pg, pb);
            setRGB1(ridge, fr, fg, fb);
            setRGB2(ridge, fr, fg, fb);
            addPrim(ordering_table + PS1_RENDER_OT_LEN - 1, ridge);
            *next_packet = (char*)(ridge + 1);
        }
        draw_gradient_quad(ordering_table, next_packet, packet_end,
                           0, 52, 320, 116, mr, mg, mb, fr, fg, fb,
                           PS1_RENDER_OT_LEN - 1, 0, 0);
        draw_gradient_quad(ordering_table, next_packet, packet_end,
                           0, 0, 320, 52, zr, zg, zb, mr, mg, mb,
                           PS1_RENDER_OT_LEN - 1, 0, 0);
        draw_board_atmosphere(ordering_table, next_packet, packet_end, &state);
    }

    if (state.initiative) {
        const int width = (int)strlen(state.initiative) * 7 + 16;
        const int left = (320 - width) / 2;
        draw_panel(ordering_table, next_packet, packet_end, left, 215, width, 19);
        draw_console_glyphs(ordering_table, next_packet, packet_end, left + 8, 218,
                            state.initiative, 247, 239, 209);
    }

    if (state.show_fps) {
        draw_box_depth(ordering_table, next_packet, packet_end,
                       267, 3, 50, 14, 10, 17, 28, 3);
        draw_text(ordering_table, next_packet, packet_end, 271, 5,
                  "FPS", 168, 181, 196);
        draw_number(ordering_table, next_packet, packet_end, 295, 5,
                    state.measured_fps, 247, 239, 209);
    }

    if (state.mode == GRANDLEON_UI_STAGE_OVERVIEW) {
        draw_overview_map(ordering_table, next_packet, packet_end, &state);
        draw_overview_guides(ordering_table, next_packet, packet_end, &state);
        draw_panel(ordering_table, next_packet, packet_end, 210, 210, 104, 25);
        draw_button(ordering_table, next_packet, packet_end, 218, 215, 'X', GRANDLEON_TEXT_BEGIN);
        activate_ui_tpage(ordering_table, next_packet, packet_end);
        return;
    }
    if (state.mode == GRANDLEON_UI_STATISTICS) {
        draw_box_depth(ordering_table, next_packet, packet_end, 0, 0, 320, 240, 7, 13, 24, 4);
        draw_panel(ordering_table, next_packet, packet_end, 24, 24, 272, 192);
        draw_text(ordering_table, next_packet, packet_end, 42, 42,
                  state.headline, 255, 205, 68);
        for (unsigned row = 0; row < 5; ++row) {
            const int y = 70 + row * 21;
            char value[12];
            char* digit = value + sizeof(value) - 1;
            *digit = 0;
            if (row == 1 && !state.statistics_has_enemies) {
                *--digit = '-';
            } else {
                if (row == 1) *--digit = '%';
                uint32_t number = state.statistic_values[row];
                do {
                    *--digit = (char)('0' + number % 10U);
                    number /= 10U;
                } while (number);
            }
            draw_text(ordering_table, next_packet, packet_end, 42, y,
                      state.statistic_labels[row], 181, 193, 205);
            draw_text(ordering_table, next_packet, packet_end, 228, y,
                      digit, 247, 239, 209);
        }
        draw_button(ordering_table, next_packet, packet_end, 43, 189, 'X', GRANDLEON_TEXT_CONTINUE);
        activate_ui_tpage(ordering_table, next_packet, packet_end);
        return;
    }
    if (state.mode == GRANDLEON_UI_SHARED_SUPPLIES) {
        draw_box_depth(ordering_table, next_packet, packet_end, 0, 0, 320, 240, 7, 13, 24, 4);
        draw_panel(ordering_table, next_packet, packet_end, 20, 23, 280, 196);
        draw_text(ordering_table, next_packet, packet_end, 34, 37, state.headline, 255, 205, 68);
        draw_wrapped_text_box(ordering_table, next_packet, packet_end, 34, 55, state.speaker,
            247, 239, 209, 31, 1);
        draw_text(ordering_table, next_packet, packet_end, 184, 66,
            grandleon_game_text(GRANDLEON_TEXT_STOCK), 94, 206, 227);
        draw_text(ordering_table, next_packet, packet_end, 244, 66,
            grandleon_game_text(GRANDLEON_TEXT_PACK), 94, 206, 227);
        const unsigned first = state.menu_index >= 5U ? state.menu_index - 4U : 0U;
        for (unsigned row = first; row < state.menu_count && row < first + 5U; ++row) {
            const int y = 86 + (int)(row - first) * 19;
            if (row == state.menu_index)
                draw_focus(ordering_table, next_packet, packet_end, 31, y - 4, 256, 17);
            draw_text(ordering_table, next_packet, packet_end, 38, y,
                grandleon_game_supply_text((uint16_t)row, 0), 247, 239, 209);
            draw_text(ordering_table, next_packet, packet_end, 200, y,
                grandleon_game_supply_text((uint16_t)row, 1), 247, 239, 209);
            draw_text(ordering_table, next_packet, packet_end, 255, y,
                grandleon_game_supply_text((uint16_t)row, 2), 247, 239, 209);
        }
        draw_button(ordering_table, next_packet, packet_end, 33, 191, 'X', GRANDLEON_TEXT_GIVE);
        draw_button(ordering_table, next_packet, packet_end, 108, 191, 'O', GRANDLEON_TEXT_TAKE);
        draw_button(ordering_table, next_packet, packet_end, 211, 191, 'S', GRANDLEON_TEXT_CONTINUE);
        activate_ui_tpage(ordering_table, next_packet, packet_end);
        return;
    }
    if (state.mode == GRANDLEON_UI_BATTLE_REWARDS) {
        draw_box_depth(ordering_table, next_packet, packet_end, 0, 0, 320, 240, 7, 13, 24, 4);
        draw_panel(ordering_table, next_packet, packet_end, 20, 23, 280, 196);
        draw_text(ordering_table, next_packet, packet_end, 34, 40, state.headline, 255, 205, 68);
        for (unsigned row = 0; row < state.menu_count; ++row) {
            draw_wrapped_text_box(ordering_table, next_packet, packet_end, 35, 67 + (int)row * 22,
                grandleon_game_reward_line((uint8_t)row), 247, 239, 209, 36, 1);
        }
        draw_button(ordering_table, next_packet, packet_end, 35, 191, 'X', GRANDLEON_TEXT_CONTINUE);
        activate_ui_tpage(ordering_table, next_packet, packet_end);
        return;
    }
    if (state.mode == GRANDLEON_UI_COMPANY_DEPLOYMENT) {
        draw_box_depth(ordering_table, next_packet, packet_end, 0, 0, 320, 240, 7, 13, 24, 4);
        draw_panel(ordering_table, next_packet, packet_end, 20, 23, 280, 196);
        draw_text(ordering_table, next_packet, packet_end, 34, 40,
                  state.headline, 255, 205, 68);
        draw_number(ordering_table, next_packet, packet_end, 235, 40,
                    state.deployment_fielded, 247, 239, 209);
        draw_text(ordering_table, next_packet, packet_end, 253, 40, "/", 181, 193, 205);
        draw_number(ordering_table, next_packet, packet_end, 265, 40,
                    state.deployment_limit, 247, 239, 209);
        const unsigned first = state.deployment_row >= 5U ? state.deployment_row - 4U : 0U;
        for (unsigned row = first; row < state.deployment_count && row < first + 5U; ++row) {
            const int y = 64 + (int)(row - first) * 23;
            if (row == state.deployment_row)
                draw_focus(ordering_table, next_packet, packet_end, 31, y - 4, 255, 19);
            draw_wrapped_text_box(ordering_table, next_packet, packet_end, 42, y,
                grandleon_game_deployment_member((uint16_t)row), 247, 239, 209, 34, 1);
        }
        draw_button(ordering_table, next_packet, packet_end, 35, 191, 'X', GRANDLEON_TEXT_SELECT);
        draw_button(ordering_table, next_packet, packet_end, 122, 191, 'O', GRANDLEON_TEXT_BACK);
        if (state.deployment_can_begin)
            draw_button(ordering_table, next_packet, packet_end, 209, 191, 'S', GRANDLEON_TEXT_BEGIN);
        activate_ui_tpage(ordering_table, next_packet, packet_end);
        return;
    }
    if (state.mode >= GRANDLEON_UI_TITLE && state.mode <= GRANDLEON_UI_NAME) {
        const int stars = !has_dialogue_plate && state.dialogue_backdrop == GRANDLEON_STAR_FIELD_ID;
        if (!has_dialogue_plate && (!title_family || !g_grandleon_combat_plate_indices[0])) {
            static const uint8_t colours[8][3] = {
                {7, 13, 24}, {39, 21, 17}, {12, 26, 48}, {13, 45, 30},
                {43, 22, 38}, {10, 42, 52}, {20, 17, 46}, {29, 19, 43}
            };
            const uint8_t* tint = colours[state.dialogue_backdrop < 8 ? state.dialogue_backdrop : 0];
            if (stars) {
                for (unsigned index = 0; index < GRANDLEON_STORY_STAR_COUNT; ++index) {
                    const grandleon_story_star star = grandleon_story_star_at(index);
                    draw_box_depth(ordering_table, next_packet, packet_end,
                        star.x, star.y, star.size, star.size, star.red, star.green, star.blue, 4);
                }
            }
            /* Insertion order is reversed within the depth-four bucket. */
            draw_box_depth(ordering_table, next_packet, packet_end,
                           0, 0, 320, 240, tint[0], tint[1], tint[2], 4);
        }
        if (state.mode == GRANDLEON_UI_TITLE) {
            const uint8_t* p_top = g_grandleon_title_palette[0];
            const uint8_t* p_bot = g_grandleon_title_palette[1];
            const uint8_t* p_brd = g_grandleon_title_palette[2];
            const uint8_t* p_acc = g_grandleon_title_palette[3];
            const uint8_t* p_ivo = g_grandleon_title_palette[4];
            const uint8_t* p_sub = g_grandleon_title_palette[5];
            /* Subtle dark atmospheric framing bands + drifting additive embers over title vista */
            {
                unsigned int i;
                for (i = 0; i < 14u; ++i) {
                    const uint32_t t = state.reduced_motion ? 24u : ((uint32_t)state.motion_tick >> 1);
                    const int ex = (int)((i * 29u + (t / (2u + (i & 1u)))) % 320u);
                    const int ey = (int)((240u - ((t / 2u + i * 23u) % 240u)) % 240u);
                    const int sz = (i & 3u) == 0u ? 3 : 2;
                    POLY_F4* mote;
                    if ((const char*)(*next_packet + sizeof(POLY_F4) + sizeof(DR_TPAGE)) > packet_end) break;
                    mote = (POLY_F4*)*next_packet;
                    setPolyF4(mote);
                    setSemiTrans(mote, 1);
                    setXY4(mote, ex, ey, ex + sz, ey, ex, ey + sz, ex + sz, ey + sz);
                    setRGB0(mote, p_acc[0] >> 1, p_acc[1] >> 1, p_acc[2] >> 1);
                    addPrim(ordering_table + 4, mote);
                    *next_packet = (char*)(mote + 1);
                }
                {
                    DR_TPAGE* tp = (DR_TPAGE*)*next_packet;
                    if ((const char*)(tp + 1) <= packet_end) {
                        setDrawTPage(tp, 0, 1, getTPage(0, 1, 0, 0));
                        addPrim(ordering_table + 4, tp);
                        *next_packet = (char*)(tp + 1);
                    }
                }
                /* Subtractive top & bottom vignette bands so floating title and footer pop */
                {
                    const int bands[2][2] = {{0, 88}, {204, 36}};
                    int bi;
                    for (bi = 0; bi < 2; ++bi) {
                        POLY_F4* vq;
                        if ((const char*)(*next_packet + sizeof(POLY_F4)) > packet_end) break;
                        vq = (POLY_F4*)*next_packet;
                        setPolyF4(vq);
                        setSemiTrans(vq, 1);
                        setXY4(vq, 0, bands[bi][0], 320, bands[bi][0],
                               0, bands[bi][0] + bands[bi][1], 320, bands[bi][0] + bands[bi][1]);
                        setRGB0(vq, 64, 68, 76);
                        addPrim(ordering_table + 4, vq);
                        *next_packet = (char*)(vq + 1);
                    }
                    if ((const char*)(*next_packet + sizeof(DR_TPAGE)) <= packet_end) {
                        DR_TPAGE* vtp = (DR_TPAGE*)*next_packet;
                        setDrawTPage(vtp, 0, 1, getTPage(0, 2, 0, 0));
                        addPrim(ordering_table + 4, vtp);
                        *next_packet = (char*)(vtp + 1);
                    }
                }
            }
            /* Floating build-time beveled 256x64 title wordmark + heraldic emblem */
            if (g_grandleon_title_logo_indices[0] && g_grandleon_title_logo_indices[1]) {
                int half;
                for (half = 0; half < 2; ++half) {
                    const unsigned int tex = g_grandleon_title_logo_indices[half];
                    const int u = ps1_texture_u_offset(tex);
                    const int v = ps1_texture_v_offset(tex);
                    const int lx = 32 + half * 128;
                    POLY_FT4* q;
                    if ((const char*)(*next_packet + sizeof(POLY_FT4)) > packet_end) break;
                    q = (POLY_FT4*)*next_packet;
                    setPolyFT4(q);
                    setXY4(q, lx, 12, lx + 128, 12, lx, 76, lx + 128, 76);
                    setUV4(q, u, v, u + 127, v, u, v + 63, u + 127, v + 63);
                    setRGB0(q, 128, 128, 128);
                    setShadeTex(q, 1);
                    q->tpage = ps1_texture_tpage(tex);
                    q->clut = ps1_texture_clut(tex);
                    addPrim(ordering_table + 3, q);
                    *next_packet = (char*)(q + 1);
                }
            } else {
                draw_panel(ordering_table, next_packet, packet_end, 20, 14, 280, 56);
                draw_wrapped_text_box(ordering_table, next_packet, packet_end, 34, 26,
                    state.headline ? state.headline : "GRANDLEON", p_acc[0], p_acc[1], p_acc[2], 34, 2);
            }
            /* Centered subtitle beneath the floating title lockup */
            if (state.body && state.body[0]) {
                size_t len = 0;
                while (state.body[len] && len < 42u) ++len;
                const int sx = len * 7u < 304u ? (int)((320u - len * 7u) / 2u) : 8;
                draw_text(ordering_table, next_packet, packet_end, sx, 81, state.body,
                          p_sub[0], p_sub[1], p_sub[2]);
            }
            /* Single sleek centered RPG menu panel styled with authored title palette */
            {
                const int mx = 84, my = 95, mw = 152, mh = state.continue_available ? 100 : 78;
                /* OT bucket 3 is LIFO: add gradient fill FIRST, then drop shadow LAST so shadow draws behind! */
                draw_gradient_quad(ordering_table, next_packet, packet_end,
                    mx + 1, my + 1, mx + mw - 1, my + mh - 1,
                    p_top[0], p_top[1], p_top[2], p_bot[0], p_bot[1], p_bot[2], 3, 0, 0);
                draw_box_depth(ordering_table, next_packet, packet_end, mx + 2, my + 3, mw, mh, 4, 8, 14, 3);
                /* Borders & corner studs in OT bucket 2 (above fill, below text in bucket 1) */
                draw_box(ordering_table, next_packet, packet_end, mx, my, mw, 2, p_brd[0], p_brd[1], p_brd[2]);
                draw_box(ordering_table, next_packet, packet_end, mx, my + mh - 1, mw, 1, p_brd[0], p_brd[1], p_brd[2]);
                draw_box(ordering_table, next_packet, packet_end, mx, my, 1, mh, p_brd[0], p_brd[1], p_brd[2]);
                draw_box(ordering_table, next_packet, packet_end, mx + mw - 1, my, 1, mh, p_brd[0], p_brd[1], p_brd[2]);
                draw_box(ordering_table, next_packet, packet_end, mx, my, 4, 4, p_acc[0], p_acc[1], p_acc[2]);
                draw_box(ordering_table, next_packet, packet_end, mx + mw - 4, my, 4, 4, p_acc[0], p_acc[1], p_acc[2]);
                draw_box(ordering_table, next_packet, packet_end, mx, my + mh - 4, 4, 4, p_acc[0], p_acc[1], p_acc[2]);
                draw_box(ordering_table, next_packet, packet_end, mx + mw - 4, my + mh - 4, 4, 4, p_acc[0], p_acc[1], p_acc[2]);
                draw_focus(ordering_table, next_packet, packet_end, mx + 7,
                    my + 6 + state.campaign_menu_index * 22, mw - 14, 20);
                draw_glyph(ordering_table, next_packet, packet_end, mx + 13,
                    my + 10 + state.campaign_menu_index * 22, '>', p_acc[0], p_acc[1], p_acc[2]);
                unsigned row = 0;
                const unsigned labels[] = {GRANDLEON_TEXT_NEW_GAME, GRANDLEON_TEXT_CONTINUE,
                    GRANDLEON_TEXT_HELP, GRANDLEON_TEXT_SETTINGS};
                for (unsigned entry = 0; entry < 4; ++entry) {
                    if (entry == 1 && !state.continue_available) continue;
                    draw_text(ordering_table, next_packet, packet_end, mx + 26, my + 10 + row++ * 22,
                        grandleon_game_text(labels[entry]), p_ivo[0], p_ivo[1], p_ivo[2]);
                }
            }
            /* Full-width centered credit/URL line above bottom controls so long URLs never clip */
            if (state.speaker && state.speaker[0]) {
                size_t clen = 0;
                while (state.speaker[clen] && clen < 45u) ++clen;
                const int cx = clen * 7u < 316u ? (int)((320u - clen * 7u) / 2u) : 2;
                draw_text(ordering_table, next_packet, packet_end, cx, 203, state.speaker,
                          p_sub[0], p_sub[1], p_sub[2]);
            }
            /* Clean frameless bottom ribbon: [X] SELECT and MC status */
            draw_button(ordering_table, next_packet, packet_end, 12, 221, 'X', GRANDLEON_TEXT_SELECT);
            draw_text(ordering_table, next_packet, packet_end, 248, 221,
                state.card_present ? "MC: OK" : "MC: NONE", p_acc[0], p_acc[1], p_acc[2]);
            activate_ui_tpage(ordering_table, next_packet, packet_end);
            return;
        }
        /* Dim backdrop when showing title sub-menus (PLAYERS / HELP / SETTINGS / NAME) */
        if (title_family && has_combat_plate) {
            if ((const char*)(*next_packet + sizeof(POLY_F4) + sizeof(DR_TPAGE)) <= packet_end) {
                POLY_F4* dim = (POLY_F4*)*next_packet;
                setPolyF4(dim);
                setSemiTrans(dim, 1);
                setXY4(dim, 0, 0, 320, 0, 0, 240, 320, 240);
                setRGB0(dim, 92, 96, 108);
                addPrim(ordering_table + 4, dim);
                *next_packet = (char*)(dim + 1);
                DR_TPAGE* dtp = (DR_TPAGE*)*next_packet;
                setDrawTPage(dtp, 0, 1, getTPage(0, 2, 0, 0));
                addPrim(ordering_table + 4, dtp);
                *next_packet = (char*)(dtp + 1);
            }
        }
        if (state.mode == GRANDLEON_UI_STORY || state.mode == GRANDLEON_UI_AFTERMATH ||
            state.mode == GRANDLEON_UI_OBJECTIVE) {
            const char* body = state.body ? state.body : "";
            int panel_top = 24;
            if ((has_dialogue_plate || stars) && !*grandleon_text_page_end(body, 32, 5)) panel_top = 94;
            draw_panel(ordering_table, next_packet, packet_end, 8, panel_top, 304, 232 - panel_top);
            draw_wrapped_text_box(ordering_table, next_packet, packet_end, 20, panel_top + 12,
                state.headline ? state.headline : "", 255, 205, 68, 34, 2);
            draw_portrait(ordering_table, next_packet, packet_end, &state, 17, panel_top + 42);
            if (state.speaker && state.speaker[0])
                draw_text(ordering_table, next_packet, packet_end, 76, panel_top + 38, state.speaker, 94, 206, 227);
            draw_wrapped_text_box(ordering_table, next_packet, packet_end, 76, panel_top + 51,
                body, 247, 239, 209, 32, 10);
            draw_button(ordering_table, next_packet, packet_end, 184, 214, 'X', GRANDLEON_TEXT_CONTINUE);
            if (state.mode != GRANDLEON_UI_OBJECTIVE) {
                draw_badge(ordering_table, next_packet, packet_end, 17, 214, "START");
                draw_text(ordering_table, next_packet, packet_end, 63, 214, "SKIP", 226, 190, 111);
                if (state.story_count > 1) {
                    draw_number(ordering_table, next_packet, packet_end, 113, 214, state.story_line, 247, 239, 209);
                    draw_glyph(ordering_table, next_packet, packet_end, 130, 214, '/', 168, 181, 196);
                    draw_number(ordering_table, next_packet, packet_end, 137, 214, state.story_count, 247, 239, 209);
                }
            }
            activate_ui_tpage(ordering_table, next_packet, packet_end);
            return;
        }
        draw_panel(ordering_table, next_packet, packet_end, 22, 28, 276,
                   state.mode == GRANDLEON_UI_TITLE_SETTINGS ? 196 : 174);
        draw_text(ordering_table, next_packet, packet_end, 42, 47,
                  state.headline ? state.headline : "GRANDLEON",
                  255, 205, 68);
        if (state.body && state.mode != GRANDLEON_UI_NAME &&
            state.mode != GRANDLEON_UI_TITLE_SETTINGS) {
            draw_wrapped_text(ordering_table, next_packet, packet_end, 42, 72,
                              state.body, 168, 181, 196);
        }
        if (state.mode == GRANDLEON_UI_PLAYERS) {
            draw_focus(ordering_table, next_packet, packet_end,
                       72, 111 + state.campaign_menu_index * 25, 176, 19);
            draw_glyph(ordering_table, next_packet, packet_end,
                       78, 116 + state.campaign_menu_index * 25, '>', 226, 190, 111);
            draw_text(ordering_table, next_packet, packet_end, 91, 116,
                      grandleon_game_text(GRANDLEON_TEXT_ONE_PLAYER), 247, 239, 209);
            draw_text(ordering_table, next_packet, packet_end, 91, 141,
                      grandleon_game_text(GRANDLEON_TEXT_TWO_PLAYERS), 247, 239, 209);
            draw_button(ordering_table, next_packet, packet_end, 42, 178, 'X', GRANDLEON_TEXT_SELECT);
            draw_button(ordering_table, next_packet, packet_end, 168, 178, 'O', GRANDLEON_TEXT_BACK);
        } else if (state.mode == GRANDLEON_UI_NAME) {
            int row;
            int column;
            draw_text(ordering_table, next_packet, packet_end, 42, 59,
                      grandleon_game_text(GRANDLEON_TEXT_CHARACTER_NAME), 168, 181, 196);
            draw_box(ordering_table, next_packet, packet_end,
                     42, 71, 228, 18, 30, 53, 66);
            draw_text(ordering_table, next_packet, packet_end, 50, 75,
                      state.name_value ? state.name_value : "", 247, 239, 209);
            if (state.name_invalid) {
                draw_text(ordering_table, next_packet, packet_end, 190, 75,
                          grandleon_game_text(GRANDLEON_TEXT_REQUIRED), 255, 112, 92);
            }
            for (row = 0; row < 5; ++row) {
                const int columns = row < 4 ? 9 : 4;
                for (column = 0; column < columns; ++column) {
                    int key_x;
                    int key_width;
                    const int key_y = 92 + row * 19;
                    const char* label = grandleon_game_name_key(
                        (uint8_t)row, (uint8_t)column
                    );
                    if (row < 4) {
                        key_x = 47 + column * 25;
                        key_width = 21;
                    } else {
                        static const int last_x[4] = {47, 74, 101, 163};
                        static const int last_width[4] = {21, 21, 56, 91};
                        key_x = last_x[column];
                        key_width = last_width[column];
                    }
                    if (state.name_row == row &&
                        state.name_column == column) {
                        draw_box(ordering_table, next_packet, packet_end,
                                 key_x, key_y, key_width, 15, 52, 63, 45);
                    }
                    draw_text(ordering_table, next_packet, packet_end,
                              key_x + 6, key_y + 3, label,
                              247, 239, 209);
                }
            }
            draw_badge(ordering_table, next_packet, packet_end, 42, 180, "X");
            draw_text(ordering_table, next_packet, packet_end, 58, 180,
                      grandleon_game_text(GRANDLEON_TEXT_TYPE_NAME), 168, 181, 196);
            draw_badge(ordering_table, next_packet, packet_end, 150, 180, "O");
            draw_text(ordering_table, next_packet, packet_end, 166, 180,
                      grandleon_game_text(GRANDLEON_TEXT_ERASE), 168, 181, 196);
            draw_badge(ordering_table, next_packet, packet_end, 42, 193, "TRI");
            draw_text(ordering_table, next_packet, packet_end, 72, 193,
                      grandleon_game_text(GRANDLEON_TEXT_KEEP), 168, 181, 196);
            draw_badge(ordering_table, next_packet, packet_end, 162, 193, "START");
            draw_text(ordering_table, next_packet, packet_end, 208, 193,
                      grandleon_game_text(GRANDLEON_TEXT_SAVE), 168, 181, 196);
        } else if (state.mode == GRANDLEON_UI_TITLE_SETTINGS) {
            draw_settings_rows(ordering_table, next_packet, packet_end, &state, 60, 68);
            draw_button(ordering_table, next_packet, packet_end, 60, 208, 'O', GRANDLEON_TEXT_BACK);
        } else {
            draw_button(ordering_table, next_packet, packet_end, 108, 167,
                        state.mode == GRANDLEON_UI_SAVE_ERROR ? 'O' : 'X',
                        state.mode == GRANDLEON_UI_SAVE_ERROR
                            ? GRANDLEON_TEXT_BACK : GRANDLEON_TEXT_CONTINUE);
        }
        activate_ui_tpage(ordering_table, next_packet, packet_end);
        return;
    }

#ifdef GRANDLEON_MIPSYNC_HISTORY_TRIAL
    if (state.mode == GRANDLEON_UI_HISTORY) {
        draw_panel(ordering_table, next_packet, packet_end, 12, 39, 296, 162);
        draw_text(ordering_table, next_packet, packet_end, 25, 49,
                  grandleon_game_text(GRANDLEON_TEXT_HISTORY), 226, 190, 111);
        grandleon_history_row result;
        unsigned row;
        for (row = 0; row < GRANDLEON_HISTORY_PAGE_ROWS &&
             grandleon_game_history(row, &result); ++row) {
            const int y = 73 + row * 34;
            draw_short_name(ordering_table, next_packet, packet_end, 25, y, result.source);
            draw_glyph(ordering_table, next_packet, packet_end, 155, y, '>', 226, 190, 111);
            draw_short_name(ordering_table, next_packet, packet_end, 171, y, result.target);
            const unsigned label = result.kind == GRANDLEON_HISTORY_STRIKE ? GRANDLEON_TEXT_DAMAGE :
                result.kind == GRANDLEON_HISTORY_MISS ? GRANDLEON_TEXT_MISS : GRANDLEON_TEXT_RESTORED;
            draw_text(ordering_table, next_packet, packet_end, 25, y + 12,
                      grandleon_game_text(label), 169, 186, 197);
            if (result.kind != GRANDLEON_HISTORY_MISS)
                draw_number(ordering_table, next_packet, packet_end, 109, y + 12,
                            result.amount, 247, 239, 209);
            if (result.kind == GRANDLEON_HISTORY_STRIKE) {
                draw_text(ordering_table, next_packet, packet_end, 153, y + 12,
                          grandleon_game_text(GRANDLEON_TEXT_HP_LOST), 169, 186, 197);
                draw_number(ordering_table, next_packet, packet_end, 247, y + 12,
                            result.hp_change, 249, 119, 99);
            }
        }
        if (!row) {
            draw_text(ordering_table, next_packet, packet_end, 25, 79,
                      grandleon_game_text(GRANDLEON_TEXT_NO_HISTORY), 205, 211, 214);
        }
        draw_arrow(ordering_table + 2, next_packet, packet_end, 29, 183, 0, -1, 7, 205, 211, 214);
        draw_arrow(ordering_table + 2, next_packet, packet_end, 46, 190, 0, 1, 7, 205, 211, 214);
        draw_button(ordering_table, next_packet, packet_end, 205, 181, 'O', GRANDLEON_TEXT_BACK);
        activate_ui_tpage(ordering_table, next_packet, packet_end);
        return;
    }
#endif

    if (state.mode == GRANDLEON_UI_PAUSE) {
        const unsigned labels[] = {state.collecting_loot ? GRANDLEON_TEXT_CONTINUE : GRANDLEON_TEXT_RESUME,
                                   GRANDLEON_TEXT_HELP, GRANDLEON_TEXT_SETTINGS
#ifdef GRANDLEON_MIPSYNC_HISTORY_TRIAL
                                   , GRANDLEON_TEXT_HISTORY
#endif
        };
        const unsigned rows = sizeof(labels) / sizeof(labels[0]);
        const char* gold = grandleon_game_gold();
        const int wallet_height = gold[0] ? 21 : 0;
        const int footer = 37 + rows * 21;
        const int height = footer + 22 + wallet_height;
        int panel_y;
        panel_position(148, height, panel_bottom, &x, &panel_y);
        draw_panel(ordering_table, next_packet, packet_end, x, panel_y, 148, height);
        draw_text(ordering_table, next_packet, packet_end, x + 12, panel_y + 9,
                  grandleon_game_text(GRANDLEON_TEXT_MENU), 226, 190, 111);
        draw_focus(ordering_table, next_packet, packet_end,
                   x + 8, panel_y + 29 + state.pause_menu_index * 21, 132, 19);
        draw_glyph(ordering_table, next_packet, packet_end, x + 14,
                   panel_y + 33 + state.pause_menu_index * 21, '>', 226, 190, 111);
        for (unsigned row = 0; row < rows; ++row)
            draw_text(ordering_table, next_packet, packet_end, x + 27, panel_y + 33 + row * 21,
                      grandleon_game_text(labels[row]), 247, 239, 209);
        if (wallet_height) draw_text(ordering_table, next_packet, packet_end, x + 12, panel_y + footer,
                                     gold, 226, 190, 111);
        draw_button(ordering_table, next_packet, packet_end, x + 12, panel_y + footer + wallet_height, 'O', GRANDLEON_TEXT_BACK);
        activate_ui_tpage(ordering_table, next_packet, packet_end);
        return;
    }
    if (state.mode == GRANDLEON_UI_BATTLE_HELP) {
        x = state.cursor_on_left ? 86 : 8;
        draw_panel(ordering_table, next_packet, packet_end, x, 24, 226, 188);
        draw_text(ordering_table, next_packet, packet_end, x + 12, 32,
                  grandleon_game_text(GRANDLEON_TEXT_HELP), 226, 190, 111);
        draw_badge(ordering_table, next_packet, packet_end, x + 12, 50, "D-PAD");
        draw_text(ordering_table, next_packet, packet_end, x + 58, 50,
                  grandleon_game_text(GRANDLEON_TEXT_MOVE_CURSOR), 247, 239, 209);
        draw_button(ordering_table, next_packet, packet_end, x + 12, 66, 'X', GRANDLEON_TEXT_SELECT);
        draw_button(ordering_table, next_packet, packet_end, x + 114, 66, 'O', GRANDLEON_TEXT_BACK);
        draw_badge(ordering_table, next_packet, packet_end, x + 12, 84, "SQR");
        draw_text(ordering_table, next_packet, packet_end, x + 44, 84, "NEXT READY", 247, 239, 209);
        draw_badge(ordering_table, next_packet, packet_end, x + 12, 100, "R1");
        draw_text(ordering_table, next_packet, packet_end, x + 38, 100,
                  grandleon_game_text(GRANDLEON_TEXT_PIN_THREAT), 247, 239, 209);
        draw_badge(ordering_table, next_packet, packet_end, x + 12, 116, "L1");
        draw_text(ordering_table, next_packet, packet_end, x + 38, 116,
                  grandleon_game_text(GRANDLEON_TEXT_BOARD_ZOOM), 247, 239, 209);
        draw_badge(ordering_table, next_packet, packet_end, x + 12, 132, "L2/R2");
        draw_text(ordering_table, next_packet, packet_end, x + 58, 132, "CAMERA / TARGET", 247, 239, 209);
        draw_badge(ordering_table, next_packet, packet_end, x + 12, 148, "TRI");
        draw_text(ordering_table, next_packet, packet_end, x + 44, 148,
                  grandleon_game_text(GRANDLEON_TEXT_CLOSE_VIEW), 247, 239, 209);
        draw_button(ordering_table, next_packet, packet_end, x + 12, 166, 'S', GRANDLEON_TEXT_MENU);
        draw_button(ordering_table, next_packet, packet_end, x + 12, 192, 'O', GRANDLEON_TEXT_BACK);
        activate_ui_tpage(ordering_table, next_packet, packet_end);
        return;
    }
    if (state.mode == GRANDLEON_UI_BATTLE_SETTINGS) {
        x = state.cursor_on_left ? 104 : 8;
        draw_panel(ordering_table, next_packet, packet_end, x, 32, 208, 198);
        draw_text(ordering_table, next_packet, packet_end, x + 12, 41,
                  grandleon_game_text(GRANDLEON_TEXT_SETTINGS), 94, 206, 227);
        draw_settings_rows(ordering_table, next_packet, packet_end, &state, x + 12, 58);
        draw_button(ordering_table, next_packet, packet_end, x + 12, 210, 'O', GRANDLEON_TEXT_BACK);
        activate_ui_tpage(ordering_table, next_packet, packet_end);
        return;
    }

    if (state.mode == GRANDLEON_UI_CONVERSATION) {
        draw_panel(ordering_table, next_packet, packet_end, 8, 72, 304, 160);
        draw_text(ordering_table, next_packet, packet_end, 18, 80,
                  state.headline ? state.headline : "", 94, 206, 227);
        for (unsigned row = 0; row < 3; ++row)
            draw_text(ordering_table, next_packet, packet_end, 18, 101 + (int)row * 12,
                      grandleon_game_conversation_line((uint8_t)row), 247, 239, 209);
        for (unsigned row = 0; row < state.menu_count; ++row) {
            const int y = 139 + (int)row * 16;
            if (row == state.menu_index)
                draw_focus(ordering_table, next_packet, packet_end, 12, y - 2, 296, 15);
            draw_text(ordering_table, next_packet, packet_end, 24, y,
                      grandleon_game_conversation_answer((uint8_t)row), 247, 239, 209);
        }
        draw_badge(ordering_table, next_packet, packet_end, 18, 212, "X");
        draw_text(ordering_table, next_packet, packet_end, 34, 212, state.body, 247, 239, 209);
        draw_button(ordering_table, next_packet, packet_end, 196, 212, 'O', GRANDLEON_TEXT_BACK);
        activate_ui_tpage(ordering_table, next_packet, packet_end);
        return;
    }
    if (state.mode == GRANDLEON_UI_BATTLE_MOMENT) {
        draw_panel(ordering_table, next_packet, packet_end, 8, 157, 304, 75);
        draw_portrait(ordering_table, next_packet, packet_end, &state, 15, 164);
        if (state.headline && state.headline[0]) {
            draw_text(ordering_table, next_packet, packet_end, state.portrait_texture ? 72 : 19, 165,
                      state.headline, 94, 206, 227);
        }
        draw_wrapped_text(ordering_table, next_packet, packet_end, state.portrait_texture ? 72 : 19, 180,
                          state.body ? state.body : "", 247, 239, 209);
        draw_badge(ordering_table, next_packet, packet_end, 72, 216, "START");
        draw_text(ordering_table, next_packet, packet_end, 118, 216, "SKIP", 226, 190, 111);
        const int bob = (!state.reduced_motion && state.has_more_text) ? (int)((state.motion_tick >> 3) & 1u) : 0;
        draw_badge(ordering_table, next_packet, packet_end, 266, 216 + bob, state.has_more_text ? "X >" : "X");
        activate_ui_tpage(ordering_table, next_packet, packet_end);
        return;
    }

    if (state.mode == GRANDLEON_UI_DEPLOYMENT) {
        if (state.scouting) {
            int y;
            panel_position(146, 62, panel_bottom, &x, &y);
            draw_panel(ordering_table, next_packet, packet_end, x, y, 146, 62);
            draw_short_name(ordering_table, next_packet, packet_end, x + 8, y + 7, state.headline);
            if (state.actor_maximum > 0) {
                draw_text(ordering_table, next_packet, packet_end, x + 8, y + 23, "HP", 181, 193, 205);
                draw_number(ordering_table, next_packet, packet_end, x + 32, y + 23, state.actor_health, 247, 239, 209);
                draw_text(ordering_table, next_packet, packet_end, x + 51, y + 23, "/", 181, 193, 205);
                draw_number(ordering_table, next_packet, packet_end, x + 63, y + 23, state.actor_maximum, 247, 239, 209);
                draw_text(ordering_table, next_packet, packet_end, x + 108, y + 23, state.body, 94, 206, 227);
            }
            draw_text(ordering_table, next_packet, packet_end, x + 8, y + 42, "R1", 94, 206, 227);
            draw_text(ordering_table, next_packet, packet_end, x + 28, y + 42,
                      grandleon_game_text(GRANDLEON_TEXT_BACK), 247, 239, 209);
            activate_ui_tpage(ordering_table, next_packet, packet_end);
            return;
        }
        draw_panel(ordering_table, next_packet, packet_end, 48, 8, 224, 42);
        draw_short_name(ordering_table, next_packet, packet_end, 60, 14,
                        state.headline ? state.headline : grandleon_game_text(GRANDLEON_TEXT_DEPLOYMENT));
        draw_badge(ordering_table, next_packet, packet_end, 191, 14, "R1");
        draw_text(ordering_table, next_packet, packet_end, 216, 14,
                  grandleon_game_text(GRANDLEON_TEXT_SCOUT), 247, 239, 209);
        draw_button(ordering_table, next_packet, packet_end, 60, 29, 'X',
                    state.deployment_selected ? GRANDLEON_TEXT_DEPLOY : GRANDLEON_TEXT_SELECT);
        draw_button(ordering_table, next_packet, packet_end, 154, 29, 'S', GRANDLEON_TEXT_BEGIN);
        activate_ui_tpage(ordering_table, next_packet, packet_end);
        return;
    }

    if (state.mode == GRANDLEON_UI_OPPONENT) {
        draw_panel(ordering_table, next_packet, packet_end, 224, 213, 90, 21);
        draw_badge(ordering_table, next_packet, packet_end, 232, 218, "R1");
        draw_text(ordering_table, next_packet, packet_end, 258, 218, "FAST", 226, 190, 111);
        if (state.turn_banner) {
            draw_panel(ordering_table, next_packet, packet_end, 0, 8, 320, 24);
            draw_text(ordering_table, next_packet, packet_end, 108, 15,
                      grandleon_game_text(GRANDLEON_TEXT_OPPONENT_TURN), 244, 137, 109);
        }
        activate_ui_tpage(ordering_table, next_packet, packet_end);
        return;
    }
    if (state.mode == GRANDLEON_UI_RETRY) {
        draw_panel(ordering_table, next_packet, packet_end, 55, 77, 210, 85);
        draw_text(ordering_table, next_packet, packet_end, 68, 86,
                  state.headline, 255, 205, 68);
        draw_button(ordering_table, next_packet, packet_end, 68, 107, 'X', GRANDLEON_TEXT_RETRY);
        draw_button(ordering_table, next_packet, packet_end, 68, 133, 'O', GRANDLEON_TEXT_ACCEPT_DEFEAT);
        if (state.local_player == 2) {
            const char votes[] = {state.retry_votes & 1U ? '1' : '-',
                                  state.retry_votes & 2U ? '2' : '-', 0};
            draw_text(ordering_table, next_packet, packet_end, 242, 109, votes, 94, 206, 227);
        }
        activate_ui_tpage(ordering_table, next_packet, packet_end);
        return;
    }
    if (state.mode == GRANDLEON_UI_COMPLETE) {
        draw_panel(ordering_table, next_packet, packet_end, 84, 8, 152, 25);
        draw_text(ordering_table, next_packet, packet_end, 102, 16,
                  state.headline, 255, 205, 68);
        activate_ui_tpage(ordering_table, next_packet, packet_end);
        return;
    }
    if (state.mode == GRANDLEON_UI_SHOP) {
        unsigned row, player;
        unsigned first = state.shop_offers[state.shop_focus] > 1 ? state.shop_offers[state.shop_focus] - 1 : 0;
        if (state.menu_count <= 4) first = 0;
        else if (first + 4 > state.menu_count) first = state.menu_count - 4;
        draw_panel(ordering_table, next_packet, packet_end, 8, 8, 304, 121);
        draw_text(ordering_table, next_packet, packet_end, 20, 16, grandleon_game_text(GRANDLEON_TEXT_SHOP), 247, 239, 209);
        draw_text(ordering_table, next_packet, packet_end, 172, 16, grandleon_game_gold(), 255, 205, 68);
        draw_text(ordering_table, next_packet, packet_end, 214, 40, grandleon_game_text(GRANDLEON_TEXT_PRICE), 169, 186, 197);
        draw_text(ordering_table, next_packet, packet_end, 263, 40, grandleon_game_text(GRANDLEON_TEXT_STOCK), 169, 186, 197);
        for (row = 0; row < 4 && first + row < state.menu_count; ++row) {
            unsigned item = first + row;
            int y = 60 + row * 16;
            if (item == state.shop_offers[state.shop_focus]) draw_focus(ordering_table, next_packet, packet_end, 14, y - 2, 292, 16);
            draw_text(ordering_table, next_packet, packet_end, 42, y, grandleon_game_shop_offer(item, 0), 247, 239, 209);
            draw_text(ordering_table, next_packet, packet_end, 221, y, grandleon_game_shop_offer(item, 1), 255, 205, 68);
            draw_text(ordering_table, next_packet, packet_end, 277, y, grandleon_game_shop_offer(item, 2), 205, 211, 214);
            if (state.shop_offers[0] == item) draw_text(ordering_table, next_packet, packet_end, 17, y, "1", 94, 206, 227);
            if (state.shop_players == 2 && state.shop_offers[1] == item) draw_text(ordering_table, next_packet, packet_end, 27, y, "2", 230, 90, 125);
        }
        for (player = 0; player < state.shop_players; ++player) {
            int px = player ? 164 : 8;
            int width = state.shop_players == 2 ? 148 : 304;
            draw_panel(ordering_table, next_packet, packet_end, px, 135, width, 83);
            draw_text(ordering_table, next_packet, packet_end, px + 8, 142, player ? "P2" : "P1", player ? 230 : 94, player ? 90 : 206, player ? 125 : 227);
            draw_text(ordering_table, next_packet, packet_end, px + 30, 142, grandleon_game_shop_player(player, 0), 247, 239, 209);
            draw_text(ordering_table, next_packet, packet_end, px + 8, 159, grandleon_game_shop_player(player, 1), 205, 211, 214);
            if (state.shop_confirming[player]) {
                draw_focus(ordering_table, next_packet, packet_end, px + (state.shop_buy_selected[player] ? 5 : 76), 193, 65, 17);
                draw_button(ordering_table, next_packet, packet_end, px + 8, 195, 'X', GRANDLEON_TEXT_BUY);
                draw_button(ordering_table, next_packet, packet_end, px + 79, 195, 'O', GRANDLEON_TEXT_BACK);
            } else {
                draw_text(ordering_table, next_packet, packet_end, px + 8, 177, grandleon_game_shop_player(player, 2), 255, 205, 68);
                draw_button(ordering_table, next_packet, packet_end, px + 8, 195, 'X', GRANDLEON_TEXT_BUY);
            }
        }
        draw_panel(ordering_table, next_packet, packet_end, 8, 219, 304, 18);
        draw_text(ordering_table, next_packet, packet_end, 14, 223, grandleon_game_text(GRANDLEON_TEXT_SHOP_NAVIGATION), 205, 211, 214);
        draw_button(ordering_table, next_packet, packet_end, 175, 223, 'S', GRANDLEON_TEXT_READY);
        activate_ui_tpage(ordering_table, next_packet, packet_end);
        return;
    }
#ifdef GRANDLEON_MIPSYNC_MERCHANT
    if (state.mode == GRANDLEON_UI_MERCHANT) {
        int y;
        int16_t shop_x, shop_y;
        panel_position(144, 125, panel_bottom, &x, &y);
        if (merchant_position(&shop_x, &shop_y) && shop_x + 9 > x && shop_x - 9 < x + 144 &&
            shop_y >= y && shop_y - 12 < y + 125) x = x < 160 ? 170 : 6;
        draw_panel(ordering_table, next_packet, packet_end, x, y, 144, 125);
        draw_text(ordering_table, next_packet, packet_end, x + 7, y + 7,
                  state.local_player == 2 ? "P2" : "P1", 94, 206, 227);
        if (state.headline) draw_short_name(ordering_table, next_packet, packet_end, x + 27, y + 7, state.headline);
        if (state.body) draw_short_name(ordering_table, next_packet, packet_end, x + 7, y + 24, state.body);
        for (uint8_t row = 0; row < 3U; ++row)
            draw_text(ordering_table, next_packet, packet_end, x + 7, y + 42 + row * 14,
                      grandleon_game_merchant_line(row), 247, 239, 209);
        if (state.merchant_can_buy)
            draw_button(ordering_table, next_packet, packet_end, x + 7, y + 87, 'X', GRANDLEON_TEXT_BUY);
        draw_button(ordering_table, next_packet, packet_end, x + 7, y + 105, 'O', GRANDLEON_TEXT_BACK);
        activate_ui_tpage(ordering_table, next_packet, packet_end);
        return;
    }
#endif
#ifdef GRANDLEON_MIPSYNC_BATTLE_JOURNAL
    if (state.mode == GRANDLEON_UI_BATTLE_JOURNAL_NOTICE) {
        draw_panel(ordering_table, next_packet, packet_end, 32, 80, 256, 64);
        draw_text(ordering_table, next_packet, packet_end, 44, 90, state.headline, 247, 239, 209);
        draw_button(ordering_table, next_packet, packet_end, 44, 117, 'X', GRANDLEON_TEXT_CONTINUE);
        draw_button(ordering_table, next_packet, packet_end, 177, 117, 'O', GRANDLEON_TEXT_BACK);
        activate_ui_tpage(ordering_table, next_packet, packet_end);
        return;
    }
#endif
    if (state.mode == GRANDLEON_UI_ACTION || state.mode == GRANDLEON_UI_PACK) {
        const int pack = state.mode == GRANDLEON_UI_PACK;
        const int width = pack ? 232 : 136;
        const int row_top = pack ? 44 : 25;
        unsigned int first = 0;
        unsigned int row;
        int panel_y;
        const int height = (pack ? 65 : 46) + (state.menu_count < 5 ? state.menu_count : 5) * 17 +
                           (state.item_preview ? 14 : 0);
        panel_position(width, height, panel_bottom, &x, &panel_y);
        x += x == 6 ? slide : -slide;
        if (!pack) draw_discovery_notice(ordering_table, next_packet, packet_end, x < 160 ? 146 : 6);
        draw_panel(ordering_table, next_packet, packet_end, x, panel_y, width, height);
        draw_button(ordering_table, next_packet, packet_end, x + 9, panel_y + height - 19, 'X', GRANDLEON_TEXT_SELECT);
        if (!pack && state.can_undo) {
            const int bw = draw_badge(ordering_table, next_packet, packet_end, x + width - 57, panel_y + height - 19, "O");
            draw_text(ordering_table, next_packet, packet_end, x + width - 53 + bw, panel_y + height - 19, "UNDO", 252, 208, 104);
        } else {
            draw_button(ordering_table, next_packet, packet_end, x + width - 57, panel_y + height - 19, 'O', GRANDLEON_TEXT_BACK);
        }
        draw_text(ordering_table, next_packet, packet_end, x + 7, panel_y + 5,
                  pack ? grandleon_game_pack_heading() : grandleon_game_text(GRANDLEON_TEXT_ACTION), 94, 206, 227);
        if (pack) draw_text(ordering_table, next_packet, packet_end, x + 7, panel_y + 23,
                            grandleon_game_pack_incoming(), 247, 239, 209);
        if (state.menu_count > 5 && state.menu_index > 2) first = state.menu_index - 2;
        if (state.menu_count > 5 && first + 5 > state.menu_count)
            first = state.menu_count - 5;
        if (state.menu_count > 5) {
            const int track = 5 * 17 - 4;
            const int size = 5 * track / state.menu_count;
            const int thumb = size > 5 ? size : 5;
            draw_box_depth(ordering_table, next_packet, packet_end,
                           x + width - 5, panel_y + row_top, 3, track, 38, 53, 67, 2);
            draw_box_depth(ordering_table, next_packet, packet_end,
                           x + width - 5, panel_y + row_top + first * (track - thumb) / (state.menu_count - 5),
                           3, thumb, 226, 190, 111, 1);
        }
        if (state.item_preview) {
            const int y = panel_y + height - 33;
            draw_text(ordering_table, next_packet, packet_end, x + 9, y, "HP", 168, 181, 196);
            draw_number(ordering_table, next_packet, packet_end, x + 32, y, state.actor_health, 247, 239, 209);
            draw_glyph(ordering_table, next_packet, packet_end, x + 70, y, '>', 94, 206, 227);
            draw_number(ordering_table, next_packet, packet_end, x + 84, y, state.actor_health_after, 153, 244, 164);
        }
        for (row = 0; row < 5 && first + row < state.menu_count; ++row) {
            const unsigned int entry = first + row;
            const uint8_t kind = grandleon_game_action_kind((uint16_t)entry);
            const int row_y = panel_y + row_top + row * 17;
            const int selected = entry == state.menu_index;
            const char* label = kind == GRANDLEON_ACTION_WAIT ? grandleon_game_text(GRANDLEON_TEXT_WAIT)
                : kind == GRANDLEON_ACTION_TALK ? grandleon_game_text(GRANDLEON_TEXT_TALK)
                : grandleon_game_action_label((uint16_t)entry);
            if (pack && kind == GRANDLEON_ACTION_EQUIPMENT) {
                if (selected) draw_focus(ordering_table, next_packet, packet_end, x + 6, row_y - 2, width - 12, 16);
                draw_text(ordering_table, next_packet, packet_end, x + 17, row_y, label, 247, 239, 209);
            } else {
                draw_menu_row(ordering_table, next_packet, packet_end, x + 6, row_y, label, selected);
            }
        }
    }

    if (state.mode == GRANDLEON_UI_TALK) {
        int y;
        const int height = state.legal_tile_count > 1 ? 39 : 25;
        panel_position(158, height, panel_bottom, &x, &y);
        x += x == 6 ? slide : -slide;
        draw_panel(ordering_table, next_packet, packet_end, x, y, 158, height);
        draw_short_name(ordering_table, next_packet, packet_end, x + 7, y + 6, state.headline);
        if (state.legal_tile_count > 1)
            draw_text(ordering_table, next_packet, packet_end, x + 7, y + 22, "L2 / R2", 94, 206, 227);
    }

    if (state.mode == GRANDLEON_UI_ATTACK || state.mode == GRANDLEON_UI_ABILITY) {
        const int cycle_row = state.mode == GRANDLEON_UI_ATTACK && state.legal_tile_count > 1 ? 14 : 0;
        /* Let the board finish its short camera glide before adding the live
         * forecast. This keeps targeting readable instead of pinning a popup
         * over moving units, and leaves the PS1 GPU inside its frame budget. */
        if (state.camera_settled && state.headline && !state.forecast_valid) {
            int panel_y;
            panel_position(180, 25 + cycle_row, panel_bottom, &x, &panel_y);
            x += x == 6 ? slide : -slide;
            draw_panel(ordering_table, next_packet, packet_end, x, panel_y, 180, 25 + cycle_row);
            draw_text(ordering_table, next_packet, packet_end, x + 6, panel_y + 6,
                      state.area_target_count ? grandleon_game_text(GRANDLEON_TEXT_AREA_UNITS) : state.headline,
                      168, 181, 196);
            if (state.area_target_count)
                draw_number(ordering_table, next_packet, packet_end, x + 42, panel_y + 6,
                            state.area_target_count, 247, 239, 209);
            if (cycle_row)
                draw_text(ordering_table, next_packet, packet_end, x + 6, panel_y + 22, "L2 / R2", 94, 206, 227);
            activate_ui_tpage(ordering_table, next_packet, packet_end);
            return;
        }
        if (!state.camera_settled || !state.forecast_valid) {
            if (state.show_fps || state.initiative) {
                activate_ui_tpage(ordering_table, next_packet, packet_end);
            }
            return;
        }
        int panel_y;
#ifdef GRANDLEON_WEAPON_CONDITION
        const int wear_row = state.wear_kind != 0 ? 14 : 0;
#else
        const int wear_row = 0;
#endif
        const int header = state.speaker ? 13 : 0;
        const int footer_row = 16;
        const int height = (state.forecast_heals ? 53 :
            (state.counter ? 78 : 65) + (state.role_damage ? 14 : 0)) + cycle_row + wear_row + footer_row;
        panel_position(196, height + header, panel_bottom, &x, &panel_y);
        x += x == 6 ? slide : -slide;
        draw_panel(ordering_table, next_packet, packet_end, x, panel_y, 196, height + header);
        if (header) {
            draw_short_name(ordering_table, next_packet, packet_end, x + 6, panel_y + 5, state.speaker);
            if (state.target_health_after <= 0 || (state.counter && state.actor_health_after <= 0)) {
                const int lethal = state.target_health_after <= 0;
                draw_text(ordering_table, next_packet, packet_end, x + 156, panel_y + 5,
                          lethal ? "KO!" : "RISK", 255, lethal ? 207 : 176, 102);
            }
        }
        panel_y += header;
        if (state.forecast_heals) {
            draw_text(ordering_table, next_packet, packet_end, x + 6, panel_y + 6,
                      grandleon_game_text(GRANDLEON_TEXT_MEND), 168, 181, 196);
            draw_number(ordering_table, next_packet, packet_end, x + 61, panel_y + 6,
                        state.target_health_after - state.target_health, 153, 244, 164);
        } else {
            draw_text(ordering_table, next_packet, packet_end, x + 6, panel_y + 6,
                      grandleon_game_text(GRANDLEON_TEXT_HIT), 168, 181, 196);
            const int hit_x = state.hit_chance >= 100 ? 48 : state.hit_chance >= 10 ? 55 : 62;
            draw_number(ordering_table, next_packet, packet_end, x + hit_x, panel_y + 6,
                        state.hit_chance, 247, 239, 209);
            draw_glyph(ordering_table, next_packet, packet_end, x + 69, panel_y + 6, '%', 168, 181, 196);
            draw_text(ordering_table, next_packet, packet_end, x + 84, panel_y + 6,
                      grandleon_game_text(GRANDLEON_TEXT_DAMAGE), 168, 181, 196);
            draw_number(ordering_table, next_packet, packet_end, x + 148, panel_y + 6,
                        state.damage, 247, 239, 209);
        }
        draw_text(ordering_table, next_packet, packet_end, x + 6, panel_y + 19, "HP", 168, 181, 196);
        draw_number(ordering_table, next_packet, packet_end, x + 30, panel_y + 19, state.target_health, 247, 239, 209);
        draw_text(ordering_table, next_packet, packet_end, x + 71, panel_y + 19, ">", 94, 206, 227);
        draw_number(ordering_table, next_packet, packet_end, x + 86, panel_y + 19,
                    state.target_health_after, 247, 239, 209);
        if (state.area_tile_count) {
            draw_text(ordering_table, next_packet, packet_end, x + 124, panel_y + 19,
                      grandleon_game_text(GRANDLEON_TEXT_AREA_UNITS), 168, 181, 196);
            draw_number(ordering_table, next_packet, packet_end, x + 163, panel_y + 19,
                        state.area_target_count, 247, 239, 209);
        }
        if (state.target_maximum > 0) {
            draw_health_change(ordering_table, next_packet, packet_end,
                x + 8, panel_y + 39, 180, 6, 1,
                state.target_health, state.target_maximum, state.target_health_after);
            draw_box(ordering_table, next_packet, packet_end, x + 8, panel_y + 38, 180, 8, 38, 53, 67);
        }
        if (state.counter) {
            draw_text(ordering_table, next_packet, packet_end, x + 6, panel_y + 53,
                      grandleon_game_text(GRANDLEON_TEXT_COUNTER), 231, 133, 104);
            draw_number(ordering_table, next_packet, packet_end, x + 100, panel_y + 53,
                        state.counter_damage, 247, 239, 209);
            const int odds_x = state.counter_chance == 100 ? 151 : state.counter_chance >= 10 ? 158 : 165;
            draw_number(ordering_table, next_packet, packet_end, x + odds_x, panel_y + 53,
                        state.counter_chance, 247, 239, 209);
            draw_glyph(ordering_table, next_packet, packet_end, x + 172, panel_y + 53, '%', 168, 181, 196);
        }
        if (state.role_damage) {
            const int role_y = panel_y + (state.counter ? 67 : 53);
            draw_text(ordering_table, next_packet, packet_end, x + 6, role_y,
                grandleon_game_text(GRANDLEON_TEXT_ROLE_MODIFIER), 168, 181, 196);
            if (state.role_damage > 0) draw_glyph(ordering_table, next_packet, packet_end,
                x + 76, role_y, '+', 247, 239, 209);
            draw_number(ordering_table, next_packet, packet_end,
                x + 76 + (state.role_damage > 0 ? 7 : 0), role_y, state.role_damage, 247, 239, 209);
            if (state.counter_role_damage) {
                draw_glyph(ordering_table, next_packet, packet_end, x + 113, role_y, '/', 168, 181, 196);
                if (state.counter_role_damage > 0) draw_glyph(ordering_table, next_packet, packet_end,
                    x + 125, role_y, '+', 247, 239, 209);
                draw_number(ordering_table, next_packet, packet_end,
                    x + 125 + (state.counter_role_damage > 0 ? 7 : 0), role_y, state.counter_role_damage, 247, 239, 209);
            }
        }
#ifdef GRANDLEON_WEAPON_CONDITION
        if (wear_row) {
            const int wear_y = panel_y + height - footer_row - cycle_row - wear_row;
            if (state.wear_kind & 1) {
                draw_text(ordering_table, next_packet, packet_end, x + 6, wear_y,
                    grandleon_game_text(GRANDLEON_TEXT_WEAPON_USES), 168, 181, 196);
                draw_number(ordering_table, next_packet, packet_end, x + 48, wear_y,
                    state.weapon_uses, 247, 239, 209);
            }
            if (state.wear_kind & 2) {
                const int counter_x = x + ((state.wear_kind & 1) ? 86 : 6);
                draw_text(ordering_table, next_packet, packet_end, counter_x, wear_y,
                    grandleon_game_text(GRANDLEON_TEXT_WEAPON_COUNTER), 231, 133, 104);
                draw_number(ordering_table, next_packet, packet_end, counter_x + 58, wear_y,
                    state.counter_uses, 247, 239, 209);
            }
        }
#endif
        if (cycle_row) draw_badge(ordering_table, next_packet, packet_end,
                                  x + 6, panel_y + height - footer_row - 15, "L2/R2");
        draw_button(ordering_table, next_packet, packet_end, x + 6, panel_y + height - 16, 'X', GRANDLEON_TEXT_SELECT);
        draw_button(ordering_table, next_packet, packet_end, x + 116, panel_y + height - 16, 'O', GRANDLEON_TEXT_BACK);
    }


    if (state.mode == GRANDLEON_UI_RESULT) {
        if (state.combat_view_active) draw_close_fighters(ordering_table, next_packet, packet_end, &state);
        draw_battle_impact(ordering_table, next_packet, packet_end, &state);
    }

    /* Context panels already carry the current decision or result. Keeping a
     * second instruction strip under them costs enough textured primitives to
     * push a busy PS1 frame over VBlank, and repeats information the standard
     * Cross/Circle convention already gives. */
    if (state.mode == GRANDLEON_UI_ACTION ||
        state.mode == GRANDLEON_UI_ATTACK ||
        state.mode == GRANDLEON_UI_ABILITY ||
        state.mode == GRANDLEON_UI_TALK ||
        state.mode == GRANDLEON_UI_RESULT) {
        activate_ui_tpage(ordering_table, next_packet, packet_end);
        return;
    }

    if (state.mode == GRANDLEON_UI_BROWSE) {
        if (state.inspector) draw_inspector(ordering_table, next_packet, packet_end, &state);
        if (state.turn_banner == 1) {
            draw_panel(ordering_table, next_packet, packet_end, 0, 8, 320, 24);
            draw_text(ordering_table, next_packet, packet_end, 114, 15,
                      grandleon_game_text(GRANDLEON_TEXT_YOUR_TURN), 94, 206, 227);
        }
        if (state.collecting_loot) {
            int panel_y;
            panel_position(208, 25, panel_bottom, &x, &panel_y);
            draw_panel(ordering_table, next_packet, packet_end, x, panel_y, 208, 25);
            draw_text(ordering_table, next_packet, packet_end, x + 8, panel_y + 7,
                      grandleon_game_text(GRANDLEON_TEXT_COLLECTION), 226, 190, 111);
        }
        if (state.threat_hint || state.danger_all) {
            int panel_y;
            panel_position(128, 23, panel_bottom, &x, &panel_y);
            if (state.inspector || state.turn_banner) panel_y = panel_bottom - 23;
            draw_panel(ordering_table, next_packet, packet_end, x, panel_y, 128, 23);
            if (state.danger_all) {
                const int w = draw_badge(ordering_table, next_packet, packet_end, x + 8, panel_y + 6, "R1");
                draw_text(ordering_table, next_packet, packet_end, x + 12 + w, panel_y + 6, "DANGER", 249, 119, 99);
            } else {
                draw_threat_hint(ordering_table, next_packet, packet_end, x + 8, panel_y + 6, state.threat_hint);
            }
        }
        if (state.show_fps || state.collecting_loot || state.threat_hint || state.danger_all ||
            state.initiative || state.inspector || state.turn_banner || discovery ||
            state.toast || state.yaw_step) {
            activate_ui_tpage(ordering_table, next_packet, packet_end);
        }
        return;
    }

    if (state.mode == GRANDLEON_UI_MOVE) {
        int panel_y;
        const int route_row = state.route_count ? 14 : 0;
        const int height = (state.threat_hint ? 72 : 57) + route_row;
        int health_width = state.actor_maximum > 0 ? state.actor_health * 126 / state.actor_maximum : 0;
        if (health_width < 0) health_width = 0;
        if (health_width > 126) health_width = 126;
        panel_position(146, height + 12, panel_bottom, &x, &panel_y);
        draw_panel(ordering_table, next_packet, packet_end, x, panel_y, 146, height + 12);
        if (state.headline) draw_short_name(ordering_table, next_packet, packet_end, x + 10, panel_y + 6, state.headline);
        panel_y += 12;
        draw_text(ordering_table, next_packet, packet_end, x + 10, panel_y + 7, "HP", 181, 193, 205);
        draw_number(ordering_table, next_packet, packet_end, x + 35, panel_y + 7,
                    state.actor_health, 247, 239, 209);
        draw_text(ordering_table, next_packet, packet_end, x + 55, panel_y + 7, "/", 181, 193, 205);
        draw_number(ordering_table, next_packet, packet_end, x + 68, panel_y + 7,
                    state.actor_maximum, 247, 239, 209);
        draw_box(ordering_table, next_packet, packet_end, x + 10, panel_y + 23, 126, 6, 38, 53, 67);
        if (health_width) draw_box_depth(ordering_table, next_packet, packet_end,
            x + 10, panel_y + 23, health_width, 6,
            state.local_player == 2 ? 72 : 255, state.local_player == 2 ? 220 : 225,
            state.local_player == 2 ? 255 : 48, 1);
        if (route_row) {
            draw_number(ordering_table, next_packet, packet_end, x + 10, panel_y + 33,
                        state.route_count, 247, 239, 209);
            draw_text(ordering_table, next_packet, packet_end, x + 35, panel_y + 33,
                      grandleon_game_text(GRANDLEON_TEXT_STEPS), 168, 181, 196);
            if (state.route_cost != state.route_count) {
                draw_text(ordering_table, next_packet, packet_end, x + 83, panel_y + 33,
                          grandleon_game_text(GRANDLEON_TEXT_COST), 168, 181, 196);
                draw_number(ordering_table, next_packet, packet_end, x + 122, panel_y + 33,
                            state.route_cost, 247, 239, 209);
            }
        }
        draw_button(ordering_table, next_packet, packet_end, x + 10, panel_y + 36 + route_row, 'X', GRANDLEON_TEXT_MOVE);
        draw_button(ordering_table, next_packet, packet_end, x + 79, panel_y + 36 + route_row, 'O', GRANDLEON_TEXT_BACK);
        if (state.threat_hint) draw_threat_hint(ordering_table, next_packet, packet_end,
                                               x + 10, panel_y + 53 + route_row, state.threat_hint);
    }
    activate_ui_tpage(ordering_table, next_packet, packet_end);
}

