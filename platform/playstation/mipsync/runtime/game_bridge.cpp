// SPDX-License-Identifier: MIT
#include "game_bridge.h"
#include "text_paging.h"
#include "grandleon_audio.h"

#include "generated/grandleon_scene.h"
#include "generated/grandleon_simulation.hpp"
extern "C" {
#include "runtime/textures.h"
#include "generated/audio_data.h"
}

#include <grandleon/campaign/graph.hpp>
#include <grandleon/campaign/outcome.hpp>
#include <grandleon/campaign/save.hpp>
#include <grandleon/core/currency.hpp>
#include <grandleon/campaign_runtime/character_rules.hpp>
#include <grandleon/campaign_runtime/battle_experience.hpp>
#include <grandleon/campaign_runtime/event_consequences.hpp>
#include <grandleon/campaign_runtime/inventory_consequences.hpp>
#include <grandleon/client/console_initiative.hpp>
#include <grandleon/client/console_localization.hpp>
#include <grandleon/client/console_name_editor.hpp>
#include <grandleon/client/enemy_threat_preview.hpp>
#include <grandleon/client/member_name_tokens.hpp>
#include <grandleon/client/merchant_journal.hpp>
#include <grandleon/client/shop_controller.hpp>
#include <grandleon/client/shared_supplies.hpp>
#ifdef GRANDLEON_MIPSYNC_SIGHT
#include <grandleon/client/battle_sight.hpp>
#endif
#include <grandleon/campaign_runtime/shop.hpp>
#include <grandleon/campaign_runtime/statistics.hpp>
#include <grandleon/simulation/encounter.hpp>
#include <grandleon/simulation/carried_inventory.hpp>
#include <grandleon/view/combat_vfx.hpp>
#include <grandleon/storage/byte_window_storage.hpp>
#include <grandleon/tactics/policy.hpp>
#include <grandleon/view/motion.hpp>
#include <grandleon/view/ambient_motion.hpp>
#include <grandleon/view/conversation_menu.hpp>
#include <grandleon/view/stage_overview.hpp>
#include "psx_card.h"
#include "psx_runtime.h"
#include <algorithm>
#include <array>
#include <memory>
#ifdef GRANDLEON_MIPSYNC_BATTLE_JOURNAL
#include <bitset>
#endif
#include <cstdint>
#include <new>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace sim = grandleon::simulation;
namespace tac = grandleon::tactics;
namespace psx = grandleon::playstation;
namespace camp = grandleon::campaign;
namespace character = grandleon::campaign_runtime;
namespace storage = grandleon::storage;
namespace card = grandleon::playstation::card;
namespace view = grandleon::view;
namespace console = grandleon::client::console_localization;
namespace client = grandleon::client;

namespace {

enum class InputMode : std::uint8_t {
    browse, move, action, attack, ability, talk, deployment, pause, help,
    settings, pack
#ifdef GRANDLEON_MIPSYNC_MERCHANT
    , merchant
#endif
#ifdef GRANDLEON_MIPSYNC_HISTORY_TRIAL
    , history
#endif
};
enum class CampaignMode : std::uint8_t {
    title, players, name, prologue, objective, battle, aftermath, save_error,
    help, settings, shop, statistics, company_deployment, battle_rewards, shared_supplies
};

struct DeploymentChoice final {
    camp::PersistentEntityId member;
    unsigned player;
    bool fielded;
    bool required;
};

std::vector<DeploymentChoice> s_deployment_company;
std::size_t s_deployment_row{};
std::string s_deployment_label;
std::vector<character::ExperienceReward> s_battle_rewards;
std::size_t s_battle_reward_offset{};
constexpr std::size_t reward_page_size = 5U;
client::SharedSupplies s_shared_supplies;

// Each executable carries both player variants of a single authored map.
constexpr unsigned maximum_board_cells = GRANDLEON_BOARD_CELL_CAPACITY;
// Ten 60 Hz ticks became only five distinct pictures after the renderer moved
// to 30 fps.  Give the PS1 ten presented frames per tile so the two authored
// footfall poses, facing change and arc read as a walk rather than a teleport.
constexpr unsigned board_slide_frames_per_tile =
    static_cast<unsigned>(view::slide_frames_per_tile * 2);

struct BoardMotion final {
    sim::UnitId unit{};
    sim::Position from{};
    sim::Position to{};
    // Every step costs at least one and the simulation's allowance is a byte.
    std::array<sim::Position, std::min(maximum_board_cells, 255U)> route{};
    unsigned route_count{};
    std::uint8_t route_cost{};
    unsigned frame{};
    unsigned total_frames{};
    bool facing_left{};
    bool reveals_terrain{};
    bool active{};
};

struct BattleMomentState final {
    std::vector<std::uint64_t> dialogue_ids;
    std::size_t dialogue_index{};
    std::size_t line_index{};
    std::size_t page_offset{};
    bool active{};
};

enum class ActionKind : std::uint8_t {
    attack, ability, item, talk, wait, pack, pick_up, drop, exchange, leave, finish_collection
#ifdef GRANDLEON_WEAPON_CONDITION
    , weapon_menu, ground_menu, next_page
#endif
#ifdef GRANDLEON_MIPSYNC_MERCHANT
    , merchant
#endif
};

struct ActionChoice final {
    ActionKind kind{ActionKind::wait};
    sim::ContentId content{};
    grandleon::core::ContentCategory category{grandleon::core::ContentCategory::item};
    std::uint64_t ground_item{};
    std::uint16_t quantity{1};
#ifdef GRANDLEON_WEAPON_CONDITION
    std::uint64_t copy{};
    std::uint16_t uses{};
    std::uint16_t number{};
#endif
};

struct ActionMenu final {
    std::vector<ActionChoice> choices;
    unsigned count{};

