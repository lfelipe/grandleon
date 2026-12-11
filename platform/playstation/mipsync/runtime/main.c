// SPDX-License-Identifier: MIT
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <hwregs_c.h>
#include <psxapi.h>
#include <psxetc.h>
#include <psxgpu.h>
#include <psxpad.h>

#include "game_bridge.h"
#include "grandleon_audio.h"
#include "runtime/render.h"
#include "runtime/packet_fragment.h"
#include "runtime/scene.h"
#include "runtime/textures.h"
extern void grandleon_textures_prepare(void);
#include "terrain_motion.h"
#include "packet_relocation.h"
#include "exact_snapshot.h"
#include "generated/grandleon_scene.h"

#define SCREEN_WIDTH 320
#define SCREEN_HEIGHT 240
#define ORDERING_TABLE_LENGTH PS1_RENDER_OT_LEN
/* One larger command arena and ordering table fit in the space previously
 * split between two smaller pairs. VRAM presentation stays double buffered. */
#define PACKET_BYTES_PER_FRAME 57344
#define MAX_PACKET_BYTES_PER_FRAME PACKET_BYTES_PER_FRAME
#define TARGET_RENDER_FPS 30
#define PAD_EVENT_CAPACITY 16u

/* Artifact audit marker: release/export must fail closed if this is absent. */
__attribute__((used, section(".rodata")))
static const char k_renderer_identity[] = "GRANDLEON_PS1_RENDERER=MIPSYNC";

static DISPENV s_display[2];
static DRAWENV s_draw[2];
static uint32_t s_ordering_table[1][ORDERING_TABLE_LENGTH];
static __attribute__((aligned(4))) char grandleon_packet_arena[PACKET_BYTES_PER_FRAME];
static char* s_next_packet;
static volatile int s_buffer;
static int s_draw_buffer;
static uint16_t s_gpu_ready_tick;
static volatile int s_frame_pending, s_last_present_vblank;
static volatile int s_pending_overview, s_image_tick;
static volatile unsigned s_overview_presentations, s_overview_latest_hold;
static uint8_t s_pad_buffers[2][34];
static volatile uint16_t s_last_buttons[2] = {0xffffu, 0xffffu};
static uint32_t s_dir_repeat_at[2];
/* A campaign stage loads a fresh executable while the pads can still be held. */
static uint8_t s_pads_waiting_for_neutral = 0x03u;
static volatile uint8_t s_pad_sampling_paused;
static volatile uint16_t s_pad_events[PAD_EVENT_CAPACITY][2];
static volatile unsigned s_pad_event_front, s_pad_event_count;

static void sample_pad_events(void) {
    if (s_pad_sampling_paused) return;

    uint16_t pressed[2] = {0, 0};
    const unsigned now = (unsigned)VSync(-1);
    const uint16_t directions = PAD_UP | PAD_DOWN | PAD_LEFT | PAD_RIGHT;
    for (unsigned i = 0; i < 2; ++i) {
        const volatile PADTYPE* pad = (const volatile PADTYPE*)s_pad_buffers[i];
        const uint8_t port = (uint8_t)(1u << i);
        const unsigned type = pad->type;
        if (pad->stat || (type != PAD_ID_DIGITAL &&
                type != PAD_ID_ANALOG_STICK && type != PAD_ID_ANALOG)) {
            if (!(s_pads_waiting_for_neutral & port)) {
                for (unsigned n = 0; n < s_pad_event_count; ++n)
                    s_pad_events[(s_pad_event_front + n) % PAD_EVENT_CAPACITY][i] = 0;
            }
            s_last_buttons[i] = 0xffffu;
            s_pads_waiting_for_neutral |= port;
            continue;
        }

        uint16_t buttons = pad->btn;
        if (type != PAD_ID_DIGITAL && pad->len >= 3) {
            const uint8_t x = pad->ls_x, y = pad->ls_y;
            if (x < 80) buttons &= (uint16_t)~PAD_LEFT;
            if (x > 176) buttons &= (uint16_t)~PAD_RIGHT;
            if (y < 80) buttons &= (uint16_t)~PAD_UP;
            if (y > 176) buttons &= (uint16_t)~PAD_DOWN;
        }
        if (s_pads_waiting_for_neutral & port) {
            /* Reconnecting with a held button must not issue a command. */
            if (buttons == 0xffffu) s_pads_waiting_for_neutral &= (uint8_t)~port;
            continue;
        }
        pressed[i] = s_last_buttons[i] & (uint16_t)~buttons;
        const uint16_t held = (uint16_t)~buttons & directions;
        if ((s_last_buttons[i] ^ buttons) & directions) {
            s_dir_repeat_at[i] = now + 12u;
        } else if (held && (int32_t)(now - s_dir_repeat_at[i]) >= 0) {
            pressed[i] |= held;
            s_dir_repeat_at[i] = now + 4u;
        }
        s_last_buttons[i] = buttons;
    }

    /* One entry represents both seats at the same sample time. On overflow,
     * keep the earlier presses and keep observing releases. */
    if ((pressed[0] || pressed[1]) && s_pad_event_count < PAD_EVENT_CAPACITY) {
        const unsigned back = (s_pad_event_front + s_pad_event_count) % PAD_EVENT_CAPACITY;
        s_pad_events[back][0] = pressed[0];
        s_pad_events[back][1] = pressed[1];
        ++s_pad_event_count;
    }
}

/* The callback may flip a finished overview image without changing the GPU
 * draw environment. The main loop owns that environment and the DMA list. */
__attribute__((used, noipa))
void grandleon_display_flip(unsigned front, int overview) {
    if (overview) {
        GPU_GP1 = 0x05000000u | ((front * SCREEN_HEIGHT) << 10);
    } else {
        PutDispEnv(&s_display[front]);
    }
}

