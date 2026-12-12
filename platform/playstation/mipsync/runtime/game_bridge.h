// SPDX-License-Identifier: MIT
#ifndef GRANDLEON_MIPSYNC_GAME_BRIDGE_H
#define GRANDLEON_MIPSYNC_GAME_BRIDGE_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

int grandleon_game_world_packets_stable(void);
int grandleon_platform_fast_held(unsigned players);
int grandleon_game_static_packets_stable(void);
int grandleon_game_combat_view_active(void);
void grandleon_game_screen_shake(int8_t* ox, int8_t* oy);
int grandleon_game_overview_active(void);
int grandleon_game_scroll_display(void);
void grandleon_world_packet_cache_capture(uint32_t* ot, char** next_packet);
void grandleon_game_log_world_packets(uint32_t hits, uint32_t misses, uint32_t bytes);
void grandleon_game_log_static_packets(uint32_t hits, uint32_t misses,
    uint32_t bytes, uint32_t heads, uint32_t rejects,
    uint32_t world_free_min, uint32_t world_near_limit_frames);
void ps1_ui_render(uint32_t* ot, char** next_packet, const char* packet_end);

enum grandleon_ui_mode {
    GRANDLEON_UI_BROWSE = 0,
    GRANDLEON_UI_MOVE,
    GRANDLEON_UI_ACTION,
    GRANDLEON_UI_ATTACK,
    GRANDLEON_UI_ABILITY,
    GRANDLEON_UI_TALK,
    GRANDLEON_UI_DEPLOYMENT,
    GRANDLEON_UI_RESULT,
    GRANDLEON_UI_OPPONENT,
    GRANDLEON_UI_COMPLETE,
    GRANDLEON_UI_PAUSE,
    GRANDLEON_UI_BATTLE_HELP,
    GRANDLEON_UI_BATTLE_SETTINGS,
    GRANDLEON_UI_BATTLE_MOMENT,
    GRANDLEON_UI_TITLE,
    GRANDLEON_UI_PLAYERS,
    GRANDLEON_UI_STORY,
    GRANDLEON_UI_OBJECTIVE,
    GRANDLEON_UI_AFTERMATH,
    GRANDLEON_UI_SAVE_ERROR,
    GRANDLEON_UI_TITLE_HELP,
    GRANDLEON_UI_TITLE_SETTINGS,
    GRANDLEON_UI_NAME,
    GRANDLEON_UI_STAGE_OVERVIEW,
    GRANDLEON_UI_PACK,
    GRANDLEON_UI_SHOP,
    GRANDLEON_UI_CONVERSATION,
    GRANDLEON_UI_STATISTICS,
    GRANDLEON_UI_COMPANY_DEPLOYMENT,
    GRANDLEON_UI_BATTLE_REWARDS,
    GRANDLEON_UI_SHARED_SUPPLIES,
    GRANDLEON_UI_RETRY,
    GRANDLEON_UI_MERCHANT,
    GRANDLEON_UI_BATTLE_JOURNAL_NOTICE
#ifdef GRANDLEON_MIPSYNC_HISTORY_TRIAL
    , GRANDLEON_UI_HISTORY
#endif
};
#ifdef GRANDLEON_MIPSYNC_HISTORY_TRIAL
enum { GRANDLEON_HISTORY_PAGE_ROWS = 3 };
enum grandleon_history_kind {
    GRANDLEON_HISTORY_STRIKE, GRANDLEON_HISTORY_RESTORED, GRANDLEON_HISTORY_MISS
};
typedef struct grandleon_history_row {
    const char* source;
    const char* target;
    int16_t amount;
    int16_t hp_change;
    uint8_t kind;
} grandleon_history_row;
int grandleon_game_history(unsigned row, grandleon_history_row* output);
#endif
const char* grandleon_game_reward_line(uint8_t index);
#ifdef GRANDLEON_MIPSYNC_SIGHT
uint8_t grandleon_game_overview_ink(unsigned column, unsigned row);
#endif
const char* grandleon_game_supply_text(uint16_t row, uint8_t field);
const char* grandleon_game_conversation_line(uint8_t index);
const char* grandleon_game_conversation_answer(uint8_t index);