    void append(ActionKind kind, sim::ContentId content = 0U,
                grandleon::core::ContentCategory category = grandleon::core::ContentCategory::item,
                std::uint64_t ground = 0, std::uint16_t quantity = 1) {
        choices.push_back({kind, content, category, ground, quantity});
        ++count;
    }
#ifdef GRANDLEON_WEAPON_CONDITION
    void append_copy(ActionKind kind, const sim::CarriedStack& stack, std::uint64_t ground,
                     std::uint64_t copy, std::uint16_t uses, std::uint16_t number) {
        choices.push_back({kind, stack.content_id, stack.category, ground, stack.quantity, copy, uses, number});
        ++count;
    }
#endif
};

// The renderer reads several rows after capturing the UI state. Build their
// choices once from that snapshot so labels, counts and row kinds agree.
ActionMenu s_panel_actions;

std::vector<sim::Event> s_battle_events;
sim::Event s_discovery{};
std::uint32_t s_discovery_tick{};
sim::Encounter::CreateResult* s_created{};
sim::EncounterSnapshot s_snapshot{};
#ifdef GRANDLEON_MIPSYNC_SIGHT
client::BattleSight s_battle_sight{{}};
std::vector<std::uint8_t> s_sight_seed;
std::optional<sim::UnitSnapshot> s_public_fighters[2];
bool s_public_defeated[2]{};
#endif
sim::UnitId s_selected{};
std::vector<sim::Position> s_movement_tiles;
std::vector<std::uint8_t> s_movement_edges;
sim::UnitId s_movement_tiles_unit{};
client::EnemyThreatPreview s_threat;
client::ConsoleInitiativeLine s_initiative{};
unsigned s_initiative_language{};
bool s_initiative_dirty{true};
std::vector<std::uint8_t> s_threat_edges;
sim::Position s_cursor{};
sim::Position s_player_cursors[2]{};
unsigned s_focus_player{};
std::uint32_t s_ambient_ticks{};
InputMode s_mode{InputMode::browse};
unsigned s_menu_index{};
std::uint64_t s_pack_ground{};
#ifdef GRANDLEON_WEAPON_CONDITION
bool s_pack_weapons{};
bool s_pack_ground_list{};
unsigned s_pack_page{};
std::uint64_t s_attack_copy{};
constexpr unsigned pack_page_size = 6;
#endif
sim::ContentId s_attack_weapon{};
unsigned s_pause_menu_index{};
unsigned s_pause_player{};
bool s_quick_help{};
const char* s_toast{};
unsigned s_toast_until{};
#ifdef GRANDLEON_MIPSYNC_HISTORY_TRIAL
struct HistoryEntry {
    std::uint16_t source, target;
    std::int16_t amount, hp_change;
    std::uint8_t kind;
};
constexpr unsigned history_capacity = 16;
HistoryEntry s_history[history_capacity]{};
std::uint8_t s_history_next{}, s_history_count{}, s_history_offset{};
constexpr unsigned pause_rows = 4;
#else
constexpr unsigned pause_rows = 3;
#endif
unsigned s_settings_menu_index{};
unsigned s_board_zoom{GRANDLEON_ZOOM_NORMAL};
int s_camera_yaw_step{0};
std::int32_t s_camera_yaw_q16{0};
unsigned s_music_volume{45U};
unsigned s_effects_volume{75U};
unsigned s_language_index{};
unsigned s_ai_delay{};
bool s_ai_active{};
std::uint32_t s_turn_banner_tick{};
enum class TurnBanner : std::uint8_t { inactive, pending, visible };
TurnBanner s_turn_banner{};
bool s_scouting{};
std::optional<sim::Encounter> s_battle_opening;
std::uint8_t s_retry_votes{};
bool s_retry_prompt{};
bool s_close_combat_enabled{grandleon_generated_battle_closeups};
bool s_close_combat_overridden{};
bool s_reduced_motion{};
view::ConsoleDisplayOptions s_display_options{};
std::uint16_t s_measured_fps{30U};
unsigned s_result_frames{};
unsigned s_result_duration{};
unsigned s_hit_stop{};
unsigned s_attack_sound_cue{GRANDLEON_SOUND_BLADE};
unsigned s_counter_sound_cue{GRANDLEON_SOUND_BLADE};
const char* s_combat_canonical_name{};
bool s_counter_missed{};
bool s_result_combat_audio{};
unsigned s_camera_return_frames{};
bool s_static_camera_at_target{};
bool s_horizontal_pan_input{};
bool s_scroll_plane_stable{};
sim::UnitId s_combat_attacker{};
sim::UnitId s_combat_target{};
sim::Position s_combat_attacker_position{};
sim::Position s_combat_target_position{};
bool s_combat_counter{};
bool s_last_result_missed{};
bool s_last_result_restored{};
bool s_primary_impact{};
bool s_result_close_combat{};
const char* s_combat_callout{};
std::int16_t s_combat_health_before[2]{};
std::int16_t s_last_result_damage{};
std::int16_t s_last_result_counter_damage{};
unsigned s_select_count{};
unsigned s_move_count{};
unsigned s_wait_count{};
unsigned s_attack_count{};
unsigned s_ability_count{};
unsigned s_player_attack_count{};
unsigned s_player_ability_count{};
unsigned s_player_item_count{};
unsigned s_player_talk_count{};
unsigned s_ai_command_count{};
std::int32_t s_camera_min_x{};
std::int32_t s_camera_max_x{};
std::int32_t s_camera_min_z{};
std::int32_t s_camera_max_z{};
std::int32_t s_map_width{};
std::int32_t s_map_height{};
unsigned s_active_terrain_chunks{};
bool s_unit_on_board[64]{};
bool s_unit_visible[64]{};
bool s_unit_facing_left[64]{};
bool s_unit_acted[64]{};
std::int8_t s_combat_pan_x{};
bool s_visibility_revealed[GRANDLEON_VISIBILITY_FLAGS]{};
std::array<std::uint8_t, maximum_board_cells> s_area_mask{};
BoardMotion s_motion{};
struct AbilityAreaPreview {
    struct Target {
        sim::Position tile;
        grandleon_health_preview hp;
        sim::UnitId unit{};
        sim::EventType effect{};
        std::int16_t amount{};
    };
    std::vector<sim::Position> boundary;
    // Forecasts and committed impacts never display together.
    std::vector<Target> targets;
    sim::UnitId actor{};
    sim::ContentId ability{};
    sim::Position centre{};
    unsigned next_impact{};
};
AbilityAreaPreview s_ability_area{};
struct LegalTiles {
    std::vector<sim::Position> tiles;
    sim::UnitId unit{};
    sim::ContentId content{};
    InputMode mode{InputMode::browse};
    unsigned seat{};
#ifdef GRANDLEON_WEAPON_CONDITION
    std::uint64_t copy{};
#endif
};
LegalTiles s_legal{};
BattleMomentState s_battle_moment{};
view::ConversationMenu s_conversation;
sim::UnitId s_conversation_target{};
std::string s_conversation_speaker;
sim::ContentId s_action_content{};
unsigned s_camera_settle_frames{};
bool s_scroll_scenery_active{};
constexpr unsigned baked_pan_linger_ticks = 16;
unsigned s_baked_pan_ticks{};
bool s_baked_camera_handoff{};
struct SceneryView final {
    int x{}, z{};
    unsigned page{};
    bool close_combat{}, reduced_scenery{}, overview{}, valid{};
};
SceneryView s_scenery_view;
view::StageOverview s_stage_overview{};
bool s_overview_snap_home{};
struct BoardCameraFocus final {
    std::int32_t x{}, z{};
    bool positioned{};
};
BoardCameraFocus s_board_camera_focus;
CampaignMode s_campaign_mode{CampaignMode::battle};
client::CompanyManagement s_shop_company;
client::shop::Controller s_shop_controller;
std::uint8_t s_shop_focus{};
unsigned s_campaign_menu_index{};
unsigned s_local_players{1};
std::vector<std::uint64_t> s_pending_player_names;
std::uint64_t s_name_member{};
std::optional<client::ConsoleNameEditor> s_name_editor;
CampaignMode s_name_return_mode{CampaignMode::prologue};
bool s_name_route_after{};
std::array<char, 192U> s_ui_headline{};
std::vector<char> s_story_body;
std::vector<char> s_battle_body;
std::size_t s_story_page_offset{};
std::size_t s_story_line_index{};
std::uint64_t s_story_line_node{};
CampaignMode s_story_line_mode{CampaignMode::title};
unsigned s_story_line_language{};
std::array<char, 192U> s_ui_speaker{};
CampaignMode s_story_page_mode{CampaignMode::title};
std::uint64_t s_story_page_node{};
unsigned s_story_page_language{};
std::uint64_t s_logged_member_text_node{};
bool s_continue_available{};
bool s_card_available{};
bool s_campaign_completion_handled{};
bool s_campaign_victory{true};
camp::CampaignSave s_campaign_save{};
camp::CampaignGraph s_campaign_graph{};
std::unique_ptr<card::MemoryCardWindow> s_card;
std::optional<storage::ByteWindowSlotStorage> s_device;
#ifdef GRANDLEON_MIPSYNC_BATTLE_JOURNAL
std::optional<client::CampaignBattleJournal> s_battle_journal;
std::optional<client::JournaledBattle> s_journaled_battle;
std::uint64_t s_battle_journal_generation{};
sim::CommandError s_battle_journal_error{};
bool s_merchant_purchased{};
bool s_battle_defeat_accepted{};
std::size_t s_battle_deployment_events{};
#endif

constexpr char campaign_slot[] = "campaign";
constexpr char settings_slot[] = "settings";

constexpr std::uint16_t pad_start = 1U << 3U;
constexpr std::uint16_t pad_select = 1U;
constexpr std::uint16_t pad_up = 1U << 4U;
constexpr std::uint16_t pad_right = 1U << 5U;
constexpr std::uint16_t pad_down = 1U << 6U;
constexpr std::uint16_t pad_left = 1U << 7U;
constexpr std::uint16_t pad_directions = pad_left | pad_right | pad_up | pad_down;
constexpr std::uint16_t pad_l2 = 1U << 8U;
constexpr std::uint16_t pad_r2 = 1U << 9U;
constexpr std::uint16_t pad_l1 = 1U << 10U;
constexpr std::uint16_t pad_r1 = 1U << 11U;
constexpr std::uint16_t pad_triangle = 1U << 12U;
constexpr std::uint16_t pad_circle = 1U << 13U;
constexpr std::uint16_t pad_cross = 1U << 14U;
constexpr std::uint16_t pad_square = 1U << 15U;

void toast(const char* message) {
    s_toast = message;
    s_toast_until = s_ambient_ticks + 60U;
}
constexpr unsigned close_combat_frames = 120;
constexpr unsigned result_only_frames = 50;
constexpr unsigned secondary_impact_frames = 20;

const char* game_language() {
    return grandleon_generated_language_code(s_language_index);
}

const char* ui(console::Message message) {
    return console::text(game_language(), message);
}

unsigned settings_menu_count() {
    return grandleon_generated_language_count() > 1U ? 7U : 6U;
}

unsigned board_zoom() {
    return s_board_zoom == GRANDLEON_ZOOM_WIDE && s_campaign_mode == CampaignMode::battle &&
        !g_grandleon_camera_wide_available ? GRANDLEON_ZOOM_NORMAL : s_board_zoom;
}

camp::DefinitionRef content_ref(
    grandleon::core::ContentCategory category, std::uint64_t stable_id
) {
    camp::DefinitionRef result{};
    for (unsigned i = 0; i < 16; ++i) {
        result.package_id[i] = grandleon_generated_game_id[i];
    }
    result.category = category;
    result.stable_id = stable_id;
    return result;
}

camp::DefinitionRef keyed_ref(
    grandleon::core::ContentCategory category, const char* key
) {
    return content_ref(category, grandleon::core::stable_content_id_v1(key));
}

camp::CampaignGraph make_campaign_graph() {
    return grandleon_generated_campaign_graph();
}

camp::CampaignOutcomeBatch outcome_batch(
    const char* source, std::vector<camp::CampaignOutcomeOperation> operations
) {
    camp::OutcomeSource provenance;
    provenance.encounter = keyed_ref(
        grandleon::core::ContentCategory::encounter, source
    );
    provenance.battle_hash = s_created && *s_created
        ? s_created->encounter.canonical_hash() : 1U;
    provenance.sequence = s_campaign_save.state.progress.history.size() + 1U;
    return camp::make_outcome_batch(provenance, std::move(operations));
}

camp::OutcomeSource outcome_source(std::uint64_t source_id) {
    camp::OutcomeSource provenance;
    provenance.encounter = content_ref(
        grandleon::core::ContentCategory::encounter, source_id
    );
    provenance.battle_hash = s_created && *s_created
        ? s_created->encounter.canonical_hash() : 1U;
    provenance.sequence = s_campaign_save.state.progress.history.size() + 1U;
    return provenance;
}

camp::CampaignOutcomeBatch outcome_batch(
    std::uint64_t source_id,
    std::vector<camp::CampaignOutcomeOperation> operations
) {
    return camp::make_outcome_batch(outcome_source(source_id), std::move(operations));
}

bool save_display_settings() {
    if (!s_card_available || !s_device) return false;
    const std::string_view language = game_language();
    std::vector<std::uint8_t> bytes{
        'G', 'S', 5U,
        static_cast<std::uint8_t>(
            (s_close_combat_enabled ? 1U : 0U) |
            (s_reduced_motion ? 2U : 0U) |
            (s_display_options.show_fps ? 4U : 0U) |
            (s_close_combat_overridden ? 8U : 0U)
        ),
        static_cast<std::uint8_t>(language.size()),
    };
    bytes.insert(bytes.end(), language.begin(), language.end());
    bytes.push_back(static_cast<std::uint8_t>(s_music_volume));
    bytes.push_back(static_cast<std::uint8_t>(s_effects_volume));
    bytes.push_back(static_cast<std::uint8_t>(s_board_zoom));
    grandleon_platform_card_begin();
    const storage::StorageError result = s_device->write(settings_slot, bytes);
    grandleon_platform_card_end();
    return result == storage::StorageError::none;
}

void load_display_settings() {
    if (!s_device || !s_device->contains(settings_slot)) return;
    const storage::StorageRead stored = s_device->read(settings_slot);
    if (!stored || stored.bytes.size() < 4U || stored.bytes[0] != 'G' ||
        stored.bytes[1] != 'S' ||
        (stored.bytes[2] < 1U || stored.bytes[2] > 5U)) {
        return;
    }
    if (stored.bytes[2] == 1U && stored.bytes.size() != 4U) return;
    if (stored.bytes[2] >= 2U) {
        const unsigned tail_size = stored.bytes[2] >= 4U ? 3U : stored.bytes[2] == 3U ? 2U : 0U;
        if (stored.bytes.size() < 5U ||
            stored.bytes.size() != 5U + stored.bytes[4] + tail_size) {
            return;
        }
        const std::string_view selected(
            reinterpret_cast<const char*>(stored.bytes.data() + 5U),
            stored.bytes[4]
        );
        for (unsigned index = 0U;
             index < grandleon_generated_language_count(); ++index) {
            if (selected == grandleon_generated_language_code(index)) {
                s_language_index = index;
                break;
            }
        }
    }
    s_close_combat_overridden = stored.bytes[2] < 5U || (stored.bytes[3] & 8U);
    if (s_close_combat_overridden) s_close_combat_enabled = (stored.bytes[3] & 1U) != 0U;
    s_reduced_motion = (stored.bytes[3] & 2U) != 0U;
    s_display_options.show_fps = (stored.bytes[3] & 4U) != 0U;
    if (stored.bytes[2] >= 3U) {
        s_music_volume = std::min<unsigned>(100U, stored.bytes[5U + stored.bytes[4]]);
        s_effects_volume = std::min<unsigned>(100U, stored.bytes[6U + stored.bytes[4]]);
    }
    if (stored.bytes[2] >= 4U && stored.bytes.back() <= GRANDLEON_ZOOM_WIDE) {
        s_board_zoom = stored.bytes.back();
    }
    grandleon_audio_set_volumes(s_music_volume, s_effects_volume);
    psx::Line().text("MIPSYNC_SETTINGS_LOAD close=")
        .decimal(s_close_combat_enabled ? 1U : 0U).text(" reduced=")
        .decimal(s_reduced_motion ? 1U : 0U).text(" fps=")
        .decimal(s_display_options.show_fps ? 1U : 0U).text(" language=")
        .text(game_language()).text(" music=").decimal(s_music_volume)
        .text(" effects=").decimal(s_effects_volume).text(" zoom=").decimal(s_board_zoom).flush();
}

void toggle_setting(unsigned row, int direction = 1) {
    if (row + 1U == settings_menu_count()) {
        const unsigned count = s_campaign_mode == CampaignMode::battle &&
            !g_grandleon_camera_wide_available ? 2U : 3U;
        s_board_zoom = (board_zoom() + (direction > 0 ? 1U : count - 1U)) % count;
        s_board_camera_focus.positioned = false;
        s_scenery_view.valid = false;
        s_camera_settle_frames = 0U;
        const bool saved = save_display_settings();
        psx::Line().text("MIPSYNC_SETTING name=zoom value=").decimal(s_board_zoom)
            .text(" saved=").decimal(saved ? 1U : 0U).flush();
        return;
    }
    const char* name = "close";
    bool value = false;
    if (row == 0U) {
        s_close_combat_enabled = !s_close_combat_enabled;
        s_close_combat_overridden = true;
        value = s_close_combat_enabled;
    } else if (row == 1U) {
        s_display_options.toggle_fps();
        value = s_display_options.show_fps;
        name = "fps";
    } else if (row == 2U || row == 3U) {
        unsigned& volume = row == 2U ? s_music_volume : s_effects_volume;
        volume = static_cast<unsigned>(std::clamp(static_cast<int>(volume) + direction * 5, 0, 100));
        grandleon_audio_set_volumes(s_music_volume, s_effects_volume);
        const bool saved = save_display_settings();
        psx::Line().text("MIPSYNC_SETTING name=").text(row == 2U ? "music" : "effects")
            .text(" value=").decimal(volume).text(" saved=").decimal(saved ? 1U : 0U).flush();
        return;
    } else if (row + 2U == settings_menu_count()) {
        s_reduced_motion = !s_reduced_motion;
        value = s_reduced_motion;
        name = "reduced_motion";
    } else {
        const unsigned count = grandleon_generated_language_count();
        if (count > 1U) s_language_index = (s_language_index + 1U) % count;
        name = "language";
        value = true;
    }
    const bool saved = save_display_settings();
    psx::Line().text("MIPSYNC_SETTING name=").text(name).text(" value=")
        .decimal(value ? 1U : 0U).text(" saved=")
        .decimal(saved ? 1U : 0U).text(" language=")
        .text(game_language()).flush();
}

void adjust_settings_menu(std::uint16_t pressed) {
    const unsigned count = settings_menu_count();
    if (pressed & pad_up) s_settings_menu_index = (s_settings_menu_index + count - 1U) % count;
    if (pressed & pad_down) s_settings_menu_index = (s_settings_menu_index + 1U) % count;
    if (pressed & pad_cross) toggle_setting(s_settings_menu_index);
    else if ((s_settings_menu_index == 2U || s_settings_menu_index == 3U ||
              s_settings_menu_index + 1U == count) && (pressed & (pad_left | pad_right))) {
        toggle_setting(s_settings_menu_index, (pressed & pad_left) ? -1 : 1);
    }
}

storage::StorageError write_campaign_bytes(const std::vector<std::uint8_t>& bytes) {
    if (!s_card_available || !s_device) return storage::StorageError::unavailable;
    grandleon_platform_card_begin();
    const storage::StorageError result = s_device->write(campaign_slot, bytes);
    grandleon_platform_card_end();
    if (result == storage::StorageError::none) toast("SAVED");
    psx::Line().text("MIPSYNC_CAMPAIGN_SAVE bytes=")
        .decimal(static_cast<unsigned>(bytes.size())).text(" status=")
        .decimal(static_cast<unsigned>(result)).flush();
    return result;
}

bool save_campaign() {
    if (!s_card_available || !s_device) return false;
    return write_campaign_bytes(camp::save_campaign(s_campaign_save)) == storage::StorageError::none;
}

void route_active_campaign_node();
bool start_encounter();

const char* authored_member_name(
    const grandleon_generated_campaign_member& member
) {
    const char* localized = grandleon_generated_campaign_member_name_for(
        s_language_index, member.persistent_id
    );
    return localized && localized[0] ? localized : member.authored_name;
}

const char* effective_member_name(
    const grandleon_generated_campaign_member& member
) {
    const camp::PlayerName* chosen = camp::find_player_name(
        s_campaign_save.state, camp::PersistentEntityId{member.persistent_id}
    );
    return chosen ? chosen->value.c_str() : authored_member_name(member);
}

std::string substitute_player_names(std::string_view text) {
    return client::substitute_member_name_tokens(
        text,
        [](std::string_view source_key) -> std::string_view {
            const std::uint64_t source_id =
                grandleon::core::stable_content_id_v1(source_key);
            for (const auto& member : grandleon_generated_campaign_members()) {
                if (member.source_id != source_id ||
                    camp::find_unit(
                        s_campaign_save.state,
                        camp::PersistentEntityId{member.persistent_id}
                    ) == nullptr) {
                    continue;
                }
                return effective_member_name(member);
            }
            return {};
        }
    );
}

template <std::size_t Capacity>
void keep_ui_text(
    std::array<char, Capacity>& target,
    const std::string& source
) {
    const std::size_t length = std::min(
        source.size(), Capacity > 0U ? Capacity - 1U : 0U
    );
    for (std::size_t index = 0U; index < length; ++index) {
        target[index] = source[index];
    }
    target[length] = '\0';
}

void queue_player_names(const std::vector<std::uint64_t>& members) {
    for (const std::uint64_t persistent_id : members) {
        const auto* member = grandleon_generated_campaign_member_for(
            persistent_id
        );
        if (!member || !member->player_nameable ||
            camp::find_player_name(
                s_campaign_save.state,
                camp::PersistentEntityId{persistent_id}
            )) {
            continue;
        }
        if (std::find(
                s_pending_player_names.begin(),
                s_pending_player_names.end(), persistent_id
            ) == s_pending_player_names.end()) {
            s_pending_player_names.push_back(persistent_id);
        }
    }
}

std::vector<std::uint64_t> append_recruitment_at(
    std::uint64_t node_id,
    std::vector<camp::CampaignOutcomeOperation>& operations
) {
    std::vector<std::uint64_t> joined;
    const auto& package = s_campaign_graph.campaign.package_id;
    const auto saved_seed = character::starting_seed(s_campaign_save.state, package);
    const auto seed = saved_seed != 0 ? saved_seed : grandleon::core::saved_starting_seed(
        grandleon::core::derive_random_seed(s_ambient_ticks));
    bool seed_pending = saved_seed == 0 && grandleon_generated_uses_starting_stats;
    for (const auto& member : grandleon_generated_campaign_members()) {
        if (member.join_node_id != node_id ||
            camp::find_unit(s_campaign_save.state, {member.persistent_id}) != nullptr) continue;
        if (seed_pending) {
            operations.push_back(camp::set_world_flag(character::starting_seed_key(package),
                {camp::WorldValueType::integer, static_cast<std::int64_t>(seed)}));
            seed_pending = false;
        }
        operations.push_back(camp::recruit_unit(
            camp::PersistentEntityId{member.persistent_id},
            content_ref(
                grandleon::core::ContentCategory::unit_type,
                member.unit_type_id
            )
        ));
        const auto progression = grandleon_generated_progression(member.unit_type_id);
        character::append_character_start(operations,
            content_ref(grandleon::core::ContentCategory::unit_type, member.unit_type_id),
            {member.persistent_id}, member.start, {member.starting_ranges, false}, progression.progression, seed);
        for (const auto item : member.starting_items) {
            operations.push_back(camp::add_item({member.persistent_id},
                content_ref(grandleon::core::ContentCategory::item, item), 1U));
        }
        if (grandleon_generated_carried_inventory() || member.rules.states_starting_weapons) {
            const auto& weapons = grandleon_generated_carried_inventory()
                ? member.recruited_weapons : member.rules.starting_weapons;
            for (const auto weapon : weapons) {
                operations.push_back(camp::add_item({member.persistent_id},
                    content_ref(grandleon::core::ContentCategory::weapon, weapon), 1U));
            }
        }
#ifdef GRANDLEON_WEAPON_CONDITION
        for (const auto& copy : member.rules.starting_weapon_copies) {
            const camp::PersistentEntityId owner{member.persistent_id};
            const auto weapon = content_ref(grandleon::core::ContentCategory::weapon, copy.weapon_id);
            operations.push_back(camp::add_item(owner, weapon, 1U));
            operations.push_back(camp::set_weapon_copy({copy.copy_id, owner, weapon, copy.uses}));
        }
#endif
        joined.push_back(member.persistent_id);
    }
    return joined;
}

bool begin_next_player_name() {
    while (!s_pending_player_names.empty()) {
        const std::uint64_t persistent_id = s_pending_player_names.front();
        s_pending_player_names.erase(s_pending_player_names.begin());
        const auto* member = grandleon_generated_campaign_member_for(
            persistent_id
        );
        if (!member || !member->player_nameable ||
            camp::find_unit(
                s_campaign_save.state,
                camp::PersistentEntityId{persistent_id}
            ) == nullptr) {
            continue;
        }
        s_name_member = persistent_id;
        s_name_editor.emplace(
            effective_member_name(*member), authored_member_name(*member)
        );
        s_campaign_mode = CampaignMode::name;
        psx::Line().text("MIPSYNC_NAME_PROMPT member=")
            .hex64(persistent_id).text(" limit=")
            .decimal(static_cast<unsigned>(client::console_player_name_glyphs))
            .flush();
        return true;
    }
    return false;
}

void enter_after_player_names(CampaignMode mode) {
    s_name_route_after = false;
    s_name_return_mode = mode;
    if (!begin_next_player_name()) s_campaign_mode = mode;
}

void route_after_player_names() {
    s_name_route_after = true;
    if (!begin_next_player_name()) route_active_campaign_node();
}

bool store_player_name(client::ConsoleNameAnswer answer) {
    if (!s_name_editor || s_name_member == 0U ||
        answer == client::ConsoleNameAnswer::editing ||
        answer == client::ConsoleNameAnswer::cancel) {
        return false;
    }
    const auto* authored = grandleon_generated_campaign_member_for(
        s_name_member
    );
    if (!authored || !authored->player_nameable ||
        camp::find_unit(
            s_campaign_save.state, camp::PersistentEntityId{s_name_member}
        ) == nullptr) {
        return false;
    }
    camp::CampaignState candidate = s_campaign_save.state;
    const camp::PersistentEntityId member{s_name_member};
    auto position = std::lower_bound(
        candidate.player_names.begin(), candidate.player_names.end(), member,
        [](const camp::PlayerName& current, camp::PersistentEntityId value) {
            return current.member < value;
        }
    );
    bool used_default = answer == client::ConsoleNameAnswer::use_default;
    if (used_default) {
        if (position != candidate.player_names.end() &&
            position->member == member) {
            candidate.player_names.erase(position);
        }
    } else {
        const std::string name{s_name_editor->name()};
        if (!camp::player_name_is_valid(name)) return false;
        if (position != candidate.player_names.end() &&
            position->member == member) {
            position->value = name;
        } else {
            candidate.player_names.insert(position, {member, name});
        }
    }
    if (camp::validate(candidate) != camp::StateError::none) return false;
    s_campaign_save.state = std::move(candidate);
    const bool saved = save_campaign();
    psx::Line().text("MIPSYNC_NAME_SAVED member=").hex64(s_name_member)
        .text(" default=").decimal(used_default ? 1U : 0U)
        .text(" saved=").decimal(saved ? 1U : 0U).flush();
    return saved;
}

void finish_player_name(client::ConsoleNameAnswer answer) {
    if (answer == client::ConsoleNameAnswer::cancel) {
        psx::Line().text("MIPSYNC_NAME_CANCEL member=")
            .hex64(s_name_member).text(" wrote=0").flush();
    } else if (!store_player_name(answer)) {
        s_campaign_mode = CampaignMode::save_error;
        return;
    }
    s_name_editor.reset();
    s_name_member = 0U;
    if (begin_next_player_name()) return;
    if (s_name_route_after) route_active_campaign_node();
    else s_campaign_mode = s_name_return_mode;
}

void begin_new_campaign(unsigned players) {
    s_local_players = players;
    camp::SavePackageRequirement requirement;
    for (unsigned i = 0; i < 16; ++i) {
        requirement.package[i] = grandleon_generated_game_id[i];
    }
    requirement.content_revision = grandleon_generated_content_revision;
    s_campaign_save = camp::make_campaign_save({}, {requirement});
    s_campaign_save.carried_inventory = grandleon_generated_carried_inventory();
    const auto key = keyed_ref(
        grandleon::core::ContentCategory::world_flag, "local_players"
    );
    std::vector<camp::CampaignOutcomeOperation> operations;
    const std::vector<std::uint64_t> founders = append_recruitment_at(
        0U, operations
    );
    character::append_item_grants(operations, s_campaign_graph.campaign.package_id,
        grandleon_generated_campaign_grants(), 0U);
    operations.push_back(camp::set_world_flag(
        key, {camp::WorldValueType::integer,
              static_cast<std::int64_t>(players)}
    ));
    const camp::CampaignOutcomeBatch founding = outcome_batch(
        "campaign_foundation", std::move(operations)
    );
    if (!camp::apply_outcome(s_campaign_save.state, founding)) {
        s_campaign_mode = CampaignMode::save_error;
        return;
    }
    if (camp::begin_campaign(s_campaign_save.state, s_campaign_graph) !=
        camp::ProgressionError::none) {
        s_campaign_mode = CampaignMode::save_error;
        return;
    }
    s_pending_player_names.clear();
    queue_player_names(founders);
    if (!save_campaign()) {
        s_campaign_mode = CampaignMode::save_error;
        return;
    }
    route_after_player_names();
}

bool load_saved_campaign(const storage::StorageRead& stored) {
    if (!stored) return false;
    camp::SaveLoadOptions options;
    options.limits.maximum_bytes = static_cast<std::uint32_t>(
        card::card_budget().maximum_slot_bytes
    );
    auto loaded = camp::load_campaign(stored.bytes, options);
    if (!loaded || loaded.save.packages.size() != 1U ||
        loaded.save.packages.front().package != s_campaign_graph.campaign.package_id ||
        loaded.save.packages.front().content_revision != grandleon_generated_content_revision ||
        !(loaded.save.state.progress.campaign == s_campaign_graph.campaign)) return false;
    if (loaded.save.carried_inventory != grandleon_generated_carried_inventory()) return false;
#ifdef GRANDLEON_WEAPON_CONDITION
    if (!character::valid_saved_weapon_copies(loaded.save.state, s_campaign_graph.campaign.package_id,
            grandleon_generated_campaign_members())) return false;
#endif
#ifdef GRANDLEON_MIPSYNC_SIGHT_SAVE
    if (!client::valid_battle_exploration(loaded.save, grandleon_generated_sight_fingerprint)) return false;
#endif
    for (const camp::PlayerName& name : loaded.save.state.player_names) {
        const auto* member = grandleon_generated_campaign_member_for(
            name.member.value
        );
        if (!member || !member->player_nameable) return false;
    }
    const auto* players = camp::find_world_value(loaded.save.state,
        keyed_ref(grandleon::core::ContentCategory::world_flag, "local_players"));
    if (!players || players->type != camp::WorldValueType::integer ||
        (players->value != 1 && players->value != 2) ||
        (grandleon_generated_player_mode != 3U &&
         players->value != grandleon_generated_player_mode)) return false;
    s_local_players = static_cast<unsigned>(players->value);
    s_campaign_save = std::move(loaded.save);
    s_pending_player_names.clear();
    s_name_editor.reset();
    s_name_member = 0U;
    psx::Line().text("MIPSYNC_CAMPAIGN_RESUME node=")
        .hex64(s_campaign_save.state.progress.active_node.stable_id)
        .text(" players=").decimal(s_local_players).text(" names=")
        .decimal(static_cast<unsigned>(
            s_campaign_save.state.player_names.size()
        )).flush();
    return true;
}

void open_campaign_card(const card::FileName& name) {
    // Reuse one dynamically allocated 32 KiB card window instead of pinning it in .sbss.
    s_device.reset();
    s_card = std::make_unique<card::MemoryCardWindow>(name);
    if (s_card && s_card->present()) s_device.emplace(*s_card, card::card_budget());
    s_card_available = s_device && s_device->available() && !s_device->damaged();
}

bool restore_campaign_card() {
    open_campaign_card(grandleon_generated_card_filename);
    if (!s_card_available) return false;
    if (s_device->contains(campaign_slot)) {
        return load_saved_campaign(s_device->read(campaign_slot));
    }
    if (!s_card->has_legacy_file()) return false;

    open_campaign_card(card::legacy_file_name);
    storage::StorageRead campaign, settings;
    bool compatible = false;
    if (s_card_available && s_card->adopted()) {
        campaign = s_device->read("steel-cedar");
        compatible = load_saved_campaign(campaign);
        if (compatible) settings = s_device->read("steel-settings");
    }
    open_campaign_card(grandleon_generated_card_filename);
    if (!compatible || !s_card_available ||
        s_device->write(campaign_slot, campaign.bytes) != storage::StorageError::none) return false;
    if (settings && !s_device->contains(settings_slot)) {
        (void)s_device->write(settings_slot, settings.bytes);
    }
    return true;
}

void hide_board() {
    for (unsigned i = 0; i < g_ps1_scene.entity_count; ++i) {
        ps1_entity* entity = grandleon_scene_mutable_entity(i);
        if (entity && static_cast<int>(i) != g_grandleon_camera_entity_index) {
            entity->mesh_enabled = 0;
        }
    }
}

const sim::UnitSnapshot* find_unit(
    const sim::EncounterSnapshot& snapshot, sim::UnitId id
) {
    for (const auto& unit : snapshot.units) if (unit.id == id) return &unit;
    return nullptr;
}

const sim::UnitSnapshot* unit_at(
    const sim::EncounterSnapshot& snapshot, sim::Position position
) {
    for (const auto& unit : snapshot.units) {
        if (sim::on_board(unit) && unit.position == position) return &unit;
    }
    return nullptr;
}

bool visibility_hidden(std::size_t cell, unsigned* hidden_index = nullptr) {
    for (unsigned index = 0;
         index < g_grandleon_visibility_cell_count; ++index) {
        if (g_grandleon_visibility_cell_indices[index] == cell) {
            if (hidden_index) *hidden_index = index;
            return true;
        }
    }
    return false;
}

bool cell_visible(sim::Position tile, int width) {
#ifdef GRANDLEON_MIPSYNC_SIGHT
    if (!s_snapshot.player_sight.empty()) {
        if (tile.x < 0 || tile.y < 0 || tile.x >= width || tile.y >= s_snapshot.height) return false;
        return s_snapshot.player_sight[tile.y * width + tile.x] == sim::SightTile::visible;
    }
#endif
    unsigned hidden_index = 0;
    const std::size_t cell = static_cast<std::size_t>(
        tile.y * width + tile.x
    );
    return !visibility_hidden(cell, &hidden_index) ||
        s_visibility_revealed[hidden_index];
}

bool unit_visible(const sim::UnitSnapshot& unit, int width) {
    return sim::on_board(unit) && cell_visible(unit.position, width);
}

#ifdef GRANDLEON_MIPSYNC_SIGHT
sim::EncounterSnapshot observe_battle_sight(sim::EncounterSnapshot snapshot) {
    s_battle_sight.observe(snapshot);
    return s_battle_sight.project(snapshot, s_created->encounter.objectives(),
                                  grandleon_generated_sight_terrain());
}

bool cell_known(sim::Position tile, unsigned width) {
    const auto index = static_cast<unsigned>(tile.y) * width + static_cast<unsigned>(tile.x);
    return index < s_snapshot.player_sight.size() &&
        s_snapshot.player_sight[index] != sim::SightTile::unseen;
}

void log_battle_sight(const char* phase) {
    const auto& sight = s_snapshot.player_sight;
    if (sight.empty()) return;
    const auto enemies = std::count_if(s_snapshot.units.begin(), s_snapshot.units.end(),
        [](const auto& unit) { return unit.side == sim::Side::second; });
    psx::Line().text("MIPSYNC_SIGHT ").text(phase)
        .text(" visible=").decimal(std::count(sight.begin(), sight.end(), sim::SightTile::visible))
        .text(" remembered=").decimal(std::count(sight.begin(), sight.end(), sim::SightTile::remembered))
        .text(" enemies=").decimal(enemies).flush();
}

const sim::UnitSnapshot* public_combat_fighter(unsigned side) {
    const auto id = side ? s_combat_target : s_combat_attacker;
    if (const auto* unit = find_unit(s_snapshot, id)) return unit;
    return s_public_fighters[side] ? &*s_public_fighters[side] : nullptr;
}
#endif

std::uint64_t public_battle_hash() {
#ifdef GRANDLEON_MIPSYNC_SIGHT
    return 0U;
#else
    return s_created->encounter.canonical_hash();
#endif
}

sim::AttackForecast battle_attack_forecast(const sim::EncounterSnapshot& snapshot, sim::UnitId actor,
    sim::UnitId target, sim::ContentId weapon, [[maybe_unused]] std::uint64_t copy = 0) {
    return sim::forecast_attack(snapshot, actor, target, s_created->encounter.weapons(), weapon
#ifdef GRANDLEON_WEAPON_CONDITION
        , copy
#endif
    );
}

void refresh_legal_tiles() {
    const auto content = s_mode == InputMode::attack ? s_attack_weapon :
                         s_mode == InputMode::ability ? s_action_content : 0U;
    const unsigned seat = s_mode == InputMode::deployment ? s_focus_player : 0;
#ifdef GRANDLEON_WEAPON_CONDITION
    const auto copy = s_mode == InputMode::attack ? s_attack_copy : 0U;
    if (s_legal.copy != copy) {
        s_legal.copy = copy;
        s_legal.unit = 0;
    }
#endif
    if (s_legal.mode == s_mode && s_legal.unit == s_selected &&
        s_legal.content == content && s_legal.seat == seat) return;
    s_legal.mode = s_mode;
    s_legal.unit = s_selected;
    s_legal.content = content;
    s_legal.seat = seat;
    if (s_mode == InputMode::deployment) {
        if (s_selected) s_legal.tiles = sim::deployable_tiles(s_snapshot, s_selected);
        else {
            s_legal.tiles.clear();
            for (const auto& unit : s_snapshot.units)
                if (unit.local_player == seat + 1 && sim::is_deployable(s_snapshot, unit))
                    s_legal.tiles.push_back(unit.position);
        }
    } else {
        const sim::AimedGesture gesture{
            s_mode == InputMode::attack ? sim::Gesture::strike :
            s_mode == InputMode::ability ? sim::Gesture::cast : sim::Gesture::talk,
            s_attack_weapon, s_action_content
#ifdef GRANDLEON_WEAPON_CONDITION
            , copy
#endif
        };
        const auto& encounter = s_created->encounter;
        s_legal.tiles = sim::aimable_tiles(s_snapshot, s_selected, gesture,
                                         encounter.weapons(), encounter.abilities());
    }
    auto& tiles = s_legal.tiles;
    tiles.erase(std::remove_if(tiles.begin(), tiles.end(), [](sim::Position tile) {
        return !cell_visible(tile, s_snapshot.width);
    }), tiles.end());
}

void cycle_legal_target(bool backwards) {
    refresh_legal_tiles();
    const auto& tiles = s_legal.tiles;
    if (tiles.empty()) return;
    const auto earlier = [](sim::Position a, sim::Position b) {
        return a.y < b.y || (a.y == b.y && a.x < b.x);
    };
    if (backwards) {
        const auto position = std::lower_bound(tiles.begin(), tiles.end(), s_cursor, earlier);
        s_cursor = position == tiles.begin() ? tiles.back() : *(position - 1);
    } else {
        const auto position = std::upper_bound(tiles.begin(), tiles.end(), s_cursor, earlier);
        s_cursor = position == tiles.end() ? tiles.front() : *position;
    }
}

bool can_control(
    const sim::EncounterSnapshot& snapshot, const sim::UnitSnapshot& unit,
    std::uint8_t player
) {
    if (!sim::on_board(unit) || unit.side != sim::Side::first ||
        unit.local_player != player + 1U) return false;
    if (snapshot.collecting_loot) return true;
    return snapshot.outcome == sim::Outcome::ongoing &&
        unit.side == snapshot.active_side && !unit.has_acted &&
        (snapshot.active_unit_id == 0U || snapshot.active_unit_id == unit.id);
}

sim::UnitId hovered_enemy() {
    const auto* unit = unit_at(s_snapshot, s_cursor);
    return unit && unit->side == sim::Side::second && unit_visible(*unit, s_map_width)
        ? unit->id : 0U;
}

void refresh_threat(sim::UnitId hovered) {
    const auto& encounter = s_created->encounter;
    const auto visible = [](sim::Position tile) { return cell_visible(tile, s_map_width); };
    if (!s_threat.refresh(s_snapshot, hovered, encounter.weapons(), encounter.abilities(), visible)) return;
    const auto& tiles = s_threat.tiles();
    s_threat_edges.assign(tiles.size(), 0U);
    constexpr int adjacent[4][2] = {{0,1},{1,0},{0,-1},{-1,0}};
    const auto row_major = [](sim::Position a, sim::Position b) {
        return a.y < b.y || (a.y == b.y && a.x < b.x);
    };
    for (std::size_t index = 0; index < tiles.size(); ++index) {
        const auto tile = tiles[index];
        if (!visible(tile)) continue;
        for (unsigned edge = 0; edge < 4; ++edge) {
            const sim::Position neighbour{
                static_cast<std::int16_t>(tile.x + adjacent[edge][0]),
                static_cast<std::int16_t>(tile.y + adjacent[edge][1])
            };
            if (!std::binary_search(tiles.begin(), tiles.end(), neighbour, row_major) ||
                !visible(neighbour)) {
                s_threat_edges[index] |= 1U << edge;
            }
        }
    }
}

bool activate_pending_battle_moment() {
    while (s_battle_moment.dialogue_index <
           s_battle_moment.dialogue_ids.size()) {
        const std::uint64_t dialogue_id =
            s_battle_moment.dialogue_ids[s_battle_moment.dialogue_index];
        const auto& lines = grandleon_generated_moment_lines(
            s_language_index, dialogue_id
        );
        if (!lines.empty()) {
            s_battle_moment.line_index = 0U;
            s_battle_moment.page_offset = 0U;
            s_battle_moment.active = true;
            psx::Line().text("MIPSYNC_BATTLE_MOMENT dialogue=")
                .hex64(dialogue_id).text(" lines=")
                .decimal(static_cast<unsigned>(lines.size())).flush();
            return true;
        }
        ++s_battle_moment.dialogue_index;
    }
    s_battle_moment = {};
    return false;
}

void queue_battle_moments(
    unsigned trigger, std::uint64_t placement_id = 0U, bool reset = false
) {
    if (reset) s_battle_moment = {};
    for (const auto& moment : grandleon_generated_moments(s_local_players)) {
        if (moment.trigger != trigger) continue;
        if (moment.placement_id != 0U &&
            moment.placement_id != placement_id) {
            continue;
        }
        s_battle_moment.dialogue_ids.push_back(moment.dialogue_id);
    }
}

void queue_event_moments(const std::vector<sim::Event>& events) {
    for (const sim::Event& event : events) {
        if (event.type == sim::EventType::area_entered && event.content_id != 0U) {
            s_battle_moment.dialogue_ids.push_back(event.content_id);
            continue;
        }
        unsigned trigger = 0U;
        if (event.type == sim::EventType::unit_talked) trigger = 2U;
        else if (event.type == sim::EventType::unit_defeated) trigger = 3U;
        else continue;
        queue_battle_moments(trigger, event.unit_id);
    }
}

void advance_battle_moment() {
    if (!s_battle_moment.active ||
        s_battle_moment.dialogue_index >=
            s_battle_moment.dialogue_ids.size()) {
        return;
    }
    const std::uint64_t dialogue_id =
        s_battle_moment.dialogue_ids[s_battle_moment.dialogue_index];
    const auto& lines = grandleon_generated_moment_lines(
        s_language_index, dialogue_id
    );
    if (s_battle_moment.line_index < lines.size()) {
        const std::string body = substitute_player_names(lines[s_battle_moment.line_index].text);
        const char* start = body.c_str() + s_battle_moment.page_offset;
        const char* next = grandleon_text_page_end(start, 34, 3);
        if (*next) {
            s_battle_moment.page_offset += static_cast<std::size_t>(next - start);
            psx::Line().text("MIPSYNC_DIALOGUE_PAGE offset=")
                .decimal(static_cast<unsigned>(s_battle_moment.page_offset)).flush();
            return;
        }
    }
    s_battle_moment.page_offset = 0;
    ++s_battle_moment.line_index;
    if (s_battle_moment.line_index < lines.size()) return;
    s_battle_moment.active = false;
    ++s_battle_moment.dialogue_index;
    (void)activate_pending_battle_moment();
}

const grandleon_generated_dialogue_line* current_battle_moment_line() {
    if (!s_battle_moment.active ||
        s_battle_moment.dialogue_index >=
            s_battle_moment.dialogue_ids.size()) {
        return nullptr;
    }
    const auto& lines = grandleon_generated_moment_lines(
        s_language_index,
        s_battle_moment.dialogue_ids[s_battle_moment.dialogue_index]
    );
    return s_battle_moment.line_index < lines.size()
        ? &lines[s_battle_moment.line_index] : nullptr;
}

bool reveal_visual_visibility_at(std::size_t cell) {
    if (!visibility_hidden(cell)) return false;
    bool changed = false;
    unsigned newly_revealed = 0;
    for (unsigned index = 0;
         index < g_grandleon_visibility_cell_count; ++index) {
        if (g_grandleon_visibility_per_cell) {
            const auto other = g_grandleon_visibility_cell_indices[index];
            const int width = s_snapshot.width;
            const int dx = int(cell % width) - int(other % width);
            const int dy = int(cell / width) - int(other / width);
            const int distance = (dx < 0 ? -dx : dx) + (dy < 0 ? -dy : dy);
            if (distance > int(g_grandleon_visibility_reveal_radius)) continue;
        }
        if (!s_visibility_revealed[index]) {
            s_visibility_revealed[index] = true;
            const auto roof = g_grandleon_visibility_roof_group[index];
            if (roof) g_grandleon_scroll_roof_revealed[roof] = 1U;
            changed = true;
            ++newly_revealed;
        }
    }
    if (changed) {
        s_scenery_view.valid = false;
        s_legal.mode = InputMode::browse;
        s_threat.invalidate();
        s_initiative_dirty = true;
        if (g_grandleon_visibility_per_cell) {
            psx::Line().text("MIPSYNC_ROOM_REVEAL new=").decimal(newly_revealed)
                .text(" total=").decimal(g_grandleon_visibility_cell_count).flush();
        } else {
            psx::Line().text("MIPSYNC_VISIBILITY_REVEAL cells=")
                .decimal(g_grandleon_visibility_cell_count).flush();
        }
    }
    return changed;
}

bool update_visual_visibility(const sim::EncounterSnapshot& snapshot) {
    bool changed = false;
    for (const sim::UnitSnapshot& unit : snapshot.units) {
        if (!sim::on_board(unit) || unit.side != sim::Side::first) continue;
        const std::size_t origin = static_cast<std::size_t>(
            unit.position.y * snapshot.width + unit.position.x
        );
        changed = reveal_visual_visibility_at(origin) || changed;
    }
    return changed;
}

void place_entity(
    ps1_entity& entity, sim::Position position, int width, int height,
    std::int32_t vertical_offset, bool follow_terrain = true
) {
    entity.position[0] =
        (static_cast<std::int32_t>(position.x) * 2 + 1 - width) * 65536;
    const unsigned terrain_index =
        static_cast<unsigned>(position.y) * static_cast<unsigned>(width) +
        static_cast<unsigned>(position.x);
    entity.position[1] = vertical_offset;
    if (follow_terrain && terrain_index < g_grandleon_terrain_surface_count) {
        entity.position[1] += g_grandleon_terrain_surface_y_q16[terrain_index];
    }
    entity.position[2] =
        (height - static_cast<std::int32_t>(position.y) * 2 - 1) * 65536;
}

void sync_visibility_entities(bool close_combat) {
#ifdef GRANDLEON_MIPSYNC_SIGHT
    const auto width = s_snapshot.width;
    const auto height = s_snapshot.height;
    for (unsigned index = 0; index < s_snapshot.player_sight.size(); ++index) {
        auto* cell = grandleon_scene_mutable_entity(g_grandleon_board_surface_entity_indices[index]);
        if (!cell) continue;
        cell->mesh_enabled = !close_combat;
        const auto sight = s_snapshot.player_sight[index];
        if (sight == sim::SightTile::unseen) {
            cell->mesh_index = GRANDLEON_SIGHT_UNKNOWN_MESH;
            place_entity(*cell, {static_cast<std::int16_t>(index % width),
                                 static_cast<std::int16_t>(index / width)}, width, height, 0, false);
        } else {
            // The visible and remembered meshes are emitted in board order.
            cell->mesh_index = (sight == sim::SightTile::visible ? 2U
                : GRANDLEON_SIGHT_REMEMBERED_MESH_START) + index;
            cell->position[0] = cell->position[1] = cell->position[2] = 0;
        }
    }
#else
    if (g_grandleon_visibility_cell_count == 0U) return;
    if (g_grandleon_visibility_per_cell) {
        for (unsigned index = 0; index < g_grandleon_visibility_cell_count; ++index) {
            // Camera culling chooses which unrevealed covers to show. This pass
            // hides revealed cells and suppresses all covers in close combat.
            if (!close_combat && !s_visibility_revealed[index]) continue;
            if (auto* cell = grandleon_scene_mutable_entity(g_grandleon_visibility_entity_indices[index]))
                cell->mesh_enabled = 0;
        }
        return;
    }
    auto* cover = grandleon_scene_mutable_entity(g_grandleon_visibility_entity_index);
    if (cover) cover->mesh_enabled = !close_combat && !s_visibility_revealed[0];
#endif
}

std::int32_t terrain_surface(sim::Position position, int width) {
    const unsigned index = static_cast<unsigned>(position.y) *
        static_cast<unsigned>(width) + static_cast<unsigned>(position.x);
    return index < g_grandleon_terrain_surface_count
        ? g_grandleon_terrain_surface_y_q16[index] : 0;
}

enum UnitPose : unsigned {
    unit_pose_idle = 0U,
    unit_pose_move_contact = 1U,
    unit_pose_move_pass = 2U,
    unit_pose_move_north_contact = 3U,
    unit_pose_move_north_pass = 4U,
    unit_pose_move_south_contact = 5U,
    unit_pose_move_south_pass = 6U,
    unit_pose_attack = 7U,
    unit_pose_hurt = 8U,
};

UnitPose walking_pose(view::BoardHeading heading, unsigned frame) {
    // The source art is authored at seven frames per second.  At a 30 Hz
    // presentation, holding each drawing for four rendered frames is the
    // closest integer cadence. `frame` advances at 60 Hz, hence eight ticks.
    const bool contact = ((frame / 8U) & 1U) == 0U;
    if (heading == view::BoardHeading::north) {
        return contact ? unit_pose_move_north_contact
                       : unit_pose_move_north_pass;
    }
    if (heading == view::BoardHeading::south) {
        return contact ? unit_pose_move_south_contact
                       : unit_pose_move_south_pass;
    }
    return contact ? unit_pose_move_contact : unit_pose_move_pass;
}

void apply_unit_art(
    unsigned binding, ps1_entity& entity, UnitPose pose,
    bool facing_left, bool close_view = false
) {
    if (binding >= g_grandleon_unit_count) return;
    entity.texture_index = static_cast<std::int32_t>(
        g_grandleon_unit_pose_texture_indices[binding][pose]
    );
    ps1_texture_ensure_resident(static_cast<unsigned>(entity.texture_index));
    const bool directional = pose >= unit_pose_move_north_contact &&
        pose <= unit_pose_move_south_pass;
    entity.mesh_index = static_cast<std::int32_t>(directional
        ? g_grandleon_directional_billboard_mesh_index
        : (facing_left ? g_grandleon_mirrored_billboard_mesh_index
                       : g_grandleon_board_billboard_mesh_index));
    const bool plate = close_view && g_grandleon_combat_plate_indices[0];
    entity.scale[0] = plate ? 235930 : close_view ? 157286 : GRANDLEON_BOARD_UNIT_SCALE_X;
    entity.scale[1] = plate ? 334234 : close_view ? 222822 : GRANDLEON_BOARD_UNIT_SCALE_Y;
    entity.scale[2] = 65536;
}

int result_impact(bool counter) {
    return s_result_close_combat ? (counter ? 77 : 37) : (counter ? 32 : 8);
}

bool result_counter_beat(int elapsed) {
    return s_combat_counter && elapsed >= result_impact(true) - 11;
}

UnitPose combat_pose_for(sim::UnitId unit) {
    if (!s_result_frames || unit == 0U ||
        (unit != s_combat_attacker && unit != s_combat_target)) return unit_pose_idle;
    const int elapsed = static_cast<int>(s_result_duration - s_result_frames);
    const bool counter = result_counter_beat(elapsed);
    const int impact = result_impact(counter);
    const bool striking = unit == (counter ? s_combat_target : s_combat_attacker);
    const bool missed = counter ? s_counter_missed : s_last_result_missed;
    if (striking && elapsed >= impact - 9 && elapsed < impact + 8) return unit_pose_attack;
    if (!striking && !missed && !s_last_result_restored && elapsed >= impact && elapsed < impact + 15)
        return unit_pose_hurt;
    return unit_pose_idle;
}

void plan_board_route(const sim::EncounterSnapshot& snapshot, sim::UnitId unit,
                      sim::Position destination) {
    const auto route = sim::movement_route(snapshot, unit, destination);
    s_motion.route_count = 0;
    s_motion.route_cost = route.cost;
    if (route.tiles.size() <= s_motion.route.size()) {
        std::copy(route.tiles.begin(), route.tiles.end(), s_motion.route.begin());
        s_motion.route_count = static_cast<unsigned>(route.tiles.size());
    }
}

void plan_board_motion(const sim::EncounterSnapshot& snapshot, sim::UnitId unit_id,
                       sim::Position destination) {
    s_motion = {};
    const auto* actor = find_unit(snapshot, unit_id);
    if (!actor) return;
    plan_board_route(snapshot, unit_id, destination);
    if (!s_motion.route_count) return;
#ifdef GRANDLEON_MIPSYNC_SIGHT
    if (!std::all_of(s_motion.route.begin(), s_motion.route.begin() + s_motion.route_count,
                     [&](auto tile) { return cell_visible(tile, snapshot.width); })) {
        s_motion = {};
        return;
    }
#endif
    s_motion.unit = unit_id;
    s_motion.from = actor->position;
    s_motion.to = destination;
    s_motion.reveals_terrain = actor->side == sim::Side::first;
    for (unsigned binding = 0; binding < g_grandleon_unit_count; ++binding) {
        if (g_grandleon_unit_ids[binding] == unit_id) {
            s_motion.facing_left = s_unit_facing_left[binding];
            break;
        }
    }
    s_motion.total_frames = s_motion.route_count * board_slide_frames_per_tile;
    s_motion.active = s_motion.total_frames != 0U;
}

void pose_board_motion() {
    if (!s_motion.active || s_motion.route_count == 0U) return;
    ps1_entity* entity = nullptr;
    unsigned binding = 0U;
    for (; binding < g_grandleon_unit_count; ++binding) {
        if (g_grandleon_unit_ids[binding] == s_motion.unit) {
            entity = grandleon_scene_mutable_entity(
                g_grandleon_unit_entity_indices[binding]
            );
            break;
        }
    }
    if (!entity) return;
    const unsigned route_index = s_motion.frame / board_slide_frames_per_tile <
        s_motion.route_count
        ? s_motion.frame / board_slide_frames_per_tile
        : s_motion.route_count - 1U;
    const sim::Position from = route_index == 0U
        ? s_motion.from
        : sim::Position{
            s_motion.route[route_index - 1U].x,
            s_motion.route[route_index - 1U].y,
        };
    const sim::Position to{
        s_motion.route[route_index].x,
        s_motion.route[route_index].y,
    };
    const view::BoardHeading heading = view::board_heading_between(
        from.x, from.y, to.x, to.y
    );
    s_motion.facing_left = view::board_heading_faces_left(
        heading, s_motion.facing_left
    );
    s_unit_facing_left[binding] = s_motion.facing_left;
    const int segment_frame = static_cast<int>(
        s_motion.frame - route_index * board_slide_frames_per_tile
    );
    const int from_x = (from.x * 2 + 1 - s_map_width) * 65536;
    const int to_x = (to.x * 2 + 1 - s_map_width) * 65536;
    const int from_z = (s_map_height - from.y * 2 - 1) * 65536;
    const int to_z = (s_map_height - to.y * 2 - 1) * 65536;
    entity->position[0] = view::slide_between(
        from_x, to_x, segment_frame, board_slide_frames_per_tile
    );
    entity->position[1] = 3072 + view::slide_between(
        terrain_surface(from, s_map_width), terrain_surface(to, s_map_width),
        segment_frame, board_slide_frames_per_tile
    );
    entity->position[1] += 4096 * 4 * segment_frame *
        (board_slide_frames_per_tile - segment_frame) /
        (board_slide_frames_per_tile * board_slide_frames_per_tile);
    entity->position[2] = view::slide_between(
        from_z, to_z, segment_frame, board_slide_frames_per_tile
    );
    apply_unit_art(
        binding, *entity, walking_pose(heading, s_motion.frame - 1U),
        s_motion.facing_left
    );
    const auto visible_cell = segment_frame * 2 < board_slide_frames_per_tile
        ? from : to;
    const bool visible = s_motion.reveals_terrain ||
        cell_visible(visible_cell, s_map_width);
    entity->mesh_enabled = visible;
    s_unit_on_board[binding] = true;
    s_unit_visible[binding] = visible;
}

std::int32_t clamp_camera_focus(
    std::int32_t world, std::int32_t extent, std::int32_t visible
) {
    if (extent <= visible) return 0;
    const std::int32_t minimum = 1 - extent + visible - 1;
    const std::int32_t maximum = extent - 1 - visible + 1;
    if (world < minimum) return minimum;
    if (world > maximum) return maximum;
    return world;
}

std::int32_t approach(std::int32_t current, std::int32_t target, int divisor = 4) {
    const std::int32_t delta = target - current;
    if (delta > -1024 && delta < 1024) return target;
    return current + delta / divisor;
}

bool outside_camera_range(std::int32_t delta, int limit) {
    return delta < -limit || delta > limit;
}

void animate_combat_units(const sim::EncounterSnapshot& snapshot) {
    if (!s_result_frames) return;
    ps1_entity* participants[2]{};
    for (unsigned index = 0; index < g_grandleon_unit_count; ++index) {
        const auto id = g_grandleon_unit_ids[index];
        if (id == s_combat_attacker)
            participants[0] = grandleon_scene_mutable_entity(g_grandleon_unit_entity_indices[index]);
        else if (id == s_combat_target)
            participants[1] = grandleon_scene_mutable_entity(g_grandleon_unit_entity_indices[index]);
    }
    if (!participants[0]) return;
    place_entity(*participants[0], s_combat_attacker_position, snapshot.width, snapshot.height, 3072, false);
    if (participants[1])
        place_entity(*participants[1], s_combat_target_position, snapshot.width, snapshot.height, 3072, false);
    if (s_result_close_combat && participants[1]) {
        // Fixed screen sides also keep the counter readable on any map layout.
        const int centre_x = (participants[0]->position[0] + participants[1]->position[0]) / 2;
        const int centre_z = (participants[0]->position[2] + participants[1]->position[2]) / 2;
        participants[0]->position[0] = centre_x - 2 * 65536;
        participants[1]->position[0] = centre_x + 2 * 65536;
        participants[0]->position[2] = participants[1]->position[2] = centre_z;
    }
    if (s_reduced_motion) return;

    const int elapsed = static_cast<int>(s_result_duration - s_result_frames);
    const bool counter = result_counter_beat(elapsed);
    const int phase = elapsed - result_impact(counter);
    const auto from = counter ? s_combat_target_position : s_combat_attacker_position;
    const auto to = counter ? s_combat_attacker_position : s_combat_target_position;
    const auto direction = [](int delta) { return (delta > 0) - (delta < 0); };
    const int dx = s_result_close_combat ? (counter ? -1 : 1) : direction(to.x - from.x);
    const int dz = s_result_close_combat ? 0 : direction(from.y - to.y);
    const bool ranged = counter ? s_counter_sound_cue == GRANDLEON_SOUND_BOW :
        s_attack_sound_cue != GRANDLEON_SOUND_BLADE;
    auto* striker = participants[counter ? 1 : 0];
    auto* receiver = participants[counter ? 0 : 1];
    if (striker && phase >= -10 && phase < 8) {
        int offset;
        if (phase < -4) offset = -1536 * (phase + 10);
        else {
            const int reach = ranged ? -2048 : s_result_close_combat ? 16384 : 6656;
            offset = reach * (phase < 0 ? phase + 5 : (8 - phase) * 5 / 8);
        }
        striker->position[0] += dx * offset;
        striker->position[2] += dz * offset;
    }
    if (receiver && phase >= 0 && phase < 10 && !s_last_result_restored) {
        const bool missed = counter ? s_counter_missed : s_last_result_missed;
        const int recoil = (10 - phase) * (missed ? 2048 : 2700);
        receiver->position[0] += (missed && dz ? dz : dx) * recoil;
        receiver->position[2] += (missed ? -dx : dz) * recoil;
    }
}

unsigned update_scenery_view(
    int camera_x, int camera_z, bool close_combat, bool reduced_scenery,
    int half_x, int half_z, bool overview
) {
    // Camera interpolation often leaves the integer scenery window unchanged
    // across multiple ticks. Roof reveals invalidate the window independently.
    if (s_scenery_view.valid && s_scenery_view.x == camera_x &&
        s_scenery_view.z == camera_z && s_scenery_view.close_combat == close_combat &&
        s_scenery_view.reduced_scenery == reduced_scenery &&
        s_scenery_view.overview == overview) return s_scenery_view.page;

    unsigned closest_page = 0;
    std::uint32_t closest_distance = 0xffffffffU;
    for (unsigned index = 0; index < g_grandleon_terrain_chunk_count; ++index) {
        const std::int32_t dx =
            camera_x - g_grandleon_terrain_page_focus[index][0];
        const std::int32_t dz =
            camera_z - g_grandleon_terrain_page_focus[index][1];
        const std::uint32_t page_distance =
            static_cast<std::uint32_t>(dx * dx + dz * dz);
        if (page_distance < closest_distance) {
            closest_distance = page_distance;
            closest_page = index;
        }
    }
    auto* baked_floor = grandleon_scene_mutable_entity(GRANDLEON_SCROLL_FLOOR_INDEX);
    const bool show_baked = !close_combat && (reduced_scenery || overview) && baked_floor;
    if (baked_floor) baked_floor->mesh_enabled = show_baked;
    for (unsigned index = 0; index < g_grandleon_board_surface_count; ++index) {
        ps1_entity* surface = grandleon_scene_mutable_entity(g_grandleon_board_surface_entity_indices[index]);
        if (surface) surface->mesh_enabled = !close_combat && !show_baked;
    }
    s_active_terrain_chunks = !overview && g_grandleon_terrain_chunk_count ? 1U : 0U;
    for (unsigned index = 0; index < g_grandleon_terrain_chunk_count; ++index) {
        ps1_entity* chunk = grandleon_scene_mutable_entity(
            g_grandleon_terrain_entity_indices[index]
        );
        const bool enabled = !overview && !close_combat && index == closest_page;
        if (chunk) chunk->mesh_enabled = enabled;
        ps1_entity* foliage = grandleon_scene_mutable_entity(g_grandleon_foliage_entity_indices[index]);
        if (foliage) foliage->mesh_enabled = enabled;
    }
    for (unsigned index = 0; index < g_grandleon_tree_count; ++index) {
        ps1_entity* tree = grandleon_scene_mutable_entity(
            g_grandleon_tree_entity_indices[index]
        );
        if (!tree) continue;
        const std::int32_t tree_x = tree->position[0] / 65536;
        const std::int32_t tree_z = tree->position[2] / 65536;
        const auto detail = g_grandleon_scenery_detail[index];
        const auto roof = g_grandleon_scenery_roof_group[index];
        // Intact roofs can share one mesh. Once a cell reveals, the original
        // meshes for that group keep the revealed path open at every speed.
        const bool reduced = reduced_scenery && (!roof || !g_grandleon_scroll_roof_revealed[roof]);
        const bool on = detail == GRANDLEON_SCENERY_ALWAYS ||
            detail == (reduced ? GRANDLEON_SCENERY_DURING_SCROLL : GRANDLEON_SCENERY_FULL);
        const int margin = 2 + (detail == GRANDLEON_SCENERY_DURING_SCROLL
            ? g_grandleon_scroll_scenery_margin : 0U);
        tree->mesh_enabled = !overview && !close_combat && on &&
            tree_x >= camera_x - half_x - margin && tree_x <= camera_x + half_x + margin &&
            tree_z >= camera_z - half_z - margin && tree_z <= camera_z + half_z + margin;
    }
    sync_visibility_entities(close_combat);
    s_scenery_view = {camera_x, camera_z, closest_page, close_combat, reduced_scenery, overview, true};
    return closest_page;
}

bool overview_wide_lens() {
    return s_map_width > 24 || s_map_height > 18;
}

int overview_fit_height() {
    if (g_grandleon_visibility_per_cell && g_grandleon_visibility_cell_count) return 0;
    // Fit the playable rectangle and a margin using Mipsync's 240-line lens.
    const int focal = overview_wide_lens() ? 92 : 131;
    const int height = std::max({8, ((s_map_width + 3) * focal + 159) / 160,
        ((s_map_height + 3) * focal + 119) / 120});
    // Use a nearer sweep when a full-map shot would be lost in the board fog.
    return height <= 28 ? height : 0;
}

void tick_camera() {
    s_static_camera_at_target = false;
    ps1_entity* camera = grandleon_scene_mutable_entity(
        g_grandleon_camera_entity_index
    );
    if (!camera || !s_created || !*s_created) return;
    const sim::EncounterSnapshot& snapshot = s_snapshot;
    std::int32_t focus_x;
    std::int32_t focus_z;
    const unsigned zoom = board_zoom();
    const int half_x = static_cast<int>(g_grandleon_camera_view_tiles_x) +
        (zoom == GRANDLEON_ZOOM_CLOSE ? -2 : zoom == GRANDLEON_ZOOM_WIDE ? 2 : 0);
    const int half_z = static_cast<int>(g_grandleon_camera_view_tiles_y) +
        (zoom == GRANDLEON_ZOOM_CLOSE ? -1 : zoom == GRANDLEON_ZOOM_WIDE ? 2 : 0);
    const int dolly = zoom == GRANDLEON_ZOOM_CLOSE ? 200 : zoom == GRANDLEON_ZOOM_WIDE ? 300 : 256;
    std::int32_t desired_height = g_grandleon_camera_height * dolly / 256;
    std::int32_t desired_trailing = g_grandleon_camera_trailing_distance * dolly / 256;
    // Close zoom tilts to a dramatic diorama angle (-32 deg); wide zoom elevates
    // to a crisp tactical overview (-48 deg).
    std::int32_t pitch = (zoom == GRANDLEON_ZOOM_CLOSE ? -32 : zoom == GRANDLEON_ZOOM_WIDE ? -48 : -40) * 65536;
    std::int32_t fov = 45 * 65536;
    bool overview = false;
    const bool opening = s_stage_overview.active();
    const bool close_combat =
        (s_result_frames || s_camera_return_frames) && s_result_close_combat;
    const bool focus_impact = s_result_frames && (s_ability_area.next_impact
#ifdef GRANDLEON_MIPSYNC_SIGHT
        || (!s_combat_attacker && s_primary_impact)
#endif
    );
    const auto camera_tile = focus_impact ? s_combat_target_position : s_cursor;
    const int cursor_x = camera_tile.x * 2 + 1 - s_map_width;
    const int cursor_z = s_map_height - camera_tile.y * 2 - 1;
    bool distant_cursor = false;
    s_combat_pan_x = 0;
    if (s_result_frames && s_result_close_combat) {
        const sim::Position a = s_combat_attacker_position;
        const sim::Position b = s_combat_target_position;
        focus_x = ((a.x * 2 + 1 - s_map_width) +
                   (b.x * 2 + 1 - s_map_width)) * 65536 / 2;
        focus_z = ((s_map_height - a.y * 2 - 1) +
                   (s_map_height - b.y * 2 - 1)) * 65536 / 2;
        // Keep fighters below the health panels and put their feet on the
        // authored plate's foreground or the fallback combat floor.
        desired_height = (g_grandleon_combat_plate_indices[0] ? 11 : 9) * 65536;
        desired_trailing = 8 * 65536;
        if (!s_reduced_motion) {
            const int elapsed = s_result_duration - s_result_frames;
            const bool counter = result_counter_beat(elapsed);
            const int phase = elapsed - result_impact(counter);
            // Ease toward the receiving side on approach, hold the impact
            // for eight ticks, then reopen the two-shot before the counter.
            const int weight = std::clamp(std::min(phase + 16, 24 - phase), 0, 16);
            focus_x += (counter ? -2560 : 2560) * weight;
            fov -= weight * 16384;
            s_combat_pan_x = static_cast<std::int8_t>((counter ? 1 : -1) * (weight * 6 / 16));
        }
    } else {
        int x = clamp_camera_focus(cursor_x, s_map_width, half_x);
        int z = clamp_camera_focus(cursor_z, s_map_height, half_z);
        if (!opening && !close_combat) {
            // Hold the view between small moves, then recenter the crossed axis.
            // Use smoothed focus instead of raw orbiting camera->position[0] so yaw peek never drifts.
            const int visible_x = s_board_camera_focus.positioned
                ? s_board_camera_focus.x : (camera->position[0] / 65536);
            const int visible_z = s_board_camera_focus.positioned
                ? s_board_camera_focus.z : ((camera->position[2] - desired_trailing) / 65536);
            distant_cursor = outside_camera_range(cursor_x - visible_x, half_x) ||
                outside_camera_range(cursor_z - visible_z, half_z);
            if (s_board_camera_focus.positioned && !distant_cursor) {
                if (!outside_camera_range(cursor_x - s_board_camera_focus.x, half_x / 2))
                    x = s_board_camera_focus.x;
                if (!outside_camera_range(cursor_z - s_board_camera_focus.z, half_z / 2))
                    z = s_board_camera_focus.z;
            }
            s_board_camera_focus = {x, z, true};
        }
        focus_x = x * 65536;
        focus_z = z * 65536;
    }
    if (opening) {
        const auto blend = s_stage_overview.blend();
        const auto lerp = [blend](std::int32_t from, std::int32_t to) {
            return from + static_cast<std::int32_t>(
                static_cast<std::int64_t>(to - from) * blend / 65536);
        };
        const int above = overview_fit_height();
        if (!above) {
            // Keep local roof culling on maps where a wide terrain-only shot
            // would expose rooms the player hasn't entered.
            const auto far_x = view::StageOverview::far_edge(s_map_width, s_cursor.x);
            const auto far_y = view::StageOverview::far_edge(s_map_height, s_cursor.y);
            focus_x = lerp(clamp_camera_focus(far_x * 2 + 1 - s_map_width,
                s_map_width, half_x) * 65536, focus_x);
            focus_z = lerp(clamp_camera_focus(s_map_height - far_y * 2 - 1,
                s_map_height, half_z) * 65536, focus_z);
        } else {
            // Start top-down so the whole map fits before flying to the cursor.
            focus_x = lerp(0, focus_x);
            focus_z = lerp(0, focus_z);
            desired_height = lerp(above * 65536, desired_height);
            desired_trailing = lerp(0, desired_trailing);
            pitch = lerp(-90 * 65536, pitch);
            fov = lerp((overview_wide_lens() ? 105 : 85) * 65536, fov);
            overview = blend < 55705;
        }
    }
    const bool snap = s_reduced_motion || opening || s_overview_snap_home;
    const bool baked_handoff = s_baked_camera_handoff && distant_cursor &&
        !s_reduced_motion && !opening && !s_overview_snap_home;
    s_baked_camera_handoff = false;
    s_overview_snap_home = false;
    const std::int32_t previous_camera_x = camera->position[0];
    const std::int32_t previous_camera_y = camera->position[1];
    const std::int32_t previous_camera_z = camera->position[2];
    const std::int32_t target_yaw_q16 = (opening || close_combat) ? 0 : ((s_camera_yaw_step & 3) * 90 * 65536);
    if (snap || s_camera_yaw_q16 == target_yaw_q16) {
        s_camera_yaw_q16 = target_yaw_q16;
    } else {
        // Shortest-arc 360-degree interpolation for smooth 4-way tactical rotation.
        constexpr std::int32_t kFullTurn = 360 * 65536;
        constexpr std::int32_t kHalfTurn = 180 * 65536;
        std::int32_t delta = target_yaw_q16 - s_camera_yaw_q16;
        if (delta > kHalfTurn) delta -= kFullTurn;
        if (delta < -kHalfTurn) delta += kFullTurn;
        std::int32_t step_delta = delta / 4;
        if (step_delta == 0) step_delta = delta;
        s_camera_yaw_q16 += step_delta;
        if (s_camera_yaw_q16 < 0) s_camera_yaw_q16 += kFullTurn;
        if (s_camera_yaw_q16 >= kFullTurn) s_camera_yaw_q16 -= kFullTurn;
        const std::int32_t rem = target_yaw_q16 - s_camera_yaw_q16;
        if ((rem < 0 ? -rem : rem) < 65536) s_camera_yaw_q16 = target_yaw_q16;
    }
    std::int32_t goal_x = focus_x;
    std::int32_t goal_z = focus_z + desired_trailing;
    if (s_camera_yaw_q16 != 0) {
        // Quarter-circle sin lookup (0..90 deg in 15-deg steps, Q16) extended across all 4 quadrants.
        constexpr std::int32_t qsin[7] = {0, 16962, 32768, 46341, 56756, 63303, 65536};
        const auto sin_deg_q16 = [&](std::int32_t deg_q16) -> std::int32_t {
            constexpr std::int32_t kTurn = 360 * 65536;
            while (deg_q16 < 0) deg_q16 += kTurn;
            while (deg_q16 >= kTurn) deg_q16 -= kTurn;
            int sign = 1;
            if (deg_q16 >= 180 * 65536) { deg_q16 -= 180 * 65536; sign = -1; }
            if (deg_q16 > 90 * 65536) deg_q16 = 180 * 65536 - deg_q16;
            const std::int32_t scaled = deg_q16 / 15;
            const int idx = std::min(5, static_cast<int>(scaled >> 16));
            const std::int32_t frac = scaled - (idx << 16);
            const std::int32_t val = qsin[idx] + static_cast<std::int32_t>(
                (static_cast<std::int64_t>(frac) * (qsin[idx + 1] - qsin[idx])) >> 16);
            return sign * val;
        };
        const std::int32_t sin_q16 = sin_deg_q16(s_camera_yaw_q16);
        const std::int32_t cos_q16 = sin_deg_q16(s_camera_yaw_q16 + 90 * 65536);
        goal_x = focus_x + static_cast<std::int32_t>((static_cast<std::int64_t>(desired_trailing) * sin_q16) >> 16);
        goal_z = focus_z + static_cast<std::int32_t>((static_cast<std::int64_t>(desired_trailing) * cos_q16) >> 16);
    }
    const int pan_divisor = close_combat ? 4 : 2;
    camera->position[0] = snap
        ? goal_x : approach(camera->position[0], goal_x, pan_divisor);
    camera->position[1] = snap
        ? desired_height : approach(camera->position[1], desired_height);
    camera->position[2] = snap
        ? goal_z
        : approach(camera->position[2], goal_z, pan_divisor);
    camera->rotation[0] = pitch;
    camera->rotation[1] = s_camera_yaw_q16;
    camera->camera_fov = fov;
    s_static_camera_at_target = camera->position[0] == goal_x &&
        camera->position[1] == desired_height &&
        camera->position[2] == goal_z &&
        s_camera_yaw_q16 == target_yaw_q16;
    const bool camera_moved =
        camera->position[0] != previous_camera_x ||
        camera->position[1] != previous_camera_y ||
        camera->position[2] != previous_camera_z;
    s_scroll_plane_stable = !snap && !close_combat &&
        camera->position[1] == previous_camera_y &&
        camera->position[2] == previous_camera_z;
    if (GRANDLEON_SCROLL_FLOOR_INDEX != UINT32_MAX && camera_moved && !snap && !close_combat)
        s_baked_pan_ticks = baked_pan_linger_ticks;
    if (camera_moved) s_camera_settle_frames = 0;
    else if (s_camera_settle_frames < 8) ++s_camera_settle_frames;
    const std::int32_t camera_x = (camera->position[0] - (goal_x - focus_x)) / 65536;
    const std::int32_t camera_z = camera->position[2] / 65536;
    const std::int32_t camera_focus_z =
        (camera->position[2] - (goal_z - focus_z)) / 65536;
    // Keep the baked ground across short gaps in a pan. Stages without a
    // bake retain the existing transition for their reduced castle shapes.
    const bool scroll_scenery = g_grandleon_has_scroll_scenery && (!snap || baked_handoff) &&
        !close_combat && (GRANDLEON_SCROLL_FLOOR_INDEX != UINT32_MAX
            ? s_baked_pan_ticks != 0 : s_camera_settle_frames < 4U);
    s_scroll_scenery_active = scroll_scenery;
    const unsigned closest_page = update_scenery_view(
        camera_x, camera_focus_z, close_combat, scroll_scenery, half_x, half_z, overview);
    // Sample wind on the unit idle cadence, keeping packets reusable between
    // updates. Each page retains a fixed mesh so Mipsync can reserve the right
    // geometry-cache capacity, including after the opening camera sweep.
    if (!overview && !close_combat && g_grandleon_terrain_chunk_count != 0) {
        ps1_entity* foliage = grandleon_scene_mutable_entity(
            g_grandleon_foliage_entity_indices[closest_page]);
        if (foliage) {
            const auto wind_tick = (s_ambient_ticks / 2U) & ~3U;
            const auto wind = grandleon::view::ambient_wave_q12(wind_tick / 2U, 19U);
            foliage->position[0] = s_reduced_motion ? 0 : wind;
            foliage->position[2] = s_reduced_motion ? 0 : wind / 2;
        }
    }
    ps1_entity* combat_floor = grandleon_scene_mutable_entity(
        g_grandleon_combat_floor_entity_index
    );
    if (combat_floor) {
        combat_floor->mesh_enabled = close_combat && !g_grandleon_combat_plate_indices[0] ? 1 : 0;
        combat_floor->position[0] = focus_x;
        combat_floor->position[1] = -1024;
        combat_floor->position[2] = focus_z;
    }
    for (unsigned player = 0; player < 2; ++player) {
        ps1_entity* cursor = grandleon_scene_mutable_entity(
            g_grandleon_cursor_entity_indices[player]
        );
        if (cursor) {
            cursor->mesh_enabled = !s_stage_overview.active() &&
                !close_combat && player < s_local_players ? 1 : 0;
        }
    }
    animate_combat_units(snapshot);
    for (unsigned index = 0; index < g_grandleon_unit_count; ++index) {
        ps1_entity* unit = grandleon_scene_mutable_entity(
            g_grandleon_unit_entity_indices[index]
        );
        if (!unit) continue;
        const auto id = g_grandleon_unit_ids[index];
        const std::int32_t unit_x = unit->position[0] / 65536;
        const std::int32_t unit_z = unit->position[2] / 65536;
        const bool acting = s_result_frames && (id == s_combat_attacker || id == s_combat_target);
        const int fall = acting && !s_unit_on_board[index]
            ? static_cast<int>(s_result_duration - s_result_frames) - result_impact(id == s_combat_attacker)
            : -1;
#ifdef GRANDLEON_MIPSYNC_SIGHT
        const unsigned result_side = id == s_combat_attacker ? 0U : 1U;
        const bool falling = acting && !s_unit_on_board[index] && fall < 12 &&
            s_public_defeated[result_side];
        const bool visible = s_unit_visible[index] || falling ||
            (close_combat && acting && !s_public_defeated[result_side] && s_public_fighters[result_side]);
#else
        const bool falling = acting && !s_unit_on_board[index] && fall < 12 &&
            cell_visible(id == s_combat_attacker ? s_combat_attacker_position : s_combat_target_position,
                         snapshot.width);
        const bool visible = s_unit_visible[index] || falling;
#endif
        unit->mesh_enabled = close_combat ? acting && visible :
            (!overview && visible &&
             unit_x >= camera_x - half_x && unit_x <= camera_x + half_x &&
             unit_z >= camera_focus_z - half_z && unit_z <= camera_focus_z + half_z);
        if (!unit->mesh_enabled) continue;
        unit->rotation[1] = s_camera_yaw_q16;
        unit->rotation[2] = 0;
        const bool walking = s_motion.active && id == s_motion.unit;
        const bool dim = !acting && !walking && s_unit_acted[index];
        int tr = dim ? 132 : 255;
        int tg = dim ? 146 : 255;
        int tb = dim ? 166 : 255;
        if (!close_combat && g_grandleon_tile_light_count > 0u && s_map_width > 0 && s_map_height > 0) {
            const int tx = std::clamp((static_cast<int>(unit_x) + static_cast<int>(s_map_width)) / 2, 0, static_cast<int>(s_map_width) - 1);
            const int ty = std::clamp((static_cast<int>(s_map_height) - static_cast<int>(unit_z)) / 2, 0, static_cast<int>(s_map_height) - 1);
            const unsigned cell = static_cast<unsigned>(ty * s_map_width + tx);
            if (cell < g_grandleon_tile_light_count) {
                const int light = static_cast<int>(g_grandleon_tile_light[cell]);
                if (light < 200) {
                    const int shade = 200 - light;
                    tr = (tr * (256 - shade)) >> 8;
                    tg = (tg * (256 - shade * 7 / 8)) >> 8;
                    tb = (tb * (256 - shade * 5 / 8)) >> 8;
                } else if (light > 200) {
                    const int warmth = light - 200;
                    tr = std::min(255, tr + warmth / 2);
                    tg = std::min(255, tg + warmth / 4);
                    tb = std::max(0, tb - warmth / 4);
                }
            }
        }
        if (acting && !s_reduced_motion) {
            const bool counter = id == s_combat_attacker && s_combat_counter;
            const bool receiving = counter || id == s_combat_target;
            const int age = static_cast<int>(s_result_duration - s_result_frames) - result_impact(counter);
            if (receiving && age >= 0 && age < 4 && !(counter ? s_counter_missed : s_last_result_missed)) {
                tr = s_last_result_restored ? 143 : 255;
                tg = s_last_result_restored || age < 2 ? 255 : 166;
                tb = age < 2 ? 255 : 164;
            }
        }
        unit->color_r = static_cast<uint8_t>(std::clamp(tr, 0, 255));
        unit->color_g = static_cast<uint8_t>(std::clamp(tg, 0, 255));
        unit->color_b = static_cast<uint8_t>(std::clamp(tb, 0, 255));
        if (!walking) {
            const auto pose = falling && fall >= 0 ? unit_pose_hurt : combat_pose_for(id);
            apply_unit_art(index, *unit, pose, close_combat ? id == s_combat_target
                          : s_unit_facing_left[index], close_combat);
            if (falling && fall >= 0 && !s_reduced_motion)
                unit->scale[1] = unit->scale[1] * (12 - fall) / 12;
            const bool idle_pose = close_combat ? pose == unit_pose_idle && !falling
                : !s_result_frames && !s_camera_return_frames && !dim;
            if (idle_pose && !s_reduced_motion) {
                // The mesh's foot origin remains fixed during idle motion.
                const auto idle = view::idle_pose((s_ambient_ticks / 2U) & ~3U, id, true);
                unit->scale[1] = unit->scale[1] * idle.stretch_q12 / 4096;
                if (!close_combat) unit->rotation[2] = idle.lean_q12 * 917;
            }
        }
    }
    if (s_stage_overview.active()) return; // Do not count the intro as player scrolling.
    if (camera_x < s_camera_min_x) s_camera_min_x = camera_x;
    if (camera_x > s_camera_max_x) s_camera_max_x = camera_x;
    if (camera_z < s_camera_min_z) s_camera_min_z = camera_z;
    if (camera_z > s_camera_max_z) s_camera_max_z = camera_z;
}

void sync_scene(const sim::EncounterSnapshot& snapshot) {
    for (unsigned binding = 0; binding < g_grandleon_unit_count; ++binding) {
        ps1_entity* entity = grandleon_scene_mutable_entity(
            g_grandleon_unit_entity_indices[binding]
        );
        const sim::UnitSnapshot* unit = find_unit(
            snapshot, g_grandleon_unit_ids[binding]
        );
#ifdef GRANDLEON_MIPSYNC_SIGHT
        if (!entity) continue;
        if (!unit) {
            entity->mesh_enabled = 0;
            s_unit_visible[binding] = s_unit_on_board[binding] = s_unit_acted[binding] = false;
            continue;
        }
#else
        if (!entity || !unit) continue;
#endif
        s_unit_on_board[binding] = sim::on_board(*unit);
        s_unit_visible[binding] = unit_visible(*unit, snapshot.width);
        s_unit_acted[binding] = unit->has_acted && unit->side == snapshot.active_side;
        entity->mesh_enabled =
            s_unit_on_board[binding] && s_unit_visible[binding] ? 1 : 0;
        place_entity(
            *entity, unit->position, snapshot.width, snapshot.height, 3072
        );
    }
    for (unsigned player = 0; player < 2; ++player) {
        ps1_entity* cursor = grandleon_scene_mutable_entity(
            g_grandleon_cursor_entity_indices[player]
        );
        if (cursor) {
            cursor->mesh_enabled = !s_stage_overview.active() && player < s_local_players ? 1 : 0;
            place_entity(
                *cursor, s_player_cursors[player],
                snapshot.width, snapshot.height, 0
            );
        }
    }
    for (unsigned index = 0; index < g_grandleon_deployment_entity_count;
         ++index) {
        ps1_entity* marker = grandleon_scene_mutable_entity(
            g_grandleon_deployment_entity_indices[index]
        );
        // The region is an orientation aid. A selected unit instead shows
        // its own legal destinations, and scouting leaves the board clear.
        if (marker) marker->mesh_enabled = snapshot.deploying && !s_selected && !s_scouting;
    }
    sync_visibility_entities(false);
}

bool advance_board_motion() {
    if (!s_motion.active) return false;
    unsigned steps = s_ai_active && grandleon_platform_fast_held(s_local_players) ? 3U : 1U;
    while (steps-- && s_motion.frame < s_motion.total_frames) {
        ++s_motion.frame;
        if (s_motion.reveals_terrain && s_motion.frame % board_slide_frames_per_tile == 0U) {
            const unsigned completed_steps = s_motion.frame / board_slide_frames_per_tile;
            const auto reached = s_motion.route[completed_steps - 1U];
            const auto cell = static_cast<std::size_t>(reached.y * s_map_width + reached.x);
            (void)reveal_visual_visibility_at(cell);
        }
    }
    if (s_motion.frame >= s_motion.total_frames) {
        psx::Line().text("MIPSYNC_MOVE_SETTLED unit=")
            .hex64(s_motion.unit).text(" steps=")
            .decimal(s_motion.route_count).flush();
        s_motion.active = false;
        (void)update_visual_visibility(s_snapshot);
        sync_scene(s_snapshot);
        (void)activate_pending_battle_moment();
    } else {
        pose_board_motion();
    }
    return true;
}

#ifdef GRANDLEON_MIPSYNC_HISTORY_TRIAL
std::uint16_t history_binding(sim::UnitId id) {
    for (unsigned index = 0; index < g_grandleon_unit_count; ++index) {
        if (g_grandleon_unit_ids[index] == id) return static_cast<std::uint16_t>(index);
    }
    return UINT16_MAX;
}

void record_battle_history(const sim::Event& event) {
    const bool strike = event.type == sim::EventType::unit_damaged;
    const bool restored = event.type == sim::EventType::unit_restored;
    if (!strike && !restored && event.type != sim::EventType::attack_missed) return;
    if (!event.related_unit_id) return;

    // Use the public state before the action, even if it defeated or revealed
    // one of the participants. An anonymous impact cannot identify its source.
    const auto* source = find_unit(s_snapshot, event.related_unit_id);
    const auto* target = find_unit(s_snapshot, event.unit_id);
    const int width = s_snapshot.width;
    if (!source || !target || !unit_visible(*source, width) ||
        !unit_visible(*target, width) || !cell_visible(event.position, width)) return;

    const auto source_index = history_binding(source->id);
    const auto target_index = history_binding(target->id);
    if (source_index == UINT16_MAX || target_index == UINT16_MAX) return;
    s_history[s_history_next] = {
        source_index, target_index, event.amount, strike ? event.applied_damage() : event.amount,
        static_cast<std::uint8_t>(strike ? GRANDLEON_HISTORY_STRIKE :
            restored ? GRANDLEON_HISTORY_RESTORED : GRANDLEON_HISTORY_MISS)
    };
    s_history_next = (s_history_next + 1U) % history_capacity;
    if (s_history_count < history_capacity) ++s_history_count;
}
#endif

void begin_result(const sim::Command& command, const sim::CommandResult& result) {
    auto& area = s_ability_area;
    area.targets.clear();
    area.next_impact = 0;
    s_combat_attacker = command.unit_id;
    s_combat_target = command.target_id;
    s_combat_counter = false;
    s_result_combat_audio = command.type != sim::CommandType::use_item
#ifdef GRANDLEON_MIPSYNC_SIGHT
        && command.unit_id != 0U
#endif
    ;
    s_counter_missed = false;
    s_last_result_missed = false;
    s_last_result_restored = false;
    s_primary_impact = false;
    s_last_result_damage = 0;
    s_last_result_counter_damage = 0;
    for (const auto& event : result.events) {
        if (event.type != sim::EventType::unit_damaged && event.type != sim::EventType::unit_restored &&
            event.type != sim::EventType::attack_missed) continue;
        const auto amount = event.type == sim::EventType::unit_damaged
            ? event.applied_damage() : event.amount;
        if (!s_combat_target && cell_visible(event.position, s_snapshot.width))
            s_combat_target = event.unit_id;
        if (command.type == sim::CommandType::attack && event.unit_id == s_combat_attacker &&
            event.related_unit_id == s_combat_target) {
            s_combat_counter = true;
            s_counter_missed = event.type == sim::EventType::attack_missed;
            s_last_result_counter_damage = amount;
        } else if (event.unit_id == s_combat_target && event.related_unit_id == s_combat_attacker) {
            s_primary_impact = true;
            s_last_result_missed = event.type == sim::EventType::attack_missed;
            s_last_result_restored = event.type == sim::EventType::unit_restored;
            s_last_result_damage = amount;
        } else if (command.type == sim::CommandType::ability &&
                   event.related_unit_id == s_combat_attacker &&
                   cell_visible(event.position, s_snapshot.width)) {
            const auto* victim = find_unit(s_snapshot, event.unit_id);
            if (victim) area.targets.push_back({victim->position,
                {victim->health, victim->maximum_health, 0}, victim->id, event.type, amount});
        }
    }
    const auto* attacker = find_unit(s_snapshot, s_combat_attacker);
    const auto* target = find_unit(s_snapshot, s_combat_target);
    s_combat_callout = nullptr;
    s_combat_canonical_name = nullptr;
    if (command.type == sim::CommandType::attack && attacker) {
        const auto weapon = command.weapon_id != 0U ? command.weapon_id :
            (attacker->weapon_ids.empty() ? 0U : attacker->weapon_ids.front());
        if (weapon) {
            s_combat_callout = grandleon_generated_equipment_name(s_language_index,
                static_cast<unsigned>(grandleon::core::ContentCategory::weapon), weapon);
            s_combat_canonical_name = grandleon_generated_equipment_name(0U,
                static_cast<unsigned>(grandleon::core::ContentCategory::weapon), weapon);
        }
    } else if (command.type == sim::CommandType::ability) {
        s_combat_callout = grandleon_generated_ability_name(s_language_index, command.ability_id);
        s_combat_canonical_name = grandleon_generated_ability_name(0U, command.ability_id);
    }
    s_combat_attacker_position = attacker ? attacker->position : command.destination;
    s_combat_target_position = target ? target->position : command.destination;
    s_combat_health_before[0] = attacker ? attacker->health : 0;
    s_combat_health_before[1] = target ? target->health : 0;
#ifdef GRANDLEON_MIPSYNC_SIGHT
    const sim::UnitSnapshot* exposed[]{attacker, target};
    for (unsigned side = 0; side < 2; ++side) {
        s_public_fighters[side].reset();
        s_public_defeated[side] = false;
        if (!exposed[side]) continue;
        auto& fighter = s_public_fighters[side].emplace(*exposed[side]);
        for (const auto& event : result.events) {
            if (event.unit_id != fighter.id) continue;
            if (event.type == sim::EventType::unit_damaged)
                fighter.health = std::max(0, fighter.health - event.applied_damage());
            if (event.type == sim::EventType::unit_defeated) {
                fighter.health = 0;
                s_public_defeated[side] = true;
            }
        }
    }
#endif
    s_counter_sound_cue = target && target->minimum_reach > 1U
        ? GRANDLEON_SOUND_BOW : GRANDLEON_SOUND_BLADE;
    s_result_close_combat = s_result_combat_audio && s_close_combat_enabled &&
        target && target != attacker && attacker &&
        unit_visible(*attacker, s_snapshot.width) && unit_visible(*target, s_snapshot.width);
    s_result_duration = s_result_close_combat ? close_combat_frames : result_only_frames;
    s_result_frames = s_result_duration;
    s_hit_stop = 0U;
    s_camera_return_frames = 0;
}

camp::PersistentEntityId campaign_member_for_unit(const void*, sim::UnitId unit) {
    const auto source = grandleon_generated_unit_source(unit);
    for (const auto& member : grandleon_generated_campaign_members()) {
        if (member.source_id == source) return {member.persistent_id};
    }
    return {};
}

void retain_battle_event(const sim::Event& event) {
    if (character::inventory_consequence_event(event.type) ||
        character::route_consequence_event(event.type) ||
        character::retain_experience_event(s_battle_events, event, grandleon_generated_has_healing_rewards)) {
        s_battle_events.push_back(event);
    }
}

#ifdef GRANDLEON_MIPSYNC_MERCHANT
void log_merchant(const char* phase, sim::UnitId buyer = 0U) {
    const auto offer = s_journaled_battle->merchant_status();
    if (!offer) return;
    psx::Line().text("MIPSYNC_MERCHANT ").text(phase).text(" hash=").hex64(s_created->encounter.canonical_hash())
        .text(" actions=").decimal(s_journaled_battle->action_count()).text(" gold=").decimal(offer->gold)
        .text(" stock=").decimal(offer->remaining).flush();
    const auto* actor = find_unit(s_snapshot, buyer);
    if (!actor) return;
    const auto item = std::find_if(actor->carried_inventory.begin(), actor->carried_inventory.end(), [&](const auto& stack) {
        return stack.category == grandleon::core::ContentCategory::item && stack.content_id == offer->offer.item_id;
    });
    psx::Line().text("MIPSYNC_MERCHANT_BUYER seat=").decimal(actor->local_player)
        .text(" x=").signed_decimal(actor->position.x).text(" y=").signed_decimal(actor->position.y)
        .text(" acted=").decimal(actor->has_acted).text(" points=").decimal(sim::action_points_left(s_snapshot, buyer))
        .text(" items=").decimal(item == actor->carried_inventory.end() ? 0U : item->quantity).flush();
}
#endif

bool apply_command(
    const sim::Command& command, const char* action,
    sim::EncounterSnapshot* after
#ifdef GRANDLEON_MIPSYNC_BATTLE_JOURNAL
    , std::uint8_t buying_player = 0U
#endif
) {
    if (command.type == sim::CommandType::move) {
#ifdef GRANDLEON_MIPSYNC_SIGHT
        const auto* actor = find_unit(s_snapshot, command.unit_id);
        if (actor && actor->side == sim::Side::second)
            plan_board_motion(s_created->encounter.snapshot(), command.unit_id, command.destination);
        else
#endif
        plan_board_motion(s_snapshot, command.unit_id, command.destination);
    }
    sim::CommandResult result =
#ifdef GRANDLEON_MIPSYNC_BATTLE_JOURNAL
        s_journaled_battle ? s_journaled_battle->apply(s_created->encounter, {command, buying_player}) :
#endif
        s_created->encounter.apply(command);
#ifdef GRANDLEON_WEAPON_CONDITION
    if (s_journaled_battle) {
        psx::Line().text("MIPSYNC_WORN_COMMAND ").text(result ? "accepted" : sim::error_name(result.error).data())
            .text(" command=").decimal(static_cast<unsigned>(command.type))
            .text(" copy=").hex64(command.weapon_copy_id).text(" ground=").hex64(command.ground_item_id)
            .text(" hash=").hex64(s_created->encounter.canonical_hash())
            .text(" actions=").decimal(s_journaled_battle->action_count()).flush();
    }
#endif
    if (!result) {
        if (!s_ai_active) grandleon_audio_cue(GRANDLEON_SOUND_REFUSE);
        s_motion = {};
#ifdef GRANDLEON_MIPSYNC_BATTLE_JOURNAL
        if (result.error == sim::CommandError::checkpoint_failed || buying_player != 0U) s_battle_journal_error = result.error;
#endif
#ifdef GRANDLEON_MIPSYNC_SIGHT
        if (find_unit(s_snapshot, command.unit_id))
#endif
        psx::Line().text("MIPSYNC_SIM_REJECT action=").text(action)
            .text(" error=").decimal(static_cast<unsigned>(result.error)).flush();
        return false;
    }
#ifdef GRANDLEON_MIPSYNC_SIGHT
    auto presented_command = command;
    auto projected = observe_battle_sight(s_created->encounter.snapshot());
    for (const auto& event : result.events) retain_battle_event(event);
    result = client::BattleSight::events(result, s_snapshot, projected);
    const auto visible_after = [&](sim::Position tile) {
        return projected.player_sight[tile.y * projected.width + tile.x] == sim::SightTile::visible;
    };
    if (s_motion.active && (!visible_after(s_motion.from) ||
        !std::all_of(s_motion.route.begin(), s_motion.route.begin() + s_motion.route_count, visible_after))) {
        // The old sight can keep an allied step in view while the step itself
        // replaces that view. Enemy movement may only use shared endpoints.
        const auto* actor = find_unit(s_snapshot, command.unit_id);
        if (!actor || actor->side == sim::Side::second) s_motion = {};
    }
    if (!find_unit(s_snapshot, command.unit_id)) {
        presented_command.unit_id = 0U;
        presented_command.destination = {};
    }
    if (!find_unit(s_snapshot, command.target_id)) presented_command.target_id = 0U;
    const bool sight_changed = projected.player_sight != s_snapshot.player_sight ||
        projected.units.size() != s_snapshot.units.size();
#else
    const auto& presented_command = command;
#endif
    if ((command.type == sim::CommandType::attack || command.type == sim::CommandType::ability)
#ifdef GRANDLEON_MIPSYNC_SIGHT
        && presented_command.unit_id
#endif
    ) {
        unsigned cue = GRANDLEON_SOUND_BLADE;
        if (command.type == sim::CommandType::ability) {
            cue = GRANDLEON_SOUND_HEAVY;
            for (const auto& ability : s_created->encounter.abilities()) {
                if (ability.id != command.ability_id) continue;
                cue = ability.kind == sim::AbilityKind::restore ? GRANDLEON_SOUND_HEALING
                    : ability.damage_type == sim::DamageType::magical ? GRANDLEON_SOUND_ARCANE : GRANDLEON_SOUND_HEAVY;
                break;
            }
        } else {
            for (const auto& weapon : s_created->encounter.weapons()) {
                if (weapon.id == command.weapon_id) {
                    cue = weapon.minimum_reach > 1U ? GRANDLEON_SOUND_BOW : GRANDLEON_SOUND_BLADE;
                    break;
                }
            }
            if (command.weapon_id == 0U) {
                for (const auto& unit : s_snapshot.units) {
                    if (unit.id == command.unit_id && unit.minimum_reach > 1U) cue = GRANDLEON_SOUND_BOW;
                }
            }
        }
        s_attack_sound_cue = cue;
    } else if (command.type == sim::CommandType::move
#ifdef GRANDLEON_MIPSYNC_SIGHT
               && s_motion.active
#endif
    ) grandleon_audio_cue(GRANDLEON_SOUND_MOVE);
    else if (command.type == sim::CommandType::use_item) grandleon_audio_cue(GRANDLEON_SOUND_ITEM);
    else if (command.type == sim::CommandType::talk) grandleon_audio_cue(GRANDLEON_SOUND_TALK);
    queue_event_moments(result.events);
    for (const auto& event : result.events) {
#ifdef GRANDLEON_MIPSYNC_HISTORY_TRIAL
        record_battle_history(event);
#endif
#ifndef GRANDLEON_MIPSYNC_SIGHT
        retain_battle_event(event);
#endif
        if (event.type == sim::EventType::unit_endured) grandleon_audio_cue(GRANDLEON_SOUND_ENDURE);
        if (event.type == sim::EventType::encounter_completed)
            grandleon_audio_cue(event.outcome == sim::Outcome::first_side_won
                ? GRANDLEON_SOUND_VICTORY : GRANDLEON_SOUND_DEFEAT);
        if (event.type != sim::EventType::hidden_item_found) continue;
        s_discovery = event;
        s_discovery_tick = s_ambient_ticks;
        psx::Line().text("MIPSYNC_HIDDEN_ITEM x=").decimal(event.position.x)
            .text(" y=").decimal(event.position.y)
            .text(" on_ground=").decimal(event.ground_item_id != 0U).flush();
    }
    if (command.type == sim::CommandType::attack || command.type == sim::CommandType::ability ||
        command.type == sim::CommandType::use_item) {
#ifdef GRANDLEON_MIPSYNC_SIGHT
        if (!result.events.empty())
#endif
            begin_result(presented_command, result);
    }
#ifdef GRANDLEON_MIPSYNC_SIGHT
    s_snapshot = std::move(projected);
    if (sight_changed) log_battle_sight("update");
    if (command.type == sim::CommandType::attack && !presented_command.unit_id && s_result_frames &&
        s_primary_impact)
        psx::Line().text("MIPSYNC_SIGHT anonymous_damage=").decimal(s_last_result_damage).flush();
#else
    s_snapshot = s_created->encounter.snapshot();
#endif
#ifdef GRANDLEON_MIPSYNC_MERCHANT
    if (buying_player != 0U) log_merchant("purchase", command.unit_id);
#endif
    s_legal.mode = InputMode::browse;
    s_ability_area.actor = 0;
    s_threat.invalidate();
    s_initiative_dirty = true;
    if (!s_motion.active) (void)update_visual_visibility(s_snapshot);
    sync_scene(s_snapshot);
    pose_board_motion();
    if (after) *after = s_snapshot;
    return true;
}

bool apply_wait(sim::UnitId id, const char* action, sim::EncounterSnapshot* after) {
    sim::Command command{};
    command.type = sim::CommandType::wait;
    command.unit_id = id;
    return apply_command(command, action, after);
}

const grandleon_generated_behavior* behavior_for(sim::UnitId id) {
    for (const auto& binding : grandleon_generated_behaviors(s_local_players)) {
        if (binding.unit_id == id) return &binding;
    }
    return nullptr;
}

void finish_side_if_needed(const sim::EncounterSnapshot& snapshot) {
    const bool was_ai_active = s_ai_active;
    s_ai_active = snapshot.active_side == sim::Side::second &&
        snapshot.outcome == sim::Outcome::ongoing;
    if (was_ai_active != s_ai_active) {
        s_turn_banner = TurnBanner::pending;
    }
    if (was_ai_active && !s_ai_active &&
        snapshot.outcome == sim::Outcome::ongoing) {
        s_cursor = s_player_cursors[s_focus_player];
        psx::Line().text("MIPSYNC_CAMERA_RETURN player=")
            .decimal(s_focus_player + 1U).text(" x=").signed_decimal(s_cursor.x)
            .text(" y=").signed_decimal(s_cursor.y).flush();
    }
    if (snapshot.outcome != sim::Outcome::ongoing && !snapshot.collecting_loot) {
        s_ai_active = false;
        s_selected = 0;
        s_mode = InputMode::browse;
    }
}

bool update_ai() {
    if (!s_ai_active) return false;
    if (s_snapshot.active_side != sim::Side::second ||
        s_snapshot.outcome != sim::Outcome::ongoing) {
        s_ai_active = false;
        return false;
    }
    if (s_ai_delay > 0) {
        const unsigned elapsed = grandleon_platform_fast_held(s_local_players) ? 5U : 1U;
        s_ai_delay -= std::min(s_ai_delay, elapsed);
        return false;
    }
#ifdef GRANDLEON_MIPSYNC_SIGHT
    sim::EncounterSnapshot snapshot = s_created->encounter.snapshot();
#else
    sim::EncounterSnapshot snapshot = s_snapshot;
#endif
    const sim::UnitSnapshot* actor = snapshot.active_unit_id != 0 ?
        find_unit(snapshot, snapshot.active_unit_id) : nullptr;
    if (!actor) {
        for (const auto& unit : snapshot.units) {
            if (unit.side == sim::Side::second && sim::on_board(unit) &&
                !unit.has_acted) {
                actor = &unit;
                break;
            }
        }
    }
    if (!actor) return false;
    const grandleon_generated_behavior* binding = behavior_for(actor->id);
    const tac::Behavior behavior = binding ? binding->behavior : tac::Behavior::hold;
    static const std::vector<sim::Position> no_patrol;
    const std::vector<sim::Position>& patrol = binding ? binding->patrol : no_patrol;
    tac::Plan plan = tac::decide(
        snapshot, actor->id, behavior, patrol,
        s_created->encounter.abilities(), s_created->encounter.weapons()
    );
    if (!plan.actionable) {
        plan.actionable = true;
        plan.command.type = sim::CommandType::wait;
        plan.command.unit_id = actor->id;
    }
    const sim::Position actor_position = actor->position;
    const auto actor_id = actor->id;
#ifdef GRANDLEON_MIPSYNC_SIGHT
    const bool actor_visible = find_unit(s_snapshot, actor_id) != nullptr;
#endif
    const char* action = plan.command.type == sim::CommandType::move ? "ai_move" :
        plan.command.type == sim::CommandType::attack ? "ai_attack" :
        plan.command.type == sim::CommandType::ability ? "ai_ability" : "ai_wait";
    if (!apply_command(plan.command, action, &snapshot)) {
#ifdef GRANDLEON_MIPSYNC_BATTLE_JOURNAL
        if (s_battle_journal_error == sim::CommandError::checkpoint_failed) return false;
#endif
        if (!apply_wait(actor_id, "ai_fallback_wait", &snapshot)) return false;
    } else if (plan.command.type == sim::CommandType::attack) {
        ++s_attack_count;
    } else if (plan.command.type == sim::CommandType::ability) {
        ++s_ability_count;
    }
#ifdef GRANDLEON_MIPSYNC_SIGHT
    if (actor_visible && find_unit(s_snapshot, actor_id)) s_cursor = actor_position;
    s_ai_delay = s_motion.active || s_result_frames ? 10U : 0U;
#else
    ++s_ai_command_count;
    s_cursor = actor_position;
    s_ai_delay = 10;
#endif
    finish_side_if_needed(snapshot);
    if (!s_ai_active) {
        s_selected = 0;
        s_mode = InputMode::browse;
#ifndef GRANDLEON_MIPSYNC_SIGHT
        psx::Line().text("MIPSYNC_SIM_PROOF select=").decimal(s_select_count)
            .text(" move=").decimal(s_move_count).text(" wait=")
            .decimal(s_wait_count).text(" attack=").decimal(s_attack_count)
            .text(" ability=").decimal(s_ability_count).text(" p_attack=")
            .decimal(s_player_attack_count).text(" p_ability=")
            .decimal(s_player_ability_count).text(" p_item=")
            .decimal(s_player_item_count).text(" p_talk=")
            .decimal(s_player_talk_count).text(" ai=")
            .decimal(s_ai_command_count).text(" hash=")
            .hex64(s_created->encounter.canonical_hash()).flush();
#endif
    }
    return true;
}

void move_cursor(sim::Position& cursor, std::uint16_t pressed, const sim::EncounterSnapshot& snapshot) {
    int dx = 0, dy = 0;
    if (pressed & pad_left) --dx;
    if (pressed & pad_right) ++dx;
    if (pressed & pad_up) --dy;
    if (pressed & pad_down) ++dy;
    // Rotate D-pad input by the active 4-way camera quadrant so movement
    // always matches screen Up/Down/Left/Right.
    const int quad = s_camera_yaw_step & 3;
    int rx = dx, ry = dy;
    if (quad == 1) { rx = dy; ry = -dx; }
    else if (quad == 2) { rx = -dx; ry = -dy; }
    else if (quad == 3) { rx = -dy; ry = dx; }
    cursor.x += rx;
    cursor.y += ry;
    if (cursor.x < 0) cursor.x = 0;
    if (cursor.y < 0) cursor.y = 0;
    if (cursor.x >= snapshot.width) cursor.x = snapshot.width - 1;
    if (cursor.y >= snapshot.height) cursor.y = snapshot.height - 1;
}

bool simultaneous_cursor_moves(std::uint16_t first, std::uint16_t second) {
    return first && second && ((first | second) & ~pad_directions) == 0U;
}

ActionMenu action_menu(
    const sim::UnitSnapshot* actor, const sim::EncounterSnapshot& snapshot
) {
    ActionMenu menu;
    if (!actor) return menu;
    const auto has_attack = [&](sim::ContentId weapon) {
        return std::any_of(snapshot.units.begin(), snapshot.units.end(), [&](const auto& target) {
            return unit_visible(target, snapshot.width) &&
                battle_attack_forecast(snapshot, actor->id, target.id, weapon);
        });
    };
#ifdef GRANDLEON_WEAPON_CONDITION
    const auto here = [&](const auto& pile) { return pile.position == actor->position; };
    const auto append_ground = [&](const auto& pile, unsigned number) {
        menu.append_copy(ActionKind::pick_up, pile.stack, pile.id,
            pile.condition.copy_id, pile.condition.uses, static_cast<std::uint16_t>(number));
    };
    if (s_mode == InputMode::pack && s_pack_ground_list) {
        const auto offset = s_pack_page * pack_page_size;
        unsigned total = 0;
        for (const auto& pile : snapshot.ground_items) {
            if (!here(pile)) continue;
            const auto index = total++;
            if (index >= offset && index < offset + pack_page_size) append_ground(pile, total);
        }
        if (total > pack_page_size)
            menu.append(ActionKind::next_page, offset + pack_page_size < total ? s_pack_page + 1 : 0);
        menu.append(ActionKind::leave);
        return menu;
    }
#endif
    if (s_mode == InputMode::pack) {
        if (s_pack_ground) {
            for (const auto& pile : snapshot.ground_items) {
                if (pile.id == s_pack_ground && pile.position == actor->position &&
                    (!actor->states_carry_capacity || sim::carried_count(actor->carried_inventory) < actor->carry_capacity)) {
#ifdef GRANDLEON_WEAPON_CONDITION
                    append_ground(pile, 1);
#else
                    menu.append(ActionKind::pick_up, pile.stack.content_id, pile.stack.category, pile.id, pile.stack.quantity);
#endif
                    break;
                }
            }
        }
#ifdef GRANDLEON_WEAPON_CONDITION
        const auto offset = s_pack_page * pack_page_size;
        menu.choices.reserve(pack_page_size + 3);
        unsigned total = 0;
        std::uint16_t number = 0;
        sim::ContentId last_weapon = 0;
        bool can_strike = false;
        sim::visit_carried_entries(*actor, [&](const auto& entry) {
            ++number;
            if (s_pack_weapons) {
                if (entry.stack.category != grandleon::core::ContentCategory::weapon ||
                    (entry.condition.copy_id != 0 && entry.condition.uses == 0)) return;
                if (last_weapon != entry.stack.content_id) {
                    last_weapon = entry.stack.content_id;
                    can_strike = has_attack(last_weapon);
                }
                if (!can_strike) return;
            }
            const auto index = total++;
            if (index < offset || index >= offset + pack_page_size) return;
            const auto kind = s_pack_weapons ? ActionKind::attack :
                s_pack_ground ? ActionKind::exchange : ActionKind::drop;
            menu.append_copy(kind, entry.stack, s_pack_ground, entry.copy_selector, entry.condition.uses, number);
        });
        if (total > pack_page_size)
            menu.append(ActionKind::next_page, offset + pack_page_size < total ? s_pack_page + 1 : 0);
#else
        for (const auto& stack : actor->carried_inventory) {
            menu.append(s_pack_ground ? ActionKind::exchange : ActionKind::drop,
                        stack.content_id, stack.category, s_pack_ground, stack.quantity);
        }
#endif
        menu.append(ActionKind::leave);
        return menu;
    }
    if (snapshot.inventory_mode == sim::InventoryMode::carried) {
        if (!actor->carried_inventory.empty()) menu.append(ActionKind::pack);
#ifdef GRANDLEON_WEAPON_CONDITION
        if (std::count_if(snapshot.ground_items.begin(), snapshot.ground_items.end(), here) > pack_page_size)
            menu.append(ActionKind::ground_menu);
        else {
            unsigned number = 0;
            for (const auto& pile : snapshot.ground_items)
                if (here(pile)) append_ground(pile, ++number);
        }
#else
        for (const auto& pile : snapshot.ground_items) {
            if (pile.position == actor->position)
                menu.append(ActionKind::pick_up, pile.stack.content_id, pile.stack.category, pile.id, pile.stack.quantity);
        }
#endif
    }
    if (snapshot.collecting_loot) {
        menu.append(ActionKind::finish_collection);
        return menu;
    }
#ifdef GRANDLEON_MIPSYNC_MERCHANT
    if (snapshot.battle_merchant && s_journaled_battle) {
        const sim::Position tile{snapshot.battle_merchant->x, snapshot.battle_merchant->y};
        const int dx = tile.x - actor->position.x;
        const int dy = tile.y - actor->position.y;
        const bool beside = (dx == 0 && (dy == 1 || dy == -1)) || (dy == 0 && (dx == 1 || dx == -1));
        if (beside && cell_visible(tile, snapshot.width))
            menu.append(ActionKind::merchant);
    }
#endif
    const auto offer_attack = [&](sim::ContentId weapon) {
        if (has_attack(weapon)) menu.append(ActionKind::attack, weapon, grandleon::core::ContentCategory::weapon);
    };
#ifdef GRANDLEON_WEAPON_CONDITION
    if (!actor->weapon_condition.empty()) {
        if (std::any_of(actor->weapon_ids.begin(), actor->weapon_ids.end(), has_attack))
            menu.append(ActionKind::weapon_menu);
    } else
#endif
    if (actor->weapon_ids.size() > 1) {
        for (const auto weapon : actor->weapon_ids) offer_attack(weapon);
    } else offer_attack(0);
    for (const sim::ContentId ability : actor->ability_ids) {
        menu.append(ActionKind::ability, ability);
    }
    for (std::size_t index = 0; index < actor->item_ids.size() &&
         index < actor->item_counts.size(); ++index) {
        if (actor->item_counts[index] == 0U) continue;
        const sim::ItemForecast forecast = sim::forecast_item(
            snapshot, actor->id, actor->id,
            s_created->encounter.items(), actor->item_ids[index]
        );
        if (forecast &&
            (forecast.kind != sim::ItemKind::restore || forecast.restored > 0)) {
            menu.append(ActionKind::item, actor->item_ids[index]);
        }
    }
    for (const sim::UnitSnapshot& target : snapshot.units) {
        if (unit_visible(target, snapshot.width) &&
            sim::forecast_talk(snapshot, actor->id, target.id)) {
            menu.append(ActionKind::talk);
            break;
        }
    }
    menu.append(ActionKind::wait);
    return menu;
}

const grandleon_generated_campaign_node* active_campaign_node() {
    if (!s_campaign_save.state.progress.active) return nullptr;
    return grandleon_generated_campaign_node_for(
        s_campaign_save.state.progress.active_node.stable_id
    );
}

bool active_node_is(std::uint64_t id) {
    return s_campaign_save.state.progress.active &&
        s_campaign_save.state.progress.active_node.stable_id == id;
}

bool advance_story() {
    const std::uint64_t source = s_campaign_save.state.progress.active
        ? s_campaign_save.state.progress.active_node.stable_id
        : grandleon_generated_current_encounter_id;
    std::vector<camp::CampaignOutcomeOperation> operations;
    const std::vector<std::uint64_t> joined = append_recruitment_at(
        source, operations
    );
    character::append_item_grants(operations, s_campaign_graph.campaign.package_id,
        grandleon_generated_campaign_grants(), source);
    const camp::NodeCompletion completion = camp::complete_node(
        s_campaign_save.state, s_campaign_graph,
        outcome_batch(source, std::move(operations))
    );
    if (!completion) {
        psx::Line().text("MIPSYNC_CAMPAIGN_ADVANCE_FAIL error=")
            .decimal(static_cast<unsigned>(completion.error)).flush();
        return false;
    }
    queue_player_names(joined);
    return save_campaign();
}

bool complete_battle(bool victory, bool force_pending = false) {
    s_battle_rewards.clear();
    s_battle_reward_offset = 0;
#ifdef GRANDLEON_MIPSYNC_SIGHT
    const auto settled = s_created->encounter.snapshot();
#else
    const auto& settled = s_snapshot;
#endif
    std::vector<camp::CampaignOutcomeOperation> operations;
    if (!force_pending) {
        std::vector<character::BoardUnitType> fielded;
        fielded.reserve(settled.units.size());
        for (const auto& unit : settled.units) {
            fielded.push_back({unit.id, unit.unit_type_id, unit.side});
        }
        auto experience = character::derive_roster_experience(
            s_campaign_save.state, fielded, s_battle_events,
            outcome_source(grandleon_generated_current_encounter_id),
            {nullptr, campaign_member_for_unit, [](const void*, std::uint64_t role) {
                return grandleon_generated_progression(role);
            }}
        );
        if (!experience) {
            psx::Line().text("MIPSYNC_CAMPAIGN_XP_FAIL error=")
                .text(character::progression_source_error_name(experience.error).data()).flush();
            return false;
        }
        s_battle_rewards = std::move(experience.rewards);
        operations = std::move(experience.operations);
#ifdef GRANDLEON_MIPSYNC_MERCHANT
        const auto* merchant = settled.battle_merchant ? &*settled.battle_merchant : nullptr;
        if (!client::append_merchant_charges(s_campaign_save.state, merchant, {nullptr, campaign_member_for_unit},
                                            s_battle_events, operations)) return false;
#endif
        character::append_inventory_consequences(operations, s_campaign_graph.campaign.package_id, s_battle_events,
            grandleon_generated_carried_inventory() ? sim::InventoryMode::carried : sim::InventoryMode::legacy,
            [](sim::UnitId unit) { return campaign_member_for_unit(nullptr, unit); });
#ifdef GRANDLEON_WEAPON_CONDITION
        if (!character::append_weapon_copy_consequences(operations, s_campaign_save.state,
                s_campaign_graph.campaign.package_id, settled,
                [](sim::UnitId unit) { return campaign_member_for_unit(nullptr, unit); })) return false;
#endif
        character::append_event_consequences(operations, s_campaign_graph.campaign.package_id, s_battle_events);
    }
    if (!force_pending) {
        for (const auto& unit : settled.units) {
            if (unit.health > 0 || !unit.arrived || unit.departed) continue;
            const auto source_id = grandleon_generated_unit_source(unit.id);
            for (const auto& member : grandleon_generated_campaign_members()) {
                if (member.source_id == source_id && character::permanent_member_loss(
                        member.rules.defeat_policy, grandleon_generated_permanent_loss())) {
                    operations.push_back(camp::record_permanent_death({member.persistent_id},
                        grandleon_generated_carried_inventory() ? camp::DeathInventory::require_empty
                                                               : camp::DeathInventory::return_to_supplies));
                }
            }
        }
    }
    if (force_pending) {
        for (const std::uint64_t objective : grandleon_generated_objective_ids()) {
            operations.push_back(camp::record_objective(
                content_ref(grandleon::core::ContentCategory::objective,
                            objective),
                victory ? camp::ObjectiveOutcome::satisfied
                        : camp::ObjectiveOutcome::failed
            ));
        }
    } else for (const sim::ObjectiveResult& objective : settled.objectives) {
        if (objective.state == sim::ObjectiveState::pending) continue;
        operations.push_back(camp::record_objective(
            content_ref(grandleon::core::ContentCategory::objective,
                        objective.id),
            objective.state == sim::ObjectiveState::satisfied
                ? camp::ObjectiveOutcome::satisfied
                : camp::ObjectiveOutcome::failed
        ));
    }
    const std::vector<std::uint64_t> joined = append_recruitment_at(
        s_campaign_save.state.progress.active_node.stable_id, operations
    );
    character::append_item_grants(operations, s_campaign_graph.campaign.package_id,
        grandleon_generated_campaign_grants(), s_campaign_save.state.progress.active_node.stable_id);
    if (!force_pending && grandleon_generated_show_end_statistics()) {
        character::append_battle_statistics(operations, s_campaign_save.state, settled, s_battle_events);
    } else if (!force_pending) {
        character::append_defeat_marker(operations, s_campaign_save.state, settled.outcome);
    }
#ifdef GRANDLEON_MIPSYNC_BATTLE_JOURNAL
    if (s_journaled_battle) {
        if (force_pending) return false;
        auto candidate = s_campaign_save;
        client::remove_active_battle_journal(candidate);
#ifdef GRANDLEON_MIPSYNC_SIGHT
        if (!client::store_battle_exploration(candidate, grandleon_generated_sight_fingerprint,
                grandleon_generated_current_encounter_id, settled.width, settled.height,
                s_battle_sight.explored())) return false;
#endif
        const auto result = camp::complete_node(candidate.state, s_campaign_graph,
            outcome_batch(grandleon_generated_current_encounter_id, std::move(operations)));
        if (!result && !(result.error == camp::ProgressionError::blocked && !victory)) return false;
        const auto bytes = camp::save_campaign(candidate);
        if (bytes.empty() || write_campaign_bytes(bytes) != storage::StorageError::none) {
            s_battle_journal_error = sim::CommandError::checkpoint_failed;
            return false;
        }
        s_campaign_save = std::move(candidate);
        ++s_battle_journal_generation;
        s_journaled_battle.reset();
        s_battle_journal.reset();
        if (result) queue_player_names(joined);
#ifdef GRANDLEON_WEAPON_CONDITION
        psx::Line().text("MIPSYNC_WORN_SETTLED bytes=").decimal(bytes.size()).flush();
#elif defined(GRANDLEON_MIPSYNC_SIGHT)
        psx::Line().text("MIPSYNC_SIGHT_SETTLED bytes=").decimal(bytes.size()).flush();
#else
        psx::Line().text("MIPSYNC_MERCHANT_SETTLED bytes=").decimal(bytes.size()).flush();
#endif
        return true;
    }
#endif
    const camp::NodeCompletion completion = camp::complete_node(
        s_campaign_save.state, s_campaign_graph,
        outcome_batch(grandleon_generated_current_encounter_id,
                      std::move(operations))
    );
    const bool ended_in_defeat =
        completion.error == camp::ProgressionError::blocked && !force_pending && !victory;
    if (ended_in_defeat) return save_campaign();
    if (!completion) {
        psx::Line().text("MIPSYNC_CAMPAIGN_BATTLE_FAIL error=")
            .decimal(static_cast<unsigned>(completion.error)).flush();
        return false;
    }
    queue_player_names(joined);
    return save_campaign();
}

client::CompanyManagement shop_company() {
    client::CompanyManagement company;
    company.local_players = static_cast<std::uint8_t>(s_local_players);
    company.inventory_mode = grandleon_generated_carried_inventory()
        ? sim::InventoryMode::carried : sim::InventoryMode::legacy;
    if (company.inventory_mode == sim::InventoryMode::legacy) {
        company.store = s_campaign_save.state.store;
        company.has_shared_supplies = !grandleon_generated_campaign_grants().empty() ||
            std::any_of(company.store.begin(), company.store.end(), [](const auto& stack) {
                return client::shared_supply(stack.item);
            });
    }
    company.node = s_campaign_save.state.progress.active_node;
    company.gold = camp::item_quantity(s_campaign_save.state, {},
        content_ref(grandleon::core::ContentCategory::currency, grandleon::core::gold_currency_id));
    const auto* node = active_campaign_node();
    if (node) for (const auto& offer : node->shop_offers) {
        std::int64_t bought{};
        const bool valid = grandleon::campaign_runtime::shop_purchase_count(s_campaign_save.state,
            grandleon::campaign_runtime::shop_stock_key(company.node.package_id,
                s_campaign_save.state.progress.campaign.stable_id, node->id, offer.id), bought);
        company.shop_offers.push_back({offer, valid && bought < offer.stock
            ? static_cast<std::uint32_t>(offer.stock - bought) : 0U, offer.stock != 0U});
    }
    for (const auto& authored : grandleon_generated_campaign_members()) {
        const auto* unit = camp::find_unit(s_campaign_save.state, {authored.persistent_id});
        if (!unit) continue;
        client::RosterEntry hero;
        hero.member = unit->id;
        hero.placement_source_key = authored.source_id;
        hero.name = effective_member_name(authored);
        hero.availability = unit->availability;
        hero.carried = unit->carried;
        hero.carry_capacity = authored.shop_carry_capacity;
        hero.states_carry_capacity = authored.shop_states_capacity;
        hero.local_player = grandleon::campaign_runtime::shop_member_player(s_campaign_save.state,
            authored.source_id, s_local_players, grandleon_generated_shop_parties());
        company.roster.push_back(std::move(hero));
    }
    return company;
}

void enter_shop() {
    s_shop_company = shop_company();
    s_shop_controller.reset(s_shop_company);
    s_shop_focus = 0U;
    s_campaign_mode = CampaignMode::shop;
}

void transfer_shared_supply(bool give) {
    const auto& rows = s_shared_supplies.rows();
    if (rows.empty()) return;
    const auto row = rows[s_shared_supplies.selected()];
    if ((give && row.stored == 0) || (!give && row.held == 0)) return;
    const auto member = s_shared_supplies.member().member;
    const auto* authored = grandleon_generated_campaign_member_for(member.value);
    if (!authored) return;
    if (give && row.item.category == grandleon::core::ContentCategory::weapon &&
        authored->rules.states_weapon_affinities) {
        const auto board = grandleon_generated_definition(s_local_players);
        const auto weapon = std::find_if(board.weapons.begin(), board.weapons.end(),
            [&row](const auto& entry) { return entry.id == row.item.stable_id; });
        const auto& affinities = authored->rules.weapon_affinities;
        if (weapon == board.weapons.end() ||
            std::find(affinities.begin(), affinities.end(), weapon->weapon_type) == affinities.end()) return;
    }
    const auto from = give ? camp::PersistentEntityId{} : member;
    const auto to = give ? member : camp::PersistentEntityId{};
    const camp::OutcomeSource source{s_campaign_save.state.progress.active_node, 0U,
        s_campaign_save.state.applied_outcomes.size()};
    auto previous = s_campaign_save.state;
    if (!camp::apply_outcome(s_campaign_save.state, camp::make_outcome_batch(source,
            {camp::consume_item(from, row.item, 1U), camp::add_item(to, row.item, 1U)}))) return;
    if (!save_campaign()) s_campaign_save.state = std::move(previous);
    s_shared_supplies.refresh(shop_company());
}

client::ManagementCommit buy_shop_copy(const client::ManagementIntent& intent) {
    client::ManagementCommit result;
    const auto* node = active_campaign_node();
    const auto* member = grandleon_generated_campaign_member_for(intent.member.value);
    if (!node || !member || !grandleon_generated_carried_inventory()) {
        result.error = client::ManagementError::unknown_member; return result;
    }
    if (intent.shop_player < 1U || intent.shop_player > s_local_players) {
        result.error = client::ManagementError::invalid_player; return result;
    }
    if (grandleon::campaign_runtime::shop_member_player(s_campaign_save.state, member->source_id,
            s_local_players, grandleon_generated_shop_parties()) != intent.shop_player) {
        result.error = client::ManagementError::not_owner; return result;
    }
    const auto offer = std::find_if(node->shop_offers.begin(), node->shop_offers.end(),
        [&intent](const auto& value) { return value.id == intent.shop_offer; });
    if (offer == node->shop_offers.end()) { result.error = client::ManagementError::unknown_offer; return result; }
    auto purchase = grandleon::campaign_runtime::prepare_shop_purchase(s_campaign_save.state,
        s_campaign_save.state.progress.campaign.package_id, s_campaign_save.state.progress.campaign.stable_id,
        node->id, *offer, intent.member, member->shop_states_capacity, member->shop_carry_capacity);
    switch (purchase.error) {
        case grandleon::campaign_runtime::ShopError::none: break;
        case grandleon::campaign_runtime::ShopError::invalid_offer: result.error=client::ManagementError::unknown_offer; break;
        case grandleon::campaign_runtime::ShopError::invalid_member: result.error=client::ManagementError::unknown_member; break;
        case grandleon::campaign_runtime::ShopError::inventory_full: result.error=client::ManagementError::inventory_full; break;
        case grandleon::campaign_runtime::ShopError::insufficient_gold: result.error=client::ManagementError::insufficient_gold; break;
        case grandleon::campaign_runtime::ShopError::sold_out: result.error=client::ManagementError::sold_out; break;
        case grandleon::campaign_runtime::ShopError::invalid_stock: result.error=client::ManagementError::invalid_stock; break;
    }
    if (result.error != client::ManagementError::none) return result;
    if (!s_card_available || !s_device) { result.error=client::ManagementError::purchase_save_failed; return result; }
    auto candidate = s_campaign_save;
    const camp::OutcomeSource source{candidate.state.progress.active_node, 0U,
        static_cast<std::uint64_t>(candidate.state.applied_outcomes.size())};
    result.batch = camp::make_outcome_batch(source, std::move(purchase.operations));
    result.application = camp::apply_outcome(candidate.state, result.batch);
    if (!result.application) return result;
    const auto bytes = camp::save_campaign(candidate);
    grandleon_platform_card_begin();
    result.save = bytes.empty() ? storage::StorageError::too_large : s_device->write(campaign_slot, bytes);
    grandleon_platform_card_end();
    if (result.save != storage::StorageError::none) { result.error=client::ManagementError::purchase_save_failed; return result; }
    s_campaign_save = std::move(candidate);
    result.saved = true;
    psx::Line().text("MIPSYNC_SHOP accepted=1 player=").decimal(intent.shop_player)
        .text(" member=").hex64(intent.member.value).text(" offer=").hex64(intent.shop_offer).flush();
    return result;
}

bool end_statistics_ready(const grandleon_generated_campaign_node* node) {
    if (!grandleon_generated_show_end_statistics()) return false;
    return character::defeated_without_route(s_campaign_save.state) ||
        (node && node->kind == 2U &&
         grandleon_generated_campaign_node_lines(s_language_index, node->id).empty());
}

void show_battle_aftermath() {
    if (end_statistics_ready(active_campaign_node())) {
        s_campaign_mode = CampaignMode::statistics;
    } else {
        enter_after_player_names(CampaignMode::aftermath);
    }
}

void route_active_campaign_node() {
    const grandleon_generated_campaign_node* node = active_campaign_node();
    const bool saved_battle = client::has_active_battle_journal(s_campaign_save);
    if (saved_battle && (!node || node->kind != 1U)) {
        s_campaign_mode = CampaignMode::save_error;
        return;
    }
    if (end_statistics_ready(node)) {
        s_campaign_mode = CampaignMode::statistics;
        return;
    }
    if (character::defeated_without_route(s_campaign_save.state)) {
        s_campaign_mode = CampaignMode::aftermath;
        return;
    }
    if (!node) {
        s_campaign_mode = CampaignMode::save_error;
        return;
    }
    if (node->kind == 1U) {
        if (node->id == grandleon_generated_current_node_id) {
            if (saved_battle) {
#ifdef GRANDLEON_MIPSYNC_BATTLE_JOURNAL
                if (start_encounter()) return;
#endif
                s_campaign_mode = CampaignMode::save_error;
                return;
            }
            if (!node->shop_offers.empty()) {
                enter_shop();
                return;
            }
            if (!grandleon_generated_carried_inventory()) {
                const auto company = shop_company();
                if (company.has_shared_supplies) {
                    s_shared_supplies = {};
                    s_shared_supplies.refresh(company);
                    if (!s_shared_supplies.empty()) {
                        s_campaign_mode = CampaignMode::shared_supplies;
                        return;
                    }
                }
            }
            s_campaign_mode = CampaignMode::objective;
            return;
        }
        if (!node->disc_path || !node->disc_path[0]) {
            s_campaign_mode = CampaignMode::save_error;
            return;
        }
        grandleon_platform_load_stage(node->disc_path);
        s_campaign_mode = CampaignMode::save_error;
        return;
    }
    if (node->kind == 3U) {
        s_campaign_mode = active_node_is(s_campaign_graph.entry.stable_id)
            ? CampaignMode::prologue : CampaignMode::aftermath;
        return;
    }
    if (node->kind == 2U) {
        s_campaign_mode = CampaignMode::aftermath;
        return;
    }
    s_campaign_mode = CampaignMode::save_error;
}

bool open_company_deployment() {
    s_deployment_company.clear();
    s_deployment_row = 0;
    if (grandleon_generated_deployment_capacity == 0) return false;
    const auto board = grandleon_generated_definition(s_local_players);
    bool has_reserves = false;
    for (const auto& unit : board.units) {
        if (unit.side != sim::Side::first) continue;
        const auto source = grandleon_generated_unit_source(unit.id);
        for (const auto& member : grandleon_generated_campaign_members()) {
            if (member.source_id != source) continue;
            const camp::PersistentEntityId id{member.persistent_id};
            const auto* record = camp::find_unit(s_campaign_save.state, id);
            if (!record || (record->availability != camp::Availability::available &&
                            record->availability != camp::Availability::retired)) break;
            has_reserves = has_reserves || record->availability == camp::Availability::retired;
            const bool required = std::any_of(
                board.objectives.begin(), board.objectives.end(),
                [&unit](const auto& objective) {
                    return objective.target_unit_id == unit.id;
                }
            );
            s_deployment_company.push_back({
                id, unit.local_player,
                required || record->availability == camp::Availability::available,
                required
            });
            break;
        }
    }
    const bool has_choices =
        s_deployment_company.size() > grandleon_generated_deployment_capacity ||
        has_reserves;
    if (has_choices) {
        s_campaign_mode = CampaignMode::company_deployment;
        psx::Line().text("MIPSYNC_COMPANY_DEPLOYMENT limit=")
            .decimal(grandleon_generated_deployment_capacity)
            .text(" available=").decimal(static_cast<unsigned>(s_deployment_company.size())).flush();
    }
    return has_choices;
}

unsigned company_fielded_count() {
    return static_cast<unsigned>(std::count_if(
        s_deployment_company.begin(), s_deployment_company.end(),
        [](const auto& choice) { return choice.fielded; }
    ));
}

bool save_company_deployment() {
    std::vector<camp::CampaignOutcomeOperation> operations;
    for (const auto& choice : s_deployment_company) {
        const auto* member = camp::find_unit(s_campaign_save.state, choice.member);
        const auto availability = choice.fielded ? camp::Availability::available
                                                 : camp::Availability::retired;
        if (member && member->availability != availability) {
            operations.push_back(camp::set_availability(choice.member, availability));
        }
    }
    if (operations.empty()) return true;
    const camp::OutcomeSource source{
        s_campaign_save.state.progress.active_node, 0,
        s_campaign_save.state.applied_outcomes.size()
    };
    auto previous = s_campaign_save.state;
    if (camp::apply_outcome(s_campaign_save.state,
            camp::make_outcome_batch(source, std::move(operations))) && save_campaign()) return true;
    s_campaign_save.state = std::move(previous);
    return false;
}

#ifdef GRANDLEON_MIPSYNC_BATTLE_JOURNAL
bool open_battle_journal(const std::optional<grandleon::core::BattleMerchant>& offer,
                         std::bitset<maximum_board_cells>& visited) {
    if (s_campaign_save.packages.size() != 1U) return false;
    const auto written = [](void*, const std::vector<std::uint8_t>& bytes) { return write_campaign_bytes(bytes); };
#ifdef GRANDLEON_WEAPON_CONDITION
    constexpr auto fingerprint = grandleon_generated_worn_fingerprint;
#elif defined(GRANDLEON_MIPSYNC_SIGHT)
    constexpr auto fingerprint = grandleon_generated_sight_fingerprint;
#else
    constexpr auto fingerprint = grandleon_generated_merchant_fingerprint;
#endif
    s_battle_journal.emplace(s_campaign_save, s_campaign_save.packages.front(), offer,
        fingerprint, static_cast<std::uint8_t>(s_local_players),
        client::MerchantMembers{nullptr, campaign_member_for_unit}, client::BattleSlotWriter{nullptr, written},
        s_battle_journal_generation
#ifdef GRANDLEON_WEAPON_CONDITION
        , true
#endif
    );
    s_journaled_battle.emplace(*s_battle_journal);
    const bool retry = grandleon_generated_allow_battle_retry();
    auto& encounter = s_created->encounter;
    if (retry && !encounter.snapshot().deploying) s_battle_opening = encounter;
    sim::UnitId buyer{};
    const auto opened = s_journaled_battle->open(encounter,
        [&](const sim::Encounter& before, const client::BattleAction& action) {
            if (g_grandleon_visibility_cell_count == 0U) return;
            const auto snapshot = before.snapshot();
            const auto visit = [&](sim::Position tile) { visited[tile.y * snapshot.width + tile.x] = true; };
            for (const auto& unit : snapshot.units) {
                if (unit.side != sim::Side::first || !sim::on_board(unit)) continue;
                visit(unit.position);
                if (action.command.type == sim::CommandType::move && action.command.unit_id == unit.id) {
                    const auto route = sim::movement_route(snapshot, unit.id, action.command.destination);
                    for (const auto tile : route.tiles) visit(tile);
                }
            }
        },
        [&](const sim::Encounter& after, const sim::CommandResult& result) {
#ifdef GRANDLEON_MIPSYNC_SIGHT
            s_battle_sight.observe(after.snapshot());
#endif
            for (const auto& event : result.events) {
                retain_battle_event(event);
                if (event.type == sim::EventType::inventory_purchased) buyer = event.unit_id;
                if (retry && event.type == sim::EventType::deployment_ended) {
                    s_battle_opening = after;
                    s_battle_deployment_events = s_battle_events.size();
                }
            }
        });
    if (opened != client::SessionError::none) {
        s_battle_events.clear();
        s_battle_opening.reset();
        s_battle_journal_error = opened == client::SessionError::checkpoint_failed
            ? sim::CommandError::checkpoint_failed : sim::CommandError::invalid_command;
        psx::Line().text(
#ifdef GRANDLEON_MIPSYNC_SIGHT
            "MIPSYNC_SIGHT_OPEN_FAILED error="
#else
            "MIPSYNC_MERCHANT_OPEN_FAILED error="
#endif
        ).decimal(static_cast<unsigned>(opened)).flush();
        return false;
    }
#ifdef GRANDLEON_MIPSYNC_SIGHT
    s_snapshot = observe_battle_sight(encounter.snapshot());
#else
    s_snapshot = encounter.snapshot();
#endif
#ifdef GRANDLEON_MIPSYNC_MERCHANT
    log_merchant(s_journaled_battle->action_count() == 0U ? "opening" : "resume", buyer);
#endif
#ifdef GRANDLEON_WEAPON_CONDITION
    psx::Line().text("MIPSYNC_WORN_BOARD ")
        .text(s_journaled_battle->restored() ? "resume" : "opening")
        .text(" hash=").hex64(encounter.canonical_hash())
        .text(" actions=").decimal(s_journaled_battle->action_count()).flush();
#endif
    return true;
}
#endif

bool start_encounter() {
    // A completed campaign can return to this executable's title screen.
    // Starting another playthrough must also start a new encounter.
    delete s_created;
    s_created = nullptr;
    s_snapshot = {};
    s_battle_opening.reset();
    auto definition = grandleon_generated_definition(s_local_players);
#ifdef GRANDLEON_MIPSYNC_BATTLE_JOURNAL
    s_journaled_battle.reset();
    s_battle_journal.reset();
    ++s_battle_journal_generation;
    s_battle_journal_error = sim::CommandError::none;
    s_merchant_purchased = false;
    s_battle_defeat_accepted = false;
    s_battle_deployment_events = 0U;
#else
    if (definition.battle_merchant) return false;
#endif
    {
        // Validate generated content before joining saved campaign state. A
        // casualty or personal kit must change the live board's identity.
        auto authored = sim::create_encounter(definition);
        if (!authored || authored.encounter.canonical_hash() != grandleon_generated_canonical_hash(s_local_players)) {
            psx::Line().text("MIPSYNC_SIM_HASH_FAIL generated content error=").decimal(static_cast<unsigned>(authored.error))
#ifndef GRANDLEON_MIPSYNC_SIGHT
                .text(" built=").hex64(authored ? authored.encounter.canonical_hash() : 0U)
                .text(" expected=").hex64(grandleon_generated_canonical_hash(s_local_players))
#endif
                .flush();
            return false;
        }
    }
    std::vector<sim::UnitId> excluded;
    const bool carried = grandleon_generated_carried_inventory();
    const auto starting_seed = character::starting_seed(s_campaign_save.state, s_campaign_graph.campaign.package_id);
    if (starting_seed != 0) definition.starting_stat_seed = grandleon::core::random_draw(starting_seed,
        grandleon::core::RandomStream::growth, definition.starting_stat_seed);
    for (auto& unit : definition.units) {
        if (!s_campaign_save.state.progress.active) break;
        const auto source_id = grandleon_generated_unit_source(unit.id);
        const grandleon::package_runtime::MemberRules* permissions = nullptr;
        for (const auto& member : grandleon_generated_campaign_members()) {
            if (member.source_id != source_id) continue;
            const camp::PersistentEntityId persistent{member.persistent_id};
            if (!camp::is_deployable(s_campaign_save.state, persistent)) {
                excluded.push_back(unit.id);
                break;
            }
            const auto* record = camp::find_unit(s_campaign_save.state, persistent);
            if (record != nullptr) {
                if (grandleon_generated_uses_starting_stats) {
                    character::apply_starting_stats(unit, s_campaign_save.state, record->definition, persistent);
                }
                character::apply_authored_specificity(unit, member.specificity);
                character::apply_roster_growth(unit, record->progression);
                if (!character::apply_member_kit(unit, *record, &member.rules,
                        grandleon_generated_carried_inventory()
#ifdef GRANDLEON_WEAPON_CONDITION
                        , &s_campaign_save.state.weapon_copies
#endif
                )) return false;
                permissions = &member.rules;
                unit.endures = grandleon_generated_company_endures();
                unit.drop_inventory_on_defeat = grandleon_generated_carried_inventory() &&
                    character::permanent_member_loss(member.rules.defeat_policy,
                                                     grandleon_generated_permanent_loss());
            }
        }
        if (permissions || (carried && unit.states_weapon_affinities)) {
            character::apply_member_permissions(unit, permissions, definition.weapons, carried);
        }
    }
    for (const auto& objective : definition.objectives) {
        if (std::find(excluded.begin(), excluded.end(), objective.target_unit_id) != excluded.end()) return false;
    }
    definition.units.erase(std::remove_if(definition.units.begin(), definition.units.end(),
        [&](const sim::UnitDefinition& unit) {
            return std::find(excluded.begin(), excluded.end(), unit.id) != excluded.end();
        }), definition.units.end());
    s_battle_events.clear();
#ifdef GRANDLEON_MIPSYNC_HISTORY_TRIAL
    s_history_count = s_history_next = 0;
#endif
    s_discovery = {};
    s_created = new (std::nothrow) sim::Encounter::CreateResult(sim::create_encounter(definition));
    if (!s_created || !*s_created) {
        psx::Line().text("MIPSYNC_SIM_INIT_FAIL error=")
            .decimal(s_created ? static_cast<unsigned>(s_created->error) : 255U)
            .flush();
        return false;
    }
    s_snapshot = s_created->encounter.snapshot();
#ifdef GRANDLEON_MIPSYNC_BATTLE_JOURNAL
    std::bitset<maximum_board_cells> visited;
#ifdef GRANDLEON_MIPSYNC_SIGHT
    if (!client::read_battle_exploration(s_campaign_save, grandleon_generated_sight_fingerprint,
            grandleon_generated_current_encounter_id, s_snapshot.width, s_snapshot.height, s_sight_seed)) {
        s_battle_journal_error = sim::CommandError::invalid_command;
        s_snapshot = {};
        return false;
    }
    s_battle_sight = client::BattleSight(s_sight_seed);
    s_battle_sight.observe(s_snapshot);
    constexpr bool durable = true;
#elif defined(GRANDLEON_WEAPON_CONDITION)
    constexpr bool durable = true;
#else
    const bool durable = definition.battle_merchant.has_value();
#endif
    if ((durable && !open_battle_journal(definition.battle_merchant, visited)) ||
        (!durable && client::has_active_battle_journal(s_campaign_save))) {
        s_snapshot = {};
        return false;
    }
    const bool recovered = s_journaled_battle && s_journaled_battle->restored();
    s_result_frames = 0U;
    s_camera_return_frames = 0U;
#else
    constexpr bool recovered = false;
#endif
    const sim::EncounterSnapshot& snapshot = s_snapshot;
    s_motion = {};
    s_battle_moment = {};
    s_action_content = 0U;
    s_conversation = {};
    s_result_close_combat = false;
    s_campaign_completion_handled = false;
    s_mode = snapshot.deploying ? InputMode::deployment : InputMode::browse;
    s_selected = 0;
    s_scouting = false;
    s_retry_prompt = false;
    s_retry_votes = 0U;
    if (grandleon_generated_allow_battle_retry() && !snapshot.deploying && !s_battle_opening) {
        s_battle_opening = s_created->encounter;
    }
    s_threat = {};
    s_initiative_dirty = true;
    s_threat_edges.clear();
    s_movement_tiles_unit = 0;
    s_legal.mode = InputMode::browse;
    s_ability_area.actor = 0;
    s_ai_delay = 0;
    s_turn_banner = TurnBanner::inactive;
    std::fill_n(s_unit_facing_left, std::size(s_unit_facing_left), false);
    std::fill_n(s_visibility_revealed, std::size(s_visibility_revealed), false);
    s_baked_pan_ticks = 0;
    s_baked_camera_handoff = false;
    s_horizontal_pan_input = false;
    s_scroll_plane_stable = false;
    s_board_camera_focus = {};
    s_scenery_view.valid = false;
    std::fill_n(g_grandleon_scroll_roof_revealed, g_grandleon_scroll_roof_group_count, 0U);
#ifdef GRANDLEON_MIPSYNC_BATTLE_JOURNAL
    for (std::size_t cell = 0; cell < visited.size(); ++cell) {
        if (visited[cell]) (void)reveal_visual_visibility_at(cell);
    }
#endif
    (void)update_visual_visibility(snapshot);
    s_map_width = snapshot.width;
    s_map_height = snapshot.height;
    bool cursor_found[2]{};
    for (const auto& unit : snapshot.units) {
        if (unit.side != sim::Side::first || !sim::on_board(unit)) continue;
        const unsigned owner = unit.local_player > 1U ? 1U : 0U;
        if (!cursor_found[owner]) {
            s_player_cursors[owner] = unit.position;
            cursor_found[owner] = true;
        }
    }
    if (!cursor_found[0] && !cursor_found[1]) {
        if (!recovered || snapshot.outcome == sim::Outcome::ongoing) return false;
        s_player_cursors[0] = s_player_cursors[1] = {};
    }
    if (!cursor_found[0]) s_player_cursors[0] = s_player_cursors[1];
    if (!cursor_found[1]) s_player_cursors[1] = s_player_cursors[0];
    s_focus_player = cursor_found[0] || !cursor_found[1] ? 0U : 1U;
    s_cursor = s_player_cursors[s_focus_player];
    s_stage_overview.begin(snapshot.width, snapshot.height);
    if (s_reduced_motion || recovered) s_stage_overview.finish();
    psx::Line().text("MIPSYNC_STAGE_OVERVIEW_BEGIN ticks=").decimal(s_stage_overview.duration).flush();
    sync_scene(snapshot);
    ps1_entity* camera = grandleon_scene_mutable_entity(
        g_grandleon_camera_entity_index
    );
    if (camera) {
        s_camera_min_x = s_camera_max_x = camera->position[0] / 65536;
        s_camera_min_z = s_camera_max_z = camera->position[2] / 65536;
    }
    tick_camera();
    s_ai_active = snapshot.active_side == sim::Side::second;
    s_campaign_mode = CampaignMode::battle;
#ifdef GRANDLEON_MIPSYNC_SIGHT
    log_battle_sight(recovered ? "resume" : "opening");
#endif
    if (!snapshot.deploying && !recovered) {
        queue_battle_moments(1U, 0U, true);
        (void)activate_pending_battle_moment();
    }
    psx::Line().text("MIPSYNC_SIM_READY width=").decimal(snapshot.width)
        .text(" height=").decimal(snapshot.height).text(" units=")
        .decimal(static_cast<unsigned>(snapshot.units.size())).text(" cursor_x=")
        .signed_decimal(s_cursor.x).text(" cursor_y=").signed_decimal(s_cursor.y)
        .text(" players=").decimal(s_local_players).text(" hash=")
        .hex64(public_battle_hash()).flush();
    return true;
}

}  // namespace