static void sample_pad_and_present_overview(void) {
    sample_pad_events();
    if (!s_frame_pending || !s_pending_overview) return;

    const int now = VSync(-1);
    const int held = now - s_last_present_vblank;
    const int recovering = s_pending_overview != 2 && held == 1 && s_overview_latest_hold > 2 && now - s_image_tick <= 3;
    if (held < 2 && !recovering) return;

    const unsigned front = (unsigned)s_buffer ^ 1u;
    grandleon_display_flip(front, s_pending_overview);
    s_buffer = (int)front;
    s_last_present_vblank = now;
    s_overview_latest_hold = (unsigned)held;
    ++s_overview_presentations;
    s_frame_pending = 0;
}

static void take_pad_events(uint16_t pressed[2]) {
    /* Poll once on the main path as well so an update can use the latest
     * complete BIOS packet. The interrupt and main path share edge history. */
    const int restore_interrupts = EnterCriticalSection();
    sample_pad_events();
    while (s_pad_event_count) {
        const unsigned front = s_pad_event_front;
        pressed[0] = s_pad_events[front][0];
        pressed[1] = s_pad_events[front][1];
        s_pad_event_front = (front + 1) % PAD_EVENT_CAPACITY;
        --s_pad_event_count;
        if (pressed[0] || pressed[1]) break;
    }
    if (restore_interrupts) ExitCriticalSection();
    for (unsigned i = 0; i < 2; ++i)
        pressed[i] = grandleon_game_map_controller(pressed[i]);
}

int grandleon_platform_fast_held(unsigned players) {
    return ((s_last_buttons[0] & (players == 2 ? s_last_buttons[1] : 0xffffu)) & PAD_R1) == 0;
}

/* Observe normal updates through an exported seam. Stage-specific code may
 * change its address; native probes resolve each executable independently. */
__attribute__((noinline)) int grandleon_runtime_update(
    uint16_t player_one, uint16_t player_two
) {
    return grandleon_game_update(player_one, player_two);
}

/* Reuse world commands only for this explicit-state Grandleon adapter.
 * Mipsync still draws every changing frame. UI is always rebuilt, and exact
 * entity snapshots (not a hash) invalidate camera, pose and material changes.
 * Templates remain in the same retained command arena. */
_Static_assert(sizeof(ps1_entity) % sizeof(uint32_t) == 0, "entity snapshots need whole words");
_Static_assert(_Alignof(ps1_entity) >= 4, "entity snapshots need aligned words");
static uint32_t s_world_entities[GRANDLEON_WORLD_ENTITY_CAPACITY * sizeof(ps1_entity) / sizeof(uint32_t)];
static struct grandleon_exact_snapshot s_world_key;
static uint32_t s_world_key_generation;
#define WORLD_CACHE_HEAD_CAPACITY 512
// Ordering-table entries are zero-length DMA tags pointing into this same arena.
_Static_assert(PACKET_BYTES_PER_FRAME <= UINT16_MAX, "cached packet offsets fit");
static uint16_t s_world_head_offsets[WORLD_CACHE_HEAD_CAPACITY];
static uint16_t s_world_head_buckets[WORLD_CACHE_HEAD_CAPACITY];
static unsigned s_world_head_count;
static char* s_world_pending_start;
static uint32_t s_world_bytes;
static uint32_t s_world_hits, s_world_misses;
static uint32_t s_world_free_min = MAX_PACKET_BYTES_PER_FRAME;
static uint32_t s_world_near_limit_frames;
static int s_world_ready, s_world_recording, s_world_replaying;
static uint16_t s_world_render_started, s_world_ui_started, s_world_ui_ticks;
static int s_scene_cache_supported;

/* Generated meshes and draw-state descriptors are immutable. Texture pixels
 * may refresh in their fixed VRAM slots after GPU retirement. Mutable mesh data must
 * invalidate this cache; engine-driven animation and VM bindings opt out. */
static int scene_cache_supported(void) {
    unsigned i;
    if (g_ps1_scene.binding_count || g_ps1_scene.rigid_anim_frame_count ||
        g_ps1_scene.transform_anim_key_count || g_ps1_scene.background_texture_index)
        return 0;
    for (i = 0; i < g_ps1_scene.entity_count; ++i) {
        const ps1_entity* entity = &g_ps1_scene.entities[i];
        if (entity->vertex_anim_frame_count || entity->rigid_anim_frame_count ||
            entity->transform_anim_key_count || entity->prerender_occluder)
            return 0;
    }
    return 1;
}

/* Read object representations through memcpy to preserve strict aliasing.
 * Constant-size copies become word loads instead of the CRT's byte loop. */
static int world_entities_match(void) {
    return grandleon_snapshot_matches(&s_world_key, s_world_entities,
        __builtin_assume_aligned(g_ps1_scene.entities, 4),
        g_ps1_scene.entity_count, sizeof(ps1_entity) / 4u);
}

static void static_group_before_world_snapshot(void);
static void static_group_invalidate(void);

/* Every write to the shared key storage goes through this helper. A saved
 * combat fragment may borrow those keys only while this generation survives. */
static int capture_world_entity_keys(size_t count) {
    ++s_world_key_generation;
    return grandleon_snapshot_capture(&s_world_key, s_world_entities, sizeof(s_world_entities),
        g_ps1_scene.entities, count, sizeof(ps1_entity) / 4u);
}

static int world_entities_capture(void) {
    static_group_before_world_snapshot();
    if (!capture_world_entity_keys(g_ps1_scene.entity_count)) {
        /* Partial keys invalidate both consumers of the shared allocation. */
        static_group_invalidate();
        return 0;
    }
    return 1;
}

static uint32_t dma_address(const void* pointer) {
    return (uint32_t)(uintptr_t)pointer & 0xffffffu;
}

/* Retain immutable board and architecture commands at their original positions
 * in the submission order. Unit, cursor and foliage commands stay dynamic.
 * Source commands live in the retained arena; no separate template buffer. */