enum grandleon_ui_text_id {
    GRANDLEON_TEXT_NEW_GAME = 0,
    GRANDLEON_TEXT_CONTINUE,
    GRANDLEON_TEXT_HELP,
    GRANDLEON_TEXT_SETTINGS,
    GRANDLEON_TEXT_ONE_PLAYER,
    GRANDLEON_TEXT_TWO_PLAYERS,
    GRANDLEON_TEXT_CLOSE_VIEW,
    GRANDLEON_TEXT_REDUCED_MOTION,
    GRANDLEON_TEXT_SHOW_FPS,
    GRANDLEON_TEXT_LANGUAGE,
    GRANDLEON_TEXT_MUSIC,
    GRANDLEON_TEXT_EFFECTS,
    GRANDLEON_TEXT_ON,
    GRANDLEON_TEXT_OFF,
    GRANDLEON_TEXT_BACK,
    GRANDLEON_TEXT_MENU,
    GRANDLEON_TEXT_RESUME,
    GRANDLEON_TEXT_OPPONENT_TURN,
    GRANDLEON_TEXT_CHARACTER_NAME,
    GRANDLEON_TEXT_CHOOSE_NAME,
    GRANDLEON_TEXT_REQUIRED,
    GRANDLEON_TEXT_TYPE_NAME,
    GRANDLEON_TEXT_ERASE,
    GRANDLEON_TEXT_KEEP,
    GRANDLEON_TEXT_SAVE,
    GRANDLEON_TEXT_MOVE_CURSOR,
    GRANDLEON_TEXT_CROSS_CONFIRM,
    GRANDLEON_TEXT_CIRCLE_BACK,
    GRANDLEON_TEXT_START_MENU,
    GRANDLEON_TEXT_COMBAT_PLAYBACK,
    GRANDLEON_TEXT_CROSS_CIRCLE_RETURN,
    GRANDLEON_TEXT_ENCOUNTER_CLEAR,
    GRANDLEON_TEXT_ATTACK,
    GRANDLEON_TEXT_WAIT,
    GRANDLEON_TEXT_ABILITY,
    GRANDLEON_TEXT_ITEM,
    GRANDLEON_TEXT_TALK,
    GRANDLEON_TEXT_ACTION,
    GRANDLEON_TEXT_MOVE,
    GRANDLEON_TEXT_HIT,
    GRANDLEON_TEXT_MEND,
    GRANDLEON_TEXT_COUNTER,
    GRANDLEON_TEXT_MISS,
    GRANDLEON_TEXT_RESTORED,
    GRANDLEON_TEXT_DAMAGE,
    GRANDLEON_TEXT_RETURN_TO_TITLE,
    GRANDLEON_TEXT_COMPANY_REGROUP,
    GRANDLEON_TEXT_MEMORY_CARD,
    GRANDLEON_TEXT_SAVE_UNAVAILABLE,
    GRANDLEON_TEXT_CAMPAIGN_TAGLINE,
    GRANDLEON_TEXT_DEPLOYMENT,
    GRANDLEON_TEXT_SELECT,
    GRANDLEON_TEXT_DEPLOY,
    GRANDLEON_TEXT_BEGIN,
    GRANDLEON_TEXT_COLLECTION,
    GRANDLEON_TEXT_SHOP, GRANDLEON_TEXT_PRICE, GRANDLEON_TEXT_STOCK,
    GRANDLEON_TEXT_READY, GRANDLEON_TEXT_SHOP_NAVIGATION, GRANDLEON_TEXT_BUY,
    GRANDLEON_TEXT_GIVE, GRANDLEON_TEXT_TAKE, GRANDLEON_TEXT_PACK, GRANDLEON_TEXT_ROLE_MODIFIER,
    GRANDLEON_TEXT_BOARD_ZOOM, GRANDLEON_TEXT_ZOOM_CLOSE, GRANDLEON_TEXT_ZOOM_NORMAL,
    GRANDLEON_TEXT_ZOOM_WIDE, GRANDLEON_TEXT_PIN_THREAT, GRANDLEON_TEXT_UNPIN_THREAT,
    GRANDLEON_TEXT_SCOUT, GRANDLEON_TEXT_RETRY, GRANDLEON_TEXT_ACCEPT_DEFEAT,
    GRANDLEON_TEXT_YOUR_TURN, GRANDLEON_TEXT_AREA_UNITS, GRANDLEON_TEXT_STEPS,
    GRANDLEON_TEXT_COST, GRANDLEON_TEXT_NO_TALK_TARGET
#ifdef GRANDLEON_WEAPON_CONDITION
    , GRANDLEON_TEXT_WEAPON_USES, GRANDLEON_TEXT_WEAPON_COUNTER
#endif
#ifdef GRANDLEON_MIPSYNC_HISTORY_TRIAL
    , GRANDLEON_TEXT_HISTORY, GRANDLEON_TEXT_NO_HISTORY, GRANDLEON_TEXT_HP_LOST
#endif
};