int grandleon_game_init(void) {
#ifndef GRANDLEON_MIPSYNC_CAMPAIGN
    s_campaign_mode = CampaignMode::battle;
    s_local_players = grandleon_generated_local_players;
    return start_encounter() ? 1 : 0;
#else
    s_campaign_graph = make_campaign_graph();
    grandleon_platform_card_begin();
    s_continue_available = restore_campaign_card();
    grandleon_platform_card_end();
    load_display_settings();
    hide_board();
    if (grandleon_generated_current_node_id == grandleon_generated_boot_node_id) {
        s_campaign_mode = CampaignMode::title;
    } else if (!s_continue_available) {
        s_campaign_mode = CampaignMode::save_error;
    } else {
        route_active_campaign_node();
    }
    psx::Line().text("MIPSYNC_CAMPAIGN_READY card=")
        .decimal(s_card_available ? 1U : 0U).text(" continue=")
        .decimal(s_continue_available ? 1U : 0U).flush();
    return 1;
#endif
}

extern "C" void grandleon_game_log_boot(unsigned int packet_bytes) {
    psx::Line().text("GRANDLEON_PS1_RENDERER=MIPSYNC packet_bytes=")
        .decimal(packet_bytes).flush();
}

extern "C" void grandleon_game_log_metrics(
    uint32_t frames, uint32_t rendered_frames, uint32_t scheduled_frames,
    uint32_t deferred_frames,
    uint32_t render_average, uint16_t render_maximum,
    uint32_t ready_average, uint16_t ready_maximum,
    uint16_t mutation_maximum, uint32_t missed_vblanks, int maximum_elapsed,
    uint32_t first_missed_frame, uint32_t last_missed_frame
) {
    psx::Line().text("MIPSYNC_GRANDLEON_METRICS frames=").decimal(frames)
        .text(" rendered_frames=").decimal(rendered_frames)
        .text(" scheduled_frames=").decimal(scheduled_frames)
        .text(" deferred_frames=").decimal(deferred_frames)
        .text(" missed_vblanks=").decimal(missed_vblanks)
        .text(" max_elapsed_vblanks=").signed_decimal(maximum_elapsed).flush();
    psx::Line().text("MIPSYNC_FRAME_BUDGET render_hbl_avg=")
        .decimal(render_average)
        .text(" render_hbl_max=").decimal(render_maximum)
        .text(" ready_hbl_avg=").decimal(ready_average)
        .text(" ready_hbl_max=").decimal(ready_maximum)
        .text(" mutation_hbl_max=").decimal(mutation_maximum).flush();
    psx::Line().text("MIPSYNC_MISS_RANGE first=").decimal(first_missed_frame)
        .text(" last=").decimal(last_missed_frame).flush();
    ps1_entity* camera = grandleon_scene_mutable_entity(
        g_grandleon_camera_entity_index
    );
    if (camera) {
        psx::Line().text("MIPSYNC_CAMERA_PROOF min_x=")
            .signed_decimal(s_camera_min_x).text(" max_x=")
            .signed_decimal(s_camera_max_x).text(" min_z=")
            .signed_decimal(s_camera_min_z).text(" max_z=")
            .signed_decimal(s_camera_max_z).text(" current_x=")
            .signed_decimal(camera->position[0] / 65536).text(" current_z=")
            .signed_decimal(camera->position[2] / 65536).text(" chunks=")
            .decimal(s_active_terrain_chunks).flush();
    }
}