#define STATIC_PACKET_HEAD_CAPACITY 256
struct static_fragment {
    ps1_packet_fragment_bucket heads[STATIC_PACKET_HEAD_CAPACITY];
    size_t head_count;
    uint32_t entity[sizeof(ps1_entity) / 4u];
    uint32_t camera[sizeof(ps1_entity) / 4u];
    const uint32_t* packets;
    uint32_t bytes, packet_dma;
    int added, ready;
};
// A separate retained fragment is useful only for stages with a single cover mesh.
enum { static_fragment_count = 2 + GRANDLEON_HAS_STATIC_COVER };
static struct static_fragment s_static_fragments[static_fragment_count];
static const ps1_entity* s_static_targets[static_fragment_count];
static uint32_t s_static_packet_hits, s_static_packet_misses, s_static_packet_rejects;
static int s_static_packets_supported;
static uint32_t s_static_packet_marks[MAX_PACKET_BYTES_PER_FRAME / 4u / 32u];

static void static_group_begin_frame(void);

static void static_packets_begin_frame(int supported) {
    /* Attached point lights need a wider cache key than these immutable,
     * unlit generated meshes. Leave them on the normal renderer path. */
    s_static_packets_supported = supported && !g_ps1_scene.light_count;
    s_static_targets[0] = g_grandleon_board_surface_count
        ? &g_ps1_scene.entities[g_grandleon_board_surface_entity_indices[0]] : 0;
    s_static_targets[1] = 0;
    for (unsigned i = 0; i < g_grandleon_terrain_chunk_count; ++i) {
        const ps1_entity* entity =
            &g_ps1_scene.entities[g_grandleon_terrain_entity_indices[i]];
        if (entity->mesh_enabled) {
            s_static_targets[1] = entity;
            break;
        }
    }
#if GRANDLEON_HAS_STATIC_COVER
    const ps1_entity* cover = &g_ps1_scene.entities[g_grandleon_visibility_entity_index];
    s_static_targets[2] = cover->mesh_enabled ? cover : 0;
#endif
    if (!s_static_targets[0] || !s_static_targets[0]->mesh_enabled)
        s_static_packets_supported = 0;
    for (unsigned i = 0; i < static_fragment_count; ++i) {
        if (!s_static_packets_supported || !s_static_targets[i])
            s_static_fragments[i].ready = 0;
    }
    static_group_begin_frame();
}

static struct static_fragment* static_packet_fragment_for(const ps1_entity* entity) {
    for (unsigned i = 0; i < static_fragment_count; ++i) {
        if (entity == s_static_targets[i] && entity->mesh_enabled &&
            entity->render_unlit && entity->parent_entity_index < 0)
            return &s_static_fragments[i];
    }
    return 0;
}

static const ps1_entity* static_packet_camera(void) {
    const int index = g_ps1_scene.camera_entity_index;
    return index >= 0 && (unsigned)index < g_ps1_scene.entity_count
        ? &g_ps1_scene.entities[index] : 0;
}

static int static_packet_entity_matches(const uint32_t* snapshot, const void* entity) {
    const unsigned char* bytes = (const unsigned char*)entity;
    for (size_t i = 0; i < sizeof(ps1_entity) / 4u; ++i) {
        uint32_t word;
        __builtin_memcpy(&word, bytes + i * 4u, 4u);
        if (word != snapshot[i]) return 0;
    }
    return 1;
}

static int individual_packet_replay(uint32_t* ot, char** next,
    const char* end, const ps1_entity* entity, int viewmodel) {
    struct static_fragment* cache;
    const ps1_entity* camera;
    uintptr_t source;
    if (!s_static_packets_supported || viewmodel) return -1;
    cache = static_packet_fragment_for(entity);
    if (!cache) return -1;
    camera = static_packet_camera();
    source = (uintptr_t)cache->packets;
    /* Earlier entities may already have overwritten a template in this arena.
     * Downward overlapping copies are safe; a source behind the write cursor
     * must be rebuilt. Camera/mesh state comparisons are exact, not hashes. */
    if (!s_static_packets_supported || !camera || camera->parent_entity_index >= 0 ||
        !cache->ready || end - *next < (ptrdiff_t)(cache->bytes + 64u) ||
        !static_packet_entity_matches(cache->entity, entity) ||
        !static_packet_entity_matches(cache->camera, camera) ||
        (source < (uintptr_t)*next &&
         source + cache->bytes > (uintptr_t)s_world_pending_start)) {
        ++s_static_packet_misses;
        return -1;
    }
    if (!grandleon_gpu_range(dma_address(*next), cache->bytes)) return -1;
    ps1_packet_fragment_copy((uint32_t*)*next, cache->packets, cache->bytes / 4u,
        cache->packet_dma, dma_address(*next), ot, cache->heads, cache->head_count);
    cache->packets = (const uint32_t*)*next;
    cache->packet_dma = dma_address(*next);
    *next += cache->bytes;
    ++s_static_packet_hits;
    return cache->added;
}

static void individual_packet_capture(uint32_t* ot, const char* begin,
    const char* next, const char* end, const ps1_entity* entity, int viewmodel, int primitives) {
    struct static_fragment* cache;
    const ps1_entity* camera;
    if (!s_static_packets_supported || viewmodel) return;
    cache = static_packet_fragment_for(entity);
    if (!cache) return;
    camera = static_packet_camera();
    cache->ready = 0;
    if (!s_static_packets_supported || !camera || camera->parent_entity_index >= 0 ||
        primitives <= 0 || next <= begin || end - next < 64) return;
    cache->bytes = (uint32_t)(next - begin);
    if (!ps1_packet_fragment_capture((const uint32_t*)begin, cache->bytes / 4u,
        dma_address(begin), ot, ORDERING_TABLE_LENGTH, cache->heads,
        STATIC_PACKET_HEAD_CAPACITY, s_static_packet_marks,
        sizeof(s_static_packet_marks) / sizeof(s_static_packet_marks[0]), &cache->head_count)) {
        ++s_static_packet_rejects;
        return;
    }
    __builtin_memcpy(cache->entity, entity, sizeof(ps1_entity));
    __builtin_memcpy(cache->camera, camera, sizeof(ps1_entity));
    cache->packets = (const uint32_t*)begin;
    cache->packet_dma = dma_address(begin);
    cache->added = primitives;
    cache->ready = 1;
}


