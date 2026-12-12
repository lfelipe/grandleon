// SPDX-License-Identifier: MIT
#include "script/globalScript.h"

#include <grandleon/campaign_runtime/battle_experience.hpp>
#include <grandleon/campaign_runtime/event_consequences.hpp>
#include <grandleon/campaign_runtime/inventory_consequences.hpp>
#include <grandleon/client/campaign_session.hpp>
#include <grandleon/client/console_localization.hpp>
#include <grandleon/client/console_name_editor.hpp>
#include <grandleon/client/session.hpp>
#include <grandleon/client/shop_controller.hpp>
#include <grandleon/client/shared_supplies.hpp>
#include <grandleon/simulation/carried_inventory.hpp>
#include <grandleon/core/content_identity.hpp>
#include <grandleon/core/currency.hpp>
#include <grandleon/package_runtime/dialogue.hpp>
#include <grandleon/package_runtime/localization.hpp>
#include <grandleon/package_runtime/manifest.hpp>
#include <grandleon/package_runtime/names.hpp>
#include <grandleon/package_runtime/target_budget.hpp>
#include <grandleon/package_runtime/presentation.hpp>
#include <grandleon/package_runtime/progression.hpp>
#include <grandleon/storage/byte_window_storage.hpp>
#include <grandleon/view/combat_vfx.hpp>
#include <libdragon.h>
#include <t3d/t3d.h>

#include <algorithm>
#include <array>
#include <bitset>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdarg>
#include <cstdio>
#include <malloc.h>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "debug/debugDraw.h"
#include "audio/audioManager.h"
#include "BoardShadows.hpp"
#include "BoardParticles.hpp"
#include "StoneKeep.hpp"
#include "ModularCastle.hpp"
#include "GeneratedSettlement.hpp"
#include <grandleon/view/stage_overview.hpp>
#include "SettlementScenery.hpp"
#include "ScenerySprites.hpp"
#include "GeneratedSceneryStyle.hpp"
#include "GeneratedSurfaceBake.hpp"
#include "ConsoleFont.hpp"
#include "BoardCamera.hpp"
#include "BoardSurroundings.hpp"
#include "CartridgeStorage.hpp"
#include "GameplaySlice.hpp"
#include "GeneratedProject.hpp"
#include "GpkRuntimeAdapter.hpp"
#include "scene/camera.h"
#include "renderer/renderScale.h"
#include "scene/scene.h"
#include "scene/sceneManager.h"
#include "vi/swapChain.h"
#include <grandleon/view/motion.hpp>
#include <grandleon/view/ambient_motion.hpp>
#include <grandleon/view/brand_logo.h>
#include <grandleon/view/console_text.h>
#include <grandleon/view/console_starfield.h>
#include <grandleon/view/conversation_menu.hpp>
#include <grandleon/client/enemy_threat_preview.hpp>
#include <grandleon/client/console_initiative.hpp>

namespace campaign = grandleon::campaign;
namespace campaign_runtime = grandleon::campaign_runtime;
namespace client = grandleon::client;
namespace console = grandleon::client::console_localization;
namespace package_format = grandleon::package_format;
namespace pr = grandleon::package_runtime;
namespace sim = grandleon::simulation;
namespace storage = grandleon::storage;
namespace tac = grandleon::tactics;
namespace view = grandleon::view;
namespace gp = grandleon::nintendo64::pyrite;

extern "C" void __real_joypad_poll();

namespace {

constexpr std::int16_t kCell = 52;
// Coplanar neighbours share their edge. The former one-unit inset on both
// sides exposed the clear colour as a heavy black grid, making a connected
// landscape read as separate board-game cards. Actual height changes still
// receive the shaded elevation faces built below.
constexpr std::int16_t kHalfCell = kCell / 2;
constexpr std::size_t kCellVertexCount = 4;
constexpr std::size_t kMaxCells =
    grandleon::package_runtime::target_budget::nintendo64_cells_per_map;
constexpr int kFormationColumns = 48;
constexpr int kFormationRows = 32;
constexpr std::size_t kBatchCells = 15U;
constexpr std::size_t kGroundVertexCount = 4U;
constexpr std::size_t kMaxApronCells = 800U;
constexpr std::size_t kTreeVertexCount = 20U;
constexpr std::size_t kBaseTrees = 176U;
constexpr std::size_t kMaxTrees = 480U;
constexpr std::size_t kTerrainFormVertexCount = 8U;
constexpr std::size_t kBaseTerrainForms = 384U;
constexpr std::size_t kMaxTerrainForms = 960U;
constexpr std::size_t kUnitVertexCount = 4U;
constexpr std::size_t kMaxUnits = 48U;
constexpr std::int16_t kBoardFigureHalfWidth = 26;
constexpr std::int16_t kBoardFigureHeight = 80;
constexpr std::size_t kCursorVerticesPerPlayer = 32U;
constexpr std::size_t kThreatVerticesPerCell = 4U;
constexpr std::size_t kReachVerticesPerCell = 20U;
constexpr std::size_t kCursorVertexCount =
    kMaxCells * (kReachVerticesPerCell + kThreatVerticesPerCell) +
    kCursorVerticesPerPlayer * 2U + std::min<std::size_t>(kMaxCells, 255U) * 8U + 4U;
constexpr std::size_t kMaxLandmarkVertices = 1024U;

enum class VisualPose : std::uint8_t {
    idle,
    moving,
    close_idle,
    attack,
    hurt,
    portrait,
};

struct UnitArt final {
    sprite_t* idle{};
    std::array<sprite_t*, 2> directional_idle{};
    std::array<sprite_t*, 3> close{};
    std::array<sprite_t*, 5> walk{};
    sprite_t* portrait{};
};

enum class WalkDirection : std::uint8_t {
    north,
    south,
    side,
};

struct BoardWalkArt final {
    const UnitArt* owner{};
    WalkDirection direction{};
    std::array<sprite_t*, 2> poses{};
    bool borrowed{};
};

struct BoardResources final {
    gp::GpkRuntimeAdapter runtime{};
    const pr::EncounterLoadResult* content{};
    gp::GameplaySlice game{};
    gp::BoardShadows shadows{};
    pr::Presentation presentation{};
    pr::EncounterLoadResult campaign_content{};
    std::optional<gp::CartridgeStorage> cartridge;
    std::optional<storage::ByteWindowSlotStorage> saves;
    std::optional<client::PackageBoards> campaign_boards;
    std::optional<client::CampaignSession> campaign;
    std::unique_ptr<client::BattleJournal> battle_journal;
    std::optional<client::JournaledBattle> durable_battle;
    bool recovered_battle{};
    grandleon::campaign::BattleBinding battle_binding;
    std::vector<sim::Event> battle_events;
    bool healing_rewards{};
    sim::Event discovery{};
    std::uint32_t discovery_frame{};
    T3DVertPacked* cells{};
    T3DVertPacked* ground{};
    std::vector<std::uint16_t> water_quads;
    std::int16_t water_s{}, water_t{};
    std::size_t water_batch{};
    int water_axis{};
    T3DVertPacked* apron{};
    T3DVertPacked* elevation{};
    T3DVertPacked* terrain_forms{};
    T3DVertPacked* trees{};
    struct TreeGroup {
        std::int16_t min[3]{}, max[3]{};
        std::uint16_t begin{}, end{};
        rspq_block_t* commands{};
    };
    std::vector<TreeGroup> tree_groups;
    std::uint32_t tree_command_bytes{};
    T3DVertPacked* landmark{};
    T3DVertPacked* visibility{};
    T3DVertPacked* units{};
    T3DVertPacked* cursor{};
    sprite_t* terrain{};
    struct GroundBatch {
        sprite_t* image;
        std::size_t end;
        rspq_block_t* commands{};
        std::int16_t min[3]{32767, 32767, 32767};
        std::int16_t max[3]{-32768, -32768, -32768};
    };
    std::vector<GroundBatch> ground_batches{};
    sprite_t* surface_detail{};
    sprite_t* tree_detail{};
    sprite_t* cliff_rock{};
    sprite_t* bridge_wood{};
    sprite_t* particle_atlas{};
    sprite_t* combat_vfx{};
    sprite_t* title_logo{};
    sprite_t* combat_backdrop{};
    void* combat_backdrop_buffer{};
    int combat_backdrop_capacity{};
    const char* combat_backdrop_path{};
    const char* stage_combat_backdrop_path{};
    sprite_t* dialogue_plate{};
    std::uint8_t loaded_dialogue_backdrop{};
    sprite_t* combat_shadow{};
    rspq_block_t* elevation_commands{};
    std::array<std::uint8_t, grandleon_project_max_map_cells> cell_shade{};
    bool has_expansion_pak{};
    std::array<UnitArt, grandleon_project_drawings.size()> art{};
    BoardWalkArt walk_art{};
    std::array<view::BoardHeading, kMaxUnits> headings{};
    std::array<bool, 4> directional_checkpoints{};
    wav64_t ambience{};
    std::array<wav64_t, 5> music{};
    std::array<wav64_t, 6> combat_cues{};
    std::array<wav64_t, 6> interaction_cues{};
    std::array<P64::Audio::Handle, 8> effect_handles{};
    std::size_t next_effect{};
    unsigned music_track{99U};
    wav64_t ui_cue{};
    wav64_t impact_cue{};
    wav64_t victory_cue{};
    P64::Audio::Handle ambience_handle{};
    std::size_t elevation_vertex_count{};
    std::size_t elevation_capacity{};
    std::size_t terrain_form_count{};
    std::array<std::uint8_t, kMaxTerrainForms> terrain_form_shapes{};
    std::size_t apron_cell_count{};
    std::size_t apron_land_count{};
    std::size_t tree_count{};
    std::array<std::int8_t, kMaxTrees> tree_sway{};
    std::array<std::int8_t, kMaxTrees> tree_sway_z{};
    std::array<std::uint8_t, kMaxTrees> tree_wind_phase{};
    std::array<bool, kMaxTrees> tree_broadleaf{};
    std::size_t landmark_vertex_count{};
    gp::StoneKeep keep{};
    std::uint8_t keep_roof_reveal{};
    gp::ModularCastle modular_castle{};
    gp::SettlementScenery settlement{};
    gp::ScenerySprites scenery_sprites{};
    gp::BoardParticles particles{};
    enum class PopupKind : std::uint8_t { hit, restore, miss };
    struct BoardPopup {
        std::int16_t x{};
        std::int16_t y{};
        std::int16_t z{};
        std::int16_t amount{};
        PopupKind kind{};
        std::uint32_t started{};
        bool active{};
        bool awaiting_impact{};
        bool defeated{};
    };
    std::array<BoardPopup, 6> popups{};
    std::uint32_t area_impact_at{};
    std::uint32_t area_feedback_until{};
    std::uint8_t area_impact_sound{};
    struct SmoothCursor {
        float x{};
        float y{};
        float z{};
        bool valid{};
    };
    std::array<SmoothCursor, 2> smooth_cursors{};
    std::uint8_t board_shake_frames{};
    float motion_focus_x{};
    float motion_focus_z{};
    bool motion_focus_valid{};
    struct BoardStrike {
        sim::UnitId attacker_id{};
        sim::UnitId target_id{};
        std::int16_t from_x{}, from_y{}, from_z{};
        std::int16_t to_x{}, to_y{}, to_z{};
        std::int16_t damage{};
        std::int16_t counter_damage{};
        bool ranged{};
        bool magic{};
        bool restore{};
        bool missed{};
        bool counter_exists{};
        bool counter_missed{};
        bool counter_ranged{};
        bool impact_fired{};
        bool counter_fired{};
        bool hit{};
        view::CombatVisualStyle style{view::CombatVisualStyle::slash_blade};
        view::CombatElement element{view::CombatElement::neutral};
        bool high_impact{};
        bool lethal{};
        std::uint32_t started{};
        bool active{};
    };
    BoardStrike board_strike{};
    std::uint8_t board_hit_stop{};
    struct BoardFallen {
        sprite_t* sprite{};
        std::int16_t x{}, y{}, z{};
        bool facing_left{};
        std::uint32_t started{};
        bool active{};
    };
    std::array<BoardFallen, 4> fallen{};
    std::array<std::uint8_t, kMaxUnits> unit_flash{};
    struct UnitHpTrail {
        sim::UnitId id{};
        float shown{};
    };
    std::array<UnitHpTrail, kMaxUnits> unit_hp_trails{};
    std::array<std::int8_t, kMaxTerrainForms> terrain_form_sway{};
    sim::UnitId path_preview_actor{};
    sim::Position path_preview_cursor{-1, -1};
    std::size_t path_preview_commands{};
    sim::UnitId area_actor{};
    sim::ContentId area_ability{};
    bool area_restores{};
    sim::Position area_centre{};
    std::size_t area_commands{};
    std::vector<sim::Position> area_preview;
    struct AreaTarget { sim::UnitId id; std::int16_t health_after; };
    std::vector<AreaTarget> area_targets;
    std::vector<sim::Position> path_preview;
    unsigned path_preview_cost{};
    sim::Side last_turn_side{sim::Side::first};
    bool turn_side_known{};
    std::uint32_t turn_banner_started{};
    bool turn_banner_enemy{};
    bool turn_banner_active{};
    struct PointLight {
        std::int16_t x{};
        std::int16_t y{};
        std::int16_t z{};
        float radius{};
        std::uint32_t seed{};
    };
    std::array<PointLight, 6> point_lights{};
    std::size_t point_light_count{};
    gp::BoardParticles::AmbientStyle ambient_style{gp::BoardParticles::AmbientStyle::orchard};
    std::size_t visibility_vertex_count{};
    std::array<bool, kMaxCells> visibility_revealed{};
    alignas(16) std::array<std::uint16_t, kFormationColumns * kFormationRows> formation_terrain{};
    bool formation_dirty{true};
    bool sight_geometry_dirty{};
    struct UnitHudAnchor {
        sim::UnitId id{};
        std::int16_t x{};
        std::int16_t y{};
        std::int16_t z{};
        std::int16_t health{};
        std::int16_t maximum_health{};
        std::uint8_t team{};
        bool acted{};
    };
    std::array<UnitHudAnchor, kMaxUnits> unit_hud{};
    std::size_t unit_count{};
    std::size_t cursor_vertex_count{kCursorVerticesPerPlayer};
    std::size_t cursor_vertex_capacity{};
    std::vector<sim::Position> reach_tiles;
    sim::UnitId reach_actor{};
    bool painting_weapon_reach{};
    sim::ContentId painted_weapon{};
#ifdef GRANDLEON_WEAPON_CONDITION
    std::uint64_t painted_weapon_copy{};
#endif
    std::size_t reach_commands{};
    client::EnemyThreatPreview threat;
    client::ConsoleInitiativeLine initiative{};
    std::size_t initiative_commands{};
    bool initiative_dirty{true};
    bool scouting{};
    std::optional<gp::GameplaySlice> battle_opening;
    std::size_t battle_opening_events{};
    std::uint8_t retry_votes{};
    bool retry_prompt{};
    bool defeat_accepted{};
    std::size_t threat_snapshot_commands{};
    sim::UnitId rowan_id{};
    sim::UnitId tomas_id{};
    std::int16_t rowan_x{-1};
    std::int16_t rowan_y{-1};
    std::int16_t rowan_health{};
    bool loaded{};
};

struct Motion final {
    sim::UnitId unit{};
    sim::Position from{};
    sim::Position to{};
    std::array<sim::Position, kMaxCells> route{};
    std::size_t route_count{};
    std::size_t visibility_steps{};
    std::uint32_t total_frames{};
    std::uint32_t started{};
    bool facing_left{};
    bool reveals_terrain{};
    bool active{};
};

struct PlannedMotion final {
    sim::UnitId unit{};
    sim::Position from{};
    sim::Position to{};
    std::array<sim::Position, kMaxCells> route{};
    std::size_t route_count{};
    bool valid{};
};

enum class ReplayPhase : std::uint8_t {
    explore_northwest,
    explore_southeast,
    return_to_rowan,
    select_rowan,
    aim_rowan,
    move_rowan,
    settle_rowan,
    select_rowan_again,
    wait_rowan,
    aim_tomas,
    select_tomas,
    wait_tomas,
    opponent,
    autoplay_battle,
    complete,
};

enum class ShellPhase : std::uint8_t {
    title,
    settings,
    help,
    players,
    save,
    story,
    name,
    deployment,
    battle_checkpoint,
    supplies,
    shop,
    aftermath,
    complete,
    battle,
};

struct ShellState final {
    ShellPhase phase{ShellPhase::title};
    std::uint8_t local_players{1U};
    std::uint8_t player_choice{};
    std::uint8_t title_row{};
    std::uint8_t audio_row{};
    std::uint8_t save_choice{};
    std::uint32_t next_automatic_frame{75U};
    bool save_present{};
    bool resumed{};
    bool user_took_over{};
    std::size_t stage_index{};
    std::size_t completed_battles{};
    std::size_t total_commands{};
    std::size_t total_enemy_commands{};
    std::size_t total_combats{};
    bool first_battle_committed{};
    bool campaign_advanced_checkpoint{};
    bool allow_one{true};
    bool allow_two{};
    bool second_connected{};
    bool deployment_approved{};
    std::size_t deployment_row{};
    std::size_t first_battle_commands{};
    std::size_t first_battle_enemy_commands{};
    std::vector<std::uint64_t> story_ids;
    std::size_t story_id_index{};
    std::size_t story_line_index{};
    std::size_t story_text_offset{};
    std::size_t story_text_next{};
    bool story_text_more{};
    bool story_save_failed{};
    bool settings_save_failed{};
    bool close_view_override{};
    bool campaign_open_failed{};
    bool aftermath_save_failed{};
    client::SessionError battle_checkpoint_error{};
    pr::Dialogue story;
    std::vector<campaign::PersistentEntityId> pending_player_names;
    client::RosterEntry name_member;
    std::optional<client::ConsoleNameEditor> name_editor;
    client::CompanyManagement deployment;
    client::CompanyManagement shop;
    client::shop::Controller shop_ui;
    std::size_t shop_catalog_top{};
    unsigned shop_focus_player{};
    bool shop_approved{};
    bool supplies_approved{};
    client::SharedSupplies supplies;
    client::BattleAftermath aftermath;
    std::size_t aftermath_reward_offset{};
    std::uint32_t aftermath_started{};
    std::vector<sim::ObjectiveResult> aftermath_objectives;
    ShellPhase last_drawn_phase{ShellPhase::title};
    std::size_t last_drawn_stage{};
    std::uint32_t screen_fade_started{};
    bool screen_fade_active{};
    bool screen_fade_primed{};
};

enum class BattleUiPhase : std::uint8_t {
    board,
    system,
    help,
    action,
    merchant,
    pack,
    attack_target,
    ability_target,
    talk_target,
    result,
#ifdef GRANDLEON_PYRITE_HISTORY_TRIAL
    history,
#endif
};

enum class PackView : std::uint8_t { hub, inventory, ground, entry, loot, exchange
#ifdef GRANDLEON_WEAPON_CONDITION
    , weapons
#endif
};

struct BattleUiState final {
    BattleUiPhase phase{BattleUiPhase::board};
    sim::UnitId actor{};
    sim::ContentId ability{};
    sim::ContentId weapon{};
    std::uint64_t wallet{};
    PackView pack_view{PackView::hub};
    std::uint16_t pack_page{};
    std::uint64_t ground_item{};
    sim::ContentId carried_content{};
    grandleon::core::ContentCategory carried_category{grandleon::core::ContentCategory::item};
#ifdef GRANDLEON_WEAPON_CONDITION
    std::uint64_t weapon_copy{};
    std::uint64_t carried_copy{};
#endif
    std::uint8_t player{};
    std::uint8_t row{};
    std::uint32_t result_until{};
    sim::CommandType result_command{sim::CommandType::wait};
    sim::CommandError result_error{sim::CommandError::none};
    std::int16_t result_amount{};
    bool result_missed{};
    bool result_restored{};
    BattleUiPhase last_drawn_phase{BattleUiPhase::board};
    std::uint32_t phase_started{};
    std::array<char, 13> merchant_buyer{};
    sim::UnitId inspector_unit_id{};
    std::array<char, 17> inspector_name{};
    float inspector_x{};
    bool inspector_x_valid{};
};

struct BattleMomentState final {
    std::vector<std::uint64_t> dialogue_ids;
    std::size_t dialogue_index{};
    std::size_t line_index{};
    std::size_t text_offset{};
    std::size_t text_next{};
    bool text_more{};
    std::uint32_t next_automatic_frame{};
    pr::Dialogue dialogue;
    bool active{};
};

struct ReplayState final {
    bool castle_exterior_aimed{};
    bool castle_exterior_checkpoint{};
    bool castle_review_aimed{};
    bool castle_review_checkpoint{};
    ReplayPhase phase{ReplayPhase::explore_northwest};
    sim::Position rowan_start{};
    sim::Position rowan_destination{};
    std::uint32_t next_frame{90U};
    std::size_t opponent_commands{};
    bool user_took_over{};
    bool selected_checkpoint{};
    bool board_checkpoint{};
    bool moved_checkpoint{};
    bool enemy_checkpoint{};
    bool round_checkpoint{};
    bool motion_checkpoint{};
    bool camera_x_checkpoint{};
    bool camera_y_checkpoint{};
    bool action_menu_checkpoint{};
    bool attack_forecast_checkpoint{};
    bool ability_forecast_checkpoint{};
    bool action_result_checkpoint{};
};

struct CameraPose final {
    float eye_x{};
    float eye_y{};
    float eye_z{};
    float target_x{};
    float target_y{};
    float target_z{};
    float ortho{};
};

enum class CombatPhase : std::uint8_t {
    inactive,
    entering,
    first_strike,
    counter,
    returning,
};

struct CombatPresentation final {
    bool enabled{true};
    bool reduced_motion{};
    bool active{};
    bool skipped{};
    bool first_missed{};
    bool counter_exists{};
    bool counter_missed{};
    bool first_sound{};
    bool counter_sound{};
    unsigned first_cue{};
    unsigned counter_cue{};
    bool close_checkpoint{};
    bool fly_checkpoint{};
    bool strike_checkpoint{};
    bool counter_checkpoint{};
    bool return_checkpoint{};
    bool restore_checkpoint{};
    CombatPhase phase{CombatPhase::inactive};
    std::uint32_t phase_ticks{};
    std::uint8_t hit_stop{};
    sim::UnitId attacker{};
    sim::UnitId defender{};
    sim::UnitSnapshot attacker_art{};
    sim::UnitSnapshot defender_art{};
    sim::Position attacker_position{};
    sim::Position defender_position{};
    std::int16_t attacker_health_before{};
    std::int16_t attacker_health_after{};
    std::int16_t defender_health_before{};
    std::int16_t defender_health_after{};
    std::int16_t first_damage{};
    std::int16_t counter_damage{};
    std::uint64_t weapon_id{};
    std::uint64_t counter_weapon_id{};
    std::int16_t first_hit_chance{};
    std::int16_t counter_hit_chance{};
    std::uint64_t authoritative_hash{};
    CameraPose tactical_camera{};
    CameraPose close_camera{};
    std::size_t exchanges{};
};

constexpr CameraPose kTacticalCamera{
    0.0F, 6.8F, 7.78F,
    0.0F, 0.12F, 0.0F,
    2.08F,
};

BoardResources board;
Motion motion;
PlannedMotion planned_motion;
ReplayState replay;
CombatPresentation combat;
ShellState shell;
BattleUiState battle_ui;
#ifdef GRANDLEON_PYRITE_HISTORY_TRIAL
struct HistoryUnit final {
    sim::UnitId id{};
    sim::ContentId type{};
};

struct HistoryRow final {
    HistoryUnit source;
    HistoryUnit target;
    sim::EventType kind{};
    std::int16_t amount{};
    std::int16_t hp_lost{};
};

struct BattleHistory final {
    static constexpr unsigned rows_per_page = 3U;
    std::array<HistoryRow, 16> rows{};
    std::array<std::array<std::string, 2>, rows_per_page> names{};
    unsigned next{};
    unsigned count{};
    unsigned page{};

    [[nodiscard]] const HistoryRow* visible_row(unsigned row) const {
        const unsigned offset = page * rows_per_page + row;
        if (offset >= count) return nullptr;
        return &rows[(next + rows.size() - 1U - offset) % rows.size()];
    }

    [[nodiscard]] unsigned pages() const {
        return std::max(1U, (count + rows_per_page - 1U) / rows_per_page);
    }
};

BattleHistory battle_history;
#endif
BattleMomentState battle_moment;
view::ConversationMenu conversation_menu;
sim::UnitId conversation_target{};
std::string conversation_speaker;
CameraPose current_camera{kTacticalCamera};
std::optional<gp::BoardCameraWindow> board_camera_focus;
unsigned board_zoom = 1U;
int camera_yaw_step = 0;
float camera_yaw_rad = 0.0F;
int camera_pitch_mode = 0;
constexpr std::array<float, 3> kBoardZoomScale{0.8F, 1.0F, 1.2F};
grandleon::view::StageOverview stage_overview{};
CameraPose overview_from{}, overview_to{};
bool overview_full_map{};
std::uint32_t frame_count = 0;
// Pyrite presents every second NTSC retrace. Timings in the shared campaign
// remain authored in 60 Hz ticks, so each 30 Hz update advances two ticks.
constexpr std::uint32_t kLogicTicksPerUpdate = 2U;
std::uint64_t sample_start = 0;
std::uint64_t previous_frame = 0;
std::uint64_t min_frame_ticks = ~std::uint64_t{0};
std::uint64_t max_frame_ticks = 0;
bool camera_configured = false;
bool performance_sample_started = false;
bool verdict_reported = false;
std::uint32_t performance_frames = 0;
std::uint8_t restore_checkpoint_delay = 0U;
bool debug_hud = false;
unsigned music_volume = 45U;
unsigned effects_volume = 75U;
std::string selected_language;
float camera_min_x = 0.0F;
float camera_max_x = 0.0F;
float camera_min_z = 0.0F;
float camera_max_z = 0.0F;

// Review-only observations: update cadence includes normal VI/GPU waits;
// submission time measures CPU command generation, not GPU completion. No
// extra fences, frame waits or simulation changes are introduced by this probe.
struct BoardTimingSample final {
    std::uint64_t interval_ticks{};
    std::uint64_t interval_max{};
    std::uint64_t submit_ticks{};
    std::uint64_t submit_max{};
    std::uint32_t intervals{};
    std::uint32_t submissions{};
    std::uint32_t intervals_over_40ms{};
};
constexpr std::array<const char*, 6> kBoardTimingContexts{
    "all", "overview", "camera", "units", "combat", "settled"
};
std::array<std::array<BoardTimingSample, kBoardTimingContexts.size()>,
    grandleon_project_encounter_count> board_timings{};
struct BoardTimingObservation final {
    std::uint64_t update_started{};
    std::uint64_t submit_started{};
    std::size_t stage{};
    std::uint8_t contexts{};
    bool pending{};
    bool update_was_battle{};
    std::size_t update_stage{};
    bool submitting{};
    bool camera_valid{};
    std::size_t camera_stage{};
    CameraPose camera{};
} board_timing;

void board_timing_begin_update() {
    if (!grandleon_project_review_driver) return;
    const auto now = get_ticks();
    if (board_timing.pending && shell.phase == ShellPhase::battle &&
        shell.stage_index == board_timing.stage) {
        const auto elapsed = now - board_timing.update_started;
        for (std::size_t context = 0; context < kBoardTimingContexts.size(); ++context) {
            if (!(board_timing.contexts & (1U << context))) continue;
            auto& sample = board_timings[board_timing.stage][context];
            sample.interval_ticks += elapsed;
            sample.interval_max = std::max(sample.interval_max, elapsed);
            ++sample.intervals;
            if (TICKS_TO_US(elapsed) > 40000U) ++sample.intervals_over_40ms;
        }
    }
    board_timing.pending = false;
    board_timing.update_started = now;
    board_timing.update_was_battle = board.loaded && shell.phase == ShellPhase::battle;
    board_timing.update_stage = shell.stage_index;
}

void board_timing_begin_submission() {
    if (!grandleon_project_review_driver) return;
    const auto& last = board_timing.camera;
    const bool camera_moved = board_timing.camera_valid &&
        board_timing.camera_stage == shell.stage_index &&
        (last.eye_x != current_camera.eye_x || last.eye_y != current_camera.eye_y ||
         last.eye_z != current_camera.eye_z || last.target_x != current_camera.target_x ||
         last.target_y != current_camera.target_y || last.target_z != current_camera.target_z ||
         last.ortho != current_camera.ortho);
    board_timing.contexts = 1U |
        (stage_overview.active() ? 2U : 0U) |
        (camera_moved ? 4U : 0U) | (motion.active ? 8U : 0U) |
        (combat.active ? 16U : 0U);
    if (board_timing.contexts == 1U) board_timing.contexts |= 32U;
    board_timing.camera = current_camera;
    board_timing.camera_stage = shell.stage_index;
    board_timing.camera_valid = true;
    board_timing.stage = shell.stage_index;
    board_timing.pending = board_timing.update_was_battle &&
        board_timing.update_stage == shell.stage_index;
    board_timing.submitting = true;
    board_timing.submit_started = get_ticks();
}

void board_timing_end_submission() {
    if (!grandleon_project_review_driver || !board_timing.submitting) return;
    const auto elapsed = get_ticks() - board_timing.submit_started;
    board_timing.submitting = false;
    for (std::size_t context = 0; context < kBoardTimingContexts.size(); ++context) {
        if (!(board_timing.contexts & (1U << context))) continue;
        auto& sample = board_timings[board_timing.stage][context];
        sample.submit_ticks += elapsed;
        sample.submit_max = std::max(sample.submit_max, elapsed);
        ++sample.submissions;
    }
}

void board_timing_report() {
    if (!grandleon_project_review_driver) return;
    for (std::size_t context = 0; context < kBoardTimingContexts.size(); ++context) {
        const auto& sample = board_timings[shell.stage_index][context];
        if (!sample.intervals && !sample.submissions) continue;
        debugf("GRANDLEON_N64_BOARD_TIMING stage=%lu context=%s intervals=%lu "
            "interval_avg_us=%llu interval_max_us=%llu intervals_over_40ms=%lu "
            "submissions=%lu submit_avg_us=%llu submit_max_us=%llu\n",
            static_cast<unsigned long>(shell.stage_index + 1U), kBoardTimingContexts[context],
            static_cast<unsigned long>(sample.intervals),
            sample.intervals ? TICKS_TO_US(sample.interval_ticks) / sample.intervals : 0ULL,
            TICKS_TO_US(sample.interval_max), static_cast<unsigned long>(sample.intervals_over_40ms),
            static_cast<unsigned long>(sample.submissions),
            sample.submissions ? TICKS_TO_US(sample.submit_ticks) / sample.submissions : 0ULL,
            TICKS_TO_US(sample.submit_max));
    }
}

constexpr std::string_view kSettingsSlot = "pyrite_settings";
constexpr std::array<std::uint8_t, 3> kSettingsMagic{'P', 'Y', 'S'};

std::string_view game_language() {
    return selected_language;
}

constexpr color_t kUiIvory{241, 234, 216, 255};
constexpr color_t kUiGold{201, 170, 103, 255};
constexpr color_t kUiFrame{126, 111, 78, 255};
constexpr color_t kUiSurface{13, 25, 37, 248};
constexpr color_t kUiInset{24, 40, 55, 255};
constexpr color_t kUiFocus{38, 61, 77, 255};

color_t player_accent(std::uint8_t player) {
    return player == 0U ? color_t{104, 207, 231, 255}
                        : color_t{235, 147, 184, 255};
}

std::string console_latin1(std::string_view utf8) {
    const std::string terminated(utf8);
    const char* cursor = terminated.c_str();
    std::string result;
    result.reserve(utf8.size());
    while (*cursor != '\0') result.push_back(grandleon_text_next(&cursor));
    return result;
}

std::size_t console_prefix_bytes(std::string_view utf8, std::size_t cells) {
    const std::string terminated(utf8);
    const char* cursor = terminated.c_str();
    for (std::size_t count = 0U; count < cells && *cursor != '\0'; ++count) {
        (void)grandleon_text_next(&cursor);
    }
    return static_cast<std::size_t>(cursor - terminated.c_str());
}

void display_glyphs(int x, int y, std::string_view latin1, color_t ink = kUiIvory, int scale = 1) {
    namespace font = gp::console_font;
    rdpq_mode_begin();
        rdpq_set_mode_standard();
        rdpq_mode_dithering(DITHER_NONE_NONE);
        rdpq_mode_combiner(RDPQ_COMBINER1((PRIM, ENV, TEX0, ENV), (0, 0, 0, TEX0)));
        rdpq_mode_alphacompare(128);
    rdpq_mode_end();
    P64::Debug::setColor(ink);
    rdpq_set_env_color({6, 10, 16, 255});
    struct BankRows {
        unsigned first = font::glyphs_per_bank / font::glyphs_per_row;
        unsigned last = 0U;
    };
    std::array<BankRows, std::size(font::bank_heights)> rows{};
    for (const unsigned char encoded : latin1) {
        const unsigned code = encoded >= font::first ? encoded : '?';
        if (code == ' ' || code == 160U) continue;
        const unsigned slot = code - font::first;
        auto& span = rows[slot / font::glyphs_per_bank];
        const unsigned row = (slot % font::glyphs_per_bank) / font::glyphs_per_row;
        span.first = std::min(span.first, row);
        span.last = std::max(span.last, row);
    }
    unsigned loaded_bank = 255U;
    for (const unsigned char encoded : latin1) {
        const unsigned code = encoded >= font::first ? encoded : '?';
        const unsigned slot = code - font::first;
        if (code != ' ' && code != 160U) {
            const unsigned bank = slot / font::glyphs_per_bank;
            const unsigned glyph = slot % font::glyphs_per_bank;
            if (bank != loaded_bank) {
                // Each glyph row starts at an aligned address in the atlas.
                constexpr auto stride = font::bank_width / 2U;
                const auto& span = rows[bank];
                const auto* pixels = font::atlas + bank * font::bank_bytes + span.first * font::height * stride;
                surface_t surface = surface_make(const_cast<std::uint8_t*>(pixels), FMT_IA4,
                    font::bank_width, (span.last - span.first + 1U) * font::height, stride);
                rdpq_tex_upload(TILE0, &surface, nullptr);
                loaded_bank = bank;
            }
            const int texture_x = static_cast<int>(glyph % font::glyphs_per_row) * font::advance;
            const int texture_y = static_cast<int>(glyph / font::glyphs_per_row - rows[bank].first) * font::height;
            rdpq_texture_rectangle_raw(TILE0, x, y, x + font::advance * scale, y + font::height * scale,
                texture_x, texture_y, 1.0F / static_cast<float>(scale), 1.0F / static_cast<float>(scale));
        }
        x += font::advance * scale;
    }
}

void display_printf(int x, int y, const char* format, ...) {
    std::array<char, 512> formatted{};
    std::array<char, 512> latin1{};
    va_list arguments;
    va_start(arguments, format);
    std::vsnprintf(formatted.data(), formatted.size(), format, arguments);
    va_end(arguments);
    const char* cursor = formatted.data();
    std::size_t count = 0U;
    while (*cursor != '\0' && count + 1U < latin1.size()) {
        latin1[count++] = grandleon_text_next(&cursor);
    }
    display_glyphs(x, y, std::string_view(latin1.data(), count));
}

const char* ui(console::Message message) {
    return console::text(game_language(), message);
}

const char* dialogue_skip_label() {
    switch (console::interface_language(game_language())) {
        case console::Language::spanish: return "SALTAR";
        case console::Language::portuguese_brazil: return "PULAR";
        default: return "SKIP";
    }
}

void ui_flat() {
    rdpq_mode_begin();
        rdpq_mode_zbuf(false, false);
        rdpq_mode_antialias(AA_NONE);
        rdpq_mode_dithering(DITHER_NONE_NONE);
        rdpq_mode_combiner(RDPQ_COMBINER_FLAT);
        rdpq_mode_blender(RDPQ_BLENDER_MULTIPLY);
        rdpq_mode_alphacompare(0);
        rdpq_mode_fog(0);
    rdpq_mode_end();
}

void ui_gradient_rect(int x, int y, int width, int height, color_t top, color_t bottom) {
    if (width <= 0 || height <= 0) return;
    rdpq_mode_begin();
        rdpq_mode_zbuf(false, false);
        rdpq_mode_antialias(AA_NONE);
        rdpq_mode_dithering(DITHER_SQUARE_SQUARE);
        rdpq_mode_combiner(RDPQ_COMBINER_SHADE);
        rdpq_mode_blender(top.a == 255U && bottom.a == 255U ? 0 : RDPQ_BLENDER_MULTIPLY);
        rdpq_mode_alphacompare(0);
        rdpq_mode_fog(0);
    rdpq_mode_end();
    const float x0 = static_cast<float>(x);
    const float y0 = static_cast<float>(y);
    const float x1 = static_cast<float>(x + width);
    const float y1 = static_cast<float>(y + height);
    const float tr = static_cast<float>(top.r) / 255.0F;
    const float tg = static_cast<float>(top.g) / 255.0F;
    const float tb = static_cast<float>(top.b) / 255.0F;
    const float ta = static_cast<float>(top.a) / 255.0F;
    const float br = static_cast<float>(bottom.r) / 255.0F;
    const float bg = static_cast<float>(bottom.g) / 255.0F;
    const float bb = static_cast<float>(bottom.b) / 255.0F;
    const float ba = static_cast<float>(bottom.a) / 255.0F;
    const float v0[] = {x0, y0, tr, tg, tb, ta};
    const float v1[] = {x1, y0, tr, tg, tb, ta};
    const float v2[] = {x1, y1, br, bg, bb, ba};
    const float v3[] = {x0, y1, br, bg, bb, ba};
    rdpq_triangle(&TRIFMT_SHADE, v0, v1, v2);
    rdpq_triangle(&TRIFMT_SHADE, v0, v2, v3);
}

void ui_rectangle(int x, int y, int width, int height, color_t colour) {
    if (width <= 0 || height <= 0) return;
    rdpq_set_prim_color(colour);
    rdpq_fill_rectangle(x, y, x + width, y + height);
}

void ui_panel(int x, int y, int width, int height, int header = 0) {
    rdpq_mode_push();
    ui_flat();
    // Soft offset drop shadow + deep outer midnight rim + warm bronze bevel
    ui_rectangle(x + 2, y + 3, width, height, {2, 6, 12, 185});
    ui_rectangle(x - 1, y - 1, width + 2, height + 2, {10, 14, 22, 235});
    ui_rectangle(x, y, width, height, kUiFrame);
    ui_gradient_rect(x + 1, y + 1, width - 2, height - 2,
        {static_cast<std::uint8_t>(std::min(255, int(kUiSurface.r) + 16)),
         static_cast<std::uint8_t>(std::min(255, int(kUiSurface.g) + 20)),
         static_cast<std::uint8_t>(std::min(255, int(kUiSurface.b) + 26)), kUiSurface.a},
        {static_cast<std::uint8_t>(std::max(0, int(kUiSurface.r) - 7)),
         static_cast<std::uint8_t>(std::max(0, int(kUiSurface.g) - 7)),
         static_cast<std::uint8_t>(std::max(0, int(kUiSurface.b) - 5)), kUiSurface.a});
    ui_flat();
    // Crisp top specular rim & lower recessed edge
    ui_rectangle(x + 2, y + 1, width - 4, 1, {118, 134, 148, 220});
    ui_rectangle(x + 2, y + height - 2, width - 4, 1, {8, 14, 22, 220});
    if (header > 0) {
        ui_rectangle(x + 3, y + 3, width - 6, header - 3, kUiInset);
        ui_rectangle(x + 8, y + header, width - 16, 1, kUiGold);
    }
    // Ornamental gold L-filigree brackets & corner rivets on all four corners
    for (int side = 0; side < 2; ++side) {
        const int edge = side == 0 ? x + 3 : x + width - 10;
        const int post = side == 0 ? edge : edge + 6;
        ui_rectangle(edge, y + 3, 7, 1, kUiGold);
        ui_rectangle(post, y + 3, 1, 7, kUiGold);
        ui_rectangle(edge, y + height - 4, 7, 1, kUiGold);
        ui_rectangle(post, y + height - 10, 1, 7, kUiGold);
        // Bright brass corner rivets
        ui_rectangle(side == 0 ? x : x + width - 2, y, 2, 2, {246, 218, 136, 255});
        ui_rectangle(side == 0 ? x : x + width - 2, y + height - 2, 2, 2, {210, 176, 102, 255});
    }
    rdpq_mode_pop();
}

void ui_focus(int x, int y, int width, int height, bool selected, color_t accent = kUiGold) {
    if (!selected) return;
    const int wave = combat.reduced_motion ? 0
        : view::ambient_wave_q12(frame_count, 0U);
    const int bob = wave > 1400 ? 2 : (wave > -1000 ? 1 : 0);
    const color_t fill{
        static_cast<std::uint8_t>(std::clamp(static_cast<int>(kUiFocus.r) + wave * 8 / 4096, 0, 255)),
        static_cast<std::uint8_t>(std::clamp(static_cast<int>(kUiFocus.g) + wave * 10 / 4096, 0, 255)),
        static_cast<std::uint8_t>(std::clamp(static_cast<int>(kUiFocus.b) + wave * 12 / 4096, 0, 255)),
        kUiFocus.a
    };
    rdpq_mode_push();
    ui_flat();
    ui_rectangle(x, y, width, height, fill);
    ui_rectangle(x, y + 1, 2, height - 2, accent);
    const int middle = y + height / 2;
    ui_rectangle(x + 6 + bob, middle - 3, 2, 6, accent);
    ui_rectangle(x + 8 + bob, middle - 2, 2, 4, accent);
    ui_rectangle(x + 10 + bob, middle - 1, 2, 2, accent);
    rdpq_mode_pop();
}

void ui_button_hint(int x, int y, const char* button, const char* label, color_t accent = kUiGold) {
    const int width = static_cast<int>(std::char_traits<char>::length(button)) * 6 + 8;
    // Authentic Nintendo 64 face-button color coding: Blue A, Green B, Red START,
    // Yellow C-buttons, metallic grey triggers.
    color_t cap_fill = kUiInset;
    color_t cap_rim = accent;
    color_t glyph_col = kUiIvory;
    if (button[0] == 'A' && button[1] == '\0') {
        cap_fill = {34, 96, 198, 255};
        cap_rim = {112, 176, 255, 255};
    } else if (button[0] == 'B' && button[1] == '\0') {
        cap_fill = {34, 138, 74, 255};
        cap_rim = {112, 224, 146, 255};
    } else if (button[0] == 'S' && button[1] == 'T') {
        cap_fill = {174, 42, 46, 255};
        cap_rim = {244, 118, 118, 255};
    } else if (button[0] == 'C' && (button[1] == '-' || button[1] == '\0')) {
        cap_fill = {188, 148, 30, 255};
        cap_rim = {250, 218, 96, 255};
        glyph_col = {20, 18, 12, 255};
    } else if ((button[0] == 'Z' || button[0] == 'L' || button[0] == 'R') && button[1] == '\0') {
        cap_fill = {82, 92, 106, 255};
        cap_rim = {176, 188, 202, 255};
    }
    rdpq_mode_push();
    ui_flat();
    ui_rectangle(x + 1, y + 1, width, 14, {4, 8, 14, 180});
    ui_rectangle(x, y, width, 14, cap_rim);
    ui_rectangle(x + 1, y + 1, width - 2, 12, cap_fill);
    ui_rectangle(x + 2, y + 1, width - 4, 1, {255, 255, 255, 92});
    rdpq_mode_pop();
    display_glyphs(x + 4, y + 1, button, glyph_col);
    if (*label != '\0') display_glyphs(x + width + 5, y + 1, console_latin1(label), kUiIvory);
}

void ui_health_meter(int x, int y, int width, int health, int maximum, int after) {
    const int before_width = width * std::clamp(health, 0, maximum) / std::max(1, maximum);
    const int after_width = width * std::clamp(after, 0, maximum) / std::max(1, maximum);
    rdpq_mode_push();
    ui_flat();
    ui_rectangle(x - 1, y - 1, width + 2, 6, {96, 110, 118, 255});
    ui_rectangle(x, y, width, 4, {22, 34, 44, 255});
    ui_rectangle(x, y, before_width, 4, {212, 114, 82, 255});
    ui_rectangle(x, y, after_width, 4, {124, 206, 134, 255});
    // Glossy top specular highlight row along the active HP bar
    if (after_width > 0) ui_rectangle(x, y, after_width, 1, {186, 244, 192, 255});
    rdpq_mode_pop();
}


std::vector<std::string_view> game_languages() {
    return pr::available_languages(board.runtime.package());
}

void save_user_settings();

bool cycle_game_language() {
    const std::vector<std::string_view> languages = game_languages();
    if (languages.size() < 2U) return false;
    std::size_t selected = 0U;
    for (std::size_t index = 0; index < languages.size(); ++index) {
        if (languages[index] == game_language()) selected = index;
    }
    selected_language = languages[(selected + 1U) % languages.size()];
    board.initiative_dirty = true;
    battle_ui.inspector_unit_id = 0U;
    save_user_settings();
    debugf(
        "CHECKPOINT PYRITE_LANGUAGE code=%s live=1\n",
        selected_language.c_str()
    );
    return true;
}

const char* campaign_slot() {
    return shell.local_players == 2U
        ? grandleon_project_save_2p : grandleon_project_save_1p;
}

void save_user_settings() {
    if (!board.saves) return;
    std::vector<std::uint8_t> bytes(kSettingsMagic.begin(), kSettingsMagic.end());
    bytes.push_back(5U);
    std::uint8_t flags = 0U;
    if (combat.enabled) flags |= 1U << 0U;
    if (shell.close_view_override) flags |= 1U << 4U;
    if (combat.reduced_motion) flags |= 1U << 1U;
    if (debug_hud) flags |= 1U << 2U;
    if (music_volume != 0U || effects_volume != 0U) flags |= 1U << 3U;
    bytes.push_back(flags);
    const std::size_t language_size = std::min<std::size_t>(
        selected_language.size(), 15U
    );
    bytes.push_back(static_cast<std::uint8_t>(language_size));
    bytes.insert(
        bytes.end(), selected_language.begin(),
        selected_language.begin() + static_cast<std::ptrdiff_t>(language_size)
    );
    bytes.push_back(static_cast<std::uint8_t>(music_volume));
    bytes.push_back(static_cast<std::uint8_t>(effects_volume));
    bytes.push_back(static_cast<std::uint8_t>(board_zoom));
    shell.settings_save_failed =
        board.saves->write(kSettingsSlot, bytes) != storage::StorageError::none;
}

void load_user_settings() {
    selected_language = std::string(pr::source_language(board.runtime.package()));
    if (!board.saves || !board.saves->contains(kSettingsSlot)) return;
    const storage::StorageRead saved = board.saves->read(kSettingsSlot);
    if (!saved || saved.bytes.size() < kSettingsMagic.size() + 2U ||
        !std::equal(
            kSettingsMagic.begin(), kSettingsMagic.end(), saved.bytes.begin()
        )) {
        return;
    }
    const std::uint8_t version = saved.bytes[3];
    if (version < 1U || version > 5U) return;
    const std::size_t language_size = saved.bytes.size() >= 6U ? saved.bytes[5] : 0U;
    const unsigned tail_size = version >= 4U ? 3U : version == 3U ? 2U : 0U;
    if (version == 1U ? saved.bytes.size() != 5U :
        (language_size == 0U || language_size > 15U ||
         saved.bytes.size() != 6U + language_size + tail_size)) return;
    const std::uint8_t flags = saved.bytes[4];
    shell.close_view_override = version < 5U || (flags & (1U << 4U)) != 0U;
    if (shell.close_view_override) combat.enabled = (flags & (1U << 0U)) != 0U;
    combat.reduced_motion = (flags & (1U << 1U)) != 0U;
    debug_hud = (flags & (1U << 2U)) != 0U;
    if ((flags & (1U << 3U)) == 0U) music_volume = effects_volume = 0U;
    if (version == 1U) return;
    if (version >= 3U) {
        music_volume = std::min<unsigned>(100U, saved.bytes[6U + language_size]);
        effects_volume = std::min<unsigned>(100U, saved.bytes[7U + language_size]);
    }
    if (version >= 4U && saved.bytes.back() < kBoardZoomScale.size()) {
        board_zoom = saved.bytes.back();
        debugf("PYRITE_BOARD_ZOOM_LOADED zoom=%u\n", board_zoom);
    }
    const std::string stored(
        saved.bytes.begin() + 6, saved.bytes.begin() + 6 + language_size
    );
    for (const std::string_view available : game_languages()) {
        if (available == stored) {
            selected_language = stored;
            return;
        }
    }
}

void apply_audio_setting() {
    P64::AudioManager::setMasterVolume(1.0F);
    board.ambience_handle.setVolume(static_cast<float>(music_volume) / 100.0F);
    for (auto& handle : board.effect_handles) {
        handle.setVolume(static_cast<float>(effects_volume) / 100.0F);
    }
}

void adjust_volume(unsigned row, int direction) {
    unsigned& volume = row == 0U ? music_volume : effects_volume;
    volume = static_cast<unsigned>(std::clamp(static_cast<int>(volume) + direction * 5, 0, 100));
    apply_audio_setting();
    save_user_settings();
    debugf("PYRITE_AUDIO_SETTINGS music=%u effects=%u\n", music_volume, effects_volume);
}

void adjust_board_zoom(int direction) {
    board_zoom = (board_zoom + (direction < 0 ? 2U : 1U)) % kBoardZoomScale.size();
    board_camera_focus.reset();
    save_user_settings();
    debugf("PYRITE_BOARD_ZOOM zoom=%u\n", board_zoom);
}

unsigned title_zoom_row() {
    return game_languages().size() > 1U ? 3U : 2U;
}

bool adjust_title_setting(int direction) {
    if (shell.audio_row == title_zoom_row()) adjust_board_zoom(direction);
    else if (shell.audio_row == 2U) return cycle_game_language();
    else adjust_volume(shell.audio_row, direction);
    return true;
}

const char* board_zoom_label() {
    constexpr console::Message labels[]{console::Message::zoom_close,
        console::Message::zoom_normal, console::Message::zoom_wide};
    return ui(labels[board_zoom]);
}

void play_effect(wav64_t* cue) {
    if (effects_volume == 0U) return;
    auto& handle = board.effect_handles[board.next_effect++ % board.effect_handles.size()];
    handle = P64::AudioManager::play2D(cue);
    handle.setVolume(static_cast<float>(effects_volume) / 100.0F);
}

void update_music() {
    const unsigned track = shell.phase == ShellPhase::battle
        ? (shell.stage_index >= 4U ? 4U : shell.stage_index == 1U ? 3U : 1U)
        : shell.phase == ShellPhase::story ? 2U
        : shell.phase == ShellPhase::complete ? (board.campaign->finished_in_defeat() ? 3U : 5U)
        : grandleon_title_music_track;
    if (track == board.music_track) return;
    board.ambience_handle.stop();
    board.music_track = track;
    debugf("PYRITE_MUSIC track=%u\n", track);
    board.ambience_handle = P64::AudioManager::play2D(
        track == 0U ? &board.ambience : &board.music[track - 1U]);
    board.ambience_handle.setVolume(static_cast<float>(music_volume) / 100.0F);
}

enum InteractionCue : unsigned { focus_cue, cancel_cue, refuse_cue, move_cue, dialogue_cue, defeat_cue };

void play_interaction(InteractionCue cue) {
    play_effect(&board.interaction_cues[cue]);
}

void play_ui_cue() {
    play_effect(&board.ui_cue);
}

void play_impact_cue() {
    play_effect(&board.impact_cue);
}

void play_victory_cue() {
    debugf("PYRITE_VICTORY_CUE\n");
    play_effect(&board.victory_cue);
}

constexpr std::uint32_t pack_rgba(
    std::uint8_t red,
    std::uint8_t green,
    std::uint8_t blue,
    std::uint8_t alpha = 255U
) {
    return (static_cast<std::uint32_t>(red) << 24U) |
        (static_cast<std::uint32_t>(green) << 16U) |
        (static_cast<std::uint32_t>(blue) << 8U) |
        static_cast<std::uint32_t>(alpha);
}

void set_vertex(
    T3DVertPacked* buffer,
    std::size_t index,
    std::int16_t x,
    std::int16_t y,
    std::int16_t z,
    std::uint32_t colour,
    std::int16_t u,
    std::int16_t v,
    std::uint16_t normal
) {
    auto* packed = &buffer[index >> 1U];
    auto* position = t3d_vertbuffer_get_pos(buffer, static_cast<int>(index));
    position[0] = x;
    position[1] = y;
    position[2] = z;
    auto* uv = t3d_vertbuffer_get_uv(buffer, static_cast<int>(index));
    uv[0] = u;
    uv[1] = v;
    if (buffer == board.terrain_forms) {
        // World-anchored grain remains fixed when the camera scrolls.
        uv[0] = static_cast<std::int16_t>((x + z) * 32 / 3);
        uv[1] = static_cast<std::int16_t>((y + z) * 32 / 3);
    }
    if ((index & 1U) == 0U) {
        packed->rgbaA = colour;
        packed->normA = normal;
    } else {
        packed->rgbaB = colour;
        packed->normB = normal;
    }
}

std::int16_t world_x(std::int16_t x, std::uint16_t width) {
    return static_cast<std::int16_t>(
        (static_cast<int>(x) * 2 - static_cast<int>(width) + 1) * kCell / 2
    );
}

std::int16_t world_z(std::int16_t y, std::uint16_t height) {
    return static_cast<std::int16_t>(
        (static_cast<int>(y) * 2 - static_cast<int>(height) + 1) * kCell / 2
    );
}

float smoothstep(float value) {
    const float c = std::clamp(value, 0.0F, 1.0F);
    return c * c * c * (c * (c * 6.0F - 15.0F) + 10.0F);
}

float mix(float from, float to, float amount) {
    return from + (to - from) * amount;
}

CameraPose interpolate_camera(
    const CameraPose& from,
    const CameraPose& to,
    float amount,
    float arc_lift = 0.0F
) {
    const float eased = smoothstep(amount);
    const float swoop = 4.0F * eased * (1.0F - eased);
    return {
        mix(from.eye_x, to.eye_x, eased) + swoop * arc_lift * 0.45F,
        mix(from.eye_y, to.eye_y, eased) + swoop * arc_lift,
        mix(from.eye_z, to.eye_z, eased),
        mix(from.target_x, to.target_x, eased),
        mix(from.target_y, to.target_y, eased),
        mix(from.target_z, to.target_z, eased),
        mix(from.ortho, to.ortho, eased),
    };
}

void apply_camera(const CameraPose& pose) {
    auto* camera = P64::SceneManager::getCurrent().getCamera();
    assert(camera);
    camera->setOrthographic(pose.ortho);
    camera->setLookAt(
        {pose.eye_x, pose.eye_y, pose.eye_z},
        {pose.target_x, pose.target_y, pose.target_z},
        {0.0F, 1.0F, 0.0F}
    );
    current_camera = pose;
}

gp::BoardCameraWindow tactical_window_for(sim::Position requested) {
    const float scale = kBoardZoomScale[board_zoom];
    return gp::board_camera_window(requested.x, requested.y, board.content->definition.width,
        board.content->definition.height, 3.5F * scale, 2.5F * scale);
}

CameraPose camera_for_window(const gp::BoardCameraWindow& window) {
    const int width = board.content->definition.width;
    const int height = board.content->definition.height;
    assert(gp::board_camera_target_is_playable(window, width, height));
    const float render_scale = P64::Renderer::getRenderScale();
    const float centre_x = static_cast<float>(width - 1) * 0.5F;
    const float centre_y = static_cast<float>(height - 1) * 0.5F;
    const float offset_x = (window.focus_x - centre_x) * kCell / render_scale;
    const float offset_z = (window.focus_y - centre_y) * kCell / render_scale;
    CameraPose result = kTacticalCamera;
    result.eye_x += offset_x;
    result.target_x += offset_x;
    result.eye_z += offset_z;
    result.target_z += offset_z;
    result.ortho *= kBoardZoomScale[board_zoom];
    if (camera_yaw_step != 0 || camera_pitch_mode != 0 || std::fabs(camera_yaw_rad) > 0.0005F) {
        float dx = result.eye_x - result.target_x;
        float dy = result.eye_y - result.target_y;
        float dz = result.eye_z - result.target_z;
        if (camera_pitch_mode == 1) {
            dy *= 0.62F;
            dz *= 1.24F;
        } else if (camera_pitch_mode == 2) {
            dy *= 1.28F;
            dz *= 0.72F;
        }
        const float c = std::cos(camera_yaw_rad);
        const float s = std::sin(camera_yaw_rad);
        result.eye_x = result.target_x + dx * c + dz * s;
        result.eye_y = result.target_y + dy;
        result.eye_z = result.target_z - dx * s + dz * c;
    }
    return result;
}

CameraPose tactical_camera_for(sim::Position requested) {
    return camera_for_window(tactical_window_for(requested));
}

CameraPose overview_camera_for_board() {
    const float cell = kCell / P64::Renderer::getRenderScale();
    const float width = board.content->definition.width * cell;
    const float height = board.content->definition.height * cell;
    return {0.0F, 9.0F, 0.05F, 0.0F, 0.0F, 0.0F,
        std::max(width * 0.375F, height * 0.5F) + cell * 0.65F};
}

void update_tactical_camera() {
    if (combat.active) return;
    if (stage_overview.active()) {
        apply_camera(interpolate_camera(overview_from, overview_to,
            static_cast<float>(stage_overview.elapsed) / static_cast<float>(stage_overview.duration)));
        return;
    }
    const auto cursor = board.game.cursor(board.game.active_player());
    const float scale = kBoardZoomScale[board_zoom];
    gp::BoardCameraWindow window = tactical_window_for(cursor);
    if (motion.active && board.motion_focus_valid && !combat.reduced_motion) {
        window = gp::board_camera_window(
            board.motion_focus_x, board.motion_focus_z,
            board.content->definition.width, board.content->definition.height,
            3.5F * scale, 2.5F * scale);
    } else if (board_camera_focus) {
        if (std::abs(cursor.x - board_camera_focus->focus_x) <= 2.0F * scale)
            window.focus_x = board_camera_focus->focus_x;
        if (std::abs(cursor.y - board_camera_focus->focus_y) <= 1.5F * scale)
            window.focus_y = board_camera_focus->focus_y;
    }
    board_camera_focus = window;
    // Smoothly orbit camera yaw toward the active 90-degree quadrant.
    {
        constexpr float kPi = 3.14159265F;
        const float target_yaw = static_cast<float>(camera_yaw_step) * (kPi * 0.5F);
        float diff = target_yaw - camera_yaw_rad;
        while (diff > kPi) diff -= 2.0F * kPi;
        while (diff < -kPi) diff += 2.0F * kPi;
        if (combat.reduced_motion || std::fabs(diff) < 0.002F) {
            camera_yaw_rad = target_yaw;
        } else {
            camera_yaw_rad += diff * 0.22F;
        }
    }
    const CameraPose wanted = camera_for_window(window);
    const bool large_jump = std::abs(wanted.target_x - current_camera.target_x) > 3.6F * scale ||
        std::abs(wanted.target_z - current_camera.target_z) > 2.6F * scale;
    const float follow = combat.reduced_motion ? 1.0F
        : (large_jump ? 0.34F : (motion.active ? 0.30F : 0.24F));
    float shake_x = 0.0F;
    float shake_z = 0.0F;
    if (board.board_shake_frames > 0U) {
        if (!combat.reduced_motion) {
            const float mag = 0.014F * static_cast<float>(board.board_shake_frames);
            shake_x = (board.board_shake_frames & 1U) ? mag : -mag;
            shake_z = (board.board_shake_frames & 2U) ? mag * 0.7F : -mag * 0.7F;
        }
        --board.board_shake_frames;
    }
    const CameraPose next{
        mix(current_camera.eye_x, wanted.eye_x, follow) + shake_x,
        mix(current_camera.eye_y, wanted.eye_y, follow),
        mix(current_camera.eye_z, wanted.eye_z, follow) + shake_z,
        mix(current_camera.target_x, wanted.target_x, follow) + shake_x,
        mix(current_camera.target_y, wanted.target_y, follow),
        mix(current_camera.target_z, wanted.target_z, follow) + shake_z,
        mix(current_camera.ortho, wanted.ortho, follow),
    };
    apply_camera(next);
    camera_min_x = std::min(camera_min_x, next.target_x);
    camera_max_x = std::max(camera_max_x, next.target_x);
    camera_min_z = std::min(camera_min_z, next.target_z);
    camera_max_z = std::max(camera_max_z, next.target_z);
    if (!replay.camera_x_checkpoint && camera_max_x - camera_min_x > 3.5F) {
        replay.camera_x_checkpoint = true;
        debugf("CHECKPOINT PYRITE_CAMERA_HORIZONTAL\n");
    }
    if (!replay.camera_y_checkpoint && camera_max_z - camera_min_z > 1.8F) {
        replay.camera_y_checkpoint = true;
        debugf("CHECKPOINT PYRITE_CAMERA_VERTICAL\n");
    }
}

std::uint64_t public_terrain(std::size_t index) {
    const auto& terrain = board.game.snapshot().player_terrain;
    return terrain.empty() ? board.content->terrain[index] : terrain[index];
}

std::uint8_t terrain_kind(std::uint64_t id) {
    const std::uint8_t kind = board.presentation.kind_of_terrain(id);
    assertf(
        kind < grandleon_project_terrain_slots.size() &&
            grandleon_project_terrain_slots[kind] != 255U,
        "Project terrain %llu has no generated Pyrite material",
        id
    );
    return kind;
}

bool is_paved_settlement(std::uint64_t id) {
    return id == grandleon::core::stable_content_id_v1("mountain_village_well") ||
        id == grandleon::core::stable_content_id_v1("mountain_abandoned_cart") ||
        id == grandleon::core::stable_content_id_v1("mountain_town_wall") ||
        id == grandleon::core::stable_content_id_v1("mountain_watchtower");
}

bool is_grass_settlement(std::uint64_t id) {
    return gp::scenery_style::house_family(id) >= 0 ||
        id == grandleon::core::stable_content_id_v1("mountain_walled_garden");
}

std::uint8_t surface_kind(std::uint64_t id) {
    if (id == grandleon::core::stable_content_id_v1("mountain_ancient_grove") &&
        grandleon_project_terrain_slots[2] != 255U) {
        return 2U;
    }
    if (is_grass_settlement(id) && grandleon_project_terrain_slots[9] != 255U) {
        return 9U;
    }
    if (is_paved_settlement(id) && grandleon_project_terrain_slots[12] != 255U) {
        return 12U;
    }
    return terrain_kind(id);
}

std::int16_t terrain_lift(std::uint64_t id) {
    if (id == 0U) return 0;
    if (id == grandleon::core::stable_content_id_v1("mountain_ancient_grove") ||
        is_grass_settlement(id)) return 0;
    if (is_paved_settlement(id)) return 2;
    const std::uint8_t kind = terrain_kind(id);
    if (kind == 0U) return -5;
    if (kind == 3U || kind == 7U) return 11;
    if (kind == 8U || kind == 12U) return 2;
    return 0;
}

// Crossings retain their road-kind gameplay cell. Only the rendered ground
// becomes water, with a narrower timber deck at the original road height.
constexpr std::int16_t kBridgeDeckHeight = 4;

int river_crossing_axis(std::size_t index) {
    const int width = board.content->definition.width;
    const int height = board.content->definition.height;
    const int x = static_cast<int>(index % width);
    const int y = static_cast<int>(index / width);
    const auto terrain = public_terrain(index);
    if (terrain == 0U || terrain_kind(terrain) != 1U) return 0;
    const auto water = [&](int nx, int ny) {
        if (nx < 0 || ny < 0 || nx >= width || ny >= height) return false;
        const auto id = public_terrain(static_cast<std::size_t>(ny * width + nx));
        return id != 0U && terrain_kind(id) == 0U;
    };
    if (water(x, y - 1) && water(x, y + 1)) return 1;
    if (water(x - 1, y) && water(x + 1, y)) return 2;
    return 0;
}

std::int16_t walkable_surface_height(std::size_t index) {
    if (index >= board.content->terrain.size()) return 0;
    return river_crossing_axis(index) ? kBridgeDeckHeight
                                    : terrain_lift(public_terrain(index));
}

std::uint64_t river_surface_id(std::size_t index) {
    const int axis = river_crossing_axis(index);
    if (axis == 1) return public_terrain(index - board.content->definition.width);
    if (axis == 2) return public_terrain(index - 1U);
    return public_terrain(index);
}

void terrain_uv(
    std::uint64_t id,
    std::size_t index,
    std::int16_t& s0,
    std::int16_t& t0,
    std::int16_t& s1,
    std::int16_t& t1,
    int baked_slot = -1,
    int baked_side = 0
) {
    const std::uint8_t kind = surface_kind(id);
    const bool baked = baked_slot >= 0;
    const int slot = baked ? baked_slot : grandleon_project_terrain_slots[kind];
    const int columns = baked ? grandleon_surface_page_width / baked_side : grandleon_project_atlas_columns;
    const int side = baked ? baked_side : grandleon_project_atlas_cell;
    const int base_s = (slot % columns) * side;
    const int base_t = (slot / columns) * side;
    const int variation = baked ? 0 : static_cast<int>((index * 5U + index / 8U) & 3U);
    // Both baked surface tiles and material_atlas slots include a 1-texel
    // border (world-continuous for baked tiles, periodic-wrapped for the
    // atlas). Sampling at exact half-texel seam boundaries (base + 0.5 to
    // base + side - 1.5) gives seamless bilinear filtering with zero cropping
    // and zero bleeding between atlas neighbours.
    const int low_s = (base_s << 5) + 16;
    const int high_s = ((base_s + side - 1) << 5) - 16;
    const int low_t = (base_t << 5) + 16;
    const int high_t = ((base_t + side - 1) << 5) - 16;
    s0 = static_cast<std::int16_t>((variation & 1) ? high_s : low_s);
    s1 = static_cast<std::int16_t>((variation & 1) ? low_s : high_s);
    t0 = static_cast<std::int16_t>((variation & 2) ? high_t : low_t);
    t1 = static_cast<std::int16_t>((variation & 2) ? low_t : high_t);
}

std::uint32_t terrain_tint(std::uint64_t id, std::size_t index) {
    const int variation = static_cast<int>((index * 19U) & 0x07U) - 3;
    const auto& colours = gp::scenery_style::ground;
    const std::uint8_t kind = surface_kind(id);
    return pack_rgba(
        static_cast<std::uint8_t>(std::clamp<int>(colours[kind][0] + variation, 0, 255)),
        static_cast<std::uint8_t>(std::clamp<int>(colours[kind][1] + variation, 0, 255)),
        static_cast<std::uint8_t>(std::clamp<int>(colours[kind][2] + variation / 2, 0, 255))
    );
}

bool natural_ground(std::uint8_t kind) {
    return kind == 2U || kind == 6U || kind == 7U || kind == 9U ||
        kind == 10U || kind == 11U;
}

std::uint32_t paint_ground_corner(std::uint32_t colour, int gx, int gz) {
    const int width = board.content->definition.width;
    const int height = board.content->definition.height;
    int cover = 0;
    for (int z = gz - 1; z <= gz; ++z) {
        for (int x = gx - 1; x <= gx; ++x) {
            const int nx = std::clamp(x, 0, width - 1);
            const int nz = std::clamp(z, 0, height - 1);
            cover += gp::scenery_style::ground_cover[
                surface_kind(public_terrain(nz * width + nx))];
        }
    }
    const auto channel = [&](unsigned index) -> std::uint8_t {
        const int sun = gp::scenery_style::ground_sun[index];
        const int shade = gp::scenery_style::ground_shade[index];
        const unsigned tint = (sun * (16 - cover) + shade * cover + 8) / 16;
        const unsigned base = (colour >> (24U - index * 8U)) & 255U;
        return static_cast<std::uint8_t>(std::min(255U, (base * tint + 128U) >> 8U));
    };
    return pack_rgba(channel(0), channel(1), channel(2));
}

std::uint32_t ground_corner_tint(std::uint64_t id, std::size_t index, int gx, int gz) {
    if (!natural_ground(surface_kind(id))) return terrain_tint(id, index);
    const int width = board.content->definition.width;
    const int height = board.content->definition.height;
    unsigned red = 0U, green = 0U, blue = 0U, count = 0U;
    for (int z = gz - 1; z <= gz; ++z) {
        for (int x = gx - 1; x <= gx; ++x) {
            if (x < 0 || z < 0 || x >= width || z >= height) continue;
            const auto neighbour = static_cast<std::size_t>(z * width + x);
            const auto terrain = public_terrain(neighbour);
            if (!natural_ground(surface_kind(terrain))) continue;
            const auto colour = terrain_tint(terrain, neighbour);
            red += (colour >> 24U) & 255U;
            green += (colour >> 16U) & 255U;
            blue += (colour >> 8U) & 255U;
            ++count;
        }
    }
    // Shared corners give neighbouring natural surfaces the same colour.
    // Roads, water and masonry retain their deliberate tactical boundaries.
    return count == 0U ? terrain_tint(id, index) : pack_rgba(red / count, green / count, blue / count);
}

std::uint64_t surrounding_terrain_at(int x, int z);

std::uint32_t darken(std::uint32_t colour, std::uint8_t numerator);

std::uint32_t water_corner_colour(std::uint32_t base, int gx, int gz) {
    const auto& map = *board.content;
    const int width = map.definition.width, height = map.definition.height;
    const auto& surroundings = map.surroundings;
    const int depth = surroundings.mode == pr::MapSurroundingMode::none ||
        surroundings.mode == pr::MapSurroundingMode::solid ? 0 : std::min<int>(8, surroundings.depth);
    unsigned land = 0;
    for (int z = gz - 1; z <= gz; ++z) {
        for (int x = gx - 1; x <= gx; ++x) {
            if (x < -depth || z < -depth || x >= width + depth || z >= height + depth) continue;
            const auto id = x >= 0 && z >= 0 && x < width && z < height
                ? river_surface_id(z * width + x) : surrounding_terrain_at(x, z);
            land += terrain_kind(id) != 0U;
        }
    }
    // Open water is deeper blue. A bank shared by two land and two water
    // cells picks up the greener, brighter shallow-water tint.
    return pack_rgba(std::min<unsigned>(255U, ((base >> 24U) * (190U + land * 18U)) >> 8U),
        std::min<unsigned>(255U, (((base >> 16U) & 255U) * (218U + land * 22U)) >> 8U),
        std::min<unsigned>(255U, (((base >> 8U) & 255U) * (242U + land * 6U)) >> 8U));
}

void build_cell_vertices() {
    board.water_quads.clear();
    board.water_s = board.water_t = 0;
    const auto width = board.content->definition.width;
    const auto height = board.content->definition.height;
    const fm_vec3_t up = {{0.0F, 1.0F, 0.0F}};
    const std::uint16_t normal = t3d_vert_pack_normal(&up);
    const auto cell_count = board.content->terrain.size();
    std::size_t page_count = 0;
    const std::uint16_t* slots = nullptr;
    int tile_side = grandleon_surface_page_height;
    board.water_batch = 0;
    board.water_axis = 0;
    for (const auto& previous : board.ground_batches) {
        if (previous.image != board.terrain) sprite_free(previous.image);
    }
    board.ground_batches.clear();
    board.ground_batches.push_back({board.terrain, cell_count});
    const auto& sight = board.game.snapshot().player_sight;
    if (!sight.empty()) {
        board.ground_batches.front().end -= std::count(sight.begin(), sight.end(), sim::SightTile::unseen);
    }
    for (const auto& bake : grandleon_surface_bakes) {
        // Baked ground includes private neighbouring cells. Sight uses the
        // same terrain atlas, shaded from the cells the player knows.
        if (!sight.empty()) break;
        if (bake.map != board.content->map_id || bake.cells != cell_count) continue;
        slots = bake.slots;
        page_count = bake.pages;
        tile_side = bake.tile_side;
        if (bake.water_page >= 0) {
            board.water_batch = static_cast<std::size_t>(bake.water_page) + 1U;
            board.water_axis = bake.water_axis;
        }
        board.ground_batches[0].end = 0;
        for (std::size_t index = 0; index < page_count; ++index) {
            auto* image = sprite_load(bake.paths[index]);
            assertf(image, "Missing authored ground texture page");
            board.ground_batches.push_back({image, 0});
        }
        break;
    }
    const unsigned columns = grandleon_surface_page_width / tile_side;
    const unsigned page_rows = grandleon_surface_page_height / tile_side;
    const unsigned atlas_slots = columns * page_rows;
    const auto page_of = [atlas_slots](unsigned slot) -> unsigned {
        return slot ? 1U + (slot - 1U) / atlas_slots : 0U;
    };
    if (slots) {
        for (std::size_t index = 0; index < cell_count; ++index) {
            ++board.ground_batches[page_of(slots[index])].end;
        }
    }
    // Keep the original arena and gather each texture's quads into one range.
    std::vector<std::size_t> next_cell(page_count + 1U);
    for (std::size_t index = 1; index <= page_count; ++index) {
        next_cell[index] = board.ground_batches[index - 1U].end;
        board.ground_batches[index].end += next_cell[index];
    }
    for (std::size_t index = 0; index < board.content->terrain.size(); ++index) {
        if (!sight.empty() && sight[index] == sim::SightTile::unseen) continue;
        const std::int16_t x = static_cast<std::int16_t>(index % width);
        const std::int16_t z = static_cast<std::int16_t>(index / width);
        const std::int16_t cx = world_x(x, width);
        const std::int16_t cz = world_z(z, height);
        const auto surface = river_surface_id(index);
        const std::int16_t lift = terrain_lift(surface);
        std::int16_t s0 = 0;
        std::int16_t t0 = 0;
        std::int16_t s1 = 0;
        std::int16_t t1 = 0;
        const unsigned slot = slots ? slots[index] : 0U;
        const unsigned batch = page_of(slot);
        auto& group_bounds = board.ground_batches[batch];
        group_bounds.min[0] = std::min<std::int16_t>(group_bounds.min[0], static_cast<std::int16_t>(cx - kHalfCell - 4));
        group_bounds.max[0] = std::max<std::int16_t>(group_bounds.max[0], static_cast<std::int16_t>(cx + kHalfCell + 4));
        group_bounds.min[1] = std::min<std::int16_t>(group_bounds.min[1], static_cast<std::int16_t>(lift - 4));
        group_bounds.max[1] = std::max<std::int16_t>(group_bounds.max[1], static_cast<std::int16_t>(lift + 12));
        group_bounds.min[2] = std::min<std::int16_t>(group_bounds.min[2], static_cast<std::int16_t>(cz - kHalfCell - 4));
        group_bounds.max[2] = std::max<std::int16_t>(group_bounds.max[2], static_cast<std::int16_t>(cz + kHalfCell + 4));
        if (board.water_batch != 0U && batch == board.water_batch) {
            // Dedicated 32x32 seamless water sprite repeats infinitely.
            s0 = 0;
            t0 = 0;
            s1 = static_cast<std::int16_t>(32 << 5);
            t1 = static_cast<std::int16_t>(32 << 5);
        } else {
            const int baked_slot = slot ? static_cast<int>((slot - 1U) % atlas_slots) : -1;
            terrain_uv(surface, index, s0, t0, s1, t1, baked_slot, tile_side);
        }
        const auto tint = [&](int gx, int gz) {
            if (!sight.empty()) {
                const auto colour = terrain_tint(surface, index);
                return sight[index] == sim::SightTile::remembered ? darken(colour, 126U) : colour;
            }
            const auto base = slot ? pack_rgba(225, 225, 225) : ground_corner_tint(surface, index, gx, gz);
            const auto painted = paint_ground_corner(base, gx, gz);
            return terrain_kind(surface) == 0U ? water_corner_colour(painted, gx, gz) : painted;
        };
        const auto draw_index = next_cell[batch]++;
        const std::size_t first = draw_index * kCellVertexCount;
        if (sight.empty() && terrain_kind(surface) == 0U && !(board.water_batch != 0U && batch == board.water_batch))
            board.water_quads.push_back(static_cast<std::uint16_t>(draw_index));
        // Compute subtle per-corner slope normals from neighbouring elevation
        // tiers so directional sun and flickering beacons sculpt terrain ridges
        // and riverbanks smoothly via Gouraud shading without cracking seams.
        const auto cell_lift_clamped = [&](int nx, int nz) -> int {
            if (nx < 0 || nz < 0 || nx >= width || nz >= height) return lift;
            return terrain_lift(river_surface_id(static_cast<std::size_t>(nz * width + nx)));
        };
        const auto corner_normal = [&](int gx, int gz) -> std::uint16_t {
            if (terrain_kind(surface) == 0U) return normal;
            const int l00 = cell_lift_clamped(gx - 1, gz - 1);
            const int l10 = cell_lift_clamped(gx, gz - 1);
            const int l01 = cell_lift_clamped(gx - 1, gz);
            const int l11 = cell_lift_clamped(gx, gz);
            const float dhx = static_cast<float>((l10 + l11) - (l00 + l01)) * 0.5F;
            const float dhz = static_cast<float>((l01 + l11) - (l00 + l10)) * 0.5F;
            const int micro = static_cast<int>(((static_cast<unsigned>(gx) * 37U + static_cast<unsigned>(gz) * 73U) & 7U)) - 3;
            const float nx = -dhx * 0.015F + static_cast<float>(micro) * 0.016F;
            const float nz = -dhz * 0.015F - static_cast<float>(micro) * 0.012F;
            const float ny = 1.0F;
            const float inv = 1.0F / std::sqrt(nx * nx + ny * ny + nz * nz);
            const fm_vec3_t n = {{nx * inv, ny * inv, nz * inv}};
            return t3d_vert_pack_normal(&n);
        };
        set_vertex(board.cells, first + 2U, cx - kHalfCell, lift, cz - kHalfCell, tint(x, z), s0, t0, corner_normal(x, z));
        set_vertex(board.cells, first + 0U, cx + kHalfCell, lift, cz - kHalfCell, tint(x + 1, z), s1, t0, corner_normal(x + 1, z));
        set_vertex(board.cells, first + 1U, cx + kHalfCell, lift, cz + kHalfCell, tint(x + 1, z + 1), s1, t1, corner_normal(x + 1, z + 1));
        set_vertex(board.cells, first + 3U, cx - kHalfCell, lift, cz + kHalfCell, tint(x, z + 1), s0, t1, corner_normal(x, z + 1));
    }
}

std::uint32_t environment_hash(std::int16_t x, std::int16_t z) {
    const std::uint32_t seed = static_cast<std::uint32_t>(
        board.content->map_id ^ (board.content->map_id >> 32U)
    );
    std::uint32_t value = seed ^ static_cast<std::uint16_t>(x);
    value = value * 0x9E3779B1U + static_cast<std::uint16_t>(z);
    value ^= value >> 16U;
    value *= 0x85EBCA6BU;
    value ^= value >> 13U;
    return value;
}

std::uint32_t environment_colour(
    std::uint64_t edge_terrain,
    std::int16_t x,
    std::int16_t z,
    int distance
) {
    const auto& base = gp::scenery_style::ground[terrain_kind(edge_terrain)];
    int colour[3] = {base[0], base[1], base[2]};
    if (board.content->surroundings.mode == pr::MapSurroundingMode::automatic && distance > 0) {
        int totals[3] = {};
        const int width = board.content->definition.width;
        const int height = board.content->definition.height;
        for (int dz = -1; dz <= 1; ++dz) {
            for (int dx = -1; dx <= 1; ++dx) {
                const int sx = std::clamp<int>(x + dx, 0, width - 1);
                const int sz = std::clamp<int>(z + dz, 0, height - 1);
                const auto kind = terrain_kind(public_terrain(sz * width + sx));
                for (int channel = 0; channel < 3; ++channel) totals[channel] += gp::scenery_style::ground[kind][channel];
            }
        }
        // Blend smoothly from exact perimeter colour at distance 1 toward broad
        // countryside average further out so edge tiles never form a harsh square seam.
        const int blend_w = std::min(4, distance);
        for (int channel = 0; channel < 3; ++channel) {
            const int avg = totals[channel] / 9;
            colour[channel] = (colour[channel] * (4 - blend_w) + avg * blend_w + 2) / 4;
        }
    }
    const int variation = static_cast<int>(environment_hash(x, z) % 5U) - 2;
    // Fade smoothly from 100% along the shared playable perimeter so the
    // surrounding countryside flows organically out of the battlefield.
    const int percent = std::max(60, 100 - std::max(0, distance) * 5);
    return pack_rgba(
        static_cast<std::uint8_t>(std::clamp(colour[0] * percent / 100 + variation, 0, 255)),
        static_cast<std::uint8_t>(std::clamp(colour[1] * percent / 100 + variation, 0, 255)),
        static_cast<std::uint8_t>(std::clamp(colour[2] * percent / 100 + variation, 0, 255))
    );
}

std::uint64_t surrounding_terrain_at(int x, int z) {
    const int width = board.content->definition.width;
    const int height = board.content->definition.height;
    const auto& surroundings = board.content->surroundings;
    if (surroundings.mode == pr::MapSurroundingMode::manual ||
        surroundings.mode == pr::MapSurroundingMode::fill ||
        surroundings.mode == pr::MapSurroundingMode::blend) {
        const std::size_t index = gp::surrounding_index(
            x, z, width, height, surroundings.depth
        );
        assert(index < surroundings.terrain.size());
        return surroundings.terrain[index];
    }
    const int nearest_x = std::clamp(x, 0, width - 1);
    const int nearest_z = std::clamp(z, 0, height - 1);
    return public_terrain(static_cast<std::size_t>(
        nearest_z * width + nearest_x
    ));
}

struct ApronDrawBatch {
    std::array<std::int16_t, 3> low;
    std::array<std::int16_t, 3> high;
    std::size_t begin;
    std::size_t end;
    bool visible;
};
constexpr auto kMaxApronDrawBatches =
    (grandleon_project_max_apron_cells + kBatchCells - 1U) / kBatchCells + 1U;
std::array<ApronDrawBatch, kMaxApronDrawBatches> apron_draw_batches{};
std::size_t apron_draw_batch_count = 0;
std::size_t apron_land_batch_count = 0;
std::array<float, 10> apron_view{};
bool apron_view_valid = false;

void add_apron_draw_batches(std::size_t begin, std::size_t end) {
    // Keep the original Tiny3D batch boundaries for each material range.
    for (; begin < end; begin += kBatchCells) {
        auto& chunk = apron_draw_batches[apron_draw_batch_count++];
        chunk.begin = begin;
        chunk.end = std::min(begin + kBatchCells, end);
        const auto* first = t3d_vertbuffer_get_pos(board.apron, begin * 4U);
        for (unsigned axis = 0; axis < 3U; ++axis) chunk.low[axis] = chunk.high[axis] = first[axis];
        for (std::size_t vertex = begin * 4U + 1U; vertex < chunk.end * 4U; ++vertex) {
            const auto* position = t3d_vertbuffer_get_pos(board.apron, vertex);
            for (unsigned axis = 0; axis < 3U; ++axis) {
                chunk.low[axis] = std::min(chunk.low[axis], position[axis]);
                chunk.high[axis] = std::max(chunk.high[axis], position[axis]);
            }
        }
        chunk.visible = true;
    }
}

void build_environment_vertices() {
    apron_draw_batch_count = 0;
    apron_land_batch_count = 0;
    apron_view_valid = false;
    const auto width = board.content->definition.width;
    const auto height = board.content->definition.height;
    const fm_vec3_t up = {{0.0F, 1.0F, 0.0F}};
    const std::uint16_t normal = t3d_vert_pack_normal(&up);
    constexpr std::int16_t far_cells = 18;
    const std::int16_t ground_x0 = world_x(-far_cells, width) - kHalfCell;
    const std::int16_t ground_x1 = world_x(width + far_cells - 1, width) + kHalfCell;
    const std::int16_t ground_z0 = world_z(-far_cells, height) - kHalfCell;
    const std::int16_t ground_z1 = world_z(height + far_cells - 1, height) + kHalfCell;
    const auto& surroundings = board.content->surroundings;
    const std::uint32_t distant = board.game.sight() ? pack_rgba(12U, 19U, 28U)
        : surroundings.mode == pr::MapSurroundingMode::solid
        ? pack_rgba(
            static_cast<std::uint8_t>((surroundings.colour >> 16U) & 0xFFU),
            static_cast<std::uint8_t>((surroundings.colour >> 8U) & 0xFFU),
            static_cast<std::uint8_t>(surroundings.colour & 0xFFU)
        )
        : environment_colour(surrounding_terrain_at(-1, -1), -1, -1, 14);
    set_vertex(board.ground, 0U, ground_x0, -9, ground_z0, distant, 0, 0, normal);
    set_vertex(board.ground, 1U, ground_x1, -9, ground_z0, distant, 0, 0, normal);
    set_vertex(board.ground, 2U, ground_x1, -9, ground_z1, distant, 0, 0, normal);
    set_vertex(board.ground, 3U, ground_x0, -9, ground_z1, distant, 0, 0, normal);

    board.apron_cell_count = 0U;
    board.apron_land_count = 0U;
    const int apron = std::min<int>(8, surroundings.depth);
    if (board.game.sight() || surroundings.mode == pr::MapSurroundingMode::none ||
        surroundings.mode == pr::MapSurroundingMode::solid) {
        return;
    }
    if (surroundings.mode == pr::MapSurroundingMode::manual ||
        surroundings.mode == pr::MapSurroundingMode::fill ||
        surroundings.mode == pr::MapSurroundingMode::blend) {
        assertf(
            surroundings.terrain.size() ==
                gp::expected_surrounding_cells(width, height, apron),
            "Packaged surroundings perimeter is incomplete"
        );
    } else {
        assertf(
            surroundings.mode == pr::MapSurroundingMode::automatic,
            "Unsupported packaged surroundings mode"
        );
        assertf(surroundings.terrain.empty(),
            "Automatic surroundings must not materialize terrain");
    }
    const bool use_flowing_water = board.water_batch != 0U;
    const unsigned passes = use_flowing_water ? 2U : 1U;
    for (unsigned pass = 0U; pass < passes; ++pass) {
        const bool water_pass = pass == 1U;
        if (water_pass) board.apron_land_count = board.apron_cell_count;
        for (int z = -apron; z < static_cast<int>(height) + apron; ++z) {
            for (int x = -apron; x < static_cast<int>(width) + apron; ++x) {
                if (x >= 0 && x < width && z >= 0 && z < height) continue;
                const std::uint64_t edge_terrain = surrounding_terrain_at(x, z);
                const bool is_water = terrain_kind(edge_terrain) == 0U;
                if (use_flowing_water && is_water != water_pass) continue;
                assert(board.apron_cell_count < grandleon_project_max_apron_cells);
                const std::int16_t cx = world_x(static_cast<std::int16_t>(x), width);
                const std::int16_t cz = world_z(static_cast<std::int16_t>(z), height);
                constexpr std::int16_t apron_half = kCell / 2;
                const std::int16_t floor = terrain_lift(edge_terrain);
                const auto tint = [&](int gx, int gz) {
                    const int vdx = gx < 0 ? -gx : (gx > width ? gx - width : 0);
                    const int vdz = gz < 0 ? -gz : (gz > height ? gz - height : 0);
                    const int vdist = std::max(vdx, vdz);
                    if (water_pass) {
                        const int percent = std::max(60, 100 - vdist * 5);
                        const auto shade = static_cast<std::uint8_t>(225 * percent / 100);
                        return water_corner_colour(paint_ground_corner(pack_rgba(shade, shade, shade), gx, gz), gx, gz);
                    }
                    const auto base = vdist == 0
                        ? terrain_tint(edge_terrain,
                            static_cast<std::size_t>(std::clamp(gz, 0, height - 1) * width + std::clamp(gx, 0, width - 1)))
                        : environment_colour(edge_terrain, static_cast<std::int16_t>(gx), static_cast<std::int16_t>(gz), vdist);
                    const auto painted = paint_ground_corner(base, gx, gz);
                    return is_water ? water_corner_colour(painted, gx, gz) : painted;
                };
                std::int16_t s0, t0, s1, t1;
                if (water_pass) {
                    s0 = 0;
                    t0 = 0;
                    s1 = static_cast<std::int16_t>(32 << 5);
                    t1 = static_cast<std::int16_t>(32 << 5);
                } else {
                    terrain_uv(edge_terrain, static_cast<std::size_t>((z + apron) * (width + 2 * apron) + x + apron), s0, t0, s1, t1);
                }
                const std::size_t first = board.apron_cell_count * 4U;
                if (is_water && !water_pass)
                    board.water_quads.push_back(static_cast<std::uint16_t>(0x8000U | board.apron_cell_count));
                set_vertex(board.apron, first + 2U, cx - apron_half, floor,
                    cz - apron_half, tint(x, z), s0, t0, normal);
                set_vertex(board.apron, first + 0U, cx + apron_half, floor,
                    cz - apron_half, tint(x + 1, z), s1, t0, normal);
                set_vertex(board.apron, first + 1U, cx + apron_half, floor,
                    cz + apron_half, tint(x + 1, z + 1), s1, t1, normal);
                set_vertex(board.apron, first + 3U, cx - apron_half, floor,
                    cz + apron_half, tint(x, z + 1), s0, t1, normal);
                ++board.apron_cell_count;
            }
        }
    }
    if (!use_flowing_water) board.apron_land_count = board.apron_cell_count;
    add_apron_draw_batches(0, board.apron_land_count);
    apron_land_batch_count = apron_draw_batch_count;
    add_apron_draw_batches(board.apron_land_count, board.apron_cell_count);
}

std::uint32_t darken(std::uint32_t colour, std::uint8_t numerator) {
    const auto channel = [numerator](std::uint32_t value) {
        return static_cast<std::uint8_t>((value * numerator) / 255U);
    };
    return pack_rgba(
        channel((colour >> 24U) & 0xFFU),
        channel((colour >> 16U) & 0xFFU),
        channel((colour >> 8U) & 0xFFU)
    );
}

void append_elevation_face(
    std::int16_t x0,
    std::int16_t z0,
    std::int16_t x1,
    std::int16_t z1,
    std::int16_t bottom,
    std::int16_t top,
    std::uint32_t colour,
    const fm_vec3_t& normal
) {
    assert(board.elevation_vertex_count + 4U <= board.elevation_capacity);
    const std::uint16_t packed_normal = t3d_vert_pack_normal(&normal);
    const std::size_t first = board.elevation_vertex_count;
    const int rise = std::max(1, static_cast<int>(top) - static_cast<int>(bottom));
    const bool subtle_step = rise <= 4;
    // Map cliff height across cliff_rock.sprite: subtle curb steps sample the
    // light top course without casting a harsh dark line across paved courtyards.
    const std::int16_t v_span = static_cast<std::int16_t>((subtle_step ? 7 : 31) << 5);
    const std::uint8_t low_a = subtle_step ? 228U : 148U;
    const std::uint8_t low_b = subtle_step ? 234U : 160U;
    const std::uint8_t high_a = subtle_step ? 250U : 240U;
    const std::uint8_t high_b = subtle_step ? 246U : 230U;
    set_vertex(board.elevation, first + 2U, x0, bottom, z0, darken(colour, low_a), 0, v_span, packed_normal);
    set_vertex(board.elevation, first + 0U, x1, bottom, z1, darken(colour, low_b), 31 << 5, v_span, packed_normal);
    set_vertex(board.elevation, first + 1U, x1, top, z1, darken(colour, high_a), 31 << 5, 0, packed_normal);
    set_vertex(board.elevation, first + 3U, x0, top, z0, darken(colour, high_b), 0, 0, packed_normal);
    board.elevation_vertex_count += 4U;
}

std::int16_t lift_at(int x, int y) {
    const int width = board.content->definition.width;
    const int height = board.content->definition.height;
    if (x < 0 || y < 0 || x >= width || y >= height) {
        if (board.game.sight()) return 0;
        const auto mode = board.content->surroundings.mode;
        if (mode == pr::MapSurroundingMode::none || mode == pr::MapSurroundingMode::solid) {
            return 0;
        }
        return terrain_lift(surrounding_terrain_at(x, y));
    }
    return terrain_lift(river_surface_id(static_cast<std::size_t>(y * width + x)));
}

void build_elevation_vertices() {
    board.elevation_vertex_count = 0;
    const int width = board.content->definition.width;
    const int height = board.content->definition.height;
    std::size_t required = 0U;
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            const auto top = lift_at(x, y);
            required += 4U * ((top > lift_at(x - 1, y)) + (top > lift_at(x + 1, y)) +
                              (top > lift_at(x, y - 1)) + (top > lift_at(x, y + 1)));
        }
    }
    if (required > board.elevation_capacity) {
        if (board.elevation) free_uncached(board.elevation);
        board.elevation = static_cast<T3DVertPacked*>(malloc_uncached(required / 2U * sizeof(T3DVertPacked)));
        assertf(board.elevation, "Elevation vertex allocation failed");
        board.elevation_capacity = required;
    }
    // Emit all 4 outward-wound cliff sides so elevated hills, banks, and terraces
    // read solidly from every camera yaw and angle.
    const fm_vec3_t left = {{-0.94F, 0.35F, 0.0F}};
    const fm_vec3_t right = {{0.94F, 0.35F, 0.0F}};
    const fm_vec3_t front = {{0.0F, 0.35F, 0.94F}};
    const fm_vec3_t back = {{0.0F, 0.35F, -0.94F}};
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            const std::size_t index = static_cast<std::size_t>(y * width + x);
            const std::int16_t top = lift_at(x, y);
            const std::int16_t cx = world_x(static_cast<std::int16_t>(x), width);
            const std::int16_t cz = world_z(static_cast<std::int16_t>(y), height);
            const auto tint = terrain_tint(public_terrain(index), index);
            const auto& sight = board.game.snapshot().player_sight;
            const auto colour = !sight.empty() && sight[index] == sim::SightTile::remembered
                ? darken(tint, 126U) : tint;
            const std::int16_t left_bottom = lift_at(x - 1, y);
            if (top > left_bottom) {
                append_elevation_face(
                    cx - kHalfCell, cz - kHalfCell,
                    cx - kHalfCell, cz + kHalfCell,
                    left_bottom, top, colour, left
                );
            }
            const std::int16_t right_bottom = lift_at(x + 1, y);
            if (top > right_bottom) {
                append_elevation_face(
                    cx + kHalfCell, cz + kHalfCell,
                    cx + kHalfCell, cz - kHalfCell,
                    right_bottom, top, colour, right
                );
            }
            const std::int16_t front_bottom = lift_at(x, y + 1);
            if (top > front_bottom) {
                append_elevation_face(
                    cx - kHalfCell, cz + kHalfCell,
                    cx + kHalfCell, cz + kHalfCell,
                    front_bottom, top, colour, front
                );
            }
            const std::int16_t back_bottom = lift_at(x, y - 1);
            if (top > back_bottom) {
                append_elevation_face(
                    cx + kHalfCell, cz - kHalfCell,
                    cx - kHalfCell, cz - kHalfCell,
                    back_bottom, top, colour, back
                );
            }
        }
    }
}

enum class TerrainFormShape : std::uint8_t {
    tapered,
    dune,
    rock,
    // All shapes from leaves onward share the double-sided leaf index stream.
    leaves,
    reed,
    grain,
};

void append_terrain_form(
    std::int16_t cx,
    std::int16_t floor,
    std::int16_t cz,
    std::int16_t half,
    std::int16_t height,
    std::uint32_t colour,
    TerrainFormShape shape
) {
    const std::size_t cap = board.has_expansion_pak ? kMaxTerrainForms : kBaseTerrainForms;
    if (board.terrain_form_count >= cap) return;
    const std::size_t first = board.terrain_form_count * kTerrainFormVertexCount;
    const auto pack_dir = [](float nx, float ny, float nz) {
        const float len = std::max(0.001F, std::sqrt(nx * nx + ny * ny + nz * nz));
        const fm_vec3_t n = {{nx / len, ny / len, nz / len}};
        return t3d_vert_pack_normal(&n);
    };
    const std::uint16_t up_norm = pack_dir(0.0F, 1.0F, 0.0F);
    const std::uint32_t lower = darken(colour, 178U);
    const std::int16_t top_half = std::max<std::int16_t>(1, half / 2);
    constexpr std::int16_t u0 = 0;
    constexpr std::int16_t u1 = 31 << 5;
    if (shape == TerrainFormShape::leaves || shape == TerrainFormShape::reed || shape == TerrainFormShape::grain) {
        // Each double-sided quad is a diamond split along the leaf's midrib.
        // The shoulder height distinguishes a full leaf from an ear of grain.
        const bool leafy = shape == TerrainFormShape::leaves;
        const bool grain = shape == TerrainFormShape::grain;
        const int spread = leafy ? half + half / 2 : half * 2;
        const int blade = leafy ? half : grain ? half + 1 : 2;
        const int turn = environment_hash(cx, cz) & 1U ? -1 : 1;
        const auto leaf = [&](int root, int side, int tip, int opposite,
                              int dx, int dz, int wx, int wz, int h) {
            const int shoulder = grain ? h * 3 / 4 : h / 2;
            const int mx = dx * shoulder / h, mz = dz * shoulder / h;
            set_vertex(board.terrain_forms, first + root, cx - dx / 4, floor, cz - dz / 4,
                darken(colour, 123U), 16 << 5, u1, up_norm);
            set_vertex(board.terrain_forms, first + side, cx + mx - wx, floor + shoulder,
                cz + mz - wz, darken(colour, 181U), u0, 15 << 5, up_norm);
            set_vertex(board.terrain_forms, first + tip, cx + dx, floor + h, cz + dz,
                grain ? pack_rgba(249, 213, 113) : colour, 16 << 5, u0, up_norm);
            set_vertex(board.terrain_forms, first + opposite, cx + mx + wx, floor + shoulder + h / 8,
                cz + mz + wz, grain ? colour : pack_rgba(
                    std::min<std::uint32_t>(255U, (colour >> 24) + 28U),
                    std::min<std::uint32_t>(255U, ((colour >> 16) & 255U) + 23U),
                    (colour >> 8) & 255U), u1, 15 << 5, up_norm);
        };
        leaf(0, 1, 4, 5, turn * spread, -spread / 3, blade / 2, blade, height);
        leaf(2, 3, 6, 7, -turn * spread, spread / 2, blade, blade / 2, height * 4 / 5);
    } else if (shape == TerrainFormShape::dune) {
        // Long windward slope, short slip face and a broken ridge line.
        const int length = half + static_cast<int>(environment_hash(cx, cz) % 4U);
        const auto ridge = [&](unsigned v, int x, int z, int y, unsigned light, int u, int t) {
            set_vertex(board.terrain_forms, first + v, cx + x, floor + y, cz + z,
                darken(colour, light), u, t, up_norm);
        };
        ridge(0, -length, -half / 3, 0, 213, u0, u1);
        ridge(1, -length / 4, -half, 0, 226, u1, u1);
        ridge(2, length + 2, half / 3, 0, 202, u1, u1);
        ridge(3, length / 6, half, 0, 193, u0, u1);
        ridge(4, -length + 2, -half / 4, 1, 243, u0, u0);
        ridge(5, -length / 4, 0, height, 255, u1, u0);
        ridge(6, length - 2, half / 3, 1, 239, u1, u0);
        ridge(7, length / 8, half / 2, height - 1, 222, u0, u0);
    } else if (shape == TerrainFormShape::rock) {
        const auto roll = environment_hash(cx, cz);
        const std::int16_t depth = half * (80 + static_cast<int>(roll % 21U)) / 100;
        const std::int16_t lean = static_cast<std::int16_t>((roll >> 7U) % 5U) - 2;
        const auto point = [&](std::size_t vertex, int x, int y, int z, std::uint32_t shade,
                               std::int16_t u, std::int16_t v) {
            const float ny = y > 0 ? 1.15F : 0.35F;
            set_vertex(board.terrain_forms, first + vertex, cx + x, floor + y,
                cz + z, shade, u, v, pack_dir(static_cast<float>(x), ny * half, static_cast<float>(z)));
        };
        point(0U, -half, 0, -depth, lower, u0, u1);
        point(1U, half, 0, -depth, darken(colour, 165U), u1, u1);
        point(2U, half, 0, depth, lower, u0, u1);
        point(3U, -half, 0, depth, darken(colour, 205U), u1, u1);
        point(4U, -half / 2 + lean, height * 4 / 5, -depth / 3, colour, u0, u0);
        point(5U, half / 3 + lean, height * 3 / 5, -depth / 2, darken(colour, 200U), u1, u0);
        point(6U, half / 2, height * 2 / 3, depth / 3, darken(colour, 215U), u0, u0);
        point(7U, -half / 3, height, depth / 2, colour, u1, u0);
    } else {
        set_vertex(board.terrain_forms, first + 0U, cx - half, floor, cz - half, lower, u0, u1, pack_dir(-1.0F, 0.4F, -1.0F));
        set_vertex(board.terrain_forms, first + 1U, cx + half, floor, cz - half, lower, u1, u1, pack_dir(1.0F, 0.4F, -1.0F));
        set_vertex(board.terrain_forms, first + 2U, cx + half, floor, cz + half, lower, u0, u1, pack_dir(1.0F, 0.4F, 1.0F));
        set_vertex(board.terrain_forms, first + 3U, cx - half, floor, cz + half, lower, u1, u1, pack_dir(-1.0F, 0.4F, 1.0F));
        set_vertex(board.terrain_forms, first + 4U, cx - top_half, floor + height, cz - top_half, colour, u0, u0, pack_dir(-0.5F, 1.0F, -0.5F));
        set_vertex(board.terrain_forms, first + 5U, cx + top_half, floor + height, cz - top_half, colour, u1, u0, pack_dir(0.5F, 1.0F, -0.5F));
        set_vertex(board.terrain_forms, first + 6U, cx + top_half, floor + height, cz + top_half, colour, u0, u0, pack_dir(0.5F, 1.0F, 0.5F));
        set_vertex(board.terrain_forms, first + 7U, cx - top_half, floor + height, cz + top_half, colour, u1, u0, pack_dir(-0.5F, 1.0F, 0.5F));
    }
    board.terrain_form_shapes[board.terrain_form_count] =
        static_cast<std::uint8_t>(shape);
    ++board.terrain_form_count;
}

int settlement_model(std::uint64_t id);

struct ScenerySampler {
    std::size_t count{};
    std::size_t capacity{};
    std::size_t candidate{};
    std::size_t slot{};

    bool take() {
        if (slot == capacity) return false;
        // Pick one candidate per equal-sized section of the board scan. The
        // jitter keeps regular grids of forest or rock from forming stripes.
        const std::size_t begin = slot * count / capacity;
        const std::size_t end = (slot + 1U) * count / capacity;
        const auto hash = environment_hash(static_cast<std::int16_t>(slot), 719);
        if (candidate++ != begin + hash % (end - begin)) return false;
        ++slot;
        return true;
    }
};

template <std::size_t groups, typename Visit, typename Append>
void populate_scenery(std::size_t capacity, Visit visit, Append append,
                      void (*prepare)(std::size_t) = nullptr) {
    std::array<ScenerySampler, groups> samples{};
    visit([&](std::size_t group, auto...) { ++samples[group].count; });
    const auto limit = capacity;
    for (auto& sample : samples) {
        sample.capacity = std::min(capacity, sample.count);
        capacity -= sample.capacity;
    }
    if (prepare) prepare(limit - capacity);
    visit([&](std::size_t group, auto... shape) {
        if (samples[group].take()) append(shape...);
    });
}

template <typename Add>
void visit_terrain_forms(Add emit) {
    const auto width = board.content->definition.width;
    const auto height = board.content->definition.height;
    for (std::size_t index = 0; index < board.content->terrain.size(); ++index) {
        const auto id = public_terrain(index);
        if (id == 0U) continue;
        if (settlement_model(id) >= 0 || river_crossing_axis(index) ||
            id == grandleon::core::stable_content_id_v1("mountain_castle_wall")) continue;
        const std::uint8_t kind = terrain_kind(id);
        const auto x = static_cast<std::int16_t>(index % width);
        const auto z = static_cast<std::int16_t>(index / width);
        const std::uint32_t roll = environment_hash(x, z);
        const std::uint32_t divisor =
            (kind == 3U || kind == 7U || kind == 10U || kind == 11U) ? 1U : 3U;
        if (roll % divisor != 0U) continue;
        const std::int16_t cx = static_cast<std::int16_t>(
            world_x(x, width) + ((roll & 1U) ? 13 : -13)
        );
        const std::int16_t cz = static_cast<std::int16_t>(
            world_z(z, height) + ((roll & 2U) ? 11 : -11)
        );
        const std::int16_t floor = terrain_lift(id);
        std::size_t group = 0U;
        const auto add = [&](auto... shape) {
            emit(group, shape...);
            group = 1U;
        };
        switch (kind) {
        case 0U: // water reeds
            add(cx, floor, cz, 3, 13, pack_rgba(73U, 130U, 92U), TerrainFormShape::reed);
            break;
        case 1U: // road edge stones
            add(cx, floor, cz, 6, 6, pack_rgba(143U, 127U, 102U), TerrainFormShape::rock);
            break;
        case 2U: // forest undergrowth
            add(cx, floor, cz, 12, 14, pack_rgba(73U, 126U, 58U), TerrainFormShape::leaves);
            add(cx + 9, floor, cz - 7, 7, 9, pack_rgba(98U, 137U, 64U), TerrainFormShape::leaves);
            break;
        case 3U: // mountain outcrops
            add(world_x(x, width) - 4, floor, world_z(z, height),
                19, 33 + static_cast<int>((roll >> 5U) % 10U),
                pack_rgba(120U, 137U, 142U), TerrainFormShape::rock);
            add(world_x(x, width) + 14, floor, world_z(z, height) - 12,
                10, 17 + static_cast<int>((roll >> 11U) % 8U),
                pack_rgba(106U, 121U, 128U), TerrainFormShape::rock);
            break;
        case 4U: // sand ridges
            add(cx, floor, cz, 13, 5, pack_rgba(234U, 196U, 123U), TerrainFormShape::dune);
            break;
        case 5U: // snow and ice
            add(cx, floor, cz, 8, 14, pack_rgba(199U, 226U, 231U), TerrainFormShape::tapered);
            break;
        case 6U: // swamp rushes
            add(cx, floor, cz, 4, 17, pack_rgba(91U, 117U, 62U), TerrainFormShape::reed);
            break;
        case 7U: // hill rocks
            add(cx, floor, cz, 11, 16, pack_rgba(126U, 139U, 112U), TerrainFormShape::rock);
            break;
        case 8U: // ruin rubble around the authored landmark
            add(cx, floor, cz, 7, 9, pack_rgba(135U, 142U, 139U), TerrainFormShape::tapered);
            break;
        case 9U: // grass shrubs
            add(cx, floor, cz, 10, 12, pack_rgba(82U, 140U, 65U), TerrainFormShape::leaves);
            if ((roll & 4U) != 0U) add(cx - 10, floor, cz + 7, 6, 8,
                pack_rgba(127U, 149U, 75U), TerrainFormShape::leaves);
            break;
        case 10U: // crop rows
            add(cx, floor, cz, 4, 17, pack_rgba(202U, 167U, 69U), TerrainFormShape::grain);
            add(cx - 9, floor, cz + 5, 3, 14, pack_rgba(181U, 143U, 55U), TerrainFormShape::grain);
            break;
        case 11U: // bamboo stalk clusters
            add(cx, floor, cz, 4, 35, pack_rgba(83U, 151U, 68U), TerrainFormShape::tapered);
            add(cx - 8, floor, cz + 6, 3, 28, pack_rgba(105U, 169U, 76U), TerrainFormShape::tapered);
            break;
        case 12U: // paved chips and kerbs
            add(cx, floor, cz, 6, 5, pack_rgba(155U, 158U, 153U), TerrainFormShape::tapered);
            break;
        default:
            break;
        }
    }
}

void build_terrain_form_vertices() {
    if (board.terrain_forms) free_uncached(board.terrain_forms);
    board.terrain_forms = nullptr;
    board.terrain_form_count = 0U;
    board.terrain_form_sway.fill(0);
    populate_scenery<2>(board.has_expansion_pak ? kMaxTerrainForms : kBaseTerrainForms,
        [](auto emit) { visit_terrain_forms(emit); }, append_terrain_form, [](std::size_t count) {
            if (!count) return;
            const auto bytes = count * (kTerrainFormVertexCount / 2U) * sizeof(T3DVertPacked);
            board.terrain_forms = static_cast<T3DVertPacked*>(malloc_uncached(bytes));
            assertf(board.terrain_forms, "Terrain form allocation failed for %u forms", static_cast<unsigned>(count));
        });
}

void append_box(
    std::int16_t cx,
    std::int16_t bottom,
    std::int16_t cz,
    std::int16_t half_x,
    std::int16_t height,
    std::int16_t half_z,
    std::uint32_t colour,
    int plank_axis = 0
) {
    if (board.landmark_vertex_count + 8U > kMaxLandmarkVertices) return;
    const auto pack_dir = [](float nx, float ny, float nz) {
        const float len = std::max(0.001F, std::sqrt(nx * nx + ny * ny + nz * nz));
        const fm_vec3_t n = {{nx / len, ny / len, nz / len}};
        return t3d_vert_pack_normal(&n);
    };
    const std::size_t first = board.landmark_vertex_count;
    const std::uint32_t lower = darken(colour, 175U);
    constexpr std::int16_t u0 = 0;
    constexpr std::int16_t u1 = 31 << 5;
    set_vertex(board.landmark, first + 0U, cx - half_x, bottom, cz - half_z, lower, u0, u1, pack_dir(-0.5F, 0.3F, -0.5F));
    set_vertex(board.landmark, first + 1U, cx + half_x, bottom, cz - half_z, lower, u1, u1, pack_dir(0.5F, 0.3F, -0.5F));
    set_vertex(board.landmark, first + 2U, cx + half_x, bottom, cz + half_z, lower, u0, u1, pack_dir(0.5F, 0.3F, 0.5F));
    set_vertex(board.landmark, first + 3U, cx - half_x, bottom, cz + half_z, lower, u1, u1, pack_dir(-0.5F, 0.3F, 0.5F));
    const auto right_u = plank_axis == 1 ? u0 : u1;
    const auto right_v = plank_axis == 1 ? u1 : u0;
    const auto back_u = plank_axis == 2 ? u0 : (plank_axis == 0 ? u0 : u1);
    const auto back_v = plank_axis == 2 ? u1 : (plank_axis == 0 ? u1 : u0);
    set_vertex(board.landmark, first + 4U, cx - half_x, bottom + height, cz - half_z, colour, u0, u0, pack_dir(-0.3F, 1.0F, -0.3F));
    set_vertex(board.landmark, first + 5U, cx + half_x, bottom + height, cz - half_z, colour, right_u, right_v, pack_dir(0.3F, 1.0F, -0.3F));
    set_vertex(board.landmark, first + 6U, cx + half_x, bottom + height, cz + half_z, colour, u1, u1, pack_dir(0.3F, 1.0F, 0.3F));
    set_vertex(board.landmark, first + 7U, cx - half_x, bottom + height, cz + half_z, colour, back_u, back_v, pack_dir(-0.3F, 1.0F, 0.3F));
    board.landmark_vertex_count += 8U;
}

int settlement_model(std::uint64_t id) {
    if (gp::scenery_style::house_family(id) >= 0) return 0;
    constexpr const char* names[] = {"mountain_village_house", "mountain_abandoned_cart", "mountain_village_well", "mountain_watchtower", "mountain_walled_garden", "mountain_town_wall"};
    for (std::size_t i=0; i<6U; ++i) if (id == grandleon::core::stable_content_id_v1(names[i])) return static_cast<int>(i);
    if (id == grandleon::core::stable_content_id_v1("paved_orchard_bell")) return 7;
    if (id == grandleon::core::stable_content_id_v1("paved_signal_beacon") ||
        id == grandleon::core::stable_content_id_v1("road_signal_beacon")) return 8;
    if (id == grandleon::core::stable_content_id_v1("ruins_watch_ruin")) return 14;
    if (id == grandleon::core::stable_content_id_v1("farmland_orchard_tree") ||
        id == grandleon::core::stable_content_id_v1("forest_orchard_tree")) return 22;
    if (id == grandleon::core::stable_content_id_v1("mountain_ancient_grove")) return 26;
    return -1;
}

void append_river_bridge(std::size_t index, int axis) {
    const int width = board.content->definition.width;
    const auto cx = world_x(static_cast<std::int16_t>(index % width), width);
    const auto cz = world_z(static_cast<std::int16_t>(index / width), board.content->definition.height);
    const auto plank = [&](int along, int across, int half_along, int half_across,
                           int bottom, int height, std::uint32_t colour) {
        append_box(cx + (axis == 1 ? along : across), bottom,
                   cz + (axis == 1 ? across : along),
                   axis == 1 ? half_along : half_across, height,
                   axis == 1 ? half_across : half_along, colour, axis);
    };
    const int top = kBridgeDeckHeight;
    // Gently arched 6-plank timber deck spanning the river channel.
    constexpr std::array<int, 6> arch_offsets{0, 2, 3, 3, 2, 0};
    for (int step = 0; step < 6; ++step) {
        const int along = -23 + step * 9;
        const int arch = arch_offsets[static_cast<std::size_t>(step)];
        const std::uint8_t shade = static_cast<std::uint8_t>(step * 5);
        plank(along, 0, 4, 11, top - 3 + arch, 3,
              pack_rgba(162U + shade, 118U + shade * 2U / 3U, 72U + shade / 3U));
    }
    // Side guard rails, corner vertical posts, and wooden pilings anchored into riverbed.
    for (int side : {-1, 1}) {
        plank(0, side * 12, 26, 1, top + 5, 3, pack_rgba(138U, 96U, 56U));
        for (int end : {-1, 1}) {
            plank(end * 23, side * 12, 2, 2, top - 1, 11, pack_rgba(116U, 78U, 44U));
            plank(end * 17, side * 10, 2, 2, -7, top + 6, pack_rgba(88U, 62U, 38U));
        }
    }
}

bool visibility_hidden(std::size_t index);

// One byte of occlusion per terrain corner, discarded after stage setup.
// Both sides of a tile boundary sample the same projected shade.
class GroundLighting {
public:
    GroundLighting(int width, int height, int apron)
        : columns_(width + 2 * apron + 1), rows_(height + 2 * apron + 1),
          left_(-(width + 2 * apron) * kHalfCell), top_(-(height + 2 * apron) * kHalfCell),
          shade_(columns_ * rows_) {}

    void cast(int cx, int cz, int height, int radius) {
        // Board sunlight comes from negative X and Z. A higher crown or
        // roof therefore projects farther toward positive X and Z.
        cx += height * 3 / 7;
        cz += height / 3;
        const int r2 = radius * radius;
        for (int z = std::max(0, (cz - radius - top_) / kCell);
             z <= std::min(rows_ - 1, (cz + radius - top_) / kCell); ++z) {
            for (int x = std::max(0, (cx - radius - left_) / kCell);
                 x <= std::min(columns_ - 1, (cx + radius - left_) / kCell); ++x) {
                const int dx = left_ + x * kCell - cx, dz = top_ + z * kCell - cz;
                const int remaining = r2 - dx * dx - dz * dz;
                if (remaining <= 0) continue;
                auto& corner = shade_[z * columns_ + x];
                corner = std::max(corner, static_cast<std::uint8_t>(88 * remaining / r2));
            }
        }
    }

    void apply(T3DVertPacked* vertices, std::size_t quads) const {
        for (std::size_t i = 0; i < quads * 4U; ++i) {
            const auto* p = t3d_vertbuffer_get_pos(vertices, i);
            const int x = (p[0] - left_) / kCell, z = (p[2] - top_) / kCell;
            const unsigned shade = shade_[z * columns_ + x];
            if (!shade) continue;
            auto& rgb = (i & 1U) ? vertices[i / 2U].rgbaB : vertices[i / 2U].rgbaA;
            // Retain cool sky fill where the direct light is obstructed.
            rgb = pack_rgba(((rgb >> 24U) * (256U - shade)) >> 8U,
                (((rgb >> 16U) & 255U) * (256U - 7U * shade / 8U)) >> 8U,
                (((rgb >> 8U) & 255U) * (256U - 5U * shade / 8U)) >> 8U);
        }
    }

    void export_cells(int width, int height, std::uint8_t* out, std::size_t cap) const {
        const int apron_x = std::max(0, (columns_ - 1 - width) / 2);
        const int apron_z = std::max(0, (rows_ - 1 - height) / 2);
        const std::size_t count = std::min<std::size_t>(cap, static_cast<std::size_t>(width * height));
        for (std::size_t cell = 0U; cell < count; ++cell) {
            const int gx = std::clamp(apron_x + static_cast<int>(cell % width), 0, columns_ - 2);
            const int gz = std::clamp(apron_z + static_cast<int>(cell / width), 0, rows_ - 2);
            const unsigned sum =
                shade_[gz * columns_ + gx] + shade_[gz * columns_ + gx + 1] +
                shade_[(gz + 1) * columns_ + gx] + shade_[(gz + 1) * columns_ + gx + 1];
            out[cell] = static_cast<std::uint8_t>(sum >> 2U);
        }
    }

private:
    int columns_, rows_, left_, top_;
    std::vector<std::uint8_t> shade_;
};

void build_landmark_vertices(GroundLighting& light) {
    board.landmark_vertex_count = 0;
    board.settlement.begin();
    board.scenery_sprites.begin();
    const auto width = board.content->definition.width;
    const auto height = board.content->definition.height;
    constexpr std::uint64_t castle_wall =
        grandleon::core::stable_content_id_v1("mountain_castle_wall");
    constexpr std::uint64_t castle_dais =
        grandleon::core::stable_content_id_v1("paved_castle_dais");
    board.keep.clear();
    board.modular_castle.begin();
    int min_x = width, max_x = -1, min_y = height, max_y = -1, walls = 0;
    std::size_t forest_cells = 0U;
    std::size_t beacon_cells = 0U;
    constexpr std::uint64_t paved_beacon =
        grandleon::core::stable_content_id_v1("paved_signal_beacon");
    constexpr std::uint64_t road_beacon =
        grandleon::core::stable_content_id_v1("road_signal_beacon");
    for (std::size_t index = 0; index < board.content->terrain.size(); ++index) {
        const auto t = public_terrain(index);
        if (t == 0U) continue;
        if (t == paved_beacon || t == road_beacon) ++beacon_cells;
        if (terrain_kind(t) == 2U) ++forest_cells;
        if (t != castle_wall) continue;
        const int x = static_cast<int>(index % width);
        const int y = static_cast<int>(index / width);
        min_x = std::min(min_x, x); max_x = std::max(max_x, x);
        min_y = std::min(min_y, y); max_y = std::max(max_y, y);
        ++walls;
    }
    board.ambient_style = beacon_cells > 0U
        ? gp::BoardParticles::AmbientStyle::watch
        : (walls > 0 ? gp::BoardParticles::AmbientStyle::keep
            : (forest_cells * 4U >= board.content->terrain.size()
                ? gp::BoardParticles::AmbientStyle::forest
                : gp::BoardParticles::AmbientStyle::orchard));
    board.particles.configure_ambient(
        world_x(0, width) - kHalfCell, world_x(width - 1, width) + kHalfCell,
        world_z(0, height) - kHalfCell, world_z(height - 1, height) + kHalfCell,
        board.ambient_style
    );
    board.point_light_count = 0U;
    const auto add_point_light = [](std::int16_t lx, std::int16_t ly, std::int16_t lz, float radius) {
        if (board.point_light_count >= board.point_lights.size()) return;
        const std::uint32_t seed = static_cast<std::uint32_t>(
            (board.point_light_count + 1U) * 43U ^ static_cast<std::uint16_t>(lx) ^ static_cast<std::uint16_t>(lz)
        );
        board.point_lights[board.point_light_count++] = {lx, ly, lz, radius, seed};
    };
    const bool modular = walls > 0 && (board.game.sight() ||
        !(walls == 18 && max_x - min_x == 5 && max_y - min_y == 5));
    if (walls > 0 && !modular) {
        const auto keep_cx = static_cast<std::int16_t>((world_x(min_x, width) + world_x(max_x, width)) / 2);
        const auto keep_cz = static_cast<std::int16_t>((world_z(min_y, height) + world_z(max_y, height)) / 2);
        assertf(board.keep.build(keep_cx, keep_cz, 13, 4),
            "Godot-derived stone keep failed to load");
        const auto gate_x = static_cast<std::int16_t>(world_x(min_x, width) - 18);
        for (const int side : {-28, 28}) {
            const auto gz = static_cast<std::int16_t>(keep_cz + side);
            board.particles.add_fire_emitter(gate_x, 34, gz);
            add_point_light(gate_x, 38, gz, 155.0F);
        }
    }
    std::array<bool, kMaxCells> landmark_cells_seen{};
    for (std::size_t index = 0; index < board.content->terrain.size(); ++index) {
        const std::uint64_t terrain = public_terrain(index);
        if (terrain == 0U) continue;
        const auto x = static_cast<std::int16_t>(index % width);
        const auto y = static_cast<std::int16_t>(index / width);
        const std::int16_t cx = world_x(x, width);
        const std::int16_t cz = world_z(y, height);
        const std::int16_t floor = terrain_lift(terrain);
        if (floor >= 13 && ((x + 1 < width && floor > lift_at(x + 1, y)) ||
                           (y + 1 < height && floor > lift_at(x, y + 1)))) {
            light.cast(cx + kHalfCell / 2, cz + kHalfCell / 2, floor, 38);
        }
        if (terrain_kind(river_surface_id(index)) == 0U) {
            board.particles.add_water_emitter(cx, 0, cz);
        }
        if (terrain == paved_beacon || terrain == road_beacon) {
            board.particles.add_fire_emitter(cx, static_cast<std::int16_t>(floor + 28), cz);
            add_point_light(cx, static_cast<std::int16_t>(floor + 32), cz, 165.0F);
        }
        if (!board.keep.active() && visibility_hidden(index)) {
            const auto cover = terrain == castle_dais ||
                terrain == grandleon::core::stable_content_id_v1("paved_castle_floor")
                ? gp::settlement_art::model_castle_roof : gp::settlement_art::model_visual_cover;
            board.modular_castle.add(cover, index, cx, floor, cz, true);
        }
        if (const int crossing = river_crossing_axis(index)) {
            append_river_bridge(index, crossing);
            continue;
        }
        const int model = settlement_model(terrain);
        if (model >= 0) {
            const bool single = model >= 5 && model != 26;
            if (!landmark_cells_seen[index]) {
                if (!single || model == 7) {
                    const bool next = x + 1 < width && public_terrain(index + 1U) == terrain;
                    const bool footprint = next && (single || (y + 1 < height &&
                        public_terrain(index + width) == terrain && public_terrain(index + width + 1U) == terrain));
                    if (board.game.sight() && !footprint) continue;
                    assertf(footprint, "Settlement footprint is incomplete");
                }
                landmark_cells_seen[index] = true;
                if (model == 0 || model == 3 || model == 22 || model == 26) {
                    light.cast(cx + (single ? 0 : kHalfCell), cz + (single ? 0 : kHalfCell),
                        model == 3 ? 105 : 78, single ? 46 : 76);
                }
                if (model == 7) {
                    landmark_cells_seen[index+1U] = true;
                }
                if (!single) {
                    landmark_cells_seen[index+1U] = true;
                    landmark_cells_seen[index+width] = true;
                    landmark_cells_seen[index+width+1U] = true;
                }
                if (model == 26) {
                    assertf(board.scenery_sprites.add_grove(cx+kHalfCell,floor,cz+kHalfCell), "Godot ancient grove artwork could not be loaded");
                } else if (model == 0) {
                    assertf(board.scenery_sprites.add_house(x,y,cx+kHalfCell,floor,cz+kHalfCell,
                        static_cast<unsigned>(gp::scenery_style::house_family(terrain))), "Godot house artwork could not be loaded");
                    int chx = cx + kHalfCell + 9, chy = floor + 76, chz = cz + kHalfCell - 8;
                    (void)board.scenery_sprites.last_chimney_top(chx, chy, chz);
                    board.particles.add_smoke_emitter(chx, chy, chz);
                } else {
                    int variant = model;
                    if (model == 5 && x > 0 && public_terrain(index-1U) == grandleon::core::stable_content_id_v1("mountain_watchtower")) variant = 6;
                    if (model == 8) variant += std::abs(x*17+y*31+terrain_kind(terrain)*13)%6;
                    if (model == 22) variant += std::abs(x*17+y*31+terrain_kind(terrain)*13)%4;
                    if (model == 14) {
                        const int edge = y == 3 ? 0 : y == 8 ? 1 : x == 5 ? 2 : 3;
                        variant += edge*2 + std::abs(x*17+y*31+8*13)%2;
                    }
                    board.settlement.add(static_cast<std::uint8_t>(variant),cx+(single ? 0 : kHalfCell),floor,cz+(single ? 0 : kHalfCell));
                }
            }
            continue;
        }
        if (terrain == grandleon::core::stable_content_id_v1("paved_castle_door") && !board.keep.active()) {
            if (y == 0 || public_terrain(index - width) != terrain)
                board.modular_castle.add(gp::settlement_art::model_castle_door, index, cx, floor, cz);
        }
        if (terrain == castle_wall) {
            light.cast(cx, cz, 48, 49);
            if (modular) {
                const auto wall_at = [&](int nx, int ny) {
                    if (nx < 0 || ny < 0 || nx >= width || ny >= height) return false;
                    const auto id = public_terrain(ny * width + nx);
                    return id == castle_wall || id == grandleon::core::stable_content_id_v1("paved_castle_door");
                };
                const bool vertical = wall_at(x,y-1) || wall_at(x,y+1);
                const bool horizontal = wall_at(x-1,y) || wall_at(x+1,y);
                const auto model = vertical && horizontal ? gp::settlement_art::model_castle_wall_join :
                    vertical ? gp::settlement_art::model_castle_wall_vertical : gp::settlement_art::model_castle_wall_horizontal;
                board.modular_castle.add(model, index, cx, floor, cz);
            }
            continue; // Godot-derived masonry follows the authored footprint.
        } else if (terrain == castle_dais) {
            if (modular) {
                board.modular_castle.add(gp::settlement_art::model_castle_dais, index, cx, floor, cz);
                continue;
            }
            append_box(
                cx, floor, cz, kHalfCell - 4, 8, kHalfCell - 4,
                pack_rgba(133U, 75U, 57U)
            );

        }
    }
    assertf(board.settlement.finish(), "Settlement scenery exceeds available memory");
    assertf(board.modular_castle.finish(), "Modular castle exceeds available memory");
}

bool visibility_hidden(std::size_t index) {
    if (board.game.sight()) return false;
    const auto& cells = board.content->visual_visibility.hidden_cells;
    return std::find(cells.begin(), cells.end(), index) != cells.end();
}

void reveal_visual_visibility_at(sim::Position position) {
    const auto& visibility = board.content->visual_visibility;
    const int width = board.content->definition.width;
    const auto origin = static_cast<std::size_t>(position.y * width + position.x);
    if (!visibility_hidden(origin)) return;
    const bool reveal_keep = board.keep.active();
    unsigned newly_revealed = 0U;
    for (const std::uint32_t candidate : visibility.hidden_cells) {
        const int distance = std::abs(int(candidate % width) - int(position.x)) +
                             std::abs(int(candidate / width) - int(position.y));
        if ((reveal_keep || distance <= visibility.reveal_radius) &&
            !board.visibility_revealed[candidate]) {
            board.visibility_revealed[candidate] = true;
            ++newly_revealed;
        }
    }
    if (newly_revealed == 0U) return;
    board.formation_dirty = true;
    if (board.painting_weapon_reach) board.reach_actor = 0U;
    board.initiative_dirty = true;
    board.threat.invalidate();
    if (reveal_keep) {
        debugf("CHECKPOINT PYRITE_CASTLE_REVEALED cells=%lu\n",
               static_cast<unsigned long>(visibility.hidden_cells.size()));
    } else {
        const auto explored = std::count(board.visibility_revealed.begin(), board.visibility_revealed.end(), true);
        debugf("CHECKPOINT PYRITE_ROOM_REVEAL new=%u explored=%u total=%lu\n",
               newly_revealed, unsigned(explored), static_cast<unsigned long>(visibility.hidden_cells.size()));
    }
}

void update_visual_visibility() {
    if (board.game.sight()) return;
    const auto& hidden = board.content->visual_visibility.hidden_cells;
    if (hidden.empty() || (board.keep.active() && board.visibility_revealed[hidden.front()])) return;
    if (motion.active) {
        if (!motion.reveals_terrain) return;
        const std::size_t reached = std::min<std::size_t>(motion.route_count,
            (frame_count - motion.started) / view::slide_frames_per_tile);
        // The rules already hold the final position. Reveal the intermediate
        // cells only as the walking unit actually reaches them on screen.
        while (motion.visibility_steps < reached) {
            reveal_visual_visibility_at(motion.route[motion.visibility_steps++]);
        }
        return;
    }
    for (const sim::UnitSnapshot& unit : board.game.snapshot().units) {
        if (sim::on_board(unit) && unit.side == sim::Side::first) {
            reveal_visual_visibility_at(unit.position);
        }
    }
}

void build_visibility_vertices() {
    board.visibility_vertex_count = 0U;
    const auto& sight = board.game.snapshot().player_sight;
    if (sight.empty() && (board.keep.active() || board.modular_castle.active())) return;
    const int width = board.content->definition.width;
    const int height = board.content->definition.height;
    const fm_vec3_t up = {{0.0F, 1.0F, 0.0F}};
    const std::uint16_t normal = t3d_vert_pack_normal(&up);
    const auto append = [&](std::size_t index, std::int16_t roof, std::uint32_t colour) {
        const std::int16_t x = static_cast<std::int16_t>(index % width);
        const std::int16_t y = static_cast<std::int16_t>(index / width);
        const std::int16_t cx = world_x(x, width);
        const std::int16_t cz = world_z(y, height);
        const std::size_t first = board.visibility_vertex_count;
        assert(first + 4U <= grandleon_project_max_visibility_cells * kCellVertexCount);
        set_vertex(board.visibility, first + 0U, cx - kHalfCell, roof,
            cz - kHalfCell, colour, 0, 0, normal);
        set_vertex(board.visibility, first + 1U, cx + kHalfCell, roof,
            cz - kHalfCell, colour, 0, 0, normal);
        set_vertex(board.visibility, first + 2U, cx + kHalfCell, roof,
            cz + kHalfCell, colour, 0, 0, normal);
        set_vertex(board.visibility, first + 3U, cx - kHalfCell, roof,
            cz + kHalfCell, colour, 0, 0, normal);
        board.visibility_vertex_count += 4U;
    };
    if (!sight.empty()) {
        for (std::size_t index = 0; index < sight.size(); ++index) {
            if (sight[index] == sim::SightTile::unseen) append(index, 0, pack_rgba(31U, 43U, 60U));
        }
        return;
    }
    for (const auto index : board.content->visual_visibility.hidden_cells) {
        if (index >= board.content->terrain.size() || board.visibility_revealed[index]) continue;
        append(index, static_cast<std::int16_t>(terrain_lift(public_terrain(index)) + 43),
               (index & 1U) ? pack_rgba(91U, 48U, 43U) : pack_rgba(109U, 59U, 49U));
    }
}

std::int16_t scaled(std::int16_t value, int percent) {
    return static_cast<std::int16_t>(value * percent / 100);
}

void append_tree(
    std::int16_t cx,
    std::int16_t floor,
    std::int16_t cz,
    std::size_t variant,
    int scale
) {
    const std::size_t tree_cap = board.has_expansion_pak ? kMaxTrees : kBaseTrees;
    if (board.tree_count >= tree_cap) return;
    const std::size_t first = board.tree_count * kTreeVertexCount;
    const fm_vec3_t up = {{0.0F, 1.0F, 0.0F}};
    const std::uint16_t normal = t3d_vert_pack_normal(&up);
    const std::int16_t lean = static_cast<std::int16_t>(static_cast<int>((variant >> 3U) % 7U) - 3);
    // Bake the season and canopy variation into the existing vertices so
    // the same forest uses the same geometry, texture slots and draw cost.
    const auto& bark = gp::scenery_style::tree_bark;
    const std::uint32_t bark_a = pack_rgba(bark[0], bark[1], bark[2]);
    const std::uint32_t bark_b = darken(bark_a, 187U);
    const auto& tone = gp::scenery_style::tree_foliage[(variant >> 8U) & 3U];
    const auto& tips = gp::scenery_style::tree_tips;
    const std::uint32_t leaf_a = pack_rgba(tone[0], tone[1], tone[2]);
    const std::uint32_t leaf_b = pack_rgba(tone[0] + tips[0], tone[1] + tips[1],
        tone[2] + tips[2]);
    const std::int16_t trunk = scaled(5, scale);
    const std::int16_t crown = scaled(18 + static_cast<int>((variant >> 12U) % 8U), scale);
    const std::int16_t depth = scaled(18 + static_cast<int>((variant >> 16U) % 8U), scale);
    const std::int16_t shoulder = scaled(38 + static_cast<int>((variant >> 20U) % 11U), scale);
    set_vertex(board.trees, first + 0U, cx - trunk, floor, cz - trunk, bark_a, 0, 31 << 5, normal);
    set_vertex(board.trees, first + 1U, cx + trunk, floor, cz - trunk, bark_b, 16 << 5, 31 << 5, normal);
    set_vertex(board.trees, first + 2U, cx + trunk, floor, cz + trunk, bark_a, 31 << 5, 31 << 5, normal);
    set_vertex(board.trees, first + 3U, cx - trunk, floor, cz + trunk, bark_b, 16 << 5, 31 << 5, normal);
    set_vertex(board.trees, first + 4U, cx + lean, floor + scaled(34, scale), cz, bark_a, 16 << 5, 24 << 5, normal);
    // Two overlapping crowns mirror the layered Godot conifers. Store the
    // sunlight and sheltered undersides in vertex colours, as a baked pass;
    // there is no per-frame lighting or additional texture allocation.
    const auto highlight_crown = [](std::uint32_t colour, int height) {
        const int light = std::clamp(height, 0, 80);
        const auto channel = [&](unsigned shift, int lower, int upper) {
            const int tint = (lower * (80 - light) + upper * light) / 80;
            const int value = (colour >> shift) & 255U;
            return static_cast<std::uint8_t>(std::min(255, value * tint / 256));
        };
        return pack_rgba(channel(24, 184, 310), channel(16, 209, 286),
                         channel(8, 237, 255));
    };
    const auto ring = [&](std::size_t base, std::int16_t radius_x,
                          std::int16_t radius_z, std::int16_t bottom,
                          std::int16_t top, std::uint32_t colour) {
        const std::int16_t xs[6] = {static_cast<std::int16_t>(-radius_x), static_cast<std::int16_t>(-radius_x / 2),
            static_cast<std::int16_t>(radius_x / 2), radius_x,
            static_cast<std::int16_t>(radius_x / 2), static_cast<std::int16_t>(-radius_x / 2)};
        const std::int16_t zs[6] = {0, static_cast<std::int16_t>(-radius_z),
            static_cast<std::int16_t>(-radius_z), 0, radius_z, radius_z};
        constexpr std::int16_t us[6] = {0, 8, 24, 31, 24, 8};
        constexpr std::int16_t vs[6] = {11, 1, 1, 11, 22, 22};
        const std::uint32_t shades[6] = {leaf_b, colour, darken(colour, 224U),
            darken(colour, 200U), darken(colour, 210U), colour};
        const auto pack_crown_normal = [](float nx, float ny, float nz) {
            const float len = std::max(0.001F, std::sqrt(nx * nx + ny * ny + nz * nz));
            const fm_vec3_t n = {{nx / len, ny / len, nz / len}};
            return t3d_vert_pack_normal(&n);
        };
        for (std::size_t vertex = 0; vertex < 6U; ++vertex) {
            const float rx = radius_x > 0 ? static_cast<float>(xs[vertex]) / static_cast<float>(radius_x) : 0.0F;
            const float rz = radius_z > 0 ? static_cast<float>(zs[vertex]) / static_cast<float>(radius_z) : 0.0F;
            set_vertex(board.trees, first + base + vertex, cx + xs[vertex],
                floor + bottom, cz + zs[vertex], highlight_crown(shades[vertex], bottom * 100 / scale),
                us[vertex] * 32, vs[vertex] * 32, pack_crown_normal(rx * 0.65F, 0.78F, rz * 0.65F));
        }
        set_vertex(board.trees, first + base + 6U, cx + lean, floor + top, cz,
            highlight_crown(leaf_b, top * 100 / scale), 16 * 32, 11 * 32, normal);
    };
    // Mix rounded deciduous crowns into the conifers without allocating a
    // second vertex arena. Two six-sided rings form an actual closed canopy;
    // the narrower upper ring and shaded underside give it a softer profile.
    const bool broadleaf = ((variant >> 24U) % 3U) == 0U;
    board.tree_broadleaf[board.tree_count] = broadleaf;
    if (broadleaf) {
        ring(5U, crown + scaled(5, scale), depth + scaled(3, scale),
             scaled(37, scale), scaled(70, scale), leaf_a);
        ring(12U, crown * 3 / 4, depth * 3 / 4, scaled(62, scale),
             scaled(76, scale), leaf_a);
        for (std::size_t vertex = 0; vertex < 6U; ++vertex) {
            auto* lower = t3d_vertbuffer_get_pos(board.trees,
                static_cast<int>(first + 5U + vertex));
            auto* upper = t3d_vertbuffer_get_pos(board.trees,
                static_cast<int>(first + 12U + vertex));
            const int uneven = static_cast<int>((variant >> (vertex * 3U)) & 3U) - 1;
            lower[1] += scaled(uneven, scale);
            upper[1] += scaled(uneven * 2, scale);
        }
    } else {
        ring(5U, crown, depth, scaled(28, scale), shoulder + scaled(23, scale), leaf_a);
        ring(12U, crown * 2 / 3, depth * 2 / 3, shoulder + scaled(2, scale),
             scaled(82, scale), leaf_a);
    }
    set_vertex(board.trees, first + 19U, cx, floor + scaled(24, scale), cz,
        darken(leaf_a, 130U), 16 * 32, 11 * 32, normal);
    board.tree_wind_phase[board.tree_count] = static_cast<std::uint8_t>(
        ((cx + cz / 2) / 14 + static_cast<int>(variant & 7U)) & 127
    );
    ++board.tree_count;
}

// Restart each triangle so this compact DMA stream preserves the original
// primitive order and winding exactly.20 vertices leave ample DMEM space for
// at most84 indices; padding covers the final aligned DMA read.
alignas(16) std::int16_t tree_indices[2][88]{};
std::uint32_t tree_index_counts[2]{};
bool tree_indices_ready{};
void build_tree_indices() {
    if (tree_indices_ready) return;
    for (unsigned shape = 0; shape < 2U; ++shape) {
        auto* indices = tree_indices[shape];
        auto& count = tree_index_counts[shape];
        const auto triangle = [&](int a, int b, int c) {
            indices[count] = static_cast<std::int16_t>(a | (count ? 0x8000U : 0U));
            ++count;
            indices[count++] = static_cast<std::int16_t>(b);
            indices[count++] = static_cast<std::int16_t>(c);
        };
        triangle(0, 1, 4); triangle(1, 2, 4);
        triangle(2, 3, 4); triangle(3, 0, 4);
        for (std::uint8_t side = 0; side < 6U; ++side) {
            const std::uint8_t next = (side + 1U) % 6U;
            if (shape == 1U) {
                triangle(5 + side, 12 + side, 12 + next);
                triangle(5 + side, 12 + next, 5 + next);
            } else {
                triangle(11, 5 + side, 5 + next);
            }
            triangle(18, 12 + side, 12 + next);
            triangle(19, 5 + next, 5 + side);
        }
        assert(count == (shape == 1U ? 84U : 66U));
        t3d_indexbuffer_convert(indices, static_cast<int>(count));
    }
    data_cache_hit_writeback(tree_indices, sizeof(tree_indices));
    tree_indices_ready = true;
}

void build_tree_commands() {
    build_tree_indices();
    heap_stats_t before{}, after{};
    sys_get_heap_stats(&before);
    // Small groves fit a single RSP block. Frustum checks on their short
    // groups cost more CPU time than they recover in the campaign opener.
    const bool group_by_location = board.tree_count >= 96U;
    for (std::size_t begin = 0; begin < board.tree_count;) {
        // Keep the original transparent/opaque submission order and split a
        // group at row breaks so its bounding box stays local to the grove.
        const auto* origin = t3d_vertbuffer_get_pos(board.trees, begin * kTreeVertexCount);
        std::size_t end = group_by_location ? begin + 1 : board.tree_count;
        while (end < board.tree_count && end - begin < 8) {
            const auto* next = t3d_vertbuffer_get_pos(board.trees, end * kTreeVertexCount);
            if (std::abs(next[0] - origin[0]) > 4 * kCell || std::abs(next[2] - origin[2]) > 3 * kCell) break;
            ++end;
        }
        auto& group = board.tree_groups.emplace_back();
        group.begin = begin;
        group.end = end;
        for (unsigned axis = 0; axis < 3; ++axis) group.min[axis] = group.max[axis] = origin[axis];
        rspq_block_begin();
        for (std::size_t i = begin; i < end; ++i) {
            for (unsigned v = 0; v < kTreeVertexCount; ++v) {
                const auto* p = t3d_vertbuffer_get_pos(board.trees, i * kTreeVertexCount + v);
                for (unsigned axis = 0; axis < 3; ++axis) {
                    group.min[axis] = std::min(group.min[axis], p[axis]);
                    group.max[axis] = std::max(group.max[axis], p[axis]);
                }
            }
            t3d_vert_load(board.trees + i * (kTreeVertexCount / 2U), 0, kTreeVertexCount);
            const unsigned shape = board.tree_broadleaf[i] ? 1U : 0U;
            t3d_tri_draw_strip_and_sync(tree_indices[shape], tree_index_counts[shape]);
        }
        group.commands = rspq_block_end();
        assert(group.commands);
        // Upper crowns move up to eight units in X and four in Z.
        group.min[0] -= 9; group.max[0] += 9;
        group.min[2] -= 5; group.max[2] += 5;
        begin = end;
    }
    sys_get_heap_stats(&after);
    board.tree_command_bytes = after.used - before.used;
    if (grandleon_project_review_driver) {
        debugf("GRANDLEON_N64_TREE_COMMANDS stage=%lu trees=%lu heap_bytes=%lu\n",
            static_cast<unsigned long>(shell.stage_index + 1U),
            static_cast<unsigned long>(board.tree_count),
            static_cast<unsigned long>(board.tree_command_bytes));
    }
}

template <typename Add>
void visit_trees(Add add) {
    const auto width = board.content->definition.width;
    const auto height = board.content->definition.height;
    for (std::size_t index = 0; index < board.content->terrain.size(); ++index) {
        const auto id = public_terrain(index);
        if (id == 0U) continue;
        const std::uint8_t kind = terrain_kind(id);
        if (kind != 2U || settlement_model(id) >= 0) continue;
        const auto x = static_cast<std::int16_t>(index % width);
        const auto z = static_cast<std::int16_t>(index / width);
        const auto variation = environment_hash(x, z);
        add(0U,
            world_x(x, width) + static_cast<std::int16_t>((index & 1U) == 0U ? -4 : 5),
            terrain_lift(id),
            world_z(z, height) + static_cast<std::int16_t>((index & 2U) == 0U ? -3 : 4),
            variation,
            92 + static_cast<int>((variation >> 4U) % 37U)
        );
        if (index % 3U == 0U) {
            add(1U,
                world_x(x, width) + 15,
                terrain_lift(id),
                world_z(z, height) - 13,
                variation ^ 0x9e3779b9U,
                62 + static_cast<int>((variation >> 17U) % 23U)
            );
        }
    }
    // A sparse deterministic edge forest grounds the finite tactical board in
    // a larger world. These cells are decorative only: they never enter the
    // encounter dimensions, route planner, cursor or highlights.
    const int apron = board.game.sight() ? 0 : std::min<int>(8, board.content->surroundings.depth);
    for (int z = -apron; z < static_cast<int>(height) + apron; ++z) {
        for (int x = -apron; x < static_cast<int>(width) + apron; ++x) {
            if (x >= 0 && x < width && z >= 0 && z < height) continue;
            const std::uint32_t hash = environment_hash(
                static_cast<std::int16_t>(x), static_cast<std::int16_t>(z)
            );
            const std::uint64_t edge_terrain = surrounding_terrain_at(x, z);
            const std::uint8_t kind = terrain_kind(edge_terrain);
            const std::uint32_t divisor =
                (kind == 2U || kind == 10U || kind == 11U) ? 2U : 5U;
            if (hash % divisor != 0U) continue;
            add(2U,
                world_x(static_cast<std::int16_t>(x), width) +
                    static_cast<std::int16_t>((hash >> 4U) % 17U) - 8,
                terrain_lift(edge_terrain),
                world_z(static_cast<std::int16_t>(z), height) +
                    static_cast<std::int16_t>((hash >> 9U) % 17U) - 8,
                hash,
                60 + static_cast<int>((hash >> 14U) % 29U)
            );
        }
    }
}

void build_tree_vertices(GroundLighting& light) {
    for (const auto& group : board.tree_groups) rspq_block_free(group.commands);
    board.tree_groups.clear();
    board.tree_count = 0U;
    board.tree_sway.fill(0);
    board.tree_sway_z.fill(0);
    // Give the playable forest its primary trees before duplicates and apron scenery.
    populate_scenery<3>(board.has_expansion_pak ? kMaxTrees : kBaseTrees, [](auto emit) { visit_trees(emit); },
        [&](auto cx, auto floor, auto cz, auto variant, int scale) {
            append_tree(cx, floor, cz, variant, scale);
            light.cast(cx, cz, scaled(72, scale), scaled(42, scale));
        });
    build_tree_commands();
}

UnitArt* art_for_unit(const sim::UnitSnapshot& unit) {
    std::uint8_t style = board.presentation.character_style_of_unit_type(
        unit.unit_type_id
    );
    std::uint8_t figure = board.presentation.character_figure_of_unit_type(
        unit.unit_type_id
    );
    const std::uint8_t archetype =
        board.presentation.archetype_of_unit_type(unit.unit_type_id);
    std::uint8_t colour =
        board.presentation.colour_of_unit_type(unit.unit_type_id);
    if (style == pr::character_style_unresolved) {
        style = grandleon_project_default_style;
    }
    if (figure == pr::character_figure_unresolved) {
        figure = grandleon_project_default_figure;
    }
    if (colour == pr::colour_unresolved) {
        colour = unit.side == sim::Side::first ? 0U : 1U;
    }
    for (std::size_t index = 0; index < grandleon_project_drawings.size(); ++index) {
        const auto& drawing = grandleon_project_drawings[index];
        if (drawing.style == style && drawing.figure == figure &&
            drawing.archetype == archetype && drawing.colour == colour) {
            return &board.art[index];
        }
    }
    assertf(
        false,
        "No generated Pyrite art for unit type %llu (%u/%u/%u/%u)",
        unit.unit_type_id, static_cast<unsigned>(style),
        static_cast<unsigned>(figure), static_cast<unsigned>(archetype),
        static_cast<unsigned>(colour)
    );
    return nullptr;
}

view::BoardHeading& heading_for_unit(const sim::UnitSnapshot& unit) {
    const auto& units = board.game.snapshot().units;
    for (std::size_t index = 0; index < units.size(); ++index) {
        if (units[index].id == unit.id) return board.headings[index];
    }
    assertf(false, "Presented unit is absent from the authored encounter");
    return board.headings[0];
}

sprite_t* load_unit_sprite(std::size_t index, const char* suffix) {
    char path[64]{};
    std::snprintf(
        path, sizeof path, "rom:/unit_%02lu_%s.sprite",
        static_cast<unsigned long>(index), suffix
    );
    return sprite_load(path);
}

void free_art_pose(sprite_t*& sprite) {
    if (!sprite) return;
    sprite_free(sprite);
    sprite = nullptr;
}

void free_board_walk_art() {
    if (!board.walk_art.borrowed) {
        for (auto& pose : board.walk_art.poses) free_art_pose(pose);
    }
    board.walk_art = {};
}

bool has_directional_board_art(const sim::UnitSnapshot& unit) {
    const UnitArt* art = art_for_unit(unit);
    return art && grandleon_project_drawings[static_cast<std::size_t>(art - board.art.data())].directional;
}

sprite_t* load_art_pose(std::size_t index, sprite_t*& sprite, const char* suffix) {
    if (!sprite) {
        sprite = load_unit_sprite(index, suffix);
        assertf(sprite, "Generated unit sprite is missing");
    }
    return sprite;
}

view::BoardHeading screen_heading(view::BoardHeading heading) {
    return static_cast<view::BoardHeading>((static_cast<int>(heading) + camera_yaw_step) & 3);
}

WalkDirection walk_direction_for(const UnitArt& art, view::BoardHeading heading) {
    if (grandleon_project_drawings[static_cast<std::size_t>(&art - board.art.data())].directional) {
        if (heading == view::BoardHeading::north) return WalkDirection::north;
        if (heading == view::BoardHeading::south) return WalkDirection::south;
    }
    return WalkDirection::side;
}

void prepare_board_walk_art(UnitArt& art, view::BoardHeading heading) {
    // There is one animated move at a time. Retire its old poses during
    // update, before Pyrite begins recording the next draw layers.
    const WalkDirection direction = walk_direction_for(art, heading);
    auto& walk = board.walk_art;
    if (walk.owner == &art && walk.direction == direction) return;
    if (walk.owner) {
        if (!walk.borrowed) rspq_wait();
        free_board_walk_art();
    }
    walk.owner = &art;
    walk.direction = direction;
    constexpr const char* suffixes[][2] = {
        {"north_contact", "north_move"},
        {"south_contact", "south_move"},
        {nullptr, "board_move"},
    };
    const auto index = static_cast<std::size_t>(&art - board.art.data());
    const auto& poses = suffixes[static_cast<std::size_t>(direction)];
    if (board.has_expansion_pak) {
        const auto base = static_cast<std::size_t>(direction) * 2U;
        walk.borrowed = true;
        if (poses[0]) walk.poses[0] = load_art_pose(index, art.walk[base], poses[0]);
        walk.poses[1] = load_art_pose(index, art.walk[poses[0] ? base + 1U : 4U], poses[1]);
    } else {
        if (poses[0]) load_art_pose(index, walk.poses[0], poses[0]);
        load_art_pose(index, walk.poses[1], poses[1]);
    }
}

std::size_t close_pose_index(VisualPose pose) {
    return static_cast<std::size_t>(pose) - static_cast<std::size_t>(VisualPose::close_idle);
}

sprite_t* close_art_for(UnitArt& art, VisualPose pose) {
    constexpr const char* suffixes[] = {"close_idle", "close_attack", "close_hurt"};
    const std::size_t index = close_pose_index(pose);
    return load_art_pose(static_cast<std::size_t>(&art - board.art.data()),
                         art.close[index], suffixes[index]);
}

void unload_close_art(sprite_t** keep_left = nullptr, sprite_t** keep_right = nullptr) {
    if (board.has_expansion_pak) return;
    bool waited = false;
    for (auto& art : board.art) {
        for (auto& pose : art.close) {
            if (!pose || &pose == keep_left || &pose == keep_right) continue;
            if (!waited) {
                rspq_wait();
                waited = true;
            }
            free_art_pose(pose);
        }
    }
}

sprite_t* portrait_art_for(UnitArt& art);

sprite_t* sprite_for_unit(
    const sim::UnitSnapshot& unit,
    VisualPose pose = VisualPose::idle,
    bool walking = false
) {
    UnitArt* art = art_for_unit(unit);
    if (art == nullptr) return nullptr;
    const std::size_t index = static_cast<std::size_t>(art - board.art.data());
    if (pose == VisualPose::idle || pose == VisualPose::moving) {
        if (grandleon_project_drawings[index].directional) {
            const auto heading = screen_heading(heading_for_unit(unit));
            if (heading == view::BoardHeading::north || heading == view::BoardHeading::south) {
                const bool south = heading == view::BoardHeading::south;
                if (walking) {
                    assert(board.walk_art.owner == art && board.walk_art.direction == walk_direction_for(*art, heading));
                    return board.walk_art.poses[pose == VisualPose::moving];
                }
                return load_art_pose(index, art->directional_idle[south],
                                     south ? "south_idle" : "north_idle");
            }
        }
    }
    switch (pose) {
        case VisualPose::idle: return load_art_pose(index, art->idle, "board_idle");
        case VisualPose::moving:
            assert(board.walk_art.owner == art && board.walk_art.direction == WalkDirection::side);
            return board.walk_art.poses[1];
        case VisualPose::close_idle:
        case VisualPose::attack:
        case VisualPose::hurt:
            return close_art_for(*art, pose);
        case VisualPose::portrait:
            if (sprite_t* bust = portrait_art_for(*art)) return bust;
            return close_art_for(*art, VisualPose::close_idle);
    }
    return nullptr;
}

sprite_t* portrait_art_for(UnitArt& art) {
    if (!board.has_expansion_pak) return nullptr;
    const auto index = static_cast<std::size_t>(&art - board.art.data());
    if (index >= grandleon_project_drawings.size() || !grandleon_project_drawings[index].has_portrait) {
        return nullptr;
    }
    if (art.portrait) return art.portrait;
    char path[64]{};
    std::snprintf(path, sizeof(path), "rom:/portrait_%02u.sprite", static_cast<unsigned>(index));
    art.portrait = sprite_load(path);
    return art.portrait;
}

void precache_expansion_art() {
    if (!board.has_expansion_pak) return;
    std::array<bool, grandleon_project_drawings.size()> cached{};
    const auto load_pose = [](std::size_t index, sprite_t*& pose, const char* name) {
        (void)load_art_pose(index, pose, name);
    };
    for (const auto& unit : board.game.snapshot().units) {
        auto* art = art_for_unit(unit);
        if (!art) continue;
        const auto index = static_cast<std::size_t>(art - board.art.data());
        if (cached[index]) continue;
        cached[index] = true;
        load_pose(index, art->idle, "board_idle");
        load_pose(index, art->walk[4], "board_move");
        if (grandleon_project_drawings[index].directional) {
            load_pose(index, art->directional_idle[0], "north_idle");
            load_pose(index, art->directional_idle[1], "south_idle");
            const char* poses[] = {"north_contact", "north_move", "south_contact", "south_move"};
            for (unsigned pose = 0; pose < 4U; ++pose) load_pose(index, art->walk[pose], poses[pose]);
        }
        for (const auto pose : {VisualPose::close_idle, VisualPose::attack, VisualPose::hurt})
            (void)close_art_for(*art, pose);
        (void)portrait_art_for(*art);
    }
}
bool close_combat_phase() {
    return combat.active &&
        (combat.phase == CombatPhase::first_strike ||
         combat.phase == CombatPhase::counter);
}

constexpr std::uint32_t kCloseBlendFrames = 10U;

std::uint8_t close_overlay_alpha() {
    if (!combat.active) return 0U;
    if (combat.phase == CombatPhase::entering) {
        const std::uint32_t duration = combat.reduced_motion ? 8U : 40U;
        const std::uint32_t blend_start = duration > kCloseBlendFrames
            ? duration - kCloseBlendFrames : 0U;
        if (combat.phase_ticks <= blend_start) return 0U;
        return static_cast<std::uint8_t>(std::min<std::uint32_t>(
            255U,
            (combat.phase_ticks - blend_start) * 255U /
                std::max(std::uint32_t{1}, duration - blend_start)
        ));
    }
    if (combat.phase == CombatPhase::first_strike ||
        combat.phase == CombatPhase::counter) return 255U;
    if (combat.phase == CombatPhase::returning) {
        return static_cast<std::uint8_t>(
            255U - std::min<std::uint32_t>(
                255U, combat.phase_ticks * 255U / kCloseBlendFrames
            )
        );
    }
    return 0U;
}

VisualPose pose_for_unit(const sim::UnitSnapshot& unit) {
    if (!close_combat_phase() ||
        (unit.id != combat.attacker && unit.id != combat.defender)) {
        if (!motion.active || motion.unit != unit.id) return VisualPose::idle;
        const int cell = view::walk_cell(
            static_cast<int>(frame_count - motion.started),
            static_cast<int>(motion.total_frames)
        );
        // The exported idle image is the walk-contact pose and the move image
        // is the passing pose. Keep both halves of the shared two-pose walk;
        // using the move image for every in-between frame made the actor slide.
        return cell == view::sequence_cell_walk_pass
            ? VisualPose::moving : VisualPose::idle;
    }
    const bool counter_phase = combat.phase == CombatPhase::counter;
    const sim::UnitId striker = counter_phase ? combat.defender : combat.attacker;
    const sim::UnitId struck = counter_phase ? combat.attacker : combat.defender;
    const bool missed = counter_phase ? combat.counter_missed : combat.first_missed;
    if (unit.id == striker && combat.phase_ticks >= 16U && combat.phase_ticks < 40U) {
        return VisualPose::attack;
    }
    if (!missed && unit.id == struck &&
        combat.phase_ticks >= 30U && combat.phase_ticks < 50U) {
        return VisualPose::hurt;
    }
    return VisualPose::close_idle;
}

std::array<VisualPose, 2> combat_close_poses() {
    if (!close_combat_phase()) return {VisualPose::close_idle, VisualPose::close_idle};
    return {pose_for_unit(combat.attacker_art), pose_for_unit(combat.defender_art)};
}

void prepare_combat_art() {
    if (close_overlay_alpha() == 0U) return;
    const auto [left_pose, right_pose] = combat_close_poses();
    UnitArt* left = art_for_unit(combat.attacker_art);
    UnitArt* right = art_for_unit(combat.defender_art);
    assert(left && right);
    // Retain both requested poses before retiring either old slot. Fighters
    // can share a drawing, even while displaying different poses.
    unload_close_art(&left->close[close_pose_index(left_pose)],
                     &right->close[close_pose_index(right_pose)]);
    close_art_for(*left, left_pose);
    close_art_for(*right, right_pose);
}

const sim::UnitSnapshot& presented_unit(const sim::UnitSnapshot& unit) {
    if (combat.active && unit.id == combat.attacker) return combat.attacker_art;
    if (combat.active && unit.id == combat.defender) return combat.defender_art;
    return unit;
}

bool board_figure_visible(const sim::UnitSnapshot& unit) {
    if (!sim::on_board(unit)) return false;
    const auto cell = static_cast<std::size_t>(
        unit.position.y * board.content->definition.width + unit.position.x
    );
    const auto& sight = board.game.snapshot().player_sight;
    if (!sight.empty()) return sight[cell] == sim::SightTile::visible;
    return board.visibility_revealed[cell] || !visibility_hidden(cell) ||
        (motion.active && motion.unit == unit.id);
}

using PopupKind = BoardResources::PopupKind;

bool spawn_board_popup(
    std::int16_t x, std::int16_t y, std::int16_t z,
    std::int16_t amount, PopupKind kind, std::uint32_t delay = 0U, bool defeated = false
) {
    BoardResources::BoardPopup* slot = nullptr;
    for (auto& p : board.popups) {
        if (!p.active) {
            slot = &p;
            break;
        }
        if (!p.awaiting_impact && (!slot || p.started < slot->started)) slot = &p;
    }
    if (!slot) return false;
    *slot = {x, y, z, amount, kind, frame_count + delay, true, delay != 0U, defeated};
    return true;
}

void update_board_popups() {
    if (board.area_impact_sound && frame_count >= board.area_impact_at) {
        if (board.area_impact_sound == 2U) play_impact_cue();
        else play_effect(&board.combat_cues[5]);
        board.area_impact_sound = 0U;
    }
    for (auto& popup : board.popups) {
        if (!popup.active || frame_count < popup.started) continue;
        if (frame_count - popup.started >= 52U) {
            popup.active = false;
            continue;
        }
        if (!popup.awaiting_impact) continue;
        popup.awaiting_impact = false;
        if ((popup.amount > 0 || popup.kind == PopupKind::hit) && !combat.reduced_motion) {
            const auto floor = static_cast<std::int16_t>(popup.y - kBoardFigureHeight - 8);
            board.particles.spawn_burst(popup.x, floor, popup.z, popup.kind == PopupKind::restore);
            if (popup.defeated) board.particles.spawn_defeat_embers(popup.x, floor, popup.z);
        }
    }
}

void update_board_strike() {
    update_board_popups();
    auto& bs = board.board_strike;
    if (!bs.active) return;
    if (board.board_hit_stop > 0U) {
        --board.board_hit_stop;
        ++bs.started;
        return;
    }
    const std::uint32_t age = frame_count >= bs.started ? (frame_count - bs.started) : 0U;
    if (age >= 10U && !bs.impact_fired) {
        bs.impact_fired = true;
        const auto primary_rgb = view::combat_element_primary_rgb(bs.style, bs.element);
        const auto secondary_rgb = view::combat_element_secondary_rgb(bs.style, bs.element);
        if (!bs.missed) {
            if (!combat.reduced_motion) {
                board.particles.spawn_style_burst(
                    bs.to_x, bs.to_y, bs.to_z,
                    primary_rgb.r, primary_rgb.g, primary_rgb.b,
                    bs.high_impact || bs.lethal ? 12 : 8,
                    gp::BoardParticles::Shape::star,
                    bs.restore
                );
                if (bs.lethal) {
                    board.particles.spawn_style_burst(
                        bs.to_x, static_cast<std::int16_t>(bs.to_y + 10), bs.to_z,
                        secondary_rgb.r, secondary_rgb.g, secondary_rgb.b,
                        8,
                        gp::BoardParticles::Shape::orb,
                        true
                    );
                    board.particles.spawn_defeat_embers(bs.to_x, bs.to_y, bs.to_z);
                }
                if (!bs.restore) {
                    board.board_hit_stop = bs.lethal ? 4U : (bs.high_impact ? 3U : 2U);
                }
            }
            if (!bs.restore) {
                play_impact_cue();
                board.board_shake_frames = bs.lethal ? 10U : (bs.high_impact ? 8U : 5U);
            } else {
                play_effect(&board.combat_cues[4]);
            }
        } else {
            if (!combat.reduced_motion) {
                board.particles.spawn_miss_whoosh(bs.to_x, bs.to_y, bs.to_z);
            }
            play_effect(&board.combat_cues[5]);
        }
        if (bs.hit || bs.restore || bs.missed) {
            const auto kind = bs.missed ? PopupKind::miss : bs.restore ? PopupKind::restore : PopupKind::hit;
            spawn_board_popup(
                bs.to_x, static_cast<std::int16_t>(bs.to_y + kBoardFigureHeight + 8),
                bs.to_z, bs.damage, kind);
        }
    }
    if (bs.counter_exists) {
        if (age == 22U) {
            play_effect(&board.combat_cues[bs.counter_ranged ? 1U : 0U]);
            if (bs.counter_ranged && !combat.reduced_motion) {
                board.particles.spawn_projectile(
                    bs.to_x, bs.to_y, bs.to_z, bs.from_x, bs.from_y, bs.from_z, false, 5U);
            }
        }
        if (age >= 32U && !bs.counter_fired) {
            bs.counter_fired = true;
            if (!bs.counter_missed) {
                if (!combat.reduced_motion) {
                    board.particles.spawn_burst(bs.from_x, bs.from_y, bs.from_z, false);
                    board.board_hit_stop = 2U;
                }
                play_impact_cue();
                board.board_shake_frames = 5U;
            } else {
                if (!combat.reduced_motion) {
                    board.particles.spawn_miss_whoosh(bs.from_x, bs.from_y, bs.from_z);
                }
                play_effect(&board.combat_cues[5]);
            }
            spawn_board_popup(
                bs.from_x, static_cast<std::int16_t>(bs.from_y + kBoardFigureHeight + 8),
                bs.from_z, bs.counter_damage, bs.counter_missed ? PopupKind::miss : PopupKind::hit);
        }
    }
    const std::uint32_t duration = bs.counter_exists ? 44U : 24U;
    if (age >= duration) {
        bs.active = false;
    }
}

void build_unit_vertices() {
    const auto width = board.content->definition.width;
    const auto height = board.content->definition.height;
    const fm_vec3_t forward = {{0.0F, 0.0F, 1.0F}};
    const std::uint16_t normal = t3d_vert_pack_normal(&forward);
    board.unit_count = 0;
    board.unit_flash.fill(0U);
    board.shadows.begin_frame();
    board.motion_focus_valid = false;
    board.rowan_x = -1;
    board.rowan_y = -1;
    board.rowan_health = 0;
    const float camera_x = current_camera.target_x * P64::Renderer::getRenderScale();
    const float camera_z = current_camera.target_z * P64::Renderer::getRenderScale();
    const auto selected_one = board.game.selected(0);
    const auto selected_two = board.game.local_players() > 1 ? board.game.selected(1) : 0;
    const auto& snapshot = board.game.snapshot();
    for (const sim::UnitSnapshot& authoritative : snapshot.units) {
        const sim::UnitSnapshot& unit = presented_unit(authoritative);
        if (board.unit_count >= kMaxUnits || !board_figure_visible(unit)) continue;
        UnitArt* art = art_for_unit(unit);
        if (!art) continue;
        const std::size_t terrain_index = static_cast<std::size_t>(unit.position.y) * width +
            static_cast<std::size_t>(unit.position.x);
        std::int16_t lift = walkable_surface_height(terrain_index);
        std::int16_t cx = world_x(unit.position.x, width);
        std::int16_t cz = world_z(unit.position.y, height);
        int walk_bob = 0;
        int travel_lean_x = 0;
        int travel_lean_z = 0;
        auto& facing = heading_for_unit(unit);
        bool facing_left = view::board_heading_faces_left(screen_heading(facing), unit.id == motion.unit && motion.facing_left);
        if (motion.active && motion.unit == unit.id) {
            const std::uint32_t elapsed = frame_count - motion.started;
            const std::size_t route_index = std::min<std::size_t>(
                elapsed / view::slide_frames_per_tile,
                motion.route_count - 1U
            );
            const sim::Position segment_from = route_index == 0U
                ? motion.from : motion.route[route_index - 1U];
            const sim::Position segment_to = motion.route[route_index];
            const view::BoardHeading heading = view::board_heading_between(
                segment_from.x, segment_from.y,
                segment_to.x, segment_to.y, facing
            );
            facing = heading;
            prepare_board_walk_art(*art, screen_heading(heading));
            motion.facing_left = view::board_heading_faces_left(
                screen_heading(heading), motion.facing_left
            );
            facing_left = motion.facing_left;
            const int segment_frame = static_cast<int>(
                elapsed - route_index * view::slide_frames_per_tile
            );
            const int from_x = world_x(segment_from.x, width);
            const int from_z = world_z(segment_from.y, height);
            const int to_x = world_x(segment_to.x, width);
            const int to_z = world_z(segment_to.y, height);
            const auto route_lift = [width](sim::Position position) {
                const std::size_t index =
                    static_cast<std::size_t>(position.y) * width +
                    static_cast<std::size_t>(position.x);
                return walkable_surface_height(index);
            };
            const int from_lift = route_lift(segment_from);
            const int to_lift = route_lift(segment_to);
            cx = static_cast<std::int16_t>(
                view::slide_between(
                    from_x, to_x, segment_frame, view::slide_frames_per_tile
                )
            );
            cz = static_cast<std::int16_t>(
                view::slide_between(
                    from_z, to_z, segment_frame, view::slide_frames_per_tile
                )
            );
            lift = static_cast<std::int16_t>(view::slide_between(
                from_lift, to_lift, segment_frame, view::slide_frames_per_tile
            ));
            const float seg_t = std::clamp(
                static_cast<float>(segment_frame) / static_cast<float>(view::slide_frames_per_tile),
                0.0F, 1.0F);
            board.motion_focus_x = mix(static_cast<float>(segment_from.x), static_cast<float>(segment_to.x), seg_t);
            board.motion_focus_z = mix(static_cast<float>(segment_from.y), static_cast<float>(segment_to.y), seg_t);
            board.motion_focus_valid = true;
            // Crisp one-step stride arc with subtle forward travel lean and
            // footfall dust puffs synced to each tile contact.
            walk_bob = 5 * 4 * segment_frame *
                (view::slide_frames_per_tile - segment_frame) /
                (view::slide_frames_per_tile * view::slide_frames_per_tile);
            if (!combat.reduced_motion) {
                travel_lean_x = (segment_to.x - segment_from.x) * 3;
                travel_lean_z = (segment_to.y - segment_from.y) * 3;
                if (segment_frame == 0 || segment_frame == view::slide_frames_per_tile - 2) {
                    const std::size_t step_cell =
                        static_cast<std::size_t>(segment_to.y) * width +
                        static_cast<std::size_t>(segment_to.x);
                    if (step_cell < board.content->terrain.size() &&
                        terrain_kind(river_surface_id(step_cell)) == 0U &&
                        !river_crossing_axis(step_cell)) {
                        board.particles.spawn_water_splash(cx, lift, cz);
                    } else {
                        board.particles.spawn_dust(cx, lift, cz);
                        play_interaction(move_cue);
                    }
                }
            }
        }
        // 3D on-map combat choreography (lunge, cast recoil, knockback, dodge, flash)
        // active whenever close-ups are disabled or for on-map abilities/heals.
        std::uint8_t hit_flash_u8 = 0U;
        if (board.board_strike.active && !combat.active) {
            const auto& bs = board.board_strike;
            const std::uint32_t age = frame_count >= bs.started ? (frame_count - bs.started) : 0U;
            float sx = static_cast<float>(bs.to_x - bs.from_x);
            float sz = static_cast<float>(bs.to_z - bs.from_z);
            const float slen = std::max(1.0F, std::sqrt(sx * sx + sz * sz));
            sx /= slen;
            sz /= slen;
            const auto apply_lunge = [&](std::uint32_t local_age, float dx, float dz, bool ranged, bool restore) {
                if (combat.reduced_motion) return;
                if (restore) {
                    if (local_age < 16U) {
                        const float u = static_cast<float>(local_age) / 16.0F;
                        walk_bob += static_cast<int>(std::round(6.0F * 4.0F * u * (1.0F - u)));
                    }
                    return;
                }
                if (ranged) {
                    if (local_age < 12U) {
                        const float u = static_cast<float>(local_age) / 12.0F;
                        const float pull = -5.0F * 4.0F * u * (1.0F - u);
                        cx = static_cast<std::int16_t>(cx + std::round(dx * pull));
                        cz = static_cast<std::int16_t>(cz + std::round(dz * pull));
                    }
                    return;
                }
                float push = 0.0F;
                if (local_age < 4U) {
                    push = -5.0F * (static_cast<float>(local_age) / 4.0F);
                } else if (local_age < 12U) {
                    const float u = static_cast<float>(local_age - 4U) / 8.0F;
                    const float eo = 1.0F - (1.0F - u) * (1.0F - u);
                    push = -5.0F + 27.0F * eo;
                    walk_bob += static_cast<int>(std::round(5.0F * 4.0F * u * (1.0F - u)));
                } else if (local_age < 14U) {
                    push = 22.0F;
                } else if (local_age < 24U) {
                    const float u = static_cast<float>(local_age - 14U) / 10.0F;
                    push = 22.0F * (1.0F - smoothstep(u));
                    walk_bob += static_cast<int>(std::round(4.0F * 4.0F * u * (1.0F - u)));
                }
                cx = static_cast<std::int16_t>(cx + std::round(dx * push));
                cz = static_cast<std::int16_t>(cz + std::round(dz * push));
                travel_lean_x += static_cast<int>(std::round(dx * (push > 6.0F ? 4.0F : 0.0F)));
                travel_lean_z += static_cast<int>(std::round(dz * (push > 6.0F ? 4.0F : 0.0F)));
            };
            const auto apply_react = [&](std::uint32_t local_age, float dx, float dz, bool missed, bool restore) {
                if (restore || local_age < 10U || local_age >= 24U) return;
                const float u = static_cast<float>(local_age - 10U) / 14.0F;
                if (missed) {
                    if (!combat.reduced_motion) {
                        const float evade = 14.0F * 4.0F * u * (1.0F - u);
                        cx = static_cast<std::int16_t>(cx + std::round(-dz * evade));
                        cz = static_cast<std::int16_t>(cz + std::round(dx * evade));
                    }
                } else {
                    if (!combat.reduced_motion) {
                        const float kick = 11.0F * (1.0F - u) * (1.0F - u);
                        cx = static_cast<std::int16_t>(cx + std::round(dx * kick));
                        cz = static_cast<std::int16_t>(cz + std::round(dz * kick));
                    }
                    if (local_age < 16U) {
                        hit_flash_u8 = static_cast<std::uint8_t>((16U - local_age) * 34U);
                    }
                }
            };
            if (age < 24U) {
                if (unit.id == bs.attacker_id) apply_lunge(age, sx, sz, bs.ranged, bs.restore);
                else if (unit.id == bs.target_id) apply_react(age, sx, sz, bs.missed, bs.restore);
            } else if (bs.counter_exists && age >= 22U && age < 44U) {
                const std::uint32_t cage = age - 22U;
                if (unit.id == bs.target_id) apply_lunge(cage, -sx, -sz, bs.counter_ranged, false);
                else if (unit.id == bs.attacker_id) apply_react(cage, -sx, -sz, bs.counter_missed, false);
            }
        }
        board.unit_flash[board.unit_count] = hit_flash_u8;
        const float yaw_x = current_camera.eye_z - current_camera.target_z;
        const float yaw_z = current_camera.target_x - current_camera.eye_x;
        const float yaw_length = std::max(0.01F, std::sqrt(yaw_x * yaw_x + yaw_z * yaw_z));
        const std::int16_t right_x = static_cast<std::int16_t>(kBoardFigureHalfWidth * yaw_x / yaw_length);
        const std::int16_t right_z = static_cast<std::int16_t>(kBoardFigureHalfWidth * yaw_z / yaw_length);
        const bool is_selected = !combat.active && !(motion.active && motion.unit == unit.id) &&
            (unit.id == selected_one || unit.id == selected_two);
        const bool acted_dim = unit.has_acted && !combat.active &&
            !(motion.active && motion.unit == unit.id) &&
            board.game.snapshot().active_side == unit.side;
        const auto idle = view::idle_pose(
            frame_count / 2U, unit.id,
            !combat.reduced_motion && !combat.active && !acted_dim &&
                !(motion.active && motion.unit == unit.id)
        );
        const int ready_bob = (is_selected && !acted_dim && !combat.reduced_motion)
            ? std::max<int>(0, static_cast<int>(view::ambient_wave_q12(frame_count, 0U) * 3 / 4096)) : 0;
        const std::int16_t sprite_height = static_cast<std::int16_t>(
            (kBoardFigureHeight * idle.stretch_q12 + 2048) / 4096
        );
        const std::int32_t lean = idle.lean_q12 * kBoardFigureHeight;
        const std::int16_t top_sway = static_cast<std::int16_t>(
            lean >= 0 ? (lean + 2048) / 4096 : -((-lean + 2048) / 4096)
        );
        const std::int16_t uv_end = static_cast<std::int16_t>(
            63 << 5
        );
        const std::int16_t bottom = static_cast<std::int16_t>(
            lift + 3 + walk_bob + ready_bob
        );
        const std::size_t first = board.unit_count * kUnitVertexCount;
        // Ground unit billboards in the world's biome ambient, baked tile shadow
        // occlusion, and warm proximity firelight from nearby flickering beacons.
        int tint_r = acted_dim ? 132 : 255;
        int tint_g = acted_dim ? 138 : 255;
        int tint_b = acted_dim ? 156 : 255;
        if (!acted_dim) {
            if (board.ambient_style == gp::BoardParticles::AmbientStyle::forest) {
                tint_r = 242; tint_g = 252; tint_b = 240;
            } else if (board.ambient_style == gp::BoardParticles::AmbientStyle::watch) {
                tint_r = 228; tint_g = 224; tint_b = 244;
            } else if (board.ambient_style == gp::BoardParticles::AmbientStyle::keep) {
                tint_r = 238; tint_g = 242; tint_b = 252;
            }
        }
        const int width = board.content->definition.width;
        const int height = board.content->definition.height;
        if (unit.position.x >= 0 && unit.position.y >= 0 &&
            unit.position.x < width && unit.position.y < height) {
            const std::size_t cell = static_cast<std::size_t>(unit.position.y * width + unit.position.x);
            const int shade = cell < board.cell_shade.size() ? static_cast<int>(board.cell_shade[cell]) : 0;
            if (shade > 0) {
                tint_r = (tint_r * (256 - shade * 3 / 4)) >> 8;
                tint_g = (tint_g * (256 - shade * 5 / 8)) >> 8;
                tint_b = (tint_b * (256 - shade / 2)) >> 8;
            }
        }
        for (std::size_t i = 0U; i < board.point_light_count; ++i) {
            const auto& pl = board.point_lights[i];
            const float pdx = static_cast<float>(cx - pl.x);
            const float pdz = static_cast<float>(cz - pl.z);
            const float pr = pl.radius * 1.15F;
            const float d2 = pdx * pdx + pdz * pdz;
            if (d2 >= pr * pr) continue;
            const float falloff = 1.0F - std::sqrt(d2) / std::max(1.0F, pr);
            const int wave = combat.reduced_motion ? 0
                : view::ambient_wave_q12(frame_count + pl.seed, pl.seed);
            const float strength = falloff * (0.92F + static_cast<float>(wave) * 0.08F / 4096.0F);
            tint_r = std::min(255, tint_r + static_cast<int>(strength * 46.0F));
            tint_g = std::min(255, tint_g + static_cast<int>(strength * 24.0F));
            tint_b = std::max(0, tint_b - static_cast<int>(strength * 8.0F));
        }
        // Paper-Mario style directional left-vs-right rim shading along billboard
        // edges (zero extra vertices) for stronger 3D volume on the tactical board.
        const std::uint32_t top_left_tint = pack_rgba(
            static_cast<unsigned>(std::clamp(tint_r + 12, 0, 255)),
            static_cast<unsigned>(std::clamp(tint_g + 10, 0, 255)),
            static_cast<unsigned>(std::clamp(tint_b + 4, 0, 255)));
        const std::uint32_t top_right_tint = pack_rgba(
            static_cast<unsigned>(std::clamp(tint_r * 238 / 255, 0, 255)),
            static_cast<unsigned>(std::clamp(tint_g * 242 / 255, 0, 255)),
            static_cast<unsigned>(std::clamp(tint_b + 6, 0, 255)));
        const std::uint32_t foot_left_tint = pack_rgba(
            static_cast<unsigned>(std::clamp(tint_r * 236 / 255, 0, 255)),
            static_cast<unsigned>(std::clamp(tint_g * 238 / 255, 0, 255)),
            static_cast<unsigned>(std::clamp(tint_b * 242 / 255, 0, 255)));
        const std::uint32_t foot_right_tint = pack_rgba(
            static_cast<unsigned>(std::clamp(tint_r * 218 / 255, 0, 255)),
            static_cast<unsigned>(std::clamp(tint_g * 224 / 255, 0, 255)),
            static_cast<unsigned>(std::clamp(tint_b * 236 / 255, 0, 255)));
        if (has_directional_board_art(unit) &&
            (screen_heading(facing) == view::BoardHeading::north || screen_heading(facing) == view::BoardHeading::south)) {
            facing_left = false;
        }
        const std::int16_t left_u = facing_left ? uv_end : 0;
        const std::int16_t right_u = facing_left ? 0 : uv_end;
        set_vertex(board.units, first + 0U, cx - right_x, bottom, cz - right_z, foot_left_tint, left_u, uv_end, normal);
        set_vertex(board.units, first + 1U, cx + right_x, bottom, cz + right_z, foot_right_tint, right_u, uv_end, normal);
        set_vertex(board.units, first + 2U, cx + right_x + top_sway + travel_lean_x, bottom + sprite_height, cz + right_z + top_sway + travel_lean_z, top_right_tint, right_u, 0, normal);
        set_vertex(board.units, first + 3U, cx - right_x + top_sway + travel_lean_x, bottom + sprite_height, cz - right_z + top_sway + travel_lean_z, top_left_tint, left_u, 0, normal);
        board.unit_hud[board.unit_count] = {
            unit.id,
            cx, static_cast<std::int16_t>(bottom + sprite_height + 2), cz,
            unit.health, unit.maximum_health,
            unit.side == sim::Side::first
                ? static_cast<std::uint8_t>(unit.local_player > 1U ? 1U : 0U)
                : std::uint8_t{2U},
            unit.has_acted && snapshot.active_side == unit.side
        };
        const float dx = cx - camera_x;
        const float dz = cz - camera_z;
        const float score = motion.active && motion.unit == unit.id ? -2.0F
            : unit.id == selected_one || unit.id == selected_two || unit.id == battle_ui.actor
                ? -1.0F : dx * dx + dz * dz;
        const std::int16_t shadow_radius = static_cast<std::int16_t>(
            std::max(12, 16 - (walk_bob + ready_bob) / 2));
        const auto shadow_alpha = static_cast<std::uint8_t>(std::clamp(88 - (walk_bob + ready_bob) * 3, 52, 88));
        board.shadows.add(cx, static_cast<std::int16_t>(lift + 1), cz, shadow_radius, score, shadow_alpha);
        if (!combat.active && (unit.id == selected_one || unit.id == selected_two)) {
            const int pulse = combat.reduced_motion ? 0 : view::ambient_wave_q12(frame_count / 2U, 5U) * 16 / 4096;
            board.shadows.add_halo(cx, static_cast<std::int16_t>(lift + 2), cz, static_cast<std::uint8_t>(82 + pulse));
        }
        if (unit.id == board.rowan_id) {
            board.rowan_x = unit.position.x;
            board.rowan_y = unit.position.y;
            board.rowan_health = unit.health;
        }
        ++board.unit_count;
    }
}

void cursor_quad(
    std::size_t first,
    std::int16_t x0,
    std::int16_t z0,
    std::int16_t x1,
    std::int16_t z1,
    std::int16_t floor,
    std::uint32_t colour
) {
    const fm_vec3_t up = {{0.0F, 1.0F, 0.0F}};
    const std::uint16_t normal = t3d_vert_pack_normal(&up);
    set_vertex(board.cursor, first + 0U, x0, floor, z0, colour, 0, 0, normal);
    set_vertex(board.cursor, first + 1U, x1, floor, z0, colour, 0, 0, normal);
    set_vertex(board.cursor, first + 2U, x1, floor, z1, colour, 0, 0, normal);
    set_vertex(board.cursor, first + 3U, x0, floor, z1, colour, 0, 0, normal);
}

void cursor_mark(std::size_t first, int cx, int cz, int floor, int forward_x, int forward_z,
                 const std::array<std::array<int, 2>, 4>& corners, std::uint32_t colour) {
    const fm_vec3_t up = {{0, 1, 0}};
    const auto normal = t3d_vert_pack_normal(&up);
    for (unsigned i = 0; i < corners.size(); ++i) {
        const auto [along, across] = corners[i];
        set_vertex(board.cursor, first + i, cx + along * forward_x - across * forward_z, floor,
            cz + along * forward_z + across * forward_x, colour, 0, 0, normal);
    }
}

// Movement highlights need space for the current legal range, not every cell
// in the campaign's largest map. Grow only when a larger range is selected.
void reserve_cursor_vertices(std::size_t required) {
    assert(required <= kCursorVertexCount);
    if (required <= board.cursor_vertex_capacity) return;
    const auto capacity = std::min(kCursorVertexCount, (required + 255U) / 256U * 256U);
    const auto bytes = sizeof(T3DVertPacked) * (capacity / 2U);
    auto* replacement = static_cast<T3DVertPacked*>(malloc_uncached(bytes));
    assertf(replacement, "Movement highlights exceed available Nintendo 64 memory");
    // Earlier command lists can still reference the old uncached arena.
    rspq_wait();
    if (board.cursor) free_uncached(board.cursor);
    board.cursor = replacement;
    board.cursor_vertex_capacity = capacity;
    debugf("GRANDLEON_N64_HIGHLIGHT_BUFFER vertices=%lu bytes=%lu\n",
           static_cast<unsigned long>(capacity), static_cast<unsigned long>(bytes));
}

bool board_cell_visible(sim::Position tile) {
    const auto cell = static_cast<std::size_t>(tile.y) *
        board.content->definition.width + static_cast<std::size_t>(tile.x);
    const auto& sight = board.game.snapshot().player_sight;
    if (!sight.empty()) return cell < sight.size() && sight[cell] == sim::SightTile::visible;
    return board.visibility_revealed[cell] || !visibility_hidden(cell);
}

#ifdef GRANDLEON_PYRITE_HISTORY_TRIAL
void record_battle_history(const sim::EncounterSnapshot& before, const std::vector<sim::Event>& events) {
    const auto visible = [&](sim::Position position) {
        return position.x >= 0 && position.y >= 0 && position.x < before.width &&
            position.y < before.height && board_cell_visible(position);
    };
    const auto unit = [&](sim::UnitId id) -> const sim::UnitSnapshot* {
        const auto match = std::find_if(before.units.begin(), before.units.end(), [id](const auto& entry) {
            return entry.id == id && sim::on_board(entry);
        });
        return match == before.units.end() ? nullptr : &*match;
    };
    for (const auto& event : events) {
        const bool strike = event.type == sim::EventType::unit_damaged;
        if ((!strike && event.type != sim::EventType::unit_restored &&
             event.type != sim::EventType::attack_missed) || !event.related_unit_id) continue;
        const auto* source = unit(event.related_unit_id);
        const auto* target = unit(event.unit_id);
        // Capture before refreshing the snapshot so defeated units remain nameable
        // and a reveal caused by this action cannot disclose a concealed attacker.
        if (!source || !target || !visible(source->position) ||
            !visible(target->position) || !visible(event.position)) continue;
        battle_history.rows[battle_history.next] = {
            {source->id, source->unit_type_id}, {target->id, target->unit_type_id},
            event.type, event.amount, strike ? event.applied_damage() : static_cast<std::int16_t>(0),
        };
        battle_history.next = (battle_history.next + 1U) % battle_history.rows.size();
        if (battle_history.count < battle_history.rows.size()) ++battle_history.count;
    }
}
#endif

sim::UnitId hovered_enemy(std::uint8_t player) {
    const auto cursor = board.game.cursor(player);
    if (!board_cell_visible(cursor)) return 0U;
    for (const auto& unit : board.game.snapshot().units) {
        if (unit.side == sim::Side::second && sim::on_board(unit) &&
            unit.position == cursor) return unit.id;
    }
    return 0U;
}

bool can_preview_threat() {
    const auto& snapshot = board.game.snapshot();
    return !snapshot.deploying && snapshot.outcome == sim::Outcome::ongoing &&
        snapshot.active_side == sim::Side::first &&
        battle_ui.phase == BattleUiPhase::board && !motion.active &&
        !combat.active && !battle_moment.active && !conversation_menu.active() &&
        !stage_overview.active();
}

const sim::UnitSnapshot* find_unit(sim::UnitId id);

void build_weapon_reach(const sim::UnitSnapshot& actor, sim::ContentId chosen,
                        std::vector<sim::Position>& tiles) {
    tiles.clear();
    const auto& encounter = board.game.encounter();
    const auto& snapshot = board.game.snapshot();
    const sim::AimedGesture strike{sim::Gesture::strike, chosen, 0
#ifdef GRANDLEON_WEAPON_CONDITION
        , battle_ui.weapon_copy
#endif
    };
    if (!sim::gesture_available(snapshot, actor.id, strike,
            encounter.weapons(), encounter.abilities())) return;
    int minimum = actor.minimum_reach, maximum = actor.maximum_reach;
    if (chosen) {
        const auto& weapons = encounter.weapons();
        const auto weapon = std::find_if(weapons.begin(), weapons.end(),
            [chosen](const auto& item) { return item.id == chosen; });
        if (weapon == weapons.end()) return;
        minimum = weapon->minimum_reach;
        maximum = sim::widened_reach(weapon->maximum_reach, actor.reach_bonus);
    }
    const int top = std::max(0, actor.position.y - maximum);
    const int bottom = std::min<int>(snapshot.height - 1, actor.position.y + maximum);
    for (int y = top; y <= bottom; ++y) {
        const int dy = std::abs(y - actor.position.y);
        const int span = maximum - dy;
        const int left = std::max(0, actor.position.x - span);
        const int right = std::min<int>(snapshot.width - 1, actor.position.x + span);
        for (int x = left; x <= right; ++x) {
            const sim::Position tile{static_cast<std::int16_t>(x), static_cast<std::int16_t>(y)};
            if (dy + std::abs(x - actor.position.x) >= minimum && board_cell_visible(tile)) tiles.push_back(tile);
        }
    }
    debugf("PYRITE_WEAPON_AIM min=%d max=%d tiles=%u\n", minimum, maximum, static_cast<unsigned>(tiles.size()));
}

void build_cursor_vertices() {
    const auto width = board.content->definition.width;
    const auto height = board.content->definition.height;
    const sim::EncounterSnapshot& snapshot = board.game.snapshot();
    const std::uint8_t active = board.game.active_player();
    const sim::UnitId selected = board.game.selected(active);
    const bool striking = battle_ui.phase == BattleUiPhase::attack_target;
    const auto reach_actor = snapshot.deploying ? 0U : striking ? battle_ui.actor : selected;
    const auto commands = board.game.accepted_commands();
    if (board.reach_actor != reach_actor || board.reach_commands != commands ||
        board.painting_weapon_reach != striking || (striking && (board.painted_weapon != battle_ui.weapon
#ifdef GRANDLEON_WEAPON_CONDITION
            || board.painted_weapon_copy != battle_ui.weapon_copy
#endif
        ))) {
        board.reach_actor = reach_actor;
        board.reach_commands = commands;
        board.painting_weapon_reach = striking;
        board.painted_weapon = battle_ui.weapon;
#ifdef GRANDLEON_WEAPON_CONDITION
        board.painted_weapon_copy = battle_ui.weapon_copy;
#endif
        if (striking) {
            if (const auto* actor = find_unit(reach_actor))
                build_weapon_reach(*actor, battle_ui.weapon, board.reach_tiles);
            else board.reach_tiles.clear();
        } else {
            board.reach_tiles = reach_actor != 0U
                ? sim::reachable_tiles(snapshot, reach_actor) : std::vector<sim::Position>{};
        }
    }
    const bool aiming = battle_ui.phase == BattleUiPhase::ability_target;
    if (aiming) {
        const auto centre = board.game.cursor(battle_ui.player);
        if (board.area_actor != battle_ui.actor || board.area_ability != battle_ui.ability ||
            board.area_centre != centre || board.area_commands != commands) {
            board.area_actor = battle_ui.actor;
            board.area_ability = battle_ui.ability;
            board.area_centre = centre;
            board.area_commands = commands;
            const auto& abilities = board.game.encounter().abilities();
            board.area_preview.clear();
            board.area_targets.clear();
            const auto cast = sim::forecast_ability(snapshot, battle_ui.actor, battle_ui.ability, centre, 0U, abilities);
            if (board_cell_visible(centre) && cast) {
                board.area_restores = cast.kind == sim::AbilityKind::restore;
                board.area_preview = sim::area_tiles(snapshot, battle_ui.ability, centre, abilities);
                std::erase_if(board.area_preview, [](auto tile) { return !board_cell_visible(tile); });
                if (!board.area_preview.empty()) {
                    for (const auto& unit : snapshot.units) {
                        if (!sim::on_board(unit) || !board_cell_visible(unit.position)) continue;
                        const auto hit = sim::forecast_ability(snapshot, battle_ui.actor,
                            battle_ui.ability, centre, unit.id, abilities);
                        if (hit && hit.covered && !hit.spared) {
                            board.area_targets.push_back({unit.id, hit.target_health_after});
                        }
                    }
                    debugf("PYRITE_AREA_AIM centre=%d,%d tiles=%u targets=%u\n", centre.x, centre.y,
                        static_cast<unsigned>(board.area_preview.size()), static_cast<unsigned>(board.area_targets.size()));
                }
            }
        }
    } else {
        board.area_actor = 0U;
    }
    const auto& highlights = aiming ? board.area_preview : snapshot.deploying && !board.scouting
        ? snapshot.deployment_tiles : board.reach_tiles;
    const bool show_threat = can_preview_threat();
    if (show_threat) {
        if (board.threat_snapshot_commands != commands) {
            board.threat.invalidate();
            board.threat_snapshot_commands = commands;
        }
        const auto& encounter = board.game.encounter();
        board.threat.refresh(snapshot, hovered_enemy(active), encounter.weapons(),
            encounter.abilities(), board_cell_visible);
    }
    const auto& threat = board.threat.tiles();
    std::bitset<kMaxCells> highlighted_cells;
    for (const auto tile : highlights) highlighted_cells[tile.y * width + tile.x] = true;
    const auto highlighted = [&](int x, int y) {
        return x >= 0 && y >= 0 && x < width && y < height &&
            highlighted_cells[y * width + x];
    };
    const auto perimeter = [&](sim::Position tile) {
        return (!highlighted(tile.x, tile.y - 1) ? 1U : 0U) |
            (!highlighted(tile.x, tile.y + 1) ? 2U : 0U) |
            (!highlighted(tile.x - 1, tile.y) ? 4U : 0U) |
            (!highlighted(tile.x + 1, tile.y) ? 8U : 0U);
    };
    // Cache the legal 3D movement path ribbon from selected unit to hovered tile.
    const sim::Position active_cursor = board.game.cursor(active);
    if (aiming || striking || reach_actor == 0U || snapshot.deploying || motion.active ||
        !highlighted(active_cursor.x, active_cursor.y)) {
        board.path_preview_actor = 0U;
        board.path_preview.clear();
    } else if (board.path_preview_actor != reach_actor ||
               board.path_preview_cursor != active_cursor ||
               board.path_preview_commands != commands) {
        board.path_preview_actor = reach_actor;
        board.path_preview_cursor = active_cursor;
        board.path_preview_commands = commands;
        board.path_preview.clear();
        const sim::UnitSnapshot* mover = nullptr;
        for (const sim::UnitSnapshot& u : snapshot.units) {
            if (u.id == reach_actor && sim::on_board(u)) { mover = &u; break; }
        }
        if (mover != nullptr && mover->position != active_cursor) {
            auto route = sim::movement_route(snapshot, reach_actor, active_cursor);
            if (!route.tiles.empty()) {
                board.path_preview_cost = route.cost;
                board.path_preview = std::move(route.tiles);
                board.path_preview.insert(board.path_preview.begin(), mover->position);
            }
        }
    }
    const std::size_t path_vertices = board.path_preview.size() > 1U
        ? (board.path_preview.size() - 1U) * 8U + 4U : 0U;
    std::size_t reach_vertices = highlights.size() * 4U;
    for (const auto tile : highlights) reach_vertices += std::bitset<4>(perimeter(tile)).count() * 4U;
    const bool show_area = aiming && !board.area_preview.empty();
    const auto local_players = board.game.local_players();
    reserve_cursor_vertices(reach_vertices + (show_area ? 8U : 0U) +
                            path_vertices +
                            (show_threat ? threat.size() * kThreatVerticesPerCell : 0U) +
                            local_players * kCursorVerticesPerPlayer);
    constexpr std::int16_t outer = kHalfCell - 2;
    constexpr std::int16_t inner = kHalfCell - 5;
    const int pulse_wave = combat.reduced_motion ? 0
        : view::ambient_wave_q12(frame_count, 0U);
    const std::uint8_t threat_alpha = static_cast<std::uint8_t>(
        std::clamp(100 + pulse_wave * 18 / 4096, 80, 122));
    const std::uint8_t reach_fill_alpha = static_cast<std::uint8_t>(
        std::clamp(44 + pulse_wave * 12 / 4096, 30, 58));
    const std::int16_t cursor_pulse = static_cast<std::int16_t>(
        combat.reduced_motion ? 0 : (pulse_wave * 2 / 4096));
    std::size_t first = 0U;
    if (show_threat) {
        for (const auto tile : threat) {
            if (!board_cell_visible(tile)) continue;
            const std::size_t cell = static_cast<std::size_t>(tile.y) * width + static_cast<std::size_t>(tile.x);
            const auto floor = static_cast<std::int16_t>(
                walkable_surface_height(cell) + 2);
            const auto cx = world_x(tile.x, width);
            const auto cz = world_z(tile.y, height);
            cursor_quad(first, cx - outer, cz - outer, cx + outer, cz + outer, floor,
                pack_rgba(246U, 116U, 92U, threat_alpha));
            first += kThreatVerticesPerCell;
        }
    }
    const auto ring_at = [&](std::int16_t cx, std::int16_t cz, std::int16_t floor,
                             std::uint32_t colour, bool fill, unsigned edges, std::int16_t expand,
                             bool diagonal = false) {
        if (fill) {
            cursor_quad(first, cx - kHalfCell, cz - kHalfCell, cx + kHalfCell, cz + kHalfCell, floor,
                (colour & 0xffffff00U) | reach_fill_alpha);
            first += 4U;
        }
        const auto edge = [&](bool show, int x0, int z0, int x1, int z1) {
            if (!show) return;
            if (diagonal) {
                // Rotate and scale together so the diamond stays inside the tile.
                const auto corner = [](int x, int z) {
                    return std::array{(x - z) / 2, (x + z) / 2};
                };
                cursor_mark(first, cx, cz, floor, 1, 0,
                    {{corner(x0, z0), corner(x1, z0), corner(x1, z1), corner(x0, z1)}}, colour);
            } else {
                cursor_quad(first, cx + x0, cz + z0, cx + x1, cz + z1, floor, colour);
            }
            first += 4U;
        };
        const std::int16_t span = static_cast<std::int16_t>((fill ? kHalfCell : outer) + expand);
        const std::int16_t in = static_cast<std::int16_t>(inner + expand - (diagonal ? 2 : 0));
        const std::int16_t vertical = fill ? kHalfCell : in;
        edge(edges & 1U, -span, -span, span, -in);
        edge(edges & 2U, -span, in, span, span);
        edge(edges & 4U, -span, -vertical, -in, vertical);
        edge(edges & 8U, in, -vertical, span, vertical);
    };
    const auto ring = [&](sim::Position tile, std::uint32_t colour, bool fill) {
        const std::size_t cell = static_cast<std::size_t>(tile.y) * width + static_cast<std::size_t>(tile.x);
        const std::int16_t floor = static_cast<std::int16_t>(
            walkable_surface_height(cell) + 3);
        ring_at(world_x(tile.x, width), world_z(tile.y, height), floor, colour, fill,
            fill ? perimeter(tile) : 15U, 0);
    };
    const std::uint32_t reach_colour = active == 0U
        ? pack_rgba(104U, 207U, 231U, 185U) : pack_rgba(235U, 147U, 184U, 185U);
    const auto area_colour = board.area_restores ? pack_rgba(118, 244, 178, 225) : pack_rgba(229, 159, 254, 225);
    for (const sim::Position tile : highlights) {
        ring(tile, aiming ? area_colour : striking ? pack_rgba(247, 145, 88, 218) : reach_colour, true);
    }
    // The centre mark distinguishes healing (+) from damage (×), even in monochrome.
    if (show_area) {
        const auto centre = board.area_centre;
        const int cx = world_x(centre.x, width), cz = world_z(centre.y, height);
        const int floor = walkable_surface_height(centre.y * width + centre.x) + 5;
        for (unsigned arm = 0; arm < 2; ++arm) {
            const int forward_x = board.area_restores ? !arm : (arm ? -1 : 1);
            const int forward_z = board.area_restores ? arm : 1;
            cursor_mark(first, cx, cz, floor, forward_x, forward_z,
                {{{-10,-2}, {10,-2}, {10,2}, {-10,2}}}, area_colour);
            first += 4U;
        }
    }
    // Animated golden 3D path preview ribbon marching toward the destination tile.
    if (board.path_preview.size() > 1U) {
        const std::uint32_t flow_step = combat.reduced_motion ? 0U : ((frame_count / 6U) % board.path_preview.size());
        for (std::size_t i = 0; i + 1U < board.path_preview.size(); ++i) {
            const sim::Position a = board.path_preview[i];
            const sim::Position b = board.path_preview[i + 1U];
            const std::size_t ca = static_cast<std::size_t>(a.y) * width + static_cast<std::size_t>(a.x);
            const std::size_t cb = static_cast<std::size_t>(b.y) * width + static_cast<std::size_t>(b.x);
            const std::int16_t fa = static_cast<std::int16_t>(
                walkable_surface_height(ca) + 4);
            const std::int16_t fb = static_cast<std::int16_t>(
                walkable_surface_height(cb) + 4);
            // Each half sits on its own tile, including bridge decks and raised ground.
            const std::int16_t ax = world_x(a.x, width), az = world_z(a.y, height);
            const std::int16_t bx = world_x(b.x, width), bz = world_z(b.y, height);
            const bool lit = (i + 1U) == flow_step || (i == flow_step);
            const std::uint32_t seg_col = lit
                ? pack_rgba(255U, 242U, 168U, 220U) : pack_rgba(232U, 194U, 102U, 175U);
            const int mx = (ax + bx) / 2, mz = (az + bz) / 2;
            const int half_x = ax == bx ? 4 : 0, half_z = az == bz ? 4 : 0;
            cursor_quad(first, std::min<int>(ax, mx) - half_x, std::min<int>(az, mz) - half_z,
                std::max<int>(ax, mx) + half_x, std::max<int>(az, mz) + half_z, fa, seg_col);
            cursor_quad(first + 4U, std::min<int>(mx, bx) - half_x, std::min<int>(mz, bz) - half_z,
                std::max<int>(mx, bx) + half_x, std::max<int>(mz, bz) + half_z, fb, seg_col);
            first += 8U;
        }
        // Bright pulsing destination cap on the hovered landing tile (amber/crimson if inside enemy threat)
        const sim::Position dest = board.path_preview.back();
        const std::size_t cd = static_cast<std::size_t>(dest.y) * width + static_cast<std::size_t>(dest.x);
        const std::int16_t df = static_cast<std::int16_t>(
            walkable_surface_height(cd) + 5);
        const std::int16_t dx = world_x(dest.x, width), dz = world_z(dest.y, height);
        const auto previous = board.path_preview[board.path_preview.size() - 2];
        const bool risky = std::find(board.threat.tiles().begin(), board.threat.tiles().end(), dest) != board.threat.tiles().end();
        const std::uint32_t dest_col = risky ? pack_rgba(255U, 108U, 82U, 240U) : pack_rgba(255U, 248U, 186U, 235U);
        cursor_mark(first, dx, dz, df, dest.x - previous.x, dest.y - previous.y,
            {{{14,0}, {-8,10}, {-3,0}, {-8,-10}}}, dest_col);
        first += 4U;
    }
    const bool shared_cursor = local_players == 2U && board.game.cursor(0U) == board.game.cursor(1U);
    for (std::uint8_t player = 0U; player < local_players; ++player) {
        const sim::Position cursor = board.game.cursor(player);
        const std::size_t cell = static_cast<std::size_t>(cursor.y) * width + static_cast<std::size_t>(cursor.x);
        const float target_x = static_cast<float>(world_x(cursor.x, width));
        const float target_z = static_cast<float>(world_z(cursor.y, height));
        const float target_y = static_cast<float>(
            walkable_surface_height(cell) + 3);
        auto& smooth = board.smooth_cursors[player];
        if (!smooth.valid || combat.reduced_motion) {
            smooth = {target_x, target_y, target_z, true};
        } else {
            smooth.x = mix(smooth.x, target_x, 0.42F);
            smooth.y = mix(smooth.y, target_y, 0.42F);
            smooth.z = mix(smooth.z, target_z, 0.42F);
            if (std::fabs(target_x - smooth.x) < 0.75F) smooth.x = target_x;
            if (std::fabs(target_y - smooth.y) < 0.75F) smooth.y = target_y;
            if (std::fabs(target_z - smooth.z) < 0.75F) smooth.z = target_z;
        }
        const bool targeting = battle_ui.player == player && (
            battle_ui.phase == BattleUiPhase::attack_target ||
            battle_ui.phase == BattleUiPhase::ability_target ||
            battle_ui.phase == BattleUiPhase::talk_target);
        const bool selected_unit = board.game.selected(player) != 0U;
        const std::uint32_t accent = player == 0U
            ? pack_rgba(104U, 207U, 231U) : pack_rgba(235U, 147U, 184U);
        const std::uint32_t cursor_colour = targeting && show_area ? area_colour : targeting ? pack_rgba(243U, 139U, 102U) :
            (selected_unit || local_players == 2U ? accent : pack_rgba(240U, 208U, 128U));
        const auto cx = static_cast<std::int16_t>(std::round(smooth.x));
        const auto cz = static_cast<std::int16_t>(std::round(smooth.z));
        const auto floor = static_cast<std::int16_t>(std::round(smooth.y));
        const auto expand = static_cast<std::int16_t>(cursor_pulse - (shared_cursor && player == 1U ? 5 : 0));
        ring_at(cx, cz, floor, cursor_colour, false, 15U, expand, player == 1U);
        const sim::UnitId actor_id = selected_unit ? board.game.selected(player)
            : (battle_ui.player == player ? battle_ui.actor : 0U);
        for (const sim::UnitSnapshot& unit : snapshot.units) {
            if (unit.id == actor_id && sim::on_board(unit) && unit.position != cursor) {
                ring(unit.position, accent, false);
                break;
            }
        }
    }
    assert(first <= board.cursor_vertex_capacity);
    board.cursor_vertex_count = first;
}

// Reserve the largest reachable map while the heap is still contiguous.
// Every encounter reuses the same ground and roof buffers.
void allocate_terrain_vertices() {
    constexpr auto cells = grandleon_project_max_map_cells;
    static_assert(cells > 0U && cells <= kMaxCells);
    constexpr auto covered = grandleon_project_max_visibility_cells;
    static_assert(covered <= cells);
    constexpr auto terrain_vertices = cells * kCellVertexCount;
    constexpr auto visibility_vertices = covered * kCellVertexCount;
    constexpr auto bytes = sizeof(T3DVertPacked) * (terrain_vertices + visibility_vertices) / 2U;
    static_assert(bytes <= cells * pr::target_budget::nintendo64_terrain_bytes_per_cell);
    board.cells = static_cast<T3DVertPacked*>(malloc_uncached(bytes));
    assertf(board.cells, "Authored terrain exceeds available Nintendo 64 memory");
    board.visibility = board.cells + terrain_vertices / 2U;
    debugf("GRANDLEON_N64_TERRAIN_BUFFER cells=%lu bytes=%lu visibility_cells=%lu\n",
           static_cast<unsigned long>(cells), static_cast<unsigned long>(bytes),
           static_cast<unsigned long>(covered));
}

void load_combat_backdrop(const char* path) {
    if (path == board.combat_backdrop_path) return;
    if (board.combat_backdrop) {
        rspq_wait();
        // Clear libdragon's sprite metadata cache before replacing the data
        // at the same address. The borrowed buffer remains ours.
        sprite_free(board.combat_backdrop);
        board.combat_backdrop = nullptr;
    }
    int size = dfs_rom_size(path + sizeof("rom:") - 1U);
    std::FILE* file = std::fopen(path, "rb");
    assertf(file && size > 0, "Could not open combat backdrop %s", path);
    int capacity = board.combat_backdrop_capacity;
    const bool loaded = asset_loadf_into(file, &size, board.combat_backdrop_buffer, &capacity);
    std::fclose(file);
    assertf(loaded, "Reserved combat backdrop buffer is too small for %s", path);
    board.combat_backdrop = sprite_load_buf(board.combat_backdrop_buffer, size);
    assert(board.combat_backdrop);
    board.combat_backdrop_path = path;
}

const char* resolved_stage_backdrop_path(std::size_t stage_index) {
    if (board.has_expansion_pak && stage_index < grandleon_project_backdrop_hq_paths.size() &&
        grandleon_project_backdrop_hq_paths[stage_index] != nullptr) {
        return grandleon_project_backdrop_hq_paths[stage_index];
    }
    return grandleon_project_backdrop_paths[stage_index];
}

const char* resolved_dialogue_plate_path(std::size_t backdrop) {
    if (board.has_expansion_pak && backdrop < grandleon_project_dialogue_hq_plates.size() &&
        grandleon_project_dialogue_hq_plates[backdrop] != nullptr) {
        return grandleon_project_dialogue_hq_plates[backdrop];
    }
    if (backdrop < grandleon_project_dialogue_plates.size()) {
        return grandleon_project_dialogue_plates[backdrop];
    }
    return nullptr;
}

const char* resolved_title_backdrop_path() {
    if (board.has_expansion_pak && grandleon_title_backdrop_hq_path != nullptr) {
        return grandleon_title_backdrop_hq_path;
    }
    return grandleon_title_backdrop_path;
}

void reserve_combat_backdrop() {
    // Query the in-place decode size before gameplay can fragment the heap.
    // On 8 MiB Expansion Pak, stream 16-bit RGBA16 true-color backdrops;
    // on base 4 MiB consoles, keep compact 8-bit CI8 backdrops.
    const auto consider = [](const char* path) {
        if (!path) return;
        int size = dfs_rom_size(path + sizeof("rom:") - 1U);
        std::FILE* file = std::fopen(path, "rb");
        assertf(file && size > 0, "Could not open backdrop %s", path);
        int required = 0;
        (void)asset_loadf_into(file, &size, nullptr, &required);
        std::fclose(file);
        board.combat_backdrop_capacity = std::max(board.combat_backdrop_capacity, required);
    };
    for (std::size_t i = 0U; i < grandleon_project_backdrop_paths.size(); ++i) {
        consider(resolved_stage_backdrop_path(i));
    }
    for (std::size_t i = 0U; i < grandleon_project_dialogue_plates.size(); ++i) {
        consider(resolved_dialogue_plate_path(i));
    }
    if (const char* title_bg = resolved_title_backdrop_path()) consider(title_bg);
    assert(board.combat_backdrop_capacity > 0);
    board.combat_backdrop_buffer = memalign(ASSET_ALIGNMENT_MIN, board.combat_backdrop_capacity);
    assertf(board.combat_backdrop_buffer, "Combat backdrop exceeds available Nintendo 64 memory");
    debugf("GRANDLEON_N64_PROFILE mode=%s ram=%lu backdrop_bytes=%d\n",
           board.has_expansion_pak ? "expansion_8mb" : "base_4mb",
           static_cast<unsigned long>(get_memory_size()),
           board.combat_backdrop_capacity);
    board.stage_combat_backdrop_path = resolved_stage_backdrop_path(0U);
    const char* initial_bg = resolved_title_backdrop_path();
    load_combat_backdrop(initial_bg != nullptr ? initial_bg : board.stage_combat_backdrop_path);
}

void load_runtime_board() {
    const bool loaded = board.runtime.load_package("rom:/game.gpk");
    assertf(
        loaded,
        "Authored project runtime load failed: %u",
        static_cast<unsigned>(board.runtime.error())
    );
    const pr::PresentationLoadResult presentation = pr::load_presentation(
        board.runtime.package()
    );
    assertf(static_cast<bool>(presentation), "Project presentation is malformed");
    board.presentation = presentation.presentation;
    allocate_terrain_vertices();
    board.ground = static_cast<T3DVertPacked*>(malloc_uncached(
        sizeof(T3DVertPacked) * (kGroundVertexCount / 2U)));
    board.apron = static_cast<T3DVertPacked*>(malloc_uncached(
        sizeof(T3DVertPacked) * (grandleon_project_max_apron_cells * kCellVertexCount / 2U)));
    board.has_expansion_pak = get_memory_size() >= 8 * 1024 * 1024;
    const auto tree_capacity = board.has_expansion_pak ? kMaxTrees : kBaseTrees;
    board.trees = static_cast<T3DVertPacked*>(malloc_uncached(
        sizeof(T3DVertPacked) * (tree_capacity * kTreeVertexCount / 2U)));
    board.landmark = static_cast<T3DVertPacked*>(malloc_uncached(
        sizeof(T3DVertPacked) * (kMaxLandmarkVertices / 2U)));
    board.units = static_cast<T3DVertPacked*>(malloc_uncached(
        sizeof(T3DVertPacked) * (kMaxUnits * kUnitVertexCount / 2U)));
    reserve_cursor_vertices(kCursorVerticesPerPlayer * 2U);
    assert(board.ground && board.apron &&
        board.trees && board.landmark && board.units && board.cursor);
    // Enable N64 Video Interface divot filter alongside coverage AA + dedither
    // (configured in scene.json filter=4) to eliminate 1px triangle speckles.
    vi_set_divot(true);
    board.terrain = sprite_load("rom:/material_atlas.sprite");
    board.surface_detail = sprite_load("rom:/surface_detail.sprite");
    board.tree_detail = sprite_load("rom:/tree_detail.sprite");
    board.cliff_rock = sprite_load("rom:/cliff_rock.sprite");
    board.bridge_wood = sprite_load("rom:/bridge_wood.sprite");
    board.particle_atlas = sprite_load("rom:/particle_atlas.sprite");
    board.combat_vfx = sprite_load("rom:/combat_vfx.sprite");
    board.title_logo = sprite_load("rom:/title_logo.sprite");
    reserve_combat_backdrop();
    assertf(board.shadows.open("rom:/soft_shadow.sprite"), "Soft shadow asset failed");
    board.particles.set_dense(board.has_expansion_pak);
    assertf(board.particles.open(board.particle_atlas), "Particle arena failed");
    board.combat_shadow = board.shadows.sprite();
    char path[64]{};
    // Unit sprites load per-stage in configure_campaign_board() and close
    // poses load on demand, keeping ~150+ KiB of base RDRAM free for CI8 maps.
    board.art = {};
    wav64_open(&board.ambience, "rom:/ambience.wav64");
    wav64_open(&board.ui_cue, "rom:/ui_cue.wav64");
    wav64_open(&board.impact_cue, "rom:/impact_cue.wav64");
    wav64_open(&board.victory_cue, "rom:/victory_cue.wav64");
    for (unsigned index = 0; index < board.music.size(); ++index) {
        std::snprintf(path, sizeof path, "rom:/music_%u.wav64", index + 1U);
        wav64_open(&board.music[index], path);
    }
    const char* cue_names[] = {"blade", "bow", "heavy", "arcane", "healing", "miss"};
    for (unsigned index = 0; index < board.combat_cues.size(); ++index) {
        std::snprintf(path, sizeof path, "rom:/%s_cue.wav64", cue_names[index]);
        wav64_open(&board.combat_cues[index], path);
    }
    constexpr const char* interaction_names[] = {"focus", "cancel", "refuse", "move", "dialogue", "defeat"};
    for (unsigned index = 0; index < board.interaction_cues.size(); ++index) {
        std::snprintf(path, sizeof path, "rom:/%s_cue.wav64", interaction_names[index]);
        wav64_open(&board.interaction_cues[index], path);
    }
    assert(board.terrain && board.surface_detail && board.tree_detail &&
           board.cliff_rock && board.bridge_wood && board.particle_atlas &&
           board.combat_backdrop && board.combat_shadow);
    board.settlement.set_materials(board.bridge_wood, board.tree_detail, board.surface_detail);
    board.modular_castle.set_materials(board.bridge_wood, board.surface_detail);
    board.keep.set_materials(board.bridge_wood, board.surface_detail);
    board.loaded = true;
    debugf(
        "GRANDLEON_RENDERER identity=pyrite-tiny3d fallback=none "
        "surroundings=package hud_default=off\n"
    );
    debugf(
        "GRANDLEON_PYRITE_RUNTIME game=%s campaign=%s package=%lu "
        "drawings=%lu renderer=pyrite-tiny3d\n",
        grandleon_project_game_id, grandleon_project_campaign_source,
        static_cast<unsigned long>(board.runtime.package_size()),
        static_cast<unsigned long>(board.art.size())
    );
}

bool load_battle_moment_dialogue() {
    while (battle_moment.dialogue_index <
           battle_moment.dialogue_ids.size()) {
        const pr::DialogueLoadResult loaded = pr::load_dialogue(
            board.runtime.package(),
            battle_moment.dialogue_ids[battle_moment.dialogue_index]
        );
        if (loaded && !loaded.dialogue.lines.empty()) {
            battle_moment.dialogue = loaded.dialogue;
            battle_moment.line_index = 0U;
            battle_moment.text_offset = battle_moment.text_next = 0U;
            battle_moment.text_more = false;
            battle_moment.active = true;
            battle_moment.next_automatic_frame = frame_count + 75U;
            debugf(
                "CHECKPOINT PYRITE_BATTLE_MOMENT dialogue=%llu lines=%lu\n",
                battle_moment.dialogue.id,
                static_cast<unsigned long>(battle_moment.dialogue.lines.size())
            );
            return true;
        }
        ++battle_moment.dialogue_index;
    }
    if (battle_moment.active) debugf("CHECKPOINT PYRITE_BATTLE_MOMENT_DONE\n");
    battle_moment = {};
    return false;
}

void queue_battle_moments(
    pr::MomentTrigger trigger,
    std::uint64_t placement_id = 0U,
    bool reset = false
) {
    if (reset) battle_moment = {};
    for (const pr::EncounterMoment& moment : board.content->moments) {
        if (moment.trigger != trigger) continue;
        if (moment.placement_id != 0U && moment.placement_id != placement_id) {
            continue;
        }
        battle_moment.dialogue_ids.push_back(moment.dialogue_id);
    }
}

bool advance_battle_moment() {
    if (!battle_moment.active) return false;
    play_interaction(dialogue_cue);
    if (battle_moment.text_more) {
        battle_moment.text_offset = battle_moment.text_next;
        battle_moment.text_more = false;
        battle_moment.next_automatic_frame = frame_count + 75U;
        return true;
    }
    battle_moment.text_offset = battle_moment.text_next = 0U;
    ++battle_moment.line_index;
    unload_close_art();
    if (battle_moment.line_index < battle_moment.dialogue.lines.size()) {
        battle_moment.next_automatic_frame = frame_count + 75U;
        return true;
    }
    ++battle_moment.dialogue_index;
    return load_battle_moment_dialogue();
}

void update_battle_moment() {
    if (!battle_moment.active && !battle_moment.dialogue_ids.empty() &&
        !combat.active) {
        (void)load_battle_moment_dialogue();
    }
    if (battle_moment.active && !replay.user_took_over &&
        frame_count >= battle_moment.next_automatic_frame) {
        (void)advance_battle_moment();
    }
}

void queue_event_moments(const std::vector<sim::Event>& events) {
    for (const sim::Event& event : events) {
        pr::MomentTrigger trigger{};
        if (event.type == sim::EventType::area_entered && event.content_id != 0U) {
            battle_moment.dialogue_ids.push_back(event.content_id);
            continue;
        }
        if (event.type == sim::EventType::unit_defeated) {
            trigger = pr::MomentTrigger::character_falls;
        } else if (event.type == sim::EventType::unit_talked) {
            trigger = pr::MomentTrigger::character_talked;
        } else {
            continue;
        }
        queue_battle_moments(trigger, event.unit_id);
    }
}

void release_dialogue_plate() {
    board.dialogue_plate = nullptr;
    board.loaded_dialogue_backdrop = 0U;
    if (board.stage_combat_backdrop_path && board.combat_backdrop_path != board.stage_combat_backdrop_path) {
        load_combat_backdrop(board.stage_combat_backdrop_path);
    }
}

void prepare_ground_commands();

// Drain submitted draws before freeing a recording that they can still reference.
void release_ground_commands() {
    for (auto& group : board.ground_batches) {
        if (group.commands) rspq_block_free(group.commands);
        group.commands = nullptr;
    }
    if (board.elevation_commands) {
        rspq_block_free(board.elevation_commands);
        board.elevation_commands = nullptr;
    }
}

void release_stage_resources() {
    rspq_wait();
    release_ground_commands();
    if (board.elevation) free_uncached(board.elevation);
    board.elevation = nullptr;
    board.elevation_capacity = 0U;
    board.durable_battle.reset();
    board.battle_journal.reset();
    std::vector<sim::Event>{}.swap(board.battle_events);
    if (board.terrain_forms) free_uncached(board.terrain_forms);
    board.terrain_forms = nullptr;
    board.terrain_form_count = 0U;
    board.settlement.begin();
    board.modular_castle.begin();
    board.scenery_sprites.begin();
    board.keep.clear();
    for (const auto& group : board.tree_groups) rspq_block_free(group.commands);
    board.tree_groups.clear();
    free_board_walk_art();
    for (auto& art : board.art) {
        free_art_pose(art.idle);
        for (auto& pose : art.directional_idle) free_art_pose(pose);
        for (auto& pose : art.close) free_art_pose(pose);
        for (auto& pose : art.walk) free_art_pose(pose);
        free_art_pose(art.portrait);
    }
    for (const auto& previous : board.ground_batches) {
        if (previous.image != board.terrain) sprite_free(previous.image);
    }
    board.ground_batches.clear();
}

void retain_battle_event(std::vector<sim::Event>& events, const sim::Event& event) {
    if (campaign_runtime::inventory_consequence_event(event.type) ||
        campaign_runtime::route_consequence_event(event.type) ||
        campaign_runtime::retain_experience_event(events, event, board.healing_rewards)) {
        events.push_back(event);
    }
}

void log_merchant_board(const char* phase, const sim::Encounter& encounter, sim::UnitId buyer,
                        std::uint64_t elapsed_us = 0U) {
    const auto merchant = board.durable_battle->merchant_status();
    if (!merchant) return;
    debugf("CHECKPOINT PYRITE_MERCHANT %s hash=%llu actions=%lu gold=%lu stock=%u save_us=%llu\n",
        phase, encounter.canonical_hash(), static_cast<unsigned long>(board.durable_battle->action_count()),
        static_cast<unsigned long>(merchant->gold), merchant->remaining, elapsed_us);
    if (buyer == 0U) return;
    const auto snapshot = encounter.snapshot();
    for (const auto& unit : snapshot.units) {
        if (unit.id != buyer) continue;
        const auto stack = std::find_if(unit.carried_inventory.begin(), unit.carried_inventory.end(), [&](const auto& item) {
            return item.category == grandleon::core::ContentCategory::item && item.content_id == merchant->offer.item_id;
        });
        debugf("CHECKPOINT PYRITE_MERCHANT_BUYER seat=%u x=%d y=%d acted=%u points_left=%u items=%u\n",
            unit.local_player, unit.position.x, unit.position.y, unit.has_acted ? 1U : 0U,
            sim::action_points_left(snapshot, unit.id),
            stack == unit.carried_inventory.end() ? 0U : unsigned(stack->quantity));
        break;
    }
}

sim::CommandResult apply_durable_command(sim::Encounter& encounter, const sim::Command& command, std::uint8_t player) {
    const bool buying = command.type == sim::CommandType::receive_purchase;
    const auto started = buying ? get_ticks() : 0U;
    auto result = board.durable_battle->apply(encounter, {command, buying ? std::uint8_t(player + 1U) : std::uint8_t{0}});
    if (buying && result) log_merchant_board("purchase", encounter, command.unit_id, TICKS_TO_US(get_ticks() - started));
    if (result.error == sim::CommandError::checkpoint_failed && board.content->definition.battle_merchant)
        debugf("CHECKPOINT PYRITE_MERCHANT_WRITE_FAILED command=%u\n", static_cast<unsigned>(command.type));
#ifdef GRANDLEON_WEAPON_CONDITION
    if ((board.runtime.package().required_features & package_format::feature_weapon_condition) != 0) {
        debugf("CHECKPOINT PYRITE_WORN_COMMAND %s command=%u copy=%llu ground=%llu hash=%llu actions=%lu\n",
            result ? "accepted" : sim::error_name(result.error).data(), static_cast<unsigned>(command.type),
            command.weapon_copy_id, command.ground_item_id, encounter.canonical_hash(),
            static_cast<unsigned long>(board.durable_battle->action_count()));
    }
#endif
    return result;
}

client::SessionError attach_battle_journal(std::bitset<kMaxCells>& explored, bool allow_retry) {
    board.battle_journal = board.campaign->make_battle_journal();
    if (!board.battle_journal) return client::SessionError::checkpoint_rejected;
    board.durable_battle.emplace(*board.battle_journal);
    board.game.set_command_applier(apply_durable_command);
    std::optional<gp::GameplaySlice> retry_opening;
    std::size_t retry_events{};
    std::size_t actions{};
    std::vector<sim::Event> retained;
    sim::UnitId buyer{};
    if (allow_retry && !board.game.snapshot().deploying) retry_opening = board.game;
    const auto remember = [&](const sim::Encounter& encounter, const client::BattleAction& action) {
        if (board.game.sight() || board.content->visual_visibility.hidden_cells.empty()) return;
        const auto snapshot = encounter.snapshot();
        const auto visit = [&](sim::Position cell) {
            explored.set(static_cast<std::size_t>(cell.y) * snapshot.width + cell.x);
        };
        for (const auto& unit : snapshot.units) {
            if (unit.side != sim::Side::first || !sim::on_board(unit)) continue;
            visit(unit.position);
            if (action.command.type == sim::CommandType::move && action.command.unit_id == unit.id) {
                const auto route = sim::movement_route(snapshot, unit.id, action.command.destination);
                for (const auto tile : route.tiles) visit(tile);
            }
        }
    };
    const auto opened = board.durable_battle->open(board.game.encounter(), remember,
        [&](const sim::Encounter& encounter, const sim::CommandResult& result) {
            ++actions;
            board.game.observe_checkpoint_sight(encounter);
            for (const auto& event : result.events) {
                retain_battle_event(retained, event);
                if (event.type == sim::EventType::inventory_purchased) buyer = event.unit_id;
                if (allow_retry && event.type == sim::EventType::deployment_ended) {
                    retry_opening = board.game;
                    retry_opening->encounter() = encounter;
                    retry_opening->resume_from_checkpoint(actions);
                    retry_events = retained.size();
                }
            }
        });
    if (opened != client::SessionError::none) return opened;
    board.battle_events = std::move(retained);
    board.battle_opening = std::move(retry_opening);
    board.battle_opening_events = retry_events;
    if (board.durable_battle->restored()) board.game.resume_from_checkpoint(actions);
    log_merchant_board(actions != 0U ? "resume" : "opening", board.game.encounter(), buyer);
#ifdef GRANDLEON_WEAPON_CONDITION
    if ((board.runtime.package().required_features & package_format::feature_weapon_condition) != 0) {
        debugf("CHECKPOINT PYRITE_WORN_BOARD %s hash=%llu actions=%lu\n",
            board.durable_battle->restored() ? "resume" : "opening",
            board.game.encounter().canonical_hash(), static_cast<unsigned long>(actions));
    }
#endif
    return client::SessionError::none;
}

void log_sight_board(const char* change) {
    const auto& view = board.game.snapshot();
    if (view.player_sight.empty()) return;
    const auto visible = std::count(view.player_sight.begin(), view.player_sight.end(), sim::SightTile::visible);
    const auto remembered = std::count(view.player_sight.begin(), view.player_sight.end(), sim::SightTile::remembered);
    const auto enemies = std::count_if(view.units.begin(), view.units.end(), [](const auto& unit) {
        return unit.side == sim::Side::second;
    });
    debugf("CHECKPOINT PYRITE_SIGHT %s visible=%u remembered=%u enemies=%u\n",
           change, unsigned(visible), unsigned(remembered), unsigned(enemies));
}

void rebuild_sight_geometry() {
    rspq_wait();
    release_ground_commands();
    GroundLighting light(board.content->definition.width, board.content->definition.height, 0);
    build_landmark_vertices(light);
    build_cell_vertices();
    build_elevation_vertices();
    build_terrain_form_vertices();
    build_tree_vertices(light);
    light.apply(board.cells, board.ground_batches.front().end);
    board.cell_shade.fill(0U);
    light.export_cells(board.content->definition.width, board.content->definition.height,
        board.cell_shade.data(), board.cell_shade.size());
    board.sight_geometry_dirty = false;
}

client::SessionError configure_campaign_board(const pr::EncounterLoadResult& content) {
    release_dialogue_plate();
    board.content = &content;
    board.headings.fill(view::BoardHeading::east);
    board.rowan_id = 0U;
    board.tomas_id = 0U;
    assertf(
        content.terrain.size() <= grandleon_project_max_map_cells &&
            content.definition.units.size() <= kMaxUnits,
        "Authored battle exceeds Pyrite base-memory board limits"
    );
    board.game = {};
    board.threat = {};
    board.reach_actor = 0;
    board.reach_tiles.clear();
    board.initiative_dirty = true;
    board.scouting = false;
    board.battle_opening.reset();
    board.battle_opening_events = 0U;
    board.retry_votes = 0;
    board.retry_prompt = false;
    board.defeat_accepted = false;
    board.threat_snapshot_commands = 0U;
    const auto* remembered = board.campaign->remembered_battle_sight();
    assertf(
        board.game.open(content.definition, shell.local_players, &content.terrain,
                        remembered ? *remembered : std::vector<std::uint8_t>{}),
        "Campaign encounter could not be created"
    );
#ifdef GRANDLEON_PYRITE_HISTORY_TRIAL
    battle_history = {};
    board.game.set_history_observer(record_battle_history);
#endif
    board.healing_rewards = std::any_of(
        content.definition.units.begin(), content.definition.units.end(),
        [](const auto& unit) {
            const auto loaded = pr::load_unit_progression(board.runtime.package(), unit.unit_type_id);
            return loaded && loaded.progression.healing_experience != 0;
        }
    );
    const sim::UnitSnapshot* rowan = nullptr;
    for (const auto& unit : board.game.snapshot().units) {
        if (sim::on_board(unit) && unit.position == board.game.cursor()) {
            rowan = &unit;
            break;
        }
    }
    assert(rowan != nullptr);
    board.rowan_id = rowan->id;
    for (const auto& unit : board.game.snapshot().units) {
        if (unit.side == sim::Side::first && unit.id != board.rowan_id &&
            sim::on_board(unit) && !unit.ability_ids.empty()) {
            board.tomas_id = unit.id;
            break;
        }
    }
    replay = {};
    replay.user_took_over = !grandleon_project_review_driver || shell.user_took_over;
    replay.rowan_start = rowan->position;
    replay.rowan_destination = rowan->position;
    int best_score = -1;
    for (const sim::Position candidate :
         sim::reachable_tiles(board.game.snapshot(), board.rowan_id)) {
        if (candidate == rowan->position) continue;
        const int dx = std::abs(candidate.x - rowan->position.x);
        const int dy = std::abs(candidate.y - rowan->position.y);
        const int score = (dx > 0 && dy > 0 ? 100 : 0) + dx + dy;
        if (score > best_score) {
            best_score = score;
            replay.rowan_destination = candidate;
        }
    }
    const bool allow_retry = pr::allow_battle_retry(board.runtime.package());
    std::bitset<kMaxCells> explored;
    if (board.campaign->uses_battle_journal()) {
        const auto opened = attach_battle_journal(explored, allow_retry);
        if (opened != client::SessionError::none) return opened;
    }
    const bool recovered = board.durable_battle &&
        (board.game.sight() ? board.durable_battle->restored() : board.durable_battle->action_count() != 0U);
    board.recovered_battle = recovered;
    if (recovered || board.game.sight()) replay.user_took_over = true;
    const std::uint64_t encounter_id = board.campaign->standing().encounter_id;
    const auto stage = std::find(
        grandleon_project_encounter_ids.begin(),
        grandleon_project_encounter_ids.end(), encounter_id
    );
    assertf(
        stage != grandleon_project_encounter_ids.end(),
        "Campaign reached an encounter outside the generated export manifest"
    );
    shell.stage_index = static_cast<std::size_t>(
        stage - grandleon_project_encounter_ids.begin()
    );
    build_terrain_form_vertices();
    replay.phase = shell.stage_index == 0U &&
        replay.rowan_destination != replay.rowan_start
        ? ReplayPhase::select_rowan : ReplayPhase::explore_northwest;
    replay.next_frame = frame_count + 30U;
    motion = {};
    planned_motion = {};
    board.visibility_revealed.fill(false);
    board.formation_dirty = true;
    board.sight_geometry_dirty = false;
    const bool close_enabled = combat.enabled;
    const bool reduced_motion = combat.reduced_motion;
    combat = {};
    combat.enabled = close_enabled;
    combat.reduced_motion = reduced_motion;
    battle_ui = {};
    conversation_menu = {};
    board.discovery = {};
    camera_configured = false;
    board_camera_focus.reset();
    camera_yaw_step = 0;
    camera_yaw_rad = 0.0F;
    camera_pitch_mode = 0;
    restore_checkpoint_delay = 0U;
    board.keep_roof_reveal = 0U;
    board.popups = {};
    board.area_impact_at = 0U;
    board.area_feedback_until = 0U;
    board.area_impact_sound = 0U;
    board.smooth_cursors = {};
    board.board_shake_frames = 0U;
    board.motion_focus_valid = false;
    board.board_strike = {};
    board.fallen = {};
    board.unit_flash.fill(0U);
    board.unit_hp_trails = {};
    board.terrain_form_sway.fill(0);
    board.path_preview_actor = 0U;
    board.path_preview.clear();
    board.turn_side_known = false;
    board.turn_banner_active = false;
    board.particles.clear_effects();
    // Allocate the large contiguous settlement and keep buffers before the
    // small ground texture pages.
    GroundLighting ground_light(content.definition.width, content.definition.height,
        board.game.sight() ? 0 : std::min<int>(8, content.surroundings.depth));
    build_landmark_vertices(ground_light);
    board.stage_combat_backdrop_path = resolved_stage_backdrop_path(shell.stage_index);
    load_combat_backdrop(board.stage_combat_backdrop_path);
    build_cell_vertices();
    build_environment_vertices();
    build_elevation_vertices();
    build_tree_vertices(ground_light);
    ground_light.apply(board.cells, board.game.sight() ? board.ground_batches.front().end : content.terrain.size());
    ground_light.apply(board.apron, board.apron_cell_count);
    board.cell_shade.fill(0U);
    ground_light.export_cells(content.definition.width, content.definition.height,
        board.cell_shade.data(), board.cell_shade.size());
    if (recovered && explored.any()) {
        for (std::size_t cell = 0; cell < content.terrain.size(); ++cell) {
            if (explored.test(cell)) reveal_visual_visibility_at({
                static_cast<std::int16_t>(cell % content.definition.width),
                static_cast<std::int16_t>(cell / content.definition.width)});
        }
    }
    build_visibility_vertices();
    precache_expansion_art();
    build_unit_vertices();
    build_cursor_vertices();
    log_sight_board(recovered ? "resume" : "opening");
    battle_moment = {};
    if (!board.game.snapshot().deploying && !recovered) {
        if (allow_retry && !board.battle_opening) board.battle_opening = board.game;
        queue_battle_moments(pr::MomentTrigger::stage_opens, 0U, true);
        (void)load_battle_moment_dialogue();
    }
    board.keep.prepare_commands();
    prepare_ground_commands();
    heap_stats_t board_heap{};
    sys_get_heap_stats(&board_heap);
    debugf("GRANDLEON_N64_BOARD_MEMORY cells=%lu used=%lu free=%lu rdram=%lu\n",
           static_cast<unsigned long>(content.terrain.size()),
           static_cast<unsigned long>(board_heap.used), static_cast<unsigned long>(board_heap.total - board_heap.used),
           static_cast<unsigned long>(get_memory_size()));
    debugf(
        "GRANDLEON_PYRITE_CAMPAIGN_BOARD encounter=%llu map=%llu size=%ux%u "
        "players=%u stage=%lu apron=%lu\n",
        board.campaign->standing().encounter_id, content.map_id,
        content.definition.width, content.definition.height,
        static_cast<unsigned>(shell.local_players),
        static_cast<unsigned long>(shell.stage_index + 1U),
        static_cast<unsigned long>(board.apron_cell_count)
    );
    debugf(
        "CHECKPOINT PYRITE_CAMPAIGN_STAGE index=%lu map=%llu\n",
        static_cast<unsigned long>(shell.stage_index + 1U), content.map_id
    );
    if (!board.game.sight() && !content.visual_visibility.hidden_cells.empty()) {
        debugf(
            "CHECKPOINT PYRITE_CASTLE_CLOSED cells=%lu\n",
            static_cast<unsigned long>(
                content.visual_visibility.hidden_cells.size()
            )
        );
    }
    if (shell.stage_index == 0U) debugf("CHECKPOINT PYRITE_CAMPAIGN_FIRST\n");
    return client::SessionError::none;
}

bool load_story_dialogue() {
    if (shell.story_id_index >= shell.story_ids.size()) return false;
    const pr::DialogueLoadResult loaded = pr::load_dialogue(
        board.runtime.package(), shell.story_ids[shell.story_id_index]
    );
    if (!loaded) return false;
    shell.story = loaded.dialogue;
    shell.story_line_index = 0U;
    shell.story_text_offset = shell.story_text_next = 0U;
    shell.story_text_more = false;
    return !shell.story.lines.empty();
}

bool begin_story(const client::CampaignSession::Standing& standing) {
    shell.story_ids = standing.dialogue_ids;
    shell.story_id_index = 0U;
    if (!load_story_dialogue()) return false;
    shell.story_save_failed = false;
    shell.phase = ShellPhase::story;
    shell.next_automatic_frame = frame_count + 75U;
    debugf(
        "CHECKPOINT PYRITE_STORY node=%llu dialogue=%llu lines=%lu\n",
        standing.node.stable_id, shell.story.id,
        static_cast<unsigned long>(shell.story.lines.size())
    );
    return true;
}

bool deployment_contains(campaign::PersistentEntityId member) {
    return std::any_of(
        shell.deployment.fielded.begin(), shell.deployment.fielded.end(),
        [member](campaign::PersistentEntityId candidate) {
            return candidate.value == member.value;
        }
    );
}

bool begin_required_deployment() {
    shell.deployment = board.campaign->management();
    if (shell.deployment.error != client::CampaignSessionError::none) {
        return false;
    }
    if (!shell.deployment.has_deployment_options) return false;
    shell.deployment_row = 0U;
    shell.phase = ShellPhase::deployment;
    shell.next_automatic_frame = frame_count + 90U;
    debugf(
        "CHECKPOINT PYRITE_DEPLOYMENT required=1 placeable=%lu fielded=%lu "
        "capacity=%u\n",
        static_cast<unsigned long>(shell.deployment.placeable.size()),
        static_cast<unsigned long>(shell.deployment.fielded.size()),
        static_cast<unsigned>(shell.deployment.capacity)
    );
    return true;
}

void queue_player_names(const std::vector<client::RosterEntry>& roster) {
    for (const client::RosterEntry& member : roster) {
        if (!member.player_nameable || member.has_player_name) continue;
        const bool queued = std::any_of(
            shell.pending_player_names.begin(),
            shell.pending_player_names.end(),
            [&member](campaign::PersistentEntityId candidate) {
                return candidate == member.member;
            }
        );
        if (!queued) shell.pending_player_names.push_back(member.member);
    }
}

bool begin_next_player_name() {
    if (!board.campaign.has_value()) return false;
    while (!shell.pending_player_names.empty()) {
        const campaign::PersistentEntityId requested =
            shell.pending_player_names.front();
        shell.pending_player_names.erase(shell.pending_player_names.begin());
        const client::CompanyManagement company = board.campaign->management();
        if (company.error != client::CampaignSessionError::none) return false;
        const auto found = std::find_if(
            company.roster.begin(), company.roster.end(),
            [requested](const client::RosterEntry& member) {
                return member.member == requested;
            }
        );
        if (found == company.roster.end() || !found->player_nameable ||
            found->has_player_name) {
            continue;
        }
        shell.name_member = *found;
        const std::string_view authored = found->authored_name.empty()
            ? std::string_view(found->name)
            : std::string_view(found->authored_name);
        shell.name_editor.emplace(found->name, authored);
        shell.phase = ShellPhase::name;
        shell.next_automatic_frame = 0U;
        debugf(
            "CHECKPOINT PYRITE_NAME_PROMPT member=%llu limit=%lu\n",
            requested.value,
            static_cast<unsigned long>(client::console_player_name_glyphs)
        );
        return true;
    }
    shell.name_editor.reset();
    shell.name_member = {};
    return false;
}

bool begin_shop(client::CompanyManagement company) {
    if (company.shop_offers.empty()) return false;
    shell.shop = std::move(company);
    shell.shop_ui.reset(shell.shop);
    shell.shop_catalog_top = 0U;
    shell.shop_focus_player = 0U;
    shell.phase = ShellPhase::shop;
    shell.next_automatic_frame = 0U;
    debugf("CHECKPOINT PYRITE_SHOP offers=%lu gold=%lu players=%u\n",
        static_cast<unsigned long>(shell.shop.shop_offers.size()),
        static_cast<unsigned long>(shell.shop.gold), shell.shop_ui.players());
    return true;
}

bool stand_on_campaign_encounter();
bool save_aftermath(bool already_saved = false);
void enter_shell_phase(ShellPhase phase);

bool continue_from_shop() {
    if (!shell.shop_ui.all_ready()) return false;
    shell.shop_approved = true;
    shell.shop = {};
    return stand_on_campaign_encounter();
}

void shop_input(unsigned player, const joypad_buttons_t& pressed) {
    const bool physical = pressed.a || pressed.b || pressed.start || pressed.d_up ||
        pressed.d_down || pressed.d_left || pressed.d_right;
    if (!physical) return;
    shell.user_took_over = true;
    shell.shop_focus_player = player;
    if (pressed.start) shell.shop_ui.toggle_ready(shell.shop, player);
    else if (pressed.b) shell.shop_ui.cancel(player);
    else if (pressed.d_up || pressed.d_down) shell.shop_ui.move_offer(shell.shop, player, pressed.d_up ? -1 : 1);
    else if (pressed.d_left || pressed.d_right) shell.shop_ui.cycle_member(shell.shop, player, pressed.d_left ? -1 : 1);
    else if (pressed.a) {
        play_ui_cue();
        const auto intent = shell.shop_ui.confirm(shell.shop, player);
        if (intent.verb == client::ManagementVerb::buy) {
            const auto purchase = board.campaign->buy_shop_offer(intent.member, intent.shop_offer, intent.shop_player);
            shell.shop = board.campaign->management();
            shell.shop_ui.committed(shell.shop, player, purchase);
            debugf("CHECKPOINT PYRITE_SHOP_PURCHASE accepted=%u player=%u member=%llu offer=%llu gold=%lu error=%s\n",
                purchase ? 1U : 0U, intent.shop_player, intent.member.value, intent.shop_offer,
                static_cast<unsigned long>(shell.shop.gold), client::management_error_name(purchase.error).data());
        }
    }
}

void begin_performance_sample();

bool show_campaign_complete() {
    if (shell.resumed) {
        shell.stage_index = grandleon_project_encounter_count - 1U;
    }
    shell.phase = ShellPhase::complete;
    shell.campaign_advanced_checkpoint = true;
    shell.next_automatic_frame = 0U;
    begin_performance_sample();
    debugf(
        "CHECKPOINT PYRITE_CAMPAIGN_COMPLETE battles=%lu slot_bytes=%lu\n",
        static_cast<unsigned long>(shell.completed_battles),
        static_cast<unsigned long>(storage::used_bytes(*board.saves))
    );
    return true;
}

bool stand_on_campaign_encounter() {
    assert(board.campaign.has_value());
    // Release the previous stage's 3D scenery and textures before story beats,
    // deployment, or preparing the next encounter so inter-stage allocations do
    // not pin heap holes ahead of the next stage's large vertex arenas.
    release_stage_resources();
    for (unsigned step = 0; step < 8U; ++step) {
        const client::CampaignSession::Standing standing =
            board.campaign->standing();
        if (standing.error != client::CampaignSessionError::none) return false;
        const bool saved_battle = board.campaign->has_battle_checkpoint();
        if (saved_battle && standing.kind != pr::CampaignNodeKind::encounter) {
            shell.battle_checkpoint_error = client::SessionError::checkpoint_rejected;
            shell.phase = ShellPhase::battle_checkpoint;
            return true;
        }
        if (standing.kind == pr::CampaignNodeKind::encounter) {
            if (!shell.deployment_approved && !saved_battle) {
                const client::CompanyManagement company =
                    board.campaign->management();
                if (company.error != client::CampaignSessionError::none) {
                    return false;
                }
                if (!shell.shop_approved && !company.shop_offers.empty()) {
                    return begin_shop(company);
                }
                if (!shell.supplies_approved && company.has_shared_supplies) {
                    shell.supplies = {};
                    shell.supplies.refresh(company);
                    if (!shell.supplies.empty()) {
                        shell.phase = ShellPhase::supplies;
                        shell.next_automatic_frame = frame_count + 75U;
                        debugf("CHECKPOINT PYRITE_SUPPLIES\n");
                        return true;
                    }
                }
                if (company.has_deployment_options) {
                    return begin_required_deployment();
                }
                debugf(
                    "CHECKPOINT PYRITE_DEPLOYMENT required=0 encounter=%llu\n",
                    standing.encounter_id
                );
            }
            {
                auto prepared = board.campaign->prepare_board();
                if (prepared.error != client::CampaignSessionError::none) return false;
                board.campaign_content = std::move(prepared.encounter.encounter);
                board.battle_binding = std::move(prepared.encounter.binding);
                // The narrator view and completed menus are unnecessary while loading board assets.
                shell.deployment = {};
                shell.supplies = {};
            }
            const bool durable = board.campaign->uses_battle_journal();
            const auto opened = saved_battle && !durable ? client::SessionError::checkpoint_rejected
                : configure_campaign_board(board.campaign_content);
            if (opened != client::SessionError::none) {
                shell.deployment_approved = true;
                shell.battle_checkpoint_error = opened;
                shell.phase = ShellPhase::battle_checkpoint;
                debugf("CHECKPOINT PYRITE_BATTLE_OPEN_FAILED error=%s\n", client::error_name(opened).data());
                return true;
            }
            shell.deployment_approved = false;
            shell.shop_approved = false;
            shell.supplies_approved = false;
            shell.battle_checkpoint_error = client::SessionError::none;
            shell.phase = durable || board.campaign->save() == storage::StorageError::none
                ? ShellPhase::battle : ShellPhase::battle_checkpoint;
            if (shell.phase == ShellPhase::battle_checkpoint) debugf("CHECKPOINT PYRITE_BATTLE_SAVE_FAILED\n");
            return true;
        }
        if (standing.kind == pr::CampaignNodeKind::terminal) {
            return standing.dialogue_ids.empty() ? show_campaign_complete() : begin_story(standing);
        }
        if (!standing.dialogue_ids.empty()) return begin_story(standing);
        std::vector<client::RosterEntry> joined;
        const auto advanced = board.campaign->advance_story_and_save(joined);
        if (advanced == client::CampaignSessionError::story_save_failed) {
            shell.story_ids.clear();
            shell.story = {};
            shell.story_text_more = false;
            shell.story_save_failed = true;
            enter_shell_phase(ShellPhase::story);
            return true;
        }
        if (advanced != client::CampaignSessionError::none) return false;
        queue_player_names(joined);
        if (begin_next_player_name()) return true;
    }
    return false;
}

bool advance_story_beat(bool skip_dialogue = false) {
    play_interaction(dialogue_cue);
    if (!skip_dialogue && shell.story_text_more) {
        shell.story_text_offset = shell.story_text_next;
        shell.story_text_more = false;
        shell.next_automatic_frame = frame_count + 75U;
        return true;
    }
    if (!skip_dialogue && shell.story_line_index + 1U < shell.story.lines.size()) {
        shell.story_text_offset = shell.story_text_next = 0U;
        ++shell.story_line_index;
        unload_close_art();
        shell.next_automatic_frame = frame_count + 75U;
        return true;
    }
    if (shell.story_id_index + 1U < shell.story_ids.size()) {
        ++shell.story_id_index;
        unload_close_art();
        if (!load_story_dialogue()) return false;
        shell.next_automatic_frame = frame_count + 75U;
        return true;
    }
    unload_close_art();
    if (board.campaign->standing().kind == pr::CampaignNodeKind::terminal) {
        shell.story_ids.clear();
        shell.story = {};
        return show_campaign_complete();
    }
    std::vector<client::RosterEntry> joined;
    const auto advanced = board.campaign->advance_story_and_save(joined);
    shell.story_save_failed =
        advanced == client::CampaignSessionError::story_save_failed;
    if (shell.story_save_failed) return true;
    if (advanced != client::CampaignSessionError::none) return false;
    shell.story_ids.clear();
    shell.story = {};
    queue_player_names(joined);
    if (begin_next_player_name()) return true;
    if (!stand_on_campaign_encounter()) return false;
    if (shell.phase == ShellPhase::battle && shell.first_battle_committed &&
        shell.stage_index == 1U) {
        debugf(
            "CHECKPOINT PYRITE_CAMPAIGN_ADVANCE first_commands=%lu enemy=%lu "
            "slot_bytes=%lu\n",
            static_cast<unsigned long>(shell.first_battle_commands),
            static_cast<unsigned long>(shell.first_battle_enemy_commands),
            static_cast<unsigned long>(storage::used_bytes(*board.saves))
        );
    }
    return true;
}

bool begin_campaign(bool resume) {
    if (!board.saves || !board.saves->available() || board.saves->damaged()) return false;
    // The first successful checkpoint replaces the old game atomically.
    board.campaign.reset();
    board.campaign_boards.reset();
    board.campaign_boards.emplace(
        board.runtime.package(), shell.local_players
    );
    client::CampaignSessionOptions options;
    options.slot = campaign_slot();
    options.resume = resume;
    options.player_side = sim::Side::first;
    options.local_players = shell.local_players;
    options.stage_picker = false;
    options.starting_stat_seed = get_ticks();
    board.durable_battle.reset();
    board.battle_journal.reset();
    board.campaign.emplace(
        board.runtime.package(), grandleon_project_campaign_id,
        *board.campaign_boards, *board.saves, options
    );
    client::SlotFailure failure;
    bool refused = false;
    bool resumed = false;
    const client::CampaignSessionError begun =
        board.campaign->begin(failure, refused, resumed);
    if (begun != client::CampaignSessionError::none || (resume && !resumed)) return false;
    shell.resumed = resumed;
    shell.completed_battles = board.campaign->completed_encounters();
    shell.shop_approved = false;
    shell.supplies_approved = false;
    shell.shop = {};

    shell.pending_player_names.clear();
    if (!resumed) {
        const client::CompanyManagement company = board.campaign->management();
        if (company.error != client::CampaignSessionError::none) return false;
        queue_player_names(company.roster);
        if (begin_next_player_name()) return true;
    }
    if (!stand_on_campaign_encounter()) return false;
    if (resumed && shell.phase == ShellPhase::battle) {
        debugf(
            "CHECKPOINT PYRITE_CAMPAIGN_RESUME stage=%lu map=%llu\n",
            static_cast<unsigned long>(shell.stage_index + 1U),
            board.content->map_id
        );
    }
    debugf(
        "GRANDLEON_PYRITE_CAMPAIGN_BEGIN players=%u requested_resume=%u "
        "resumed=%u refused=%u slot_bytes=%lu\n",
        static_cast<unsigned>(shell.local_players), resume ? 1U : 0U,
        resumed ? 1U : 0U, refused ? 1U : 0U,
        static_cast<unsigned long>(storage::used_bytes(*board.saves))
    );
    return true;
}

void enter_shell_phase(ShellPhase phase) {
    shell.phase = phase;
    shell.next_automatic_frame = frame_count + 75U;
    if (phase == ShellPhase::save) {
        shell.campaign_open_failed = false;
        shell.save_present = board.saves->contains(campaign_slot());
        shell.save_choice = shell.save_present ? 1U : 0U;
    }
}

bool toggle_deployment_member() {
    if (shell.deployment_row >= shell.deployment.roster.size()) return false;
    const client::RosterEntry& entry =
        shell.deployment.roster[shell.deployment_row];
    const bool fielded = deployment_contains(entry.member);
    const bool placeable = std::any_of(
        shell.deployment.placeable.begin(), shell.deployment.placeable.end(),
        [&entry](campaign::PersistentEntityId candidate) {
            return candidate.value == entry.member.value;
        }
    );
    if (!fielded && (!placeable ||
        (shell.deployment.capacity != 0U &&
         shell.deployment.fielded.size() >= shell.deployment.capacity))) {
        return false;
    }
    const client::ManagementCommit committed =
        board.campaign->set_fielded(entry.member, !fielded);
    if (committed.error != client::ManagementError::none || !committed.saved ||
        committed.save != storage::StorageError::none ||
        !committed.application) {
        return false;
    }
    shell.deployment = board.campaign->management();
    return shell.deployment.error == client::CampaignSessionError::none;
}

bool finish_player_name(client::ConsoleNameAnswer answer) {
    if (!shell.name_editor.has_value() ||
        answer == client::ConsoleNameAnswer::editing) {
        return false;
    }
    if (answer != client::ConsoleNameAnswer::cancel) {
        const std::string_view authored =
            shell.name_member.authored_name.empty()
                ? std::string_view(shell.name_member.name)
                : std::string_view(shell.name_member.authored_name);
        const std::string_view selected =
            answer == client::ConsoleNameAnswer::use_default
                ? authored : shell.name_editor->name();
        const client::ManagementCommit committed =
            board.campaign->set_player_name(
                shell.name_member.member, selected
            );
        if (committed.error != client::ManagementError::none ||
            !committed.saved ||
            committed.save != storage::StorageError::none) {
            return false;
        }
        debugf(
            "CHECKPOINT PYRITE_NAME_SAVED member=%llu glyphs=%lu default=%u\n",
            shell.name_member.member.value,
            static_cast<unsigned long>(selected.size()),
            answer == client::ConsoleNameAnswer::use_default ? 1U : 0U
        );
    } else {
        debugf(
            "CHECKPOINT PYRITE_NAME_CANCEL member=%llu wrote=0\n",
            shell.name_member.member.value
        );
    }
    shell.name_editor.reset();
    shell.name_member = {};
    if (begin_next_player_name()) return true;
    return stand_on_campaign_encounter();
}

bool confirm_shell_choice() {
    play_ui_cue();
    switch (shell.phase) {
        case ShellPhase::title:
            if (shell.title_row == (game_languages().size() > 1U ? 3U : 2U)) {
                enter_shell_phase(ShellPhase::settings);
                return true;
            }
            if (shell.title_row == 2U && game_languages().size() > 1U) {
                return cycle_game_language();
            }
            if (shell.title_row == 1U) {
                enter_shell_phase(ShellPhase::help);
                return true;
            }
            enter_shell_phase(ShellPhase::players);
            debugf("CHECKPOINT PYRITE_TITLE\n");
            return true;
        case ShellPhase::help:
            enter_shell_phase(ShellPhase::title);
            return true;
        case ShellPhase::settings:
            return adjust_title_setting(1);
        case ShellPhase::players:
            shell.second_connected = joypad_is_connected(JOYPAD_PORT_2);
            if (shell.player_choice == 1U && !shell.second_connected) {
                return false;
            }
            shell.local_players = shell.player_choice == 0U ? 1U : 2U;
            enter_shell_phase(ShellPhase::save);
            debugf(
                "CHECKPOINT PYRITE_PLAYERS count=%u\n",
                static_cast<unsigned>(shell.local_players)
            );
            return true;
        case ShellPhase::save: {
            const bool resume = shell.save_choice == 1U && shell.save_present;
            const bool opened = begin_campaign(resume);
            shell.campaign_open_failed = !opened;
            if (!opened) {
                debugf("CHECKPOINT PYRITE_SAVE_REFUSED resume=%u\n", resume ? 1U : 0U);
                return false;
            }
            debugf(
                "CHECKPOINT PYRITE_SAVE mode=%s\n",
                resume ? "continue" : "new"
            );
            return opened;
        }
        case ShellPhase::story:
            return advance_story_beat();
        case ShellPhase::name:
            return false;
        case ShellPhase::shop:
            return false;
        case ShellPhase::supplies:
            shell.supplies_approved = true;
            return stand_on_campaign_encounter();
        case ShellPhase::deployment:
            if (shell.deployment.fielded.empty() ||
                (shell.deployment.capacity != 0U &&
                 shell.deployment.fielded.size() > shell.deployment.capacity)) return false;
            shell.deployment_approved = true;
            if (stand_on_campaign_encounter()) return true;
            shell.deployment_approved = false;
            return false;
        case ShellPhase::battle_checkpoint:
            if (shell.battle_checkpoint_error != client::SessionError::none) return stand_on_campaign_encounter();
            if (board.campaign->save() != storage::StorageError::none) return false;
            shell.phase = ShellPhase::battle;
            return true;
        case ShellPhase::aftermath:
            if (shell.aftermath_save_failed) return save_aftermath();
            if (shell.aftermath_reward_offset + 3U < shell.aftermath.progression.rewards.size()) {
                shell.aftermath_reward_offset += 3U;
                return true;
            }
            shell.aftermath_reward_offset = 0U;
            shell.aftermath = {};
            shell.aftermath_objectives.clear();
            return stand_on_campaign_encounter();
        case ShellPhase::complete:
            return false;
        case ShellPhase::battle:
            return false;
    }
    return false;
}

constexpr int kStickDeadzone = 32;
constexpr unsigned kPadEventCapacity = 16;
using PadEdges = std::array<std::uint16_t, 2>;
struct PadSample {
    joypad_inputs_t inputs{};
    bool connected{};
    bool waiting_for_neutral{};
};

std::array<PadSample, 2> sampled_pads{}, frame_pads{};
std::array<PadEdges, kPadEventCapacity> pad_events{};
unsigned pad_event_front{}, pad_event_count{};
unsigned sampled_player_count = 1U;
std::uint32_t pad_context_generation{}, previous_pad_scan_generation{};
PadEdges frame_pad_edges{};
std::array<bool, 2> pad_waiting_for_neutral{};
bool vi_polls_joypads{};

void sample_joypad_edges() {
    // libdragon starts a Joybus read at VI and exposes the last completed read.
    const bool same_context = previous_pad_scan_generation == pad_context_generation;
    previous_pad_scan_generation = pad_context_generation;
    __real_joypad_poll();
    PadEdges edges{};
    for (const auto port : {JOYPAD_PORT_1, JOYPAD_PORT_2}) {
        auto& sample = sampled_pads[port];
        sample.connected = joypad_is_connected(port);
        if (!sample.connected) {
            if (!sample.waiting_for_neutral) {
                for (unsigned i = 0; i < pad_event_count; ++i) {
                    pad_events[(pad_event_front + i) % kPadEventCapacity][port] = 0;
                }
            }
            sample.inputs = {};
            sample.waiting_for_neutral = true;
            continue;
        }
        sample.inputs = joypad_get_inputs(port);
        if (sample.waiting_for_neutral) {
            sample.waiting_for_neutral = sample.inputs.btn.raw != 0 ||
                std::abs(sample.inputs.stick_x) >= kStickDeadzone ||
                std::abs(sample.inputs.stick_y) >= kStickDeadzone;
        } else if (same_context && static_cast<unsigned>(port) < sampled_player_count) {
            edges[port] = joypad_get_buttons_pressed(port).raw;
        }
    }
    if ((edges[0] || edges[1]) && pad_event_count < kPadEventCapacity) {
        pad_events[(pad_event_front + pad_event_count) % kPadEventCapacity] = edges;
        ++pad_event_count;
    }
}

void start_joypad_sampling() {
    disable_interrupts();
    sample_joypad_edges();
    register_VI_handler(sample_joypad_edges);
    vi_polls_joypads = true;
    enable_interrupts();
}

void discard_pad_edges() {
    disable_interrupts();
    pad_event_count = 0;
    ++pad_context_generation;
    enable_interrupts();
}

void refresh_pad_readiness(unsigned players) {
    disable_interrupts();
    sampled_player_count = players;
    frame_pads = sampled_pads;
    frame_pad_edges = {};
    while (pad_event_count != 0U) {
        frame_pad_edges = pad_events[pad_event_front];
        pad_event_front = (pad_event_front + 1) % kPadEventCapacity;
        --pad_event_count;
        if (players < 2U) frame_pad_edges[1] = 0;
        if (frame_pad_edges[0] || frame_pad_edges[1]) break;
    }
    enable_interrupts();
    for (unsigned port = 0; port < frame_pads.size(); ++port) {
        pad_waiting_for_neutral[port] = frame_pads[port].waiting_for_neutral;
    }
}

joypad_buttons_t directional_input(joypad_port_t port, unsigned seat, bool repeat_dpad = true) {
    static std::array<int, 2> previous_direction{};
    static std::array<std::uint32_t, 2> next_repeat{};
    static std::array<std::uint16_t, 2> previous_dpad{};
    static std::array<std::uint32_t, 2> next_dpad_repeat{};
    if (pad_waiting_for_neutral[port]) {
        previous_direction[seat] = 0;
        previous_dpad[seat] = 0;
        return {};
    }
    joypad_buttons_t pressed = joypad_buttons_t{.raw = frame_pad_edges[port]};
    const joypad_inputs_t input = frame_pads[port].inputs;
    joypad_buttons_t dpad{};
    dpad.d_left = input.btn.d_left;
    dpad.d_right = input.btn.d_right;
    dpad.d_up = input.btn.d_up;
    dpad.d_down = input.btn.d_down;
    if (dpad.raw != previous_dpad[seat]) {
        next_dpad_repeat[seat] = frame_count + 16U;
        previous_dpad[seat] = dpad.raw;
    } else if (repeat_dpad && dpad.raw != 0U && frame_count >= next_dpad_repeat[seat]) {
        pressed.raw |= dpad.raw;
        next_dpad_repeat[seat] = frame_count + 6U;
    }
    if (dpad.raw != 0U) {
        previous_direction[seat] = 0;
        return pressed;
    }
    const int x = input.stick_x;
    const int y = input.stick_y;
    const int direction = std::abs(x) < kStickDeadzone && std::abs(y) < kStickDeadzone ? 0
        : std::abs(x) > std::abs(y) ? (x < 0 ? 1 : 2) : (y > 0 ? 3 : 4);
    if (direction != 0 && (direction != previous_direction[seat] || frame_count >= next_repeat[seat])) {
        pressed.d_left |= direction == 1;
        pressed.d_right |= direction == 2;
        pressed.d_up |= direction == 3;
        pressed.d_down |= direction == 4;
        next_repeat[seat] = frame_count + (direction != previous_direction[seat] ? 16U : 8U);
    }
    previous_direction[seat] = direction;
    return pressed;
}

bool combat_fast_forward_held(unsigned players) {
    return (!pad_waiting_for_neutral[JOYPAD_PORT_1] && frame_pads[JOYPAD_PORT_1].inputs.btn.r) ||
        (players == 2U && !pad_waiting_for_neutral[JOYPAD_PORT_2] && frame_pads[JOYPAD_PORT_2].inputs.btn.r);
}

void update_shell_input() {
    if (shell.phase == ShellPhase::battle) {
        return;
    }
    // Title navigation wraps and small setting changes are deliberate taps.
    const bool repeat_dpad = shell.phase != ShellPhase::title && shell.phase != ShellPhase::settings;
    const joypad_buttons_t pressed = directional_input(JOYPAD_PORT_1, 0U, repeat_dpad);
    shell.second_connected = frame_pads[JOYPAD_PORT_2].connected;
    const bool physical = pressed.a || pressed.start || pressed.d_up ||
        pressed.d_down || pressed.d_left || pressed.d_right || pressed.b ||
        pressed.c_up;
    if (physical) shell.user_took_over = true;
    if (shell.phase == ShellPhase::battle_checkpoint && pressed.b) {
        shell.deployment_approved = false;
        enter_shell_phase(ShellPhase::save);
        return;
    }
    if (shell.phase == ShellPhase::supplies) {
        const auto controls = shell.local_players == 2U
            ? pressed.raw | directional_input(JOYPAD_PORT_2, 1U).raw : pressed.raw;
        const joypad_buttons_t input{.raw = static_cast<std::uint16_t>(controls)};
        if (input.start || (grandleon_project_review_driver &&
            !shell.user_took_over && frame_count >= shell.next_automatic_frame)) {
            (void)confirm_shell_choice();
            return;
        }
        if (input.d_left || input.d_right) shell.supplies.move_member(input.d_left ? -1 : 1);
        if (input.d_up || input.d_down) shell.supplies.move_row(input.d_up ? -1 : 1);
        const auto& rows = shell.supplies.rows();
        if (rows.empty() || (!input.a && !input.b)) return;
        const auto& row = rows[shell.supplies.selected()];
        const auto member = shell.supplies.member().member;
        if ((input.a && row.stored == 0) || (!input.a && row.held == 0)) return;
        const auto committed = input.a ? board.campaign->give_item(member, row.item)
                                       : board.campaign->take_item(member, row.item);
        if (committed && committed.save == storage::StorageError::none) {
            play_ui_cue();
            debugf("CHECKPOINT PYRITE_SUPPLY_TRANSFER give=%u member=%llu item=%llu\n",
                input.a ? 1U : 0U, member.value, row.item.stable_id);
        }
        shell.supplies.refresh(board.campaign->management());
        return;
    }
    if (shell.phase == ShellPhase::shop) {
        shop_input(0U, pressed);
        if (shell.shop_ui.players() > 1U) shop_input(1U, directional_input(JOYPAD_PORT_2, 1U));
        if (grandleon_project_review_driver && !shell.user_took_over) {
            for (unsigned player = 0; player < shell.shop_ui.players(); ++player) {
                if (!shell.shop_ui.state(player).ready) shell.shop_ui.toggle_ready(shell.shop, player);
            }
        }
        if (shell.shop_ui.all_ready()) (void)continue_from_shop();
        return;
    }
    if (shell.phase == ShellPhase::name && shell.name_editor.has_value()) {
        if (pressed.d_left || pressed.d_right ||
            pressed.d_up || pressed.d_down) {
            shell.name_editor->move(
                pressed.d_left ? -1 : pressed.d_right ? 1 : 0,
                pressed.d_up ? -1 : pressed.d_down ? 1 : 0
            );
        }
        if (pressed.b) shell.name_editor->erase();
        if (pressed.c_up) {
            (void)finish_player_name(client::ConsoleNameAnswer::cancel);
            return;
        }
        client::ConsoleNameAnswer answer =
            client::ConsoleNameAnswer::editing;
        if (pressed.a) answer = shell.name_editor->activate();
        if (pressed.start) answer = shell.name_editor->save();
        if (answer != client::ConsoleNameAnswer::editing) {
            (void)finish_player_name(answer);
        }
        return;
    }
    if (shell.phase == ShellPhase::title &&
        (pressed.d_up || pressed.d_down || pressed.d_left || pressed.d_right)) {
        const std::uint8_t rows = game_languages().size() > 1U ? 4U : 3U;
        if (pressed.d_up || pressed.d_left) {
            shell.title_row = shell.title_row == 0U
                ? static_cast<std::uint8_t>(rows - 1U)
                : static_cast<std::uint8_t>(shell.title_row - 1U);
        } else {
            shell.title_row = static_cast<std::uint8_t>(
                (shell.title_row + 1U) % rows
            );
        }
    } else if (shell.phase == ShellPhase::settings) {
        const unsigned rows = title_zoom_row() + 1U;
        if (pressed.b || pressed.start) enter_shell_phase(ShellPhase::title);
        else if (pressed.d_up || pressed.d_down) {
            shell.audio_row = static_cast<std::uint8_t>(
                (shell.audio_row + (pressed.d_up ? rows - 1U : 1U)) % rows);
        }
        else if (pressed.d_left || pressed.d_right) {
            (void)adjust_title_setting(pressed.d_left ? -1 : 1);
        } else if (pressed.a) {
            if (shell.settings_save_failed) save_user_settings();
            else (void)adjust_title_setting(1);
        }
        return;
    } else if (shell.phase == ShellPhase::complete && (pressed.a || pressed.b)) {
        performance_sample_started = false;
        enter_shell_phase(ShellPhase::title);
        return;
    } else if (shell.phase == ShellPhase::help && pressed.b) {
        enter_shell_phase(ShellPhase::title);
        return;
    } else if (shell.phase == ShellPhase::players &&
        (pressed.d_up || pressed.d_down || pressed.d_left || pressed.d_right)) {
        if (shell.allow_one && shell.allow_two && shell.second_connected) {
            shell.player_choice ^= 1U;
        }
    } else if (shell.phase == ShellPhase::save && shell.save_present &&
        (pressed.d_up || pressed.d_down || pressed.d_left || pressed.d_right)) {
        shell.save_choice ^= 1U;
    } else if (shell.phase == ShellPhase::deployment &&
               !shell.deployment.roster.empty()) {
        if (pressed.d_up) {
            shell.deployment_row = shell.deployment_row == 0U
                ? shell.deployment.roster.size() - 1U
                : shell.deployment_row - 1U;
        } else if (pressed.d_down) {
            shell.deployment_row =
                (shell.deployment_row + 1U) % shell.deployment.roster.size();
        }
        if (pressed.a) {
            (void)toggle_deployment_member();
            return;
        }
        if (pressed.start) {
            (void)confirm_shell_choice();
            return;
        }
    }
    if (pressed.start && shell.phase == ShellPhase::story) {
        (void)advance_story_beat(true);
        return;
    }
    if ((pressed.a || pressed.start) &&
        shell.phase != ShellPhase::deployment) {
        (void)confirm_shell_choice();
        return;
    }
    if (grandleon_project_review_driver &&
        shell.phase != ShellPhase::complete && !shell.user_took_over &&
        shell.phase != ShellPhase::battle_checkpoint && !shell.story_save_failed &&
        !shell.aftermath_save_failed && !shell.campaign_open_failed &&
        frame_count >= shell.next_automatic_frame) {
        (void)confirm_shell_choice();
    }
}

// Animate only the existing water UVs, after SwapChain has retired the
// previous draw pass. The padded material window has a full texel of guard;
// offsets stay within 3/8 texel horizontally and 1/4 vertically, preserving
// bilinear filtering without sampling a neighbouring atlas material.
void animate_water_vertices() {
    if (board.water_quads.empty()) return;
    const auto s = static_cast<std::int16_t>(combat.reduced_motion ? 0 :
        view::ambient_wave_q12(frame_count / 2U, 17U) * 12 / 4096);
    const auto t = static_cast<std::int16_t>(combat.reduced_motion ? 0 :
        view::ambient_wave_q12(frame_count / 2U, 49U) * 8 / 4096);
    const int ds = s - board.water_s, dt = t - board.water_t;
    if (ds == 0 && dt == 0) return;
    for (const auto quad : board.water_quads) {
        auto* arena = (quad & 0x8000U) ? board.apron : board.cells;
        const unsigned first = (quad & 0x7fffU) * 4U;
        const auto* uv0 = t3d_vertbuffer_get_uv(arena, first + 2U);
        const auto* uv1 = t3d_vertbuffer_get_uv(arena, first);
        const auto* uv3 = t3d_vertbuffer_get_uv(arena, first + 3U);
        // Material flips must not reverse the water's world-space motion.
        const int sign_s = uv1[0] > uv0[0] ? 1 : -1;
        const int sign_t = uv3[1] > uv0[1] ? 1 : -1;
        for (unsigned vertex = 0; vertex < 4U; ++vertex) {
            auto* uv = t3d_vertbuffer_get_uv(arena, first + vertex);
            uv[0] += ds * sign_s;
            uv[1] += dt * sign_t;
        }
    }
    board.water_s = s;
    board.water_t = t;
}

void begin_flowing_water(sprite_t* image) {
    // 2-cycle RDP multi-texture water: TILE0 flows downstream while TILE1
    // reuses the same TMEM swatch mirrored & cross-scrolling for live ripples.
    rdpq_mode_begin();
        rdpq_mode_zbuf(true, true);
        rdpq_mode_antialias(AA_REDUCED);
        rdpq_mode_tlut(TLUT_RGBA16);
        rdpq_mode_filter(FILTER_BILINEAR);
        rdpq_mode_dithering(DITHER_SQUARE_SQUARE);
        rdpq_mode_combiner(RDPQ_COMBINER2(
            (TEX0, TEX1, PRIM, TEX1), (0, 0, 0, 1),
            (COMBINED, 0, SHADE, 0),  (0, 0, 0, 1)
        ));
        rdpq_mode_blender(0);
        rdpq_mode_fog(RDPQ_FOG_STANDARD);
    rdpq_mode_end();
    const int glint_wave = combat.reduced_motion ? 0
        : view::ambient_wave_q12(frame_count / 2U, 41U) * 18 / 4096;
    const std::uint8_t mix_level = static_cast<std::uint8_t>(std::clamp(166 + glint_wave, 144, 192));
    rdpq_set_prim_color({mix_level, mix_level, mix_level, 255});
    const surface_t surf = sprite_get_pixels(image);
    rdpq_tex_upload_tlut(sprite_get_palette(image), 0, sprite_get_palette_used_colors(image));
    rdpq_texparms_t layer0{};
    layer0.s.repeats = REPEAT_INFINITE;
    layer0.t.repeats = REPEAT_INFINITE;
    rdpq_texparms_t layer1{};
    layer1.s.repeats = REPEAT_INFINITE;
    layer1.t.repeats = REPEAT_INFINITE;
    layer1.s.mirror = MIRROR_REPEAT;
    if (!combat.reduced_motion && board.water_axis != 0) {
        const float secondary = static_cast<float>((frame_count * 2U) & 511U) / 16.0F;
        const float cross = static_cast<float>(view::ambient_wave_q12(frame_count / 3U, 73U)) * 3.0F / 4096.0F;
        layer1.s.translate = board.water_axis == 2 ? secondary : (8.0F + cross);
        layer1.t.translate = board.water_axis == 1 ? secondary : (8.0F + cross);
    } else if (!combat.reduced_motion) {
        // Gentle opposing ripple drift for still lakes and moats.
        const float drift = static_cast<float>((frame_count) & 511U) / 24.0F;
        layer1.s.translate = 8.0F + drift;
        layer1.t.translate = 16.0F - drift * 0.5F;
    } else {
        layer1.s.translate = 8.0F;
        layer1.t.translate = 8.0F;
    }
    rdpq_tex_multi_begin();
        rdpq_tex_upload(TILE0, &surf, &layer0);
        rdpq_tex_reuse(TILE1, &layer1);
    rdpq_tex_multi_end();
    if (!combat.reduced_motion) {
        if (board.water_axis != 0) {
            const auto drift = static_cast<std::int16_t>(-static_cast<int>((frame_count * 4U) & 1023U));
            const auto shimmer = static_cast<std::int16_t>(view::ambient_wave_q12(frame_count / 2U, 29U) * 14 / 4096);
            const std::int16_t off_s = board.water_axis == 2 ? drift : shimmer;
            const std::int16_t off_t = board.water_axis == 1 ? drift : shimmer;
            t3d_state_set_vertex_fx(T3D_VERTEX_FX_UV_OFFSET, off_s, off_t);
        } else {
            const auto sx = static_cast<std::int16_t>(view::ambient_wave_q12(frame_count / 2U, 19U) * 16 / 4096);
            const auto st = static_cast<std::int16_t>(view::ambient_wave_q12(frame_count / 3U, 53U) * 16 / 4096);
            t3d_state_set_vertex_fx(T3D_VERTEX_FX_UV_OFFSET, sx, st);
        }
    }
}

void end_flowing_water() {
    t3d_state_set_vertex_fx(T3D_VERTEX_FX_NONE, 0, 0);
    rdpq_mode_combiner(RDPQ_COMBINER_TEX_SHADE);
}

// Ground arenas store each perimeter in slots 2,0,1,3. The native quad
// command therefore retains the original diagonal, face order and winding.
void draw_ground_range(T3DVertPacked* vertices, std::size_t begin, std::size_t end) {
    for (; begin < end; begin += kBatchCells) {
        const auto count = static_cast<std::uint32_t>(std::min(kBatchCells, end - begin));
        t3d_vert_load(vertices + begin * 2U, 0, count * 4U);
        t3d_quad_draw_unindexed(0, count);
        t3d_tri_sync();
    }
}

void prepare_ground_commands() {
    // Tactical sight can regroup the visible cells during the battle.
    if (board.game.sight()) return;
    constexpr unsigned battle_reserve = 64U * 1024U;
    const auto cells = board.ground_batches.back().end;
    const auto streams = board.ground_batches.size();
    const auto command_space = (cells / kBatchCells + streams) * 64U + streams * 256U + 4096U;
    heap_stats_t before{};
    sys_get_heap_stats(&before);
    if (before.free < static_cast<int>(command_space + battle_reserve) ||
        before.free - before.fragmented < static_cast<int>(command_space)) return;

    std::size_t begin = 0;
    for (auto& group : board.ground_batches) {
        if (begin == group.end) continue;
        rspq_block_begin();
        draw_ground_range(board.cells, begin, group.end);
        group.commands = rspq_block_end();
        begin = group.end;
    }
    if (board.elevation_vertex_count > 0U) {
        rspq_block_begin();
        draw_ground_range(board.elevation, 0U, board.elevation_vertex_count / 4U);
        board.elevation_commands = rspq_block_end();
    }
    heap_stats_t after{};
    sys_get_heap_stats(&after);
    if (after.free < static_cast<int>(battle_reserve)) {
        release_ground_commands();
        return;
    }
    debugf("GRANDLEON_N64_GROUND_COMMANDS retained_bytes=%d free=%d\n", after.used - before.used, after.free);
}

void update_apron_visibility() {
    if (apron_draw_batch_count == 0U) return;
    auto* camera = P64::SceneManager::getCurrent().getCamera();
    if (!camera || camera->projection != P64::Camera::Projection::ORTHOGRAPHIC) {
        apron_view_valid = false;
        for (std::size_t i = 0; i < apron_draw_batch_count; ++i) apron_draw_batches[i].visible = true;
        return;
    }
    const float vertical = camera->orthoSize * P64::Renderer::getRenderScale();
    const auto& matrix = camera->getViewMatrix();
    // Cache the two screen axes and their orthographic half-extents in render units.
    const std::array<float, 10> view{
        matrix.m[0][0], matrix.m[1][0], matrix.m[2][0], matrix.m[3][0], vertical * camera->aspectRatio,
        matrix.m[0][1], matrix.m[1][1], matrix.m[2][1], matrix.m[3][1], vertical
    };
    if (apron_view_valid && apron_view == view) return;
    apron_view = view;
    apron_view_valid = true;
    const auto outside_axis = [&](const ApronDrawBatch& batch, unsigned axis) {
        const auto base = axis * 5U;
        float centre = view[base + 3U];
        float radius = 0.0F;
        for (unsigned component = 0; component < 3U; ++component) {
            const auto coefficient = view[base + component];
            centre += coefficient * static_cast<float>(batch.low[component] + batch.high[component]) * 0.5F;
            radius += std::fabs(coefficient) * static_cast<float>(batch.high[component] - batch.low[component]) * 0.5F;
        }
        // Leave 12 render units at each edge for fixed-point viewport rounding.
        return std::fabs(centre) > view[base + 4U] + radius + 12.0F;
    };
    for (std::size_t i = 0; i < apron_draw_batch_count; ++i) {
        auto& batch = apron_draw_batches[i];
        batch.visible = !outside_axis(batch, 0U) && !outside_axis(batch, 1U);
    }
}

void draw_apron_batches(std::size_t begin, std::size_t end) {
    for (; begin < end; ++begin) {
        const auto& batch = apron_draw_batches[begin];
        if (batch.visible) draw_ground_range(board.apron, batch.begin, batch.end);
    }
}

void draw_environment() {
    update_apron_visibility();
    rdpq_mode_begin();
        rdpq_mode_zbuf(true, true);
        rdpq_mode_antialias(AA_REDUCED);
        rdpq_mode_dithering(DITHER_SQUARE_SQUARE);
        rdpq_mode_combiner(RDPQ_COMBINER_SHADE);
        rdpq_mode_blender(0);
        rdpq_mode_fog(RDPQ_FOG_STANDARD);
    rdpq_mode_end();
    t3d_state_set_drawflags(static_cast<T3DDrawFlags>(
        T3D_FLAG_SHADED | T3D_FLAG_DEPTH
    ));
    t3d_vert_load(board.ground, 0, kGroundVertexCount);
    t3d_tri_draw(0, 1, 2);
    t3d_tri_draw(0, 2, 3);
    t3d_tri_sync();
    rdpq_mode_combiner(RDPQ_COMBINER_TEX_SHADE);
    rdpq_mode_tlut(TLUT_RGBA16);
    rdpq_mode_filter(FILTER_BILINEAR);
    rdpq_sprite_upload(TILE0, board.terrain, nullptr);
    t3d_state_set_drawflags(static_cast<T3DDrawFlags>(T3D_FLAG_SHADED | T3D_FLAG_TEXTURED | T3D_FLAG_DEPTH));
    draw_apron_batches(0U, apron_land_batch_count);
    if (board.apron_land_count < board.apron_cell_count &&
        board.water_batch != 0U && board.water_batch < board.ground_batches.size()) {
        begin_flowing_water(board.ground_batches[board.water_batch].image);
        draw_apron_batches(apron_land_batch_count, apron_draw_batch_count);
        end_flowing_water();
    }
}

void draw_board_cells() {
    rdpq_mode_begin();
        rdpq_mode_zbuf(true, true);
        rdpq_mode_antialias(AA_REDUCED);
        rdpq_mode_tlut(TLUT_RGBA16);
        rdpq_mode_filter(FILTER_BILINEAR);
        rdpq_mode_dithering(DITHER_SQUARE_SQUARE);
        rdpq_mode_combiner(RDPQ_COMBINER_TEX_SHADE);
        rdpq_mode_blender(0);
        rdpq_mode_fog(RDPQ_FOG_STANDARD);
    rdpq_mode_end();
    t3d_state_set_drawflags(static_cast<T3DDrawFlags>(T3D_FLAG_SHADED | T3D_FLAG_TEXTURED | T3D_FLAG_DEPTH));
    t3d_state_set_vertex_fx(T3D_VERTEX_FX_NONE, 0, 0);
    const auto& frustum = t3d_viewport_get()->viewFrustum;
    std::size_t begin = 0;
    for (std::size_t batch_index = 0; batch_index < board.ground_batches.size(); ++batch_index) {
        const auto& group = board.ground_batches[batch_index];
        if (group.end == begin) continue;
        if (board.ground_batches.size() > 4U &&
            !t3d_frustum_vs_aabb_s16(&frustum, group.min, group.max)) {
            begin = group.end;
            continue;
        }
        const bool flowing_water = board.water_batch != 0U && batch_index == board.water_batch;
        if (flowing_water) {
            begin_flowing_water(group.image);
        } else {
            rdpq_sprite_upload(TILE0, group.image, nullptr);
        }
        if (group.commands) rspq_block_run(group.commands);
        else draw_ground_range(board.cells, begin, group.end);
        if (flowing_water) {
            end_flowing_water();
        }
        begin = group.end;
    }
}

void use_surface_detail(sprite_t* swatch = nullptr, bool clamp_t = false) {
    sprite_t* active = swatch ? swatch : board.surface_detail;
    rdpq_mode_begin();
        rdpq_mode_zbuf(true, true);
        rdpq_mode_antialias(AA_REDUCED);
        rdpq_mode_tlut(TLUT_NONE);
        rdpq_mode_filter(FILTER_BILINEAR);
        rdpq_mode_dithering(DITHER_SQUARE_SQUARE);
        rdpq_mode_combiner(RDPQ_COMBINER_TEX_SHADE);
        rdpq_mode_blender(0);
        rdpq_mode_fog(RDPQ_FOG_STANDARD);
    rdpq_mode_end();
    rdpq_texparms_t parms{};
    parms.s.repeats = REPEAT_INFINITE;
    parms.t.repeats = clamp_t ? 1 : REPEAT_INFINITE;
    if (active) {
        if (active->width >= 64) parms.s.scale_log = -1;
        if (!clamp_t && active->height >= 64) parms.t.scale_log = -1;
    }
    rdpq_sprite_upload(TILE0, active, &parms);
    t3d_state_set_drawflags(static_cast<T3DDrawFlags>(
        T3D_FLAG_SHADED | T3D_FLAG_TEXTURED | T3D_FLAG_DEPTH
    ));
}

void draw_elevation() {
    if (board.elevation_vertex_count == 0U) return;
    use_surface_detail(board.cliff_rock, true);
    if (board.elevation_commands) {
        rspq_block_run(board.elevation_commands);
    } else {
        draw_ground_range(board.elevation, 0U, board.elevation_vertex_count / 4U);
    }
}

// Seven 8-vertex forms leave 14 transformed vertex slots (504 bytes)
// for the largest index DMA, 210 padded halfwords. Restart each triangle
// so crossed reeds keep both windings and stonework keeps its face order.
constexpr unsigned kFormsPerDraw = 7;
constexpr auto form_stream_offsets(unsigned words_per_form) {
    std::array<unsigned, kFormsPerDraw + 1> offsets{};
    for (unsigned count = 1; count <= kFormsPerDraw; ++count) {
        offsets[count] = offsets[count - 1] + ((count * words_per_form + 3U) & ~3U);
    }
    return offsets;
}
void draw_form_range(T3DVertPacked* vertices, std::size_t begin, std::size_t count, bool crossed) {
    constexpr std::array<std::uint8_t, 30> box{
        0,1,5, 0,5,4, 1,2,6, 1,6,5, 2,3,7, 2,7,6, 3,0,4, 3,4,7, 4,5,6, 4,6,7
    };
    constexpr std::array<std::uint8_t, 24> reeds{
        0,1,4, 0,4,5, 4,1,0, 5,4,0, 2,3,6, 2,6,7, 6,3,2, 7,6,2
    };
    static constexpr auto box_offsets = form_stream_offsets(box.size());
    static constexpr auto reed_offsets = form_stream_offsets(reeds.size());
    alignas(16) static std::array<std::int16_t, box_offsets.back()> boxes{};
    alignas(16) static std::array<std::int16_t, reed_offsets.back()> plants{};
    static bool ready[2][kFormsPerDraw]{};
    assert(count && count <= kFormsPerDraw);
    static_assert((box_offsets[7] - box_offsets[6]) * 2 <= (T3D_VERTEX_CACHE_SIZE - kFormsPerDraw * 8) * 36);
    const auto* shape = crossed ? reeds.data() : box.data();
    const unsigned words = crossed ? reeds.size() : box.size();
    auto* stream = crossed ? plants.data() + reed_offsets[count - 1] : boxes.data() + box_offsets[count - 1];
    if (!ready[crossed][count - 1]) {
        for (unsigned i = 0; i < count * words; ++i) {
            const unsigned vertex = (i / words) * 8U + shape[i % words];
            stream[i] = static_cast<std::int16_t>(vertex | (i && i % 3 == 0 ? 0x8000U : 0U));
        }
        t3d_indexbuffer_convert(stream, count * words);
        data_cache_hit_writeback(stream, count * words * sizeof(*stream));
        ready[crossed][count - 1] = true;
    }
    t3d_vert_load(vertices + begin * 4U, 0, count * 8U);
    t3d_tri_draw_strip_and_sync(stream, count * words);
}

void draw_terrain_forms() {
    if (board.terrain_form_count == 0U) return;
    const auto double_sided = [](std::uint8_t shape) {
        return shape >= static_cast<std::uint8_t>(TerrainFormShape::leaves);
    };
    // Gently sway water reeds & swamp rushes with the same world wind rhythm.
    const std::uint32_t reed_tick = frame_count / 2U;
    for (std::size_t i = 0; i < board.terrain_form_count; ++i) {
        const auto shape = static_cast<TerrainFormShape>(board.terrain_form_shapes[i]);
        if (shape < TerrainFormShape::reed) continue;
        const int wave = combat.reduced_motion ? 0
            : view::ambient_wave_q12(reed_tick, static_cast<std::uint32_t>(i * 23U));
        const auto sway = static_cast<std::int8_t>(wave * 2 / 4096);
        const int shift = sway - board.terrain_form_sway[i];
        if (shift != 0) {
            for (unsigned top : {1U, 3U, 4U, 5U, 6U, 7U}) {
                auto* pos = t3d_vertbuffer_get_pos(board.terrain_forms,
                    static_cast<int>(i * kTerrainFormVertexCount + top));
                pos[0] = static_cast<std::int16_t>(pos[0] + shift);
            }
            board.terrain_form_sway[i] = sway;
        }
    }
    use_surface_detail();
    for (std::size_t begin = 0; begin < board.terrain_form_count;) {
        const bool is_crossed = double_sided(board.terrain_form_shapes[begin]);
        std::size_t count = 1;
        while (count < kFormsPerDraw && begin + count < board.terrain_form_count &&
               double_sided(board.terrain_form_shapes[begin + count]) == is_crossed) ++count;
        draw_form_range(board.terrain_forms, begin, count, is_crossed);
        begin += count;
    }
}

void draw_landmark() {
    if (board.landmark_vertex_count == 0U) return;
    const std::size_t box_count = board.landmark_vertex_count / 8U;
    use_surface_detail(board.bridge_wood);
    for (std::size_t begin = 0; begin < box_count; begin += kFormsPerDraw) {
        draw_form_range(board.landmark, begin, std::min<std::size_t>(kFormsPerDraw, box_count - begin), false);
    }
}

void draw_visual_visibility() {
    if (board.visibility_vertex_count == 0U) return;
    rdpq_mode_begin();
        rdpq_mode_zbuf(true, true);
        rdpq_mode_antialias(AA_REDUCED);
        rdpq_mode_dithering(DITHER_SQUARE_SQUARE);
        rdpq_mode_combiner(RDPQ_COMBINER_SHADE);
        rdpq_mode_blender(0);
        rdpq_mode_fog(RDPQ_FOG_STANDARD);
    rdpq_mode_end();
    t3d_state_set_drawflags(static_cast<T3DDrawFlags>(
        T3D_FLAG_SHADED | T3D_FLAG_DEPTH
    ));
    const std::size_t cell_count = board.visibility_vertex_count / 4U;
    for (std::size_t begin = 0; begin < cell_count; begin += kBatchCells) {
        const std::size_t count = std::min(kBatchCells, cell_count - begin);
        t3d_vert_load(
            board.visibility + begin * 2U, 0,
            static_cast<std::uint32_t>(count * 4U)
        );
        for (std::size_t local = 0; local < count; ++local) {
            const std::uint8_t first = static_cast<std::uint8_t>(local * 4U);
            t3d_tri_draw(first + 0U, first + 1U, first + 2U);
            t3d_tri_draw(first + 0U, first + 2U, first + 3U);
        }
        t3d_tri_sync();
    }
}

void draw_trees(int active_lights = 1) {
    use_surface_detail(board.tree_detail);
    rdpq_mode_alphacompare(1);
    const std::uint32_t wind_tick = frame_count / 2U;
    const auto& frustum = t3d_viewport_get()->viewFrustum;
    int current_lights = 1;
    for (const auto& group : board.tree_groups) {
        if (board.tree_groups.size() > 1 && !t3d_frustum_vs_aabb_s16(&frustum, group.min, group.max)) continue;
        // Enable flickering firelight only on tree groups near an active point light.
        int desired_lights = 1;
        if (active_lights > 1) {
            for (std::size_t li = 0U; li < board.point_light_count; ++li) {
                const auto& pl = board.point_lights[li];
                const int pad = static_cast<int>(pl.radius) + 24;
                if (pl.x + pad >= group.min[0] && pl.x - pad <= group.max[0] &&
                    pl.z + pad >= group.min[2] && pl.z - pad <= group.max[2]) {
                    desired_lights = active_lights;
                    break;
                }
            }
        }
        if (desired_lights != current_lights) {
            t3d_light_set_count(desired_lights);
            current_lights = desired_lights;
        }
        for (std::size_t index = group.begin; index < group.end; ++index) {
            // Coherent world-space rolling wind wave across the canopy while
            // keeping every trunk and shadow footprint rooted.
            const std::uint32_t phase = board.tree_wind_phase[index];
            const auto breeze_x = combat.reduced_motion ? 0
                : view::ambient_wave_q12(wind_tick, phase);
            const auto breeze_z = combat.reduced_motion ? 0
                : view::ambient_wave_q12(wind_tick / 2U, phase ^ 29U);
            const int amplitude = 2 + static_cast<int>(index % 3U);
            const auto sway_x = static_cast<std::int8_t>(breeze_x * amplitude / 4096);
            const auto sway_z = static_cast<std::int8_t>(breeze_z * 2 / 4096);
            const int shift_x = sway_x - board.tree_sway[index];
            const int shift_z = sway_z - board.tree_sway_z[index];
            if (shift_x != 0 || shift_z != 0) {
                for (std::size_t crown = 5U; crown < kTreeVertexCount; ++crown) {
                    auto* position = t3d_vertbuffer_get_pos(board.trees,
                        static_cast<int>(index * kTreeVertexCount + crown));
                    // Upper canopy catches more of the gust; lower crown stays rooted.
                    const int weight = (crown >= 12U && crown <= 18U) ? 2 : 1;
                    position[0] += shift_x * weight;
                    position[2] += shift_z * weight;
                }
                board.tree_sway[index] = sway_x;
                board.tree_sway_z[index] = sway_z;
            }
        }
        rspq_block_run(group.commands);
    }
    rdpq_mode_alphacompare(0);
    if (current_lights != 1) t3d_light_set_count(1);
}

void draw_units() {
    rdpq_mode_begin();
        rdpq_mode_zbuf(true, true);
        rdpq_mode_antialias(AA_NONE);
        rdpq_mode_tlut(TLUT_RGBA16);
        rdpq_mode_filter(FILTER_BILINEAR);
        rdpq_mode_dithering(DITHER_SQUARE_NONE);
        rdpq_mode_combiner(RDPQ_COMBINER_TEX_SHADE);
        rdpq_mode_alphacompare(1);
        rdpq_mode_blender(0);
        rdpq_mode_fog(0);
    rdpq_mode_end();
    t3d_state_set_drawflags(static_cast<T3DDrawFlags>(
        T3D_FLAG_SHADED | T3D_FLAG_TEXTURED | T3D_FLAG_DEPTH | T3D_FLAG_NO_LIGHT
    ));
    struct UnitDraw {
        sprite_t* sprite;
        std::size_t slot;
        std::uint8_t flash;
    };
    std::array<UnitDraw, kMaxUnits> draws{};
    std::size_t draw_count = 0U;
    std::size_t visual_index = 0;
    for (const sim::UnitSnapshot& authoritative : board.game.snapshot().units) {
        const sim::UnitSnapshot& unit = presented_unit(authoritative);
        if (!board_figure_visible(unit)) continue;
        // The authored 84px close poses are composed in screen space because
        // they exceed one CI4 TMEM load. Keep board sprites resident beneath
        // the eight-frame stage crossfade.
        const VisualPose board_pose = close_combat_phase()
            ? VisualPose::idle : pose_for_unit(unit);
        sprite_t* sprite = sprite_for_unit(unit, board_pose, motion.active && motion.unit == unit.id);
        if (sprite == nullptr || visual_index >= board.unit_count) continue;
        const auto heading = screen_heading(heading_for_unit(unit));
        if (grandleon_project_review_driver && motion.active && motion.unit == unit.id &&
            has_directional_board_art(unit) &&
            (heading == view::BoardHeading::north || heading == view::BoardHeading::south)) {
            const bool north = heading == view::BoardHeading::north;
            const bool passing = board_pose == VisualPose::moving;
            const std::size_t checkpoint = (north ? 0U : 2U) + (passing ? 1U : 0U);
            if (!board.directional_checkpoints[checkpoint]) {
                board.directional_checkpoints[checkpoint] = true;
                debugf("CHECKPOINT PYRITE_WALK_%s_%s\n", north ? "NORTH" : "SOUTH", passing ? "PASS" : "CONTACT");
            }
        }
        const bool hidden_for_close = close_overlay_alpha() == 255U;
        if (!hidden_for_close && draw_count < draws.size()) {
            draws[draw_count++] = {sprite, visual_index, board.unit_flash[visual_index]};
        }
        ++visual_index;
    }
    // Depth-buffered alpha-cutout billboards are order-independent; sorting by
    // sprite pointer eliminates 50-75% of redundant 2 KiB CI4+TLUT TMEM loads.
    std::sort(draws.begin(), draws.begin() + static_cast<std::ptrdiff_t>(draw_count),
        [](const UnitDraw& a, const UnitDraw& b) {
            return a.sprite < b.sprite;
        });
    sprite_t* uploaded = nullptr;
    for (std::size_t i = 0U; i < draw_count; ++i) {
        const auto& item = draws[i];
        if (item.flash > 0U) {
            rdpq_mode_combiner(RDPQ_COMBINER1(
                (1, TEX0, ENV, TEX0), (TEX0, 0, SHADE, 0)));
            rdpq_set_env_color({item.flash, item.flash, static_cast<std::uint8_t>(item.flash * 3U / 4U), 255});
        }
        if (item.sprite != uploaded) {
            rdpq_sprite_upload(TILE0, item.sprite, nullptr);
            uploaded = item.sprite;
        }
        t3d_vert_load(board.units + item.slot * 2U, 0, 4);
        t3d_tri_draw(0, 1, 2);
        t3d_tri_draw(0, 2, 3);
        t3d_tri_sync();
        if (item.flash > 0U) {
            rdpq_mode_combiner(RDPQ_COMBINER_TEX_SHADE);
        }
    }
    // Render dissolving defeated-unit ghosts on the tactical map using unused
    // tail slots of board.units (zero extra vertex buffer memory).
    if (close_overlay_alpha() < 255U) {
        const float yaw_x = current_camera.eye_z - current_camera.target_z;
        const float yaw_z = current_camera.target_x - current_camera.eye_x;
        const float yaw_length = std::max(0.01F, std::sqrt(yaw_x * yaw_x + yaw_z * yaw_z));
        const std::int16_t rx = static_cast<std::int16_t>(kBoardFigureHalfWidth * yaw_x / yaw_length);
        const std::int16_t rz = static_cast<std::int16_t>(kBoardFigureHalfWidth * yaw_z / yaw_length);
        const fm_vec3_t fwd = {{0.0F, 0.0F, 1.0F}};
        const std::uint16_t norm = t3d_vert_pack_normal(&fwd);
        bool ghost_mode = false;
        std::size_t ghost_slot = board.unit_count;
        for (auto& g : board.fallen) {
            if (!g.active || g.sprite == nullptr || ghost_slot >= kMaxUnits) continue;
            const std::uint32_t age = frame_count >= g.started ? (frame_count - g.started) : 0U;
            if (age >= 24U) {
                g.active = false;
                continue;
            }
            if (!ghost_mode) {
                rdpq_mode_begin();
                    rdpq_mode_zbuf(true, false);
                    rdpq_mode_tlut(TLUT_RGBA16);
                    rdpq_mode_filter(FILTER_BILINEAR);
                    rdpq_mode_combiner(RDPQ_COMBINER1(
                        (1, TEX0, ENV, TEX0), (TEX0, 0, PRIM, 0)));
                    rdpq_mode_alphacompare(1);
                    rdpq_mode_blender(RDPQ_BLENDER_MULTIPLY);
                    rdpq_mode_fog(0);
                rdpq_mode_end();
                ghost_mode = true;
            }
            const float fade = static_cast<float>(age) / 24.0F;
            const std::uint8_t ga = static_cast<std::uint8_t>(std::round(255.0F * (1.0F - fade)));
            const std::uint8_t gf = frame_count < g.started ? 0U : age < 8U ? 190U : 96U;
            const std::int16_t sink = static_cast<std::int16_t>(std::round(fade * 8.0F));
            const std::int16_t uv_end = static_cast<std::int16_t>(63 << 5);
            const std::int16_t lu = g.facing_left ? uv_end : 0;
            const std::int16_t ru = g.facing_left ? 0 : uv_end;
            const std::size_t base = ghost_slot * kUnitVertexCount;
            const std::uint32_t tint = pack_rgba(255U, 240U, 220U, ga);
            set_vertex(board.units, base + 0U, g.x - rx, g.y - sink, g.z - rz, tint, lu, uv_end, norm);
            set_vertex(board.units, base + 1U, g.x + rx, g.y - sink, g.z + rz, tint, ru, uv_end, norm);
            set_vertex(board.units, base + 2U, g.x + rx, g.y + kBoardFigureHeight - sink, g.z + rz, tint, ru, 0, norm);
            set_vertex(board.units, base + 3U, g.x - rx, g.y + kBoardFigureHeight - sink, g.z - rz, tint, lu, 0, norm);
            rdpq_set_prim_color({255, 255, 255, ga});
            rdpq_set_env_color({gf, gf, static_cast<std::uint8_t>(gf * 3U / 4U), 255});
            rdpq_sprite_upload(TILE0, g.sprite, nullptr);
            t3d_vert_load(board.units + ghost_slot * 2U, 0, 4);
            t3d_tri_draw(0, 1, 2);
            t3d_tri_draw(0, 2, 3);
            t3d_tri_sync();
            ++ghost_slot;
        }
    }
}

void draw_cursor() {
    rdpq_mode_begin();
        rdpq_mode_zbuf(true, false);
        rdpq_mode_antialias(AA_NONE);
        rdpq_mode_dithering(DITHER_SQUARE_NONE);
        rdpq_mode_combiner(RDPQ_COMBINER_SHADE);
        rdpq_mode_blender(RDPQ_BLENDER_MULTIPLY);
        rdpq_mode_fog(0);
    rdpq_mode_end();
    t3d_state_set_drawflags(
        static_cast<T3DDrawFlags>(T3D_FLAG_SHADED | T3D_FLAG_DEPTH)
    );
    constexpr std::size_t vertices_per_batch = kBatchCells * 4U;
    for (std::size_t begin = 0U; begin < board.cursor_vertex_count;
         begin += vertices_per_batch) {
        const std::size_t count = std::min(
            vertices_per_batch, board.cursor_vertex_count - begin
        );
        t3d_vert_load(
            board.cursor + begin / 2U, 0,
            static_cast<std::uint32_t>(count)
        );
        for (std::uint8_t first = 0U; first < count; first += 4U) {
            t3d_tri_draw(first + 0U, first + 1U, first + 2U);
            t3d_tri_draw(first + 0U, first + 2U, first + 3U);
        }
        t3d_tri_sync();
    }
}

const sim::UnitSnapshot* find_unit(sim::UnitId id) {
    for (const sim::UnitSnapshot& unit : board.game.snapshot().units) {
        if (unit.id == id) return &unit;
    }
    return nullptr;
}

void plan_motion(
    const sim::EncounterSnapshot& snapshot,
    sim::UnitId unit_id,
    sim::Position destination
) {
    planned_motion = {};
    const sim::UnitSnapshot* actor = nullptr;
    for (const sim::UnitSnapshot& unit : snapshot.units) {
        if (unit.id == unit_id) actor = &unit;
    }
    if (actor == nullptr || !sim::on_board(*actor) ||
        actor->position == destination) {
        return;
    }
    const auto route = sim::movement_route(snapshot, unit_id, destination);
    if (board.game.sight() && (!board_cell_visible(actor->position) || !board_cell_visible(destination) ||
        std::any_of(route.tiles.begin(), route.tiles.end(), [](auto tile) { return !board_cell_visible(tile); }))) {
        return;
    }
    planned_motion.unit = unit_id;
    planned_motion.from = actor->position;
    planned_motion.to = destination;
    if (!route.tiles.empty()) {
        planned_motion.route_count = route.tiles.size();
        std::copy(route.tiles.begin(), route.tiles.end(), planned_motion.route.begin());
    } else {
        planned_motion.route_count = 1U;
        planned_motion.route[0] = destination;
    }
    planned_motion.valid = true;
}

CameraPose close_camera_for(
    sim::Position attacker,
    sim::Position defender,
    const CameraPose& tactical
) {
    const auto width = board.content->definition.width;
    const auto height = board.content->definition.height;
    const float render_scale = P64::Renderer::getRenderScale();
    const float attacker_x = world_x(attacker.x, width) / render_scale;
    const float attacker_z = world_z(attacker.y, height) / render_scale;
    const float defender_x = world_x(defender.x, width) / render_scale;
    const float defender_z = world_z(defender.y, height) / render_scale;
    const float midpoint_x = (attacker_x + defender_x) * 0.5F;
    const float midpoint_z = (attacker_z + defender_z) * 0.5F;
    const std::size_t attacker_index =
        static_cast<std::size_t>(attacker.y) * width + attacker.x;
    const std::size_t defender_index =
        static_cast<std::size_t>(defender.y) * width + defender.x;
    const float surface = static_cast<float>(std::max(
        walkable_surface_height(attacker_index),
        walkable_surface_height(defender_index)
    )) / render_scale;
    // Keep the tactical yaw and pitch. The previous pair-perpendicular orbit
    // made fixed billboards turn edge-on and exposed a giant raw tile crop.
    // This is a target/ortho dolly only; the final eight frames hand off to a
    // screen-space terrain stage with stable actor sides.
    const float direction_x = tactical.eye_x - tactical.target_x;
    const float direction_y = tactical.eye_y - tactical.target_y;
    const float direction_z = tactical.eye_z - tactical.target_z;
    const float direction_length = std::max(
        0.01F,
        std::sqrt(
            direction_x * direction_x + direction_y * direction_y +
            direction_z * direction_z
        )
    );
    constexpr float distance = 4.85F;
    const float target_y = surface + 0.52F;
    return {
        midpoint_x + direction_x / direction_length * distance,
        target_y + direction_y / direction_length * distance,
        midpoint_z + direction_z / direction_length * distance,
        midpoint_x,
        target_y,
        midpoint_z,
        1.48F,
    };
}

void finish_combat(bool skipped) {
    apply_camera(combat.tactical_camera);
    assert(board.game.encounter().canonical_hash() == combat.authoritative_hash);
    combat.active = false;
    combat.skipped = skipped;
    combat.phase = CombatPhase::inactive;
    unload_close_art();
    ++combat.exchanges;
    // Hold the exact restored board long enough to read as a return, not an
    // immediate jump into the next opposing command in the deterministic film.
    replay.next_frame = frame_count + 60U;
    // Give the restored tactical view several complete redraws before the
    // capture landmark. This keeps a checkpoint grab from photographing the
    // preceding return frame still held by the emulator window.
    restore_checkpoint_delay = 4U;
    if (battle_ui.phase == BattleUiPhase::result &&
        battle_ui.result_error == sim::CommandError::none) {
        battle_ui = {};
    }
}

void start_combat(
    const sim::UnitSnapshot& attacker_before,
    const sim::UnitSnapshot& defender_before
) {
    if (!combat.enabled) return;
    const auto health_after = [](const sim::UnitSnapshot& before) {
        if (const auto* after = find_unit(before.id)) return after->health;
        assert(board.game.sight());
        // The player already saw this combatant. Damage can remove them
        // from current sight, including when the last allied observer falls.
        // The public exchange still contains the damage dealt to that unit.
        int health = before.health;
        for (const auto& event : board.game.transition().events) {
            if (event.unit_id == before.id && event.type == sim::EventType::unit_damaged)
                health -= event.applied_damage();
        }
        return static_cast<std::int16_t>(std::max(0, health));
    };
    combat.active = true;
    combat.skipped = false;
    combat.phase = CombatPhase::entering;
    combat.phase_ticks = 0;
    combat.hit_stop = 0;
    combat.attacker_art = attacker_before;
    combat.defender_art = defender_before;
    unload_close_art();
    combat.attacker = attacker_before.id;
    combat.defender = defender_before.id;
    combat.attacker_position = attacker_before.position;
    combat.defender_position = defender_before.position;
    combat.attacker_health_before = attacker_before.health;
    combat.attacker_health_after = health_after(attacker_before);
    combat.defender_health_before = defender_before.health;
    combat.defender_health_after = health_after(defender_before);
    combat.first_damage = 0;
    combat.counter_damage = 0;
    combat.first_missed = false;
    combat.first_sound = combat.counter_sound = false;
    combat.counter_exists = false;
    combat.counter_missed = false;
    combat.close_checkpoint = false;
    combat.fly_checkpoint = false;
    combat.strike_checkpoint = false;
    combat.counter_checkpoint = false;
    combat.return_checkpoint = false;
    combat.restore_checkpoint = false;
    for (const sim::Event& event : board.game.transition().events) {
        const bool first = event.unit_id == defender_before.id &&
            event.related_unit_id == attacker_before.id;
        const bool answer = event.unit_id == attacker_before.id &&
            event.related_unit_id == defender_before.id;
        if (event.type == sim::EventType::unit_damaged) {
            if (first) combat.first_damage = event.applied_damage();
            if (answer) {
                combat.counter_exists = true;
                combat.counter_damage = event.applied_damage();
            }
        } else if (event.type == sim::EventType::attack_missed) {
            if (first) combat.first_missed = true;
            if (answer) {
                combat.counter_exists = true;
                combat.counter_missed = true;
            }
        }
    }
    combat.tactical_camera = current_camera;
    combat.close_camera = close_camera_for(
        attacker_before.position, defender_before.position,
        combat.tactical_camera
    );
    combat.authoritative_hash = board.game.encounter().canonical_hash();
    apply_camera(combat.tactical_camera);
    debugf(
        "GRANDLEON_PYRITE_COMBAT attacker=%lu defender=%lu damage=%d counter=%d "
        "counter_damage=%d hash=%llu\n",
        static_cast<unsigned long>(combat.attacker),
        static_cast<unsigned long>(combat.defender), combat.first_damage,
        combat.counter_exists ? 1 : 0, combat.counter_damage,
        board.game.sight() ? 0ULL : combat.authoritative_hash
    );
}

std::uint32_t phase_duration(CombatPhase phase) {
    switch (phase) {
        case CombatPhase::entering: return combat.reduced_motion ? 8U : 40U;
        case CombatPhase::first_strike: return 60U;
        case CombatPhase::counter: return 60U;
        case CombatPhase::returning: return combat.reduced_motion ? 6U : 34U;
        case CombatPhase::inactive: return 0U;
    }
    return 0U;
}

void enter_combat_phase(CombatPhase phase) {
    combat.phase = phase;
    combat.phase_ticks = 0;
    combat.hit_stop = 0;
}

void update_combat() {
    if (!combat.active) return;
    assert(board.game.encounter().canonical_hash() == combat.authoritative_hash);
    const bool fast = combat_fast_forward_held(board.game.local_players());
    if (combat.hit_stop && !fast) {
        --combat.hit_stop;
        return;
    }
    combat.hit_stop = 0;
    combat.phase_ticks += fast ? 3U : 1U;
    if (!fast && !combat.reduced_motion && combat.phase_ticks == 30U && close_combat_phase() &&
        !(combat.phase == CombatPhase::counter ? combat.counter_missed : combat.first_missed)) {
        combat.hit_stop = 2;
    }
    const std::uint32_t duration = phase_duration(combat.phase);
    const float progress = duration == 0U
        ? 1.0F
        : static_cast<float>(std::min(combat.phase_ticks, duration)) /
            static_cast<float>(duration);
    switch (combat.phase) {
        case CombatPhase::entering:
            apply_camera(combat.reduced_motion
                ? combat.close_camera
                : interpolate_camera(
                    combat.tactical_camera, combat.close_camera, progress, 0.55F
                ));
            if (combat.phase_ticks >= duration / 2U && !combat.fly_checkpoint) {
                debugf("CHECKPOINT PYRITE_COMBAT_FLY\n");
                combat.fly_checkpoint = true;
            }
            if (combat.phase_ticks >= duration) {
                apply_camera(combat.close_camera);
                enter_combat_phase(CombatPhase::first_strike);
            }
            break;
        case CombatPhase::first_strike:
            apply_camera(combat.close_camera);
            if (combat.phase_ticks >= 16U && !combat.first_sound) {
                play_effect(&board.combat_cues[combat.first_cue]);
                combat.first_sound = true;
            }
            if (combat.phase_ticks >= kCloseBlendFrames + 4U &&
                !combat.close_checkpoint) {
                debugf("CHECKPOINT PYRITE_COMBAT_CLOSE\n");
                combat.close_checkpoint = true;
            }
            if (combat.phase_ticks >= 32U && !combat.strike_checkpoint) {
                if (combat.first_missed) play_effect(&board.combat_cues[5]);
                else play_impact_cue();
                debugf("CHECKPOINT PYRITE_COMBAT_STRIKE\n");
                combat.strike_checkpoint = true;
            }
            if (combat.phase_ticks >= duration) {
                enter_combat_phase(combat.counter_exists
                    ? CombatPhase::counter : CombatPhase::returning);
            }
            break;
        case CombatPhase::counter:
            apply_camera(combat.close_camera);
            if (combat.phase_ticks >= 16U && !combat.counter_sound) {
                play_effect(&board.combat_cues[combat.counter_cue]);
                combat.counter_sound = true;
            }
            if (combat.phase_ticks >= 32U && !combat.counter_checkpoint) {
                if (combat.counter_missed) play_effect(&board.combat_cues[5]);
                else play_impact_cue();
                debugf("CHECKPOINT PYRITE_COMBAT_COUNTER\n");
                combat.counter_checkpoint = true;
            }
            if (combat.phase_ticks >= duration) {
                enter_combat_phase(CombatPhase::returning);
            }
            break;
        case CombatPhase::returning:
            apply_camera(combat.reduced_motion
                ? combat.tactical_camera
                : interpolate_camera(
                    combat.close_camera, combat.tactical_camera, progress, 0.35F
                ));
            if (combat.phase_ticks >= duration / 2U &&
                !combat.return_checkpoint) {
                debugf("CHECKPOINT PYRITE_COMBAT_RETURN\n");
                combat.return_checkpoint = true;
            }
            if (combat.phase_ticks >= duration) finish_combat(false);
            break;
        case CombatPhase::inactive:
            break;
    }
}

void remember_motion() {
    const gp::GameplaySlice::Transition& transition = board.game.transition();
    if (!transition.accepted ||
        transition.command.type != sim::CommandType::move ||
        transition.from == transition.to) {
        return;
    }
    if (board.game.sight() && (!planned_motion.valid || find_unit(transition.command.unit_id) == nullptr)) return;
    assert(planned_motion.valid &&
        planned_motion.unit == transition.command.unit_id &&
        planned_motion.from == transition.from &&
        planned_motion.to == transition.to &&
        planned_motion.route_count > 0U);
    if (motion.unit != transition.command.unit_id) motion.facing_left = false;
    motion.unit = transition.command.unit_id;
    motion.from = transition.from;
    motion.to = transition.to;
    motion.route = planned_motion.route;
    motion.route_count = planned_motion.route_count;
    motion.visibility_steps = 0U;
    const auto* mover = find_unit(motion.unit);
    motion.reveals_terrain = mover != nullptr && mover->side == sim::Side::first;
    motion.total_frames = static_cast<std::uint32_t>(
        view::slide_frames_for(static_cast<int>(motion.route_count))
    );
    motion.started = frame_count;
    motion.active = true;
    planned_motion.valid = false;
}

void remember_transition_events() {
    const gp::GameplaySlice::Transition& transition = board.game.transition();
    if (!transition.accepted) return;
    if (transition.sight_changed) {
        board.sight_geometry_dirty = true;
        board.formation_dirty = true;
        board.reach_actor = 0U;
        board.initiative_dirty = true;
        board.threat.invalidate();
        log_sight_board("update");
    }
    queue_event_moments(transition.events);
    for (const auto& event : board.game.settlement_events()) {
        retain_battle_event(board.battle_events, event);
        if (event.type != sim::EventType::hidden_item_found) continue;
        board.discovery = event;
        board.discovery_frame = frame_count;
        debugf("GRANDLEON_PYRITE_HIDDEN_ITEM x=%d y=%d on_ground=%u\n",
            event.position.x, event.position.y, event.ground_item_id != 0U ? 1U : 0U);
    }
}

void show_checkpoint_failure(std::uint8_t player = 0U) {
    replay.user_took_over = true;
    battle_ui = {};
    battle_ui.phase = BattleUiPhase::result;
    battle_ui.player = player;
    battle_ui.result_error = sim::CommandError::checkpoint_failed;
}

bool handle_command_checkpoint_failure(std::uint8_t player = 0U) {
    if (board.game.transition().error != sim::CommandError::checkpoint_failed) return false;
    show_checkpoint_failure(player);
    return true;
}

bool issue(gp::GameplaySlice::Action action, std::uint8_t player = 0U) {
    if (action == gp::GameplaySlice::Action::confirm &&
        board.game.selected(player) != 0U) {
        plan_motion(
            board.game.snapshot(), board.game.selected(player),
            board.game.cursor(player)
        );
    }
    const bool handled = board.game.input(action, player);
    if (!handled && handle_command_checkpoint_failure(player)) return true;
    if (action == gp::GameplaySlice::Action::cancel) play_interaction(cancel_cue);
    else if (action == gp::GameplaySlice::Action::confirm && !handled) play_interaction(refuse_cue);
    else if (action != gp::GameplaySlice::Action::confirm && handled) play_interaction(focus_cue);
    remember_transition_events();
    remember_motion();
    build_cursor_vertices();
    return handled;
}

const sim::UnitSnapshot* unit_at(sim::Position position) {
    for (const sim::UnitSnapshot& unit : board.game.snapshot().units) {
        if (sim::on_board(unit) && unit.position == position) return &unit;
    }
    return nullptr;
}

const sim::AbilityDefinition* ability_definition(sim::ContentId id) {
    for (const sim::AbilityDefinition& ability :
         board.game.encounter().abilities()) {
        if (ability.id == id) return &ability;
    }
    return nullptr;
}

bool actor_has_ability() {
    const sim::UnitSnapshot* actor = find_unit(battle_ui.actor);
    return actor != nullptr && !actor->ability_ids.empty();
}

std::uint8_t action_rows();

void open_action_menu(sim::UnitId actor, std::uint8_t player = 0U) {
    const sim::UnitSnapshot* unit = find_unit(actor);
    if (unit == nullptr || !board.game.can_control(*unit, player)) return;
    battle_ui = {};
    battle_ui.phase = BattleUiPhase::action;
    battle_ui.actor = actor;
    battle_ui.player = player;
    if (!unit->ability_ids.empty()) battle_ui.ability = unit->ability_ids.front();
}

enum class ActionChoiceKind : std::uint8_t {
    attack,
    ability,
    item,
    talk,
    wait,
    cancel,
    merchant,
#ifdef GRANDLEON_WEAPON_CONDITION
    weapon_menu,
#endif
    pack, pack_inventory, pack_ground, pack_entry, pack_loot,
    pack_pickup, pack_drop, pack_exchange, pack_next, pack_back,
};

struct ActionChoice final {
    sim::ContentId content{};
    grandleon::core::ContentCategory category{grandleon::core::ContentCategory::item};
    std::uint16_t quantity{};
    ActionChoiceKind kind{ActionChoiceKind::cancel};
#ifdef GRANDLEON_WEAPON_CONDITION
    std::uint64_t copy{};
    std::uint16_t uses{};
    std::uint16_t number{};
#endif
};
#ifndef GRANDLEON_WEAPON_CONDITION
static_assert(sizeof(ActionChoice) == 16U, "Keep the console action catalog compact");
#endif

struct ActionMenu final {
    std::array<ActionChoice, 32> choices{};
    std::size_t count{};

    void append(ActionChoiceKind kind, sim::ContentId content = 0U,
                grandleon::core::ContentCategory category = grandleon::core::ContentCategory::item,
                std::uint16_t quantity = 0U) {
        if (count < choices.size()) choices[count++] = {content, category, quantity, kind};
    }
#ifdef GRANDLEON_WEAPON_CONDITION
    void append_copy(ActionChoiceKind kind, sim::ContentId content,
                     grandleon::core::ContentCategory category, std::uint16_t quantity,
                     std::uint64_t copy, std::uint16_t uses, std::uint16_t number) {
        if (count < choices.size())
            choices[count++] = {content, category, quantity, kind, copy, uses, number};
    }
#endif
};

sim::AttackForecast battle_attack_forecast(sim::UnitId actor, sim::UnitId target,
    sim::ContentId weapon, [[maybe_unused]] std::uint64_t copy = 0U) {
    return sim::forecast_attack(board.game.snapshot(), actor, target,
        board.game.encounter().weapons(), weapon
#ifdef GRANDLEON_WEAPON_CONDITION
        , copy
#endif
    );
}

bool has_attack_target(sim::UnitId actor, sim::ContentId weapon) {
    const auto& units = board.game.snapshot().units;
    return std::any_of(units.begin(), units.end(), [=](const auto& target) {
        return sim::on_board(target) && board_cell_visible(target.position) &&
            battle_attack_forecast(actor, target.id, weapon);
    });
}

console::Message pack_choice_message(ActionChoiceKind kind) {
    switch (kind) {
        case ActionChoiceKind::pack: return console::Message::pack;
        case ActionChoiceKind::pack_inventory: return console::Message::inventory;
        case ActionChoiceKind::pack_ground: case ActionChoiceKind::pack_pickup: return console::Message::pick_up;
        case ActionChoiceKind::pack_drop: return console::Message::drop;
        case ActionChoiceKind::pack_exchange: return console::Message::exchange;
        case ActionChoiceKind::pack_next: return console::Message::next;
        case ActionChoiceKind::pack_back: return console::Message::back_button;
        default: return console::Message::leave;
    }
}

ActionMenu pack_menu() {
    ActionMenu menu;
    const auto* actor = find_unit(battle_ui.actor);
    if (actor == nullptr || actor->side != sim::Side::first || actor->local_player != battle_ui.player + 1U) return menu;
    const auto& snapshot = board.game.snapshot();
    const auto here = [&](const sim::GroundItem& pile) { return pile.position == actor->position && pile.stack.quantity != 0U; };
    if (battle_ui.pack_view == PackView::hub) {
        menu.append(ActionChoiceKind::pack_inventory);
        if (std::any_of(snapshot.ground_items.begin(), snapshot.ground_items.end(), here)) menu.append(ActionChoiceKind::pack_ground);
    } else if (battle_ui.pack_view == PackView::entry) {
        if (battle_ui.carried_category == grandleon::core::ContentCategory::item && !snapshot.collecting_loot) {
            const auto forecast = sim::forecast_item(snapshot, actor->id, actor->id, board.game.encounter().items(), battle_ui.carried_content);
            if (forecast && (forecast.kind != sim::ItemKind::restore || forecast.restored > 0)) menu.append(ActionChoiceKind::item, battle_ui.carried_content);
        }
        menu.append(ActionChoiceKind::pack_drop, battle_ui.carried_content, battle_ui.carried_category);
    } else if (battle_ui.pack_view == PackView::loot) {
        const auto pile = std::find_if(snapshot.ground_items.begin(), snapshot.ground_items.end(), [&](const auto& entry) { return entry.id == battle_ui.ground_item && here(entry); });
        if (pile != snapshot.ground_items.end()) {
            if (!actor->states_carry_capacity || sim::carried_count(actor->carried_inventory) < actor->carry_capacity) menu.append(ActionChoiceKind::pack_pickup);
            else if (!actor->carried_inventory.empty()) menu.append(ActionChoiceKind::pack_exchange);
        }
        menu.append(ActionChoiceKind::pack_back);
        return menu;
    } else {
        constexpr std::size_t page_size = 6U;
        const bool piles = battle_ui.pack_view == PackView::ground;
#ifdef GRANDLEON_WEAPON_CONDITION
        const bool weapons = battle_ui.pack_view == PackView::weapons;
        const auto begin = static_cast<std::size_t>(battle_ui.pack_page) * page_size;
        std::size_t total = 0;
        if (piles) {
            for (const auto& pile : snapshot.ground_items) {
                if (!here(pile)) continue;
                const auto index = total++;
                if (index < begin || index >= begin + page_size) continue;
                menu.append_copy(ActionChoiceKind::pack_loot, pile.id, pile.stack.category,
                    pile.stack.quantity, pile.condition.copy_id, pile.condition.uses,
                    static_cast<std::uint16_t>(index + 1U));
            }
        } else {
            sim::ContentId last_weapon = 0;
            bool can_strike = false;
            std::uint16_t number = 0;
            sim::visit_carried_entries(*actor, [&](const auto& entry) {
                ++number;
                if (weapons) {
                    if (entry.stack.category != grandleon::core::ContentCategory::weapon ||
                        (entry.condition.copy_id != 0 && entry.condition.uses == 0)) return;
                    if (last_weapon != entry.stack.content_id) {
                        last_weapon = entry.stack.content_id;
                        can_strike = has_attack_target(actor->id, last_weapon);
                    }
                    if (!can_strike) return;
                }
                const auto index = total++;
                if (index < begin || index >= begin + page_size) return;
                menu.append_copy(weapons ? ActionChoiceKind::attack : ActionChoiceKind::pack_entry,
                    entry.stack.content_id, entry.stack.category, entry.stack.quantity,
                    entry.copy_selector, entry.condition.uses, number);
            });
        }
        if (battle_ui.pack_page != 0 && begin >= total) {
            battle_ui.pack_page = 0;
            return pack_menu();
        }
#else
        const auto total = piles ? static_cast<std::size_t>(std::count_if(snapshot.ground_items.begin(), snapshot.ground_items.end(), here)) : actor->carried_inventory.size();
        if (static_cast<std::size_t>(battle_ui.pack_page) * page_size >= total) battle_ui.pack_page = 0U;
        const std::size_t begin = battle_ui.pack_page * page_size;
        for (std::size_t i = begin; i < total && i < begin + page_size; ++i) {
            if (piles) {
                std::size_t ordinal = 0;
                for (const auto& pile : snapshot.ground_items) {
                    if (!here(pile)) continue;
                    if (ordinal++ == i) { menu.append(ActionChoiceKind::pack_loot, pile.id, pile.stack.category, pile.stack.quantity); break; }
                }
            } else {
                const auto& stack = actor->carried_inventory[i];
                menu.append(ActionChoiceKind::pack_entry, stack.content_id, stack.category, stack.quantity);
            }
        }
#endif
        if (total > page_size) menu.append(ActionChoiceKind::pack_next);
    }
    menu.append(ActionChoiceKind::pack_back);
    return menu;
}


ActionMenu action_menu() {
    if (battle_ui.phase == BattleUiPhase::pack) return pack_menu();
    ActionMenu menu;
    const sim::UnitSnapshot* actor = find_unit(battle_ui.actor);
    if (actor == nullptr) return menu;
    if (board.game.snapshot().inventory_mode == sim::InventoryMode::carried) menu.append(ActionChoiceKind::pack);
    if (board.game.snapshot().collecting_loot) { menu.append(ActionChoiceKind::cancel); return menu; }
    if (board.durable_battle) {
        if (const auto merchant = board.durable_battle->merchant_status()) {
            const sim::Position tile{merchant->offer.x, merchant->offer.y};
            if (board_cell_visible(tile) && std::abs(tile.x - actor->position.x) + std::abs(tile.y - actor->position.y) == 1)
                menu.append(ActionChoiceKind::merchant);
        }
    }
#ifdef GRANDLEON_WEAPON_CONDITION
    if (!actor->weapon_condition.empty()) {
        if (std::any_of(actor->weapon_ids.begin(), actor->weapon_ids.end(), [&](const auto weapon) {
                return has_attack_target(actor->id, weapon);
            })) menu.append(ActionChoiceKind::weapon_menu);
    } else
#endif
    if (actor->weapon_ids.size() > 1U) {
        for (const auto weapon : actor->weapon_ids) {
            if (has_attack_target(actor->id, weapon)) menu.append(ActionChoiceKind::attack, weapon);
        }
    } else if (has_attack_target(actor->id, 0U)) {
        menu.append(ActionChoiceKind::attack);
    }
    for (const sim::ContentId ability : actor->ability_ids) {
        menu.append(ActionChoiceKind::ability, ability);
    }
    for (std::size_t index = 0; index < actor->item_ids.size() &&
         index < actor->item_counts.size(); ++index) {
        if (actor->item_counts[index] == 0U) continue;
        const sim::ItemForecast forecast = sim::forecast_item(
            board.game.snapshot(), actor->id, actor->id,
            board.game.encounter().items(), actor->item_ids[index]
        );
        if (forecast &&
            (forecast.kind != sim::ItemKind::restore || forecast.restored > 0)) {
            menu.append(ActionChoiceKind::item, actor->item_ids[index]);
        }
    }
    for (const sim::UnitSnapshot& target : board.game.snapshot().units) {
        if (sim::on_board(target) && board_cell_visible(target.position) &&
            sim::forecast_talk(board.game.snapshot(), actor->id, target.id)) {
            menu.append(ActionChoiceKind::talk);
            break;
        }
    }
    menu.append(ActionChoiceKind::wait);
    menu.append(ActionChoiceKind::cancel);
    return menu;
}

std::uint8_t action_rows() {
    return static_cast<std::uint8_t>(action_menu().count);
}

ActionChoice action_choice() {
    const ActionMenu menu = action_menu();
    return battle_ui.row < menu.count
        ? menu.choices[battle_ui.row] : ActionChoice{};
}

void close_action_menu() {
    const std::uint8_t player = battle_ui.player;
    battle_ui = {};
    (void)issue(gp::GameplaySlice::Action::cancel, player);
}

void spawn_fallen_unit(const sim::UnitSnapshot& unit, std::int16_t x, std::int16_t y,
                       std::int16_t z, std::uint32_t delay = 0U) {
    // A ghost borrows its standing art until it fades. Walk poses are rotated
    // out when another unit starts moving.
    sprite_t* sprite = sprite_for_unit(unit, VisualPose::idle);
    if (!sprite) return;
    const bool left = view::board_heading_faces_left(screen_heading(heading_for_unit(unit)), false);
    for (auto& slot : board.fallen) {
        if (!slot.active) {
            slot = {sprite, x, static_cast<std::int16_t>(y + 3), z, left, frame_count + delay, true};
            break;
        }
    }
    if (delay == 0U && !combat.reduced_motion) board.particles.spawn_defeat_embers(x, y, z);
}

void present_area_cast(const sim::Command& command, const sim::UnitSnapshot& actor, unsigned cue) {
    constexpr std::uint32_t flight_ticks = 10U;
    const auto width = board.content->definition.width;
    const auto height = board.content->definition.height;
    const auto lift = [width](sim::Position cell) {
        return walkable_surface_height(static_cast<std::size_t>(cell.y) * width + cell.x);
    };
    play_effect(&board.combat_cues[cue]);
    heading_for_unit(actor) = view::board_heading_between(
        actor.position.x, actor.position.y, command.destination.x, command.destination.y,
        heading_for_unit(actor));
    if (cue == 3U && !combat.reduced_motion &&
        board_cell_visible(actor.position) && board_cell_visible(command.destination)) {
        board.particles.spawn_projectile(
            world_x(actor.position.x, width), lift(actor.position), world_z(actor.position.y, height),
            world_x(command.destination.x, width), lift(command.destination),
            world_z(command.destination.y, height), true, flight_ticks / 2U);
    }
    unsigned shown = 0U;
    std::uint8_t impact_sound = 0U;
    for (const auto& event : board.game.transition().events) {
        if (event.related_unit_id != actor.id) continue;
        const bool restore = event.type == sim::EventType::unit_restored;
        const bool damaged = event.type == sim::EventType::unit_damaged;
        const bool missed = event.type == sim::EventType::attack_missed;
        if ((!restore && !damaged && !missed) || !board_cell_visible(event.position)) continue;
        const auto x = world_x(event.position.x, width);
        const auto y = lift(event.position);
        const auto z = world_z(event.position.y, height);
        const auto* unit = damaged ? find_unit(event.unit_id) : nullptr;
        const bool defeated = unit && unit->health == 0;
        if (defeated) spawn_fallen_unit(*unit, x, y, z, flight_ticks);
        if (damaged) impact_sound = 2U;
        else if (missed && impact_sound == 0U) impact_sound = 1U;
        const auto kind = restore ? PopupKind::restore : missed ? PopupKind::miss : PopupKind::hit;
        shown += spawn_board_popup(
            x, static_cast<std::int16_t>(y + kBoardFigureHeight + 8),
            z, damaged ? event.applied_damage() : event.amount, kind, flight_ticks, defeated);
    }
    if (shown != 0U) {
        board.area_impact_at = frame_count + flight_ticks;
        board.area_feedback_until = board.area_impact_at + 26U;
        board.area_impact_sound = impact_sound;
    }
    debugf("CHECKPOINT PYRITE_AREA_IMPACTS targets=%u\n", shown);
}

bool apply_battle_command(
    const sim::Command& command,
    bool present_close = true
) {
    const sim::UnitSnapshot* actor = find_unit(command.unit_id);
    const sim::UnitSnapshot* target = command.target_id != 0U
        ? find_unit(command.target_id) : unit_at(command.destination);
    const sim::UnitSnapshot actor_before = actor != nullptr
        ? *actor : sim::UnitSnapshot{};
    const sim::UnitSnapshot target_before = target != nullptr
        ? *target : sim::UnitSnapshot{};
    std::int16_t preview_hit_chance = 0;
    std::int16_t preview_counter_hit_chance = 0;
    if (command.type == sim::CommandType::attack && actor_before.id != 0U && target_before.id != 0U) {
        const auto preview = sim::forecast_attack(
            board.game.snapshot(), actor_before.id, target_before.id,
            board.game.encounter().weapons(), command.weapon_id
#ifdef GRANDLEON_WEAPON_CONDITION
            , command.weapon_copy_id
#endif
        );
        if (preview) {
            preview_hit_chance = static_cast<std::int16_t>(preview.hit_chance);
            preview_counter_hit_chance = static_cast<std::int16_t>(preview.counter_chance);
        }
    }
    if (actor != nullptr && actor->side == sim::Side::first &&
        actor->local_player != battle_ui.player + 1U) return false;
    const bool accepted = board.game.apply(command, battle_ui.player);
    if (!accepted && handle_command_checkpoint_failure(battle_ui.player)) return false;
    if (accepted && board.game.sight() && actor_before.id == 0U) {
        remember_transition_events();
        for (const auto& event : board.game.transition().events) {
            if (event.type != sim::EventType::unit_damaged) continue;
            const auto width = board.content->definition.width;
            const auto height = board.content->definition.height;
            const auto tile = event.position;
            const auto lift = walkable_surface_height(static_cast<std::size_t>(tile.y) * width + tile.x);
            spawn_board_popup(world_x(tile.x, width), lift + kBoardFigureHeight + 8,
                world_z(tile.y, height), event.applied_damage(), PopupKind::hit);
            play_effect(&board.impact_cue);
            debugf("CHECKPOINT PYRITE_SIGHT_ANONYMOUS_DAMAGE amount=%d\n", event.applied_damage());
        }
        return true;
    }
    battle_ui.phase = BattleUiPhase::result;
    battle_ui.result_command = command.type;
    battle_ui.result_error = board.game.transition().error;
    battle_ui.result_amount = 0;
    battle_ui.result_missed = false;
    battle_ui.result_restored = false;
    battle_ui.result_until = frame_count + 75U;
    if (!accepted) return false;
    const bool at_range = std::abs(actor_before.position.x - target_before.position.x) +
        std::abs(actor_before.position.y - target_before.position.y) > 1;
    unsigned cue = 0U;
    if (command.type == sim::CommandType::attack) {
        unsigned min_reach = actor_before.minimum_reach;
        if (command.weapon_id != 0U) {
            for (const auto& weapon : board.game.encounter().weapons()) {
                if (weapon.id != command.weapon_id) continue;
                min_reach = weapon.minimum_reach;
                break;
            }
        }
        cue = (at_range || min_reach > 1U) ? 1U : 0U;
    } else if (command.type == sim::CommandType::ability) {
        cue = 2U;
        for (const auto& ability : board.game.encounter().abilities()) {
            if (ability.id != command.ability_id) continue;
            cue = ability.kind == sim::AbilityKind::restore ? 4U
                : ability.damage_type == sim::DamageType::magical ? 3U : 2U;
            break;
        }
    }
    remember_transition_events();
    remember_motion();
    const auto* ability = command.type == sim::CommandType::ability
        ? ability_definition(command.ability_id) : nullptr;
    if (ability && ability->area != sim::AreaShape::single) {
        present_area_cast(command, actor_before, cue);
        battle_ui = {};
        build_cursor_vertices();
        return true;
    }
    bool primary_hit = false;
    for (const sim::Event& event : board.game.transition().events) {
        const bool primary = target_before.id == 0U ||
            (event.unit_id == target_before.id &&
             event.related_unit_id == actor_before.id);
        if (!primary) continue;
        if (event.type == sim::EventType::attack_missed) {
            battle_ui.result_missed = true;
        } else if (event.type == sim::EventType::unit_damaged) {
            primary_hit = true;
            battle_ui.result_amount = std::max(
                battle_ui.result_amount, event.applied_damage()
            );
        } else if (event.type == sim::EventType::unit_restored) {
            battle_ui.result_amount = std::max(
                battle_ui.result_amount, event.amount
            );
            battle_ui.result_restored = true;
            if (command.type == sim::CommandType::use_item && board_cell_visible(event.position)) {
                const auto width = board.content->definition.width;
                const auto height = board.content->definition.height;
                const auto x = world_x(event.position.x, width);
                const auto y = walkable_surface_height(static_cast<std::size_t>(event.position.y) * width + event.position.x);
                const auto z = world_z(event.position.y, height);
                spawn_board_popup(x, static_cast<std::int16_t>(y + kBoardFigureHeight + 8),
                    z, event.amount, PopupKind::restore);
                if (!combat.reduced_motion) board.particles.spawn_burst(x, y, z, true);
            }
        }
    }
    bool close = command.type == sim::CommandType::attack;
    if (ability != nullptr) {
        close = ability->kind == sim::AbilityKind::damage &&
            target != nullptr &&
            (primary_hit || battle_ui.result_missed);
    }
    if (command.type == sim::CommandType::attack &&
        !replay.action_result_checkpoint) {
        debugf(
            "CHECKPOINT PYRITE_ACTION_RESULT missed=%u damage=%d\n",
            battle_ui.result_missed ? 1U : 0U, battle_ui.result_amount
        );
        replay.action_result_checkpoint = true;
    }
    if (close && present_close && combat.enabled && actor_before.id != 0U &&
        target_before.id != 0U) {
        start_combat(actor_before, target_before);
        combat.first_cue = cue;
        combat.counter_cue = (at_range || target_before.minimum_reach > 1U) ? 1U : 0U;
        combat.weapon_id = command.weapon_id != 0U
            ? command.weapon_id
            : (!actor_before.weapon_ids.empty() ? actor_before.weapon_ids.front() : 0U);
        combat.counter_weapon_id = !target_before.weapon_ids.empty() ? target_before.weapon_ids.front() : 0U;
        combat.first_hit_chance = preview_hit_chance;
        combat.counter_hit_chance = preview_counter_hit_chance;
    } else if (command.type == sim::CommandType::attack || command.type == sim::CommandType::ability) {
        play_effect(&board.combat_cues[cue]);
        if (actor_before.id != 0U && target_before.id != 0U) {
            const auto width = board.content->definition.width;
            const auto height = board.content->definition.height;
            const auto cell_lift = [width](sim::Position p) {
                const std::size_t idx = static_cast<std::size_t>(p.y) * width + static_cast<std::size_t>(p.x);
                return walkable_surface_height(idx);
            };
            const std::int16_t fx = world_x(actor_before.position.x, width);
            const std::int16_t fy = cell_lift(actor_before.position);
            const std::int16_t fz = world_z(actor_before.position.y, height);
            const std::int16_t tx = world_x(target_before.position.x, width);
            const std::int16_t ty = cell_lift(target_before.position);
            const std::int16_t tz = world_z(target_before.position.y, height);
            const int dist = std::abs(target_before.position.x - actor_before.position.x) +
                std::abs(target_before.position.y - actor_before.position.y);
            const bool magic = cue == 3U;
            const bool ranged = dist > 1 || magic;
            bool counter_exists = false;
            bool counter_missed = false;
            std::int16_t counter_damage = 0;
            for (const sim::Event& ev : board.game.transition().events) {
                if (ev.unit_id == actor_before.id && ev.related_unit_id == target_before.id) {
                    if (ev.type == sim::EventType::unit_damaged) {
                        counter_exists = true;
                        counter_damage = std::max(counter_damage, ev.applied_damage());
                    } else if (ev.type == sim::EventType::attack_missed) {
                        counter_exists = true;
                        counter_missed = true;
                    }
                }
            }
            // Face the actor toward the target on the map.
            heading_for_unit(actor_before) = view::board_heading_between(
                actor_before.position.x, actor_before.position.y,
                target_before.position.x, target_before.position.y,
                heading_for_unit(actor_before));
            const std::uint8_t actor_arch =
                board.presentation.archetype_of_unit_type(actor_before.unit_type_id);
            const std::string_view canonical_action = command.type == sim::CommandType::ability
                ? pr::content_name(board.runtime.package(), package_format::SectionType::abilities, command.ability_id)
                : (!actor_before.weapon_ids.empty()
                    ? pr::content_name(board.runtime.package(), package_format::SectionType::weapons, actor_before.weapon_ids.front())
                    : std::string_view{});
            const auto vfx_style = view::classify_combat_style(
                battle_ui.result_restored,
                command.type == sim::CommandType::ability,
                magic,
                false,
                static_cast<std::uint8_t>(actor_before.minimum_reach),
                static_cast<std::uint8_t>(actor_before.maximum_reach),
                static_cast<std::uint8_t>(actor_before.power),
                actor_arch,
                canonical_action
            );
            const auto vfx_element = view::classify_combat_element(
                battle_ui.result_restored, magic, actor_arch, canonical_action
            );
            const bool is_lethal = std::any_of(
                board.game.transition().events.begin(),
                board.game.transition().events.end(),
                [&](const sim::Event& ev) {
                    return ev.type == sim::EventType::unit_defeated && ev.unit_id == target_before.id;
                }
            );
            const bool is_high_impact = is_lethal || battle_ui.result_amount >= 8 ||
                battle_ui.result_amount * 2 >= target_before.maximum_health;
            board.board_strike = {
                actor_before.id, target_before.id,
                fx, fy, fz, tx, ty, tz,
                static_cast<std::int16_t>(battle_ui.result_amount),
                counter_damage,
                ranged, magic, battle_ui.result_restored,
                battle_ui.result_missed,
                counter_exists, counter_missed, dist > 1,
                false, false, primary_hit,
                vfx_style, vfx_element, is_high_impact, is_lethal,
                frame_count, true
            };
            // Sync launch SFX cue on the board when close-combat cutaways are off.
            std::size_t launch_cue = 0U;
            switch (vfx_style) {
                case view::CombatVisualStyle::arrow_shot: launch_cue = 1U; break;
                case view::CombatVisualStyle::heavy_cleave: launch_cue = 2U; break;
                case view::CombatVisualStyle::spell_bolt:
                case view::CombatVisualStyle::spell_pillar: launch_cue = 3U; break;
                case view::CombatVisualStyle::heal_rite: launch_cue = 4U; break;
                default: launch_cue = 0U; break;
            }
            play_effect(&board.combat_cues[launch_cue]);
            if (ranged && !battle_ui.result_restored && !combat.reduced_motion) {
                board.particles.spawn_projectile(fx, fy, fz, tx, ty, tz, magic, 5U);
            }
            const auto spawn_fallen = [&](const sim::UnitSnapshot& before, std::int16_t gx, std::int16_t gy, std::int16_t gz) {
                if (board.game.sight() && std::none_of(board.game.transition().events.begin(),
                        board.game.transition().events.end(), [&](const auto& event) {
                            return event.type == sim::EventType::unit_defeated && event.unit_id == before.id;
                        })) return;
                const sim::UnitSnapshot* now = find_unit(before.id);
                if (now != nullptr && sim::on_board(*now) && now->health > 0) return;
                spawn_fallen_unit(before, gx, gy, gz);
            };
            spawn_fallen(target_before, tx, ty, tz);
            spawn_fallen(actor_before, fx, fy, fz);
        }
    }
    if (command.type == sim::CommandType::attack && !combat.active) battle_ui = {};
    build_cursor_vertices();
    return true;
}

void back_pack_menu() {
    switch (battle_ui.pack_view) {
#ifdef GRANDLEON_WEAPON_CONDITION
        case PackView::weapons:
            battle_ui.pack_view = PackView::hub;
            battle_ui.pack_page = 0;
            [[fallthrough]];
#endif
        case PackView::hub: battle_ui.phase = BattleUiPhase::action; break;
        case PackView::entry: battle_ui.pack_view = PackView::inventory; break;
        case PackView::loot: battle_ui.pack_view = PackView::ground; battle_ui.pack_page = 0; break;
        case PackView::exchange: battle_ui.pack_view = PackView::loot; battle_ui.pack_page = 0; break;
        default: battle_ui.pack_view = PackView::hub; battle_ui.pack_page = 0; break;
    }
    battle_ui.row = 0U;
}

bool confirm_pack_choice() {
    const auto* actor = find_unit(battle_ui.actor);
    if (actor == nullptr || actor->side != sim::Side::first || actor->local_player != battle_ui.player + 1U) return false;
    const auto choice = action_choice();
    switch (choice.kind) {
        case ActionChoiceKind::pack_inventory: battle_ui.pack_view = PackView::inventory; battle_ui.pack_page = 0; break;
        case ActionChoiceKind::pack_ground: battle_ui.pack_view = PackView::ground; battle_ui.pack_page = 0; break;
        case ActionChoiceKind::pack_loot: battle_ui.ground_item = choice.content; battle_ui.pack_view = PackView::loot; battle_ui.row = static_cast<std::uint8_t>(pack_menu().count - 1U); return true;
        case ActionChoiceKind::pack_exchange: battle_ui.pack_view = PackView::exchange; battle_ui.pack_page = 0; battle_ui.row = static_cast<std::uint8_t>(pack_menu().count - 1U); return true;
        case ActionChoiceKind::pack_next: ++battle_ui.pack_page; break;
        case ActionChoiceKind::pack_back: back_pack_menu(); return true;
        case ActionChoiceKind::pack_entry:
            if (battle_ui.pack_view != PackView::exchange) {
#ifdef GRANDLEON_WEAPON_CONDITION
                battle_ui.carried_copy = choice.copy;
#endif
                battle_ui.carried_content = choice.content; battle_ui.carried_category = choice.category; battle_ui.pack_view = PackView::entry; battle_ui.row = static_cast<std::uint8_t>(pack_menu().count - 1U); return true;
            }
            [[fallthrough]];
        case ActionChoiceKind::pack_pickup:
        case ActionChoiceKind::pack_drop:
        case ActionChoiceKind::item: {
            sim::Command command{};
            command.type = choice.kind == ActionChoiceKind::pack_pickup ? sim::CommandType::pick_up :
                choice.kind == ActionChoiceKind::pack_drop ? sim::CommandType::drop_carried :
                choice.kind == ActionChoiceKind::item ? sim::CommandType::use_item : sim::CommandType::exchange_carried;
            command.unit_id = actor->id; command.target_id = actor->id;
            command.ground_item_id = battle_ui.ground_item;
            command.carried_category = choice.category; command.carried_content_id = choice.content;
            command.item_id = choice.content;
#ifdef GRANDLEON_WEAPON_CONDITION
            if (command.type == sim::CommandType::drop_carried) command.weapon_copy_id = battle_ui.carried_copy;
            if (command.type == sim::CommandType::exchange_carried) command.weapon_copy_id = choice.copy;
#endif
            const bool accepted = apply_battle_command(command, false);
            if (!accepted) return false;
            if (command.type == sim::CommandType::use_item) return true;
            const auto* updated_actor = find_unit(command.unit_id);
            if (updated_actor == nullptr || !board.game.can_control(*updated_actor, battle_ui.player)) {
                battle_ui = {};
            } else {
                battle_ui.phase = BattleUiPhase::pack;
                battle_ui.pack_view = PackView::hub;
                battle_ui.pack_page = 0;
                battle_ui.row = 0;
            }
            return true;
        }
        default: return false;
    }
    battle_ui.row = 0U;
    return true;
}


bool confirm_action_choice() {
    if (battle_ui.phase == BattleUiPhase::pack
#ifdef GRANDLEON_WEAPON_CONDITION
        && battle_ui.pack_view != PackView::weapons
#endif
    ) return confirm_pack_choice();
    const sim::UnitSnapshot* actor = find_unit(battle_ui.actor);
    if (actor == nullptr) {
        close_action_menu();
        return false;
    }
    const ActionChoice choice = action_choice();
    switch (choice.kind) {
#ifdef GRANDLEON_WEAPON_CONDITION
        case ActionChoiceKind::weapon_menu:
            battle_ui.phase = BattleUiPhase::pack;
            battle_ui.pack_view = PackView::weapons;
            battle_ui.pack_page = 0;
            battle_ui.row = 0;
            return true;
        case ActionChoiceKind::pack_next:
            ++battle_ui.pack_page;
            battle_ui.row = 0;
            return true;
        case ActionChoiceKind::pack_back:
            back_pack_menu();
            return true;
#endif
        case ActionChoiceKind::merchant:
            battle_ui.phase = BattleUiPhase::merchant;
            return true;
        case ActionChoiceKind::pack:
            battle_ui.phase = BattleUiPhase::pack; battle_ui.pack_view = PackView::hub; battle_ui.pack_page = 0; battle_ui.row = 0;
            return true;
        case ActionChoiceKind::attack:
            battle_ui.weapon = choice.content;
#ifdef GRANDLEON_WEAPON_CONDITION
            battle_ui.weapon_copy = choice.copy;
#endif
            for (const sim::UnitSnapshot& target : board.game.snapshot().units) {
                if (!sim::on_board(target) || !board_cell_visible(target.position) ||
                    !battle_attack_forecast(actor->id, target.id, battle_ui.weapon
#ifdef GRANDLEON_WEAPON_CONDITION
                        , battle_ui.weapon_copy
#endif
                    )) continue;
                // Cursor focus is presentation state; use directional gestures
                // to preserve the gameplay boundary and multiplayer ownership.
                for (unsigned step = 0; step < kMaxCells; ++step) {
                    const sim::Position cursor = board.game.cursor(battle_ui.player);
                    if (cursor == target.position) break;
                    const auto direction = cursor.x < target.position.x ? gp::GameplaySlice::Action::right
                        : cursor.x > target.position.x ? gp::GameplaySlice::Action::left
                        : cursor.y < target.position.y ? gp::GameplaySlice::Action::down
                        : gp::GameplaySlice::Action::up;
                    (void)issue(direction, battle_ui.player);
                }
#ifdef GRANDLEON_WEAPON_CONDITION
                if (choice.copy != 0)
                    debugf("CHECKPOINT PYRITE_WORN_AIM seat=%u slot=%u copy=%llu uses=%u\n",
                        battle_ui.player + 1U, choice.number, choice.copy, choice.uses);
#endif
                break;
            }
            battle_ui.phase = BattleUiPhase::attack_target;
            return true;
        case ActionChoiceKind::ability:
            battle_ui.ability = choice.content;
            battle_ui.phase = BattleUiPhase::ability_target;
            return true;
        case ActionChoiceKind::item: {
            sim::Command command{};
            command.type = sim::CommandType::use_item;
            command.unit_id = actor->id;
            command.target_id = actor->id;
            command.item_id = choice.content;
            return apply_battle_command(command, false);
        }
        case ActionChoiceKind::talk:
            battle_ui.phase = BattleUiPhase::talk_target;
            return true;
        case ActionChoiceKind::wait:
            return apply_battle_command({
                sim::CommandType::wait, actor->id, {}, 0U, 0U, 0U, 0U,
            });
        case ActionChoiceKind::cancel:
            if (board.game.snapshot().undo_move_unit == battle_ui.actor) {
                sim::Command undo{};
                undo.type = sim::CommandType::undo_move;
                undo.unit_id = battle_ui.actor;
                if (board.game.apply(undo, battle_ui.player)) {
                    board.game.focus(board.game.transition().to, battle_ui.player);
                    battle_ui = {};
                    play_interaction(cancel_cue);
                    build_cursor_vertices();
                    return true;
                }
            }
            close_action_menu();
            return true;
        default: return false;
    }
    return false;
}

bool confirm_target() {
    const sim::UnitSnapshot* actor = find_unit(battle_ui.actor);
    if (actor == nullptr) return false;
    const auto cursor = board.game.cursor(battle_ui.player);
    if (!board_cell_visible(cursor)) return false;
    const auto* target = unit_at(cursor);
    if (battle_ui.phase == BattleUiPhase::attack_target) {
        if (target == nullptr) return false;
        const auto forecast = battle_attack_forecast(actor->id, target->id, battle_ui.weapon
#ifdef GRANDLEON_WEAPON_CONDITION
            , battle_ui.weapon_copy
#endif
        );
        if (!forecast) { play_interaction(refuse_cue); return false; }
        sim::Command command{
            sim::CommandType::attack, actor->id, {}, target->id,
            0U, battle_ui.weapon, 0U,
        };
#ifdef GRANDLEON_WEAPON_CONDITION
        command.weapon_copy_id = battle_ui.weapon_copy;
#endif
        return apply_battle_command(command);
    }
    if (battle_ui.phase == BattleUiPhase::ability_target) {
        const sim::AbilityForecast forecast = sim::forecast_ability(
            board.game.snapshot(), actor->id, battle_ui.ability, cursor,
            target != nullptr ? target->id : 0U,
            board.game.encounter().abilities()
        );
        if (!forecast) { play_interaction(refuse_cue); return false; }
        return apply_battle_command({
            sim::CommandType::ability, actor->id,
            cursor, 0U,
            battle_ui.ability, 0U, 0U,
        });
    }
    if (battle_ui.phase == BattleUiPhase::talk_target) {
        if (target == nullptr ||
            !sim::forecast_talk(board.game.snapshot(), actor->id, target->id)) {
            return false;
        }
        sim::Command command{};
        command.type = sim::CommandType::talk;
        command.unit_id = actor->id;
        command.target_id = target->id;
        auto offer = pr::localized_map_conversation(board.runtime.package(), target->id, game_language());
        if (!offer.questions.empty()) {
            const auto& package = board.runtime.package();
            const auto placement_name = pr::content_name(package, package_format::SectionType::placement_names, target->id);
            const auto type_name = pr::content_name(package, package_format::SectionType::unit_types, target->unit_type_id);
            conversation_speaker = placement_name.empty()
                ? pr::localized_content_name(package, game_language(), package_format::SectionType::unit_types, target->unit_type_id, type_name)
                : pr::localized_placement_name(package, game_language(), target->id, placement_name);
            conversation_target = target->id;
            conversation_menu.start(std::move(offer));
            debugf("PYRITE_CONVERSATION_QUESTION id=%u player=%u\n",
                conversation_menu.question_id(), battle_ui.player + 1U);
            return true;
        }
        return apply_battle_command(command, false);
    }
    return false;
}

bool nudge_toward(sim::Position destination) {
    const sim::Position cursor = board.game.cursor();
    if (cursor.x < destination.x) return issue(gp::GameplaySlice::Action::right);
    if (cursor.x > destination.x) return issue(gp::GameplaySlice::Action::left);
    if (cursor.y < destination.y) return issue(gp::GameplaySlice::Action::down);
    if (cursor.y > destination.y) return issue(gp::GameplaySlice::Action::up);
    return false;
}

std::uint8_t system_rows() {
#ifdef GRANDLEON_PYRITE_HISTORY_TRIAL
    return game_languages().size() > 1U ? 10U : 9U;
#else
    return game_languages().size() > 1U ? 9U : 8U;
#endif
}

void open_system_menu(std::uint8_t player) {
    battle_ui = {};
    battle_ui.phase = BattleUiPhase::system;
    battle_ui.player = player;
    debugf("CHECKPOINT PYRITE_BATTLE_SETTINGS player=%u\n", static_cast<unsigned>(player + 1U));
    if (board.campaign) {
        for (const auto& stack : board.campaign->store()) {
            if (stack.item.category == grandleon::core::ContentCategory::currency &&
                stack.item.stable_id == grandleon::core::gold_currency_id) {
                battle_ui.wallet += stack.quantity;
            }
        }
    }
    // Current-board earnings enter the saved store only when the battle is
    // settled; this event list is cleared before the next board is configured.
    for (const sim::Event& event : board.battle_events) {
        if (event.type == sim::EventType::gold_gained && event.amount > 0 &&
            event.content_category == grandleon::core::ContentCategory::currency &&
            event.content_id == grandleon::core::gold_currency_id &&
            board.battle_binding.persistent_of({event.related_unit_id}).value != 0U) {
            battle_ui.wallet += static_cast<unsigned>(event.amount);
        }
    }
}

std::string_view battle_unit_name(
    const sim::UnitSnapshot& unit, std::optional<std::vector<client::RosterEntry>>& roster
);

#ifdef GRANDLEON_PYRITE_HISTORY_TRIAL

void show_battle_history_page() {
    debugf("CHECKPOINT PYRITE_HISTORY player=%u rows=%u page=%u hash=%llu\n",
        battle_ui.player + 1U, battle_history.count, battle_history.page + 1U,
        static_cast<unsigned long long>(board.game.encounter().canonical_hash()));
    std::optional<std::vector<client::RosterEntry>> roster;
    const auto short_name = [&](HistoryUnit entry) {
        sim::UnitSnapshot unit{};
        unit.id = entry.id;
        unit.unit_type_id = entry.type;
        const auto name = battle_unit_name(unit, roster);
        return name.substr(0, console_prefix_bytes(name, 20U));
    };
    for (unsigned i = 0; i < BattleHistory::rows_per_page; ++i) {
        if (const auto* row = battle_history.visible_row(i)) {
            battle_history.names[i][0] = short_name(row->source);
            battle_history.names[i][1] = short_name(row->target);
            debugf("PYRITE_HISTORY_RESULT kind=%u source=%llu target=%llu amount=%d hp_lost=%d\n",
                static_cast<unsigned>(row->kind), static_cast<unsigned long long>(row->source.id),
                static_cast<unsigned long long>(row->target.id), row->amount, row->hp_lost);
        }
    }
}
#endif

bool confirm_system_choice() {
    play_ui_cue();
    if (shell.settings_save_failed) {
        save_user_settings();
        return true;
    }
#ifdef GRANDLEON_PYRITE_HISTORY_TRIAL
    if (battle_ui.row + 3U == system_rows()) {
        battle_history.page = 0U;
        battle_ui.phase = BattleUiPhase::history;
        show_battle_history_page();
        return true;
    }
#endif
    if (battle_ui.row + 1U == system_rows()) {
        adjust_board_zoom(1);
        return true;
    }
    if (battle_ui.row + 2U == system_rows()) {
        combat.reduced_motion = !combat.reduced_motion;
        save_user_settings();
        debugf("CHECKPOINT PYRITE_REDUCED_MOTION active=%u\n", combat.reduced_motion ? 1U : 0U);
        return true;
    }
    switch (battle_ui.row) {
        case 0U:
            if (board.game.snapshot().collecting_loot) {
                sim::Command done{}; done.type = sim::CommandType::finish_collection;
                if (!board.game.apply(done, battle_ui.player)) return handle_command_checkpoint_failure(battle_ui.player);
                remember_transition_events();
            }
            battle_ui = {};
            return true;
        case 1U:
            combat.enabled = !combat.enabled;
            shell.close_view_override = true;
            save_user_settings();
            return true;
        case 2U:
            adjust_volume(0U, 1);
            return true;
        case 3U:
            debug_hud = !debug_hud;
            save_user_settings();
            return true;
        case 4U:
            if (game_languages().size() > 1U) (void)cycle_game_language();
            else adjust_volume(1U, 1);
            return true;
        case 5U:
            if (game_languages().size() > 1U) adjust_volume(1U, 1);
            else battle_ui.phase = BattleUiPhase::help;
            return true;
        case 6U:
            battle_ui.phase = BattleUiPhase::help;
            return true;
        default:
            return false;
    }
}

bool physical_input_for(
    std::uint8_t player,
    const joypad_buttons_t& pressed
) {
    if (battle_ui.phase == BattleUiPhase::result && battle_ui.result_error == sim::CommandError::checkpoint_failed) {
        if (player != battle_ui.player) return false;
        if (pressed.b) enter_shell_phase(ShellPhase::save);
        if (pressed.a || pressed.b) battle_ui = {};
        return pressed.a || pressed.b;
    }
    constexpr gp::GameplaySlice::Action kRotatedDir[4][4] = {
        {gp::GameplaySlice::Action::left, gp::GameplaySlice::Action::right, gp::GameplaySlice::Action::up, gp::GameplaySlice::Action::down},
        {gp::GameplaySlice::Action::down, gp::GameplaySlice::Action::up, gp::GameplaySlice::Action::left, gp::GameplaySlice::Action::right},
        {gp::GameplaySlice::Action::right, gp::GameplaySlice::Action::left, gp::GameplaySlice::Action::down, gp::GameplaySlice::Action::up},
        {gp::GameplaySlice::Action::up, gp::GameplaySlice::Action::down, gp::GameplaySlice::Action::right, gp::GameplaySlice::Action::left},
    };
    const auto& dir_map = kRotatedDir[camera_yaw_step & 3];
    if (pressed.c_left || pressed.c_right) {
        camera_yaw_step = (camera_yaw_step + (pressed.c_right ? 1 : 3)) & 3;
        play_ui_cue();
        replay.user_took_over = true;
        return true;
    }
    if (pressed.c_down) {
        camera_pitch_mode = (camera_pitch_mode + 1) % 3;
        play_ui_cue();
        replay.user_took_over = true;
        return true;
    }
    if (board.game.snapshot().deploying) {
        if (player >= board.game.local_players()) return false;
        if (pressed.r || (board.scouting && pressed.b)) {
            board.scouting = !board.scouting;
            for (std::uint8_t seat = 0; seat < board.game.local_players(); ++seat) {
                (void)board.game.input(gp::GameplaySlice::Action::cancel, seat);
            }
            replay.user_took_over = true;
            build_cursor_vertices();
            return true;
        }
        if (board.scouting) {
            if (pressed.d_left) return issue(dir_map[0], player);
            if (pressed.d_right) return issue(dir_map[1], player);
            if (pressed.d_up) return issue(dir_map[2], player);
            if (pressed.d_down) return issue(dir_map[3], player);
            return false;
        }
        if (!pressed.d_left && !pressed.d_right && !pressed.d_up &&
            !pressed.d_down && !pressed.a && !pressed.b && !pressed.start) {
            return false;
        }
        replay.user_took_over = true;
        if (pressed.start) {
            const bool begun = board.game.apply({
                sim::CommandType::begin_battle, 0U, {}, 0U, 0U, 0U, 0U,
            }, player);
            if (!begun) return handle_command_checkpoint_failure(player);
            remember_transition_events();
            for (std::uint8_t seat = 0U; seat < board.game.local_players();
                 ++seat) {
                (void)board.game.input(gp::GameplaySlice::Action::cancel, seat);
            }
            if (pr::allow_battle_retry(board.runtime.package())) {
                board.battle_opening = board.game;
                board.battle_opening_events = board.battle_events.size();
            }
            build_cursor_vertices();
            queue_battle_moments(pr::MomentTrigger::stage_opens, 0U, true);
            (void)load_battle_moment_dialogue();
            debugf("CHECKPOINT PYRITE_DEPLOYMENT_END\n");
            return true;
        }
        if (pressed.d_left) return issue(dir_map[0], player);
        if (pressed.d_right) return issue(dir_map[1], player);
        if (pressed.d_up) return issue(dir_map[2], player);
        if (pressed.d_down) return issue(dir_map[3], player);
        if (pressed.b) return issue(gp::GameplaySlice::Action::cancel, player);
        const sim::Position cursor = board.game.cursor(player);
        const sim::UnitSnapshot* occupant = unit_at(cursor);
        if (occupant != nullptr && sim::is_deployable(
                board.game.snapshot(), *occupant
            ) && occupant->local_player == player + 1U) {
            if (board.game.selected(player) != 0U) {
                (void)issue(gp::GameplaySlice::Action::cancel, player);
            }
            const bool selected = issue(gp::GameplaySlice::Action::confirm, player);
            if (selected) {
                debugf(
                    "CHECKPOINT PYRITE_DEPLOYMENT_SELECT unit=%llu\n",
                    occupant->id
                );
            }
            return selected;
        }
        const sim::UnitId selected = board.game.selected(player);
        if (selected == 0U || occupant != nullptr) return false;
        const bool deployed = board.game.apply({
            sim::CommandType::deploy, selected, cursor, 0U, 0U, 0U, 0U,
        }, player);
        if (!deployed) return handle_command_checkpoint_failure(player);
        remember_transition_events();
        build_unit_vertices();
        build_cursor_vertices();
        debugf(
            "CHECKPOINT PYRITE_DEPLOYMENT_PLACE unit=%llu x=%d y=%d\n",
            selected, cursor.x, cursor.y
        );
        return true;
    }
    if (conversation_menu.active()) {
        if (player != battle_ui.player) return false;
        if (pressed.b) {
            conversation_menu = {};
            battle_ui.phase = BattleUiPhase::action;
            return true;
        }
        if (pressed.d_up || pressed.d_down) {
            conversation_menu.move(pressed.d_up ? -1 : 1);
            return true;
        }
        if (!pressed.a) return false;
        const auto previous = conversation_menu.question_id();
        const auto reply = conversation_menu.confirm();
        if (reply == 0) {
            if (conversation_menu.question_id() != previous)
                debugf("PYRITE_CONVERSATION_QUESTION id=%u player=%u\n",
                    conversation_menu.question_id(), battle_ui.player + 1U);
            return true;
        }
        sim::Command command{};
        command.type = sim::CommandType::talk;
        command.unit_id = battle_ui.actor;
        command.target_id = conversation_target;
        command.ability_id = reply;
        conversation_menu = {};
        if (apply_battle_command(command, false))
            debugf("PYRITE_CONVERSATION_REPLY id=%u\n", reply);
        return true;
    }
    if (battle_moment.active) {
        if (pressed.start) {
            replay.user_took_over = true;
            ++battle_moment.dialogue_index;
            unload_close_art();
            (void)load_battle_moment_dialogue();
            return true;
        }
        if (pressed.a) {
            replay.user_took_over = true;
            return advance_battle_moment();
        }
        return false;
    }
    if (combat.active) {
        if (pressed.b) finish_combat(true);
        return pressed.b || pressed.r;
    }
    if (battle_ui.phase == BattleUiPhase::result) {
        if (player != battle_ui.player) return false;
        if (pressed.a || pressed.b) battle_ui = {};
        return pressed.a || pressed.b;
    }
    if (battle_ui.phase == BattleUiPhase::help) {
        if (player != battle_ui.player) return false;
        if (pressed.a || pressed.b || pressed.start) {
            battle_ui.phase = BattleUiPhase::system;
            return true;
        }
        return false;
    }
#ifdef GRANDLEON_PYRITE_HISTORY_TRIAL
    if (battle_ui.phase == BattleUiPhase::history) {
        if (player != battle_ui.player) return false;
        if (pressed.b || pressed.start) {
            battle_ui.phase = BattleUiPhase::system;
            return true;
        }
        const auto old_page = battle_history.page;
        if (pressed.d_up && battle_history.page > 0U) --battle_history.page;
        if (pressed.d_down && battle_history.page + 1U < battle_history.pages()) ++battle_history.page;
        if (battle_history.page != old_page) show_battle_history_page();
        return pressed.d_up || pressed.d_down;
    }
#endif
    if (battle_ui.phase == BattleUiPhase::system) {
        if (player != battle_ui.player) return false;
        if (!pressed.d_up && !pressed.d_down && !pressed.d_left && !pressed.d_right && !pressed.a && !pressed.b &&
            !pressed.start) {
            return false;
        }
        replay.user_took_over = true;
        if (pressed.d_up) {
            battle_ui.row = battle_ui.row == 0U
                ? static_cast<std::uint8_t>(system_rows() - 1U)
                : static_cast<std::uint8_t>(battle_ui.row - 1U);
        } else if (pressed.d_down) {
            battle_ui.row = static_cast<std::uint8_t>(
                (battle_ui.row + 1U) % system_rows()
            );
        } else if ((pressed.d_left || pressed.d_right) && battle_ui.row + 1U == system_rows()) {
            adjust_board_zoom(pressed.d_left ? -1 : 1);
        } else if ((pressed.d_left || pressed.d_right) &&
                   (battle_ui.row == 2U || battle_ui.row == (game_languages().size() > 1U ? 5U : 4U))) {
            adjust_volume(battle_ui.row == 2U ? 0U : 1U, pressed.d_left ? -1 : 1);
        } else if (pressed.b || pressed.start) {
            battle_ui = {};
        } else if (pressed.a) {
            return confirm_system_choice();
        }
        return true;
    }
    if (battle_ui.phase == BattleUiPhase::merchant) {
        if (player != battle_ui.player) return false;
        if (pressed.b) {
            battle_ui.phase = BattleUiPhase::action;
            return true;
        }
        if (!pressed.a) return false;
        if (const auto merchant = board.durable_battle->merchant_status()) {
            sim::Command buy{sim::CommandType::receive_purchase, battle_ui.actor};
            buy.offer_id = merchant->offer.offer_id;
            (void)apply_battle_command(buy, false);
            return true;
        }
        return false;
    }
    if (battle_ui.phase == BattleUiPhase::action || battle_ui.phase == BattleUiPhase::pack) {
        if (player != battle_ui.player) return false;
        if (!pressed.d_up && !pressed.d_down && !pressed.a && !pressed.b) {
            return false;
        }
        replay.user_took_over = true;
        if (pressed.d_up) {
            battle_ui.row = battle_ui.row == 0U
                ? static_cast<std::uint8_t>(action_rows() - 1U)
                : static_cast<std::uint8_t>(battle_ui.row - 1U);
            play_interaction(focus_cue);
        } else if (pressed.d_down) {
            battle_ui.row = static_cast<std::uint8_t>(
                (battle_ui.row + 1U) % action_rows()
            );
            play_interaction(focus_cue);
        } else if (pressed.a) {
            return confirm_action_choice();
        } else if (pressed.b) {
            if (battle_ui.phase == BattleUiPhase::pack) {
                play_interaction(cancel_cue);
                back_pack_menu();
            } else if (board.game.snapshot().undo_move_unit == battle_ui.actor) {
                sim::Command undo{};
                undo.type = sim::CommandType::undo_move;
                undo.unit_id = battle_ui.actor;
                if (!board.game.apply(undo, player)) {
                    if (board.game.transition().error == sim::CommandError::checkpoint_failed)
                        return handle_command_checkpoint_failure(player);
                    close_action_menu();
                } else {
                    board.game.focus(board.game.transition().to, player);
                    battle_ui = {};
                    play_interaction(cancel_cue);
                    build_cursor_vertices();
                }
            } else close_action_menu();
        }
        return pressed.d_up || pressed.d_down || pressed.a || pressed.b;
    }
    if (battle_ui.phase == BattleUiPhase::attack_target ||
        battle_ui.phase == BattleUiPhase::ability_target ||
        battle_ui.phase == BattleUiPhase::talk_target) {
        if (player != battle_ui.player) return false;
        if ((pressed.l || pressed.r) && !pressed.a && !pressed.b) {
            const auto& snapshot = board.game.snapshot();
            const auto* actor = find_unit(battle_ui.actor);
            if (!actor) return false;
            std::vector<sim::Position> targets;
            for (const auto& unit : snapshot.units) {
                if (!sim::on_board(unit) || !board_cell_visible(unit.position)) continue;
                bool legal = false;
                switch (battle_ui.phase) {
                    case BattleUiPhase::attack_target:
                        legal = static_cast<bool>(battle_attack_forecast(actor->id, unit.id, battle_ui.weapon
#ifdef GRANDLEON_WEAPON_CONDITION
                            , battle_ui.weapon_copy
#endif
                        ));
                        break;
                    case BattleUiPhase::ability_target: {
                        const auto forecast = sim::forecast_ability(snapshot, actor->id, battle_ui.ability,
                            unit.position, unit.id, board.game.encounter().abilities());
                        legal = forecast && forecast.covered && !forecast.spared;
                        break;
                    }
                    default: legal = static_cast<bool>(sim::forecast_talk(snapshot, actor->id, unit.id)); break;
                }
                if (legal) targets.push_back(unit.position);
            }
            if (!targets.empty()) {
                const auto found = std::find(targets.begin(), targets.end(), board.game.cursor(player));
                const auto count = targets.size();
                const auto index = found == targets.end() ? (pressed.l ? count - 1U : 0U)
                    : (static_cast<std::size_t>(found - targets.begin()) + (pressed.l ? count - 1U : 1U)) % count;
                board.game.focus(targets[index], player);
                play_interaction(focus_cue);
                build_cursor_vertices();
            }
            replay.user_took_over = true;
            return true;
        }
        if (!pressed.b && !pressed.a && !pressed.d_left && !pressed.d_right &&
            !pressed.d_up && !pressed.d_down) {
            return false;
        }
        replay.user_took_over = true;
        if (pressed.b) {
#ifdef GRANDLEON_WEAPON_CONDITION
            if (battle_ui.phase == BattleUiPhase::attack_target && battle_ui.pack_view == PackView::weapons) {
                battle_ui.phase = BattleUiPhase::pack;
                return true;
            }
#endif
            battle_ui.phase = BattleUiPhase::action;
            return true;
        }
        if (pressed.a) return confirm_target();
        if (pressed.d_left) return issue(dir_map[0], player);
        if (pressed.d_right) return issue(dir_map[1], player);
        if (pressed.d_up) return issue(dir_map[2], player);
        if (pressed.d_down) return issue(dir_map[3], player);
        return false;
    }
    if (board.retry_prompt) {
        if (pressed.b) {
            board.defeat_accepted = true;
            board.retry_prompt = false;
        } else if (pressed.a) {
            board.retry_votes |= static_cast<std::uint8_t>(1U << player);
            if (board.retry_votes == (1U << board.game.local_players()) - 1U) {
                if (board.durable_battle && !board.durable_battle->rewind(board.battle_opening->encounter())) {
                    board.retry_votes = 0U;
                    show_checkpoint_failure(player);
                    return true;
                }
                board.game = *board.battle_opening;
                board.sight_geometry_dirty = board.game.sight() != nullptr;
                if (board.game.sight()) board.particles.clear_effects();
                log_sight_board("retry");
                board.threat = {};
                board.reach_actor = 0;
                board.reach_tiles.clear();
                board.initiative_dirty = true;
                board.threat_snapshot_commands = 0U;
                board.discovery = {};
                board.visibility_revealed.fill(false);
                board.formation_dirty = true;
                board.battle_events.resize(board.battle_opening_events);
#ifdef GRANDLEON_PYRITE_HISTORY_TRIAL
                battle_history = {};
#endif
                motion = {};
                planned_motion = {};
                conversation_menu = {};
                board.headings.fill(view::BoardHeading::east);
                board.retry_prompt = false;
                board.retry_votes = 0U;
                camera_configured = false;
                board_camera_focus.reset();
    camera_yaw_step = 0;
    camera_yaw_rad = 0.0F;
    camera_pitch_mode = 0;
                queue_battle_moments(pr::MomentTrigger::stage_opens, 0U, true);
                (void)load_battle_moment_dialogue();
                debugf("CHECKPOINT PYRITE_BATTLE_RETRY\n");
            }
        }
        return pressed.a || pressed.b;
    }
    if (motion.active) return false;
    if (pressed.start) {
        replay.user_took_over = true;
        open_system_menu(player);
        return true;
    }
    if (pressed.c_up) {
        debug_hud = !debug_hud;
        save_user_settings();
        replay.user_took_over = true;
        return true;
    }
    if (!pressed.d_left && !pressed.d_right && !pressed.d_up &&
        !pressed.d_down && !pressed.a && !pressed.b && !pressed.z && !pressed.r && !pressed.l) {
        return false;
    }
    replay.user_took_over = true;
    if (pressed.d_left) return issue(dir_map[0], player);
    if (pressed.d_right) return issue(dir_map[1], player);
    if (pressed.d_up) return issue(dir_map[2], player);
    if (pressed.d_down) return issue(dir_map[3], player);
    if (pressed.l && !board.game.selected(player)) {
        const auto& units = board.game.snapshot().units;
        const auto* hovered = unit_at(board.game.cursor(player));
        const sim::UnitSnapshot* first = nullptr;
        const sim::UnitSnapshot* next = nullptr;
        for (const auto& unit : units) {
            if (!board.game.can_control(unit, player)) continue;
            if (!first || unit.id < first->id) first = &unit;
            if ((!hovered || unit.id > hovered->id) && (!next || unit.id < next->id)) next = &unit;
        }
        if (!next) next = first;
        if (next) {
            board.game.focus(next->position, player);
            play_ui_cue();
            build_cursor_vertices();
        }
        return true;
    }
    if (can_preview_threat()) {
        const auto selected = board.game.selected(player);
        const auto enemy = hovered_enemy(player);
        if (pressed.r || (pressed.a && !selected && enemy) ||
            (pressed.b && !selected && (board.threat.pinned() || board.threat.showing_all()))) {
            if (pressed.b && !pressed.r) {
                board.threat.clear();
                play_interaction(cancel_cue);
            } else if (pressed.r && !enemy && !board.threat.pinned()) {
                board.threat.toggle_all();
                play_interaction(focus_cue);
            } else {
                board.threat.toggle(enemy);
                play_interaction(focus_cue);
            }
            build_cursor_vertices();
            debugf("GRANDLEON_N64_THREAT_PIN active=%u player=%u\n",
                (board.threat.pinned() != 0U || board.threat.showing_all()) ? 1U : 0U, player + 1U);
            return true;
        }
    }
    if (pressed.b) return issue(gp::GameplaySlice::Action::cancel, player);
    if (pressed.z && board.game.selected(player) != 0U) {
        open_action_menu(board.game.selected(player), player);
        return true;
    }
    if (pressed.z) {
        adjust_board_zoom(1);
        play_interaction(focus_cue);
        return true;
    }
    if (pressed.a) {
        const sim::UnitId selected = board.game.selected(player);
        if (selected == 0U) {
            return issue(gp::GameplaySlice::Action::confirm, player);
        }
        const sim::UnitSnapshot* actor = find_unit(selected);
        if (actor != nullptr && actor->position == board.game.cursor(player)) {
            open_action_menu(selected, player);
            return true;
        }
        const bool moved = issue(gp::GameplaySlice::Action::confirm, player);
        if (moved && board.game.transition().accepted &&
            board.game.transition().command.type == sim::CommandType::move) {
            open_action_menu(selected, player);
        }
        return moved;
    }
    return false;
}

bool physical_input() {
    constexpr joypad_port_t ports[2] = {JOYPAD_PORT_1, JOYPAD_PORT_2};
    const bool presenting_combat = combat.active;
    bool handled = false;
    for (std::uint8_t player = 0U; player < board.game.local_players(); ++player) {
        const joypad_buttons_t pressed = directional_input(ports[player], player);
        handled = physical_input_for(player, pressed) || handled;
        // The other seat's buttons were polled while the close view was open.
        if (presenting_combat && !combat.active) break;
    }
    return handled;
}

tac::Behavior behavior_for(sim::UnitId unit) {
    for (const pr::UnitBehaviorBinding& binding : board.content->behaviors) {
        if (binding.unit_id == unit) return binding.behavior;
    }
    return tac::Behavior::hold;
}

const std::vector<sim::Position>& patrol_for(sim::UnitId unit) {
    for (const pr::UnitBehaviorBinding& binding : board.content->behaviors) {
        if (binding.unit_id == unit) return binding.patrol;
    }
    static const std::vector<sim::Position> empty;
    return empty;
}

std::optional<sim::Command> review_escort_move(
    const sim::EncounterSnapshot& snapshot, const sim::UnitSnapshot& unit
) {
    if (!grandleon_project_review_driver || replay.user_took_over ||
        unit.side != sim::Side::first) return std::nullopt;
    for (const auto& goal : board.content->definition.objectives) {
        if (goal.kind != sim::ObjectiveKind::reach_tiles ||
            goal.target_unit_id != unit.id || goal.side != unit.side) continue;
        const auto distance_to_exit = [&](sim::Position position) {
            int closest = snapshot.height + snapshot.width;
            for (const auto exit : goal.exit_tiles) {
                const int distance = std::abs(position.x - exit.x) + std::abs(position.y - exit.y);
                closest = std::min(closest, distance);
            }
            return closest;
        };
        int closest = distance_to_exit(unit.position);
        std::optional<sim::Command> move;
        for (const auto tile : sim::reachable_tiles(snapshot, unit.id)) {
            const int distance = distance_to_exit(tile);
            if (distance < closest) {
                move = sim::Command{sim::CommandType::move, unit.id, tile};
                closest = distance;
            }
        }
        if (move) return move;
    }
    return std::nullopt;
}

bool advance_ai() {
    std::optional<sim::EncounterSnapshot> private_snapshot;
    if (board.game.sight() && board.game.snapshot().active_side == sim::Side::second) {
        private_snapshot = board.game.encounter().snapshot();
    }
    const sim::EncounterSnapshot& snapshot = private_snapshot ? *private_snapshot : board.game.snapshot();
    for (const sim::UnitSnapshot& unit : snapshot.units) {
        if (unit.side != snapshot.active_side || !sim::on_board(unit) ||
            unit.has_acted || (snapshot.active_unit_id != 0U &&
                unit.id != snapshot.active_unit_id)) {
            continue;
        }
        const bool friendly = unit.side == sim::Side::first;
        sim::Command command{sim::CommandType::wait, unit.id};
        if (const auto escort = review_escort_move(snapshot, unit)) {
            command = *escort;
        } else {
            const tac::Behavior behavior = friendly
                ? tac::Behavior::pursue : behavior_for(unit.id);
            const tac::Plan plan = tac::decide(
                snapshot, unit.id, behavior, patrol_for(unit.id),
                board.game.encounter().abilities(),
                board.game.encounter().weapons()
            );
            if (plan.actionable) command = plan.command;
        }
        if (command.type == sim::CommandType::move) {
            plan_motion(snapshot, command.unit_id, command.destination);
        }
        bool accepted = false;
        if (command.type == sim::CommandType::attack || command.type == sim::CommandType::ability) {
            if (command.type == sim::CommandType::attack) {
                const sim::AttackForecast forecast = sim::forecast_attack(
                    snapshot, command.unit_id, command.target_id,
                    board.game.encounter().weapons(), command.weapon_id
#ifdef GRANDLEON_WEAPON_CONDITION
                    , command.weapon_copy_id
#endif
                );
                assertf(static_cast<bool>(forecast), "Tactics emitted a refused attack");
                if (!replay.attack_forecast_checkpoint &&
                    (!board.game.sight() || find_unit(command.unit_id) != nullptr)) {
                    debugf(
                        "CHECKPOINT PYRITE_ACTION_FORECAST hit=%d damage=%d "
                        "counter=%d counter_damage=%d\n",
                        forecast.hit_chance, forecast.damage,
                        forecast.counter ? 1 : 0, forecast.counter_damage
                    );
                    replay.attack_forecast_checkpoint = true;
                }
            }
            // The bounded review driver proves one complete optional handoff;
            // physical player commands keep the default and present every
            // attack while the setting is enabled.
            accepted = apply_battle_command(
                command, !grandleon_project_review_driver || combat.exchanges == 0U
            );
        } else {
            accepted = board.game.apply(command);
            if (accepted) {
                remember_transition_events();
                remember_motion();
            }
        }
        if (!accepted) {
            if (handle_command_checkpoint_failure()) return true;
            command = {sim::CommandType::wait, unit.id, {}, 0, 0, 0, 0};
            const bool waited = board.game.apply(command);
            if (!waited && handle_command_checkpoint_failure()) return true;
            assertf(waited, "Opponent fallback was refused");
            battle_ui = {};
            remember_transition_events();
            remember_motion();
        }
        ++replay.opponent_commands;
        if (!friendly) {
            ++shell.total_enemy_commands;
            if (shell.stage_index == 0U) ++shell.first_battle_enemy_commands;
        }
        if (!replay.enemy_checkpoint) {
            debugf("CHECKPOINT PYRITE_ENEMY\n");
            replay.enemy_checkpoint = true;
        }
        return true;
    }
    return false;
}

bool finish_battle_and_advance() {
    assert(board.campaign.has_value());
    const sim::EncounterSnapshot& snapshot = board.game.snapshot();
    if (snapshot.outcome == sim::Outcome::ongoing || snapshot.collecting_loot) {
        return false;
    }
    client::BattleReport report;
    report.outcome = snapshot.outcome;
    report.canonical_hash = board.game.encounter().canonical_hash();
    report.final_snapshot = board.game.sight() ? board.game.encounter().snapshot() : snapshot;
    report.objectives = report.final_snapshot.objectives;
    if (const auto* sight = board.game.sight()) report.explored_sight = sight->explored();
    report.events.swap(board.battle_events);
    shell.aftermath_objectives = snapshot.objectives;
    const auto committed = board.campaign->commit_battle(
        report, shell.aftermath
    );
    report.events.swap(board.battle_events);
    if (committed == client::CampaignSessionError::battle_save_failed) show_checkpoint_failure();
    if (committed != client::CampaignSessionError::none) return false;
    shell.phase = ShellPhase::aftermath;
    shell.aftermath_started = frame_count;
    (void)save_aftermath(board.durable_battle.has_value());
    return true;
}

bool save_aftermath(bool already_saved) {
    shell.aftermath_save_failed = !already_saved && board.campaign->save() != storage::StorageError::none;
    if (shell.aftermath_save_failed) {
        debugf("CHECKPOINT PYRITE_AFTERMATH_SAVE_FAILED\n");
        return false;
    }
    ++shell.completed_battles;
    shell.total_commands += board.game.accepted_commands();
    shell.total_combats += combat.exchanges;
    if (shell.stage_index == 0U) {
        shell.first_battle_commands = board.game.accepted_commands();
        shell.first_battle_committed = true;
    }
    assert(board.saves->contains(campaign_slot()));
    board_timing_report();
    shell.phase = ShellPhase::aftermath;
    shell.next_automatic_frame = frame_count + 90U;
    if (shell.aftermath.outcome == sim::Outcome::first_side_won) play_victory_cue();
    debugf(
        "CHECKPOINT PYRITE_AFTERMATH outcome=%u objectives=%lu "
        "fallen=%lu recruited=%lu stage=%lu commands=%lu enemy=%lu "
        "events=%lu slot_bytes=%lu\n",
        static_cast<unsigned>(shell.aftermath.outcome),
        static_cast<unsigned long>(shell.aftermath_objectives.size()),
        static_cast<unsigned long>(shell.aftermath.fallen.size()),
        static_cast<unsigned long>(shell.aftermath.recruited.size()),
        static_cast<unsigned long>(shell.stage_index + 1U),
        static_cast<unsigned long>(board.game.accepted_commands()),
        static_cast<unsigned long>(shell.total_enemy_commands),
        static_cast<unsigned long>(board.battle_events.size()),
        static_cast<unsigned long>(storage::used_bytes(*board.saves))
    );
    return true;
}

void update_manual_battle() {
    if (!replay.user_took_over || combat.active || motion.active ||
        battle_moment.active || !battle_moment.dialogue_ids.empty() ||
        battle_ui.phase != BattleUiPhase::board ||
        frame_count < replay.next_frame) {
        return;
    }
    const sim::EncounterSnapshot& snapshot = board.game.snapshot();
    if (snapshot.outcome != sim::Outcome::ongoing) {
        if (snapshot.collecting_loot) return;
        if (snapshot.outcome != sim::Outcome::first_side_won) {
            if (!board.retry_prompt) play_interaction(defeat_cue);
            if (board.battle_opening && !board.defeat_accepted) {
                board.retry_prompt = true;
                return;
            }
        }
        (void)finish_battle_and_advance();
        return;
    }
    // Local players always own the first side. Once all of their units have
    // acted, the portable encounter advances to the opposing side and the
    // authored tactics policy takes over one ordinary command at a time.
    if (snapshot.active_side == sim::Side::second) {
        assertf(advance_ai(), "No opposing command was available");
        replay.next_frame = frame_count +
            (motion.active ? motion.total_frames + 2U : 12U);
    }
}

void begin_performance_sample() {
    performance_sample_started = true;
    performance_frames = 0;
    sample_start = 0;
    previous_frame = 0;
    min_frame_ticks = ~std::uint64_t{0};
    max_frame_ticks = 0;
}

void update_performance_sample() {
    if (!performance_sample_started || verdict_reported) return;
    const std::uint64_t now = get_ticks();
    if (previous_frame == 0U) {
        sample_start = now;
    } else {
        const std::uint64_t interval = now - previous_frame;
        min_frame_ticks = std::min(min_frame_ticks, interval);
        max_frame_ticks = std::max(max_frame_ticks, interval);
        ++performance_frames;
    }
    previous_frame = now;
    if (performance_frames != 120U) return;

    verdict_reported = true;
    heap_stats_t heap{};
    sys_get_heap_stats(&heap);
    const std::uint64_t elapsed = now - sample_start;
    assert(shell.phase == ShellPhase::complete);
    assert(shell.campaign_advanced_checkpoint);
    assert(board.saves->contains(campaign_slot()));
    assert(!combat.active);
    // These describe the authored review route, not every legal player route:
    // a short victory may precede the enemy turn, and optional rooms or campaign
    // branches need not all be visited before a terminal node.
    if (grandleon_project_review_driver) {
        assert(shell.completed_battles == board.campaign->completed_encounters());
        assert(shell.completed_battles <= grandleon_project_encounter_count);
        if (board.content && !board.game.sight() && !board.content->visual_visibility.hidden_cells.empty()) {
            assert(board.visibility_revealed[
                board.content->visual_visibility.hidden_cells.front()
            ]);
        }
        if (!shell.resumed) {
            assert(shell.total_commands > 0U && shell.total_enemy_commands > 0U);
            if (combat.enabled) assert(shell.total_combats > 0U);
            if (grandleon_project_requires_scroll) {
                assert(replay.camera_x_checkpoint || replay.camera_y_checkpoint);
            }
        }
    }
    if (grandleon_project_review_driver) {
        const auto memory_limit = pr::target_budget::nintendo64_main_ram_bytes *
            (board.has_expansion_pak ? 2U : 1U);
        assertf(
            static_cast<unsigned>(get_memory_size()) == memory_limit,
            "Pyrite campaign parity requires a retail memory configuration"
        );
    }
    debugf(
        "GRANDLEON_PYRITE_GAMEPLAY frames=120 avg_frame_us=%llu "
        "min_frame_us=%llu max_frame_us=%llu fps_x100=%lu heap_used=%lu "
        "heap_total=%lu heap_free=%lu rdram=%d battles=%lu commands=%lu "
        "enemy_commands=%lu combat=%lu trees=%lu forms=%lu "
        "slot_bytes=%lu hash=%llu\n",
        TICKS_TO_US(elapsed) / 120U, TICKS_TO_US(min_frame_ticks),
        TICKS_TO_US(max_frame_ticks),
        static_cast<unsigned long>(P64::VI::SwapChain::getFPS() * 100.0F),
        static_cast<unsigned long>(heap.used),
        static_cast<unsigned long>(heap.total),
        static_cast<unsigned long>(heap.total - heap.used), get_memory_size(),
        static_cast<unsigned long>(shell.completed_battles),
        static_cast<unsigned long>(shell.total_commands),
        static_cast<unsigned long>(shell.total_enemy_commands),
        static_cast<unsigned long>(shell.total_combats),
        static_cast<unsigned long>(board.tree_count),
        static_cast<unsigned long>(board.terrain_form_count),
        static_cast<unsigned long>(storage::used_bytes(*board.saves)),
        board.content ? board.game.encounter().canonical_hash() : 0ULL
    );
    debugf("RESULT PASS PYRITE_GAMEPLAY\n");
}

void update_replay() {
    if (!replay.board_checkpoint && frame_count >= 60U) {
        debugf("CHECKPOINT PYRITE_BOARD\n");
        replay.board_checkpoint = true;
    }
    if (motion.active && !replay.motion_checkpoint &&
        frame_count >= motion.started + 8U) {
        debugf("CHECKPOINT PYRITE_MOTION\n");
        replay.motion_checkpoint = true;
    }
    if (combat.active || replay.user_took_over || replay.phase == ReplayPhase::complete ||
        frame_count < replay.next_frame) {
        return;
    }
    // The capture driver must look at the revealed room, rather than leave
    // its cursor at a previous fight. Use the same cursor navigation as play
    // and wait for camera follow to settle; no visibility state is changed.
    const auto& covered = board.content->visual_visibility.hidden_cells;
    const auto review_focus = [&]() -> sim::Position {
        const int width = board.content->definition.width;
        int left = width, right = 0, top = board.content->definition.height, bottom = 0;
        for (const auto cell : covered) {
            left = std::min(left, static_cast<int>(cell % width));
            right = std::max(right, static_cast<int>(cell % width));
            top = std::min(top, static_cast<int>(cell / width));
            bottom = std::max(bottom, static_cast<int>(cell / width));
        }
        return {static_cast<std::int16_t>((left + right + 1) / 2),
                static_cast<std::int16_t>((top + bottom + 1) / 2)};
    };
    if (!covered.empty() && !board.visibility_revealed[covered.front()] &&
        !replay.castle_exterior_checkpoint) {
        const auto focus = review_focus();
        if (!replay.castle_exterior_aimed) {
            if (board.game.cursor() == focus) {
                replay.castle_exterior_aimed = true;
                replay.next_frame = frame_count + 90U;
            } else {
                nudge_toward(focus);
                replay.next_frame = frame_count + 3U;
            }
        } else {
            replay.castle_exterior_checkpoint = true;
            debugf("CHECKPOINT PYRITE_CASTLE_EXTERIOR_REVIEW\n");
            replay.next_frame = frame_count + 90U;
        }
        return;
    }
    if (!covered.empty() && board.visibility_revealed[covered.front()] &&
        !replay.castle_review_checkpoint) {
        const auto focus = review_focus();
        if (!replay.castle_review_aimed) {
            if (board.game.cursor() == focus) {
                replay.castle_review_aimed = true;
                replay.next_frame = frame_count + 90U;
            } else {
                nudge_toward(focus);
                replay.next_frame = frame_count + 3U;
            }
        } else {
            replay.castle_review_checkpoint = true;
            debugf("CHECKPOINT PYRITE_CASTLE_ROOM_REVIEW\n");
            replay.next_frame = frame_count + 90U;
        }
        return;
    }
    switch (replay.phase) {
        case ReplayPhase::explore_northwest:
            if (board.game.cursor() == sim::Position{0, 0}) {
                replay.phase = ReplayPhase::explore_southeast;
                debugf("CHECKPOINT PYRITE_CAMERA_NORTHWEST\n");
                replay.next_frame = frame_count + 30U;
            } else {
                nudge_toward({0, 0});
                replay.next_frame = frame_count + 3U;
            }
            break;
        case ReplayPhase::explore_southeast: {
            const sim::Position edge{
                static_cast<std::int16_t>(board.content->definition.width - 1),
                static_cast<std::int16_t>(board.content->definition.height - 1),
            };
            if (board.game.cursor() == edge) {
                replay.phase = ReplayPhase::return_to_rowan;
                debugf("CHECKPOINT PYRITE_CAMERA_SOUTHEAST\n");
                replay.next_frame = frame_count + 30U;
            } else {
                nudge_toward(edge);
                replay.next_frame = frame_count + 3U;
            }
            break;
        }
        case ReplayPhase::return_to_rowan:
            if (board.game.cursor() == replay.rowan_start) {
                if (shell.stage_index == 0U) {
                    replay.phase = ReplayPhase::select_rowan;
                } else {
                    replay.phase = ReplayPhase::autoplay_battle;
                    debugf(
                        "CHECKPOINT PYRITE_STAGE_SETTLED index=%lu\n",
                        static_cast<unsigned long>(shell.stage_index + 1U)
                    );
                }
            } else {
                nudge_toward(replay.rowan_start);
            }
            replay.next_frame = frame_count + 3U;
            break;
        case ReplayPhase::select_rowan:
            assertf(issue(gp::GameplaySlice::Action::confirm), "Primary unit select failed");
            assert(board.game.selected() == board.rowan_id);
            if (!replay.selected_checkpoint) {
                debugf("CHECKPOINT PYRITE_SELECTED\n");
                replay.selected_checkpoint = true;
            }
            replay.phase = ReplayPhase::aim_rowan;
            replay.next_frame = frame_count + 6U;
            break;
        case ReplayPhase::aim_rowan:
            if (board.game.cursor() == replay.rowan_destination) {
                replay.phase = ReplayPhase::move_rowan;
            } else {
                nudge_toward(replay.rowan_destination);
            }
            replay.next_frame = frame_count + 4U;
            break;
        case ReplayPhase::move_rowan:
            assertf(issue(gp::GameplaySlice::Action::confirm), "Primary unit move failed");
            assert(board.game.transition().accepted);
            if (!replay.moved_checkpoint) {
                debugf("CHECKPOINT PYRITE_MOVED\n");
                replay.moved_checkpoint = true;
            }
            replay.phase = ReplayPhase::settle_rowan;
            replay.next_frame = frame_count + motion.total_frames;
            break;
        case ReplayPhase::settle_rowan:
            replay.phase = ReplayPhase::select_rowan_again;
            replay.next_frame = frame_count + 2U;
            break;
        case ReplayPhase::select_rowan_again:
            assertf(issue(gp::GameplaySlice::Action::confirm), "Moved primary unit select failed");
            open_action_menu(board.rowan_id);
            assert(battle_ui.phase == BattleUiPhase::action);
            if (!replay.action_menu_checkpoint) {
                const ActionMenu menu = action_menu();
                const bool attack = std::any_of(menu.choices.begin(), menu.choices.begin() + menu.count,
                    [](const ActionChoice& choice) { return choice.kind == ActionChoiceKind::attack; });
                debugf(
                    "CHECKPOINT PYRITE_ACTION_MENU rows=%u attack=%u ability=%u "
                    "wait=1 cancel=1\n",
                    static_cast<unsigned>(action_rows()), attack ? 1U : 0U,
                    actor_has_ability() ? 1U : 0U
                );
                replay.action_menu_checkpoint = true;
            }
            replay.phase = ReplayPhase::wait_rowan;
            replay.next_frame = frame_count + 6U;
            break;
        case ReplayPhase::wait_rowan:
            assertf(
                apply_battle_command({
                    sim::CommandType::wait, board.rowan_id, {},
                    0U, 0U, 0U, 0U,
                }),
                "Primary unit wait failed"
            );
            replay.phase = board.tomas_id != 0U
                ? ReplayPhase::aim_tomas : ReplayPhase::opponent;
            replay.next_frame = frame_count + 6U;
            break;
        case ReplayPhase::aim_tomas: {
            const sim::UnitSnapshot* tomas = find_unit(board.tomas_id);
            assert(tomas && sim::on_board(*tomas));
            if (board.game.cursor() == tomas->position) {
                replay.phase = ReplayPhase::select_tomas;
            } else {
                nudge_toward(tomas->position);
            }
            replay.next_frame = frame_count + 4U;
            break;
        }
        case ReplayPhase::select_tomas:
            assertf(issue(gp::GameplaySlice::Action::confirm), "Ability unit select failed");
            assert(board.game.selected() == board.tomas_id);
            open_action_menu(board.tomas_id);
            assert(battle_ui.phase == BattleUiPhase::action);
            if (!replay.ability_forecast_checkpoint) {
                const sim::UnitSnapshot* tomas = find_unit(board.tomas_id);
                assert(tomas && !tomas->ability_ids.empty());
                sim::AbilityForecast forecast;
                for (const sim::Position offset : std::array<sim::Position, 4>{
                         sim::Position{1, 0}, sim::Position{-1, 0},
                         sim::Position{0, 1}, sim::Position{0, -1},
                     }) {
                    const sim::Position destination{
                        static_cast<std::int16_t>(tomas->position.x + offset.x),
                        static_cast<std::int16_t>(tomas->position.y + offset.y),
                    };
                    const sim::UnitSnapshot* target = unit_at(destination);
                    forecast = sim::forecast_ability(
                        board.game.snapshot(), tomas->id,
                        tomas->ability_ids.front(), destination,
                        target != nullptr ? target->id : 0U,
                        board.game.encounter().abilities()
                    );
                    if (forecast) break;
                }
                if (forecast) {
                    debugf(
                        "CHECKPOINT PYRITE_ABILITY_FORECAST rows=%u kind=%u "
                        "covered=%u restored=%d\n",
                        static_cast<unsigned>(action_rows()),
                        static_cast<unsigned>(forecast.kind),
                        forecast.covered ? 1U : 0U, forecast.restored
                    );
                }
                replay.ability_forecast_checkpoint = true;
            }
            replay.phase = ReplayPhase::wait_tomas;
            replay.next_frame = frame_count + 6U;
            break;
        case ReplayPhase::wait_tomas:
            assertf(
                apply_battle_command({
                    sim::CommandType::wait, board.tomas_id, {},
                    0U, 0U, 0U, 0U,
                }),
                "Ability unit wait failed"
            );
            replay.phase = ReplayPhase::opponent;
            replay.next_frame = frame_count + 12U;
            break;
        case ReplayPhase::opponent:
            if (board.game.snapshot().active_side == sim::Side::first &&
                replay.opponent_commands > 0U) {
                replay.phase = ReplayPhase::autoplay_battle;
                if (!replay.round_checkpoint) {
                    debugf("CHECKPOINT PYRITE_ROUND\n");
                    replay.round_checkpoint = true;
                }
                replay.next_frame = frame_count + 12U;
            } else {
                assertf(advance_ai(), "No opposing command was available");
                replay.next_frame = frame_count +
                    (motion.active ? motion.total_frames + 2U : 12U);
            }
            break;
        case ReplayPhase::autoplay_battle:
            if (board.game.snapshot().collecting_loot) {
                sim::Command done{};
                done.type = sim::CommandType::finish_collection;
                assertf(board.game.apply(done), "Review could not leave the loot collection phase");
                remember_transition_events();
            } else if (board.game.snapshot().outcome != sim::Outcome::ongoing) {
                assertf(
                    finish_battle_and_advance(),
                    "Authored campaign result did not advance"
                );
            } else {
                assertf(advance_ai(), "No campaign autoplay command was available");
                replay.next_frame = frame_count +
                    (motion.active ? motion.total_frames + 2U : 8U);
            }
            break;
        case ReplayPhase::complete:
            break;
    }
}

void draw_combat_stage_2d() {
    const std::uint8_t alpha = close_overlay_alpha();
    if (alpha == 0U) return;
    const sim::UnitSnapshot* left = &combat.attacker_art;
    const sim::UnitSnapshot* right = &combat.defender_art;
    assert(left && right);
    const auto [left_pose, right_pose] = combat_close_poses();
    UnitArt* left_art = art_for_unit(*left);
    UnitArt* right_art = art_for_unit(*right);
    assert(left_art && right_art);
    sprite_t* left_sprite = left_art->close[close_pose_index(left_pose)];
    sprite_t* right_sprite = right_art->close[close_pose_index(right_pose)];
    assert(left_sprite && right_sprite);

    const bool counter_phase = combat.phase == CombatPhase::counter;
    const bool phase_missed = counter_phase ? combat.counter_missed : combat.first_missed;
    const unsigned cue = counter_phase ? combat.counter_cue : combat.first_cue;
    const bool arcane = cue == 3U;
    const bool ranged = arcane || cue == 1U ||
        std::abs(combat.attacker_position.x - combat.defender_position.x) +
        std::abs(combat.attacker_position.y - combat.defender_position.y) > 1;
    int left_x = 44;
    int right_x = 192;
    int left_y_off = 0;
    int right_y_off = 0;
    std::uint8_t left_alpha = alpha;
    std::uint8_t right_alpha = alpha;
    std::uint8_t left_flash = 0U;
    std::uint8_t right_flash = 0U;

    // Full multi-beat close-combat choreography:
    //   8..15 : anticipation pull-back
    //  16..29 : explosive ease-out dash into melee range
    //  30..34 : 4-tick impact hitstop + white-gold hit flash + shake
    //  35..54 : follow-through return hop with subtle vertical spring arc
    if (close_combat_phase()) {
        const std::uint32_t t = combat.phase_ticks;
        int dash_x = 0;
        int dash_y = 0;
        if (ranged) {
            if (!combat.reduced_motion && t >= 12U && t < 20U) {
                const int release = static_cast<int>(t) - 16;
                dash_x = 4 - std::abs(release);
            }
        } else if (!combat.reduced_motion) {
            if (t >= 8U && t < 16U) {
                const float u = static_cast<float>(t - 8U) / 8.0F;
                dash_x = -static_cast<int>(std::round(7.0F * smoothstep(u)));
            } else if (t >= 16U && t < 30U) {
                const float u = static_cast<float>(t - 16U) / 14.0F;
                const float ease_out = 1.0F - (1.0F - u) * (1.0F - u) * (1.0F - u);
                dash_x = static_cast<int>(std::round(-7.0F + 53.0F * ease_out));
                dash_y = -static_cast<int>(std::round(5.0F * 4.0F * u * (1.0F - u)));
            } else if (t >= 30U && t < 35U) {
                dash_x = 46;
            } else if (t >= 35U && t < 55U) {
                const float u = static_cast<float>(t - 35U) / 20.0F;
                dash_x = static_cast<int>(std::round(46.0F * (1.0F - smoothstep(u))));
                dash_y = -static_cast<int>(std::round(7.0F * 4.0F * u * (1.0F - u)));
            }
        } else if (t >= 16U && t < 44U) {
            dash_x = 24;
        }
        if (counter_phase) {
            right_x -= dash_x;
            right_y_off += dash_y;
        } else {
            left_x += dash_x;
            left_y_off += dash_y;
        }

        // Defender reaction: damped knockback recoil on hit, crisp sidestep on miss.
        if (!combat.reduced_motion) {
            int react_x = 0;
            if (phase_missed) {
                if (t >= 24U && t < 35U) {
                    const float u = static_cast<float>(t - 24U) / 11.0F;
                    react_x = static_cast<int>(std::round(18.0F * smoothstep(u)));
                } else if (t >= 35U && t < 48U) {
                    const float u = static_cast<float>(t - 35U) / 13.0F;
                    react_x = static_cast<int>(std::round(18.0F * (1.0F - smoothstep(u))));
                }
            } else if (t >= 30U && t < 48U) {
                const float u = static_cast<float>(t - 30U) / 18.0F;
                const float decay = (1.0F - u) * (1.0F - u);
                const float kick = u < 0.22F ? (u / 0.22F) : decay;
                react_x = static_cast<int>(std::round(14.0F * kick));
            }
            if (counter_phase) left_x -= react_x;
            else right_x += react_x;
        }
        if (!phase_missed && t >= 30U && t < 36U) {
            const std::uint8_t fl = static_cast<std::uint8_t>((36U - t) * 34U);
            if (counter_phase) left_flash = fl;
            else right_flash = fl;
        }
    }

    // Defeated fighter dissolves dramatically once HP hits zero.
    const bool right_defeated = combat.defender_health_after <= 0 &&
        ((combat.phase == CombatPhase::first_strike && combat.phase_ticks >= 38U) ||
         combat.phase == CombatPhase::counter || combat.phase == CombatPhase::returning);
    const bool left_defeated = combat.attacker_health_after <= 0 &&
        ((combat.phase == CombatPhase::counter && combat.phase_ticks >= 38U) ||
         combat.phase == CombatPhase::returning);
    if (right_defeated) {
        const std::uint32_t dt = combat.phase == CombatPhase::first_strike
            ? combat.phase_ticks - 38U : 20U;
        const float fade = std::clamp(static_cast<float>(dt) / 18.0F, 0.0F, 1.0F);
        right_alpha = static_cast<std::uint8_t>(std::round(static_cast<float>(alpha) * (1.0F - fade)));
        right_y_off += static_cast<int>(std::round(6.0F * fade));
    }
    if (left_defeated) {
        const std::uint32_t dt = combat.phase == CombatPhase::counter
            ? combat.phase_ticks - 38U : 20U;
        const float fade = std::clamp(static_cast<float>(dt) / 18.0F, 0.0F, 1.0F);
        left_alpha = static_cast<std::uint8_t>(std::round(static_cast<float>(alpha) * (1.0F - fade)));
        left_y_off += static_cast<int>(std::round(6.0F * fade));
    }

    const bool hit_flash = close_combat_phase() &&
        combat.phase_ticks >= 30U && combat.phase_ticks < 42U && !phase_missed;
    int shake_x = 0;
    int shake_y = 0;
    if (hit_flash && !combat.reduced_motion && combat.phase_ticks < 37U) {
        const int mag = static_cast<int>(37U - combat.phase_ticks);
        shake_x = (combat.phase_ticks & 1U) ? (mag / 2 + 1) : -(mag / 2 + 1);
        shake_y = (combat.phase_ticks & 2U) ? (mag / 3 + 1) : -(mag / 3);
    }
    // Subtle horizontal backdrop parallax tracks the active striker's lunge.
    int pan_x = 0;
    if (close_combat_phase() && !combat.reduced_motion) {
        const int dir = counter_phase ? -1 : 1;
        if (combat.phase_ticks >= 14U && combat.phase_ticks < 36U) {
            pan_x = -dir * static_cast<int>(std::min<std::uint32_t>(6U, (combat.phase_ticks - 14U) / 3U));
        } else if (combat.phase_ticks >= 36U && combat.phase_ticks < 54U) {
            pan_x = -dir * static_cast<int>((54U - combat.phase_ticks) / 3U);
        }
    }

    rdpq_mode_push();
    if (shake_x != 0 || shake_y != 0 || pan_x != 0) {
        ui_flat();
        ui_rectangle(0, 0, 320, 240, {12, 16, 22, alpha});
    }
    rdpq_mode_begin();
        rdpq_mode_zbuf(false, false);
        rdpq_mode_filter(FILTER_BILINEAR);
        rdpq_mode_dithering(DITHER_SQUARE_NONE);
        rdpq_mode_combiner(RDPQ_COMBINER_TEX_FLAT);
        rdpq_mode_alphacompare(1);
        rdpq_mode_blender(RDPQ_BLENDER_MULTIPLY);
        rdpq_mode_fog(0);
    rdpq_mode_end();
    rdpq_set_prim_color({255, 255, 255, alpha});
    rdpq_blitparms_t backdrop_parms{};
    backdrop_parms.filtering = true;
    backdrop_parms.scale_x = 340.0F / 320.0F;
    backdrop_parms.scale_y = 248.0F / 240.0F;
    rdpq_sprite_blit(
        board.combat_backdrop,
        static_cast<float>(shake_x + pan_x - 10),
        static_cast<float>(shake_y - 4),
        &backdrop_parms
    );
    // Subtle perspective arena ground-plate strip grounding both fighters.
    if (alpha > 160U) {
        ui_gradient_rect(0, 198, 320, 36,
            {20, 24, 34, 0},
            {10, 12, 18, static_cast<std::uint8_t>(alpha * 140U / 255U)});
    }

    // Soft screen-space contact shadows anchor both cutouts to one baseline
    // and scale subtly with vertical hop height / defeat fade.
    rdpq_mode_begin();
        rdpq_mode_zbuf(false, false);
        rdpq_mode_tlut(TLUT_NONE);
        rdpq_mode_filter(FILTER_BILINEAR);
        rdpq_mode_combiner(
            RDPQ_COMBINER1((0, 0, 0, PRIM), (TEX0, 0, PRIM, 0))
        );
        rdpq_mode_alphacompare(1);
        rdpq_mode_blender(RDPQ_BLENDER_MULTIPLY);
        rdpq_mode_fog(0);
    rdpq_mode_end();
    if (left_alpha > 4U) {
        const float lift_shrink = 1.0F + static_cast<float>(left_y_off) * 0.025F;
        rdpq_set_prim_color({12, 14, 22, static_cast<std::uint8_t>(left_alpha * 96U / 255U)});
        rdpq_blitparms_t shadow_parms{};
        shadow_parms.scale_x = 2.0F * std::clamp(lift_shrink, 0.78F, 1.05F);
        shadow_parms.scale_y = 0.42F * std::clamp(lift_shrink, 0.78F, 1.05F);
        shadow_parms.filtering = true;
        rdpq_sprite_blit(
            board.combat_shadow, static_cast<float>(left_x + 10 + shake_x), static_cast<float>(207 + shake_y),
            &shadow_parms
        );
    }
    if (right_alpha > 4U) {
        const float lift_shrink = 1.0F + static_cast<float>(right_y_off) * 0.025F;
        rdpq_set_prim_color({12, 14, 22, static_cast<std::uint8_t>(right_alpha * 96U / 255U)});
        rdpq_blitparms_t shadow_parms{};
        shadow_parms.scale_x = 2.0F * std::clamp(lift_shrink, 0.78F, 1.05F);
        shadow_parms.scale_y = 0.42F * std::clamp(lift_shrink, 0.78F, 1.05F);
        shadow_parms.filtering = true;
        rdpq_sprite_blit(
            board.combat_shadow, static_cast<float>(right_x + 10 + shake_x), static_cast<float>(207 + shake_y),
            &shadow_parms
        );
    }

    // Soft I8 dust puffs trail the lunging or dodging foot.
    if (close_combat_phase() && !combat.reduced_motion && board.combat_shadow) {
        const auto dust = [&](int foot, int direction, unsigned age) {
            rdpq_mode_begin();
                rdpq_mode_zbuf(false, false);
                rdpq_mode_tlut(TLUT_NONE);
                rdpq_mode_filter(FILTER_BILINEAR);
                rdpq_mode_dithering(DITHER_BAYER_NONE);
                rdpq_mode_combiner(RDPQ_COMBINER1((0, 0, 0, PRIM), (TEX0, 0, PRIM, 0)));
                rdpq_mode_alphacompare(2);
                rdpq_mode_blender(RDPQ_BLENDER_MULTIPLY);
                rdpq_mode_fog(0);
            rdpq_mode_end();
            for (int i = 0; i < 3; ++i) {
                const int drift = static_cast<int>(age) * (i + 1) / 3;
                const float x = static_cast<float>(foot - direction * (10 + i * 6 + drift) + shake_x - 4);
                const float y = static_cast<float>(205 - i * 2 - (i + 1) * static_cast<int>(age) / 5 + shake_y);
                const auto opacity = static_cast<std::uint8_t>(alpha * (12U - age) * 168U / (12U * 255U));
                rdpq_set_prim_color({222, 198, 158, opacity});
                rdpq_blitparms_t dp{};
                dp.scale_x = 0.42F - static_cast<float>(i) * 0.08F + static_cast<float>(age) * 0.015F;
                dp.scale_y = 0.24F - static_cast<float>(i) * 0.04F + static_cast<float>(age) * 0.01F;
                dp.filtering = true;
                rdpq_sprite_blit(board.combat_shadow, x, y, &dp);
            }
        };
        const auto tick = combat.phase_ticks;
        if (!ranged && tick >= 16 && tick < 28)
            dust(counter_phase ? right_x + 66 : left_x + 18, counter_phase ? -1 : 1, tick - 16);
        if (phase_missed && tick >= 25 && tick < 37)
            dust(counter_phase ? left_x + 66 : right_x + 18, counter_phase ? -1 : 1, tick - 25);
    }

    const auto draw_fighter = [&](sprite_t* sprite, int x, int y, bool flip_x,
                                  std::uint8_t f_alpha, std::uint8_t flash) {
        if (f_alpha <= 4U) return;
        rdpq_mode_begin();
            rdpq_mode_zbuf(false, false);
            rdpq_mode_tlut(TLUT_RGBA16);
            rdpq_mode_filter(FILTER_POINT);
            rdpq_mode_dithering(DITHER_NONE_NONE);
            if (flash > 0U) {
                rdpq_mode_combiner(RDPQ_COMBINER1(
                    (1, TEX0, ENV, TEX0), (TEX0, 0, PRIM, 0)));
            } else {
                rdpq_mode_combiner(RDPQ_COMBINER_TEX_FLAT);
            }
            rdpq_mode_alphacompare(1);
            rdpq_mode_blender(RDPQ_BLENDER_MULTIPLY);
            rdpq_mode_fog(0);
        rdpq_mode_end();
        rdpq_set_prim_color({255, 255, 255, f_alpha});
        if (flash > 0U) {
            rdpq_set_env_color({flash, flash, static_cast<std::uint8_t>(flash * 3U / 4U), 255});
        }
        rdpq_blitparms_t parms{};
        parms.flip_x = flip_x;
        parms.filtering = false;
        rdpq_sprite_blit(sprite, static_cast<float>(x), static_cast<float>(y), &parms);
    };
    const auto left_idle = view::idle_pose(frame_count / 2U, left->id, !combat.reduced_motion && left_pose == VisualPose::close_idle);
    const auto right_idle = view::idle_pose(frame_count / 2U, right->id, !combat.reduced_motion && right_pose == VisualPose::close_idle);
    const int left_bob = (!combat.reduced_motion && left_pose == VisualPose::close_idle && left_idle.stretch_q12 > 4115) ? -1 : 0;
    const int right_bob = (!combat.reduced_motion && right_pose == VisualPose::close_idle && right_idle.stretch_q12 > 4115) ? -1 : 0;
    // Draw the active striker on top when fighters close into melee range.
    if (counter_phase) {
        draw_fighter(left_sprite, left_x + shake_x, 136 + left_bob + left_y_off + shake_y, false, left_alpha, left_flash);
        draw_fighter(right_sprite, right_x + shake_x, 136 + right_bob + right_y_off + shake_y, true, right_alpha, right_flash);
    } else {
        draw_fighter(right_sprite, right_x + shake_x, 136 + right_bob + right_y_off + shake_y, true, right_alpha, right_flash);
        draw_fighter(left_sprite, left_x + shake_x, 136 + left_bob + left_y_off + shake_y, false, left_alpha, left_flash);
    }

    const int impact_x = (counter_phase ? left_x + 56 : right_x + 28) + shake_x;
    const int impact_y = 164 + (counter_phase ? left_y_off + left_bob : right_y_off + right_bob) + shake_y;
    const int direction = counter_phase ? -1 : 1;
    const auto begin_vfx_i8 = [&]() {
        rdpq_mode_begin();
            rdpq_mode_zbuf(false, false);
            rdpq_mode_tlut(TLUT_NONE);
            rdpq_mode_filter(FILTER_BILINEAR);
            rdpq_mode_dithering(DITHER_BAYER_NONE);
            rdpq_mode_combiner(RDPQ_COMBINER1((0, 0, 0, PRIM), (TEX0, 0, PRIM, 0)));
            rdpq_mode_alphacompare(2);
            rdpq_mode_blender(RDPQ_BLENDER_MULTIPLY);
            rdpq_mode_fog(0);
        rdpq_mode_end();
    };
    if (ranged && !combat.reduced_motion && close_combat_phase() &&
        combat.phase_ticks >= 17U && combat.phase_ticks < 30U) {
        const int flight = static_cast<int>(combat.phase_ticks) - 17;
        const int start_x = counter_phase ? right_x + 10 : left_x + 74;
        const int start_y = 164 + (counter_phase ? right_y_off + right_bob : left_y_off + left_bob);
        const int x = start_x + (impact_x - start_x) * flight / 13;
        const int y = start_y + (impact_y - start_y) * flight / 13 -
            flight * (13 - flight) / 4 - (phase_missed ? flight : 0);
        begin_vfx_i8();
        if (arcane && board.combat_shadow) {
            for (int trail = 2; trail >= 1; --trail) {
                const int tf = std::max(0, flight - trail);
                const float tx = static_cast<float>(start_x + (impact_x - start_x) * tf / 13 - 8);
                const float ty = static_cast<float>(start_y + (impact_y - start_y) * tf / 13 - tf * (13 - tf) / 4 - 8);
                rdpq_set_prim_color({116, 152, 255, static_cast<std::uint8_t>(alpha * (140U - trail * 40U) / 255U)});
                rdpq_blitparms_t tp{};
                tp.scale_x = tp.scale_y = 0.52F - static_cast<float>(trail) * 0.10F;
                tp.filtering = true;
                rdpq_sprite_blit(board.combat_shadow, tx, ty, &tp);
            }
            rdpq_set_prim_color({176, 214, 255, alpha});
            rdpq_blitparms_t halo{};
            halo.scale_x = halo.scale_y = 0.68F;
            halo.filtering = true;
            rdpq_sprite_blit(board.combat_shadow, static_cast<float>(x - 11), static_cast<float>(y - 11), &halo);
            if (board.combat_vfx) {
                rdpq_set_prim_color({244, 250, 255, alpha});
                rdpq_blitparms_t star{};
                star.s0 = 32; star.t0 = 0; star.width = 32; star.height = 16;
                star.cx = 16; star.cy = 8;
                star.scale_x = 0.72F; star.scale_y = 1.15F;
                star.filtering = true;
                rdpq_sprite_blit(board.combat_vfx, static_cast<float>(x), static_cast<float>(y), &star);
            }
        } else if (board.combat_vfx) {
            rdpq_set_prim_color({252, 224, 158, alpha});
            rdpq_blitparms_t arrow{};
            arrow.s0 = 32; arrow.t0 = 16; arrow.width = 32; arrow.height = 16;
            arrow.cx = 16; arrow.cy = 8;
            arrow.flip_x = direction < 0;
            arrow.scale_x = 0.95F; arrow.scale_y = 0.75F;
            arrow.filtering = true;
            rdpq_sprite_blit(board.combat_vfx, static_cast<float>(x), static_cast<float>(y), &arrow);
        }
    }

    // Textured blade sweep, glowing impact bloom, starburst, and flying sparks.
    if (hit_flash) {
        const int step = static_cast<int>(combat.phase_ticks - 30U);
        const std::uint8_t glow = static_cast<std::uint8_t>(
            alpha * static_cast<unsigned>(std::max(0, 12 - step)) / 12U
        );
        // Brief bright impact flash on initial strike frames (step 0..2).
        if ((arcane || !phase_missed) && step <= 2 && !combat.reduced_motion) {
            ui_flat();
            const std::uint8_t flash_a = static_cast<std::uint8_t>((3 - step) * 26);
            ui_rectangle(0, 0, 320, 240,
                         arcane ? color_t{188, 224, 255, flash_a} : color_t{255, 244, 204, flash_a});
        }
        // Use hardware-clamped alpha blending (RDPQ_BLENDER_MULTIPLY) rather than
        // MEMORY_RGB * ONE so bright golden sparks and beams never wrap modulo-256 on N64 RDP.
        rdpq_mode_begin();
            rdpq_mode_zbuf(false, false);
            rdpq_mode_tlut(TLUT_NONE);
            rdpq_mode_filter(FILTER_BILINEAR);
            rdpq_mode_dithering(DITHER_SQUARE_NONE);
            rdpq_mode_combiner(RDPQ_COMBINER1((0, 0, 0, PRIM), (TEX0, 0, PRIM, 0)));
            rdpq_mode_alphacompare(2);
            rdpq_mode_blender(RDPQ_BLENDER_MULTIPLY);
            rdpq_mode_fog(0);
        rdpq_mode_end();
        if ((arcane || !phase_missed) && board.combat_vfx) {
            // Feathered vertical energy / arcane column (32..63, 32..63)
            const float beam_sx = (arcane ? 1.55F : 0.85F) * std::max(0.25F, 1.0F - static_cast<float>(step) * 0.08F);
            rdpq_set_prim_color(arcane
                ? color_t{138, 198, 255, static_cast<std::uint8_t>(glow * 185U / 255U)}
                : color_t{255, 222, 132, static_cast<std::uint8_t>(glow * 105U / 255U)});
            rdpq_blitparms_t beam{};
            beam.s0 = 32; beam.t0 = 32; beam.width = 32; beam.height = 32;
            beam.cx = 16; beam.cy = 16;
            beam.scale_x = beam_sx;
            beam.scale_y = 5.6F;
            beam.filtering = true;
            rdpq_sprite_blit(board.combat_vfx, static_cast<float>(impact_x), 116.0F, &beam);
            // Perspective ground rune circle beneath struck fighter (0..31, 32..63)
            const float r_scale = 1.25F + static_cast<float>(step) * 0.16F;
            rdpq_set_prim_color(arcane
                ? color_t{152, 214, 255, static_cast<std::uint8_t>(glow * 200U / 255U)}
                : color_t{255, 212, 118, static_cast<std::uint8_t>(glow * 150U / 255U)});
            rdpq_blitparms_t gring{};
            gring.s0 = 0; gring.t0 = 32; gring.width = 32; gring.height = 32;
            gring.cx = 16; gring.cy = 16;
            gring.scale_x = r_scale;
            gring.scale_y = r_scale * 0.36F;
            gring.filtering = true;
            rdpq_sprite_blit(board.combat_vfx, static_cast<float>(impact_x), 192.0F, &gring);
        }
        if (board.combat_shadow) {
            const float bloom_scale = 0.95F + static_cast<float>(step) * 0.14F;
            rdpq_set_prim_color(arcane
                ? color_t{136, 186, 255, static_cast<std::uint8_t>(glow * 165U / 255U)}
                : color_t{255, 206, 108, static_cast<std::uint8_t>(glow * 165U / 255U)});
            rdpq_blitparms_t bloom{};
            bloom.cx = 16; bloom.cy = 16;
            bloom.scale_x = bloom.scale_y = bloom_scale;
            bloom.filtering = true;
            rdpq_sprite_blit(board.combat_shadow, static_cast<float>(impact_x), static_cast<float>(impact_y), &bloom);
        }
        if (!ranged && board.combat_vfx) {
            rdpq_set_prim_color({255, 228, 128, glow});
            rdpq_blitparms_t slash{};
            slash.s0 = 0; slash.t0 = 0; slash.width = 32; slash.height = 32;
            slash.cx = 16; slash.cy = 16;
            slash.flip_x = direction < 0;
            slash.scale_x = 1.45F + static_cast<float>(step) * 0.06F;
            slash.scale_y = 1.65F + static_cast<float>(step) * 0.05F;
            slash.filtering = true;
            rdpq_sprite_blit(board.combat_vfx, static_cast<float>(impact_x), static_cast<float>(impact_y), &slash);
        }
        if (board.combat_vfx) {
            rdpq_set_prim_color({255, 252, 236, glow});
            rdpq_blitparms_t burst{};
            burst.s0 = 32; burst.t0 = 0; burst.width = 32; burst.height = 16;
            burst.cx = 16; burst.cy = 8;
            const float burst_scale = 0.85F + static_cast<float>(step) * 0.12F;
            burst.scale_x = burst_scale;
            burst.scale_y = burst_scale * 1.65F;
            burst.filtering = true;
            rdpq_sprite_blit(board.combat_vfx, static_cast<float>(impact_x), static_cast<float>(impact_y), &burst);
        }
        // Crisp radial spark droplets
        rdpq_mode_begin();
            rdpq_mode_combiner(RDPQ_COMBINER_FLAT);
            rdpq_mode_blender(RDPQ_BLENDER_MULTIPLY);
            rdpq_mode_fog(0);
        rdpq_mode_end();
        constexpr int spark_dx[8]{3, -3, 2, -2, 4, -4, 1, -1};
        constexpr int spark_dy[8]{-2, -3, 2, 1, 0, -1, -4, 3};
        rdpq_set_prim_color(arcane ? color_t{169, 202, 255, glow} : color_t{255, 224, 130, glow});
        for (int i = 0; i < 8; ++i) {
            const int spx = impact_x + spark_dx[i] * (2 + step);
            const int spy = impact_y + spark_dy[i] * (2 + step) + (step * step) / 6;
            rdpq_fill_rectangle(spx - 1, spy - 1, spx + 2, spy + 2);
        }
    }

    // Sleek cinematic letterbox bars frame the close-combat theater.
    const int bar_h = static_cast<int>(alpha) * 7 / 255;
    if (bar_h > 0) {
        ui_flat();
        ui_rectangle(0, 0, 320, bar_h, {8, 12, 18, 255});
        ui_rectangle(0, 240 - bar_h, 320, bar_h, {8, 12, 18, 255});
        if (bar_h >= 6) {
            ui_rectangle(0, bar_h, 320, 1, {182, 152, 86, alpha});
            ui_rectangle(0, 240 - bar_h - 1, 320, 1, {182, 152, 86, alpha});
        }
    }

    // Compact framed HP widgets with smoothly draining damage trail and
    // parabolic floating damage / miss popup above the struck fighter.
    if (alpha >= 224U) {
        std::int16_t left_health = combat.attacker_health_before;
        std::int16_t left_trail = combat.attacker_health_before;
        std::int16_t right_health = combat.defender_health_before;
        std::int16_t right_trail = combat.defender_health_before;
        const char* result = nullptr;
        int amount = 0;
        const auto drain_value = [](std::int16_t before, std::int16_t after, std::uint32_t ticks) {
            const float u = std::clamp(static_cast<float>(ticks) / 22.0F, 0.0F, 1.0F);
            const float eased = smoothstep(u);
            return static_cast<std::int16_t>(std::round(
                static_cast<float>(before) + static_cast<float>(after - before) * eased));
        };
        if (combat.phase == CombatPhase::first_strike) {
            if (combat.phase_ticks >= 30U) {
                right_health = combat.defender_health_after;
                right_trail = combat.reduced_motion
                    ? combat.defender_health_after
                    : drain_value(combat.defender_health_before, combat.defender_health_after, combat.phase_ticks - 30U);
                result = ui(
                    combat.first_missed
                        ? console::Message::miss : console::Message::hit
                );
                amount = combat.first_damage;
            }
        } else if (combat.phase == CombatPhase::counter) {
            right_health = combat.defender_health_after;
            right_trail = combat.defender_health_after;
            if (combat.phase_ticks >= 30U) {
                left_health = combat.attacker_health_after;
                left_trail = combat.reduced_motion
                    ? combat.attacker_health_after
                    : drain_value(combat.attacker_health_before, combat.attacker_health_after, combat.phase_ticks - 30U);
                result = ui(
                    combat.counter_missed
                        ? console::Message::miss : console::Message::counter
                );
                amount = combat.counter_damage;
            }
        } else if (combat.phase == CombatPhase::returning) {
            left_health = left_trail = combat.attacker_health_after;
            right_health = right_trail = combat.defender_health_after;
        }
        const color_t left_team = left->side == sim::Side::first
            ? color_t{64, 152, 224, 240} : color_t{208, 86, 72, 240};
        const color_t right_team = right->side == sim::Side::first
            ? color_t{64, 152, 224, 240} : color_t{208, 86, 72, 240};
        std::optional<std::vector<client::RosterEntry>> combat_roster;
        const auto left_raw = battle_unit_name(*left, combat_roster);
        const auto right_raw = battle_unit_name(*right, combat_roster);
        const auto left_label = left_raw.substr(0, console_prefix_bytes(left_raw, 18U));
        const auto right_label = right_raw.substr(0, console_prefix_bytes(right_raw, 18U));
        ui_panel(6, 10, 146, 36);
        ui_panel(168, 10, 146, 36);
        ui_flat();
        ui_rectangle(10, 18, 3, 20, left_team);
        ui_rectangle(307, 18, 3, 20, right_team);
        ui_health_meter(17, 36, 124, left_trail, left->maximum_health, left_health);
        ui_health_meter(177, 36, 124, right_trail, right->maximum_health, right_health);
        // Short ticks preserve the continuous drain/trail on the upper rows.
        for (int quarter = 1; quarter < 4; ++quarter) {
            const int offset = 124 * quarter / 4;
            ui_rectangle(17 + offset, 38, 1, 2, {49, 63, 65, 255});
            ui_rectangle(177 + offset, 38, 1, 2, {49, 63, 65, 255});
        }
        // Authored fighter names + live draining HP counters + Hit% indicator.
        display_glyphs(17, 15, left_label.empty() ? std::string_view{"ALLY"} : left_label, kUiIvory, 1);
        display_glyphs(177, 15, right_label.empty() ? std::string_view{"FOE"} : right_label, kUiIvory, 1);
        char hp_left[28]{};
        char hp_right[28]{};
        if (combat.first_hit_chance > 0)
            std::snprintf(hp_left, sizeof hp_left, "HP %d/%d  %d%%", left_trail, left->maximum_health, combat.first_hit_chance);
        else
            std::snprintf(hp_left, sizeof hp_left, "HP %d/%d", left_trail, left->maximum_health);
        if (combat.counter_hit_chance > 0)
            std::snprintf(hp_right, sizeof hp_right, "HP %d/%d  %d%%", right_trail, right->maximum_health, combat.counter_hit_chance);
        else
            std::snprintf(hp_right, sizeof hp_right, "HP %d/%d", right_trail, right->maximum_health);
        display_glyphs(17, 25, hp_left, {181, 193, 205, 255}, 1);
        display_glyphs(177, 25, hp_right, {181, 193, 205, 255}, 1);
        // Unchopped bottom weapon & control ribbon drawn cleanly above the letterbox.
        ui_panel(6, 206, 308, 24);
        ui_button_hint(16, 211, "R", "FAST");
        ui_button_hint(246, 211, "B", "SKIP");
        const auto active_weapon = counter_phase ? combat.counter_weapon_id : combat.weapon_id;
        const auto fallback_weapon = (counter_phase ? right : left)->weapon_ids.empty()
            ? 0ULL : (counter_phase ? right : left)->weapon_ids.front();
        const auto shown_weapon = active_weapon != 0U ? active_weapon : fallback_weapon;
        if (shown_weapon != 0U) {
            const auto package = board.runtime.package();
            const auto section = package_format::SectionType::weapons;
            const auto name = pr::localized_content_name(package, game_language(), section, shown_weapon,
                pr::content_name(package, section, shown_weapon));
            const auto label = name.substr(0, console_prefix_bytes(name, 18U));
            display_glyphs(106, 214, label, kUiGold);
        }
        P64::Debug::printStart();
        if (result != nullptr && close_combat_phase() && combat.phase_ticks >= 30U) {
            // Parabolic arc floating damage / miss popup above the struck fighter.
            const float u = std::clamp(static_cast<float>(combat.phase_ticks - 30U) / 22.0F, 0.0F, 1.0F);
            const int rise = combat.reduced_motion
                ? 12 : static_cast<int>(std::round(24.0F * u * (2.0F - u)));
            const int pop_x = (counter_phase ? left_x : right_x) + 26;
            const int pop_y = 128 - rise;
            const bool missed = counter_phase ? combat.counter_missed : combat.first_missed;
            char popup[16]{};
            if (missed) std::snprintf(popup, sizeof popup, "%s", result);
            else if (amount > 0) std::snprintf(popup, sizeof popup, "-%d", amount);
            else std::snprintf(popup, sizeof popup, "0");
            const bool lethal = !missed && (counter_phase ? left_health : right_health) <= 0;
            const color_t pop_colour = missed ? color_t{210, 224, 240, 255} : lethal
                ? color_t{255, 120, 88, 255} : color_t{255, 224, 118, 255};
            display_glyphs(pop_x + 1, pop_y + 1, popup, {12, 16, 24, 255}, 2);
            display_glyphs(pop_x, pop_y, popup, pop_colour, 2);
            if (lethal) display_glyphs(pop_x + 3, pop_y + 18, "KO", kUiGold);
        }
    }
    rdpq_mode_pop();
}

const char* command_error_label(sim::CommandError error) {
    switch (error) {
        case sim::CommandError::checkpoint_failed: return ui(console::Message::save_unavailable);
        case sim::CommandError::purchase_sold_out: return ui(console::Message::sold_out);
        case sim::CommandError::purchase_insufficient_gold: return ui(console::Message::insufficient_gold);
        case sim::CommandError::inventory_full: return ui(console::Message::pack_full);
        case sim::CommandError::unknown_ground_item: return ui(console::Message::leave);
        case sim::CommandError::ground_out_of_reach: return ui(console::Message::walk_where);
        case sim::CommandError::none:
            return ui(console::Message::ready);
        case sim::CommandError::target_out_of_range:
            return ui(console::Message::out_of_range);
        case sim::CommandError::friendly_target:
            return ui(console::Message::choose_enemy);
        case sim::CommandError::unknown_target:
            return ui(console::Message::choose_target);
        case sim::CommandError::target_defeated:
            return ui(console::Message::target_down);
        case sim::CommandError::unavailable_ability:
            return ui(console::Message::ability_spent);
        case sim::CommandError::activation_in_progress:
            return ui(console::Message::finish_turn);
        default:
            return ui(console::Message::action_refused);
    }
}

std::vector<client::RosterEntry> localized_campaign_roster();

bool speaker_name_matches(std::string_view name, std::string_view speaker) {
    if (speaker.empty()) return false;
    for (std::size_t at = name.find(speaker); at != std::string_view::npos;
         at = name.find(speaker, at + 1U)) {
        const std::size_t end = at + speaker.size();
        if ((at == 0U || name[at - 1U] == ' ') &&
            (end == name.size() || name[end] == ' ')) return true;
    }
    return false;
}

sim::ContentId speaker_unit_type(
    std::string_view speaker,
    std::string_view authored_speaker,
    const std::vector<client::RosterEntry>& roster
) {
    for (const client::RosterEntry& member : roster) {
        if (speaker_name_matches(member.name, speaker) ||
            speaker_name_matches(member.authored_name, authored_speaker)) {
            return member.unit_type.stable_id;
        }
    }
    // Enemy and other non-company speakers still name authored unit types.
    // Presentation holds the whole package bank, including off-board actors.
    for (const pr::UnitTypeColour& type : board.presentation.unit_types) {
        const std::string_view name = pr::content_name(
            board.runtime.package(), package_format::SectionType::unit_types,
            type.unit_type_id
        );
        if (speaker_name_matches(name, authored_speaker) ||
            speaker_name_matches(name, speaker)) return type.unit_type_id;
    }
    return 0U;
}

bool draw_speaker_portrait(
    const std::uint64_t* cast_type, std::string_view speaker,
    std::string_view authored_speaker,
    const std::vector<client::RosterEntry>& roster,
    float x, float y, float scale
) {
    const sim::ContentId type = cast_type ? *cast_type : speaker_unit_type(speaker, authored_speaker, roster);
    if (type == 0U) return false;
    sim::UnitSnapshot represented{};
    represented.unit_type_id = type;
    sprite_t* sprite = sprite_for_unit(represented, VisualPose::portrait);
    if (sprite == nullptr) return false;
    rdpq_mode_push();
    rdpq_mode_begin();
        rdpq_mode_combiner(RDPQ_COMBINER_TEX);
        rdpq_mode_alphacompare(1);
        rdpq_mode_blender(RDPQ_BLENDER_MULTIPLY);
    rdpq_mode_end();
    rdpq_blitparms_t params{};
    params.filtering = true;
    params.scale_x = params.scale_y = scale;
    rdpq_sprite_blit(sprite, x, y + (combat.reduced_motion ? 0U : frame_count / 24U % 2U), &params);
    rdpq_mode_pop();
    P64::Debug::printStart();
    return true;
}

void draw_portrait_backdrop(float x, float y, float scale) {
    const int frame_x = static_cast<int>(x) - 2;
    const int frame_y = static_cast<int>(y) - 2;
    const int frame_w = static_cast<int>(std::round(84.0F * scale)) + 4;
    const int frame_h = static_cast<int>(std::round(84.0F * scale)) + 4;
    rdpq_mode_push();
    ui_gradient_rect(frame_x + 1, frame_y + 1, frame_w - 2, frame_h - 2, {24, 38, 52, 220}, {10, 17, 26, 235});
    ui_flat();
    ui_rectangle(frame_x, frame_y, frame_w, 1, kUiGold);
    ui_rectangle(frame_x, frame_y + frame_h - 1, frame_w, 1, kUiFrame);
    ui_rectangle(frame_x, frame_y, 1, frame_h, kUiFrame);
    ui_rectangle(frame_x + frame_w - 1, frame_y, 1, frame_h, kUiFrame);
    rdpq_mode_pop();
}

void draw_ground_equipment() {
    const auto& snapshot = board.game.snapshot();
    const auto& merchant = board.content->definition.battle_merchant;
    if (snapshot.ground_items.empty() && snapshot.hidden_items.empty() && !merchant) return;
    rdpq_mode_push();
    rdpq_mode_begin();
        rdpq_mode_zbuf(false, false);
        rdpq_mode_combiner(RDPQ_COMBINER_FLAT);
        rdpq_mode_blender(0);
        rdpq_mode_alphacompare(0);
        rdpq_mode_fog(0);
    rdpq_mode_end();
    enum : std::uint8_t { bag = 1, weapon = 2, drawn = 4 };
    std::array<std::uint8_t, kMaxCells> marked{};
    for (const auto& pile : snapshot.ground_items) {
        const auto cell = static_cast<std::size_t>(pile.position.y) * snapshot.width + pile.position.x;
        if (cell < board.content->terrain.size())
            marked[cell] |= pile.stack.category == grandleon::core::ContentCategory::weapon ? weapon : bag;
    }
    const float render_scale = P64::Renderer::getRenderScale();
    const float scale = 120.0F / current_camera.ortho;
    const float dy = current_camera.eye_y - current_camera.target_y;
    const float depth = current_camera.eye_z - current_camera.target_z;
    const float length = std::max(0.01F, std::sqrt(dy * dy + depth * depth));
    if (merchant && board_cell_visible({merchant->x, merchant->y})) {
        const std::size_t cell = static_cast<std::size_t>(merchant->y) * snapshot.width + merchant->x;
        const float dx = world_x(merchant->x, snapshot.width) / render_scale - current_camera.target_x;
        const float dz = world_z(merchant->y, snapshot.height) / render_scale - current_camera.target_z;
        const float floor = (walkable_surface_height(cell) + 26) / render_scale;
        const int x = static_cast<int>(160.0F + dx * scale);
        const int y = static_cast<int>(120.0F + (dz * dy + (current_camera.target_y - floor) * depth) / length * scale);
        if (x >= 9 && x <= 310 && y >= 13 && y <= 231) {
            ui_rectangle(x - 8, y - 8, 17, 13, {28, 30, 36, 255});
            ui_rectangle(x - 5, y - 2, 11, 4, {103, 56, 39, 255});
            ui_rectangle(x - 7, y - 7, 15, 5, {246, 204, 129, 255});
            ui_rectangle(x - 6, y - 7, 3, 5, {122, 46, 62, 255});
            ui_rectangle(x - 1, y - 7, 3, 5, {122, 46, 62, 255});
            ui_rectangle(x + 4, y - 7, 3, 5, {122, 46, 62, 255});
            ui_rectangle(x - 5, y + 1, 11, 2, {194, 140, 74, 255});
        }
    }
    const auto draw_marker = [&](sim::Position tile, bool glint) {
        const auto cell = static_cast<std::size_t>(tile.y) * snapshot.width + tile.x;
        if (cell >= board.content->terrain.size() || (marked[cell] & drawn) ||
            (visibility_hidden(cell) && !board.visibility_revealed[cell])) return;
        marked[cell] |= drawn;
        const float dx = (world_x(tile.x, snapshot.width) + 20) / render_scale - current_camera.target_x;
        const float dz = (world_z(tile.y, snapshot.height) - 20) / render_scale - current_camera.target_z;
        const float floor = (walkable_surface_height(cell) + 3) / render_scale;
        const int x = static_cast<int>(160.0F + dx * scale);
        const int y = static_cast<int>(120.0F + (dz * dy + (current_camera.target_y - floor) * depth) / length * scale);
        if (x < 4 || y < 4 || x > 315 || y > 235) return;
        if (glint) {
            rdpq_set_prim_color({56, 37, 20, 255});
            rdpq_fill_rectangle(x - 4, y - 1, x + 5, y + 2);
            rdpq_fill_rectangle(x - 1, y - 4, x + 2, y + 5);
            rdpq_set_prim_color({242, 207, 119, 255});
            rdpq_fill_rectangle(x - 3, y, x + 4, y + 1);
            rdpq_set_prim_color({255, 235, 179, 255});
            rdpq_fill_rectangle(x, y - 3, x + 1, y + 4);
            return;
        }
        if (marked[cell] & bag) {
            const int bx = x - ((marked[cell] & weapon) ? 2 : 0);
            ui_rectangle(bx - 3, y - 1, 7, 5, {26, 32, 35, 255});
            ui_rectangle(bx - 2, y - 3, 5, 3, {26, 32, 35, 255});
            ui_rectangle(bx - 1, y - 2, 3, 1, {244, 213, 141, 255});
            ui_rectangle(bx - 2, y, 5, 3, {214, 164, 80, 255});
        }
        if (marked[cell] & weapon) {
            const int wx = x + ((marked[cell] & bag) ? 3 : 0);
            ui_rectangle(wx - 1, y - 5, 3, 9, {24, 32, 44, 255});
            ui_rectangle(wx - 3, y, 7, 3, {24, 32, 44, 255});
            ui_rectangle(wx, y - 4, 1, 5, {202, 233, 250, 255});
            ui_rectangle(wx - 2, y + 1, 5, 1, {209, 162, 82, 255});
        }
    };
    for (const auto& pile : snapshot.ground_items) draw_marker(pile.position, false);
    for (const auto& discovery : snapshot.hidden_items) {
        if (discovery.glint && view::discovery_glint(frame_count, discovery.flag, combat.reduced_motion))
            draw_marker({discovery.x, discovery.y}, true);
    }
    rdpq_mode_pop();
}

void draw_discovery_notice(int x) {
    const auto& discovery = board.discovery;
    if (discovery.content_id == 0U || motion.active || combat.active ||
        frame_count - board.discovery_frame >= 105U) return;
    const auto section = discovery.content_category == grandleon::core::ContentCategory::weapon
        ? package_format::SectionType::weapons : package_format::SectionType::items;
    const auto& package = board.runtime.package();
    const auto original = pr::content_name(package, section, discovery.content_id);
    const auto name = pr::localized_content_name(package, game_language(), section, discovery.content_id, original);
    const bool grounded = discovery.ground_item_id != 0U;
    ui_panel(x, 13, 174, grounded ? 55 : 41, 22);
    P64::Debug::printStart();
    display_printf(x + 8, 19, "%s", ui(console::Message::found_equipment));
    display_printf(x + 8, 34, "%.*s",
        static_cast<int>(console_prefix_bytes(name, 22U)), name.data());
    if (grounded) display_printf(x + 8, 51, "%s", ui(console::Message::pack_full));
}

std::string_view battle_unit_name(
    const sim::UnitSnapshot& unit, std::optional<std::vector<client::RosterEntry>>& roster
) {
    const auto& package = board.runtime.package();
    const auto language = game_language();
    const auto person = board.battle_binding.persistent_of(campaign::BattleEntityId{unit.id});
    if (person.value != 0U && board.campaign) {
        if (!roster) roster = board.campaign->roster();
        for (const auto& member : *roster) {
            if (member.member != person) continue;
            if (member.has_player_name) return member.name;
            const std::string_view authored = member.authored_name.empty()
                ? member.name : member.authored_name;
            return pr::localized_campaign_member_name(package, language,
                grandleon_project_campaign_id, member.placement_source_key, authored);
        }
    }
    const auto placement = pr::content_name(package, package_format::SectionType::placement_names, unit.id);
    if (!placement.empty()) return pr::localized_placement_name(package, language, unit.id, placement);
    constexpr auto section = package_format::SectionType::unit_types;
    const auto type = pr::content_name(package, section, unit.unit_type_id);
    return type.empty() ? ui(console::Message::initiative_unit)
        : pr::localized_content_name(package, language, section, unit.unit_type_id, type);
}

#ifdef GRANDLEON_PYRITE_HISTORY_TRIAL
void draw_battle_history() {
    ui_panel(12, 31, 296, 178, 24);
    P64::Debug::printStart();
    display_printf(25, 40, "%s", ui(console::Message::history));
    display_printf(255, 40, "%u/%u", battle_history.page + 1U, battle_history.pages());
    for (unsigned i = 0; i < BattleHistory::rows_per_page; ++i) {
        const auto* row = battle_history.visible_row(i);
        if (!row) break;
        const int y = 65 + static_cast<int>(i) * 37;
        display_printf(25, y, "%s", battle_history.names[i][0].c_str());
        display_printf(153, y, ">");
        display_printf(169, y, "%s", battle_history.names[i][1].c_str());
        if (row->kind == sim::EventType::unit_damaged) {
            display_printf(25, y + 12, "%s %d", ui(console::Message::damage), row->amount);
            display_printf(169, y + 12, "%s %d", ui(console::Message::hp_lost), row->hp_lost);
        } else if (row->kind == sim::EventType::unit_restored) {
            display_printf(25, y + 12, "%s %d", ui(console::Message::restored), row->amount);
        } else {
            display_printf(25, y + 12, "%s", ui(console::Message::miss));
        }
    }
    if (!battle_history.count) display_printf(25, 73, "%s", ui(console::Message::no_visible_history));
    if (battle_history.pages() > 1U) display_printf(25, 188, "D-PAD");
    display_printf(203, 188, "%s", ui(console::Message::back));
}
#endif

bool draw_initiative() {
    const auto& snapshot = board.game.snapshot();
    if (snapshot.turn_order != sim::TurnOrder::initiative ||
        battle_ui.phase == BattleUiPhase::system || battle_ui.phase == BattleUiPhase::help ||
        battle_ui.phase == BattleUiPhase::result || combat.active || motion.active) return false;

    const auto commands = board.game.accepted_commands();
    if (board.initiative_dirty || board.initiative_commands != commands) {
        std::optional<std::vector<client::RosterEntry>> roster;
        board.initiative = client::console_initiative(snapshot, ui(console::Message::initiative_next),
            [&](const sim::UnitSnapshot& unit) -> std::string_view {
                return board_cell_visible(unit.position) ? battle_unit_name(unit, roster) : std::string_view{};
            });
        board.initiative_commands = commands;
        board.initiative_dirty = false;
    }
    const std::string_view line{board.initiative.data()};
    if (line.empty()) return false;
    const int width = static_cast<int>(line.size()) * 6 + 18;
    const int x = (320 - width) / 2;
    ui_panel(x, 215, width, 19, 19);
    display_glyphs(x + 9, 218, line);
    return true;
}

void draw_tactical_inspector() {
    const auto& snapshot = board.game.snapshot();
    if (combat.active || motion.active || stage_overview.active() ||
        battle_ui.phase != BattleUiPhase::board ||
        snapshot.deploying || snapshot.collecting_loot || snapshot.active_side != sim::Side::first ||
        battle_moment.active || conversation_menu.active() || board.retry_prompt ||
        board.turn_banner_active ||
        (board.discovery.content_id != 0U && frame_count - board.discovery_frame < 105U)) {
        return;
    }
    const auto player = board.game.active_player();
    const auto cursor = board.game.cursor(player);
    const int width = board.content->definition.width;
    const int height = board.content->definition.height;
    if (cursor.x < 0 || cursor.x >= width || cursor.y < 0 || cursor.y >= height) return;
    constexpr int card_w = 138;
    constexpr int card_h = 42;
    auto* camera = P64::SceneManager::getCurrent().getCamera();
    const auto scale = P64::Renderer::getRenderScale();
    const auto point = camera->getScreenPos({world_x(cursor.x, width) / scale, 0.0F,
        world_z(cursor.y, height) / scale});
    const float target_x = point.x < 160.0F ? 312.0F - card_w : 8.0F;
    if (!battle_ui.inspector_x_valid || combat.reduced_motion) {
        battle_ui.inspector_x = target_x;
        battle_ui.inspector_x_valid = true;
    } else {
        battle_ui.inspector_x = mix(battle_ui.inspector_x, target_x, 0.28F);
        if (std::fabs(target_x - battle_ui.inspector_x) < 0.75F) battle_ui.inspector_x = target_x;
    }
    const int x = std::clamp(static_cast<int>(std::round(battle_ui.inspector_x)), 6, 314 - card_w);
    constexpr int y = 8;
    const bool visible = board_cell_visible(cursor);
    const sim::UnitSnapshot* hovered = visible ? unit_at(cursor) : nullptr;
    rdpq_mode_push();
    ui_panel(x, y, card_w, card_h);
    if (hovered != nullptr) {
        if (battle_ui.inspector_unit_id != hovered->id) {
            battle_ui.inspector_unit_id = hovered->id;
            std::optional<std::vector<client::RosterEntry>> roster;
            const auto name = battle_unit_name(*hovered, roster);
            const auto glyphs = console_latin1(name.substr(0, console_prefix_bytes(name, 16U)));
            std::copy(glyphs.begin(), glyphs.end(), battle_ui.inspector_name.begin());
            battle_ui.inspector_name[glyphs.size()] = '\0';
        }
        const bool enemy = hovered->side != sim::Side::first;
        const bool dim = hovered->has_acted && snapshot.active_side == hovered->side;
        const color_t stripe = enemy
            ? color_t{226, 86, 86, 255}
            : (dim ? color_t{118, 134, 152, 255}
                   : (hovered->local_player > 1U ? color_t{235, 147, 184, 255} : color_t{92, 198, 232, 255}));
        ui_flat();
        ui_rectangle(x + 4, y + 8, 3, card_h - 16, stripe);
        std::array<char, 16> health{};
        const int health_cells = std::snprintf(health.data(), health.size(),
            "HP %d/%d", hovered->health, hovered->maximum_health);
        const int bar_x = x + std::max(78, 15 + health_cells * 6);
        const int bar_y = y + 19;
        const int bar_w = x + card_w - 10 - bar_x;
        const int fill = hovered->maximum_health > 0
            ? std::clamp((bar_w * hovered->health + hovered->maximum_health - 1) / hovered->maximum_health, 0, bar_w)
            : 0;
        ui_rectangle(bar_x - 1, bar_y - 1, bar_w + 2, 6, {10, 14, 22, 240});
        ui_rectangle(bar_x, bar_y, bar_w, 4, {38, 46, 56, 255});
        if (fill > 0) ui_rectangle(bar_x, bar_y, fill, 4, stripe);
        P64::Debug::printStart();
        display_glyphs(x + 11, y + 5, battle_ui.inspector_name.data(),
            dim ? color_t{178, 186, 198, 255} : kUiIvory);
        display_glyphs(x + 11, y + 16, health.data());
        display_printf(x + 11, y + 28, "%s %s MV %u",
            enemy ? "FOE" : hovered->local_player > 1U ? "P2" : "P1",
            dim ? "DONE" : ui(console::Message::ready),
            static_cast<unsigned>(hovered->movement));
    } else {
        const auto cell = static_cast<std::size_t>(cursor.y) * static_cast<std::size_t>(width) +
            static_cast<std::size_t>(cursor.x);
        const auto terrain = snapshot.terrain.empty() ? sim::Terrain::open : snapshot.terrain[cell];
        const color_t stripe = !visible ? color_t{110, 120, 142, 255}
            : (terrain == sim::Terrain::water ? color_t{74, 162, 212, 255}
                : (terrain == sim::Terrain::heights ? color_t{216, 178, 94, 255} : color_t{126, 178, 110, 255}));
        ui_flat();
        ui_rectangle(x + 4, y + 8, 3, card_h - 16, stripe);
        P64::Debug::printStart();
        const std::string_view label = ui(!visible ? console::Message::unexplored
            : terrain == sim::Terrain::water ? console::Message::water_ground
            : terrain == sim::Terrain::heights ? console::Message::high_ground : console::Message::open_ground);
        display_printf(x + 11, y + 5, "%.*s",
            static_cast<int>(console_prefix_bytes(label, 18U)), label.data());
        if (visible && !board.path_preview.empty() && board.path_preview_cursor == cursor) {
            display_printf(x + 11, y + 16, "%d,%d  %s %u", cursor.x + 1, cursor.y + 1,
                ui(console::Message::cost), board.path_preview_cost);
        } else {
            display_printf(x + 11, y + 16, "%d,%d", cursor.x + 1, cursor.y + 1);
        }
        if (visible) {
            const auto cost = snapshot.movement_cost.empty() ? 1U : snapshot.movement_cost[cell];
            display_printf(x + 11, y + 28, "MV %u  EL %d", cost, lift_at(cursor.x, cursor.y));
        }
    }
    rdpq_mode_pop();
}

struct TargetForecast final {
    const sim::UnitSnapshot* actor{};
    const sim::UnitSnapshot* target{};
    sim::AttackForecast attack{sim::CommandError::unknown_target};
    sim::AbilityForecast ability{sim::CommandError::unknown_target};
};

TargetForecast target_forecast() {
    TargetForecast forecast;
    if (combat.active || (battle_ui.phase != BattleUiPhase::attack_target &&
        battle_ui.phase != BattleUiPhase::ability_target &&
        battle_ui.phase != BattleUiPhase::talk_target)) return forecast;
    forecast.actor = find_unit(battle_ui.actor);
    const auto cursor = board.game.cursor(battle_ui.player);
    if (forecast.actor == nullptr || !board_cell_visible(cursor)) return forecast;
    forecast.target = unit_at(cursor);
    if (battle_ui.phase == BattleUiPhase::attack_target && forecast.target != nullptr) {
        forecast.attack = battle_attack_forecast(forecast.actor->id, forecast.target->id, battle_ui.weapon
#ifdef GRANDLEON_WEAPON_CONDITION
            , battle_ui.weapon_copy
#endif
        );
    } else if (battle_ui.phase == BattleUiPhase::ability_target) {
        forecast.ability = sim::forecast_ability(board.game.snapshot(), forecast.actor->id, battle_ui.ability,
            cursor, forecast.target != nullptr ? forecast.target->id : 0U,
            board.game.encounter().abilities());
    }
    return forecast;
}

void draw_battle_ui(const TargetForecast& aim) {
    if (battle_ui.phase != battle_ui.last_drawn_phase) {
        battle_ui.last_drawn_phase = battle_ui.phase;
        battle_ui.phase_started = frame_count;
        if (battle_ui.phase == BattleUiPhase::merchant) {
            battle_ui.merchant_buyer = {};
            if (const auto* buyer = find_unit(battle_ui.actor)) {
                std::optional<std::vector<client::RosterEntry>> roster;
                const auto name = battle_unit_name(*buyer, roster);
                const auto glyphs = console_latin1(name.substr(0, console_prefix_bytes(name, 12U)));
                std::copy(glyphs.begin(), glyphs.end(), battle_ui.merchant_buyer.begin());
            }
        }
    }
    if (battle_ui.phase == BattleUiPhase::result && battle_ui.result_error == sim::CommandError::checkpoint_failed) {
        ui_panel(38, 75, 244, 79, 20);
        display_printf(52, 85, "%s", ui(console::Message::save_unavailable));
        ui_button_hint(52, 107, "A", ui(console::Message::confirm), player_accent(battle_ui.player));
        ui_button_hint(52, 127, "B", ui(console::Message::back_button));
        return;
    }
    if (board.retry_prompt) {
        ui_panel(61, 75, 198, 89, 20);
        display_printf(73, 85, "%s", ui(console::Message::defeat));
        ui_button_hint(73, 108, "A", ui(console::Message::retry_battle));
        ui_button_hint(73, 132, "B", ui(console::Message::accept_defeat));
        if (board.game.local_players() == 2U)
            display_printf(207, 110, "%c%c", board.retry_votes & 1U ? '1' : '-',
                board.retry_votes & 2U ? '2' : '-');
        return;
    }
    if (conversation_menu.active()) {
        ui_panel(8, 72, 304, 160, 24);
        display_printf(18, 80, "%.*s", static_cast<int>(console_prefix_bytes(conversation_speaker, 37U)),
            conversation_speaker.c_str());
        for (std::size_t index = 0; index < view::ConversationMenu::lines_per_page; ++index)
            display_glyphs(18, 102 + static_cast<int>(index) * 12,
                console_latin1(conversation_menu.line(index)), kUiIvory);
        if (conversation_menu.choices_visible()) {
            for (std::size_t index = 0; index < conversation_menu.answer_count(); ++index) {
                const int y = 139 + static_cast<int>(index) * 17;
                ui_focus(13, y - 1, 294, 16, index == conversation_menu.selected(), player_accent(battle_ui.player));
                display_glyphs(28, y, console_latin1(conversation_menu.label(index)), kUiIvory);
            }
        }
        ui_button_hint(18, 212, "A", ui(conversation_menu.more() ? console::Message::next : console::Message::confirm));
        ui_button_hint(189, 212, "B", ui(console::Message::back_button));
        return;
    }
    if (battle_moment.active &&
        battle_moment.line_index < battle_moment.dialogue.lines.size()) {
        const pr::DialogueLine& line =
            battle_moment.dialogue.lines[battle_moment.line_index];
        const std::string_view localized_speaker = pr::localized_dialogue_line(
            board.runtime.package(), game_language(),
            battle_moment.dialogue.id, battle_moment.line_index,
            "speaker", line.speaker
        );
        const std::string_view localized_text = pr::localized_dialogue_line(
            board.runtime.package(), game_language(),
            battle_moment.dialogue.id, battle_moment.line_index,
            "text", line.text
        );
        const std::vector<client::RosterEntry> roster =
            localized_campaign_roster();
        const std::string speaker = client::substitute_campaign_member_names(
            localized_speaker, roster
        );
        const std::string dialogue_text = console_latin1(
            client::substitute_campaign_member_names(localized_text, roster));
        rdpq_mode_push();
        ui_panel(15, 157, 290, 78);
        draw_portrait_backdrop(23.0F, 164.0F, 0.64F);
        (void)draw_speaker_portrait(battle_moment.dialogue.speaker_unit_type(line), speaker, line.speaker,
            roster, 23.0F, 164.0F, 0.64F);
        P64::Debug::printStart();
        display_printf(
            90, 163, "%.*s",
            static_cast<int>(console_prefix_bytes(speaker, 30U)),
            speaker.data()
        );
        constexpr std::size_t width = 31U;
        std::size_t start = std::min(battle_moment.text_offset, dialogue_text.size());
        for (int row = 0; row < 3 && start < dialogue_text.size(); ++row) {
            std::size_t end = std::min(start + width, dialogue_text.size());
            if (end < dialogue_text.size()) {
                const std::size_t space = dialogue_text.rfind(' ', end);
                if (space != std::string_view::npos && space > start) end = space;
            }
            display_glyphs(90, 177 + row * 12,
                std::string_view(dialogue_text).substr(start, end - start));
            start = end;
            while (start < dialogue_text.size() && dialogue_text[start] == ' ') ++start;
        }
        battle_moment.text_next = start;
        battle_moment.text_more = start < dialogue_text.size();
        ui_button_hint(90, 216, "START", dialogue_skip_label());
        ui_button_hint(215, 216, "A", ui(console::Message::next));
        if (battle_moment.text_more) {
            const int bob = combat.reduced_motion ? 0 : static_cast<int>((frame_count / 12U) & 1U);
            display_glyphs(288, 200 + bob, "v", kUiGold, 1);
        }
        rdpq_mode_pop();
        return;
    }
    if (board.game.snapshot().deploying && board.scouting) {
        const auto cursor = board.game.cursor(board.game.active_player());
        const auto& snapshot = board.game.snapshot();
        const auto index = static_cast<std::size_t>(cursor.y) * snapshot.width + cursor.x;
        const auto terrain = snapshot.terrain.empty() ? sim::Terrain::open : snapshot.terrain[index];
        const bool visible = board_cell_visible(cursor);
        const auto* unit = visible ? unit_at(cursor) : nullptr;
        ui_panel(71, 8, 178, 56, 20);
        display_printf(79, 14, "%s", ui(console::Message::scout));
        if (unit) {
            display_printf(79, 31, "HP %d/%d", unit->health, unit->maximum_health);
        } else {
            display_printf(79, 31, "%s", ui(!visible ? console::Message::unexplored
                : terrain == sim::Terrain::water ? console::Message::water_ground
                : terrain == sim::Terrain::heights ? console::Message::high_ground : console::Message::open_ground));
        }
        ui_button_hint(79, 46, "R", ui(console::Message::back_button));
        return;
    }
    if (board.game.snapshot().deploying) {
        rdpq_mode_push();
        ui_panel(42, 12, 236, 51);
        P64::Debug::printStart();
        display_printf(52, 22, "%s", ui(console::Message::deployment));
        ui_button_hint(174, 20, "R", ui(console::Message::scout));
        ui_button_hint(52, 42, "A",
            board.game.selected(board.game.active_player()) == 0U
                ? ui(console::Message::select) : ui(console::Message::deploy));
        ui_button_hint(166, 42, "START", ui(console::Message::begin));
        rdpq_mode_pop();
        return;
    }
    const bool initiative_visible = draw_initiative();
    if (!combat.active) draw_ground_equipment();
    if (battle_ui.phase == BattleUiPhase::board) {
        draw_discovery_notice(8);
        draw_tactical_inspector();
    }
    if (board.game.snapshot().collecting_loot && !combat.active && battle_ui.phase == BattleUiPhase::board) {
        ui_panel(8, 210, 304, 24, 24);
        ui_button_hint(16, 215, "START", ui(console::Message::collect_equipment));
    }
    if (can_preview_threat()) {
        const auto player = board.game.active_player();
        const auto enemy = hovered_enemy(player);
        if (enemy || board.threat.pinned() || board.threat.showing_all()) {
            const auto cursor = board.game.cursor(player);
            auto* camera = P64::SceneManager::getCurrent().getCamera();
            const auto scale = P64::Renderer::getRenderScale();
            const auto screen_pt = camera->getScreenPos({
                world_x(cursor.x, board.content->definition.width) / scale,
                0.0F,
                world_z(cursor.y, board.content->definition.height) / scale
            });
            const int x = screen_pt.x < 160.0F ? 185 : 8;
            const bool unpin = (!enemy && !board.threat.showing_all()) || enemy == board.threat.pinned() || board.threat.showing_all();
            const int y = initiative_visible ? 188 : 211;
            ui_panel(x, y, 127, 23, 23);
            ui_button_hint(x + 8, y + 4, "R",
                board.threat.showing_all() ? "DANGER" : ui(unpin ? console::Message::unpin_threat : console::Message::pin_threat));
        }
    }
    if (battle_ui.phase == BattleUiPhase::board || combat.active) return;
    if (battle_ui.phase == BattleUiPhase::action && motion.active) return;
    rdpq_mode_push();
    rdpq_mode_begin();
        rdpq_mode_zbuf(false, false);
        rdpq_mode_combiner(RDPQ_COMBINER_FLAT);
        rdpq_mode_blender(RDPQ_BLENDER_MULTIPLY);
        rdpq_mode_fog(0);
    rdpq_mode_end();
#ifdef GRANDLEON_PYRITE_HISTORY_TRIAL
    if (battle_ui.phase == BattleUiPhase::history) {
        draw_battle_history();
        rdpq_mode_pop();
        return;
    }
#endif
    if (battle_ui.phase == BattleUiPhase::system ||
        battle_ui.phase == BattleUiPhase::help) {
        ui_panel(45, 32, 230, 194, 25);
        P64::Debug::printStart();
        if (battle_ui.phase == BattleUiPhase::help) {
            display_printf(132, 48, "%s", ui(console::Message::help));
            display_printf(63, 70, "%s", ui(console::Message::move_cursor));
            ui_button_hint(63, 88, "A", ui(console::Message::select_confirm));
            ui_button_hint(63, 106, "B", ui(console::Message::back_button));
            ui_button_hint(63, 124, "L", "NEXT ALLY / TARGET");
            ui_button_hint(63, 142, "R", "THREAT / TARGET");
            ui_button_hint(63, 160, "Z", "ACTIONS / ZOOM");
            ui_button_hint(63, 178, "C-L/R", "ORBIT   C-D TILT");
            ui_button_hint(63, 196, "START", ui(console::Message::settings));
        } else {
            const bool languages = game_languages().size() > 1U;
#ifdef GRANDLEON_PYRITE_HISTORY_TRIAL
            constexpr int row_stride = 13;
            constexpr int row_top = 59;
            constexpr int volume_top = 10;
            constexpr int volume_bottom = 12;
#else
            constexpr int row_stride = 15;
            constexpr int row_top = 62;
            constexpr int volume_top = 13;
            constexpr int volume_bottom = 16;
#endif
            const auto y = [](unsigned row) {
                return row_top + static_cast<int>(row) * row_stride;
            };
            for (unsigned row = 0U; row < system_rows(); ++row) {
                ui_focus(56, y(row) - 1, 208, row_stride, battle_ui.row == row, player_accent(battle_ui.player));
            }
            display_printf(94, 42, "%s P%u",
                ui(console::Message::settings),
                static_cast<unsigned>(battle_ui.player + 1U));
            display_printf(69, y(0), "%s %s",
                " ",
                ui(board.game.snapshot().collecting_loot ? console::Message::finish_collection : console::Message::resume));
            display_printf(69, y(1), "%s %s: %s",
                " ",
                ui(console::Message::close_view),
                ui(combat.enabled ? console::Message::on : console::Message::off));
            display_printf(69, y(2), "%s %s: %u%%",
                " ",
                ui(console::Message::music_volume), music_volume);
            display_printf(69, y(3), "%s %s",
                " ",
                ui(debug_hud ? console::Message::show_fps_on
                             : console::Message::show_fps_off));
            if (languages) {
                display_printf(69, y(4), "%s %s: %s",
                    " ",
                    ui(console::Message::language),
                    console::language_code(game_language()));
            }
            const unsigned effects_row = languages ? 5U : 4U;
            display_printf(69, y(effects_row), "%s %s: %u%%",
                " ",
                ui(console::Message::effects_volume), effects_volume);
            rdpq_mode_push();
            rdpq_mode_combiner(RDPQ_COMBINER_FLAT);
            rdpq_mode_alphacompare(0);
            rdpq_set_prim_color({39, 59, 71, 255});
            rdpq_fill_rectangle(69, y(2) + volume_top, 251, y(2) + volume_bottom);
            rdpq_fill_rectangle(69, y(effects_row) + volume_top, 251, y(effects_row) + volume_bottom);
            rdpq_set_prim_color({206, 170, 83, 255});
            rdpq_fill_rectangle(69, y(2) + volume_top, 69 + music_volume * 182 / 100, y(2) + volume_bottom);
            rdpq_fill_rectangle(69, y(effects_row) + volume_top,
                69 + effects_volume * 182 / 100, y(effects_row) + volume_bottom);
            rdpq_mode_pop();
            P64::Debug::printStart();
            const unsigned help_row = languages ? 6U : 5U;
            display_printf(69, y(help_row), "%s %s",
                " ",
                ui(console::Message::help));
#ifdef GRANDLEON_PYRITE_HISTORY_TRIAL
            display_printf(69, y(system_rows() - 3U), "  %s", ui(console::Message::history));
#endif
            display_printf(69, y(system_rows() - 2U), "  %s: %s",
                ui(console::Message::reduced_motion),
                ui(combat.reduced_motion ? console::Message::on : console::Message::off));
            display_printf(69, y(system_rows() - 1U), "  %s: %s",
                ui(console::Message::board_zoom), board_zoom_label());
            if (shell.settings_save_failed) display_printf(61, 192, "%s", ui(console::Message::retry_save));
            else display_printf(69, 192, "%s %llu", ui(console::Message::gold),
                static_cast<unsigned long long>(battle_ui.wallet));
            ui_button_hint(63, 207, "A", ui(console::Message::confirm));
            ui_button_hint(172, 207, "B", ui(console::Message::resume));
        }
        rdpq_mode_pop();
        return;
    }
    struct PanelCorner { int x; int y; };
    const bool choosing_action = battle_ui.phase == BattleUiPhase::action || battle_ui.phase == BattleUiPhase::pack;
    const ActionMenu menu = choosing_action ? action_menu() : ActionMenu{};
    constexpr int menu_width =
#ifdef GRANDLEON_WEAPON_CONDITION
        151;
#else
        127;
#endif
    const bool show_roles = battle_ui.phase == BattleUiPhase::attack_target &&
        board.game.snapshot().role_matchups.active();
#ifdef GRANDLEON_WEAPON_CONDITION
    const bool show_uses = battle_ui.phase == BattleUiPhase::attack_target &&
        (aim.attack.strike_condition.copy_id != 0 || aim.attack.counter_condition.copy_id != 0);
#else
    constexpr bool show_uses = false;
#endif
    const int menu_height = battle_ui.phase == BattleUiPhase::result
        ? 46
        : (choosing_action
            ? 35 + static_cast<int>(std::min<std::size_t>(4U, menu.count)) * 17
            : battle_ui.phase == BattleUiPhase::merchant ? 119
            : 104 + (show_roles ? 14 : 0) + (show_uses ? 14 : 0));
    const int bottom = initiative_visible ? 211 : 235;
    const std::array<PanelCorner, 4> corners{{
        {5, 12}, {315 - menu_width, 12},
        {5, bottom - menu_height}, {315 - menu_width, bottom - menu_height}}};
    unsigned best_score = ~0U;
    PanelCorner panel = corners[0];
    auto* camera = P64::SceneManager::getCurrent().getCamera();
    const auto projected = [camera](sim::Position tile) {
        const auto width = board.content->definition.width;
        const auto height = board.content->definition.height;
        const auto scale = P64::Renderer::getRenderScale();
        const auto cell = static_cast<std::size_t>(tile.y) * width + tile.x;
        const auto point = camera->getScreenPos({world_x(tile.x, width) / scale,
            walkable_surface_height(cell) / scale, world_z(tile.y, height) / scale});
        return PanelCorner{static_cast<int>(point.x), static_cast<int>(point.y)};
    };
    for (const PanelCorner corner : corners) {
        unsigned score = 0U;
        const auto overlaps = [corner, menu_height](PanelCorner point) {
            return point.x + 18 > corner.x && point.x - 18 < corner.x + menu_width &&
                point.y > corner.y && point.y - 58 < corner.y + menu_height;
        };
        for (const sim::UnitSnapshot& unit : board.game.snapshot().units) {
            if (!sim::on_board(unit) || !board_cell_visible(unit.position)) continue;
            if (overlaps(projected(unit.position))) score += unit.id == battle_ui.actor ? 20U : 4U;
        }
        if (overlaps(projected(board.game.cursor(battle_ui.player)))) score += 30U;
        if (const auto& merchant = board.content->definition.battle_merchant) {
            if (board_cell_visible({merchant->x, merchant->y}) && overlaps(projected({merchant->x, merchant->y}))) score += 35U;
        }
        if (score < best_score) { best_score = score; panel = corner; }
    }
    int slide_px = 0;
    if (!combat.reduced_motion) {
        const std::uint32_t ui_age = frame_count >= battle_ui.phase_started
            ? (frame_count - battle_ui.phase_started) : 0U;
        if (ui_age < 6U) {
            const float rem = 1.0F - static_cast<float>(ui_age) / 6.0F;
            slide_px = static_cast<int>(std::round(12.0F * rem * rem));
        }
    }
    const int menu_x = panel.x < 160 ? panel.x + slide_px : panel.x - slide_px;
    const int menu_y = panel.y;
    if (battle_ui.phase == BattleUiPhase::action)
        draw_discovery_notice(menu_x < 160 ? 139 : 8);
    ui_panel(menu_x, menu_y, menu_width, menu_height,
        battle_ui.phase == BattleUiPhase::action ? 23 : 19);
    P64::Debug::printStart();
    if (choosing_action) {
        const auto* pack_actor = find_unit(battle_ui.actor);
        if (battle_ui.phase == BattleUiPhase::pack && pack_actor != nullptr
#ifdef GRANDLEON_WEAPON_CONDITION
            && battle_ui.pack_view != PackView::weapons
#endif
        ) {
            const auto used = static_cast<unsigned long>(sim::carried_count(pack_actor->carried_inventory));
            if (pack_actor->states_carry_capacity)
                display_printf(menu_x + 10, menu_y + 10, "%s %lu/%u", ui(console::Message::pack), used, pack_actor->carry_capacity);
            else display_printf(menu_x + 10, menu_y + 10, "%s %lu", ui(console::Message::pack), used);
        } else display_printf(menu_x + 14, menu_y + 10, "%s P%u", ui(console::Message::action_heading), static_cast<unsigned>(battle_ui.player + 1U));
        ui_button_hint(menu_x + 105, menu_y + 6, "A", "", player_accent(battle_ui.player));
        const sim::UnitSnapshot* menu_actor = find_unit(battle_ui.actor);
        const std::size_t total = menu.count;
        const std::size_t selected = battle_ui.row;
        const std::size_t first = selected >= 4U ? selected - 3U : 0U;
        const std::size_t last = std::min(first + 4U, total);
        for (std::size_t row = first; row < last; ++row) {
            const int y = menu_y + 28 + static_cast<int>(row - first) * 17;
            ui_focus(menu_x + 6, y - 2, menu_width - 12, 17, selected == row, player_accent(battle_ui.player));
            const char* marker = " ";
            const ActionChoice choice = menu.choices[row];
            if (choice.kind >= ActionChoiceKind::pack) {
                if (choice.kind == ActionChoiceKind::pack_entry || choice.kind == ActionChoiceKind::pack_loot) {
                    const auto section = choice.category == grandleon::core::ContentCategory::weapon
                        ? package_format::SectionType::weapons : package_format::SectionType::items;
                    sim::ContentId equipment = choice.content;
                    if (choice.kind == ActionChoiceKind::pack_loot) {
                        for (const auto& pile : board.game.snapshot().ground_items) if (pile.id == choice.content) equipment = pile.stack.content_id;
                    }
                    const auto name = pr::content_name(board.runtime.package(), section, equipment);
                    const auto localized = pr::localized_content_name(board.runtime.package(), game_language(), section, equipment, name);
#ifdef GRANDLEON_WEAPON_CONDITION
                    if (choice.copy != 0 && choice.copy != sim::ordinary_weapon_copy) {
                        display_printf(menu_x + 14, y, "#%u %u %s %.*s", choice.number, choice.uses,
                            ui(console::Message::weapon_uses),
                            static_cast<int>(console_prefix_bytes(localized, 9U)), localized.data());
                    } else if (choice.copy == sim::ordinary_weapon_copy) {
                        display_printf(menu_x + 14, y, "%s %.*s", ui(console::Message::ordinary_weapon),
                            static_cast<int>(console_prefix_bytes(localized, 11U)), localized.data());
                    } else
#endif
                    display_printf(menu_x + 14, y, "%u %.*s", choice.quantity,
                        static_cast<int>(console_prefix_bytes(localized, 12U)), localized.data());
                } else display_printf(menu_x + 14, y, "%s", ui(choice.kind == ActionChoiceKind::pack_back && battle_ui.pack_view == PackView::loot ? console::Message::leave : pack_choice_message(choice.kind)));
#ifdef GRANDLEON_WEAPON_CONDITION
            } else if (choice.kind == ActionChoiceKind::weapon_menu) {
                display_printf(menu_x + 14, y, "%s", ui(console::Message::attack));
#endif
            } else if (choice.kind == ActionChoiceKind::attack) {
                if (choice.content == 0U) {
                    display_printf(menu_x + 14, y, "%s %s", marker, ui(console::Message::attack));
                } else {
                    const auto name = pr::content_name(board.runtime.package(),
                        package_format::SectionType::weapons, choice.content);
                    const auto localized = pr::localized_content_name(board.runtime.package(),
                        game_language(), package_format::SectionType::weapons, choice.content, name);
#ifdef GRANDLEON_WEAPON_CONDITION
                    if (choice.copy != 0 && choice.copy != sim::ordinary_weapon_copy) {
                        display_printf(menu_x + 14, y, "#%u %u %s %.*s", choice.number, choice.uses,
                            ui(console::Message::weapon_uses),
                            static_cast<int>(console_prefix_bytes(localized, 9U)), localized.data());
                    } else if (choice.copy == sim::ordinary_weapon_copy) {
                        display_printf(menu_x + 14, y, "%s %.*s", ui(console::Message::ordinary_weapon),
                            static_cast<int>(console_prefix_bytes(localized, 11U)), localized.data());
                    } else
#endif
                    display_printf(menu_x + 14, y, "%s %.*s", marker,
                        static_cast<int>(console_prefix_bytes(localized, 14U)), localized.data());
                }
            } else if (choice.kind == ActionChoiceKind::ability &&
                       menu_actor != nullptr) {
                const std::string_view name = pr::content_name(
                    board.runtime.package(),
                    package_format::SectionType::abilities, choice.content
                );
                const std::string_view localized_name =
                    pr::localized_content_name(
                        board.runtime.package(), game_language(),
                        package_format::SectionType::abilities, choice.content,
                        name
                    );
                display_printf(
                    menu_x + 14, y, "%s %.*s", marker,
                    static_cast<int>(console_prefix_bytes(localized_name, 14U)), localized_name.data()
                );
            } else if (choice.kind == ActionChoiceKind::item) {
                const std::string_view name = pr::content_name(
                    board.runtime.package(),
                    package_format::SectionType::items, choice.content
                );
                const std::string_view localized_name =
                    pr::localized_content_name(
                        board.runtime.package(), game_language(),
                        package_format::SectionType::items, choice.content, name
                    );
                display_printf(
                    menu_x + 14, y, "%s %.*s", marker,
                    static_cast<int>(console_prefix_bytes(localized_name, 14U)), localized_name.data()
                );
            } else if (choice.kind == ActionChoiceKind::talk) {
                display_printf(
                    menu_x + 14, y, "%s %s", marker, ui(console::Message::talk)
                );
            } else if (choice.kind == ActionChoiceKind::merchant) {
                display_printf(menu_x + 14, y, "%s", ui(console::Message::shop));
            } else if (choice.kind == ActionChoiceKind::wait) {
                display_printf(
                    menu_x + 14, y, "%s %s", marker, ui(console::Message::wait)
                );
            } else {
                const bool can_undo = board.game.snapshot().undo_move_unit == battle_ui.actor;
                display_printf(
                    menu_x + 14, y, "%s %s", marker,
                    can_undo ? "UNDO MOVE" : ui(console::Message::cancel)
                );
            }
        }
        rdpq_mode_pop();
        return;
    }
    const auto* actor = aim.actor;
    const auto* target = aim.target;
    if (battle_ui.phase == BattleUiPhase::merchant) {
        if (const auto merchant = board.durable_battle->merchant_status()) {
            const auto& package = board.runtime.package();
            const auto section = package_format::SectionType::items;
            const auto original = pr::content_name(package, section, merchant->offer.item_id);
            const auto name = pr::localized_content_name(package, game_language(), section, merchant->offer.item_id, original);
            display_printf(menu_x + 10, menu_y + 8, "P%u", static_cast<unsigned>(battle_ui.player + 1U));
            display_glyphs(menu_x + 33, menu_y + 8, battle_ui.merchant_buyer.data());
            display_printf(menu_x + 10, menu_y + 23, "%.*s",
                static_cast<int>(console_prefix_bytes(name, 16U)), name.data());
            display_printf(menu_x + 10, menu_y + 38, "%s %lu", ui(console::Message::price), static_cast<unsigned long>(merchant->offer.price));
            display_printf(menu_x + 10, menu_y + 52, "%s %lu", ui(console::Message::gold), static_cast<unsigned long>(merchant->gold));
            if (merchant->remaining == 0U)
                display_printf(menu_x + 10, menu_y + 66, "%s", ui(console::Message::sold_out));
            else
                display_printf(menu_x + 10, menu_y + 66, "%s %u", ui(console::Message::stock), merchant->remaining);
            if (merchant->remaining != 0U && merchant->gold >= merchant->offer.price)
                ui_button_hint(menu_x + 10, menu_y + 82, "A", ui(console::Message::buy_one), player_accent(battle_ui.player));
            else if (merchant->remaining != 0U)
                display_printf(menu_x + 10, menu_y + 83, "%s", ui(console::Message::insufficient_gold));
            ui_button_hint(menu_x + 10, menu_y + 99, "B", ui(console::Message::back_button));
        }
    } else if (battle_ui.phase == BattleUiPhase::attack_target && actor != nullptr) {
        const auto& forecast = aim.attack;
        display_printf(
            menu_x + 12, menu_y + 5, "%s", ui(console::Message::attack_target)
        );
        if (forecast) {
            display_printf(menu_x + 14, menu_y + 22, "HP %d > %d", target->health, forecast.target_health_after);
            ui_health_meter(menu_x + 14, menu_y + 37, menu_width - 28,
                target->health, target->maximum_health, forecast.target_health_after);
            display_printf(
                menu_x + 14, menu_y + 44, "%d%%  %s %d", forecast.hit_chance,
                ui(console::Message::hit),
                forecast.damage
            );
            if (forecast.counter) {
                display_printf(
                    menu_x + 14, menu_y + 58, "%s %d", ui(console::Message::counter),
                    forecast.counter_damage
                );
            } else {
                display_printf(
                    menu_x + 14, menu_y + 58, "%s", ui(console::Message::no_counter)
                );
            }
            int button_y = menu_y + 72;
#ifdef GRANDLEON_WEAPON_CONDITION
            if (show_uses) {
                if (forecast.strike_condition.copy_id != 0 && forecast.counter_condition.copy_id != 0)
                    display_printf(menu_x + 14, button_y, "%s %u / %u", ui(console::Message::weapon_uses),
                        forecast.strike_condition.uses, forecast.counter_condition.uses);
                else if (forecast.strike_condition.copy_id != 0)
                    display_printf(menu_x + 14, button_y, "%s %u", ui(console::Message::weapon_uses),
                        forecast.strike_condition.uses);
                else
                    display_printf(menu_x + 14, button_y, "%s %s %u", ui(console::Message::counter_short), ui(console::Message::weapon_uses),
                        forecast.counter_condition.uses);
                button_y += 14;
            }
#endif
            if (forecast.role_damage != 0) {
                if (forecast.counter_role_damage != 0) {
                    display_printf(menu_x + 14, button_y, "%s %+d / %+d", ui(console::Message::role_modifier),
                        forecast.role_damage, forecast.counter_role_damage);
                } else {
                    display_printf(menu_x + 14, button_y, "%s %+d", ui(console::Message::role_modifier),
                        forecast.role_damage);
                }
                button_y += 14;
            }
            ui_button_hint(menu_x + 14, button_y, "A", ui(console::Message::confirm), player_accent(battle_ui.player));
            ui_button_hint(menu_x + 14, button_y + 15, "B", ui(console::Message::back_button));
        } else {
            display_printf(
                menu_x + 14, menu_y + 40, "%s", command_error_label(forecast.error)
            );
        }
    } else if (battle_ui.phase == BattleUiPhase::ability_target &&
               actor != nullptr) {
        const auto& forecast = aim.ability;
        display_printf(
            menu_x + 14, menu_y + 5, "%s", ui(console::Message::ability_target)
        );
        if (forecast) {
            if ((!forecast.covered || forecast.spared) && !board.area_targets.empty()) {
                display_printf(menu_x + 14, menu_y + 34, "%s %u", ui(console::Message::affected_units),
                    static_cast<unsigned>(board.area_targets.size()));
            } else if (!forecast.covered) {
                display_printf(
                    menu_x + 14, menu_y + 34, "%s", ui(console::Message::clear_ground)
                );
            } else if (forecast.spared) {
                display_printf(
                    menu_x + 14, menu_y + 34, "%s", ui(console::Message::target_safe)
                );
            } else {
                display_printf(menu_x + 14, menu_y + 22, "HP %d > %d",
                    target->health, forecast.target_health_after);
                ui_health_meter(menu_x + 14, menu_y + 37, menu_width - 28,
                    target->health, target->maximum_health, forecast.target_health_after);
                if (forecast.kind == sim::AbilityKind::restore) {
                    display_printf(menu_x + 14, menu_y + 46, "%s +%d",
                        ui(console::Message::mend), forecast.restored);
                } else {
                    display_printf(menu_x + 14, menu_y + 46, "%d%%  %s %d", forecast.hit_chance,
                        ui(console::Message::cast), forecast.damage);
                }
            }
            ui_button_hint(menu_x + 14, menu_y + 68, "A", ui(console::Message::confirm), player_accent(battle_ui.player));
            ui_button_hint(menu_x + 14, menu_y + 84, "B", ui(console::Message::back_button));
        } else {
            display_printf(
                menu_x + 14, menu_y + 40, "%s", command_error_label(forecast.error)
            );
        }
    } else if (battle_ui.phase == BattleUiPhase::talk_target &&
               actor != nullptr) {
        sim::TalkForecast forecast;
        if (target != nullptr) {
            forecast = sim::forecast_talk(
                board.game.snapshot(), actor->id, target->id
            );
        } else {
            forecast.error = sim::CommandError::unknown_target;
        }
        display_printf(
            menu_x + 14, menu_y + 5, "%s", ui(console::Message::talk_to_whom)
        );
        if (forecast) {
            display_printf(
                menu_x + 14, menu_y + 36, "%s", ui(console::Message::confirm)
            );
            ui_button_hint(menu_x + 14, menu_y + 68, "A", ui(console::Message::confirm), player_accent(battle_ui.player));
            ui_button_hint(menu_x + 14, menu_y + 84, "B", ui(console::Message::back_button));
        } else {
            display_printf(
                menu_x + 14, menu_y + 40, "%s", command_error_label(forecast.error)
            );
        }
    } else if (battle_ui.phase == BattleUiPhase::result) {
        const color_t stripe = battle_ui.result_error != sim::CommandError::none
            ? color_t{224, 82, 74, 255}
            : (battle_ui.result_restored
                ? color_t{112, 232, 148, 255}
                : (battle_ui.result_command == sim::CommandType::wait ||
                   battle_ui.result_command == sim::CommandType::talk
                    ? color_t{98, 178, 224, 255}
                    : (battle_ui.result_missed ? color_t{174, 188, 206, 255}
                                               : color_t{236, 188, 86, 255})));
        ui_flat();
        ui_rectangle(menu_x + 2, menu_y + 2, 3, menu_height - 4, stripe);
        P64::Debug::printStart();
        display_printf(
            menu_x + 12, menu_y + 5, "%s", ui(console::Message::result)
        );
        if (battle_ui.result_error != sim::CommandError::none) {
            display_printf(
                menu_x + 12, menu_y + 25, "%s",
                command_error_label(battle_ui.result_error)
            );
        } else if (battle_ui.result_command == sim::CommandType::receive_purchase) {
            display_printf(menu_x + 12, menu_y + 25, "%s", ui(console::Message::purchase_complete));
        } else if (battle_ui.result_command == sim::CommandType::wait ||
                   battle_ui.result_command == sim::CommandType::talk) {
            display_printf(
                menu_x + 12, menu_y + 25, "%s", ui(console::Message::turn_complete)
            );
        } else if (battle_ui.result_missed) {
            display_printf(
                menu_x + 12, menu_y + 25, "%s", ui(console::Message::miss)
            );
        } else if (battle_ui.result_restored) {
            display_printf(
                menu_x + 12, menu_y + 25, "%s %d", ui(console::Message::mended),
                battle_ui.result_amount
            );
        } else {
            display_printf(
                menu_x + 12, menu_y + 25, "%s %d", ui(console::Message::hit),
                battle_ui.result_amount
            );
        }
    }
    rdpq_mode_pop();
}

void draw_wrapped_story(std::string_view utf8, int top) {
    const std::string glyphs = console_latin1(utf8);
    const std::string_view text = glyphs;
    constexpr std::size_t width = 27U;
    std::size_t start = std::min(shell.story_text_offset, text.size());
    int line = 0;
    while (start < text.size() && line < 5) {
        std::size_t end = std::min(start + width, text.size());
        if (end < text.size()) {
            const std::size_t space = text.rfind(' ', end);
            if (space != std::string_view::npos && space > start) end = space;
        }
        display_glyphs(102, top + line * 16, text.substr(start, end - start));
        start = end;
        while (start < text.size() && text[start] == ' ') ++start;
        ++line;
    }
    shell.story_text_next = start;
    shell.story_text_more = start < text.size();
}

std::vector<client::RosterEntry> localized_campaign_roster() {
    if (!board.campaign.has_value()) return {};
    client::CompanyManagement company = board.campaign->management();
    if (company.error != client::CampaignSessionError::none) return {};
    for (client::RosterEntry& member : company.roster) {
        if (member.has_player_name) continue;
        const std::string_view authored = member.authored_name.empty()
            ? std::string_view(member.name)
            : std::string_view(member.authored_name);
        const std::string_view localized =
            pr::localized_campaign_member_name(
                board.runtime.package(), game_language(),
                grandleon_project_campaign_id,
                member.placement_source_key, authored
            );
        member.name.assign(localized.data(), localized.size());
    }
    return company.roster;
}

void draw_name_editor() {
    if (!shell.name_editor.has_value()) return;
    const client::ConsoleNameEditor& editor = *shell.name_editor;
    display_printf(
        42, 84, "%s", ui(console::Message::character_name)
    );
    display_printf(
        42, 101, "%s  %s",
        editor.name().empty() ? "_" : editor.c_str(),
        editor.invalid() ? ui(console::Message::required) : ""
    );
    for (int row = 0; row < client::ConsoleNameEditor::rows; ++row) {
        for (int column = 0;
             column < client::ConsoleNameEditor::columns(row); ++column) {
            const client::ConsoleNameKey key =
                client::ConsoleNameEditor::key(row, column);
            const bool selected = row == editor.row() &&
                                  column == editor.column();
            int x = 27 + column * 30;
            if (row == 4 && column >= 2) x = column == 2 ? 87 : 151;
            display_printf(
                x, 119 + row * 15, "%s%s%s",
                selected ? "[" : " ", key.label,
                selected ? "]" : " "
            );
        }
    }
    ui_button_hint(31, 192, "A", ui(console::Message::type_name));
    ui_button_hint(173, 192, "B", ui(console::Message::erase));
    ui_button_hint(31, 208, "C-UP", ui(console::Message::keep));
    ui_button_hint(173, 208, "START", ui(console::Message::save_action));
}

void draw_brand_mark(int x, int y) {
    rdpq_mode_push();
    rdpq_mode_combiner(RDPQ_COMBINER_FLAT);
    rdpq_mode_alphacompare(0);
    for (const grandleon_logo_rect& rect : grandleon_logo_rects) {
        rdpq_set_prim_color({rect.r, rect.g, rect.b, 255});
        rdpq_fill_rectangle(x + rect.x, y + rect.y,
            x + rect.x + rect.width, y + rect.y + rect.height);
    }
    rdpq_mode_pop();
    P64::Debug::printStart();
}

void draw_volume_slider(int x, int y, unsigned volume, int width = 180) {
    rdpq_mode_push();
    rdpq_mode_combiner(RDPQ_COMBINER_FLAT);
    rdpq_mode_alphacompare(0);
    rdpq_set_prim_color({39, 59, 71, 255});
    rdpq_fill_rectangle(x, y, x + width, y + 3);
    rdpq_set_prim_color({206, 170, 83, 255});
    rdpq_fill_rectangle(x, y, x + static_cast<int>(volume) * width / 100, y + 3);
    rdpq_mode_pop();
    P64::Debug::printStart();
}

void draw_title_backdrop_layer(bool dim_for_subscreen) {
    const char* title_bg = resolved_title_backdrop_path();
    const char* target_bg = title_bg != nullptr
        ? title_bg
        : board.stage_combat_backdrop_path;
    if (target_bg != nullptr && board.combat_backdrop_path != target_bg) {
        load_combat_backdrop(target_bg);
    }
    if (board.combat_backdrop != nullptr) {
        rdpq_mode_begin();
            rdpq_mode_zbuf(false, false);
            rdpq_mode_dithering(DITHER_SQUARE_SQUARE);
            rdpq_mode_combiner(RDPQ_COMBINER_TEX);
            rdpq_mode_alphacompare(1);
            rdpq_mode_blender(0);
            rdpq_mode_fog(0);
        rdpq_mode_end();
        rdpq_blitparms_t params{};
        params.filtering = false;
        rdpq_sprite_blit(board.combat_backdrop, 0.0F, 0.0F, &params);
    }
    const auto& pal = grandleon_title_palette;
    ui_flat();
    // Atmospheric wash + top/bottom dark framing vignette
    ui_rectangle(0, 0, 320, 240, {pal.wash[0], pal.wash[1], pal.wash[2], dim_for_subscreen ? std::uint8_t{155} : std::uint8_t{72}});
    ui_rectangle(0, 0, 320, 86, {pal.panel_bottom[0], pal.panel_bottom[1], pal.panel_bottom[2], dim_for_subscreen ? std::uint8_t{95} : std::uint8_t{118}});
    ui_rectangle(0, 198, 320, 42, {pal.panel_bottom[0], pal.panel_bottom[1], pal.panel_bottom[2], dim_for_subscreen ? std::uint8_t{95} : std::uint8_t{128}});
    // Gently drifting warm-golden ambient light motes over the title artwork.
    if (!combat.reduced_motion) {
        const std::uint32_t t = frame_count / 2U;
        for (unsigned i = 0; i < 18U; ++i) {
            const int x = static_cast<int>((i * 29U + (t / (2U + (i & 1U)))) % 320U);
            const int drift = view::ambient_wave_q12(t, i * 19U) * 8 / 4096;
            const int y = static_cast<int>((240U - ((t / 2U + i * 23U) % 240U)) % 240U) + drift;
            const int pulse = view::ambient_wave_q12(t * 2U, i * 31U);
            const std::uint8_t a = static_cast<std::uint8_t>(std::clamp(110 + pulse * 95 / 4096, 35, 220));
            const int sz = (i & 3U) == 0U ? 3 : 2;
            if (y >= 0 && y + sz < 240) {
                ui_rectangle(x, y, sz, sz, {pal.accent[0], pal.accent[1], pal.accent[2], a});
            }
        }
    }
}

void draw_title_shell() {
    rdpq_mode_push();
    draw_title_backdrop_layer(false);
    const auto& pal = grandleon_title_palette;
    const color_t accent{pal.accent[0], pal.accent[1], pal.accent[2], 255};
    const color_t border{pal.panel_border[0], pal.panel_border[1], pal.panel_border[2], 255};
    const color_t sub_col{pal.subtitle[0], pal.subtitle[1], pal.subtitle[2], 255};
    const std::string_view title = pr::localized_project_title(
        board.runtime.package(), game_language(), grandleon_project_title);
    const bool use_baked_logo = board.title_logo != nullptr && title == grandleon_project_title;
    if (use_baked_logo) {
        rdpq_mode_begin();
            rdpq_mode_zbuf(false, false);
            rdpq_mode_dithering(DITHER_SQUARE_NONE);
            rdpq_mode_combiner(RDPQ_COMBINER_TEX);
            rdpq_mode_alphacompare(1);
            rdpq_mode_blender(0);
            rdpq_mode_fog(0);
        rdpq_mode_end();
        rdpq_blitparms_t logo_parms{};
        logo_parms.filtering = false;
        rdpq_sprite_blit(board.title_logo, 32.0F, 12.0F, &logo_parms);
    } else {
        ui_panel(20, 12, 280, 62);
        const std::string name = console_latin1(title);
        const int scale = name.size() <= 18U ? 2 : 1;
        const std::string shown = name.substr(0U, scale == 2 ? 18U : 38U);
        const int tx = std::max(26, 160 - static_cast<int>(shown.size()) * (scale == 2 ? 6 : 3));
        display_glyphs(tx, scale == 2 ? 24 : 32, shown, {pal.text_ivory[0], pal.text_ivory[1], pal.text_ivory[2], 255}, scale);
        ui_flat();
        ui_rectangle(44, 56, 232, 1, accent);
    }
    // Subtitle / mode tagline centered cleanly beneath the title lockup
    const std::string subtitle = grandleon_title_subtitle[0] != '\0'
        ? console_latin1(grandleon_title_subtitle)
        : (std::string(console_latin1(ui(console::Message::players))) + "  " +
            (shell.allow_one && shell.allow_two ? "1P / 2P" : (shell.allow_one ? "1P" : "2P")));
    const std::string sub_fit = subtitle.substr(0U, 46U);
    const int sub_x = std::max(12, 160 - static_cast<int>(sub_fit.size()) * 3);
    display_glyphs(sub_x, 80, sub_fit, sub_col, 1);

    // Sleek centered RPG menu card styled with authored title palette
    const bool languages = game_languages().size() > 1U;
    const unsigned settings_row = languages ? 3U : 2U;
    const int menu_x = 84;
    const int menu_y = 98;
    const int menu_w = 152;
    const int menu_h = languages ? 116 : 96;
    ui_flat();
    ui_rectangle(menu_x + 2, menu_y + 3, menu_w, menu_h, {2, 6, 12, 185});
    ui_rectangle(menu_x - 1, menu_y - 1, menu_w + 2, menu_h + 2, {10, 14, 22, 235});
    ui_rectangle(menu_x, menu_y, menu_w, menu_h, border);
    ui_gradient_rect(menu_x + 1, menu_y + 1, menu_w - 2, menu_h - 2,
        {pal.panel_top[0], pal.panel_top[1], pal.panel_top[2], 236},
        {pal.panel_bottom[0], pal.panel_bottom[1], pal.panel_bottom[2], 244});
    ui_flat();
    for (int side = 0; side < 2; ++side) {
        const int edge = side == 0 ? menu_x + 3 : menu_x + menu_w - 10;
        const int post = side == 0 ? edge : edge + 6;
        ui_rectangle(edge, menu_y + 3, 7, 1, accent);
        ui_rectangle(post, menu_y + 3, 1, 7, accent);
        ui_rectangle(edge, menu_y + menu_h - 4, 7, 1, accent);
        ui_rectangle(post, menu_y + menu_h - 10, 1, 7, accent);
    }
    for (unsigned row = 0; row <= settings_row; ++row) {
        const int y = menu_y + 8 + static_cast<int>(row) * 22;
        ui_focus(menu_x + 7, y, menu_w - 14, 20, shell.title_row == row, accent);
        if (row == 2U && languages) {
            display_printf(menu_x + 26, y + 4, "%s: %s", ui(console::Message::language),
                console::language_code(game_language()));
        } else {
            const console::Message label = row == 0U ? console::Message::begin
                : (row == 1U ? console::Message::help : console::Message::settings);
            display_printf(menu_x + 26, y + 4, "%s", ui(label));
        }
    }
    const int hint_width = 19 + static_cast<int>(console_latin1(ui(console::Message::confirm)).size()) * 6;
    ui_button_hint(menu_x + (menu_w - hint_width) / 2, menu_y + menu_h - 19, "A", ui(console::Message::confirm));

    // Bottom credit / footer line
    const std::string credit = grandleon_title_credit[0] != '\0'
        ? console_latin1(grandleon_title_credit).substr(0U, 48U)
        : std::string("POWERED BY GRANDLEON");
    const int cred_x = std::max(10, 160 - static_cast<int>(credit.size()) * 3);
    display_glyphs(cred_x, 224, credit, sub_col, 1);
    rdpq_mode_pop();
}

std::uint8_t requested_dialogue_backdrop() {
    if (shell.phase == ShellPhase::story) return shell.story.backdrop;
    return shell.phase == ShellPhase::battle && battle_moment.active
        ? battle_moment.dialogue.backdrop : 0U;
}

// Reuse the permanently reserved 320x240 CI8 combat backdrop buffer for story
// and battle-moment plates (never active simultaneously), quadrupling story art
// resolution while freeing ~20 KiB of base RDRAM.
void update_dialogue_plate() {
    const auto backdrop = requested_dialogue_backdrop();
    if (board.loaded_dialogue_backdrop == backdrop) return;
    board.loaded_dialogue_backdrop = backdrop;
    if (const auto* path = resolved_dialogue_plate_path(backdrop)) {
        load_combat_backdrop(path);
        board.dialogue_plate = board.combat_backdrop;
        return;
    }
    board.dialogue_plate = nullptr;
    if (board.stage_combat_backdrop_path && board.combat_backdrop_path != board.stage_combat_backdrop_path) {
        load_combat_backdrop(board.stage_combat_backdrop_path);
    }
}

sprite_t* current_dialogue_plate() {
    return board.loaded_dialogue_backdrop == requested_dialogue_backdrop() ? board.dialogue_plate : nullptr;
}

void draw_dialogue_plate(sprite_t* plate) {
    rdpq_mode_push();
    rdpq_mode_begin();
        rdpq_mode_zbuf(false, false);
        rdpq_mode_filter(FILTER_BILINEAR);
        rdpq_mode_dithering(DITHER_SQUARE_NONE);
        rdpq_mode_combiner(RDPQ_COMBINER_TEX);
        rdpq_mode_alphacompare(1);
        rdpq_mode_blender(0);
        rdpq_mode_fog(0);
    rdpq_mode_end();
    rdpq_blitparms_t params{};
    const float sx = plate && plate->width > 0 ? 320.0F / static_cast<float>(plate->width) : 1.0F;
    const float sy = plate && plate->height > 0 ? 240.0F / static_cast<float>(plate->height) : 1.0F;
    params.scale_x = sx;
    params.scale_y = sy;
    params.filtering = (sx > 1.01F || sy > 1.01F);
    rdpq_sprite_blit(plate, 0.0F, 0.0F, &params);
    rdpq_mode_pop();
}

std::string_view shop_equipment_name(const pr::ShopOffer& offer) {
    const auto section = offer.category == grandleon::core::ContentCategory::weapon
        ? package_format::SectionType::weapons : package_format::SectionType::items;
    const auto name = pr::content_name(board.runtime.package(), section, offer.content_id);
    return pr::localized_content_name(board.runtime.package(), game_language(), section, offer.content_id, name);
}

std::string_view shop_member_name(const client::RosterEntry& member) {
    if (member.has_player_name) return member.name;
    const auto authored = member.authored_name.empty() ? std::string_view(member.name) : std::string_view(member.authored_name);
    return pr::localized_campaign_member_name(board.runtime.package(), game_language(),
        grandleon_project_campaign_id, member.placement_source_key, authored);
}

std::uint32_t shop_carried_count(const client::RosterEntry& member) {
    std::uint32_t count = 0U;
    for (const auto& stack : member.carried) {
        if (stack.item.category == grandleon::core::ContentCategory::weapon ||
            stack.item.category == grandleon::core::ContentCategory::item) count += stack.quantity;
    }
    return count;
}

console::Message shop_error_message(client::ManagementError error) {
    return error == client::ManagementError::inventory_full ? console::Message::pack_full
        : error == client::ManagementError::sold_out ? console::Message::sold_out
        : error == client::ManagementError::insufficient_gold ? console::Message::insufficient_gold
        : console::Message::shop_unavailable;
}

void draw_shop_error(int x, int y, int columns, client::ManagementError error) {
    std::string_view message = ui(shop_error_message(error));
    auto first = console_prefix_bytes(message, static_cast<unsigned>(columns));
    if (first < message.size()) {
        const auto space = message.rfind(' ', first);
        if (space != std::string_view::npos && space > 0U) first = space;
    }
    display_printf(x, y, "%.*s", static_cast<int>(first), message.data());
    message.remove_prefix(first);
    while (!message.empty() && message.front() == ' ') message.remove_prefix(1U);
    if (!message.empty()) display_printf(x, y + 12, "%.*s",
        static_cast<int>(console_prefix_bytes(message, static_cast<unsigned>(columns))), message.data());
}

void draw_shop() {
    rdpq_mode_push();
    rdpq_mode_begin();
    rdpq_mode_zbuf(false, false);
    rdpq_mode_combiner(RDPQ_COMBINER_FLAT);
    rdpq_mode_blender(0);
    rdpq_mode_fog(0);
    rdpq_mode_end();
    rdpq_set_prim_color({8, 16, 27, 255});
    rdpq_fill_rectangle(0, 0, 320, 240);
    ui_panel(4, 4, 312, 104, 23);
    P64::Debug::printStart();
    display_printf(12, 12, "%s", ui(console::Message::shop));
    display_printf(184, 12, "%s %lu", ui(console::Message::gold), static_cast<unsigned long>(shell.shop.gold));
    display_printf(42, 32, "* %s", ui(console::Message::unlimited_stock));
    display_printf(200, 32, "%s", ui(console::Message::price));
    display_printf(256, 32, "%s", ui(console::Message::stock));
    const auto* focused = shell.shop_ui.offer(shell.shop, shell.shop_focus_player);
    std::size_t selected = 0U;
    for (std::size_t index = 0; index < shell.shop.shop_offers.size(); ++index) {
        if (focused && shell.shop.shop_offers[index].offer.id == focused->offer.id) selected = index;
    }
    if (selected < shell.shop_catalog_top) shell.shop_catalog_top = selected;
    if (selected >= shell.shop_catalog_top + 4U) shell.shop_catalog_top = selected - 3U;
    for (std::size_t index = shell.shop_catalog_top;
         index < std::min(shell.shop.shop_offers.size(), shell.shop_catalog_top + 4U); ++index) {
        const auto& stock = shell.shop.shop_offers[index];
        const int y = 46 + static_cast<int>(index - shell.shop_catalog_top) * 14;
        bool selected_by_either = false;
        for (unsigned player = 0; player < shell.shop_ui.players(); ++player) {
            if (shell.shop_ui.state(player).offer == stock.offer.id) selected_by_either = true;
        }
        ui_focus(38, y - 2, 272, 14, selected_by_either, player_accent(shell.shop_focus_player));
        for (unsigned player = 0; player < shell.shop_ui.players(); ++player) {
            if (shell.shop_ui.state(player).offer != stock.offer.id) continue;
            rdpq_mode_push();
            rdpq_mode_combiner(RDPQ_COMBINER_FLAT);
            rdpq_set_prim_color(player_accent(player));
            rdpq_fill_rectangle(10 + static_cast<int>(player) * 14, y - 1, 21 + static_cast<int>(player) * 14, y + 10);
            rdpq_mode_pop();
            P64::Debug::printStart();
            display_printf(11 + static_cast<int>(player) * 14, y, "%u", player + 1U);
        }
        const auto name = shop_equipment_name(stock.offer);
        display_printf(42, y, "%.*s", static_cast<int>(console_prefix_bytes(name, 18U)), name.data());
        display_printf(200, y, "%uG", stock.offer.price);
        if (stock.limited) display_printf(256, y, "x%lu", static_cast<unsigned long>(stock.remaining));
        else display_printf(256, y, "*");
    }
    for (unsigned player = 0; player < shell.shop_ui.players(); ++player) {
        const int x = shell.shop_ui.players() == 1U ? 8 : 8 + static_cast<int>(player) * 156;
        const int width = shell.shop_ui.players() == 1U ? 304 : 148;
        const int columns = (width - 16) / 8;
        const auto& state = shell.shop_ui.state(player);
        const auto* hero = shell.shop_ui.member(shell.shop, player);
        const auto* stock = shell.shop_ui.offer(shell.shop, player);
        ui_panel(x, 112, width, 96, 19);
        rdpq_mode_push();
        rdpq_mode_combiner(RDPQ_COMBINER_FLAT);
        rdpq_set_prim_color(player_accent(player));
        rdpq_fill_rectangle(x + 8, 131, x + width - 8, 133);
        rdpq_mode_pop();
        P64::Debug::printStart();
        const auto name = hero ? shop_member_name(*hero) : std::string_view{""};
        display_printf(x + 8, 120, "P%u %.*s", player + 1U,
            static_cast<int>(console_prefix_bytes(name, static_cast<unsigned>(columns - 3))), name.data());
        if (hero) {
            if (hero->states_carry_capacity) display_printf(x + 8, 138, "%s %lu/%u", ui(console::Message::pack),
                static_cast<unsigned long>(shop_carried_count(*hero)), hero->carry_capacity);
            else display_printf(x + 8, 138, "%s %lu", ui(console::Message::pack), static_cast<unsigned long>(shop_carried_count(*hero)));
            if (std::find(shell.shop.fielded.begin(), shell.shop.fielded.end(), hero->member) == shell.shop.fielded.end()) {
                display_printf(x + 80, 138, "%s", ui(console::Message::shop_reserve));
            }
        } else display_printf(x + 8, 150, "%s", ui(console::Message::shop_no_heroes));
        if (stock && hero) {
            const auto equipment = shop_equipment_name(stock->offer);
            display_printf(x + 8, 150, "%.*s", static_cast<int>(console_prefix_bytes(equipment, static_cast<unsigned>(columns))), equipment.data());
            if (stock->limited) display_printf(x + 8, 164, "%uG  x%lu", stock->offer.price, static_cast<unsigned long>(stock->remaining));
            else display_printf(x + 8, 164, "%uG  *", stock->offer.price);
        }
        if (state.error != client::ManagementError::none) draw_shop_error(x + 8, 180, columns, state.error);
        else if (state.ready) {
            display_printf(x + 8, 180, "%s", ui(console::Message::ready));
            if (hero) ui_button_hint(x + 8, 194, "START", ui(console::Message::shop_edit));
        } else if (state.confirming) {
            const int half = (width - 16) / 2;
            ui_focus(x + 6, 178, half, 14, state.buy_selected, player_accent(player));
            ui_focus(x + 8 + half, 178, half, 14, !state.buy_selected, player_accent(player));
            display_printf(x + 8, 180, "%s", ui(console::Message::shop_buy));
            display_printf(x + 10 + half, 180, "%s", ui(console::Message::back_button));
            ui_button_hint(x + 8, 194, "A", ui(console::Message::confirm));
        } else {
            ui_button_hint(x + 8, 178, "A", ui(console::Message::shop_buy));
            ui_button_hint(x + 8, 194, "START", ui(console::Message::ready));
        }
    }
    display_printf(12, 212, "%s", ui(console::Message::shop_navigation));
    ui_button_hint(12, 224, "A", ui(console::Message::select));
    ui_button_hint(110, 224, "B", ui(console::Message::back_button));
    ui_button_hint(203, 224, "START", ui(console::Message::ready));
    rdpq_mode_pop();
}

void draw_shell() {
    const std::uint8_t backdrop = shell.phase == ShellPhase::story ? shell.story.backdrop : 0U;
    auto* plate = current_dialogue_plate();
    const bool stars = !plate && backdrop == GRANDLEON_STAR_FIELD_ID;
    const bool framed_story = (plate || stars) && shell.phase == ShellPhase::story;
    if (shell.phase == ShellPhase::shop) { draw_shop(); return; }
    if (shell.phase == ShellPhase::title) { draw_title_shell(); return; }
    rdpq_mode_push();
    rdpq_mode_begin();
        rdpq_mode_zbuf(false, false);
        rdpq_mode_combiner(RDPQ_COMBINER_FLAT);
        rdpq_mode_blender(0);
        rdpq_mode_fog(0);
    rdpq_mode_end();
    if (plate) {
        draw_dialogue_plate(plate);
    } else if (shell.phase == ShellPhase::settings || shell.phase == ShellPhase::help ||
               shell.phase == ShellPhase::players || shell.phase == ShellPhase::save) {
        draw_title_backdrop_layer(true);
    } else {
        constexpr std::array<color_t, 8> colours{{
            {8, 16, 27, 255}, {39, 21, 17, 255}, {12, 26, 48, 255}, {13, 45, 30, 255},
            {43, 22, 38, 255}, {10, 42, 52, 255}, {20, 17, 46, 255}, {29, 19, 43, 255}
        }};
        rdpq_set_prim_color(colours[backdrop < colours.size() ? backdrop : 0]);
        rdpq_fill_rectangle(0, 0, 320, 240);
        if (stars) {
            for (unsigned index = 0; index < GRANDLEON_STORY_STAR_COUNT; ++index) {
                const auto star = grandleon_story_star_at(index);
                rdpq_set_prim_color({star.red, star.green, star.blue, 255});
                rdpq_fill_rectangle(star.x, star.y, star.x + star.size, star.y + star.size);
            }
        }
    }
    if (framed_story) {
        ui_panel(15, 102, 290, 130);
        P64::Debug::printStart();
    } else {
        ui_panel(18, 24, 284, 192, 37);
        P64::Debug::printStart();
        const std::string_view project_title = pr::localized_project_title(
            board.runtime.package(), game_language(), grandleon_project_title
        );
        display_printf(
            43, 38, "%.*s",
            static_cast<int>(console_prefix_bytes(project_title, 29U)),
            project_title.data()
        );
    }
    switch (shell.phase) {
        case ShellPhase::title:
            break;
        case ShellPhase::settings:
            ui_focus(54, 88, 212, 27, shell.audio_row == 0U);
            ui_focus(54, 117, 212, 27, shell.audio_row == 1U);
            display_printf(91, 76, "%s", ui(console::Message::settings));
            display_printf(65, 92, "%s %s: %u%%", " ",
                ui(console::Message::music_volume), music_volume);
            display_printf(65, 121, "%s %s: %u%%", " ",
                ui(console::Message::effects_volume), effects_volume);
            draw_volume_slider(65, 107, music_volume);
            draw_volume_slider(65, 136, effects_volume);
            if (title_zoom_row() == 3U) {
                ui_focus(54, 145, 212, 19, shell.audio_row == 2U);
                display_printf(65, 149, "%s %s: %s", " ",
                    ui(console::Message::language), console::language_code(game_language()));
            }
            ui_focus(54, 166, 212, 20, shell.audio_row == title_zoom_row());
            display_printf(65, 170, "  %s: %s", ui(console::Message::board_zoom), board_zoom_label());
            if (shell.settings_save_failed) display_printf(56, 188, "%s", ui(console::Message::retry_save));
            ui_button_hint(65, shell.settings_save_failed ? 200 : 194, "B", ui(console::Message::back_button));
            break;
        case ShellPhase::help:
            display_printf(119, 86, "%s", ui(console::Message::help));
            ui_button_hint(44, 108, "D-PAD", ui(console::Message::move_cursor));
            ui_button_hint(44, 128, "A", ui(console::Message::select_confirm));
            ui_button_hint(44, 148, "Z", ui(console::Message::action_heading));
            ui_button_hint(44, 168, "START", ui(console::Message::settings));
            ui_button_hint(44, 188, "B", ui(console::Message::back_button));
            break;
        case ShellPhase::players:
            ui_focus(60, 124, 200, 21, shell.player_choice == 0U);
            ui_focus(60, 146, 200, 21, shell.player_choice == 1U);
            display_printf(78, 100, "%s", ui(console::Message::players));
            if (shell.allow_one) {
                display_printf(
                    91, 128, "%s %s",
                    " ",
                    ui(console::Message::one_player)
                );
            }
            if (shell.allow_two) {
                display_printf(
                    76, 150, "%s %s%s",
                    " ",
                    ui(console::Message::two_players),
                    shell.second_connected ? "" : " (PAD 2)"
                );
            }
            break;
        case ShellPhase::battle_checkpoint:
            display_printf(40, 126, "%s", ui(shell.battle_checkpoint_error == client::SessionError::checkpoint_rejected
                ? console::Message::save_damaged : console::Message::retry_save));
            ui_button_hint(40, 157, "B", ui(console::Message::back_button));
            break;
        case ShellPhase::save:
            display_printf(84, 100, "%s", ui(console::Message::start_campaign));
            if (board.saves && board.saves->damaged()) {
                display_printf(75, 148, "%s", ui(console::Message::save_damaged));
                break;
            }
            ui_focus(60, 124, 200, 21, shell.save_choice == 0U);
            ui_focus(60, 146, 200, 21, shell.save_present && shell.save_choice == 1U);
            if (shell.campaign_open_failed) {
                display_printf(45, 194, "%s", ui(console::Message::save_unavailable));
            }
            display_printf(
                96, 128, "%s %s",
                " ",
                ui(console::Message::new_game)
            );
            if (shell.save_present) {
                display_printf(
                    96, 150, "%s %s",
                    " ",
                    ui(console::Message::continue_game)
                );
            } else {
                display_printf(75, 178, "%s", ui(console::Message::no_save));
            }
            break;
        case ShellPhase::story: {
            if (shell.story_line_index < shell.story.lines.size()) {
                const pr::DialogueLine& line =
                    shell.story.lines[shell.story_line_index];
                const std::string_view localized_speaker =
                    pr::localized_dialogue_line(
                    board.runtime.package(), game_language(), shell.story.id,
                    shell.story_line_index, "speaker", line.speaker
                );
                const std::string_view localized_text =
                    pr::localized_dialogue_line(
                    board.runtime.package(), game_language(), shell.story.id,
                    shell.story_line_index, "text", line.text
                );
                const std::vector<client::RosterEntry> roster =
                    localized_campaign_roster();
                const std::string speaker =
                    client::substitute_campaign_member_names(
                        localized_speaker, roster
                    );
                const std::string text =
                    client::substitute_campaign_member_names(
                        localized_text, roster
                    );
                const int portrait_top = framed_story ? 113 : 75;
                draw_portrait_backdrop(30.0F, static_cast<float>(portrait_top), 0.8F);
                if (!draw_speaker_portrait(shell.story.speaker_unit_type(line), speaker, line.speaker,
                        roster, 30.0F, static_cast<float>(portrait_top), 0.8F)) {
                    draw_brand_mark(31, portrait_top + 1);
                }
                display_printf(
                    102, framed_story ? 110 : 86, "%.*s",
                    static_cast<int>(console_prefix_bytes(speaker, 23U)),
                    speaker.data()
                );
                draw_wrapped_story(text, framed_story ? 128 : 109);
            }
            const int prompt_y = framed_story ? 211 : 194;
            if (shell.story_save_failed) {
                display_printf(40, prompt_y, "%s", ui(console::Message::retry_save));
            } else {
                ui_button_hint(40, prompt_y, "START", dialogue_skip_label());
                ui_button_hint(208, prompt_y, "A", ui(console::Message::next));
            }
            break;
        }
        case ShellPhase::name:
            draw_name_editor();
            break;
        case ShellPhase::shop:
            break;
        case ShellPhase::supplies: {
            display_printf(42, 78, "%s", ui(console::Message::company_store));
            const auto& member = shell.supplies.member();
            const std::string_view name = member.has_player_name ? std::string_view(member.name)
                : pr::localized_campaign_member_name(board.runtime.package(), game_language(),
                    grandleon_project_campaign_id, member.placement_source_key, member.name);
            display_printf(42, 97, "< %.*s >",
                static_cast<int>(console_prefix_bytes(name, 23U)), name.data());
            const auto& rows = shell.supplies.rows();
            const auto selected = shell.supplies.selected();
            const auto first = selected >= 4U ? selected - 3U : 0U;
            display_printf(193, 107, "%s", ui(console::Message::stock));
            display_printf(246, 107, "%s", ui(console::Message::pack));
            for (std::size_t row = first; row < std::min(first + 4U, rows.size()); ++row) {
                const auto& entry = rows[row];
                const auto section = entry.item.category == grandleon::core::ContentCategory::weapon
                    ? package_format::SectionType::weapons : package_format::SectionType::items;
                const auto name = pr::content_name(board.runtime.package(), section, entry.item.stable_id);
                const auto label = pr::localized_content_name(board.runtime.package(), game_language(),
                    section, entry.item.stable_id, name);
                const int y = 120 + static_cast<int>(row - first) * 15;
                display_printf(42, y, "%c %.*s",
                    row == selected ? '>' : ' ', static_cast<int>(console_prefix_bytes(label, 17U)),
                    label.data());
                display_printf(200, y, "%lu%s", static_cast<unsigned long>(std::min<std::uint32_t>(entry.stored, 99999U)),
                    entry.stored > 99999U ? "+" : "");
                display_printf(253, y, "%lu%s", static_cast<unsigned long>(std::min<std::uint32_t>(entry.held, 99999U)),
                    entry.held > 99999U ? "+" : "");
            }
            ui_button_hint(42, 185, "A", ui(console::Message::give));
            ui_button_hint(154, 185, "B", ui(console::Message::return_supply));
            ui_button_hint(42, 201, "START", ui(console::Message::next));
            break;
        }
        case ShellPhase::deployment: {
            display_printf(76, 88, "%s %lu/%u",
                ui(console::Message::deployment),
                static_cast<unsigned long>(shell.deployment.fielded.size()),
                static_cast<unsigned>(shell.deployment.capacity));
            const std::size_t first = shell.deployment_row >= 4U
                ? shell.deployment_row - 3U : 0U;
            const std::size_t last = std::min(
                first + 4U, shell.deployment.roster.size()
            );
            for (std::size_t row = first; row < last; ++row) {
                const client::RosterEntry& entry =
                    shell.deployment.roster[row];
                const std::string_view authored_name =
                    entry.authored_name.empty()
                        ? std::string_view(entry.name)
                        : std::string_view(entry.authored_name);
                const std::string_view name = entry.has_player_name
                    ? std::string_view(entry.name)
                    : pr::localized_campaign_member_name(
                          board.runtime.package(), game_language(),
                          grandleon_project_campaign_id,
                          entry.placement_source_key, authored_name
                      );
                display_printf(
                    48, 116 + static_cast<int>(row - first) * 18,
                    "%s %s %.*s",
                    shell.deployment_row == row ? ">" : " ",
                    deployment_contains(entry.member) ? "[X]" : "[ ]",
                    static_cast<int>(console_prefix_bytes(name, 22U)), name.data()
                );
            }
            ui_button_hint(55, 194, "A", ui(console::Message::toggle));
            ui_button_hint(160, 194, "START", ui(console::Message::deploy));
            break;
        }
        case ShellPhase::aftermath: {
            display_printf(
                91, 88, "%s",
                shell.aftermath.outcome == sim::Outcome::first_side_won
                    ? ui(console::Message::victory)
                    : ui(console::Message::defeat)
            );
            const std::size_t count = std::min<std::size_t>(
                shell.aftermath_objectives.size(), 3U
            );
            const std::vector<client::RosterEntry> roster =
                localized_campaign_roster();
            const auto& rewards = shell.aftermath.progression.rewards;
            for (std::size_t row = 0; rewards.empty() && row < count; ++row) {
                const sim::ObjectiveResult& objective =
                    shell.aftermath_objectives[row];
                const std::string_view name = pr::content_name(
                    board.runtime.package(),
                    package_format::SectionType::objectives, objective.id
                );
                const std::string_view localized_name =
                    pr::localized_objective_name(
                        board.runtime.package(), game_language(),
                        objective.id, name
                    );
                const std::string displayed_name =
                    client::substitute_campaign_member_names(
                        localized_name, roster
                    );
                const char* result = ui(
                    objective.state == sim::ObjectiveState::satisfied
                        ? console::Message::clear
                        : objective.state == sim::ObjectiveState::failed
                            ? console::Message::failed
                            : console::Message::pending
                );
                display_printf(
                    42, 116 + static_cast<int>(row) * 18,
                    "%.*s  %s",
                    static_cast<int>(console_prefix_bytes(displayed_name, 21U)), displayed_name.data(), result
                );
            }
            const auto end = std::min(shell.aftermath_reward_offset + 3U, rewards.size());
            for (std::size_t index = shell.aftermath_reward_offset; index < end; ++index) {
                const auto& reward = rewards[index];
                const auto member = std::find_if(roster.begin(), roster.end(),
                    [&reward](const auto& entry) { return entry.member == reward.member; });
                if (member == roster.end()) continue;
                const int y = 116 + static_cast<int>(index - shell.aftermath_reward_offset) * 18;
                display_printf(42, y, "%.*s +%lu XP",
                    static_cast<int>(console_prefix_bytes(member->name, 16U)), member->name.c_str(),
                    static_cast<unsigned long>(reward.experience));
                const auto elapsed = combat.reduced_motion ? 24U :
                    std::min<std::uint32_t>(24U, (frame_count - shell.aftermath_started) / 2U);
                rdpq_mode_push();
                ui_flat();
                ui_rectangle(42, y + 11, 150, 3, kUiInset);
                const auto gained = std::min(150U, static_cast<unsigned>(reward.experience) * 150U / 100U);
                if (gained && elapsed) ui_rectangle(42, y + 11, gained * elapsed / 24U, 3, kUiGold);
                rdpq_mode_pop();
                P64::Debug::printStart();
                if (reward.level != reward.previous_level) {
                    display_printf(211, y, "%s %u", ui(console::Message::level_up),
                        static_cast<unsigned>(reward.level));
                }
            }
            display_printf(
                42, 176, "%s %lu  %s %lu",
                ui(console::Message::fell),
                static_cast<unsigned long>(shell.aftermath.fallen.size()),
                ui(console::Message::joined),
                static_cast<unsigned long>(shell.aftermath.recruited.size())
            );
            if (shell.aftermath_save_failed) display_printf(40, 194, "%s", ui(console::Message::retry_save));
            else ui_button_hint(202, 194, "A", ui(console::Message::next));
            if (shell.aftermath.outcome == sim::Outcome::first_side_won && !combat.reduced_motion) {
                rdpq_mode_push();
                ui_flat();
                for (unsigned mote = 0; mote < 8; ++mote) {
                    const unsigned age = (frame_count - shell.aftermath_started + mote * 7U) % 48U;
                    const int x = mote < 4U ? 18 + static_cast<int>(mote * 4U)
                        : 274 + static_cast<int>((mote - 4U) * 5U);
                    ui_rectangle(x, 129 - static_cast<int>(age), 2, 2,
                        age < 24U ? kUiGold : kUiIvory);
                }
                rdpq_mode_pop();
            }
            break;
        }
        case ShellPhase::complete:
            if (pr::show_end_statistics(board.runtime.package())) {
                const auto totals = board.campaign->statistics();
                display_printf(43, 69, "%s", ui(totals.lost_visit
                    ? console::Message::defeat : console::Message::campaign_complete));
                const std::array messages{
                    console::Message::battles_played, console::Message::enemies_defeated,
                    console::Message::allies_fallen, console::Message::hidden_finds,
                    console::Message::conversations,
                };
                const std::array<std::uint32_t, 5> values{
                    totals.battles, totals.enemy_defeat_percentage(), totals.allies_fallen,
                    totals.hidden_items_found, totals.conversations,
                };
                for (std::size_t row = 0; row < messages.size(); ++row) {
                    const int y = 88 + static_cast<int>(row) * 19;
                    display_printf(43, y, "%s", ui(messages[row]));
                    if (row == 1U && totals.enemies_encountered == 0U) display_printf(238, y, "-");
                    else display_printf(230, y, row == 1U ? "%lu%%" : "%lu",
                        static_cast<unsigned long>(values[row]));
                }
                ui_button_hint(43, 190, "A", ui(console::Message::return_to_title));
                break;
            }
            display_printf(91, 112, "%s", ui(board.campaign->finished_in_defeat()
                ? console::Message::defeat : console::Message::campaign_ended));
            display_printf(
                72, 142, "%lu %s",
                static_cast<unsigned long>(shell.completed_battles),
                ui(console::Message::battles_played)
            );
            ui_button_hint(72, 178, "A", ui(console::Message::return_to_title));
            break;
        case ShellPhase::battle:
            break;
    }
    rdpq_mode_pop();
}

struct PadInputContext {
    ShellPhase shell_phase;
    unsigned stage;
    BattleUiPhase battle_phase;
    unsigned menu_owner;
    bool deploying;
    bool scouting;
    bool overview;
    bool combat_view;
    bool story;
    bool conversation;
    bool area_feedback;

    bool operator==(const PadInputContext&) const = default;
};

PadInputContext pad_input_context() {
    const bool in_battle = shell.phase == ShellPhase::battle;
    return {
        shell.phase, shell.stage_index, battle_ui.phase,
        battle_ui.phase == BattleUiPhase::board ? 0U : battle_ui.player,
        in_battle && board.game.snapshot().deploying, board.scouting,
        stage_overview.active(), combat.active, battle_moment.active,
        conversation_menu.active(), frame_count < board.area_feedback_until,
    };
}

struct PadInputContextGuard {
    const PadInputContext previous = pad_input_context();

    ~PadInputContextGuard() {
        if (pad_input_context() != previous) discard_pad_edges();
    }
};

}  // namespace

extern "C" void __wrap_joypad_poll() {
    // Grandleon snapshots the same libdragon driver at each retrace.
    if (!vi_polls_joypads) __real_joypad_poll();
}

namespace P64::GlobalScript::C47524E444C454F4 {

void onGameInit() {
    start_joypad_sampling();
    refresh_pad_readiness(1U);
    load_runtime_board();
    board.cartridge.emplace();
    board.saves.emplace(*board.cartridge, gp::CartridgeStorage::budget());
    combat.enabled = board.presentation.battle_closeups;
    load_user_settings();
    apply_audio_setting();
    debugf("PYRITE_AUDIO_LOADED music=%u effects=%u\n", music_volume, effects_volume);
    update_music();
    const pr::CampaignLoadResult campaign = pr::load_campaign(
        board.runtime.package(), grandleon_project_campaign_id
    );
    assertf(static_cast<bool>(campaign), "Authored campaign did not load");
    shell.allow_one = campaign.definition.player_mode == pr::LocalPlayerMode::one ||
        campaign.definition.player_mode == pr::LocalPlayerMode::choice;
    shell.allow_two = campaign.definition.player_mode == pr::LocalPlayerMode::two ||
        campaign.definition.player_mode == pr::LocalPlayerMode::choice;
    shell.second_connected = frame_pads[JOYPAD_PORT_2].connected;
    assert(shell.allow_one || shell.allow_two);
    // A connected second pad advertises the option; it must not silently turn
    // a choice campaign into co-op. Keep the normal launch on 1P unless the
    // campaign requires two local players.
    shell.player_choice = shell.allow_one ? 0U : 1U;
    shell.save_present = board.saves->contains(campaign_slot());
    debugf(
        "GRANDLEON_PYRITE_LAUNCH campaign=%s player_mode=%s "
        "save=%u renderer=pyrite-tiny3d fallback=none review_driver=%u\n",
        grandleon_project_campaign_source,
        pr::local_player_mode_name(campaign.definition.player_mode).data(),
        shell.save_present ? 1U : 0U, grandleon_project_review_driver ? 1U : 0U
    );
}

void update_formation_terrain() {
    const auto& snap = board.game.snapshot();
    const int width = snap.width, height = snap.height;
    const int cols = std::min(width, kFormationColumns), rows = std::min(height, kFormationRows);
    // This texture survives queued DMA, including when changing stages.
    rspq_wait();
    std::bitset<kMaxCells> deployment, hidden;
    for (const auto tile : snap.deployment_tiles) deployment.set(tile.y * width + tile.x);
    for (const auto cell : board.content->visual_visibility.hidden_cells)
        if (!board.visibility_revealed[cell]) hidden.set(cell);
    for (int v = 0; v < rows; ++v) {
        for (int u = 0; u < cols; ++u) {
            const sim::Position tile{static_cast<std::int16_t>((2 * u + 1) * width / (2 * cols)),
                static_cast<std::int16_t>((2 * v + 1) * height / (2 * rows))};
            const auto cell = static_cast<std::size_t>(tile.y * width + tile.x);
            color_t colour{32, 41, 49, 255};
            const bool known = snap.player_sight.empty() ? !hidden[cell] :
                snap.player_sight[cell] != sim::SightTile::unseen;
            if (known) {
                const auto& ground = gp::scenery_style::ground[terrain_kind(public_terrain(cell))];
                const bool remembered = !snap.player_sight.empty() && snap.player_sight[cell] == sim::SightTile::remembered;
                colour = deployment[cell] ? color_t{90, 154, 169, 255} : remembered
                    ? color_t{std::uint8_t(ground[0] / 2U), std::uint8_t(ground[1] / 2U), std::uint8_t(ground[2] / 2U), 255}
                    : color_t{ground[0], ground[1], ground[2], 255};
            }
            board.formation_terrain[v * kFormationColumns + u] = color_to_packed16(colour);
        }
    }
    data_cache_hit_writeback(board.formation_terrain.data(), sizeof(board.formation_terrain));
    board.formation_dirty = false;
}

void onSceneUpdate() {
    board_timing_begin_update();
    // Edges captured for an earlier menu or presentation cannot act in the view
    // opened by this update.
    const PadInputContextGuard pad_context;
    const bool opening = shell.phase == ShellPhase::battle &&
        (!camera_configured || stage_overview.active());
    const bool two_active = opening || (shell.local_players == 2U &&
        (shell.phase == ShellPhase::battle || shell.phase == ShellPhase::shop ||
         shell.phase == ShellPhase::supplies));
    refresh_pad_readiness(two_active ? 2U : 1U);
    update_dialogue_plate();
    update_music();
    if (shell.phase != ShellPhase::battle) {
        if (shell.phase != ShellPhase::story) unload_close_art();
        update_shell_input();
        frame_count += kLogicTicksPerUpdate;
        update_performance_sample();
        return;
    }
    if (!camera_configured) {
        const auto home = board.game.cursor();
        overview_to = tactical_camera_for(home);
        overview_full_map = board.game.sight() || board.content->visual_visibility.hidden_cells.empty();
        overview_from = overview_full_map ? overview_camera_for_board() : tactical_camera_for({
            static_cast<std::int16_t>(grandleon::view::StageOverview::far_edge(board.content->definition.width, home.x)),
            static_cast<std::int16_t>(grandleon::view::StageOverview::far_edge(board.content->definition.height, home.y))});
        stage_overview.begin(board.content->definition.width, board.content->definition.height);
        if (combat.reduced_motion || board.recovered_battle) stage_overview.finish();
        board.recovered_battle = false;
        apply_camera(stage_overview.active() ? overview_from : overview_to);
        debugf("CHECKPOINT PYRITE_STAGE_OVERVIEW_BEGIN_%lu stage=%lu\n",
            static_cast<unsigned long>(shell.stage_index + 1U), static_cast<unsigned long>(shell.stage_index + 1U));
        camera_min_x = current_camera.target_x;
        camera_max_x = current_camera.target_x;
        camera_min_z = current_camera.target_z;
        camera_max_z = current_camera.target_z;
        camera_configured = true;
    }
    if (board.formation_dirty && (stage_overview.active() || board.game.snapshot().deploying))
        update_formation_terrain();
    if (stage_overview.active()) {
        bool skipped = false;
        for (const auto port : {JOYPAD_PORT_1, JOYPAD_PORT_2}) {
            if (pad_waiting_for_neutral[port]) continue;
            const auto pressed = joypad_buttons_t{.raw = frame_pad_edges[port]};
            skipped = skipped || pressed.a || pressed.b || pressed.start;
        }
        if (skipped) stage_overview.finish();
        else stage_overview.advance(kLogicTicksPerUpdate);
        if (stage_overview.active()) update_tactical_camera();
        else {
            apply_camera(overview_to);
            // Opening motion is not evidence of player-driven scrolling.
            camera_min_x = camera_max_x = current_camera.target_x;
            camera_min_z = camera_max_z = current_camera.target_z;
            debugf("CHECKPOINT PYRITE_STAGE_OVERVIEW_END skipped=%u\n", skipped ? 1U : 0U);
        }
        replay.next_frame += kLogicTicksPerUpdate;
        battle_moment.next_automatic_frame += kLogicTicksPerUpdate;
        build_unit_vertices();
        frame_count += kLogicTicksPerUpdate;
        update_performance_sample();
        return;
    }
    if (battle_ui.phase == BattleUiPhase::result && !combat.active &&
        battle_ui.result_until != 0U && frame_count >= battle_ui.result_until) {
        battle_ui = {};
    }
    if (frame_count >= board.area_feedback_until) physical_input();
    if (shell.phase != ShellPhase::battle) {
        frame_count += kLogicTicksPerUpdate;
        return;
    }
    update_combat();
    update_board_strike();
    if (frame_count >= board.area_feedback_until) {
        update_battle_moment();
    }
    if (frame_count >= board.area_feedback_until && !conversation_menu.active() &&
        !battle_moment.active && battle_moment.dialogue_ids.empty()) {
        if (replay.user_took_over) update_manual_battle();
        else update_replay();
    }
    update_tactical_camera();
    update_visual_visibility();
    if (motion.active && frame_count - motion.started >= motion.total_frames) {
        motion.active = false;
    }
    if (restore_checkpoint_delay > 0U && --restore_checkpoint_delay == 0U &&
        !combat.restore_checkpoint) {
        debugf("CHECKPOINT PYRITE_COMBAT_RESTORE\n");
        combat.restore_checkpoint = true;
    }
    const bool rebuild_sight = board.sight_geometry_dirty;
    if (rebuild_sight) rebuild_sight_geometry();
    build_unit_vertices();
    prepare_combat_art();
    if (!board.game.sight() || rebuild_sight) build_visibility_vertices();
    build_cursor_vertices();

    frame_count += kLogicTicksPerUpdate;
    update_performance_sample();
}

int apply_board_lighting() {
    color_t ambient{128, 138, 152, 255};
    color_t sun{160, 148, 128, 255};
    T3DVec3 dir{{-0.472F, 0.795F, -0.354F}};
    if (board.ambient_style == gp::BoardParticles::AmbientStyle::forest) {
        ambient = {118, 138, 148, 255};
        sun = {164, 154, 130, 255};
    } else if (board.ambient_style == gp::BoardParticles::AmbientStyle::watch) {
        ambient = {108, 118, 144, 255};
        sun = {174, 138, 102, 255};
        dir = {{-0.560F, 0.720F, -0.410F}};
    } else if (board.ambient_style == gp::BoardParticles::AmbientStyle::keep) {
        ambient = {116, 126, 146, 255};
        sun = {168, 154, 136, 255};
        dir = {{-0.520F, 0.760F, -0.390F}};
    }
    t3d_light_set_ambient(ambient);
    t3d_light_set_directional(0, sun, dir);
    // Hardware RDP Z-depth atmospheric perspective: crisp foreground & focus,
    // soft biome mist receding across distant hills, trees, and castle walls.
    color_t fog_color{188, 198, 184, 255};
    if (board.ambient_style == gp::BoardParticles::AmbientStyle::forest) {
        fog_color = {138, 168, 166, 255};
    } else if (board.ambient_style == gp::BoardParticles::AmbientStyle::watch) {
        fog_color = {188, 152, 128, 255};
    } else if (board.ambient_style == gp::BoardParticles::AmbientStyle::keep) {
        fog_color = {144, 158, 184, 255};
    }
    const float dx_cam = current_camera.eye_x - current_camera.target_x;
    const float dy_cam = current_camera.eye_y - current_camera.target_y;
    const float dz_cam = current_camera.eye_z - current_camera.target_z;
    const float cam_dist = std::sqrt(dx_cam * dx_cam + dy_cam * dy_cam + dz_cam * dz_cam);
    const float render_scale = P64::Renderer::getRenderScale();
    const bool enable_fog = !stage_overview.active() && !board.game.sight() &&
        std::hypot(dx_cam, dz_cam) > 2.0F;
    rdpq_set_fog_color(fog_color);
    if (enable_fog) {
        t3d_fog_set_range((cam_dist + 1.4F) * render_scale, (cam_dist + 12.5F) * render_scale);
    } else {
        t3d_fog_set_range(90.0F * render_scale, 100.0F * render_scale);
    }
    t3d_fog_set_enabled(true);
    // Keep at most the 2 closest flickering point lights to the camera focus
    // so N64 RSP vertex transforms stay locked at 30 FPS even on beacon-rich maps.
    const float focus_x = current_camera.target_x * P64::Renderer::getRenderScale();
    const float focus_z = current_camera.target_z * P64::Renderer::getRenderScale();
    std::array<std::size_t, 2> best_idx{board.point_light_count, board.point_light_count};
    std::array<float, 2> best_dist{1.0e12F, 1.0e12F};
    for (std::size_t i = 0; i < board.point_light_count; ++i) {
        const float dx = static_cast<float>(board.point_lights[i].x) - focus_x;
        const float dz = static_cast<float>(board.point_lights[i].z) - focus_z;
        const float d2 = dx * dx + dz * dz;
        if (d2 < best_dist[0]) {
            best_dist[1] = best_dist[0]; best_idx[1] = best_idx[0];
            best_dist[0] = d2; best_idx[0] = i;
        } else if (d2 < best_dist[1]) {
            best_dist[1] = d2; best_idx[1] = i;
        }
    }
    int light_count = 1;
    if (board.has_expansion_pak) {
        // 8 MiB Expansion Pak bonus: secondary cool opposite-side sky-rim directional light.
        constexpr std::uint8_t kRimCol[4] = {62U, 88U, 128U, 255U};
        const T3DVec3 rim_dir{{0.62F, 0.34F, 0.71F}};
        t3d_light_set_directional(light_count++, const_cast<std::uint8_t*>(kRimCol), &rim_dir);
    }
    for (const std::size_t idx : best_idx) {
        if (idx >= board.point_light_count) continue;
        const auto& pl = board.point_lights[idx];
        const int wave = combat.reduced_motion ? 0
            : view::ambient_wave_q12(frame_count + pl.seed, pl.seed);
        const int flicker = wave * 22 / 4096;
        const color_t glow{
            255,
            static_cast<std::uint8_t>(std::clamp(166 + flicker, 134, 200)),
            static_cast<std::uint8_t>(std::clamp(72 + flicker / 2, 48, 96)),
            255
        };
        const T3DVec3 pos{{
            static_cast<float>(pl.x),
            static_cast<float>(pl.y),
            static_cast<float>(pl.z)
        }};
        t3d_light_set_point(light_count, glow, pos, pl.radius + static_cast<float>(flicker), true);
        ++light_count;
    }
    // Dynamic 3D spell / impact point light flash during tactical board strikes & heals!
    if (board.board_strike.active && !combat.reduced_motion && light_count < 4) {
        const auto& st = board.board_strike;
        const std::uint32_t age = frame_count >= st.started ? (frame_count - st.started) : 0U;
        const bool p_win = !st.missed && age >= 8U && age < 22U;
        const bool c_win = st.counter_exists && !st.counter_missed && age >= 30U && age < 44U;
        if (p_win || c_win) {
            const int tick = static_cast<int>(p_win ? (age - 8U) : (age - 30U));
            const float strength = std::max(0.0F, 1.0F - static_cast<float>(tick) / 14.0F);
            const T3DVec3 pos{{
                static_cast<float>(p_win ? st.to_x : st.from_x),
                static_cast<float>((p_win ? st.to_y : st.from_y) + 28),
                static_cast<float>(p_win ? st.to_z : st.from_z),
            }};
            const color_t flash = st.restore
                ? color_t{static_cast<std::uint8_t>(110 * strength), static_cast<std::uint8_t>(255 * strength), static_cast<std::uint8_t>(185 * strength), 255}
                : st.magic
                ? color_t{static_cast<std::uint8_t>(135 * strength), static_cast<std::uint8_t>(205 * strength), static_cast<std::uint8_t>(255 * strength), 255}
                : color_t{static_cast<std::uint8_t>(255 * strength), static_cast<std::uint8_t>(210 * strength), static_cast<std::uint8_t>(110 * strength), 255};
            t3d_light_set_point(light_count, flash, pos, 145.0F * (0.5F + 0.5F * strength), true);
            ++light_count;
        }
    }
    t3d_light_set_count(1);
    return light_count;
}

void draw_sky_backdrop() {
    if (board.game.sight() || camera_pitch_mode == 2) return;
    // Biome-matched sky gradient behind the far terrain so low-pitch / edge
    // views blend seamlessly into hardware Z-fog instead of a flat grey void.
    color_t zenith{88, 128, 178, 255};
    color_t horizon{188, 198, 184, 255};
    color_t celest{255, 244, 206, 220};
    if (board.ambient_style == gp::BoardParticles::AmbientStyle::forest) {
        zenith = {58, 96, 118, 255};
        horizon = {138, 168, 166, 255};
        celest = {236, 244, 214, 190};
    } else if (board.ambient_style == gp::BoardParticles::AmbientStyle::watch) {
        zenith = {62, 66, 108, 255};
        horizon = {188, 152, 128, 255};
        celest = {255, 206, 148, 225};
    } else if (board.ambient_style == gp::BoardParticles::AmbientStyle::keep) {
        zenith = {64, 86, 128, 255};
        horizon = {144, 158, 184, 255};
        celest = {224, 236, 255, 215};
    }
    const int horizon_y = 106 - camera_pitch_mode * 14;
    ui_gradient_rect(0, 0, 320, horizon_y, zenith, horizon);
    // Soft sun / moon disc + drifting cloud wisps above the distant ridge.
    const float yaw_scroll = camera_yaw_rad * 72.0F
        + (current_camera.target_x * std::cos(camera_yaw_rad) - current_camera.target_z * std::sin(camera_yaw_rad)) * 2.5F;
    const int sun_x = ((220 - static_cast<int>(yaw_scroll * 0.35F)) % 360 + 360) % 360 - 20;
    const int sun_y = std::max(14, horizon_y - 54);
    const int cloud_drift = combat.reduced_motion ? 0 : static_cast<int>(frame_count / 12U);
    if (board.particle_atlas) {
        // Soft radial sun halo + feathered cloud wisps from resident particle_atlas (0 extra RAM).
        rdpq_mode_begin();
            rdpq_mode_zbuf(false, false);
            rdpq_mode_antialias(AA_NONE);
            rdpq_mode_tlut(TLUT_NONE);
            rdpq_mode_filter(FILTER_BILINEAR);
            rdpq_mode_dithering(DITHER_SQUARE_SQUARE);
            rdpq_mode_combiner(RDPQ_COMBINER_TEX_FLAT);
            rdpq_mode_blender(RDPQ_BLENDER_MULTIPLY);
            rdpq_mode_alphacompare(0);
            rdpq_mode_fog(0);
        rdpq_mode_end();
        rdpq_sprite_upload(TILE0, board.particle_atlas, nullptr);
        rdpq_set_prim_color({celest.r, celest.g, celest.b, 86});
        rdpq_texture_rectangle_scaled(TILE0, sun_x - 20, sun_y - 20, sun_x + 20, sun_y + 20, 0, 0, 32, 32);
        rdpq_set_prim_color({celest.r, celest.g, celest.b, 232});
        rdpq_texture_rectangle_scaled(TILE0, sun_x - 9, sun_y - 9, sun_x + 9, sun_y + 9, 0, 0, 32, 32);
        for (int c = 0; c < 3; ++c) {
            const int cx = ((c * 128 + cloud_drift - static_cast<int>(yaw_scroll * 0.25F)) % 384 + 384) % 384 - 48;
            const int cy = 14 + (c % 2) * 15;
            const int cw = 46 + c * 10;
            rdpq_set_prim_color({245, 248, 254, 62});
            rdpq_texture_rectangle_scaled(TILE0, cx, cy, cx + cw, cy + 14, 0, 0, 32, 32);
            rdpq_set_prim_color({252, 254, 255, 52});
            rdpq_texture_rectangle_scaled(TILE0, cx + 10, cy - 5, cx + cw - 8, cy + 8, 0, 0, 32, 32);
        }
    } else {
        ui_flat();
        ui_rectangle(sun_x - 9, sun_y - 9, 18, 18, {celest.r, celest.g, celest.b, 55});
        ui_rectangle(sun_x - 5, sun_y - 5, 10, 10, celest);
    }
    // 2-layer world-hashed depth-graded horizon (far misty mountains + nearer foothills).
    rdpq_mode_begin();
        rdpq_mode_zbuf(false, false);
        rdpq_mode_antialias(AA_NONE);
        rdpq_mode_dithering(DITHER_SQUARE_SQUARE);
        rdpq_mode_combiner(RDPQ_COMBINER_SHADE);
        rdpq_mode_blender(0);
        rdpq_mode_alphacompare(0);
        rdpq_mode_fog(0);
    rdpq_mode_end();
    const auto draw_ridge = [&](float rate, int step_px, float top_scale, float bot_scale, int min_h, int var_h, int salt) {
        const int shift = static_cast<int>(std::floor(yaw_scroll * rate));
        const int tile_offset = static_cast<int>(std::floor(static_cast<float>(shift) / static_cast<float>(step_px)));
        const int phase = shift - tile_offset * step_px;
        const float tr = horizon.r * (top_scale / 255.0F);
        const float tg = horizon.g * (top_scale / 255.0F);
        const float tb = horizon.b * (top_scale / 255.0F);
        const float br = horizon.r * (bot_scale / 255.0F);
        const float bg = horizon.g * (bot_scale / 255.0F);
        const float bb = horizon.b * (bot_scale / 255.0F);
        const int count = 320 / step_px + 3;
        for (int i = -1; i < count; ++i) {
            const int world_idx = i + tile_offset;
            const unsigned h = static_cast<unsigned>(world_idx * 73856093 ^ salt * 19349663) & 255U;
            const float x = static_cast<float>(i * step_px - phase);
            const float base = static_cast<float>(horizon_y);
            const float peak = base - static_cast<float>(min_h + static_cast<int>(h % static_cast<unsigned>(var_h)));
            const float left[] = {x, base, br, bg, bb, 1.0F};
            const float summit[] = {x + static_cast<float>(step_px) * 0.48F, peak, tr, tg, tb, 1.0F};
            const float right[] = {x + static_cast<float>(step_px) * 1.24F, base, br, bg, bb, 1.0F};
            rdpq_triangle(&TRIFMT_SHADE, left, summit, right);
        }
    };
    draw_ridge(0.45F, 64, 0.78F, 0.92F, 18, 22, 11);
    draw_ridge(0.85F, 44, 0.62F, 0.80F, 9, 13, 37);
}

void onScenePreDraw3D() {
    if (!board.loaded || shell.phase != ShellPhase::battle) return;
    board_timing_begin_submission();
    draw_sky_backdrop();
    const int active_lights = apply_board_lighting();
    animate_water_vertices();
    const auto overview_blend = overview_full_map ? stage_overview.blend() : 65536;
    draw_environment();
    if (active_lights > 1) t3d_light_set_count(active_lights);
    draw_elevation();
    draw_board_cells();
    if (board.game.sight()) draw_visual_visibility();
    // Keep the floor continuous and bring detail back in as the camera descends.
    if (overview_blend < 36045) { t3d_fog_set_enabled(false); return; }
    if (active_lights > 1) t3d_light_set_count(1);
    draw_terrain_forms();
    draw_landmark();
    if (overview_blend < 45875) { t3d_fog_set_enabled(false); return; }
    if (active_lights > 1) t3d_light_set_count(active_lights);
    const auto& hidden = board.content->visual_visibility.hidden_cells;
    const bool keep_revealed = !hidden.empty() && board.visibility_revealed[hidden.front()];
    if (keep_revealed) {
        if (combat.reduced_motion) board.keep_roof_reveal = 18U;
        else if (board.keep_roof_reveal < 18U) ++board.keep_roof_reveal;
    } else {
        board.keep_roof_reveal = 0U;
    }
    const float reveal_t = smoothstep(static_cast<float>(board.keep_roof_reveal) / 18.0F);
    const std::int16_t roof_lift = static_cast<std::int16_t>(std::round(reveal_t * 28.0F));
    const std::uint8_t roof_alpha = hidden.empty() ? 0U
        : static_cast<std::uint8_t>(std::round(255.0F * (1.0F - reveal_t)));
    board.keep.animate(frame_count / 2U, !combat.reduced_motion, roof_lift);
    board.settlement.draw();
    board.keep.draw(roof_alpha);
    board.modular_castle.draw(board.visibility_revealed.data(), board.content->terrain.size());
    board.scenery_sprites.draw(current_camera.eye_x, current_camera.eye_y, current_camera.eye_z,
        current_camera.target_x, current_camera.target_y, current_camera.target_z,
        current_camera.ortho, P64::Renderer::getRenderScale());
    if (active_lights > 1) t3d_light_set_count(1);
    draw_trees(active_lights);
    if (!board.game.sight()) draw_visual_visibility();
    t3d_fog_set_enabled(false);
    const auto shadow_tint = board.ambient_style == gp::BoardParticles::AmbientStyle::watch
        ? color_t{27, 14, 21, 255} : board.ambient_style == gp::BoardParticles::AmbientStyle::keep
            ? color_t{12, 20, 31, 255} : color_t{10, 17, 25, 255};
    board.shadows.draw(shadow_tint);
    if (!stage_overview.active()) draw_cursor();
    if (overview_blend >= 55705) {
        draw_units();
        board.particles.update(frame_count / 2U, !combat.reduced_motion, board.water_axis,
            current_camera.eye_x, current_camera.eye_y, current_camera.eye_z,
            current_camera.target_x, current_camera.target_y, current_camera.target_z);
        board.particles.draw();
    }
}

void draw_formation_map() {
    if (board.formation_dirty) return;
    const auto& snap = board.game.snapshot();
    const int width = snap.width, height = snap.height;
    const int cols = std::min(width, kFormationColumns), rows = std::min(height, kFormationRows);
    const float zoom = std::min({12.0F, 88.0F / width, 58.0F / height});
    const int w = std::max(1, static_cast<int>(std::round(width * zoom)));
    const int h = std::max(1, static_cast<int>(std::round(height * zoom)));
    const int x = 12, y = 222 - h;
    rdpq_mode_push();
    ui_flat();
    ui_rectangle(x - 3, y - 3, w + 6, h + 6, kUiFrame);
    ui_rectangle(x - 2, y - 2, w + 4, h + 4, kUiInset);
    rdpq_mode_begin();
        rdpq_mode_filter(FILTER_POINT);
        rdpq_mode_tlut(TLUT_NONE);
        rdpq_mode_combiner(RDPQ_COMBINER_TEX);
    rdpq_mode_end();
    auto image = surface_make(board.formation_terrain.data(), FMT_RGBA16, cols, rows, kFormationColumns * sizeof(std::uint16_t));
    rdpq_tex_upload(TILE0, &image, nullptr);
    rdpq_texture_rectangle_raw(TILE0, x, y, x + w, y + h, 0, 0,
        static_cast<float>(cols) / w, static_cast<float>(rows) / h);
    ui_flat();
    const auto centre = [&](sim::Position tile) {
        return std::pair{x + (2 * tile.x + 1) * w / (2 * width), y + (2 * tile.y + 1) * h / (2 * height)};
    };
    for (const auto& unit : snap.units) {
        if (!sim::on_board(unit) || !board_cell_visible(unit.position)) continue;
        const auto [cx, cy] = centre(unit.position);
        const auto colour = unit.side == sim::Side::first ? player_accent(unit.local_player > 1U)
            : color_t{255, 126, 103, 255};
        ui_rectangle(cx - 2, cy - 2, 5, 5, kUiSurface);
        ui_rectangle(cx - 1, cy - 1, 3, 3, colour);
    }
    for (std::uint8_t player = 0; player < board.game.local_players(); ++player) {
        const auto [cx, cy] = centre(board.game.cursor(player));
        const auto colour = player == board.game.active_player() ? kUiIvory : player_accent(player);
        ui_rectangle(cx - 3, cy - 3, 2, 1, colour);
        ui_rectangle(cx + 2, cy - 3, 2, 1, colour);
        ui_rectangle(cx - 3, cy + 3, 2, 1, colour);
        ui_rectangle(cx + 2, cy + 3, 2, 1, colour);
    }
    rdpq_mode_pop();
}

void draw_overview_guides() {
    auto* camera = P64::SceneManager::getCurrent().getCamera();
    if (!camera) return;
    const float scale = P64::Renderer::getRenderScale();
    const auto project = [camera](float x, float z) {
        return camera->getScreenPos({x, 0.0F, z});
    };
    const float half_x = board.content->definition.width * (kCell * 0.5F) / scale;
    const float half_z = board.content->definition.height * (kCell * 0.5F) / scale;
    const auto first = project(-half_x, -half_z);
    const auto last = project(half_x, half_z);
    const int left = std::clamp(static_cast<int>(first.x), 0, 319);
    const int right = std::clamp(static_cast<int>(last.x), 0, 319);
    const int top = std::clamp(static_cast<int>(std::min(first.y, last.y)), 0, 239);
    const int bottom = std::clamp(static_cast<int>(std::max(first.y, last.y)), 0, 239);
    if (right <= left || bottom <= top) return;
    ui_flat();
    ui_rectangle(left, top, right - left, 1, kUiGold);
    ui_rectangle(left, bottom, right - left, 1, kUiGold);
    ui_rectangle(left, top, 1, bottom - top, kUiGold);
    ui_rectangle(right, top, 1, bottom - top, kUiGold);
    for (std::uint8_t player = 0; player < board.game.local_players(); ++player) {
        const auto tile = board.game.cursor(player);
        const auto start = project(world_x(tile.x, board.content->definition.width) / scale,
            world_z(tile.y, board.content->definition.height) / scale);
        const auto x = static_cast<int>(start.x), y = static_cast<int>(start.y);
        ui_rectangle(x - 3, y - 3, 7, 7, {27, 30, 27, 255});
        ui_rectangle(x - 2, y - 2, 5, 5, player_accent(player));
    }
}

void draw_unit_health_bars(const TargetForecast& aim_forecast) {
    if (combat.active || battle_moment.active || conversation_menu.active() ||
        board.retry_prompt || battle_ui.phase == BattleUiPhase::system ||
        battle_ui.phase == BattleUiPhase::help || board.unit_count == 0U) return;
    auto* camera = P64::SceneManager::getCurrent().getCamera();
    if (!camera) return;
    const float scale = P64::Renderer::getRenderScale();
    rdpq_mode_push();
    ui_flat();
    const auto& snap = board.game.snapshot();
    if (!snap.deploying && !stage_overview.active() && !combat.active) {
        if (!board.turn_side_known) {
            board.last_turn_side = snap.active_side;
            board.turn_side_known = true;
        } else if (snap.active_side != board.last_turn_side) {
            board.last_turn_side = snap.active_side;
            board.turn_banner_enemy = snap.active_side == sim::Side::second;
            board.turn_banner_started = frame_count;
            board.turn_banner_active = true;
        }
    }
    const auto trail_for = [](sim::UnitId id, std::int16_t current_hp) -> float& {
        for (auto& slot : board.unit_hp_trails) {
            if (slot.id == id) return slot.shown;
        }
        for (auto& slot : board.unit_hp_trails) {
            if (slot.id == 0U) {
                slot = {id, static_cast<float>(current_hp)};
                return slot.shown;
            }
        }
        board.unit_hp_trails[0] = {id, static_cast<float>(current_hp)};
        return board.unit_hp_trails[0].shown;
    };
    const int hp_pulse = combat.reduced_motion ? 0
        : view::ambient_wave_q12(frame_count, 0U);
    // Live on-map HP preview when aiming an attack or ability (flashing projected HP).
    sim::UnitId preview_target_id{};
    std::int16_t preview_target_after{};
    sim::UnitId preview_counter_id{};
    std::int16_t preview_counter_after{};
    if (aim_forecast.attack) {
        preview_target_id = aim_forecast.target->id;
        preview_target_after = aim_forecast.attack.target_health_after;
        if (aim_forecast.attack.counter) {
            preview_counter_id = aim_forecast.actor->id;
            preview_counter_after = aim_forecast.attack.attacker_health_after;
        }
    } else if (aim_forecast.ability && aim_forecast.ability.covered && !aim_forecast.ability.spared) {
        preview_target_id = aim_forecast.target->id;
        preview_target_after = aim_forecast.ability.target_health_after;
    }
    const bool forecast_flash_on = combat.reduced_motion || (hp_pulse > 0);
    for (std::size_t i = 0; i < board.unit_count; ++i) {
        const auto& hud = board.unit_hud[i];
        if (hud.maximum_health <= 0) continue;
        float& shown = trail_for(hud.id, hud.health);
        const float target_hp = static_cast<float>(hud.health);
        if (combat.reduced_motion || std::fabs(shown - target_hp) < 0.08F) {
            shown = target_hp;
        } else {
            shown = mix(shown, target_hp, 0.16F);
        }
        const auto pos = camera->getScreenPos({
            static_cast<float>(hud.x) / scale,
            static_cast<float>(hud.y) / scale,
            static_cast<float>(hud.z) / scale
        });
        const int x = static_cast<int>(pos.x) - 9;
        const int y = static_cast<int>(pos.y) - 5;
        if (x < 4 || x + 18 > 316 || y < 4 || y + 4 > 210) continue;
        const int fill = std::clamp(
            (16 * hud.health + hud.maximum_health - 1) / hud.maximum_health,
            0, 16
        );
        const int trail_fill = std::clamp(
            static_cast<int>(std::round(16.0F * shown / static_cast<float>(hud.maximum_health))),
            0, 16
        );
        const color_t bar_colour = hud.acted ? color_t{89, 102, 126, 255} : hud.team == 0U
            ? color_t{92, 198, 232, 255}
            : (hud.team == 1U ? color_t{235, 147, 184, 255} : color_t{226, 86, 86, 255});
        std::int16_t preview_after = hud.health;
        if (hud.id == preview_target_id) preview_after = preview_target_after;
        else if (hud.id == preview_counter_id) preview_after = preview_counter_after;
        else if (aim_forecast.ability && board.area_actor != 0U) {
            const auto target = std::find_if(board.area_targets.begin(), board.area_targets.end(),
                [&](const auto& unit) { return unit.id == hud.id; });
            if (target != board.area_targets.end()) preview_after = target->health_after;
        }
        const bool has_dmg_preview = preview_after < hud.health;
        const bool has_heal_preview = preview_after > hud.health;
        const bool lethal_preview = has_dmg_preview && preview_after <= 0;
        const bool critical = hud.health > 0 && hud.health * 3 <= hud.maximum_health;
        const color_t frame_colour = lethal_preview
            ? (forecast_flash_on ? color_t{255, 224, 108, 255} : color_t{218, 68, 56, 255})
            : ((critical && (combat.reduced_motion || hp_pulse > 600))
                ? color_t{216, 132, 68, 245} : color_t{12, 18, 26, 235});
        if (critical && combat.reduced_motion) {
            // Keep the health fill and forecast inside the bar uninterrupted.
            ui_rectangle(x - 4, y - 2, 4, 8, {25, 22, 28, 255});
            ui_rectangle(x - 3, y - 1, 2, 3, {255, 211, 116, 255});
            ui_rectangle(x - 3, y + 3, 2, 1, {255, 211, 116, 255});
        }
        ui_rectangle(x, y, 18, 4, frame_colour);
        ui_rectangle(x + 1, y + 1, 16, 2, {42, 48, 56, 255});
        if (hud.team < 2U && board.game.snapshot().active_side == sim::Side::first)
            ui_rectangle(x + 19, y + 1, 2, 2, hud.acted ? color_t{78, 85, 102, 255} : kUiGold);
        if (has_dmg_preview) {
            const int after_fill = preview_after > 0
                ? std::clamp((16 * preview_after + hud.maximum_health - 1) / hud.maximum_health, 0, 16)
                : 0;
            if (fill > after_fill) {
                ui_rectangle(x + 1 + after_fill, y + 1, fill - after_fill, 2,
                    forecast_flash_on ? color_t{255, 242, 162, 255} : color_t{226, 92, 74, 255});
            }
            if (after_fill > 0) ui_rectangle(x + 1, y + 1, after_fill, 2, bar_colour);
        } else if (has_heal_preview) {
            const int after_fill = std::clamp(
                (16 * preview_after + hud.maximum_health - 1) / hud.maximum_health, 0, 16);
            if (after_fill > fill) {
                ui_rectangle(x + 1 + fill, y + 1, after_fill - fill, 2,
                    forecast_flash_on ? color_t{154, 255, 198, 255} : color_t{88, 212, 140, 255});
            }
            if (fill > 0) ui_rectangle(x + 1, y + 1, fill, 2, bar_colour);
        } else if (trail_fill > fill) {
            // Smoothly draining crimson damage trail on the tactical map
            ui_rectangle(x + 1, y + 1, trail_fill, 2, {224, 114, 78, 255});
            if (fill > 0) ui_rectangle(x + 1, y + 1, fill, 2, bar_colour);
        } else if (fill > trail_fill) {
            // Smoothly rising emerald heal glow
            ui_rectangle(x + 1, y + 1, fill, 2, {124, 246, 168, 255});
            if (trail_fill > 0) ui_rectangle(x + 1, y + 1, trail_fill, 2, bar_colour);
        } else if (fill > 0) {
            ui_rectangle(x + 1, y + 1, fill, 2, bar_colour);
        }
    }
    // Animated crimson/gold target reticle hovering over the aimed tile.
    if (battle_ui.phase == BattleUiPhase::attack_target ||
        battle_ui.phase == BattleUiPhase::ability_target) {
        const auto aim = board.game.cursor(battle_ui.player);
        const auto width = board.content->definition.width;
        const auto height = board.content->definition.height;
        const std::size_t cell = static_cast<std::size_t>(aim.y) * width + static_cast<std::size_t>(aim.x);
        const std::int16_t lift = walkable_surface_height(cell);
        const auto pos = camera->getScreenPos({
            static_cast<float>(world_x(aim.x, width)) / scale,
            static_cast<float>(lift + kBoardFigureHeight + 12) / scale,
            static_cast<float>(world_z(aim.y, height)) / scale
        });
        const int bob = combat.reduced_motion ? 0 : (hp_pulse * 3 / 4096);
        const int rx = std::clamp(static_cast<int>(pos.x), 12, 308);
        const int ry = std::clamp(static_cast<int>(pos.y) - 6 + bob, 12, 196);
        const color_t ret_col = battle_ui.phase == BattleUiPhase::attack_target
            ? color_t{248, 108, 86, 255} : color_t{118, 232, 196, 255};
        ui_rectangle(rx - 5, ry - 4, 11, 2, {12, 16, 24, 235});
        ui_rectangle(rx - 4, ry - 3, 9, 2, ret_col);
        ui_rectangle(rx - 2, ry - 1, 5, 2, ret_col);
        ui_rectangle(rx - 1, ry + 1, 3, 2, {255, 236, 170, 255});
        if (aim_forecast.attack && aim_forecast.attack.counter) {
            // A hooked return arrow beside the target mirrors left/right
            // when the forecast striker is on the other side.
            const auto actor = aim_forecast.actor->position;
            const auto actor_screen = camera->getScreenPos({
                static_cast<float>(world_x(actor.x, width)) / scale,
                0.0F,
                static_cast<float>(world_z(actor.y, height)) / scale,
            });
            const int dir = actor_screen.x > pos.x ? 1 : -1;
            const int tip = std::clamp(rx - dir * 8, 9, 310);
            const int back = tip - dir * 6;
            ui_rectangle(std::min(tip, back) - 1, ry - 2, 9, 3, {17, 24, 32, 255});
            ui_rectangle(back, ry - 5, 2, 5, {249, 218, 135, 255});
            ui_rectangle(std::min(tip, back), ry - 1, 7, 2, {249, 218, 135, 255});
            ui_rectangle(tip - dir, ry - 2, 2, 4, {255, 238, 186, 255});
            ui_rectangle(tip + dir, ry - 1, 1, 2, {255, 238, 186, 255});
        }
    }
    // Non-blocking animated turn-phase banner unfurling smoothly on turn flip.
    if (board.turn_banner_active) {
        if (battle_ui.phase != BattleUiPhase::board) {
            board.turn_banner_active = false;
        } else {
            const std::uint32_t age = frame_count >= board.turn_banner_started
                ? (frame_count - board.turn_banner_started) : 0U;
            if (age >= 36U) {
                board.turn_banner_active = false;
            } else {
                float open = 1.0F;
                if (!combat.reduced_motion) {
                    if (age < 7U) open = smoothstep(static_cast<float>(age) / 7.0F);
                    else if (age >= 28U) open = 1.0F - smoothstep(static_cast<float>(age - 28U) / 8.0F);
                }
                constexpr int center_y = 84;
                const int half_h = std::max(1, static_cast<int>(std::round(14.0F * open)));
                const int top = center_y - half_h;
                const int height = half_h * 2;
                const int half_w = std::max(8, static_cast<int>(std::round(136.0F * (0.45F + 0.55F * open))));
                const int left = 160 - half_w;
                const int width = half_w * 2;
                const color_t accent = board.turn_banner_enemy
                    ? color_t{206, 74, 68, 240} : color_t{68, 156, 224, 240};
                ui_rectangle(left, top, width, height, {10, 16, 26, 218});
                ui_rectangle(left, top, width, 2, kUiGold);
                ui_rectangle(left, top + height - 2, width, 2, kUiGold);
                if (height > 4) {
                    ui_rectangle(left, top + 2, 5, height - 4, accent);
                    ui_rectangle(left + width - 5, top + 2, 5, height - 4, accent);
                }
                if (open > 0.65F) {
                    const std::string_view label = ui(board.turn_banner_enemy ? console::Message::enemy_turn : console::Message::your_turn);
                    const int text_w = static_cast<int>(label.size()) *
                        static_cast<int>(gp::console_font::advance) * 2;
                    const int lx = 160 - text_w / 2;
                    const int ly = center_y - static_cast<int>(gp::console_font::height) + 2;
                    display_glyphs(lx + 1, ly + 1, label, {8, 12, 20, 255}, 2);
                    display_glyphs(lx, ly, label, board.turn_banner_enemy ? color_t{255, 194, 178, 255} : kUiIvory, 2);
                }
            }
        }
    }
    // Textured additive combat VFX on the tactical 3D board (even when close-ups are OFF):
    // cast-side spinning rune rings, parabolic feathered arrows, twin rogue slashes,
    // polearm thrusts, feathered lightning/sanctuary pillars, and element-colored starbursts.
    if (board.board_strike.active && !combat.reduced_motion && board.combat_vfx) {
        const auto& st = board.board_strike;
        const std::uint32_t age = frame_count >= st.started ? (frame_count - st.started) : 0U;
        const auto pri = view::combat_element_primary_rgb(st.style, st.element);
        const auto sec = view::combat_element_secondary_rgb(st.style, st.element);
        const auto begin_add_vfx = []() {
            rdpq_mode_begin();
                rdpq_mode_zbuf(false, false);
                rdpq_mode_tlut(TLUT_NONE);
                rdpq_mode_filter(FILTER_BILINEAR);
                rdpq_mode_dithering(DITHER_SQUARE_NONE);
                rdpq_mode_combiner(RDPQ_COMBINER1((0, 0, 0, PRIM), (TEX0, 0, PRIM, 0)));
                rdpq_mode_alphacompare(2);
                rdpq_mode_blender(RDPQ_BLENDER_MULTIPLY);
                rdpq_mode_fog(0);
            rdpq_mode_end();
        };
        // Windup / Delivery phase (age < 10): cast rune ring under caster or parabolic 3D arrow.
        if (age < 10U) {
            if (st.style == view::CombatVisualStyle::spell_bolt ||
                st.style == view::CombatVisualStyle::spell_pillar ||
                st.style == view::CombatVisualStyle::heal_rite) {
                const auto cfoot = camera->getScreenPos({
                    static_cast<float>(st.from_x) / scale,
                    static_cast<float>(st.from_y) / scale,
                    static_cast<float>(st.from_z) / scale
                });
                const int cx = std::clamp(static_cast<int>(cfoot.x), 24, 296);
                const int cy = std::clamp(static_cast<int>(cfoot.y), 24, 224);
                const float grow = 0.75F + static_cast<float>(age) * 0.08F;
                const std::uint8_t ca = static_cast<std::uint8_t>(std::min<std::uint32_t>(220U, 80U + age * 16U));
                begin_add_vfx();
                rdpq_set_prim_color({pri.r, pri.g, pri.b, ca});
                rdpq_blitparms_t cring{};
                cring.s0 = 0; cring.t0 = 32; cring.width = 32; cring.height = 32;
                cring.cx = 16; cring.cy = 16;
                cring.scale_x = grow; cring.scale_y = grow * 0.42F;
                cring.filtering = true;
                rdpq_sprite_blit(board.combat_vfx, static_cast<float>(cx), static_cast<float>(cy), &cring);
                ui_flat();
            } else if (st.style == view::CombatVisualStyle::arrow_shot && age >= 2U) {
                const float u = static_cast<float>(age - 2U) / 8.0F;
                const float arc = 34.0F * 4.0F * u * (1.0F - u);
                const float ax = static_cast<float>(st.from_x) + static_cast<float>(st.to_x - st.from_x) * u;
                const float ay = static_cast<float>(st.from_y + 20) + static_cast<float>(st.to_y - st.from_y) * u + arc;
                const float az = static_cast<float>(st.from_z) + static_cast<float>(st.to_z - st.from_z) * u;
                const auto p0 = camera->getScreenPos({ax / scale, ay / scale, az / scale});
                const auto p1 = camera->getScreenPos({
                    static_cast<float>(st.to_x) / scale,
                    static_cast<float>(st.to_y + 18) / scale,
                    static_cast<float>(st.to_z) / scale
                });
                begin_add_vfx();
                rdpq_set_prim_color({255, 232, 168, 240});
                rdpq_blitparms_t arr{};
                arr.s0 = 32; arr.t0 = 16; arr.width = 32; arr.height = 16;
                arr.cx = 16; arr.cy = 8;
                arr.flip_x = p1.x < p0.x;
                arr.scale_x = 1.05F; arr.scale_y = 0.85F;
                arr.filtering = true;
                rdpq_sprite_blit(board.combat_vfx, std::clamp(p0.x, 16.0F, 304.0F), std::clamp(p0.y, 16.0F, 224.0F), &arr);
                ui_flat();
            }
        }
        const bool primary_slash = !st.missed && age >= 10U && age < 22U;
        const bool counter_slash = st.counter_exists && !st.counter_missed && age >= 32U && age < 44U;
        if (primary_slash || counter_slash) {
            const int tick = static_cast<int>(primary_slash ? (age - 10U) : (age - 32U));
            const std::int16_t wx = primary_slash ? st.to_x : st.from_x;
            const std::int16_t wy = static_cast<std::int16_t>((primary_slash ? st.to_y : st.from_y) + kBoardFigureHeight / 2);
            const std::int16_t wz = primary_slash ? st.to_z : st.from_z;
            const auto pos = camera->getScreenPos({
                static_cast<float>(wx) / scale,
                static_cast<float>(wy) / scale,
                static_cast<float>(wz) / scale
            });
            const auto foot = camera->getScreenPos({
                static_cast<float>(wx) / scale,
                static_cast<float>(primary_slash ? st.to_y : st.from_y) / scale,
                static_cast<float>(wz) / scale
            });
            const int sx = std::clamp(static_cast<int>(pos.x), 24, 296);
            const int sy = std::clamp(static_cast<int>(pos.y), 24, 216);
            const int fy = std::clamp(static_cast<int>(foot.y), 28, 224);
            const std::uint8_t a = static_cast<std::uint8_t>(std::clamp(255 - tick * 21, 24, 255));
            const bool is_spell_or_heal = primary_slash && (st.restore || st.magic ||
                st.style == view::CombatVisualStyle::spell_bolt ||
                st.style == view::CombatVisualStyle::spell_pillar ||
                st.style == view::CombatVisualStyle::heal_rite);
            begin_add_vfx();
            // Textured expanding ground rune circle (0..31, 32..63) on spells, heals, heavy cleaves
            if (is_spell_or_heal || (primary_slash && (st.style == view::CombatVisualStyle::heavy_cleave || st.high_impact))) {
                const float r_sx = 0.95F + static_cast<float>(tick) * 0.15F;
                rdpq_set_prim_color({pri.r, pri.g, pri.b, static_cast<std::uint8_t>(a * 210U / 255U)});
                rdpq_blitparms_t ring{};
                ring.s0 = 0; ring.t0 = 32; ring.width = 32; ring.height = 32;
                ring.cx = 16; ring.cy = 16;
                ring.scale_x = r_sx; ring.scale_y = r_sx * 0.40F;
                ring.filtering = true;
                rdpq_sprite_blit(board.combat_vfx, static_cast<float>(sx), static_cast<float>(fy), &ring);
            }
            // Feathered vertical energy / lightning / sanctuary beam (32..63, 32..63)
            if (is_spell_or_heal) {
                const float b_sx = (st.style == view::CombatVisualStyle::spell_pillar ? 1.50F : 1.10F)
                    * std::max(0.22F, 1.0F - static_cast<float>(tick) * 0.08F);
                const float b_sy = 1.85F + static_cast<float>(tick) * 0.18F;
                rdpq_set_prim_color({pri.r, pri.g, pri.b, static_cast<std::uint8_t>(a * 215U / 255U)});
                rdpq_blitparms_t beam{};
                beam.s0 = 32; beam.t0 = 32; beam.width = 32; beam.height = 32;
                beam.cx = 16; beam.cy = 32;
                beam.scale_x = b_sx; beam.scale_y = b_sy;
                beam.filtering = true;
                rdpq_sprite_blit(board.combat_vfx, static_cast<float>(sx), static_cast<float>(fy), &beam);
            }
            // Melee slash / twin X-slash / piercing polearm lance
            if (!is_spell_or_heal && tick < 10) {
                if (primary_slash && st.style == view::CombatVisualStyle::thrust_polearm) {
                    rdpq_set_prim_color({sec.r, sec.g, sec.b, a});
                    rdpq_blitparms_t lance{};
                    lance.s0 = 32; lance.t0 = 16; lance.width = 32; lance.height = 16;
                    lance.cx = 16; lance.cy = 8;
                    lance.scale_x = 1.45F + static_cast<float>(tick) * 0.08F;
                    lance.scale_y = 0.95F;
                    lance.filtering = true;
                    rdpq_sprite_blit(board.combat_vfx, static_cast<float>(sx), static_cast<float>(sy), &lance);
                } else {
                    const float slash_boost = (primary_slash && st.style == view::CombatVisualStyle::heavy_cleave) ? 1.40F : 1.08F;
                    rdpq_set_prim_color({pri.r, pri.g, pri.b, a});
                    rdpq_blitparms_t slash{};
                    slash.s0 = 0; slash.t0 = 0; slash.width = 32; slash.height = 32;
                    slash.cx = 16; slash.cy = 16;
                    slash.flip_x = !primary_slash;
                    slash.scale_x = slash_boost + static_cast<float>(tick) * 0.07F;
                    slash.scale_y = (slash_boost + 0.10F) + static_cast<float>(tick) * 0.06F;
                    slash.filtering = true;
                    rdpq_sprite_blit(board.combat_vfx, static_cast<float>(sx), static_cast<float>(sy), &slash);
                    if (primary_slash && st.style == view::CombatVisualStyle::slash_light && tick >= 2) {
                        slash.flip_x = true;
                        slash.flip_y = true;
                        rdpq_sprite_blit(board.combat_vfx, static_cast<float>(sx), static_cast<float>(sy), &slash);
                    }
                }
            }
            // Bright 8-ray impact starburst
            rdpq_set_prim_color({sec.r, sec.g, sec.b, a});
            rdpq_blitparms_t burst{};
            burst.s0 = 32; burst.t0 = 0; burst.width = 32; burst.height = 16;
            burst.cx = 16; burst.cy = 8;
            const float bs = (st.high_impact ? 0.90F : 0.68F) + static_cast<float>(tick) * 0.11F;
            burst.scale_x = bs; burst.scale_y = bs * 1.55F;
            burst.filtering = true;
            rdpq_sprite_blit(board.combat_vfx, static_cast<float>(sx), static_cast<float>(sy), &burst);
            ui_flat();
        }
    }
    // Contextual compass badge when player rotates the 4-way camera (kept clear of bottom threat/loot pills).
    if (camera_yaw_step != 0 && !combat.active && battle_ui.phase == BattleUiPhase::board) {
        static constexpr const char* kCompass[4] = {"N", "W", "S", "E"};
        const bool bottom_busy = board.game.snapshot().collecting_loot || board.threat.pinned() != 0U || board.threat.showing_all();
        const int cy = bottom_busy ? 178 : 206;
        ui_panel(286, cy, 26, 24);
        display_glyphs(296, cy + 6, kCompass[camera_yaw_step & 3], kUiGold, 1);
    }
    // Floating 3D-projected tactical board popups for heals & board abilities.
    for (auto& popup : board.popups) {
        if (!popup.active || frame_count < popup.started) continue;
        const std::uint32_t age = frame_count - popup.started;
        const float u = std::clamp(static_cast<float>(age) / 36.0F, 0.0F, 1.0F);
        const int rise = combat.reduced_motion ? 8 : static_cast<int>(std::round(18.0F * u * (2.0F - u)));
        const auto pos = camera->getScreenPos({
            static_cast<float>(popup.x) / scale,
            static_cast<float>(popup.y) / scale,
            static_cast<float>(popup.z) / scale
        });
        if (!(pos.x >= 0.0F && pos.x < 320.0F && pos.y >= 0.0F && pos.y < 240.0F)) continue;
        if (popup.kind == PopupKind::restore && age < 18U && !combat.reduced_motion) {
            const int hx = std::clamp(static_cast<int>(pos.x), 24, 296);
            const int hy = std::clamp(static_cast<int>(pos.y) + 6 - static_cast<int>(age) / 2, 20, 218);
            const int rad = 6 + static_cast<int>(age) / 3;
            const std::uint8_t ha = static_cast<std::uint8_t>(std::clamp(235 - static_cast<int>(age) * 11, 40, 235));
            const color_t hc = {144, 250, 184, ha};
            ui_rectangle(hx - rad - 1, hy - 1, 3, 3, hc);
            ui_rectangle(hx + rad - 1, hy - 1, 3, 3, hc);
            ui_rectangle(hx - 1, hy - rad / 2 - 1, 3, 3, {255, 250, 198, ha});
            ui_rectangle(hx - 1, hy + rad / 2 - 1, 3, 3, hc);
        }
        const int px = std::clamp(static_cast<int>(pos.x) - 10, 8, 288);
        const int py = std::clamp(static_cast<int>(pos.y) - 10 - rise, 10, 210);
        char text[16]{};
        if (popup.kind == PopupKind::restore) std::snprintf(text, sizeof text, "+%d", popup.amount);
        else if (popup.kind == PopupKind::miss) std::snprintf(text, sizeof text, "%s", ui(console::Message::miss));
        else if (popup.amount > 0) std::snprintf(text, sizeof text, "-%d", popup.amount);
        else std::snprintf(text, sizeof text, "0");
        const color_t col = popup.kind == PopupKind::restore
            ? color_t{120, 242, 152, 255}
            : (popup.kind == PopupKind::hit ? color_t{255, 224, 118, 255} : color_t{210, 224, 240, 255});
        P64::Debug::printStart();
        display_glyphs(px + 1, py + 1, text, {12, 16, 24, 255}, 2);
        display_glyphs(px, py, text, col, 2);
    }
    rdpq_mode_pop();
}

void draw_biome_horizon_haze() {
    if (combat.active) return;
    // Subtle 18px atmospheric top-edge glow complements hardware RDP Z-depth fog.
    color_t tint{246, 232, 194, 255};
    if (board.ambient_style == gp::BoardParticles::AmbientStyle::forest) {
        tint = {196, 224, 222, 255};
    } else if (board.ambient_style == gp::BoardParticles::AmbientStyle::watch) {
        tint = {244, 184, 126, 255};
    } else if (board.ambient_style == gp::BoardParticles::AmbientStyle::keep) {
        tint = {184, 204, 228, 255};
    }
    rdpq_mode_push();
    ui_gradient_rect(0, 0, 320, 18, {tint.r, tint.g, tint.b, 20}, {tint.r, tint.g, tint.b, 0});
    rdpq_mode_pop();
}

void draw_screen_fade_transition() {
    if (!shell.screen_fade_primed) {
        shell.last_drawn_phase = shell.phase;
        shell.last_drawn_stage = shell.stage_index;
        shell.screen_fade_primed = true;
        return;
    }
    if (shell.phase != shell.last_drawn_phase || shell.stage_index != shell.last_drawn_stage) {
        shell.last_drawn_phase = shell.phase;
        shell.last_drawn_stage = shell.stage_index;
        if (!combat.reduced_motion) {
            shell.screen_fade_started = frame_count;
            shell.screen_fade_active = true;
        }
    }
    if (combat.reduced_motion) shell.screen_fade_active = false;
    if (!shell.screen_fade_active) return;
    const std::uint32_t age = frame_count >= shell.screen_fade_started
        ? (frame_count - shell.screen_fade_started) : 0U;
    if (age >= 10U) {
        shell.screen_fade_active = false;
        return;
    }
    const float rem = 1.0F - static_cast<float>(age) / 10.0F;
    const std::uint8_t alpha = static_cast<std::uint8_t>(std::clamp(
        static_cast<int>(std::round(212.0F * rem * rem)), 0, 212));
    if (alpha < 6U) return;
    rdpq_mode_push();
    ui_flat();
    ui_rectangle(0, 0, 320, 240, {8, 12, 18, alpha});
    rdpq_mode_pop();
}

void onSceneDraw2D() {
    board_timing_end_submission();
    if (shell.phase != ShellPhase::battle) {
        draw_shell();
        draw_screen_fade_transition();
        return;
    }
    if (auto* plate = current_dialogue_plate()) {
        draw_dialogue_plate(plate);
        draw_battle_ui({});
        draw_screen_fade_transition();
        return;
    }
    draw_biome_horizon_haze();
    if (stage_overview.active()) {
        if (overview_full_map && stage_overview.blend() < 16384) draw_overview_guides();
        draw_formation_map();
        ui_button_hint(232, 216, "A", ui(console::Message::begin));
        draw_screen_fade_transition();
        return;
    }
    const auto aim = target_forecast();
    if (board.game.snapshot().deploying && !battle_moment.active && !conversation_menu.active()) draw_formation_map();
    draw_unit_health_bars(aim);
    draw_combat_stage_2d();
    draw_battle_ui(aim);
    draw_screen_fade_transition();
    if (!debug_hud) return;
    Debug::printStart();
    if (combat.active) {
        std::int16_t left_health = combat.attacker_health_before;
        std::int16_t right_health = combat.defender_health_before;
        const char* result = "DRONE CAMERA";
        int amount = 0;
        if (combat.phase == CombatPhase::first_strike) {
            if (combat.phase_ticks >= 30U) right_health = combat.defender_health_after;
            result = combat.first_missed ? "MISS" : "HIT";
            amount = combat.first_damage;
        } else if (combat.phase == CombatPhase::counter) {
            right_health = combat.defender_health_after;
            if (combat.phase_ticks >= 30U) left_health = combat.attacker_health_after;
            result = combat.counter_missed ? "COUNTER MISS" : "COUNTER HIT";
            amount = combat.counter_damage;
        } else if (combat.phase == CombatPhase::returning) {
            left_health = combat.attacker_health_after;
            right_health = combat.defender_health_after;
            result = "RETURN";
        }
        Debug::printf(
            6, 7, "LEFT %dHP        RIGHT %dHP", left_health,
            right_health
        );
        if (amount > 0) {
            Debug::printf(6, 19, "%s -%d   B SKIP  R FAST", result, amount);
        } else {
            Debug::printf(6, 19, "%s   B SKIP  R FAST", result);
        }
        return;
    }
    Debug::printf(
        6, 7, "STAGE %lu  R%lu  LEAD %dHP  %dFPS",
        static_cast<unsigned long>(shell.stage_index + 1U),
        static_cast<unsigned long>(board.game.snapshot().round + 1U),
        board.rowan_health,
        static_cast<int>(VI::SwapChain::getFPS())
    );
    Debug::printf(
        6, 19, "P%u %d,%d %s  A MOVE Z ACTION",
        static_cast<unsigned>(board.game.active_player() + 1U),
        board.game.cursor(board.game.active_player()).x,
        board.game.cursor(board.game.active_player()).y,
        board.game.selected(board.game.active_player()) == 0
            ? "READY" : "SELECTED"
    );
}

}  // namespace P64::GlobalScript::C47524E444C454F4