extern "C" int grandleon_game_focus_point(uint8_t index, int32_t* x, int32_t* y, int32_t* z) {
    if (!x || !y || !z || !s_created || !*s_created) return 0;
    const auto* unit = index == 0 ? find_unit(s_snapshot, s_selected) : unit_at(s_snapshot, s_cursor);
    if (index == 1 && s_mode == InputMode::action && s_selected) {
        for (const auto& target : s_snapshot.units) {
            if (unit_visible(target, s_snapshot.width) &&
                sim::forecast_attack(s_snapshot, s_selected, target.id,
                                     s_created->encounter.weapons(), 0)) {
                unit = &target;
                break;
            }
        }
    }
    if (!unit || !unit_visible(*unit, s_snapshot.width)) return 0;
    *x = (unit->position.x * 2 + 1 - s_map_width) * 65536;
    *y = terrain_surface(unit->position, s_map_width) + 65536;
    *z = (s_map_height - unit->position.y * 2 - 1) * 65536;
    return 1;
}

#ifdef GRANDLEON_MIPSYNC_SIGHT
extern "C" uint8_t grandleon_game_overview_ink(unsigned column, unsigned row) {
    constexpr unsigned stride_x = (GRANDLEON_OVERVIEW_WIDTH + 31U) / 32U;
    constexpr unsigned stride_y = (GRANDLEON_OVERVIEW_HEIGHT + 23U) / 24U;
    constexpr unsigned stride = std::max(stride_x, stride_y);
    unsigned counts[3]{};
    bool visible = false;
    for (unsigned y = row * stride; y < (row + 1U) * stride && y < s_snapshot.height; ++y) {
        for (unsigned x = column * stride; x < (column + 1U) * stride && x < s_snapshot.width; ++x) {
            const auto index = y * s_snapshot.width + x;
            if (index >= s_snapshot.player_sight.size() ||
                s_snapshot.player_sight[index] == sim::SightTile::unseen) continue;
            visible |= s_snapshot.player_sight[index] == sim::SightTile::visible;
            ++counts[static_cast<unsigned>(s_snapshot.terrain[index])];
        }
    }
    const auto terrain = std::max_element(std::begin(counts), std::end(counts));
    if (*terrain == 0U) return 7;
    constexpr uint8_t inks[]{4, 0, 2};
    return inks[terrain - counts] | (visible ? 0U : 8U);
}
#endif