/* Generated floors and landmarks form a contiguous custom-mesh prefix.
 * Character-preset houses are submitted before it and remain separate.
 *
 * Exact entity keys share the whole-world snapshot allocation to stay within
 * RAM. A group write invalidates the whole-world template. A whole-world write
 * invalidates this group unless the prefix keys are unchanged. Camera keys
 * remain independent. Neither writer may silently replace the other's keys. */
static unsigned s_group_count, s_group_last;
static int s_group_active, s_group_skip, s_group_record;
static int s_group_primitives;
static const char* s_group_begin;

static int group_keys_match(void) {
    return grandleon_snapshot_matches(&s_world_key, s_world_entities,
        __builtin_assume_aligned(g_ps1_scene.entities, 4),
        s_group_count, sizeof(ps1_entity) / 4u);
}

static void static_group_invalidate(void) {
    s_static_fragments[0].ready = 0;
}

static void static_group_before_world_snapshot(void) {
    /* A successful group replay already checked the same prefix keys during
     * this draw. Render code leaves the entities and shared keys untouched
     * until the whole-world snapshot takes ownership below. */
    if (s_group_active && s_static_fragments[0].ready && !s_group_skip && !group_keys_match())
        s_static_fragments[0].ready = 0;
}

static void static_group_init(void) {
    unsigned count = 0;
    for (unsigned i = 0; i < g_grandleon_tree_count; ++i) {
        // The reduced-only meshes are all disabled when packets are reusable.
        if (g_grandleon_scenery_detail[i] == GRANDLEON_SCENERY_DURING_SCROLL) continue;
        const unsigned next = g_grandleon_tree_entity_indices[i] + 1u;
        if (next > count) count = next;
    }
    for (unsigned i = 0; i < g_grandleon_terrain_chunk_count; ++i) {
        const unsigned next = g_grandleon_terrain_entity_indices[i] + 1u;
        if (next > count) count = next;
    }
    for (unsigned i = 0; i < g_grandleon_board_surface_count; ++i) {
        const unsigned next = g_grandleon_board_surface_entity_indices[i] + 1u;
        if (next > count) count = next;
    }
    if (!count || count > g_ps1_scene.entity_count ||
        g_ps1_scene.entities[0].render_preset != PS1_RENDER_PRESET_FLOOR) return;
    for (unsigned i = 0; i < count; ++i) {
        const ps1_entity* entity = &g_ps1_scene.entities[i];
        /* Generated prefix contains only static floors/landmarks.
         * Character-preset houses are submitted earlier. */
        if (entity->mesh != PS1_MESH_CUSTOM || !entity->render_unlit ||
            entity->parent_entity_index >= 0 ||
            (entity->render_preset != PS1_RENDER_PRESET_FLOOR &&
             entity->render_preset != PS1_RENDER_PRESET_CHARACTER)) return;
    }
    s_group_count = count;
}

static void static_group_begin_frame(void) {
    const int previous = s_group_active;
    const int active = s_static_packets_supported && s_group_count &&
        g_ps1_scene.entities[0].mesh_enabled;
    if (active) {
        unsigned last = s_group_count - 1u;
        while (!g_ps1_scene.entities[last].mesh_enabled ||
               g_ps1_scene.entities[last].render_preset != PS1_RENDER_PRESET_FLOOR) --last;
        s_group_last = last;
    }
    s_group_active = active;
    s_group_skip = s_group_record = 0;
    if (previous != active) s_static_fragments[0].ready = 0;
    if (active) {
        s_static_targets[1] = 0;
        s_static_fragments[1].ready = 0;
    }
}

/* Keep one bounded copy of board scenery while the close view overwrites
 * the command arena. Actors and UI are never retained. Exact prefix/camera
 * keys reject changed reveals, scenery and camera positions on return.
 * Borrow the existing exact-key storage while it remains untouched during
 * close combat. A new key writer invalidates that loan. Leave room for the
 * baked ground on scrolling maps. Fragments above the backup cap rebuild. */
#define COMBAT_BOARD_STORAGE_BYTES ((GRANDLEON_SCROLL_FLOOR_INDEX == UINT32_MAX ? 48u : 40u) * 1024u)
static struct {
    uint32_t* storage;
    struct static_fragment fragment;
    unsigned count;
    uint32_t key_generation;
    int valid, close_active;
    uint32_t saved, restored, rejected;
} s_combat_board;

static void preserve_combat_board(int close_active) {
    if (close_active && !s_combat_board.close_active) {
        const struct static_fragment* fragment = &s_static_fragments[0];
        const uintptr_t start = (uintptr_t)grandleon_packet_arena;
        const uintptr_t source = (uintptr_t)fragment->packets;
        s_combat_board.valid = 0;
        if (s_group_active && fragment->ready && fragment->bytes &&
            s_world_key.records >= s_group_count &&
            fragment->bytes <= COMBAT_BOARD_STORAGE_BYTES &&
            source >= start && source - start <= PACKET_BYTES_PER_FRAME &&
            fragment->bytes <= PACKET_BYTES_PER_FRAME - (source - start)) {
            if (!s_combat_board.storage)
                s_combat_board.storage = (uint32_t*)malloc(COMBAT_BOARD_STORAGE_BYTES);
            if (s_combat_board.storage) {
                __builtin_memcpy(s_combat_board.storage, fragment->packets, fragment->bytes);
                s_combat_board.key_generation = s_world_key_generation;
                s_combat_board.fragment = *fragment;
                s_combat_board.count = s_group_count;
                s_combat_board.valid = 1;
                ++s_combat_board.saved;
            }
        }
    }
    s_combat_board.close_active = close_active;
}