enum grandleon_board_zoom { GRANDLEON_ZOOM_CLOSE, GRANDLEON_ZOOM_NORMAL, GRANDLEON_ZOOM_WIDE };

typedef struct grandleon_ui_state {
    uint8_t mode;
    uint8_t merchant_can_buy;
    uint16_t menu_index;
    uint16_t menu_count;
    uint8_t ability_count;
    uint8_t ability_index;
    uint8_t hit_chance;
    uint8_t counter_chance;
    uint8_t counter;
    uint8_t close_combat;
    uint8_t combat_view_active;
    uint8_t local_player;
    uint8_t cursor_on_left;
    uint8_t camera_settled;
    uint8_t forecast_valid;
    uint8_t result_missed;
    uint8_t forecast_heals;
    int16_t actor_health;
    int16_t actor_maximum;
    int16_t actor_health_after;
    int16_t target_health;
    int16_t target_maximum;
    int16_t target_health_after;
    int16_t damage;
    int16_t counter_damage;
    int16_t restored;
    int16_t result_damage;
    int16_t result_counter_damage;
    const char* speaker;
    const char* headline;
    const char* body;
    uint8_t campaign_menu_index;
    uint8_t campaign_menu_count;
    uint8_t continue_available;
    uint8_t pause_menu_index;
    uint8_t settings_menu_index;
    uint8_t settings_menu_count;
    uint8_t reduced_motion;
    uint8_t show_fps;
    uint8_t music_volume;
    uint8_t effects_volume;
    uint16_t measured_fps;
    const char* language_code;
    const char* name_value;
    const char* name_default;
    uint8_t name_row;
    uint8_t name_column;
    uint8_t name_invalid;
    uint8_t name_limit;
    uint8_t has_more_text;
    uint16_t movement_tile_count;
    uint16_t threat_tile_count;
    uint8_t threat_hint; /* 0 hidden, 1 pin, 2 unpin */
    uint8_t dialogue_backdrop;
    uint16_t portrait_texture;
    uint8_t talking_phase;
    uint8_t deployment_selected;
    uint8_t collecting_loot;
    uint8_t shop_players, shop_focus;
    uint16_t shop_offers[2];
    uint64_t shop_members[2];
    uint8_t shop_confirming[2], shop_buy_selected[2], shop_ready[2];
    const char* statistic_labels[5];
    uint32_t statistic_values[5];
    uint8_t statistics_has_enemies;
    uint16_t deployment_row, deployment_count, deployment_fielded, deployment_limit;
    uint8_t deployment_can_begin;
    int16_t role_damage, counter_role_damage;
    uint8_t board_zoom;
    uint8_t overview_width, overview_height, overview_players;
    int16_t overview_start_x[2], overview_start_z[2];
    uint8_t scouting;
    uint8_t retry_votes;
    const char* initiative; /* Decoded Latin-1, like wrapped rows. */
    const char* inspector;
    int16_t inspector_x, inspector_y;
    uint16_t route_count;
    uint16_t area_tile_count;
    uint8_t area_target_count;
    uint8_t inspector_kind, turn_banner, motion_tick;
    uint16_t legal_tile_count;
    uint8_t route_cost, item_preview;
    uint8_t wear_kind;
    int8_t combat_pan_x;
    uint16_t weapon_uses, counter_uses;
    const char* toast;
    int8_t yaw_step;
    int16_t sky_parallax_x;
    uint8_t card_present, story_line, story_count;
    uint8_t board_width, board_height;
    const char* combat_callout;
    uint8_t can_undo;
    uint8_t inspector_move_cost;
    int8_t inspector_elev;
    uint8_t danger_all;
} grandleon_ui_state;

typedef struct grandleon_health_preview {
    int16_t health, maximum, after;
} grandleon_health_preview;

typedef struct grandleon_close_fighter {
    const char* name;
    grandleon_health_preview hp;
    int8_t impact_age;
    unsigned portrait_texture;
} grandleon_close_fighter;

enum grandleon_projectile { GRANDLEON_PROJECTILE_NONE, GRANDLEON_PROJECTILE_ARROW,
                           GRANDLEON_PROJECTILE_MAGIC, GRANDLEON_PROJECTILE_HEAL };

typedef struct grandleon_battle_impact {
    int32_t from[3], to[3];
    int16_t health, maximum, before, amount;
    int8_t age;
    uint8_t missed, projectile;
    uint8_t style, element, high_impact;
} grandleon_battle_impact;