extern "C" int grandleon_game_battle_impact(grandleon_battle_impact* output) {
    if (!s_result_frames || !s_combat_target) return 0;
    const int elapsed = static_cast<int>(s_result_duration - s_result_frames);
    const bool counter = result_counter_beat(elapsed);
    const int age = elapsed - result_impact(counter);
    if (age < -9 || age >= 20 || (!counter && !s_primary_impact)) return 0;
    const auto striker = counter ? s_combat_target : s_combat_attacker;
    const auto receiver = counter ? s_combat_attacker : s_combat_target;
#ifdef GRANDLEON_MIPSYNC_SIGHT
    const auto* unit = public_combat_fighter(counter ? 0U : 1U);
#else
    if (!cell_visible(counter ? s_combat_attacker_position : s_combat_target_position, s_snapshot.width)) return 0;
    const auto* unit = find_unit(s_snapshot, receiver);
#endif
    if (!unit) return 0;
    *output = {};
    output->age = static_cast<std::int8_t>(age);
    output->missed = counter ? s_counter_missed : s_last_result_missed;
    output->health = unit->health;
    output->maximum = unit->maximum_health;
    output->before = s_combat_health_before[counter ? 0 : 1];
    output->amount = counter ? -s_last_result_counter_damage :
        s_last_result_restored ? s_last_result_damage : -s_last_result_damage;
    const auto cue = counter ? s_counter_sound_cue : s_attack_sound_cue;
    if (s_result_combat_audio) {
        if (cue == GRANDLEON_SOUND_BOW) output->projectile = GRANDLEON_PROJECTILE_ARROW;
        else if (cue == GRANDLEON_SOUND_ARCANE) output->projectile = GRANDLEON_PROJECTILE_MAGIC;
        else if (cue == GRANDLEON_SOUND_HEALING) output->projectile = GRANDLEON_PROJECTILE_HEAL;
    }
    const bool is_restore = !counter && s_last_result_restored;
    const bool is_magical = cue == GRANDLEON_SOUND_ARCANE;
    const auto* striker_snap = find_unit(s_snapshot, striker);
    const std::uint8_t min_reach = striker_snap ? static_cast<std::uint8_t>(striker_snap->minimum_reach) : 1U;
    const std::uint8_t max_reach = striker_snap ? static_cast<std::uint8_t>(striker_snap->maximum_reach) : 1U;
    const std::uint8_t power = striker_snap ? static_cast<std::uint8_t>(striker_snap->power) : 3U;
    const std::string_view canonical_name = (!counter && s_combat_canonical_name)
        ? std::string_view{s_combat_canonical_name} : std::string_view{};
    const auto style = grandleon::view::classify_combat_style(
        is_restore,
        !counter && !s_ability_area.targets.empty(),
        is_magical,
        !counter && s_ability_area.targets.size() > 1U,
        min_reach,
        max_reach,
        power,
        cue == GRANDLEON_SOUND_HEAVY ? 7U : (cue == GRANDLEON_SOUND_BOW ? 1U : 0U),
        canonical_name
    );
    const auto element = grandleon::view::classify_combat_element(
        is_restore, is_magical, is_magical ? 3U : 0U, canonical_name
    );
    output->style = static_cast<std::uint8_t>(style);
    output->element = static_cast<std::uint8_t>(element);
    const int abs_amt = output->amount < 0 ? -output->amount : output->amount;
    output->high_impact = (!output->missed && !is_restore &&
        (unit->health <= 0 || abs_amt >= 8 || abs_amt * 2 >= unit->maximum_health)) ? 1U : 0U;
    bool receiver_drawn = false;
    bool striker_drawn = false;
    for (unsigned i = 0; i < g_grandleon_unit_count; ++i) {
        const auto id = g_grandleon_unit_ids[i];
        if (id != receiver && id != striker) continue;
        const auto* entity = grandleon_scene_mutable_entity(g_grandleon_unit_entity_indices[i]);
        if (!entity || !entity->mesh_enabled) continue;
        auto* point = id == receiver ? output->to : output->from;
        point[0] = entity->position[0];
        point[1] = entity->position[1] + entity->scale[1];
        point[2] = entity->position[2];
        receiver_drawn |= id == receiver;
        striker_drawn |= id != receiver;
    }
    if (!striker_drawn) output->projectile = GRANDLEON_PROJECTILE_NONE;
    return receiver_drawn;
}

extern "C" unsigned grandleon_game_board_units(grandleon_board_unit_marker* out, unsigned capacity) {
    if (!out || capacity == 0U || !s_created || !*s_created) return 0U;
    unsigned count = 0U;
    for (unsigned i = 0U; i < g_grandleon_unit_count && count < capacity; ++i) {
        const auto* entity = grandleon_scene_mutable_entity(g_grandleon_unit_entity_indices[i]);
        if (!entity || !entity->mesh_enabled) continue;
        const auto* unit = find_unit(s_snapshot, g_grandleon_unit_ids[i]);
        if (!unit || !sim::on_board(*unit) || unit->health <= 0 || !unit_visible(*unit, s_snapshot.width)) continue;
        // Anchor the ground shadow at terrain height under the unit's current XZ
        // so it stays glued to the floor while the unit hops or lunges.
        const int gx = std::clamp(
            static_cast<int>((entity->position[0] / 65536 + s_map_width) / 2),
            0, std::max(0, s_map_width - 1)
        );
        const int gy = std::clamp(
            static_cast<int>((s_map_height - entity->position[2] / 65536) / 2),
            0, std::max(0, s_map_height - 1)
        );
        const int32_t floor_y = terrain_surface(
            sim::Position{static_cast<std::int16_t>(gx), static_cast<std::int16_t>(gy)}, s_map_width
        );
        auto& marker = out[count++];
        marker.foot[0] = entity->position[0];
        marker.foot[1] = s_result_close_combat && (s_result_frames || s_camera_return_frames)
            ? 1024 : floor_y + 2048;
        marker.foot[2] = entity->position[2];
        marker.head[0] = entity->position[0];
        marker.head[1] = entity->position[1] + entity->scale[1] + 6144;
        marker.head[2] = entity->position[2];
        marker.health = unit->health;
        marker.maximum = unit->maximum_health;
        marker.team = unit->side != sim::Side::first ? 2U : (unit->local_player == 2 ? 1U : 0U);
        marker.acted = (unit->side == s_snapshot.active_side && unit->has_acted) ? 1U : 0U;
    }
    return count;
}

extern "C" uint8_t grandleon_game_movement_edges(uint16_t index) {
    return index < s_movement_edges.size() ? s_movement_edges[index] : 0;
}

extern "C" int grandleon_game_movement_tile(uint16_t index, int32_t* x, int32_t* y, int32_t* z) {
    if (index >= s_movement_tiles.size() || !x || !y || !z) return 0;
    const auto tile = s_movement_tiles[index];
    *x = (tile.x * 2 + 1 - s_map_width) * 65536;
    *y = terrain_surface(tile, s_map_width) + 4096;
    *z = (s_map_height - tile.y * 2 - 1) * 65536;
    return 1;
}

extern "C" int grandleon_game_route_point(uint16_t index, int32_t* x, int32_t* y, int32_t* z) {
    if (!x || !y || !z || index > s_motion.route_count || s_motion.active) return 0;
    const auto tile = index ? s_motion.route[index - 1] : s_motion.from;
    if (!cell_visible(tile, s_map_width)) return 0;
    *x = (tile.x * 2 + 1 - s_map_width) * 65536;
    *y = terrain_surface(tile, s_map_width) + 8192;
    *z = (s_map_height - tile.y * 2 - 1) * 65536;
    return 1;
}

extern "C" int grandleon_game_legal_tile(uint16_t index, int32_t* x, int32_t* y, int32_t* z) {
    if (index >= s_legal.tiles.size()) return 0;
    const auto tile = s_legal.tiles[index];
    *x = (tile.x * 2 + 1 - s_map_width) * 65536;
    *y = terrain_surface(tile, s_map_width) + 4096;
    *z = (s_map_height - tile.y * 2 - 1) * 65536 + 45056;
    return 1;
}

extern "C" uint8_t grandleon_game_area_tile(uint16_t index, int32_t* x, int32_t* y, int32_t* z) {
    if (index >= s_ability_area.boundary.size()) return 0;
    const auto tile = s_ability_area.boundary[index];
    *x = (tile.x * 2 + 1 - s_map_width) * 65536;
    *y = terrain_surface(tile, s_map_width) + 6144;
    *z = (s_map_height - tile.y * 2 - 1) * 65536;
    return s_area_mask[tile.y * s_map_width + tile.x] & 15;
}

extern "C" int grandleon_game_area_target(uint8_t index, int32_t point[3], grandleon_health_preview* hp) {
    if (index >= s_ability_area.targets.size()) return 0;
    const auto& target = s_ability_area.targets[index];
    const auto tile = target.tile;
    point[0] = (tile.x * 2 + 1 - s_map_width) * 65536;
    point[1] = terrain_surface(tile, s_map_width) + 3072 + GRANDLEON_BOARD_UNIT_SCALE_Y;
    point[2] = (s_map_height - tile.y * 2 - 1) * 65536;
    *hp = target.hp;
    return 1;
}

extern "C" uint16_t grandleon_game_ground_count(void) {
    if (s_campaign_mode != CampaignMode::battle) return 0;
    return static_cast<std::uint16_t>(s_snapshot.ground_items.size());
}

static int project_equipment_tile(sim::Position tile, int32_t* x, int32_t* y, int32_t* z) {
    if (!cell_visible(tile, s_map_width)) return 0;
    *x = (tile.x * 2 + 1 - s_map_width) * 65536;
    *y = terrain_surface(tile, s_map_width) + 4096;
    *z = (s_map_height - tile.y * 2 - 1) * 65536;
    return 1;
}

extern "C" uint8_t grandleon_game_threat_edges(uint16_t index) {
    return index < s_threat_edges.size() ? s_threat_edges[index] : 0;
}

extern "C" int grandleon_game_threat_tile(uint16_t index, int32_t* x, int32_t* y, int32_t* z) {
    if (index >= s_threat.tiles().size() || !x || !y || !z) return 0;
    return project_equipment_tile(s_threat.tiles()[index], x, y, z);
}

extern "C" int grandleon_game_ground_tile(uint16_t index, int32_t* x, int32_t* y, int32_t* z) {
    if (index >= s_snapshot.ground_items.size() || !x || !y || !z) return 0;
    const auto tile = s_snapshot.ground_items[index].position;
    for (unsigned earlier = 0; earlier < index; ++earlier)
        if (s_snapshot.ground_items[earlier].position == tile) return 0;
    return project_equipment_tile(tile, x, y, z);
}

#ifdef GRANDLEON_MIPSYNC_MERCHANT
extern "C" int grandleon_game_merchant_tile(int32_t* x, int32_t* y, int32_t* z) {
    if (s_campaign_mode != CampaignMode::battle || !s_snapshot.battle_merchant) return 0;
    const auto& offer = *s_snapshot.battle_merchant;
    if (!project_equipment_tile({offer.x, offer.y}, x, y, z)) return 0;
    *y += 16384;
    return 1;
}
#endif

extern "C" uint16_t grandleon_game_glint_count(void) {
    if (s_campaign_mode != CampaignMode::battle || s_snapshot.deploying) return 0;
    return static_cast<std::uint16_t>(s_snapshot.hidden_items.size());
}

extern "C" int grandleon_game_glint_tile(uint16_t index, int32_t* x, int32_t* y, int32_t* z) {
    if (index >= s_snapshot.hidden_items.size() || !x || !y || !z) return 0;
    const auto& discovery = s_snapshot.hidden_items[index];
    if (!discovery.glint ||
        !view::discovery_glint(s_ambient_ticks / 2U, discovery.flag, s_reduced_motion)) return 0;
    return project_equipment_tile({discovery.x, discovery.y}, x, y, z);
}

extern "C" uint16_t grandleon_game_map_controller(uint16_t pressed) {
    // Hardware directions follow the projected board. Recorded/replay commands
    // enter grandleon_runtime_update directly and retain logical coordinates.
    if (!s_conversation.active() && s_campaign_mode == CampaignMode::battle &&
        (s_mode == InputMode::browse || s_mode == InputMode::move ||
         s_mode == InputMode::attack || s_mode == InputMode::ability ||
         s_mode == InputMode::talk || s_mode == InputMode::deployment)) {
        const auto vertical = pressed & (pad_up | pad_down);
        pressed &= ~(pad_up | pad_down);
        if (vertical & pad_up) pressed |= pad_down;
        if (vertical & pad_down) pressed |= pad_up;
    }
    return pressed;
}

static bool speaker_name_matches(std::string_view speaker, const char* name) {
    if (speaker.empty()) return false;
    const std::string_view full = name;
    const auto position = full.find(speaker);
    return position != std::string_view::npos &&
        (position == 0 || full[position - 1] == ' ') &&
        (position + speaker.size() == full.size() || full[position + speaker.size()] == ' ');
}

static unsigned portrait_for_type(std::uint64_t type) {
    if (!type) return 0;
    for (unsigned index = 0; index < g_grandleon_speaker_count; ++index)
        if (g_grandleon_speaker_unit_type_ids[index] == type)
            return g_grandleon_speaker_texture_indices[index];
    for (unsigned index = 0; index < g_grandleon_unit_count; ++index)
        if (grandleon_generated_unit_type(g_grandleon_unit_ids[index]) == type)
            return g_grandleon_unit_pose_texture_indices[index][unit_pose_idle];
    return 0;
}

static unsigned portrait_for_line(const grandleon_generated_dialogue_line& line) {
    if (line.unit_type_id) return portrait_for_type(line.unit_type_id);
    // Compatibility for older manifests without explicit authored cast IDs.
    for (const auto& member : grandleon_generated_campaign_members())
        if (speaker_name_matches(line.speaker, authored_member_name(member)) ||
            speaker_name_matches(line.speaker, effective_member_name(member)))
            return portrait_for_type(member.unit_type_id);
    for (unsigned index = 0; index < g_grandleon_unit_count; ++index) {
        const auto id = g_grandleon_unit_ids[index];
        if (speaker_name_matches(line.speaker, grandleon_generated_unit_name(id)))
            return portrait_for_type(grandleon_generated_unit_type(id));
    }
    return 0;
}

static const grandleon_generated_dialogue_line* current_story_line() {
    const auto* node = active_campaign_node();
    const std::uint64_t id = node ? node->id : 0;
    if (s_story_line_node != id || s_story_line_mode != s_campaign_mode ||
        s_story_line_language != s_language_index) {
        s_story_line_node = id;
        s_story_line_mode = s_campaign_mode;
        s_story_line_language = s_language_index;
        s_story_line_index = 0;
        s_story_page_offset = 0;
    }
    if (!node || (s_campaign_mode != CampaignMode::prologue &&
                  s_campaign_mode != CampaignMode::aftermath)) return nullptr;
    const auto& lines = grandleon_generated_campaign_node_lines(s_language_index, id);
    return s_story_line_index < lines.size() ? &lines[s_story_line_index] : nullptr;
}

static const char* story_page_body(std::string body) {
    const auto* node = active_campaign_node();
    const std::uint64_t id = node ? node->id : 0;
    if (s_story_page_mode != s_campaign_mode || s_story_page_node != id ||
        s_story_page_language != s_language_index || std::string_view{s_story_body.empty() ? "" : s_story_body.data()} != body) {
        s_story_page_offset = 0;
        s_story_page_mode = s_campaign_mode;
        s_story_page_node = id;
        s_story_page_language = s_language_index;
        s_story_body.assign(body.begin(), body.end());
        s_story_body.push_back(0);
    }
    return s_story_body.data() + s_story_page_offset;
}

static const char* battle_unit_name(const sim::UnitSnapshot& unit) {
    if (unit.side == sim::Side::first) {
        const auto source = grandleon_generated_unit_source(unit.id);
        for (const auto& member : grandleon_generated_campaign_members()) {
            if (member.source_id == source) return effective_member_name(member);
        }
    }
    const char* name = grandleon_generated_initiative_name(s_language_index, unit.id);
    if (name && *name) return name;
    const char* generated = grandleon_generated_unit_name(unit.id);
    return (generated && *generated) ? generated : ui(console::Message::initiative_unit);
}

#ifdef GRANDLEON_MIPSYNC_HISTORY_TRIAL
static const char* history_name(std::uint16_t index) {
    const auto id = g_grandleon_unit_ids[index];
    if (const auto* unit = find_unit(s_snapshot, id)) return battle_unit_name(*unit);
    const char* name = grandleon_generated_initiative_name(s_language_index, id);
    if (name && *name) return name;
    const char* generated = grandleon_generated_unit_name(id);
    return (generated && *generated) ? generated : ui(console::Message::initiative_unit);
}

extern "C" int grandleon_game_history(unsigned row, grandleon_history_row* output) {
    const unsigned age = s_history_offset + row;
    if (age >= s_history_count) return 0;
    const auto& entry = s_history[(s_history_next - 1U - age) % history_capacity];
    *output = {history_name(entry.source), history_name(entry.target),
               entry.amount, entry.hp_change, entry.kind};
    return 1;
}
#endif

extern "C" int grandleon_game_close_fighter(uint8_t side, grandleon_close_fighter* fighter) {
    if (side > 1 || !s_result_frames || !s_result_close_combat) return 0;
#ifdef GRANDLEON_MIPSYNC_SIGHT
    const auto* unit = public_combat_fighter(side);
#else
    const auto* unit = find_unit(s_snapshot, side ? s_combat_target : s_combat_attacker);
#endif
    if (!unit) return 0;
    fighter->name = battle_unit_name(*unit);
    fighter->portrait_texture = portrait_for_type(unit->unit_type_id);
    fighter->hp = {s_combat_health_before[side], unit->maximum_health, unit->health};
    const int age = static_cast<int>(s_result_duration - s_result_frames);
    fighter->impact_age = static_cast<std::int8_t>(age - result_impact(side == 0 && s_combat_counter));
    return 1;
}

static void refresh_ability_area(const sim::UnitSnapshot& actor) {
    auto& area = s_ability_area;
    if (area.actor == actor.id && area.ability == s_action_content && area.centre == s_cursor) return;
    area.actor = actor.id;
    area.ability = s_action_content;
    area.centre = s_cursor;
    area.targets.clear();
    const auto& rules = s_created->encounter.abilities();
    area.boundary = sim::area_tiles(s_snapshot, area.ability, area.centre, rules);
    if (area.boundary.empty()) return;
    const int width = s_snapshot.width, height = s_snapshot.height;
    auto& tiles = s_area_mask;
    std::fill_n(tiles.data(), width * height, 0);
    for (const auto tile : area.boundary)
        if (cell_visible(tile, width)) tiles[tile.y * width + tile.x] = 16;

    for (const auto& unit : s_snapshot.units) {
        if (!sim::on_board(unit) || unit.position == area.centre ||
            !tiles[unit.position.y * width + unit.position.x]) continue;
        const auto aim = sim::forecast_ability(s_snapshot, actor.id, area.ability, area.centre, unit.id, rules);
        if (!aim || !aim.covered || aim.spared ||
            (aim.kind == sim::AbilityKind::restore && !aim.restored)) continue;
        area.targets.push_back({unit.position, {unit.health, unit.maximum_health, aim.target_health_after}});
    }
    for (const auto tile : area.boundary) {
        auto& mask = tiles[tile.y * width + tile.x];
        if (!mask) continue;
        if (tile.y + 1 == height || !tiles[(tile.y + 1) * width + tile.x]) mask |= 1;
        if (tile.x + 1 == width || !tiles[tile.y * width + tile.x + 1]) mask |= 2;
        if (!tile.y || !tiles[(tile.y - 1) * width + tile.x]) mask |= 4;
        if (!tile.x || !tiles[tile.y * width + tile.x - 1]) mask |= 8;
    }
    area.boundary.erase(std::remove_if(area.boundary.begin(), area.boundary.end(), [&](sim::Position tile) {
        return !(tiles[tile.y * width + tile.x] & 15);
    }), area.boundary.end());
}

static const char* initiative_line(const sim::EncounterSnapshot& snapshot) {
    if (s_initiative_dirty || s_initiative_language != s_language_index) {
        s_initiative = client::console_initiative(snapshot, ui(console::Message::initiative_next),
            [&](const sim::UnitSnapshot& unit) -> std::string_view {
                return unit_visible(unit, snapshot.width) ? battle_unit_name(unit) : std::string_view{};
            });
        s_initiative_language = s_language_index;
        s_initiative_dirty = false;
    }
    return s_initiative[0] ? s_initiative.data() : nullptr;
}