static void restore_combat_board(void) {
    if (!s_combat_board.valid || s_combat_board.close_active) return;
    s_combat_board.valid = 0;
    const ps1_entity* camera = static_packet_camera();
    if (!s_combat_board.storage || !s_group_active || s_group_count != s_combat_board.count || !camera ||
        s_world_key_generation != s_combat_board.key_generation ||
        !static_packet_entity_matches(s_combat_board.fragment.camera, camera) ||
        !grandleon_snapshot_matches(&s_world_key, s_world_entities,
            g_ps1_scene.entities, s_group_count, sizeof(ps1_entity) / 4u)) {
        ++s_combat_board.rejected;
        return;
    }
    /* Replay straight from the backup. The encoded links still use the
     * original DMA base. The fragment helper relocates them as it copies
     * commands into the live arena and joins the current ordering table. */
    s_static_fragments[0] = s_combat_board.fragment;
    s_static_fragments[0].packets = s_combat_board.storage;
    s_world_ready = 0;
    ++s_combat_board.restored;
}

int ps1_render_entity_packet_replay(uint32_t* ot, char** next, const char* end,
    const ps1_entity* entity, int viewmodel) {
    const uintptr_t offset = (uintptr_t)entity - (uintptr_t)g_ps1_scene.entities;
    const unsigned index = offset < g_ps1_scene.entity_count * sizeof(ps1_entity) &&
        offset % sizeof(ps1_entity) == 0 ? offset / sizeof(ps1_entity) : s_group_count;
    if (!viewmodel && s_group_active && index < s_group_count &&
        entity->render_preset == PS1_RENDER_PRESET_FLOOR) {
        int result;
        if (s_group_skip) return 0;
        if (index) return -1;
        s_group_begin = *next;
        s_group_record = 1;
        s_group_primitives = 0;
        if (s_static_fragments[0].ready && !group_keys_match())
            s_static_fragments[0].ready = 0;
        result = individual_packet_replay(ot, next, end, entity, viewmodel);
        if (result >= 0) {
            s_group_skip = 1;
            s_group_record = 0;
        } else {
            /* A partial rebuild cannot survive into another frame. */
            s_static_fragments[0].ready = 0;
        }
        return result;
    }
    return individual_packet_replay(ot, next, end, entity, viewmodel);
}

void ps1_render_entity_packet_capture(uint32_t* ot, const char* begin, const char* next,
    const char* end, const ps1_entity* entity, int viewmodel, int primitives) {
    const uintptr_t offset = (uintptr_t)entity - (uintptr_t)g_ps1_scene.entities;
    const unsigned index = offset < g_ps1_scene.entity_count * sizeof(ps1_entity) &&
        offset % sizeof(ps1_entity) == 0 ? offset / sizeof(ps1_entity) : s_group_count;
    if (!viewmodel && s_group_active && index < s_group_count &&
        entity->render_preset == PS1_RENDER_PRESET_FLOOR) {
        if (!s_group_record) return;
        s_group_primitives += primitives;
        if (index != s_group_last) return;
        s_group_record = 0;
        individual_packet_capture(ot, s_group_begin, next, end,
            &g_ps1_scene.entities[0], 0, s_group_primitives);
        if (s_static_fragments[0].ready) {
            s_world_ready = 0;
            if (!capture_world_entity_keys(s_group_count))
                static_group_invalidate();
        }
        return;
    }
    individual_packet_capture(ot, begin, next, end, entity, viewmodel, primitives);
}

static void capture_world_packets(uint32_t* ot, char** next_packet) {
    grandleon_packet_ranges ranges;
    unsigned i;
    if (s_world_replaying || !s_world_recording) return;
    s_world_recording = 0;
    s_world_ready = 0;
    /* Let projection and static fragments warm first. Allow for the
     * previous UI cost and the snapshot and link scan. */
    {
        const unsigned world_ticks = (uint16_t)((uint16_t)TIMER_VALUE(1) - s_world_render_started);
        const unsigned ui_budget = s_world_ui_ticks > 64u ? s_world_ui_ticks : 64u;
        if (world_ticks + ui_budget + 56u > 526u) return;
    }
    if (s_world_pending_start != grandleon_packet_arena ||
        *next_packet < s_world_pending_start ||
        *next_packet - s_world_pending_start > PACKET_BYTES_PER_FRAME)
        return;
    ranges.source_packets = ranges.target_packets = dma_address(s_world_pending_start);
    ranges.packet_bytes = (uint32_t)(*next_packet - s_world_pending_start);
    /* A nearly full arena may have stopped a draw at the packet boundary.
     * Do not retain a potentially partial world as a persistent template. */
    if (ranges.packet_bytes > PACKET_BYTES_PER_FRAME - PS1_UI_PACKET_RESERVE - 64u) return;
    ranges.source_ot = ranges.target_ot = dma_address(ot);
    ranges.ot_bytes = sizeof(s_ordering_table[0]);
    if (!grandleon_gpu_stream_valid((const uint32_t*)s_world_pending_start,
            ranges.packet_bytes / sizeof(uint32_t), &ranges)) return;
    s_world_head_count = 0;
    for (i = 0; i < ORDERING_TABLE_LENGTH; ++i) {
        const uint32_t empty = i ? ranges.source_ot + (i - 1u) * 4u : 0xffffffu;
        const uint32_t address = ot[i] & 0xffffffu;
        if (ot[i] == empty) continue;
        if (address != ot[i] || (address & 3u) || address < ranges.source_packets ||
            address - ranges.source_packets >= ranges.packet_bytes ||
            s_world_head_count == WORLD_CACHE_HEAD_CAPACITY) return;
        s_world_head_offsets[s_world_head_count] = (uint16_t)(address - ranges.source_packets);
        s_world_head_buckets[s_world_head_count++] = (uint16_t)i;
    }
    if (!world_entities_capture()) return;
    s_world_bytes = ranges.packet_bytes;
    s_world_ready = 1;
}