typedef struct grandleon_board_unit_marker {
    int32_t foot[3];
    int32_t head[3];
    int16_t health;
    int16_t maximum;
    uint8_t team; /* 0=P1, 1=P2, 2=enemy */
    uint8_t acted;
} grandleon_board_unit_marker;

unsigned grandleon_game_board_units(grandleon_board_unit_marker* out, unsigned capacity);

enum grandleon_action_kind {
    GRANDLEON_ACTION_ATTACK = 0,
    GRANDLEON_ACTION_ABILITY,
    GRANDLEON_ACTION_ITEM,
    GRANDLEON_ACTION_TALK,
    GRANDLEON_ACTION_WAIT,
    GRANDLEON_ACTION_EQUIPMENT
};

int grandleon_game_init(void);
/* 1 defers rendering for a rules mutation; 2 begins a fresh gameplay timing window. */
int grandleon_game_update(
    uint16_t player_one_buttons, uint16_t player_two_buttons
);
int grandleon_game_focus_point(uint8_t index, int32_t* x, int32_t* y, int32_t* z);
int grandleon_game_battle_impact(grandleon_battle_impact* impact);
int grandleon_game_close_fighter(uint8_t side, grandleon_close_fighter* fighter);
uint8_t grandleon_game_movement_edges(uint16_t index);
int grandleon_game_movement_tile(uint16_t index, int32_t* x, int32_t* y, int32_t* z);
int grandleon_game_route_point(uint16_t index, int32_t* x, int32_t* y, int32_t* z);
int grandleon_game_legal_tile(uint16_t index, int32_t* x, int32_t* y, int32_t* z);
uint8_t grandleon_game_area_tile(uint16_t index, int32_t* x, int32_t* y, int32_t* z);
int grandleon_game_area_target(uint8_t index, int32_t point[3], grandleon_health_preview* hp);
uint8_t grandleon_game_threat_edges(uint16_t index);
int grandleon_game_threat_tile(uint16_t index, int32_t* x, int32_t* y, int32_t* z);
uint16_t grandleon_game_ground_count(void);
int grandleon_game_ground_tile(uint16_t index, int32_t* x, int32_t* y, int32_t* z);
#ifdef GRANDLEON_MIPSYNC_MERCHANT
int grandleon_game_merchant_tile(int32_t* x, int32_t* y, int32_t* z);
const char* grandleon_game_merchant_line(uint8_t field);
#endif
uint16_t grandleon_game_glint_count(void);
int grandleon_game_glint_tile(uint16_t index, int32_t* x, int32_t* y, int32_t* z);
const char* grandleon_game_discovery_notice(void);
const char* grandleon_game_discovery_heading(void);
const char* grandleon_game_discovery_pack_full(void);
uint16_t grandleon_game_map_controller(uint16_t pressed);
void grandleon_game_ui_state(grandleon_ui_state* output);
const char* grandleon_game_text(uint8_t text_id);
uint8_t grandleon_game_action_kind(uint16_t index);
const char* grandleon_game_action_label(uint16_t index);
const char* grandleon_game_pack_heading(void);
const char* grandleon_game_pack_incoming(void);
const char* grandleon_game_gold(void);
/* Offer fields: 0 name, 1 price, 2 remaining stock. */
const char* grandleon_game_shop_offer(uint16_t index, uint8_t field);
/* Zero-based player; fields: 0 hero, 1 capacity, 2 selection/status. */
const char* grandleon_game_shop_player(uint8_t player, uint8_t field);
const char* grandleon_game_deployment_member(uint16_t index);
const char* grandleon_game_name_key(uint8_t row, uint8_t column);
void grandleon_game_set_fps(uint16_t fps);
void grandleon_game_log_boot(unsigned int packet_bytes);
void grandleon_platform_card_begin(void);
void grandleon_platform_card_end(void);
void grandleon_platform_load_stage(const char* disc_path);
void grandleon_game_log_metrics(
    uint32_t frames, uint32_t rendered_frames, uint32_t scheduled_frames,
    uint32_t deferred_frames,
    uint32_t render_average, uint16_t render_maximum,
    uint32_t ready_average, uint16_t ready_maximum,
    uint16_t mutation_maximum, uint32_t missed_vblanks, int maximum_elapsed,
    uint32_t first_missed_frame, uint32_t last_missed_frame
);
#ifdef __cplusplus
}
#endif
#endif