extern "C" void grandleon_game_ui_state(grandleon_ui_state* output) {
    if (!output) return;
    *output = {};
    output->collecting_loot = s_campaign_mode == CampaignMode::battle && s_snapshot.collecting_loot;
    output->board_width = s_map_width;
    output->board_height = s_map_height;
#ifdef GRANDLEON_MIPSYNC_BATTLE_JOURNAL
    if (s_merchant_purchased || s_battle_journal_error != sim::CommandError::none) {
        output->mode = GRANDLEON_UI_BATTLE_JOURNAL_NOTICE;
        const auto message = s_merchant_purchased ? console::Message::purchase_complete
            : s_battle_journal_error == sim::CommandError::checkpoint_failed ? console::Message::save_unavailable
            : s_campaign_mode == CampaignMode::save_error ? console::Message::save_damaged
            : s_battle_journal_error == sim::CommandError::inventory_full ? console::Message::pack_full
            : s_battle_journal_error == sim::CommandError::purchase_sold_out ? console::Message::sold_out
            : s_battle_journal_error == sim::CommandError::purchase_insufficient_gold ? console::Message::insufficient_gold
            : console::Message::action_refused;
        output->headline = ui(message);
        return;
    }
#endif
#ifdef GRANDLEON_MIPSYNC_MERCHANT
    if (s_campaign_mode == CampaignMode::battle && s_mode == InputMode::merchant && s_journaled_battle) {
        const auto status = s_journaled_battle->merchant_status();
        if (status) {
            output->mode = GRANDLEON_UI_MERCHANT;
            output->local_player = s_focus_player + 1U;
            const auto* buyer = find_unit(s_snapshot, s_selected);
            if (buyer) output->headline = battle_unit_name(*buyer);
            output->body = grandleon_generated_equipment_name(s_language_index,
                static_cast<std::uint32_t>(grandleon::core::ContentCategory::item), status->offer.item_id);
            output->merchant_can_buy = status->remaining > 0U && status->gold >= status->offer.price;
            return;
        }
    }
#endif
    if (s_campaign_mode != CampaignMode::prologue && s_campaign_mode != CampaignMode::objective &&
        s_campaign_mode != CampaignMode::aftermath) {
        s_story_page_offset = 0;
        s_story_page_mode = s_campaign_mode;
        s_story_line_mode = s_campaign_mode;
        s_story_line_index = 0;
    }
    if (s_campaign_mode == CampaignMode::battle && s_stage_overview.active()) {
        output->mode = GRANDLEON_UI_STAGE_OVERVIEW;
        output->show_fps = s_display_options.show_fps ? 1 : 0;
        output->measured_fps = s_measured_fps;
        if (s_stage_overview.blend() < 16384 && overview_fit_height()) {
            output->overview_width = s_map_width;
            output->overview_height = s_map_height;
        }
        output->overview_players = s_local_players;
        for (unsigned player = 0; player < s_local_players; ++player) {
            output->overview_start_x[player] = s_player_cursors[player].x * 2 + 1 - s_map_width;
            output->overview_start_z[player] = s_map_height - s_player_cursors[player].y * 2 - 1;
        }
        return;
    }
    output->talking_phase = static_cast<std::uint8_t>((s_ambient_ticks / 12U) & 1U);
    output->motion_tick = static_cast<std::uint8_t>(s_ambient_ticks);
    if (s_mode == InputMode::move && s_selected && !s_motion.active) {
        if (s_movement_tiles_unit != s_selected) {
            s_movement_tiles = sim::reachable_tiles(s_snapshot, s_selected);
            s_movement_edges.assign(s_movement_tiles.size(), 0);
            // Draw the boundary of the exact reachable set, including holes.
            // Shared interior edges cost packets without conveying more range.
            static const int adjacent[4][2] = {{0,1},{1,0},{0,-1},{-1,0}};
            for (std::size_t index = 0; index < s_movement_tiles.size(); ++index) {
                for (unsigned edge = 0; edge < 4; ++edge) {
                    const sim::Position neighbour{
                        static_cast<std::int16_t>(s_movement_tiles[index].x + adjacent[edge][0]),
                        static_cast<std::int16_t>(s_movement_tiles[index].y + adjacent[edge][1])
                    };
                    if (std::find(s_movement_tiles.begin(), s_movement_tiles.end(), neighbour) == s_movement_tiles.end())
                        s_movement_edges[index] |= 1U << edge;
                }
            }
            s_movement_tiles_unit = s_selected;
            s_motion.route_count = 0;
            s_motion.to = {-1, -1};
        }
        if (!(s_motion.to == s_cursor)) {
            s_motion.to = s_cursor;
            s_motion.route_count = 0;
            const auto* moving = find_unit(s_snapshot, s_selected);
            if (moving && std::find(s_movement_tiles.begin(), s_movement_tiles.end(), s_cursor) != s_movement_tiles.end()) {
                s_motion.from = moving->position;
                plan_board_route(s_snapshot, s_selected, s_cursor);
            }
        }
        output->route_count = static_cast<std::uint16_t>(s_motion.route_count);
        output->route_cost = s_motion.route_count ? s_motion.route_cost : 0;
        output->movement_tile_count = static_cast<std::uint16_t>(s_movement_tiles.size());
    } else {
        s_movement_tiles_unit = 0;
    }
    output->close_combat = s_close_combat_enabled ? 1 : 0;
    output->toast = s_ambient_ticks < s_toast_until ? s_toast : nullptr;
    output->card_present = s_card_available;
    output->yaw_step = static_cast<int8_t>(s_camera_yaw_step);
    if (const auto* camera = grandleon_scene_mutable_entity(g_grandleon_camera_entity_index))
        output->sky_parallax_x = static_cast<int16_t>(camera->position[0] / (2 * 65536) + s_camera_yaw_q16 / 21845);
    output->combat_view_active = (s_result_frames || s_camera_return_frames) &&
        s_result_close_combat ? 1 : 0;
    output->combat_pan_x = output->combat_view_active ? s_combat_pan_x : 0;
    if (output->combat_view_active && s_result_frames)
        output->combat_callout = result_counter_beat(s_result_duration - s_result_frames)
            ? ui(console::Message::counter) : s_combat_callout;
    output->cursor_on_left = s_cursor.x < s_map_width / 2 ? 1 : 0;
    output->camera_settled = s_camera_settle_frames >= 8 ? 1 : 0;
    output->campaign_menu_index = static_cast<std::uint8_t>(s_campaign_menu_index);
    output->continue_available = s_continue_available ? 1 : 0;
    output->pause_menu_index = static_cast<std::uint8_t>(s_pause_menu_index);
    output->settings_menu_index = static_cast<std::uint8_t>(s_settings_menu_index);
    output->settings_menu_count = static_cast<std::uint8_t>(settings_menu_count());
    output->reduced_motion = s_reduced_motion ? 1 : 0;
    output->show_fps = s_display_options.show_fps ? 1 : 0;
    output->music_volume = static_cast<std::uint8_t>(s_music_volume);
    output->effects_volume = static_cast<std::uint8_t>(s_effects_volume);
    output->board_zoom = static_cast<std::uint8_t>(board_zoom());
    output->measured_fps = s_measured_fps;
    output->language_code = console::language_code(game_language());
    if (s_campaign_mode != CampaignMode::battle) {
        const grandleon_generated_campaign_node* node = active_campaign_node();
        const char* node_name = node
            ? grandleon_generated_campaign_node_name_for(
                  s_language_index, node->id
              )
            : "";
        const char* node_dialogue = node
            ? grandleon_generated_campaign_node_dialogue_for(
                  s_language_index, node->id
              )
            : "";
        output->headline = grandleon_generated_project_title_for(
            s_language_index
        );
        const auto* story_line = current_story_line();
        if (story_line) {
            keep_ui_text(s_ui_speaker, substitute_player_names(story_line->speaker));
            output->speaker = s_ui_speaker.data();
            output->portrait_texture = static_cast<std::uint16_t>(portrait_for_line(*story_line));
            output->dialogue_backdrop = story_line->backdrop;
        }
        switch (s_campaign_mode) {
            case CampaignMode::title:
                output->mode = GRANDLEON_UI_TITLE;
                output->body = grandleon_generated_title_subtitle[0] != '\0'
                    ? grandleon_generated_title_subtitle
                    : ui(console::Message::campaign_tagline);
                output->speaker = grandleon_generated_title_credit[0] != '\0'
                    ? grandleon_generated_title_credit
                    : "POWERED BY GRANDLEON";
                output->campaign_menu_count = s_continue_available ? 4 : 3;
                break;
            case CampaignMode::players:
                output->mode = GRANDLEON_UI_PLAYERS;
                output->body = ui(console::Message::choose_how_to_play);
                output->campaign_menu_count = 2;
                break;
            case CampaignMode::name: {
                output->mode = GRANDLEON_UI_NAME;
                const auto* member = grandleon_generated_campaign_member_for(
                    s_name_member
                );
                output->headline = member
                    ? authored_member_name(*member)
                    : ui(console::Message::character_name);
                output->body = ui(console::Message::choose_name);
                output->name_value = s_name_editor
                    ? s_name_editor->c_str() : "";
                output->name_default = member
                    ? authored_member_name(*member) : "";
                output->name_row = s_name_editor
                    ? static_cast<std::uint8_t>(s_name_editor->row()) : 0U;
                output->name_column = s_name_editor
                    ? static_cast<std::uint8_t>(s_name_editor->column()) : 0U;
                output->name_invalid = s_name_editor && s_name_editor->invalid()
                    ? 1U : 0U;
                output->name_limit = static_cast<std::uint8_t>(
                    client::console_player_name_glyphs
                );
                break;
            }
            case CampaignMode::prologue:
                output->mode = GRANDLEON_UI_STORY;
                keep_ui_text(s_ui_headline, substitute_player_names(
                    node_name[0] ? node_name : ui(console::Message::story)
                ));
                output->headline = s_ui_headline.data();
                output->body = story_page_body(substitute_player_names(story_line ? story_line->text : node_dialogue));
                if (node && node->id != s_logged_member_text_node &&
                    std::string_view{s_story_body.data()} !=
                        std::string_view{story_line ? story_line->text : node_dialogue}) {
                    s_logged_member_text_node = node->id;
                    psx::Line().text("MIPSYNC_MEMBER_TEXT node=")
                        .hex64(node->id).text(" value=")
                        .text(s_story_body.data()).flush();
                }
                break;
            case CampaignMode::shop:
                output->mode = GRANDLEON_UI_SHOP;
                output->headline = ui(console::Message::shop);
                output->shop_players = static_cast<std::uint8_t>(s_shop_controller.players());
                output->shop_focus = s_shop_focus;
                output->menu_count = static_cast<std::uint16_t>(s_shop_company.shop_offers.size());
                for (unsigned player = 0; player < s_shop_controller.players(); ++player) {
                    const auto& state = s_shop_controller.state(player);
                    output->shop_confirming[player] = state.confirming;
                    output->shop_buy_selected[player] = state.buy_selected;
                    output->shop_ready[player] = state.ready;
                    output->shop_members[player] = state.member.value;
                    for (std::size_t index=0; index<s_shop_company.shop_offers.size(); ++index)
                        if (s_shop_company.shop_offers[index].offer.id==state.offer) output->shop_offers[player]=static_cast<std::uint16_t>(index);
                }
                break;
            case CampaignMode::company_deployment:
                output->mode = GRANDLEON_UI_COMPANY_DEPLOYMENT;
                output->headline = ui(console::Message::deployment);
                output->deployment_row = static_cast<std::uint16_t>(s_deployment_row);
                output->deployment_count = static_cast<std::uint16_t>(s_deployment_company.size());
                output->deployment_fielded = static_cast<std::uint16_t>(company_fielded_count());
                output->deployment_limit = grandleon_generated_deployment_capacity;
                output->deployment_can_begin = output->deployment_fielded > 0 &&
                    output->deployment_fielded <= output->deployment_limit;
                break;
            case CampaignMode::objective:
                output->mode = GRANDLEON_UI_OBJECTIVE;
                keep_ui_text(s_ui_headline, substitute_player_names(
                    node_name[0]
                        ? node_name : ui(console::Message::battle_heading)
                ));
                output->headline = s_ui_headline.data();
#ifdef GRANDLEON_MIPSYNC_SIGHT
                output->body = ui(console::Message::scout);
#else
                output->body = story_page_body(substitute_player_names(
                    grandleon_generated_objective_for(s_language_index)
                ));
#endif
                break;
            case CampaignMode::aftermath: {
                output->mode = GRANDLEON_UI_AFTERMATH;
                if (character::defeated_without_route(s_campaign_save.state)) {
                    output->headline = ui(console::Message::defeat);
                    output->body = ui(console::Message::return_to_title);
                    break;
                }
                const bool terminal_loss = node && node->kind == 2U &&
                    character::last_battle_was_lost(s_campaign_save.state, [](std::uint64_t id) {
                        const auto* visit = grandleon_generated_campaign_node_for(id);
                        return visit != nullptr && visit->kind == 1U;
                    });
                keep_ui_text(s_ui_headline, substitute_player_names(
                    node && node->kind == 2U
                    ? ui(terminal_loss ? console::Message::defeat : console::Message::campaign_ended)
                    : node_name[0] ? node_name
                    : s_campaign_victory ? ui(console::Message::story)
                    : ui(console::Message::defeat)
                ));
                output->body = story_page_body(substitute_player_names(
                    story_line ? story_line->text : node && node->kind == 2U
                        ? ui(console::Message::return_to_title)
                    : node_dialogue[0] ? node_dialogue
                        : (s_campaign_victory
                              ? ui(console::Message::campaign_complete)
                              : ui(console::Message::company_regroup))
                ));
                output->headline = s_ui_headline.data();
                break;
            }
            case CampaignMode::statistics: {
                output->mode = GRANDLEON_UI_STATISTICS;
                const auto totals = character::campaign_statistics(s_campaign_save.state);
                output->headline = ui(totals.lost_visit ? console::Message::defeat : console::Message::campaign_complete);
                output->body = ui(console::Message::return_to_title);
                const std::uint32_t values[] = {totals.battles, totals.enemy_defeat_percentage(),
                    totals.allies_fallen, totals.hidden_items_found, totals.conversations};
                const console::Message labels[] = {console::Message::battles_played, console::Message::enemies_defeated,
                    console::Message::allies_fallen, console::Message::hidden_finds, console::Message::conversations};
                for (unsigned row = 0; row < 5; ++row) {
                    output->statistic_values[row] = values[row];
                    output->statistic_labels[row] = ui(labels[row]);
                }
                output->statistics_has_enemies = totals.enemies_encountered != 0U;
                break;
            }
            case CampaignMode::battle_rewards:
                output->mode = GRANDLEON_UI_BATTLE_REWARDS;
                output->headline = ui(console::Message::battle_rewards);
                output->menu_count = static_cast<std::uint8_t>(std::min(reward_page_size,
                    s_battle_rewards.size() - s_battle_reward_offset));
                break;
            case CampaignMode::shared_supplies:
                output->mode = GRANDLEON_UI_SHARED_SUPPLIES;
                output->headline = ui(console::Message::company_store);
                output->speaker = s_shared_supplies.member().name.c_str();
                output->menu_index = static_cast<std::uint16_t>(s_shared_supplies.selected());
                output->menu_count = static_cast<std::uint16_t>(s_shared_supplies.rows().size());
                break;
            case CampaignMode::save_error:
                output->mode = GRANDLEON_UI_SAVE_ERROR;
                output->headline = ui(console::Message::memory_card);
                output->body = ui(s_device && s_device->damaged()
                    ? console::Message::save_damaged : console::Message::save_unavailable);
                break;
            case CampaignMode::help:
                output->mode = GRANDLEON_UI_TITLE_HELP;
                output->headline = ui(console::Message::help);
                output->body = ui(console::Message::how_to_play);
                break;
            case CampaignMode::settings:
                output->mode = GRANDLEON_UI_TITLE_SETTINGS;
                output->headline = ui(console::Message::settings);
                output->body = ui(console::Message::presentation_options);
                break;
            case CampaignMode::battle: break;
        }
        if (story_line && node) {
            const auto& lines = grandleon_generated_campaign_node_lines(s_language_index, node->id);
            output->story_count = static_cast<uint8_t>(std::min<std::size_t>(lines.size(), 255U));
            output->story_line = static_cast<uint8_t>(std::min<std::size_t>(s_story_line_index + 1U, 255U));
        }
        if (output->mode == GRANDLEON_UI_STORY || output->mode == GRANDLEON_UI_AFTERMATH ||
            output->mode == GRANDLEON_UI_OBJECTIVE)
            output->has_more_text = *grandleon_text_page_end(output->body, 32, 10) != 0;
        return;
    }
    if (!s_created || !*s_created) return;
    const sim::EncounterSnapshot& snapshot = s_snapshot;
    if (s_conversation.active()) {
        output->mode = GRANDLEON_UI_CONVERSATION;
        output->headline = s_conversation_speaker.c_str();
        output->menu_count = s_conversation.choices_visible() ? s_conversation.answer_count() : 0;
        output->menu_index = s_conversation.selected();
        output->body = ui(s_conversation.more() ? console::Message::next : console::Message::confirm);
        return;
    }
    if (const auto* line = current_battle_moment_line()) {
        output->mode = GRANDLEON_UI_BATTLE_MOMENT;
        output->portrait_texture = static_cast<std::uint16_t>(portrait_for_line(*line));
        output->dialogue_backdrop = line->backdrop;
        keep_ui_text(s_ui_headline, substitute_player_names(line->speaker));
        const auto body = substitute_player_names(line->text);
        s_battle_body.assign(body.begin(), body.end());
        s_battle_body.push_back(0);
        output->headline = s_ui_headline.data();
        output->body = s_battle_body.data() + s_battle_moment.page_offset;
        output->has_more_text = *grandleon_text_page_end(output->body, 34, 3) != 0;
    } else if (s_retry_prompt) {
        output->mode = GRANDLEON_UI_RETRY;
        output->headline = ui(console::Message::defeat);
        output->retry_votes = s_retry_votes;
        output->local_player = s_local_players;
        return;
    } else if (s_mode == InputMode::pause) output->mode = GRANDLEON_UI_PAUSE;
#ifdef GRANDLEON_MIPSYNC_HISTORY_TRIAL
    else if (s_mode == InputMode::history) output->mode = GRANDLEON_UI_HISTORY;
#endif
    else if (s_mode == InputMode::help) output->mode = GRANDLEON_UI_BATTLE_HELP;
    else if (s_mode == InputMode::settings) {
        output->mode = GRANDLEON_UI_BATTLE_SETTINGS;
    } else if (snapshot.deploying) {
        output->mode = GRANDLEON_UI_DEPLOYMENT;
        if (s_scouting) {
            output->scouting = 1;
            const auto index = static_cast<std::size_t>(s_cursor.y) * snapshot.width + s_cursor.x;
            const auto terrain = snapshot.terrain.empty() ? sim::Terrain::open : snapshot.terrain[index];
            const bool visible = cell_visible(s_cursor, snapshot.width);
            const auto* unit = visible ? unit_at(snapshot, s_cursor) : nullptr;
            output->headline = ui(!visible ? console::Message::unexplored
                : terrain == sim::Terrain::water ? console::Message::water_ground
                : terrain == sim::Terrain::heights ? console::Message::high_ground : console::Message::open_ground);
            if (unit) {
                output->headline = battle_unit_name(*unit);
                output->body = unit->side == sim::Side::second ? "CPU" :
                    unit->local_player == 2 ? "P2" : "P1";
                output->actor_health = unit->health;
                output->actor_maximum = unit->maximum_health;
            }
            return;
        }
    } else if (s_result_frames || s_camera_return_frames) output->mode = GRANDLEON_UI_RESULT;
    else if (snapshot.outcome != sim::Outcome::ongoing && !snapshot.collecting_loot) {
        output->mode = GRANDLEON_UI_COMPLETE;
        output->headline = ui(snapshot.outcome == sim::Outcome::first_side_won
            ? console::Message::encounter_clear : console::Message::defeat);
    } else if (s_ai_active) output->mode = GRANDLEON_UI_OPPONENT;
    // The rules commit the destination before its presentation finishes, so
    // `s_mode` has already advanced to the action menu while the actor is
    // still crossing the board.  Do not cover that movement with a menu the
    // player cannot use yet; reveal it when the last footfall settles.
    else if (s_motion.active) output->mode = GRANDLEON_UI_BROWSE;
    else if (s_mode == InputMode::move) output->mode = GRANDLEON_UI_MOVE;
    else if (s_mode == InputMode::action) output->mode = GRANDLEON_UI_ACTION;
    else if (s_mode == InputMode::pack) output->mode = GRANDLEON_UI_PACK;
    else if (s_mode == InputMode::attack) output->mode = GRANDLEON_UI_ATTACK;
    else if (s_mode == InputMode::ability) output->mode = GRANDLEON_UI_ABILITY;
    else if (s_mode == InputMode::talk) output->mode = GRANDLEON_UI_TALK;
    else output->mode = GRANDLEON_UI_BROWSE;
    if (snapshot.turn_order == sim::TurnOrder::initiative && !s_motion.active) {
        switch (output->mode) {
            case GRANDLEON_UI_BROWSE: case GRANDLEON_UI_MOVE:
            case GRANDLEON_UI_ACTION: case GRANDLEON_UI_ATTACK:
            case GRANDLEON_UI_ABILITY: case GRANDLEON_UI_TALK:
            case GRANDLEON_UI_PACK: case GRANDLEON_UI_OPPONENT:
                output->initiative = initiative_line(snapshot);
                break;
            default: break;
        }
    }
    if ((output->mode == GRANDLEON_UI_BROWSE || output->mode == GRANDLEON_UI_MOVE) &&
        !s_motion.active && snapshot.outcome == sim::Outcome::ongoing &&
        snapshot.active_side == sim::Side::first) {
        const auto enemy = hovered_enemy();
        refresh_threat(enemy);
        output->threat_tile_count = static_cast<std::uint16_t>(s_threat.tiles().size());
        if (enemy || s_threat.pinned()) {
            output->threat_hint = enemy && enemy != s_threat.pinned() ? 1U : 2U;
        }
    }

    const sim::UnitSnapshot* actor = find_unit(snapshot, s_selected);
    if (!actor) actor = unit_at(snapshot, s_cursor);
    if (actor) {
        output->actor_health = actor->health;
        output->actor_maximum = actor->maximum_health;
        output->ability_count = static_cast<std::uint8_t>(actor->ability_ids.size());
        output->local_player = actor->local_player;
        if (output->mode == GRANDLEON_UI_MOVE) output->headline = battle_unit_name(*actor);
    }
    if (output->mode == GRANDLEON_UI_DEPLOYMENT || output->mode == GRANDLEON_UI_ATTACK ||
        output->mode == GRANDLEON_UI_ABILITY || output->mode == GRANDLEON_UI_TALK) {
        refresh_legal_tiles();
        output->legal_tile_count = static_cast<std::uint16_t>(s_legal.tiles.size());
        if (output->mode == GRANDLEON_UI_DEPLOYMENT && s_selected && actor)
            output->headline = battle_unit_name(*actor);
        if (output->mode == GRANDLEON_UI_TALK) {
            const auto* partner = std::find(s_legal.tiles.begin(), s_legal.tiles.end(), s_cursor) != s_legal.tiles.end()
                ? unit_at(snapshot, s_cursor) : nullptr;
            output->headline = partner ? battle_unit_name(*partner) : s_legal.tiles.empty()
                ? grandleon_game_text(GRANDLEON_TEXT_NO_TALK_TARGET) : ui(console::Message::talk_to_whom);
        }
    }
    if (s_turn_banner == TurnBanner::pending &&
        (output->mode == GRANDLEON_UI_BROWSE || output->mode == GRANDLEON_UI_OPPONENT)) {
        s_turn_banner_tick = s_ambient_ticks;
        s_turn_banner = TurnBanner::visible;
    }
    if (s_turn_banner == TurnBanner::visible && s_ambient_ticks - s_turn_banner_tick < 70U)
        output->turn_banner = s_ai_active ? 2 : 1;
    if (output->mode == GRANDLEON_UI_BROWSE && output->camera_settled &&
        !s_motion.active && !s_ai_active && !output->collecting_loot &&
        !output->turn_banner && snapshot.active_side == sim::Side::first &&
        (!s_discovery.content_id || s_ambient_ticks - s_discovery_tick >= 105U)) {
        const bool visible = cell_visible(s_cursor, snapshot.width);
        const auto* hovered = visible ? unit_at(snapshot, s_cursor) : nullptr;
        const auto tile = s_cursor.y * snapshot.width + s_cursor.x;
        const auto terrain = snapshot.terrain.empty() ? sim::Terrain::open : snapshot.terrain[tile];
        const bool known =
#ifdef GRANDLEON_MIPSYNC_SIGHT
            cell_known(s_cursor, snapshot.width);
#else
            visible;
#endif
        output->inspector = hovered ? battle_unit_name(*hovered) : ui(!known ? console::Message::unexplored
            : terrain == sim::Terrain::water ? console::Message::water_ground
            : terrain == sim::Terrain::heights ? console::Message::high_ground : console::Message::open_ground);
        output->inspector_x = s_cursor.x + 1;
        output->inspector_y = s_cursor.y + 1;
        output->inspector_move_cost = (known && tile < snapshot.movement_cost.size())
            ? snapshot.movement_cost[tile] : 1U;
        output->inspector_elev = (known && tile < g_grandleon_terrain_surface_count)
            ? static_cast<std::int8_t>(g_grandleon_terrain_surface_y_q16[tile] / 16384) : 0;
        output->danger_all = s_threat.showing_all() ? 1U : 0U;
        if (hovered) {
            output->actor_health = hovered->health;
            output->actor_maximum = hovered->maximum_health;
        }
        const int focus_x_q16 = s_board_camera_focus.positioned
            ? s_board_camera_focus.x * 65536
            : (grandleon_scene_mutable_entity(g_grandleon_camera_entity_index)
                ? grandleon_scene_mutable_entity(g_grandleon_camera_entity_index)->position[0] : 0);
        output->cursor_on_left = (s_cursor.x * 2 + 1 - s_map_width) * 65536 <= focus_x_q16;
        output->inspector_kind = hovered ? (hovered->side != sim::Side::first ? 3 : hovered->has_acted ? 4
            : hovered->local_player == 2 ? 2 : 1) : 0;
        if (hovered) output->portrait_texture = portrait_for_type(hovered->unit_type_id);
    }
    if (output->mode == GRANDLEON_UI_ACTION || output->mode == GRANDLEON_UI_PACK) {
        output->can_undo = (actor && snapshot.undo_move_unit == actor->id) ? 1U : 0U;
        s_panel_actions = action_menu(actor, snapshot);
        output->menu_count = static_cast<std::uint16_t>(s_panel_actions.count);
        if (actor && s_menu_index < s_panel_actions.count) {
            const auto& row = s_panel_actions.choices[s_menu_index];
            if (row.kind == ActionKind::item) {
                const auto forecast = sim::forecast_item(snapshot, actor->id, actor->id,
                    s_created->encounter.items(), row.content);
                if (forecast && forecast.kind == sim::ItemKind::restore) {
                    output->item_preview = 1;
                    output->actor_health_after = forecast.target_health_after;
                }
            }
        }
    }
    output->menu_index = static_cast<std::uint16_t>(s_menu_index);
    output->deployment_selected = s_selected != 0U ? 1U : 0U;
    output->result_missed = s_last_result_missed ? 1 : 0;
    output->result_damage = s_last_result_damage;
    output->result_counter_damage = s_last_result_counter_damage;
    if (output->mode == GRANDLEON_UI_ATTACK && actor) {
        const sim::UnitSnapshot* target = unit_at(snapshot, s_cursor);
        if (target && unit_visible(*target, snapshot.width)) {
            const auto forecast = battle_attack_forecast(snapshot, actor->id, target->id, s_attack_weapon
#ifdef GRANDLEON_WEAPON_CONDITION
                , s_attack_copy
#endif
            );
            if (forecast) {
                output->forecast_valid = 1;
                output->speaker = battle_unit_name(*target);
                output->target_health = target->health;
                output->target_maximum = target->maximum_health;
                output->target_health_after = forecast.target_health_after;
                output->actor_health_after = forecast.attacker_health_after;
                output->hit_chance = forecast.hit_chance;
                output->damage = forecast.damage;
                output->counter = forecast.counter ? 1 : 0;
                output->counter_chance = forecast.counter_chance;
                output->counter_damage = forecast.counter_damage;
                output->role_damage = forecast.role_damage;
                output->counter_role_damage = forecast.counter_role_damage;
#ifdef GRANDLEON_WEAPON_CONDITION
                output->wear_kind = (forecast.strike_condition.copy_id != 0 ? 1 : 0) |
                    (forecast.counter_condition.copy_id != 0 ? 2 : 0);
                output->weapon_uses = forecast.strike_condition.uses;
                output->counter_uses = forecast.counter_condition.uses;
#endif
            } else output->headline = ui(target->side == actor->side ? console::Message::choose_enemy
                                                                     : console::Message::out_of_range);
        } else output->headline = ui(console::Message::choose_enemy);
    } else if (output->mode == GRANDLEON_UI_ABILITY && actor && s_action_content != 0U) {
        for (const auto& rule : s_created->encounter.abilities()) {
            if (rule.id == s_action_content) {
                output->forecast_heals = rule.kind == sim::AbilityKind::restore;
                break;
            }
        }
        if (!cell_visible(s_cursor, snapshot.width)) {
            output->headline = ui(console::Message::unexplored);
            return;
        }
        const auto ability = std::find(
            actor->ability_ids.begin(), actor->ability_ids.end(), s_action_content
        );
        if (ability != actor->ability_ids.end()) {
            output->ability_index = static_cast<std::uint8_t>(
                std::distance(actor->ability_ids.begin(), ability)
            );
        }
        const sim::UnitSnapshot* target = unit_at(snapshot, s_cursor);
        const sim::UnitId affected = target ? target->id : actor->id;
        const sim::AbilityForecast forecast = sim::forecast_ability(
            snapshot, actor->id, s_action_content,
            s_cursor, affected, s_created->encounter.abilities()
        );
        if (forecast && output->camera_settled) {
            refresh_ability_area(*actor);
            output->area_tile_count = static_cast<std::uint16_t>(s_ability_area.boundary.size());
            output->area_target_count = static_cast<std::uint8_t>(s_ability_area.targets.size());
            output->forecast_heals = forecast.kind == sim::AbilityKind::restore;
        }
        if (forecast && target && forecast.covered && !forecast.spared) {
            output->forecast_valid = 1;
            output->speaker = battle_unit_name(*target);
            output->forecast_heals = forecast.kind == sim::AbilityKind::restore;
            output->target_health = target->health;
            output->target_maximum = target->maximum_health;
            output->target_health_after = forecast.target_health_after;
            output->hit_chance = forecast.hit_chance;
            output->damage = forecast.damage;
            output->restored = forecast.restored;
            if (output->area_tile_count && (!output->forecast_heals || forecast.restored))
                ++output->area_target_count;
        } else output->headline = ui(!forecast ? console::Message::out_of_range
                                     : forecast.spared ? console::Message::target_safe : console::Message::clear_ground);
    }
    if (s_last_result_restored) output->restored = s_last_result_damage;
}

extern "C" uint8_t grandleon_game_action_kind(uint16_t index) {
    if (index >= s_panel_actions.count) return GRANDLEON_ACTION_WAIT;
    switch (s_panel_actions.choices[index].kind) {
        case ActionKind::attack: return GRANDLEON_ACTION_ATTACK;
        case ActionKind::ability: return GRANDLEON_ACTION_ABILITY;
        case ActionKind::item: return GRANDLEON_ACTION_ITEM;
        case ActionKind::talk: return GRANDLEON_ACTION_TALK;
        case ActionKind::wait: return GRANDLEON_ACTION_WAIT;
        case ActionKind::pack:
        case ActionKind::pick_up:
        case ActionKind::drop:
        case ActionKind::exchange:
        case ActionKind::leave:
        case ActionKind::finish_collection: return GRANDLEON_ACTION_EQUIPMENT;
#ifdef GRANDLEON_MIPSYNC_MERCHANT
        case ActionKind::merchant: return GRANDLEON_ACTION_EQUIPMENT;
#endif
    }
    return GRANDLEON_ACTION_WAIT;
}


const char* equipment_label(const std::string& value, unsigned columns) {
    static std::array<char, 256> buffer{};
    const char* begin = value.c_str();
    const char* end = begin;
    unsigned glyphs = 0;
    while (*end && glyphs < columns) { (void)grandleon_text_next(&end); ++glyphs; }
    const bool shortened = *end != 0;
    if (shortened) {
        end = begin;
        for (unsigned i = 0; i + 3 < columns && *end; ++i) (void)grandleon_text_next(&end);
    }
    const auto bytes = std::min<std::size_t>(static_cast<std::size_t>(end - begin), buffer.size() - 4);
    std::copy_n(begin, bytes, buffer.begin());
    auto count = bytes;
    if (shortened) { buffer[count++] = '.'; buffer[count++] = '.'; buffer[count++] = '.'; }
    buffer[count] = 0;
    return buffer.data();
}

extern "C" const char* grandleon_game_reward_line(std::uint8_t row) {
    const auto index = s_battle_reward_offset + row;
    if (index >= s_battle_rewards.size()) return "";
    const auto& reward = s_battle_rewards[index];
    const auto* member = grandleon_generated_campaign_member_for(reward.member.value);
    if (!member) return "";
    std::string text = equipment_label(effective_member_name(*member), 15U);
    text += "  +" + std::to_string(reward.experience) + " XP";
    if (reward.level != reward.previous_level) {
        text += "  ";
        text += ui(console::Message::level_up);
        text += " " + std::to_string(reward.level);
    }
    return equipment_label(text, 36U);
}

extern "C" const char* grandleon_game_supply_text(std::uint16_t row, std::uint8_t field) {
    const auto& rows = s_shared_supplies.rows();
    if (row >= rows.size()) return "";
    const auto& supply = rows[row];
    if (field == 1) return equipment_label(std::to_string(supply.stored), 7U);
    if (field == 2) return equipment_label(std::to_string(supply.held), 7U);
    return equipment_label(grandleon_generated_equipment_name(s_language_index,
        static_cast<std::uint32_t>(supply.item.category), supply.item.stable_id), 23U);
}

extern "C" const char* grandleon_game_action_label(uint16_t index) {
    if (index >= s_panel_actions.count) return "";
    const auto& choice = s_panel_actions.choices[index];
    if (choice.kind == ActionKind::ability) {
        const auto* name = grandleon_generated_ability_name(s_language_index, choice.content);
        return *name ? equipment_label(name, 16U) : ui(console::Message::ability);
    }
    console::Message word = console::Message::pack;
    switch (choice.kind) {
        case ActionKind::attack: word = console::Message::attack; break;
#ifdef GRANDLEON_WEAPON_CONDITION
        case ActionKind::weapon_menu: return ui(console::Message::attack);
        case ActionKind::ground_menu: return ui(console::Message::pick_up);
        case ActionKind::next_page: return ui(console::Message::next);
#endif
        case ActionKind::item: word = console::Message::use_item; break;
        case ActionKind::pick_up: word = console::Message::pick_up; break;
        case ActionKind::drop: word = console::Message::drop; break;
        case ActionKind::exchange: word = console::Message::exchange; break;
        case ActionKind::leave: return ui(console::Message::leave);
        case ActionKind::finish_collection: return ui(console::Message::finish_collection);
#ifdef GRANDLEON_MIPSYNC_MERCHANT
        case ActionKind::merchant: return ui(console::Message::shop);
#endif
        default: break;
    }
    std::string label{ui(word)};
    if (choice.content) {
        label += " ";
#ifdef GRANDLEON_WEAPON_CONDITION
        if (choice.copy == sim::ordinary_weapon_copy) {
            label += ui(console::Message::ordinary_weapon);
            label += ' ';
        } else if (choice.copy != 0) {
            label += "#" + std::to_string(choice.number) + " " + std::to_string(choice.uses) + " ";
            label += ui(console::Message::weapon_uses);
            label += ' ';
        }
#endif
        label += grandleon_generated_equipment_name(s_language_index,
            static_cast<std::uint32_t>(choice.category), choice.content);
        if (choice.quantity > 1) { label += " x"; label += std::to_string(choice.quantity); }
    }
    return equipment_label(label, s_mode == InputMode::pack ? 29U : 16U);
}