void grandleon_world_packet_cache_capture(uint32_t* ot, char** next_packet) {
    const ptrdiff_t remaining = grandleon_packet_arena + PACKET_BYTES_PER_FRAME
        - PS1_UI_PACKET_RESERVE - *next_packet;
    const uint32_t free_bytes = remaining > 0 ? (uint32_t)remaining : 0;
    if (free_bytes < s_world_free_min) s_world_free_min = free_bytes;
    if (free_bytes < 256u) ++s_world_near_limit_frames;
    capture_world_packets(ot, next_packet);
    s_world_ui_started = (uint16_t)TIMER_VALUE(1);
}

static void render_world_and_ui(uint32_t* ot, char** next_packet, const char* end) {
    const int scene_supported = s_scene_cache_supported && grandleon_game_static_packets_stable();
    preserve_combat_board(grandleon_game_combat_view_active());
    /* Moving actors invalidate a whole-world template. Static fragments have
     * independent exact entity/camera keys and can survive those movements. */
    /* The exact scenery prefix covers the immutable board on these stages.
     * Full snapshots would have to scan it again when a dynamic actor changes. */
    const int scenery_only = s_group_count && !g_ps1_scene.light_count &&
        g_ps1_scene.entities[0].mesh_enabled &&
        g_ps1_scene.entity_count > sizeof(s_world_entities) / sizeof(ps1_entity);
    const int supported = scene_supported && !scenery_only && grandleon_game_world_packets_stable();
    if (supported && s_world_ready && *next_packet == grandleon_packet_arena &&
        s_world_bytes <= (uint32_t)(end - *next_packet) && world_entities_match()) {
        /* The retained prefix and table always have the same addresses. Only
         * UI commands append beyond it. Restore the validated world heads;
         * previous conversation and menu commands are never retained. */
        for (unsigned i = 0; i < s_world_head_count; ++i)
            ot[s_world_head_buckets[i]] = dma_address(grandleon_packet_arena) + s_world_head_offsets[i];
        *next_packet += s_world_bytes;
        ++s_world_hits;
        s_world_replaying = 1;
        ps1_ui_render(ot, next_packet, end);
        s_world_ui_ticks = (uint16_t)((uint16_t)TIMER_VALUE(1) - s_world_ui_started);
        s_world_replaying = 0;
        return;
    }
    ++s_world_misses;
    s_world_ready = 0;
    s_world_recording = supported;
    s_world_pending_start = *next_packet;
    s_world_render_started = (uint16_t)TIMER_VALUE(1);
    static_packets_begin_frame(scene_supported);
    restore_combat_board();
    ps1_render_frame(ot, next_packet, end);
    s_world_ui_ticks = (uint16_t)((uint16_t)TIMER_VALUE(1) - s_world_ui_started);
}

void grandleon_platform_card_begin(void) {
    s_pad_sampling_paused = 1;
    StopPAD();
}

void grandleon_platform_card_end(void) {
    StartPAD();
    ChangeClearPAD(0);
    /* Keep the sampled button state across card I/O. Resetting it here makes
     * a held Confirm or direction look newly pressed after every save. */
    s_pad_sampling_paused = 0;
}

void grandleon_platform_load_stage(const char* disc_path) {
    if (!disc_path || !disc_path[0]) return;
    DrawSync(0);
    grandleon_audio_shutdown();
    grandleon_platform_card_begin();
    StopCallback();
    _96_remove();
    _96_init();
    LoadExec(disc_path, 0, 0);
    RestartCallback();
    grandleon_platform_card_end();
}

static void setup_display(void) {
    ResetGraph(0);
    SetDefDispEnv(&s_display[0], 0, 0, SCREEN_WIDTH, SCREEN_HEIGHT);
    SetDefDispEnv(&s_display[1], 0, SCREEN_HEIGHT, SCREEN_WIDTH, SCREEN_HEIGHT);
    SetDefDrawEnv(&s_draw[0], 0, SCREEN_HEIGHT, SCREEN_WIDTH, SCREEN_HEIGHT);
    SetDefDrawEnv(&s_draw[1], 0, 0, SCREEN_WIDTH, SCREEN_HEIGHT);
    setRGB0(&s_draw[0], g_ps1_scene.fog_r, g_ps1_scene.fog_g, g_ps1_scene.fog_b);
    setRGB0(&s_draw[1], g_ps1_scene.fog_r, g_ps1_scene.fog_g, g_ps1_scene.fog_b);
    s_draw[0].dtd = 1;
    s_draw[1].dtd = 1;
    s_draw[0].isbg = 1;
    s_draw[1].isbg = 1;
    ClearOTagR(s_ordering_table[0], ORDERING_TABLE_LENGTH);
    s_next_packet = grandleon_packet_arena;
    PutDispEnv(&s_display[0]);
    PutDrawEnv(&s_draw[0]);
    SetDispMask(1);
}

#if GRANDLEON_WATER_TEXTURE_INDEX
static uint32_t s_water_words[512];
static uint16_t s_water_clut[16];
static unsigned s_water_phase = 32u;
static void update_water_texture(uint32_t frame) {
    TIM_IMAGE tim;
    const unsigned phase = (frame / 4u) & 31u;
    const unsigned index = GRANDLEON_WATER_TEXTURE_INDEX;
    if (phase == s_water_phase || index > g_ps1_texture_count ||
        GetTimInfo(g_ps1_textures[index - 1u].tim, &tim) ||
        (tim.mode & 3u) != 0u || !tim.prect || !tim.paddr ||
        tim.prect->w != 32 || tim.prect->h != 32) return;
    grandleon_water_rows(s_water_words, (const uint32_t*)tim.paddr, phase);
    /* Called after retirement of the preceding command arena. Keep the
     * staging words alive until upload completes, then flush sampled texels. */
    LoadImage(tim.prect, s_water_words);
    /* Shimmer water crests AND mid-water ripple bands (32 bytes, zero
     * packet-cache invalidation) for lively sunlit river & shoreline motion. */
    if (tim.crect && tim.caddr && tim.crect->w == 16 && tim.crect->h == 1) {
        const uint16_t* src_clut = (const uint16_t*)tim.caddr;
        static const int8_t wave[8] = {0, 1, 2, 1, 0, -1, -2, -1};
        for (unsigned c = 0; c < 16u; ++c) {
            uint16_t entry = src_clut[c];
            if (c >= 7u && entry != 0u) {
                const int raw_delta = wave[(phase + (c * 3u)) & 7u];
                const int delta = c >= 11u ? raw_delta : (raw_delta >> 1);
                if (delta != 0) {
                    int r = (int)(entry & 31u) + delta;
                    int g = (int)((entry >> 5u) & 31u) + delta;
                    int b = (int)((entry >> 10u) & 31u) + (delta > 0 ? delta : (delta / 2));
                    if (r < 1) r = 1; else if (r > 31) r = 31;
                    if (g < 1) g = 1; else if (g > 31) g = 31;
                    if (b < 1) b = 1; else if (b > 31) b = 31;
                    entry = (uint16_t)((entry & 0x8000u) | ((uint16_t)b << 10u) | ((uint16_t)g << 5u) | (uint16_t)r);
                }
            }
            s_water_clut[c] = entry;
        }
        LoadImage(tim.crect, (const uint32_t*)s_water_clut);
    }
    DrawSync(0);
    DR_TPAGE flush;
    setlen(&flush, 1);
    flush.code[0] = 0x01000000u;
    DrawPrim((const uint32_t*)&flush);
    DrawSync(0);
    s_water_phase = phase;
}
#else
static void update_water_texture(uint32_t frame) { (void)frame; }
#endif

static void present(int snapshot_tick, int overview) {
    /* The previous overview can flip while this frame's packets are built.
     * Wait for it before touching the back buffer or publishing a new image. */
    while (s_frame_pending) VSync(0);
    const int back = s_buffer;
    int8_t shake_x = 0, shake_y = 0;
    grandleon_game_screen_shake(&shake_x, &shake_y);
    /* In PSn00bSDK, DRAWENV.ofs is relative to DRAWENV.clip (PutDrawEnv adds clip.x/y). */
    const int16_t target_ofs_x = (int16_t)shake_x;
    const int16_t target_ofs_y = (int16_t)shake_y;
    if (s_draw_buffer != back || s_draw[back].ofs[0] != target_ofs_x || s_draw[back].ofs[1] != target_ofs_y) {
        s_draw[back].ofs[0] = target_ofs_x;
        s_draw[back].ofs[1] = target_ofs_y;
        PutDrawEnv(&s_draw[back]);
        s_draw_buffer = back;
    }
    ps1_render_submit(
        s_ordering_table[0], s_draw[back].clip.x,
        s_draw[back].clip.y, SCREEN_WIDTH, SCREEN_HEIGHT, 0
    );
    DrawSync(0);
    s_gpu_ready_tick = (uint16_t)TIMER_VALUE(1);
    s_next_packet = grandleon_packet_arena;
    s_image_tick = snapshot_tick;
    s_pending_overview = overview;
    s_frame_pending = 1;
}