extern "C" const char* grandleon_game_pack_heading(void) {
#ifdef GRANDLEON_WEAPON_CONDITION
    if (s_pack_weapons) return ui(console::Message::attack);
    if (s_pack_ground_list) return ui(console::Message::pick_up);
#endif
    const auto* actor = find_unit(s_snapshot, s_selected);
    if (!actor) return ui(console::Message::pack);
    const auto held = sim::carried_count(actor->carried_inventory);
    std::string label{ui(s_pack_ground && actor->states_carry_capacity && held >= actor->carry_capacity
        ? console::Message::pack_full : console::Message::pack)};
    label += " "; label += std::to_string(held);
    if (actor->states_carry_capacity) { label += "/"; label += std::to_string(actor->carry_capacity); }
    return equipment_label(label, 30U);
}

extern "C" const char* grandleon_game_pack_incoming(void) {
    for (const auto& pile : s_snapshot.ground_items) {
        if (pile.id == s_pack_ground) return equipment_label(grandleon_generated_equipment_name(
            s_language_index, static_cast<std::uint32_t>(pile.stack.category), pile.stack.content_id), 30U);
    }
    return "";
}

extern "C" const char* grandleon_game_conversation_line(uint8_t index) {
    return s_conversation.active() && index < view::ConversationMenu::lines_per_page
        ? s_conversation.line(index).c_str() : "";
}

extern "C" const char* grandleon_game_conversation_answer(uint8_t index) {
    return s_conversation.active() && s_conversation.choices_visible() &&
        index < s_conversation.answer_count() ? s_conversation.label(index).c_str() : "";
}

extern "C" const char* grandleon_game_discovery_notice(void) {
    if (s_campaign_mode != CampaignMode::battle || s_discovery.content_id == 0U ||
        s_motion.active || s_ambient_ticks - s_discovery_tick >= 105U) return "";
    return equipment_label(grandleon_generated_equipment_name(s_language_index,
        static_cast<std::uint32_t>(s_discovery.content_category), s_discovery.content_id), 22U);
}

extern "C" const char* grandleon_game_discovery_heading(void) {
    return ui(console::Message::found_equipment);
}

extern "C" const char* grandleon_game_discovery_pack_full(void) {
    return s_discovery.ground_item_id != 0U ? ui(console::Message::pack_full) : "";
}

extern "C" const char* grandleon_game_gold(void) {
    std::uint64_t total = 0;
    for (const auto& stack : s_campaign_save.state.store) {
        if (stack.item.category == grandleon::core::ContentCategory::currency &&
            stack.item.stable_id == grandleon::core::gold_currency_id) total += stack.quantity;
    }
    if (s_campaign_mode == CampaignMode::battle && !s_campaign_completion_handled) {
        for (const auto& event : s_battle_events) {
            if (event.type != sim::EventType::gold_gained || event.amount <= 0 ||
                event.content_category != grandleon::core::ContentCategory::currency ||
                event.content_id != grandleon::core::gold_currency_id) continue;
            const auto source = grandleon_generated_unit_source(event.related_unit_id);
            for (const auto& member : grandleon_generated_campaign_members()) {
                if (member.source_id == source && camp::find_unit(s_campaign_save.state, {member.persistent_id})) {
                    total += static_cast<unsigned>(event.amount);
                    break;
                }
            }
        }
    }
    if (!grandleon_generated_carried_inventory() && total == 0) return "";
    return equipment_label(std::string{ui(console::Message::gold)} + " " + std::to_string(total), 18U);
}

#ifdef GRANDLEON_MIPSYNC_MERCHANT
extern "C" const char* grandleon_game_merchant_line(uint8_t field) {
    const auto status = s_journaled_battle ? s_journaled_battle->merchant_status() : std::nullopt;
    if (!status) return "";
    if (field == 2U && status->remaining == 0U) return ui(console::Message::sold_out);
    const auto label = field == 0U ? console::Message::price : field == 1U ? console::Message::gold : console::Message::stock;
    const auto value = field == 0U ? status->offer.price : field == 1U ? status->gold : status->remaining;
    return equipment_label(std::string{ui(label)} + " " + std::to_string(value), 20U);
}
#endif

extern "C" const char* grandleon_game_shop_offer(uint16_t index, uint8_t field) {
    if (index >= s_shop_company.shop_offers.size()) return "";
    const auto& view = s_shop_company.shop_offers[index];
    if (field == 1) return equipment_label(std::to_string(view.offer.price), 7);
    if (field == 2) return view.limited ? equipment_label(std::to_string(view.remaining), 5) : "--";
    return equipment_label(grandleon_generated_equipment_name(s_language_index,
        static_cast<std::uint32_t>(view.offer.category), view.offer.content_id), 23);
}
extern "C" const char* grandleon_game_deployment_member(uint16_t index) {
    if (index >= s_deployment_company.size()) return "";
    const auto& choice = s_deployment_company[index];
    const auto* member = grandleon_generated_campaign_member_for(choice.member.value);
    if (!member) return "";
    s_deployment_label = choice.fielded ? "[X] " : "[ ] ";
    if (s_local_players == 2U) {
        s_deployment_label += std::to_string(choice.player) + "P ";
    }
    s_deployment_label += effective_member_name(*member);
    return s_deployment_label.c_str();
}

extern "C" const char* grandleon_game_shop_player(uint8_t player, uint8_t field) {
    if (player >= s_shop_controller.players()) return "";
    const auto& state = s_shop_controller.state(player);
    const auto* hero = s_shop_controller.member(s_shop_company, player);
    if (field == 0) return hero ? equipment_label(hero->name, s_shop_controller.players() == 2 ? 16 : 35) : ui(console::Message::shop_no_heroes);
    if (field == 1) {
        if (!hero) return "";
        std::uint64_t count = 0;
        for (const auto& stack : hero->carried) count += stack.quantity;
        std::string label = std::string{ui(console::Message::pack)} + " " + std::to_string(count);
        if (hero->states_carry_capacity) label += "/" + std::to_string(hero->carry_capacity);
        return equipment_label(label, 19);
    }
    if (state.error != client::ManagementError::none) return equipment_label(ui(
        state.error == client::ManagementError::inventory_full ? console::Message::pack_full :
        state.error == client::ManagementError::sold_out ? console::Message::sold_out :
        state.error == client::ManagementError::insufficient_gold ? console::Message::insufficient_gold : console::Message::shop_unavailable), s_shop_controller.players() == 2 ? 18 : 35);
    if (state.ready) return ui(console::Message::ready);
    const auto* offer = s_shop_controller.offer(s_shop_company, player);
    return offer ? equipment_label(grandleon_generated_equipment_name(s_language_index,
        static_cast<std::uint32_t>(offer->offer.category), offer->offer.content_id), s_shop_controller.players() == 2 ? 18 : 35) : "";
}

extern "C" const char* grandleon_game_text(uint8_t text_id) {
    switch (text_id) {
#ifdef GRANDLEON_MIPSYNC_HISTORY_TRIAL
        case GRANDLEON_TEXT_HISTORY: return ui(console::Message::history);
        case GRANDLEON_TEXT_NO_HISTORY: return ui(console::Message::no_visible_history);
        case GRANDLEON_TEXT_HP_LOST: return ui(console::Message::hp_lost);
#endif
        case GRANDLEON_TEXT_SHOP: return ui(console::Message::shop);
        case GRANDLEON_TEXT_PRICE: return ui(console::Message::price);
        case GRANDLEON_TEXT_STOCK: return ui(console::Message::stock);
        case GRANDLEON_TEXT_READY: return ui(console::Message::ready);
        case GRANDLEON_TEXT_SHOP_NAVIGATION: return ui(console::Message::shop_navigation);
        case GRANDLEON_TEXT_BUY: return ui(console::Message::shop_buy);
        case GRANDLEON_TEXT_GIVE: return ui(console::Message::give);
        case GRANDLEON_TEXT_TAKE: return ui(console::Message::return_supply);
        case GRANDLEON_TEXT_PACK: return ui(console::Message::pack);
        case GRANDLEON_TEXT_ROLE_MODIFIER: return ui(console::Message::role_modifier);
#ifdef GRANDLEON_WEAPON_CONDITION
        case GRANDLEON_TEXT_WEAPON_USES: return ui(console::Message::weapon_uses);
        case GRANDLEON_TEXT_WEAPON_COUNTER: return ui(console::Message::counter_short);
#endif
        case GRANDLEON_TEXT_NEW_GAME:
            return ui(console::Message::new_game);
        case GRANDLEON_TEXT_CONTINUE:
            return ui(console::Message::continue_game);
        case GRANDLEON_TEXT_COLLECTION:
            return ui(console::Message::collect_equipment);
        case GRANDLEON_TEXT_HELP:
            return ui(console::Message::help);
        case GRANDLEON_TEXT_SETTINGS:
            return ui(console::Message::settings);
        case GRANDLEON_TEXT_ONE_PLAYER:
            return ui(console::Message::one_player);
        case GRANDLEON_TEXT_TWO_PLAYERS:
            return ui(console::Message::two_players);
        case GRANDLEON_TEXT_CLOSE_VIEW:
            return ui(console::Message::close_view);
        case GRANDLEON_TEXT_BOARD_ZOOM:
            return ui(console::Message::board_zoom);
        case GRANDLEON_TEXT_ZOOM_CLOSE:
            return ui(console::Message::zoom_close);
        case GRANDLEON_TEXT_ZOOM_NORMAL:
            return ui(console::Message::zoom_normal);
        case GRANDLEON_TEXT_ZOOM_WIDE:
            return ui(console::Message::zoom_wide);
        case GRANDLEON_TEXT_REDUCED_MOTION:
            return ui(console::Message::reduced_motion);
        case GRANDLEON_TEXT_SHOW_FPS:
            return ui(console::Message::show_fps);
        case GRANDLEON_TEXT_LANGUAGE:
            return ui(console::Message::language);
        case GRANDLEON_TEXT_MUSIC:
            return ui(console::Message::music_volume);
        case GRANDLEON_TEXT_EFFECTS:
            return ui(console::Message::effects_volume);
        case GRANDLEON_TEXT_ON:
            return ui(console::Message::on);
        case GRANDLEON_TEXT_OFF:
            return ui(console::Message::off);
        case GRANDLEON_TEXT_BACK:
            return ui(console::Message::back_button);
        case GRANDLEON_TEXT_MENU:
            return ui(console::Message::menu);
        case GRANDLEON_TEXT_RESUME:
            return ui(console::Message::resume);
        case GRANDLEON_TEXT_OPPONENT_TURN:
            return ui(console::Message::opponent_turn);
        case GRANDLEON_TEXT_YOUR_TURN:
            return ui(console::Message::your_turn);
        case GRANDLEON_TEXT_AREA_UNITS:
            return std::string_view(game_language()) == "en" ? "UNITS" : "UNID.";
        case GRANDLEON_TEXT_STEPS: {
            const auto language = std::string_view(game_language());
            return language == "es" ? "PASOS" : language == "pt-BR" ? "PASSOS" : "STEPS";
        }
        case GRANDLEON_TEXT_COST: {
            const auto language = std::string_view(game_language());
            return language == "es" ? "COSTE" : language == "pt-BR" ? "CUSTO" : "COST";
        }
        case GRANDLEON_TEXT_NO_TALK_TARGET: {
            const auto language = std::string_view(game_language());
            return language == "es" ? "NADIE AL ALCANCE" :
                   language == "pt-BR" ? "NINGUÉM AO ALCANCE" : "NO ONE IN REACH";
        }
        case GRANDLEON_TEXT_CHARACTER_NAME:
            return ui(console::Message::character_name);
        case GRANDLEON_TEXT_CHOOSE_NAME:
            return ui(console::Message::choose_name);
        case GRANDLEON_TEXT_REQUIRED:
            return ui(console::Message::required);
        case GRANDLEON_TEXT_TYPE_NAME:
            return ui(console::Message::type_name);
        case GRANDLEON_TEXT_ERASE:
            return ui(console::Message::erase);
        case GRANDLEON_TEXT_KEEP:
            return ui(console::Message::keep);
        case GRANDLEON_TEXT_SAVE:
            return ui(console::Message::save_action);
        case GRANDLEON_TEXT_MOVE_CURSOR:
            return ui(console::Message::move_cursor);
        case GRANDLEON_TEXT_RETRY:
            return ui(console::Message::retry_battle);
        case GRANDLEON_TEXT_ACCEPT_DEFEAT:
            return ui(console::Message::accept_defeat);
        case GRANDLEON_TEXT_SCOUT:
            return ui(console::Message::scout);
        case GRANDLEON_TEXT_PIN_THREAT:
            return ui(console::Message::pin_threat);
        case GRANDLEON_TEXT_UNPIN_THREAT:
            return ui(console::Message::unpin_threat);
        case GRANDLEON_TEXT_CROSS_CONFIRM:
            return ui(console::Message::cross_confirm);
        case GRANDLEON_TEXT_CIRCLE_BACK:
            return ui(console::Message::circle_back);
        case GRANDLEON_TEXT_START_MENU:
            return ui(console::Message::start_menu);
        case GRANDLEON_TEXT_COMBAT_PLAYBACK:
            return ui(console::Message::combat_playback_help);
        case GRANDLEON_TEXT_CROSS_CIRCLE_RETURN:
            return ui(console::Message::cross_circle_return);
        case GRANDLEON_TEXT_ENCOUNTER_CLEAR:
            return ui(console::Message::encounter_clear);
        case GRANDLEON_TEXT_ATTACK:
            return ui(console::Message::attack);
        case GRANDLEON_TEXT_WAIT:
            return ui(console::Message::wait);
        case GRANDLEON_TEXT_ABILITY:
            return ui(console::Message::ability);
        case GRANDLEON_TEXT_ITEM:
            return ui(console::Message::inventory);
        case GRANDLEON_TEXT_TALK:
            return ui(console::Message::talk);
        case GRANDLEON_TEXT_ACTION:
            return ui(console::Message::action_heading);
        case GRANDLEON_TEXT_MOVE:
            return ui(console::Message::walk);
        case GRANDLEON_TEXT_HIT:
            return ui(console::Message::hit);
        case GRANDLEON_TEXT_MEND:
            return ui(console::Message::mend);
        case GRANDLEON_TEXT_COUNTER:
            return ui(console::Message::counter);
        case GRANDLEON_TEXT_MISS:
            return ui(console::Message::miss);
        case GRANDLEON_TEXT_RESTORED:
            return ui(console::Message::restored);
        case GRANDLEON_TEXT_DAMAGE:
            return ui(console::Message::damage);
        case GRANDLEON_TEXT_RETURN_TO_TITLE:
            return ui(console::Message::return_to_title);
        case GRANDLEON_TEXT_COMPANY_REGROUP:
            return ui(console::Message::company_regroup);
        case GRANDLEON_TEXT_MEMORY_CARD:
            return ui(console::Message::memory_card);
        case GRANDLEON_TEXT_SAVE_UNAVAILABLE:
            return ui(console::Message::save_unavailable);
        case GRANDLEON_TEXT_CAMPAIGN_TAGLINE:
            return ui(console::Message::campaign_tagline);
        case GRANDLEON_TEXT_DEPLOYMENT:
            return ui(console::Message::deployment);
        case GRANDLEON_TEXT_SELECT:
            return ui(console::Message::select);
        case GRANDLEON_TEXT_DEPLOY:
            return ui(console::Message::deploy);
        case GRANDLEON_TEXT_BEGIN:
            return ui(console::Message::begin);
    }
    return "";
}

extern "C" const char* grandleon_game_name_key(
    uint8_t row, uint8_t column
) {
    return client::ConsoleNameEditor::key(row, column).label;
}

extern "C" void grandleon_game_set_fps(uint16_t fps) {
    s_measured_fps = fps;
}

extern "C" int grandleon_game_combat_view_active(void) {
    return (s_result_frames || s_camera_return_frames) && s_result_close_combat;
}

extern "C" void grandleon_game_screen_shake(int8_t* ox, int8_t* oy) {
    *ox = 0;
    *oy = 0;
    if (s_reduced_motion || !s_result_frames) return;
    const int elapsed = s_result_duration - s_result_frames;
    const bool counter = result_counter_beat(elapsed);
    const int age = elapsed - result_impact(counter);
    if (age < 0 || age >= 5) return;
    const bool missed = counter ? s_counter_missed : s_last_result_missed;
    if (missed) return;
    const auto follower = find_unit(s_snapshot, counter ? s_combat_attacker : s_combat_target);
    const bool lethal = follower && !sim::on_board(*follower);
    const int mag = (5 - age) > 2 ? (lethal ? 3 : 2) : 1;
    *ox = static_cast<int8_t>((age & 1) ? mag : -mag);
    *oy = static_cast<int8_t>((age & 2) ? 1 : -1);
}

extern "C" int grandleon_game_overview_active(void) {
    return s_campaign_mode == CampaignMode::battle && s_stage_overview.active();
}

extern "C" int grandleon_game_scroll_display(void) {
    return s_campaign_mode == CampaignMode::battle &&
        (s_mode == InputMode::browse || s_mode == InputMode::move) &&
        s_battle_moment.dialogue_ids.empty() && !s_result_frames && !s_camera_return_frames &&
        s_scroll_scenery_active && s_horizontal_pan_input && s_scroll_plane_stable;
}

extern "C" int grandleon_game_static_packets_stable(void) {
#ifdef GRANDLEON_MIPSYNC_SIGHT
    return 0;
#else
    return s_campaign_mode == CampaignMode::battle && s_created && *s_created &&
        !s_stage_overview.active() && !grandleon_game_combat_view_active() &&
        s_static_camera_at_target && !s_scroll_scenery_active;
#endif
}

extern "C" int grandleon_game_world_packets_stable(void) {
    // On-board impacts change actors. The static floor keeps its own keys.
    return !s_result_frames && !s_camera_return_frames && !s_motion.active &&
        grandleon_game_static_packets_stable();
}

extern "C" void grandleon_game_log_static_packets(
    uint32_t hits, uint32_t misses, uint32_t bytes, uint32_t heads, uint32_t rejects,
    uint32_t world_free_min, uint32_t world_near_limit_frames
) {
    psx::Line().text("MIPSYNC_STATIC_PACKETS hits=").decimal(hits)
        .text(" misses=").decimal(misses).text(" bytes=").decimal(bytes)
        .text(" heads=").decimal(heads).text(" rejects=").decimal(rejects)
        .text(" world_free_min=").decimal(world_free_min)
        .text(" world_near_limit_frames=").decimal(world_near_limit_frames).flush();
}

extern "C" void grandleon_game_log_world_packets(uint32_t hits, uint32_t misses, uint32_t bytes) {
    psx::Line().text("MIPSYNC_WORLD_PACKETS hits=").decimal(hits)
        .text(" misses=").decimal(misses).text(" bytes=").decimal(bytes).flush();
}

static void restart_battle() {
#ifdef GRANDLEON_MIPSYNC_BATTLE_JOURNAL
    if (s_journaled_battle && !s_journaled_battle->rewind(*s_battle_opening)) {
        s_battle_journal_error = sim::CommandError::checkpoint_failed;
        s_retry_votes = 0U;
        return;
    }
#endif
    s_created->encounter = *s_battle_opening;
#ifdef GRANDLEON_MIPSYNC_SIGHT
    s_battle_sight = client::BattleSight(s_sight_seed);
    s_snapshot = observe_battle_sight(s_created->encounter.snapshot());
    log_battle_sight("retry");
#else
    s_snapshot = s_created->encounter.snapshot();
#endif
#ifdef GRANDLEON_MIPSYNC_BATTLE_JOURNAL
    s_battle_events.resize(s_battle_deployment_events);
#else
    s_battle_events.clear();
#endif
#ifdef GRANDLEON_MIPSYNC_HISTORY_TRIAL
    s_history_count = s_history_next = 0;
#endif
    s_discovery = {};
    s_motion = {};
    s_selected = 0;
    s_retry_prompt = false;
    s_retry_votes = 0;
    s_threat = {};
    s_initiative_dirty = true;
    s_movement_tiles_unit = 0;
    s_legal.mode = InputMode::browse;
    s_ability_area.actor = 0;
    s_mode = InputMode::browse;
    s_turn_banner = TurnBanner::inactive;
    s_ai_active = s_snapshot.active_side == sim::Side::second;
    s_board_camera_focus = {};
    s_scenery_view.valid = false;
    std::fill_n(s_visibility_revealed, std::size(s_visibility_revealed), false);
    std::fill_n(g_grandleon_scroll_roof_revealed, g_grandleon_scroll_roof_group_count, 0U);
    (void)update_visual_visibility(s_snapshot);
    bool seated[2]{};
    for (const auto& unit : s_snapshot.units) {
        if (!sim::on_board(unit) || unit.side != sim::Side::first) continue;
        const auto seat = unit.local_player > 1U ? 1U : 0U;
        if (seated[seat]) continue;
        s_player_cursors[seat] = unit.position;
        seated[seat] = true;
    }
    if (!seated[0]) s_player_cursors[0] = s_player_cursors[1];
    if (!seated[1]) s_player_cursors[1] = s_player_cursors[0];
    s_focus_player = seated[0] ? 0U : 1U;
    s_cursor = s_player_cursors[s_focus_player];
    sync_scene(s_snapshot);
    queue_battle_moments(1U, 0U, true);
    (void)activate_pending_battle_moment();
    psx::Line().text("MIPSYNC_BATTLE_RETRY").flush();
}

#ifdef GRANDLEON_MIPSYNC_BATTLE_JOURNAL
void leave_journaled_battle() {
    hide_board();
    s_battle_journal_error = sim::CommandError::none;
    s_merchant_purchased = false;
    s_journaled_battle.reset();
    s_battle_journal.reset();
    ++s_battle_journal_generation;
    if (grandleon_generated_current_node_id == grandleon_generated_boot_node_id) {
        grandleon_platform_card_begin();
        s_continue_available = restore_campaign_card();
        grandleon_platform_card_end();
        s_campaign_mode = CampaignMode::title;
        return;
    }
    const auto* node = grandleon_generated_campaign_node_for(grandleon_generated_boot_node_id);
    if (node && node->disc_path && node->disc_path[0]) grandleon_platform_load_stage(node->disc_path);
    s_campaign_mode = CampaignMode::save_error;
}
#endif

int grandleon_game_update(uint16_t player_one, uint16_t player_two) {
    ++s_ambient_ticks;
    std::uint16_t pressed = player_one;
    unsigned theme = grandleon_generated_title_music < 6U ? grandleon_generated_title_music : 0U;
    if (s_campaign_mode == CampaignMode::battle) {
        theme = g_grandleon_visibility_cell_count ? 3U : 1U;
#ifdef GRANDLEON_MIPSYNC_SIGHT
        if (!s_snapshot.player_sight.empty()) theme = 3U;
#endif
        if (s_campaign_save.state.progress.history.size() >= 3U) theme = 4U;
        if (s_snapshot.deploying) theme = 2U;
    } else if (s_campaign_mode == CampaignMode::aftermath || s_campaign_mode == CampaignMode::statistics ||
               s_campaign_mode == CampaignMode::battle_rewards) {
        theme = s_campaign_victory ? 5U : 2U;
    } else if (s_campaign_mode == CampaignMode::prologue || s_campaign_mode == CampaignMode::objective ||
               s_campaign_mode == CampaignMode::shop || s_campaign_mode == CampaignMode::shared_supplies) {
        theme = 2U;
    }
    grandleon_audio_theme(theme);
    const auto pad = player_one | (s_local_players == 2U ? player_two : 0U);
    if ((pad & pad_circle) && !s_ai_active && !s_motion.active && !s_result_frames) {
        if (s_campaign_mode != CampaignMode::battle || s_mode != InputMode::browse ||
            s_threat.pinned() || s_threat.showing_all()) {
            grandleon_audio_cue(GRANDLEON_SOUND_CANCEL);
        }
    } else if ((pad & pad_cross) && !s_ai_active && !s_motion.active && !s_result_frames) {
        grandleon_audio_cue(
            s_campaign_mode == CampaignMode::prologue || s_campaign_mode == CampaignMode::aftermath ||
            s_battle_moment.active || s_conversation.active() ? GRANDLEON_SOUND_DIALOGUE : GRANDLEON_SOUND_CONFIRM);
    } else if ((pad & pad_directions) && !s_ai_active && !s_motion.active && !s_result_frames) {
        grandleon_audio_cue(GRANDLEON_SOUND_FOCUS);
    }
#ifdef GRANDLEON_MIPSYNC_BATTLE_JOURNAL
    if (s_battle_journal_error != sim::CommandError::none || s_merchant_purchased) {
        const bool first_seat = s_local_players == 1U || s_focus_player == 0U ||
            (s_battle_journal_error == sim::CommandError::checkpoint_failed && s_ai_active);
        const auto owner = first_seat ? player_one : player_two;
        if (owner & pad_circle) {
            if (s_battle_journal_error == sim::CommandError::checkpoint_failed || s_campaign_mode == CampaignMode::save_error)
                leave_journaled_battle();
            else {
                s_battle_journal_error = sim::CommandError::none;
                s_merchant_purchased = false;
            }
        } else if (owner & pad_cross) {
            if (s_campaign_mode == CampaignMode::save_error) {
                if (s_battle_journal_error == sim::CommandError::checkpoint_failed) {
                    s_battle_journal_error = sim::CommandError::none;
                    if (!start_encounter()) s_campaign_mode = CampaignMode::save_error;
                }
            } else {
                s_battle_journal_error = sim::CommandError::none;
                s_merchant_purchased = false;
            }
        }
        return 0;
    }
#endif
    if (s_campaign_mode != CampaignMode::battle) {
        if (!pressed && !player_two) return 0;
        if (s_campaign_mode == CampaignMode::shared_supplies) {
            const auto input = s_local_players == 2U ? player_one | player_two : player_one;
            if (input & pad_start) {
                s_shared_supplies = {};
                s_campaign_mode = CampaignMode::objective;
                return 0;
            }
            if (input & (pad_left | pad_right)) s_shared_supplies.move_member(input & pad_left ? -1 : 1);
            if (input & (pad_up | pad_down)) s_shared_supplies.move_row(input & pad_up ? -1 : 1);
            if (input & (pad_cross | pad_circle)) transfer_shared_supply((input & pad_cross) != 0);
            return 0;
        }
        if (s_campaign_mode == CampaignMode::battle_rewards) {
            if (((player_one | player_two) & pad_cross) != 0) {
                s_battle_reward_offset += reward_page_size;
                if (s_battle_reward_offset >= s_battle_rewards.size()) {
                    s_battle_rewards.clear();
                    show_battle_aftermath();
                }
            }
            return 0;
        }
        if (s_campaign_mode == CampaignMode::shop) {
            const std::array<std::uint16_t,2> input{player_one,player_two};
            for (unsigned player=0;player<s_shop_controller.players();++player) {
                const auto keys=input[player];
                if (!keys) continue;
                s_shop_focus=static_cast<std::uint8_t>(player);
                if (keys & pad_up) s_shop_controller.move_offer(s_shop_company,player,-1);
                if (keys & pad_down) s_shop_controller.move_offer(s_shop_company,player,1);
                if (keys & pad_left) s_shop_controller.cycle_member(s_shop_company,player,-1);
                if (keys & pad_right) s_shop_controller.cycle_member(s_shop_company,player,1);
                if (keys & pad_circle) s_shop_controller.cancel(player);
                if (keys & pad_start) s_shop_controller.toggle_ready(s_shop_company,player);
                if (keys & pad_cross) {
                    const auto intent=s_shop_controller.confirm(s_shop_company,player);
                    if (intent.verb==client::ManagementVerb::buy) {
                        const auto result=buy_shop_copy(intent);
                        s_shop_company=shop_company();
                        s_shop_controller.committed(s_shop_company,player,result);
                        if (!result) psx::Line().text("MIPSYNC_SHOP refused=").decimal(static_cast<unsigned>(result.error)).text(" player=").decimal(player+1U).flush();
                    }
                }
            }
            if (s_shop_controller.all_ready()) {
                s_shop_company = {};
                if (open_company_deployment()) return 0;
                if (!start_encounter()) {
                    s_campaign_mode = CampaignMode::save_error;
                    return 0;
                }
                return 2;
            }
            return 0;
        }
        if (s_campaign_mode == CampaignMode::title) {
            const unsigned count = s_continue_available ? 4U : 3U;
            if (pressed & pad_up) {
                s_campaign_menu_index = s_campaign_menu_index == 0U
                    ? count - 1U : s_campaign_menu_index - 1U;
            }
            if (pressed & pad_down) {
                s_campaign_menu_index = (s_campaign_menu_index + 1U) % count;
            }
            if (pressed & pad_cross) {
                if (s_campaign_menu_index == 0) {
                    s_campaign_menu_index = 0;
                    if (grandleon_generated_player_mode == 1U) {
                        begin_new_campaign(1U);
                    } else if (grandleon_generated_player_mode == 2U) {
                        begin_new_campaign(2U);
                    } else {
                        s_campaign_mode = CampaignMode::players;
                    }
                } else if (s_continue_available && s_campaign_menu_index == 1U) {
                    route_active_campaign_node();
                } else if (s_campaign_menu_index ==
                           (s_continue_available ? 2U : 1U)) {
                    s_campaign_mode = CampaignMode::help;
                } else {
                    s_settings_menu_index = 0U;
                    s_campaign_mode = CampaignMode::settings;
                }
            }
            return 0;
        }
        if (s_campaign_mode == CampaignMode::help) {
            if (pressed & (pad_cross | pad_circle | pad_start)) {
                s_campaign_menu_index = 0U;
                s_campaign_mode = CampaignMode::title;
            }
            return 0;
        }
        if (s_campaign_mode == CampaignMode::settings) {
            adjust_settings_menu(pressed);
            if (pressed & (pad_circle | pad_start)) {
                s_campaign_menu_index = 0U;
                s_campaign_mode = CampaignMode::title;
            }
            return 0;
        }
        if (s_campaign_mode == CampaignMode::players) {
            if (pressed & (pad_up | pad_down)) {
                s_campaign_menu_index ^= 1U;
            }
            if (pressed & pad_circle) {
                s_campaign_menu_index = 0;
                s_campaign_mode = CampaignMode::title;
            } else if (pressed & pad_cross) {
                begin_new_campaign(s_campaign_menu_index + 1U);
            }
            return 0;
        }
        if (s_campaign_mode == CampaignMode::name) {
            if (!s_name_editor) {
                s_campaign_mode = CampaignMode::save_error;
                return 0;
            }
            if (pressed & pad_triangle) {
                finish_player_name(client::ConsoleNameAnswer::cancel);
            } else if (pressed & pad_circle) {
                s_name_editor->erase();
            } else if (pressed & pad_start) {
                const client::ConsoleNameAnswer answer = s_name_editor->save();
                if (answer != client::ConsoleNameAnswer::editing) {
                    finish_player_name(answer);
                }
            } else if (pressed & pad_cross) {
                const client::ConsoleNameAnswer answer =
                    s_name_editor->activate();
                if (answer == client::ConsoleNameAnswer::use_default) {
                    finish_player_name(answer);
                }
            } else {
                s_name_editor->move(
                    (pressed & pad_right) ? 1 : (pressed & pad_left) ? -1 : 0,
                    (pressed & pad_down) ? 1 : (pressed & pad_up) ? -1 : 0
                );
            }
            return 0;
        }
        if ((pressed & pad_cross) &&
            (s_campaign_mode == CampaignMode::prologue || s_campaign_mode == CampaignMode::objective ||
             s_campaign_mode == CampaignMode::aftermath)) {
            grandleon_ui_state page{};
            grandleon_game_ui_state(&page);
            if (page.has_more_text) {
                const char* next = grandleon_text_page_end(page.body, 32, 10);
                s_story_page_offset += static_cast<std::size_t>(next - page.body);
                psx::Line().text("MIPSYNC_STORY_PAGE offset=")
                    .decimal(static_cast<unsigned>(s_story_page_offset)).flush();
                return 0;
            }
        }
        if ((pressed & pad_cross) &&
            (s_campaign_mode == CampaignMode::prologue || s_campaign_mode == CampaignMode::aftermath)) {
            const auto* line = current_story_line();
            const auto* node = active_campaign_node();
            if (line && node) {
                const auto& lines = grandleon_generated_campaign_node_lines(s_language_index, node->id);
                if (s_story_line_index + 1 < lines.size()) {
                    ++s_story_line_index;
                    s_story_page_offset = 0;
                    psx::Line().text("MIPSYNC_STORY_LINE index=")
                        .decimal(static_cast<unsigned>(s_story_line_index)).flush();
                    return 0;
                }
            }
        }
        if (s_campaign_mode == CampaignMode::prologue && (pressed & (pad_cross | pad_start))) {
            if (advance_story()) {
                s_continue_available = true;
                route_after_player_names();
            } else {
                s_campaign_mode = CampaignMode::save_error;
            }
            return 0;
        }
        if (s_campaign_mode == CampaignMode::objective) {
#if defined(GRANDLEON_MIPSYNC_CAMPAIGN_PROBE)
            if ((pressed & pad_square) &&
                active_node_is(grandleon_generated_current_node_id)) {
                if (complete_battle(true, true)) {
                    s_campaign_victory = true;
                    enter_after_player_names(CampaignMode::aftermath);
                } else {
                    s_campaign_mode = CampaignMode::save_error;
                }
                return 0;
            }
#endif
            if (!(pressed & pad_cross)) return 0;
            if (open_company_deployment()) return 0;
            if (!start_encounter()) {
                s_campaign_mode = CampaignMode::save_error;
                return 0;
            }
            return 2;
        }
        if (s_campaign_mode == CampaignMode::company_deployment) {
            const auto count = s_deployment_company.size();
            const auto controls = s_local_players == 2U ? (player_one | player_two) : pressed;
            if (controls & pad_circle) {
                s_campaign_mode = CampaignMode::objective;
                return 0;
            }
            if (controls & pad_up) s_deployment_row = (s_deployment_row + count - 1U) % count;
            if (controls & pad_down) s_deployment_row = (s_deployment_row + 1U) % count;
            auto& choice = s_deployment_company[s_deployment_row];
            if ((controls & pad_cross) && !choice.required) choice.fielded = !choice.fielded;
            if (!(controls & pad_start) || company_fielded_count() == 0 ||
                company_fielded_count() > grandleon_generated_deployment_capacity) return 0;
            if (!save_company_deployment() || !start_encounter()) {
                s_campaign_mode = CampaignMode::save_error;
                return 0;
            }
            psx::Line().text("MIPSYNC_COMPANY_DEPLOYED fielded=")
                .decimal(company_fielded_count()).flush();
            s_deployment_company.clear();
            return 2;
        }
        if (s_campaign_mode == CampaignMode::statistics && (pressed & (pad_cross | pad_circle))) {
            s_campaign_mode = CampaignMode::title;
            return 0;
        }
        if (s_campaign_mode == CampaignMode::aftermath && (pressed & (pad_cross | pad_start))) {
            if (character::defeated_without_route(s_campaign_save.state)) {
                s_campaign_mode = CampaignMode::title;
                return 0;
            }
            const grandleon_generated_campaign_node* node = active_campaign_node();
            if (node && node->kind == 2U) {
                s_campaign_mode = grandleon_generated_show_end_statistics()
                    ? CampaignMode::statistics : CampaignMode::title;
                return 0;
            }
            if (node && node->kind == 1U) {
                // Completing a battle may lead straight to the next battle.
                // Its checkpoint is already saved; only stories need advancing.
                route_after_player_names();
            } else if (node && node->kind == 3U && advance_story()) {
                route_after_player_names();
            } else {
                s_campaign_mode = CampaignMode::save_error;
            }
            return 0;
        }
        return 0;
    }
    if (!s_created || !*s_created) return 0;
    if (s_stage_overview.active()) {
        const bool skipped = ((player_one | player_two) & (pad_cross | pad_circle | pad_start)) != 0;
        if (skipped) s_stage_overview.finish();
        else s_stage_overview.advance(1U);
        if (!s_stage_overview.active()) {
            s_overview_snap_home = true;
            psx::Line().text("MIPSYNC_STAGE_OVERVIEW_END skipped=").decimal(skipped ? 1U : 0U)
                .text(" hash=").hex64(public_battle_hash()).flush();
        }
        tick_camera();
        if (!s_stage_overview.active()) {
            const auto* camera = grandleon_scene_mutable_entity(g_grandleon_camera_entity_index);
            if (camera) {
                s_camera_min_x = s_camera_max_x = camera->position[0] / 65536;
                s_camera_min_z = s_camera_max_z = camera->position[2] / 65536;
            }
        }
        return 0;
    }
    if (s_mode == InputMode::browse || s_mode == InputMode::move) {
        const auto keys = s_local_players > 1 ? player_one | player_two : player_one;
        if (keys & (pad_up | pad_down)) s_horizontal_pan_input = false;
        else if (keys & (pad_left | pad_right)) s_horizontal_pan_input = true;
    } else s_horizontal_pan_input = false;
    if (s_baked_pan_ticks) {
        const auto keys = s_local_players > 1 ? player_one | player_two : player_one;
        const bool navigating = s_mode == InputMode::browse || s_mode == InputMode::move ||
            s_mode == InputMode::attack || s_mode == InputMode::ability ||
            s_mode == InputMode::talk || s_mode == InputMode::deployment;
        // Keep the cheap ground between short bursts on maps that provide it.
        if (navigating && (keys & pad_directions)) s_baked_pan_ticks = baked_pan_linger_ticks;
        else --s_baked_pan_ticks;
    }
    const bool motion_was_active = advance_board_motion();
    tick_camera();
    if (motion_was_active) return 0;
    if (s_conversation.active()) {
        const auto buttons = s_focus_player == 0U ? player_one : player_two;
        if (buttons & pad_circle) {
            s_conversation = {};
            s_mode = InputMode::action;
            return 0;
        }
        if (buttons & (pad_up | pad_down)) {
            s_conversation.move(buttons & pad_up ? -1 : 1);
            return 0;
        }
        if (!(buttons & pad_cross)) return 0;
        const auto previous = s_conversation.question_id();
        const auto reply = s_conversation.confirm();
        if (reply == 0U) {
            if (s_conversation.question_id() != previous)
                psx::Line().text("MIPSYNC_CONVERSATION_QUESTION id=").decimal(s_conversation.question_id())
                    .text(" player=").decimal(s_focus_player + 1U).flush();
            return 0;
        }
        sim::Command command{};
        command.type = sim::CommandType::talk;
        command.unit_id = s_selected;
        command.target_id = s_conversation_target;
        command.ability_id = reply;
        s_conversation = {};
        if (!apply_command(command, "talk", nullptr)) {
            s_mode = InputMode::action;
            return 0;
        }
        ++s_player_talk_count;
        s_selected = 0;
        s_mode = InputMode::browse;
        finish_side_if_needed(s_snapshot);
        (void)activate_pending_battle_moment();
        psx::Line().text("MIPSYNC_CONVERSATION_REPLY id=").decimal(reply).flush();
        return 1;
    }
    if (s_battle_moment.active) {
        const auto buttons = s_local_players == 2U ? player_one | player_two : player_one;
        if (buttons & pad_start) {
            s_battle_moment.active = false;
            ++s_battle_moment.dialogue_index;
            (void)activate_pending_battle_moment();
        } else if (buttons & pad_cross) advance_battle_moment();
        return 0;
    }
    if (s_snapshot.deploying) {
        std::uint8_t input_player = 0U;
        if (s_selected != 0U) {
            const sim::UnitSnapshot* selected = find_unit(s_snapshot, s_selected);
            if (selected && selected->local_player == 2U && s_local_players > 1U) {
                input_player = 1U;
                pressed = player_two;
            }
        } else if (s_local_players > 1U && player_two != 0U) {
            if (simultaneous_cursor_moves(player_one, player_two)) {
                move_cursor(s_player_cursors[0], player_one, s_snapshot);
            }
            input_player = 1U;
            pressed = player_two;
        }
        if (pressed == 0U) return 0;
        s_focus_player = input_player;
        s_cursor = s_player_cursors[input_player];
        move_cursor(s_cursor, pressed, s_snapshot);
        if ((pressed & pad_r1) || (s_scouting && (pressed & pad_circle))) {
            s_scouting = !s_scouting;
            s_selected = 0U;
            pressed = 0U;
        }
        if (s_scouting) pressed = 0U;
        bool mutated = false;
        if (pressed & pad_circle) s_selected = 0U;
        if (pressed & pad_start) {
            sim::Command command{};
            command.type = sim::CommandType::begin_battle;
            if (apply_command(command, "begin_battle", nullptr)) {
                s_selected = 0U;
                s_mode = InputMode::browse;
                finish_side_if_needed(s_snapshot);
                if (grandleon_generated_allow_battle_retry()) s_battle_opening = s_created->encounter;
#ifdef GRANDLEON_MIPSYNC_BATTLE_JOURNAL
                s_battle_deployment_events = s_battle_events.size();
#endif
                queue_battle_moments(1U, 0U, true);
                (void)activate_pending_battle_moment();
                psx::Line().text("MIPSYNC_DEPLOYMENT_END").flush();
                mutated = true;
            }
        } else if (pressed & pad_cross) {
            const sim::UnitSnapshot* occupant = unit_at(s_snapshot, s_cursor);
            if (occupant && sim::is_deployable(s_snapshot, *occupant) &&
                occupant->local_player == input_player + 1U) {
                s_selected = occupant->id;
                psx::Line().text("MIPSYNC_DEPLOYMENT_SELECT unit=")
                    .hex64(occupant->id).flush();
            } else if (s_selected != 0U && occupant == nullptr) {
                sim::Command command{};
                command.type = sim::CommandType::deploy;
                command.unit_id = s_selected;
                command.destination = s_cursor;
                if (apply_command(command, "deploy", nullptr)) {
                    psx::Line().text("MIPSYNC_DEPLOYMENT_PLACE unit=")
                        .hex64(s_selected).text(" x=")
                        .signed_decimal(s_cursor.x).text(" y=")
                        .signed_decimal(s_cursor.y).flush();
                    s_selected = 0U;
                    mutated = true;
                }
            }
        }
        s_player_cursors[input_player] = s_cursor;
        sync_scene(s_snapshot);
        return mutated ? 1 : 0;
    }
    const auto pause_buttons = s_pause_player == 0U ? player_one : player_two;
    if (s_mode == InputMode::pause) {
        bool committed = false;
        if (pause_buttons & pad_up) {
            s_pause_menu_index = s_pause_menu_index == 0U
                ? pause_rows - 1U : s_pause_menu_index - 1U;
        }
        if (pause_buttons & pad_down) {
            s_pause_menu_index = (s_pause_menu_index + 1U) % pause_rows;
        }
        if (pause_buttons & (pad_circle | pad_start)) s_mode = InputMode::browse;
        else if (pause_buttons & pad_cross) {
            if (s_pause_menu_index == 0U) {
                if (s_snapshot.collecting_loot) {
                    sim::Command command;
                    command.type = sim::CommandType::finish_collection;
                    committed = apply_command(command, "finish_collection", nullptr);
                }
                s_mode = InputMode::browse;
            }
            else if (s_pause_menu_index == 1U) {
                s_quick_help = false;
                s_mode = InputMode::help;
                psx::Line().text("MIPSYNC_BATTLE_MENU screen=help").flush();
            }
#ifdef GRANDLEON_MIPSYNC_HISTORY_TRIAL
            else if (s_pause_menu_index == 3U) {
                s_history_offset = 0;
                s_mode = InputMode::history;
            }
#endif
            else {
                s_settings_menu_index = 0U;
                s_mode = InputMode::settings;
                psx::Line().text("MIPSYNC_BATTLE_MENU screen=settings").flush();
            }
        }
        return committed ? 1 : 0;
    }
#ifdef GRANDLEON_MIPSYNC_HISTORY_TRIAL
    if (s_mode == InputMode::history) {
        if ((pause_buttons & pad_up) && s_history_offset > 0) --s_history_offset;
        if ((pause_buttons & pad_down) && s_history_offset + GRANDLEON_HISTORY_PAGE_ROWS < s_history_count) {
            ++s_history_offset;
        }
        if (pause_buttons & (pad_circle | pad_start)) s_mode = InputMode::pause;
        return 0;
    }
#endif
    if (s_mode == InputMode::help) {
        if (pause_buttons & (pad_cross | pad_circle | pad_start | pad_select)) {
            s_mode = s_quick_help ? InputMode::browse : InputMode::pause;
        }
        return 0;
    }
    if (s_mode == InputMode::settings) {
        adjust_settings_menu(pause_buttons);
        if (pause_buttons & (pad_circle | pad_start)) s_mode = InputMode::pause;
        return 0;
    }
    const bool first_paused = (player_one & pad_start) != 0;
    const bool second_paused = s_local_players == 2U && (player_two & pad_start) != 0;
    const bool first_help = (player_one & pad_select) != 0;
    const bool second_help = s_local_players == 2U && (player_two & pad_select) != 0;
    if ((first_paused || second_paused || first_help || second_help) &&
        (s_snapshot.outcome == sim::Outcome::ongoing || s_snapshot.collecting_loot) &&
        s_mode == InputMode::browse &&
        !s_result_frames && !s_camera_return_frames && !s_ai_active) {
        s_pause_menu_index = 0U;
        s_pause_player = first_paused || first_help ? 0U : 1U;
        s_quick_help = first_help || second_help;
        s_mode = s_quick_help ? InputMode::help : InputMode::pause;
        psx::Line().text(s_quick_help ? "MIPSYNC_BATTLE_MENU screen=help" : "MIPSYNC_BATTLE_MENU screen=pause").flush();
        return 0;
    }
    if (s_snapshot.outcome != sim::Outcome::ongoing && !s_snapshot.collecting_loot &&
        !s_campaign_completion_handled && !s_result_frames &&
        !s_camera_return_frames && s_battle_moment.dialogue_ids.empty()) {
        const std::uint16_t second = s_local_players == 2U ? player_two : 0U;
        if (s_snapshot.outcome != sim::Outcome::first_side_won && s_battle_opening
#ifdef GRANDLEON_MIPSYNC_BATTLE_JOURNAL
            && !s_battle_defeat_accepted
#endif
        ) {
            if (!s_retry_prompt) {
                s_retry_prompt = true;
                return 0;
            }
            if ((player_one | second) & pad_circle) {
                s_retry_prompt = false;
#ifdef GRANDLEON_MIPSYNC_BATTLE_JOURNAL
                s_battle_defeat_accepted = true;
#endif
            } else {
                if (player_one & pad_cross) s_retry_votes |= 1U;
                if (second & pad_cross) s_retry_votes |= 2U;
                if (s_retry_votes == (1U << s_local_players) - 1U) {
                    restart_battle();
                    return 1;
                }
                return 0;
            }
        }
        s_campaign_victory = s_snapshot.outcome == sim::Outcome::first_side_won;
        if (complete_battle(s_campaign_victory)) {
            s_battle_opening.reset();
            s_campaign_completion_handled = true;
            hide_board();
            if (s_battle_rewards.empty()) show_battle_aftermath();
            else s_campaign_mode = CampaignMode::battle_rewards;
        } else {
#ifdef GRANDLEON_MIPSYNC_BATTLE_JOURNAL
            if (s_battle_journal_error == sim::CommandError::checkpoint_failed) return 0;
#endif
            s_campaign_mode = CampaignMode::save_error;
        }
        return 1;
    }
#if defined(GRANDLEON_MIPSYNC_CAMPAIGN_PROBE)
    if ((pressed & pad_square) && s_mode == InputMode::browse &&
        !s_result_frames && !s_camera_return_frames) {
        s_campaign_victory = true;
        s_campaign_completion_handled = true;
        if (complete_battle(true, true)) {
            hide_board();
            enter_after_player_names(CampaignMode::aftermath);
        } else {
            s_campaign_mode = CampaignMode::save_error;
        }
        return 1;
    }
#endif
    if (s_result_frames) {
        const bool skip = ((player_one | (s_local_players == 2 ? player_two : 0)) & pad_circle) != 0;
        const bool fast = grandleon_platform_fast_held(s_local_players);
        if (!skip && !fast && s_hit_stop) {
            --s_hit_stop;
            return 0;
        }
        s_hit_stop = 0U;
        unsigned ticks = fast ? 3U : 1U;
        while (!skip && ticks-- && s_result_frames) {
            const unsigned elapsed = s_result_duration - s_result_frames;
            const unsigned launch = s_result_close_combat ? 28U : 0U;
            const unsigned impact = result_impact(false);
            if (s_result_combat_audio && elapsed == launch) grandleon_audio_cue(s_attack_sound_cue);
            const bool anonymous_impact =
#ifdef GRANDLEON_MIPSYNC_SIGHT
                !s_combat_attacker && s_primary_impact;
#else
                false;
#endif
            if ((s_result_combat_audio || s_last_result_restored || anonymous_impact) &&
                elapsed == impact) grandleon_audio_cue(s_last_result_restored
                ? GRANDLEON_SOUND_RESTORE : s_last_result_missed ? GRANDLEON_SOUND_MISS : GRANDLEON_SOUND_IMPACT);
            if (s_combat_counter && elapsed == (s_result_close_combat ? 68U : 24U)) grandleon_audio_cue(s_counter_sound_cue);
            if (s_combat_counter && elapsed == static_cast<unsigned>(result_impact(true))) grandleon_audio_cue(s_counter_missed
                ? GRANDLEON_SOUND_MISS : GRANDLEON_SOUND_IMPACT);
            --s_result_frames;
            if (!fast && !s_reduced_motion && !s_last_result_restored &&
                ((elapsed == impact && !s_last_result_missed) ||
                 (s_combat_counter && elapsed == static_cast<unsigned>(result_impact(true)) && !s_counter_missed))) {
                const bool heavy = s_last_result_damage >= 8 || s_combat_health_before[1] <= s_last_result_damage;
                s_hit_stop = heavy ? 4U : 3U;
            }
        }
        if (skip) s_result_frames = 0;
        if (s_result_frames == 0) {
            if (!skip && s_ability_area.next_impact < s_ability_area.targets.size()) {
                const auto& next = s_ability_area.targets[s_ability_area.next_impact++];
                s_combat_target = next.unit;
                s_combat_target_position = next.tile;
                s_combat_health_before[1] = next.hp.health;
                s_last_result_missed = next.effect == sim::EventType::attack_missed;
                s_last_result_restored = next.effect == sim::EventType::unit_restored;
                s_last_result_damage = next.amount;
                s_primary_impact = true;
                sync_scene(s_snapshot);
                const bool leaving_close_view = s_result_close_combat;
                s_result_close_combat = false;
                s_result_duration = secondary_impact_frames;
                s_result_frames = s_result_duration;
                if (leaving_close_view) {
                    const bool reduced = s_reduced_motion;
                    s_reduced_motion = true;
                    tick_camera();
                    s_reduced_motion = reduced;
                }
                return 0;
            }
            // Restore tactical actors and camera together. Moving the camera
            // while actors remain on the close-view stage made them drift away.
            sync_scene(s_snapshot);
            finish_side_if_needed(s_snapshot);
            s_selected = 0;
            s_mode = InputMode::browse;
            if (s_result_close_combat) {
                const bool reduced = s_reduced_motion;
                s_reduced_motion = true;
                tick_camera();
                s_reduced_motion = reduced;
            }
            (void)activate_pending_battle_moment();
        }
        return 0;
    }
    if (s_camera_return_frames) {
        --s_camera_return_frames;
        if (s_camera_return_frames == 0) {
            sync_scene(s_snapshot);
            finish_side_if_needed(s_snapshot);
            s_selected = 0;
            s_mode = InputMode::browse;
            if (s_result_close_combat) {
                const bool reduced = s_reduced_motion;
                s_reduced_motion = true;
                tick_camera();
                s_reduced_motion = reduced;
            }
            (void)activate_pending_battle_moment();
        }
        return 0;
    }
    if (s_ai_active) {
#ifdef GRANDLEON_MIPSYNC_SIGHT
        // A concealed command adds no presentation beat. Journal each action
        // before advancing, and stop at the next visible cue or card failure.
        bool changed = false;
        while (s_ai_active && update_ai()) {
            changed = true;
            if (s_motion.active || s_result_frames || s_ai_delay) break;
        }
        return changed ? 1 : 0;
#else
        return update_ai() ? 1 : 0;
#endif
    }
    std::uint8_t input_player = 0;
    if (s_selected != 0) {
        const sim::UnitSnapshot* selected = find_unit(s_snapshot, s_selected);
        if (selected && selected->local_player == 2U && s_local_players > 1U) {
            input_player = 1;
            pressed = player_two;
        }
    } else if (s_local_players > 1U && player_two != 0) {
        input_player = 1;
        pressed = player_two;
    }
    if (pressed == 0) return 0;
    if (GRANDLEON_SCROLL_FLOOR_INDEX != UINT32_MAX &&
        s_local_players > 1U && !s_reduced_motion &&
        input_player != s_focus_player && s_mode == InputMode::browse &&
        (player_one == 0 || player_two == 0) &&
        !s_selected && (pressed & ~pad_directions) == 0U) {
        // Keep baked ground active as the camera moves between seats.
        s_baked_pan_ticks = baked_pan_linger_ticks;
        s_baked_camera_handoff = true;
    }
    s_focus_player = input_player;
    s_cursor = s_player_cursors[input_player];
    sim::EncounterSnapshot snapshot = s_snapshot;
    if (snapshot.active_side != sim::Side::first ||
        (snapshot.outcome != sim::Outcome::ongoing && !snapshot.collecting_loot)) return 0;

    if (s_mode == InputMode::browse && input_player == 1U && s_selected == 0U &&
        simultaneous_cursor_moves(player_one, player_two)) {
        move_cursor(s_player_cursors[0], player_one, snapshot);
    }

#ifdef GRANDLEON_MIPSYNC_MERCHANT
    if (s_mode == InputMode::merchant) {
        if (pressed & pad_circle) s_mode = InputMode::action;
        else if ((pressed & pad_cross) && snapshot.battle_merchant && s_selected) {
            sim::Command buy{sim::CommandType::receive_purchase, s_selected};
            buy.offer_id = snapshot.battle_merchant->offer_id;
            if (apply_command(buy, "buy", &snapshot, static_cast<std::uint8_t>(input_player + 1U))) {
                s_merchant_purchased = true;
                s_selected = 0U;
                s_mode = InputMode::browse;
                finish_side_if_needed(snapshot);
                return 1;
            }
        }
        return 0;
    }
#endif
    if (s_mode != InputMode::action && s_mode != InputMode::pack) move_cursor(s_cursor, pressed, snapshot);
    if ((s_mode == InputMode::attack || s_mode == InputMode::talk) && (pressed & (pad_l2 | pad_r2)))
        cycle_legal_target((pressed & pad_l2) != 0);
    if ((s_mode == InputMode::browse || s_mode == InputMode::move) && (pressed & pad_l1)) {
        const unsigned limit = g_grandleon_camera_wide_available ? 3U : 2U;
        s_board_zoom = (s_board_zoom + 1U) % limit;
        toast(board_zoom() == GRANDLEON_ZOOM_WIDE ? "ZOOM: WIDE"
            : board_zoom() == GRANDLEON_ZOOM_CLOSE ? "ZOOM: CLOSE" : "ZOOM: TACTICAL");
        grandleon_audio_cue(GRANDLEON_SOUND_MOVE);
        return 0;
    }
    if ((s_mode == InputMode::browse || s_mode == InputMode::move) && (pressed & (pad_l2 | pad_r2))) {
        s_camera_yaw_step = (s_camera_yaw_step + ((pressed & pad_l2) ? 3 : 1)) & 3;
        const char* compass[] = {"VIEW: NORTH", "VIEW: EAST", "VIEW: SOUTH", "VIEW: WEST"};
        toast(compass[s_camera_yaw_step]);
        grandleon_audio_cue(GRANDLEON_SOUND_MOVE);
        return 0;
    }
    if ((pressed & pad_triangle) && s_mode == InputMode::browse) {
        toggle_setting(0U);
        toast(s_close_combat_enabled ? "CLOSE VIEW: ON" : "CLOSE VIEW: OFF");
    }
    if (s_mode == InputMode::browse && snapshot.outcome == sim::Outcome::ongoing &&
        (pressed & pad_square)) {
        const auto hovered = unit_at(snapshot, s_cursor);
        const sim::UnitSnapshot* first = nullptr;
        const sim::UnitSnapshot* next = nullptr;
        for (const auto& candidate : snapshot.units) {
            if (!can_control(snapshot, candidate, input_player)) continue;
            if (!first) first = &candidate;
            if (!hovered || candidate.id > hovered->id) {
                if (!next || candidate.id < next->id) next = &candidate;
            }
        }
        if (!next) next = first;
        if (next) {
            s_cursor = s_player_cursors[input_player] = next->position;
            grandleon_audio_cue(GRANDLEON_SOUND_FOCUS);
            sync_scene(snapshot);
        }
        return 0;
    }
    if (snapshot.outcome == sim::Outcome::ongoing &&
        (s_mode == InputMode::browse || s_mode == InputMode::move)) {
        const auto enemy = hovered_enemy();
        const bool shoulder_all = (pressed & pad_r1) && !enemy && !s_threat.pinned();
        const bool shoulder = (pressed & pad_r1) && (enemy || s_threat.pinned());
        const bool confirm = (pressed & pad_cross) && s_mode == InputMode::browse && enemy;
        const bool cancel = (pressed & pad_circle) && s_mode == InputMode::browse && (s_threat.pinned() || s_threat.showing_all());
        if (shoulder_all) {
            s_threat.toggle_all();
            grandleon_audio_cue(GRANDLEON_SOUND_FOCUS);
            pressed &= ~pad_r1;
        } else if (shoulder || confirm || cancel) {
            if (cancel && !shoulder) s_threat.clear();
            else s_threat.toggle(enemy);
            psx::Line().text("MIPSYNC_THREAT_PIN active=").decimal(s_threat.pinned() != 0U)
                .text(" player=").decimal(input_player + 1U).flush();
            pressed &= ~(pad_cross | pad_circle);
        }
    }
    if (pressed & pad_circle) {
        if (s_mode == InputMode::pack) {
#ifdef GRANDLEON_WEAPON_CONDITION
            s_pack_weapons = false;
            s_pack_ground_list = false;
            s_pack_page = 0;
#endif
            s_pack_ground = 0;
            s_menu_index = 0;
            s_mode = InputMode::action;
        } else if (s_mode == InputMode::attack || s_mode == InputMode::ability ||
            s_mode == InputMode::talk) {
            s_mode =
#ifdef GRANDLEON_WEAPON_CONDITION
                s_mode == InputMode::attack && s_pack_weapons ? InputMode::pack :
#endif
                InputMode::action;
        } else if (s_mode == InputMode::action) {
            const sim::UnitSnapshot* actor = find_unit(snapshot, s_selected);
            if (actor && snapshot.undo_move_unit == actor->id) {
                sim::Command undo{};
                undo.type = sim::CommandType::undo_move;
                undo.unit_id = s_selected;
                if (apply_command(undo, "undo_move", nullptr)) {
                    if (const auto* restored = find_unit(s_snapshot, s_selected)) {
                        s_cursor = s_player_cursors[input_player] = restored->position;
                    }
                    s_mode = InputMode::move;
                    sync_scene(s_snapshot);
                    return 1;
                }
            }
            if (actor && !actor->has_moved) s_mode = InputMode::move;
            else if (snapshot.turn_order == sim::TurnOrder::side_blocks ||
                     snapshot.collecting_loot) {
                s_selected = 0U;
                s_mode = InputMode::browse;
            }
        } else if (s_mode == InputMode::move) {
            const sim::UnitSnapshot* actor = find_unit(snapshot, s_selected);
            if (actor && actor->has_moved) s_mode = InputMode::action;
            else { s_selected = 0; s_mode = InputMode::browse; }
        }
    }
    bool mutated = false;
    if ((pressed & pad_cross) && s_mode == InputMode::browse) {
        const sim::UnitSnapshot* unit = unit_at(snapshot, s_cursor);
        if (unit && can_control(snapshot, *unit, input_player)) {
            s_selected = unit->id;
            s_mode = unit->has_moved ? InputMode::action : InputMode::move;
            s_menu_index = 0;
            s_action_content = 0U;
            s_attack_weapon = 0;
#ifdef GRANDLEON_WEAPON_CONDITION
            s_attack_copy = 0;
            s_pack_weapons = false;
            s_pack_ground_list = false;
            s_pack_page = 0;
#endif
            ++s_select_count;
            psx::Line().text("MIPSYNC_LOCAL_INPUT player=")
                .decimal(input_player + 1U).text(" unit=")
                .hex64(unit->id).flush();
        }
    } else if ((pressed & pad_cross) && s_mode == InputMode::move) {
        const sim::UnitSnapshot* actor = find_unit(snapshot, s_selected);
        if (actor && actor->position == s_cursor) {
            s_mode = InputMode::action;
        } else if (actor) {
            const auto reachable = sim::reachable_tiles(snapshot, s_selected);
            bool allowed = false;
            for (const auto tile : reachable) if (tile == s_cursor) allowed = true;
            if (allowed) {
                sim::Command command{};
                command.type = sim::CommandType::move;
                command.unit_id = s_selected;
                command.destination = s_cursor;
                if (apply_command(command, "move", &snapshot)) {
                    ++s_move_count;
                    const auto* moved = find_unit(snapshot, s_selected);
                    if (moved && can_control(snapshot, *moved, input_player)) {
                        s_mode = InputMode::action;
                    } else {
                        s_selected = 0U;
                        s_mode = InputMode::browse;
                    }
                    finish_side_if_needed(snapshot);
                    mutated = true;
                }
            }
        }
    } else if (s_mode == InputMode::action || s_mode == InputMode::pack) {
        const sim::UnitSnapshot* actor = find_unit(snapshot, s_selected);
        const ActionMenu menu = action_menu(actor, snapshot);
        const unsigned count = menu.count;
        if (count && s_menu_index >= count) s_menu_index = count - 1;
        if ((pressed & pad_up) && count) {
            s_menu_index = s_menu_index == 0 ? count - 1 : s_menu_index - 1;
        }
        if ((pressed & pad_down) && count) {
            s_menu_index = (s_menu_index + 1) % count;
        }
        if (pressed & (pad_up | pad_down)) {
            psx::Line().text("MIPSYNC_ACTION_NAV row=")
                .decimal(s_menu_index).text(" count=").decimal(count).flush();
        }
        if ((pressed & pad_cross) && actor && count) {
            const ActionChoice choice = menu.choices[s_menu_index];
            const char* kind = choice.kind == ActionKind::attack ? "attack"
                : choice.kind == ActionKind::ability ? "ability"
                : choice.kind == ActionKind::item ? "item"
                : choice.kind == ActionKind::talk ? "talk"
                : choice.kind == ActionKind::pack ? "pack"
                : choice.kind == ActionKind::pick_up ? "pick_up"
                : choice.kind == ActionKind::drop ? "drop"
                : choice.kind == ActionKind::exchange ? "exchange"
                : choice.kind == ActionKind::leave ? "leave"
                : choice.kind == ActionKind::finish_collection ? "finish_collection"
#ifdef GRANDLEON_WEAPON_CONDITION
                : choice.kind == ActionKind::weapon_menu ? "weapon_menu"
                : choice.kind == ActionKind::ground_menu ? "ground_menu"
                : choice.kind == ActionKind::next_page ? "next_page"
#endif
#ifdef GRANDLEON_MIPSYNC_MERCHANT
                : choice.kind == ActionKind::merchant ? "shop"
#endif
                : "wait";
            psx::Line().text("MIPSYNC_ACTION_CHOICE kind=").text(kind)
                .text(" row=").decimal(s_menu_index).flush();
#ifdef GRANDLEON_MIPSYNC_MERCHANT
            if (choice.kind == ActionKind::merchant) {
                s_mode = InputMode::merchant;
                return 0;
            }
#endif
#ifdef GRANDLEON_WEAPON_CONDITION
            if (choice.kind == ActionKind::next_page) {
                s_pack_page = static_cast<unsigned>(choice.content);
                s_menu_index = 0;
                return 0;
            }
            if (choice.kind == ActionKind::weapon_menu || choice.kind == ActionKind::ground_menu) {
                s_mode = InputMode::pack;
                s_pack_weapons = choice.kind == ActionKind::weapon_menu;
                s_pack_ground_list = choice.kind == ActionKind::ground_menu;
                s_pack_page = 0;
                s_pack_ground = 0;
                s_menu_index = 0;
                return 0;
            }
            const bool choosing_ground = s_pack_ground_list;
            s_pack_ground_list = false;
            s_pack_weapons = s_pack_weapons && choice.kind == ActionKind::attack;
            if (!s_pack_weapons) s_pack_page = 0;
#endif
            if (choice.kind == ActionKind::pack) {
                s_mode = InputMode::pack;
                s_pack_ground = 0;
                s_menu_index = action_menu(actor, snapshot).count - 1;
            } else if (choice.kind == ActionKind::leave) {
                s_mode = InputMode::action;
                s_menu_index = 0;
                s_pack_ground = 0;
            } else if (choice.kind == ActionKind::pick_up || choice.kind == ActionKind::drop ||
                       choice.kind == ActionKind::exchange || choice.kind == ActionKind::finish_collection) {
                if (choice.kind == ActionKind::pick_up && (s_mode != InputMode::pack
#ifdef GRANDLEON_WEAPON_CONDITION
                        || choosing_ground
#endif
                    )) {
                    s_mode = InputMode::pack;
                    s_pack_ground = choice.ground_item;
                    s_menu_index = actor->states_carry_capacity && sim::carried_count(actor->carried_inventory) >= actor->carry_capacity
                        ? action_menu(actor, snapshot).count - 1 : 0;
                } else {
                    sim::Command command;
                    command.type = choice.kind == ActionKind::pick_up ? sim::CommandType::pick_up :
                        choice.kind == ActionKind::drop ? sim::CommandType::drop_carried :
                        choice.kind == ActionKind::exchange ? sim::CommandType::exchange_carried : sim::CommandType::finish_collection;
                    command.unit_id = choice.kind == ActionKind::finish_collection ? 0 : actor->id;
                    command.ground_item_id = choice.ground_item;
                    command.carried_category = choice.category;
                    command.carried_content_id = choice.content;
#ifdef GRANDLEON_WEAPON_CONDITION
                    if (choice.kind == ActionKind::drop || choice.kind == ActionKind::exchange)
                        command.weapon_copy_id = choice.copy;
#endif
                    if (apply_command(command, "equipment", &snapshot)) {
                        mutated = true;
                        s_mode = InputMode::action;
                        s_pack_ground = 0;
                        s_menu_index = 0;
                        const auto* after = find_unit(snapshot, s_selected);
                        if (!after || after->has_acted || !sim::on_board(*after) ||
                            (!snapshot.collecting_loot && snapshot.outcome != sim::Outcome::ongoing)) {
                            s_selected = 0;
                            s_mode = InputMode::browse;
                        }
                        finish_side_if_needed(snapshot);
                    }
                }
            } else if (choice.kind == ActionKind::attack) {
                s_mode = InputMode::attack;
                s_attack_weapon = choice.content;
#ifdef GRANDLEON_WEAPON_CONDITION
                s_attack_copy = choice.copy;
#endif
                for (const auto& target : snapshot.units) {
                    if (unit_visible(target, snapshot.width) &&
                        battle_attack_forecast(snapshot, actor->id, target.id, s_attack_weapon
#ifdef GRANDLEON_WEAPON_CONDITION
                            , s_attack_copy
#endif
                        )) {
                        s_cursor = target.position;
#ifdef GRANDLEON_WEAPON_CONDITION
                        if (choice.copy != 0)
                            psx::Line().text("MIPSYNC_WORN_AIM seat=").decimal(input_player + 1U)
                                .text(" slot=").decimal(choice.number).text(" copy=").hex64(choice.copy)
                                .text(" uses=").decimal(choice.uses).flush();
#endif
                        break;
                    }
                }
            } else if (choice.kind == ActionKind::ability) {
                s_action_content = choice.content;
                s_mode = InputMode::ability;
                s_cursor = actor->position;
            } else if (choice.kind == ActionKind::item) {
                const sim::ItemForecast forecast = sim::forecast_item(
                    snapshot, actor->id, actor->id,
                    s_created->encounter.items(), choice.content
                );
                if (forecast) {
                    sim::Command command{};
                    command.type = sim::CommandType::use_item;
                    command.unit_id = actor->id;
                    command.target_id = actor->id;
                    command.item_id = choice.content;
                    if (apply_command(command, "item", &snapshot)) {
                        ++s_player_item_count;
                        mutated = true;
                    }
                }
            } else if (choice.kind == ActionKind::talk) {
                s_mode = InputMode::talk;
                s_cursor = actor->position;
            } else if (apply_wait(actor->id, "wait", &snapshot)) {
                ++s_wait_count;
                s_selected = 0;
                s_mode = InputMode::browse;
                mutated = true;
                finish_side_if_needed(snapshot);
            }
        }
    } else if ((pressed & pad_cross) && s_mode == InputMode::attack) {
        const sim::UnitSnapshot* actor = find_unit(snapshot, s_selected);
        const sim::UnitSnapshot* target = unit_at(snapshot, s_cursor);
        if (actor && target && unit_visible(*target, snapshot.width)) {
            const auto forecast = battle_attack_forecast(snapshot, actor->id, target->id, s_attack_weapon
#ifdef GRANDLEON_WEAPON_CONDITION
                , s_attack_copy
#endif
            );
            if (forecast) {
                sim::Command command{};
                command.type = sim::CommandType::attack;
                command.unit_id = actor->id;
                command.target_id = target->id;
                command.weapon_id = s_attack_weapon;
#ifdef GRANDLEON_WEAPON_CONDITION
                command.weapon_copy_id = s_attack_copy;
#endif
                if (apply_command(command, "attack", &snapshot)) {
                    ++s_attack_count;
                    ++s_player_attack_count;
                    mutated = true;
                }
            }
        }
    } else if ((pressed & pad_cross) && s_mode == InputMode::ability) {
        const sim::UnitSnapshot* actor = find_unit(snapshot, s_selected);
        if (actor && s_action_content != 0U && cell_visible(s_cursor, snapshot.width)) {
            const sim::ContentId ability = s_action_content;
            const sim::AbilityForecast gate = sim::forecast_ability(
                snapshot, actor->id, ability, s_cursor, actor->id,
                s_created->encounter.abilities()
            );
            if (gate) {
                sim::Command command{};
                command.type = sim::CommandType::ability;
                command.unit_id = actor->id;
                command.destination = s_cursor;
                command.ability_id = ability;
                if (apply_command(command, "ability", &snapshot)) {
                    ++s_ability_count;
                    ++s_player_ability_count;
                    mutated = true;
                }
            }
        }
    } else if ((pressed & pad_cross) && s_mode == InputMode::talk) {
        const sim::UnitSnapshot* actor = find_unit(snapshot, s_selected);
        const sim::UnitSnapshot* target = unit_at(snapshot, s_cursor);
        if (actor && target && unit_visible(*target, snapshot.width) &&
            sim::forecast_talk(snapshot, actor->id, target->id)) {
            auto offer = grandleon_generated_conversation(s_language_index, target->id);
            if (!offer.conversation.questions.empty()) {
                s_conversation_target = target->id;
                s_conversation_speaker = equipment_label(offer.speaker, 37U);
                s_conversation.start(std::move(offer.conversation));
                psx::Line().text("MIPSYNC_CONVERSATION_QUESTION id=").decimal(s_conversation.question_id())
                    .text(" player=").decimal(input_player + 1U).flush();
                return 0;
            }
            sim::Command command{};
            command.type = sim::CommandType::talk;
            command.unit_id = actor->id;
            command.target_id = target->id;
            if (apply_command(command, "talk", &snapshot)) {
                ++s_player_talk_count;
                s_selected = 0;
                s_mode = InputMode::browse;
                mutated = true;
                finish_side_if_needed(snapshot);
                (void)activate_pending_battle_moment();
            }
        }
    }
    s_player_cursors[input_player] = s_cursor;
    for (unsigned player = 0; player < 2; ++player) {
        ps1_entity* cursor = grandleon_scene_mutable_entity(
            g_grandleon_cursor_entity_indices[player]
        );
        if (cursor) {
            cursor->mesh_enabled = !s_stage_overview.active() && player < s_local_players ? 1 : 0;
            place_entity(
                *cursor, s_player_cursors[player],
                snapshot.width, snapshot.height, 0
            );
        }
    }
    return mutated ? 1 : 0;
}