int main(void) {
    uint32_t frame = 0;
    uint32_t measured_frames = 0;
    uint32_t rendered_frames = 0;
    uint32_t scheduled_frames = 0;
    uint32_t deferred_frames = 0;
    uint32_t render_total = 0;
    uint32_t ready_total = 0;
    uint32_t missed_vblanks = 0;
    uint32_t first_missed_frame = 0;
    uint32_t last_missed_frame = 0;
    uint16_t render_max = 0;
    uint16_t ready_max = 0;
    uint16_t mutation_max = 0;
    uint32_t fps_window_start;
    uint32_t fps_frames = 0;
    int last_vblank;
    int next_update_vblank;
    int maximum_elapsed = 1;

    setup_display();
    ps1_render_init(SCREEN_WIDTH, SCREEN_HEIGHT);
    grandleon_textures_prepare();
    ps1_textures_init();
    InitPAD(s_pad_buffers[0], 34, s_pad_buffers[1], 34);
    StartPAD();
    ChangeClearPAD(0);
    VSyncCallback(sample_pad_and_present_overview);
    grandleon_game_log_boot(PACKET_BYTES_PER_FRAME);
    TIMER_CTRL(1) = 0x0100;
    TIMER_VALUE(1) = 0;
    last_vblank = VSync(-1);
    fps_window_start = (uint32_t)last_vblank;
    grandleon_game_set_fps(TARGET_RENDER_FPS);
    if (!grandleon_game_init()) {
        grandleon_game_log_boot(0);
    }
    s_scene_cache_supported = scene_cache_supported();
    if (s_scene_cache_supported) static_group_init();
    grandleon_audio_init();
    next_update_vblank = VSync(-1) + 1;
    s_last_present_vblank = next_update_vblank - 1;
    fps_window_start = (uint32_t)s_last_present_vblank;

    unsigned observed_overview_presentations = 0;
    for (;;) {
        int current_vblank = VSync(-1);
        int fresh_vblank = 0;
        if (current_vblank < next_update_vblank ||
            (s_frame_pending && !s_pending_overview && current_vblank - s_last_present_vblank >= 2)) {
            VSync(0);
            current_vblank = VSync(-1);
            fresh_vblank = 1;
        }
        int held_vblanks = 0;
        const unsigned overview_presentations = s_overview_presentations;
        if (overview_presentations != observed_overview_presentations) {
            fps_frames += overview_presentations - observed_overview_presentations;
            observed_overview_presentations = overview_presentations;
            held_vblanks = (int)s_overview_latest_hold;
        }
        if (fresh_vblank && s_frame_pending && !s_pending_overview &&
            current_vblank - s_last_present_vblank >= 2) {
            held_vblanks = current_vblank - s_last_present_vblank;
            s_buffer ^= 1;
            grandleon_display_flip((unsigned)s_buffer, 0);
            PutDrawEnv(&s_draw[s_buffer]);
            s_draw_buffer = s_buffer;
            SetDispMask(1);
            s_frame_pending = 0;
            s_last_present_vblank = current_vblank;
            s_overview_latest_hold = 0;
            ++fps_frames;
        }
        if (held_vblanks && frame >= 60) {
            if (held_vblanks > 2) {
                missed_vblanks += (uint32_t)(held_vblanks - 2);
                if (!first_missed_frame) first_missed_frame = frame;
                last_missed_frame = frame;
            }
            if (held_vblanks > maximum_elapsed) maximum_elapsed = held_vblanks;
        }
        ++next_update_vblank;
        const uint16_t frame_start = (uint16_t)TIMER_VALUE(1);
        uint16_t render_start;
        uint16_t render_ticks;
        uint16_t ready_ticks;
        uint16_t pressed[2] = {0, 0};
        int deferred;
        const int was_pending = s_frame_pending;
        const int allow_overlap = was_pending && s_pending_overview &&
            current_vblank > s_last_present_vblank;
        last_vblank = current_vblank;
        if ((uint32_t)current_vblank - fps_window_start >= 60u) {
            const uint32_t elapsed_vblanks =
                (uint32_t)current_vblank - fps_window_start;
            uint32_t measured_fps = fps_frames * 60u / elapsed_vblanks;
            if (measured_fps > 999u) measured_fps = 999u;
            grandleon_game_set_fps((uint16_t)measured_fps);
            fps_frames = 0;
            fps_window_start = (uint32_t)current_vblank;
        }

        take_pad_events(pressed);
        deferred = grandleon_runtime_update(pressed[0], pressed[1]);
        grandleon_audio_update();

        /* Catch up elapsed ticks before building. Once the camera sweep
         * ends, drain any pending image before making an interactive frame. */
        const int overview = grandleon_game_overview_active() ? 1 :
            grandleon_game_scroll_display() ? 4 : 0;
        const int render_due = (!was_pending || (overview != 0 && overview != 2 && allow_overlap)) &&
            next_update_vblank > current_vblank;

        if (deferred) {
            const uint16_t mutation_ticks =
                (uint16_t)((uint16_t)TIMER_VALUE(1) - frame_start);
            if (mutation_ticks > mutation_max) mutation_max = mutation_ticks;
            if (deferred > 1) {
                frame = 0;
                measured_frames = 0;
                rendered_frames = 0;
                scheduled_frames = 0;
                deferred_frames = 0;
                render_total = 0;
                ready_total = 0;
                missed_vblanks = 0;
                first_missed_frame = 0;
                last_missed_frame = 0;
                render_max = 0;
                ready_max = 0;
                mutation_max = 0;
                maximum_elapsed = 1;
                last_vblank = VSync(-1);
                next_update_vblank = last_vblank + 1;
                fps_frames = 0;
                fps_window_start = (uint32_t)last_vblank;
                continue;
            }
            ++frame;
            if (frame > 60) {
                ++measured_frames;
                if (render_due) ++deferred_frames;
                else ++scheduled_frames;
            }
            goto report_metrics;
        }

        if (!render_due || (!overview && s_frame_pending)) {
            ++frame;
            if (frame > 60) {
                ++measured_frames;
                if (render_due) ++deferred_frames;
                else ++scheduled_frames;
            }
            goto report_metrics;
        }

        render_start = (uint16_t)TIMER_VALUE(1);
        /* GPU DMA still reads the previous commands until completion. Retire
         * those reads before clearing the shared table or overwriting packets;
         * the front/back VRAM display buffers remain independent. */
        DrawSync(0);
        update_water_texture(frame);
        ClearOTagR(s_ordering_table[0], ORDERING_TABLE_LENGTH);
        render_world_and_ui(
            s_ordering_table[0], &s_next_packet,
            grandleon_packet_arena + PACKET_BYTES_PER_FRAME
        );
        render_ticks = (uint16_t)((uint16_t)TIMER_VALUE(1) - render_start);
        present(current_vblank, overview);
        ready_ticks = (uint16_t)(s_gpu_ready_tick - frame_start);
        ++frame;
        if (frame > 60) {
            render_total += render_ticks;
            ready_total += ready_ticks;
            if (render_ticks > render_max) render_max = render_ticks;
            if (ready_ticks > ready_max) ready_max = ready_ticks;
            ++measured_frames;
            ++rendered_frames;
        }

report_metrics:
        if (GRANDLEON_MIPSYNC_FRAME_TELEMETRY && measured_frames == 600) {
            unsigned fragment_bytes = 0, fragment_heads = 0;
            for (unsigned i = 0; i < static_fragment_count; ++i) {
                fragment_bytes += s_static_fragments[i].bytes;
                fragment_heads += s_static_fragments[i].head_count;
            }
            grandleon_game_log_world_packets(s_world_hits, s_world_misses, s_world_bytes);
            grandleon_game_log_static_packets(
                s_static_packet_hits, s_static_packet_misses,
                fragment_bytes, fragment_heads,
                s_static_packet_rejects, s_world_free_min, s_world_near_limit_frames);
            grandleon_game_log_metrics(
                measured_frames, rendered_frames, scheduled_frames,
                deferred_frames,
                render_total / rendered_frames, render_max,
                ready_total / rendered_frames, ready_max, mutation_max,
                missed_vblanks, maximum_elapsed,
                first_missed_frame, last_missed_frame
            );
            printf("MIPSYNC_COMBAT_BOARD saved=%u restored=%u rejected=%u\n",
                (unsigned)s_combat_board.saved, (unsigned)s_combat_board.restored,
                (unsigned)s_combat_board.rejected);
            /* Start a fresh update deadline after the probe's blocking output. */
            last_vblank = VSync(-1);
            next_update_vblank = last_vblank + 1;
        }
    }
}

