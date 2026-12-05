// SPDX-License-Identifier: MIT
#include <grandleon/game_content/compiler.hpp>
#include <grandleon/game_content/source_project.hpp>
#include <grandleon/client/campaign_session.hpp>
#include <grandleon/campaign_runtime/character_rules.hpp>
#include <grandleon/campaign_runtime/battle_experience.hpp>
#include <grandleon/storage/memory_storage.hpp>
#include <algorithm>
#include <iostream>
#include <fstream>
#include <iterator>

namespace gc = grandleon::game_content;
namespace pf = grandleon::package_format;
namespace pr = grandleon::package_runtime;
namespace cr = grandleon::campaign_runtime;
namespace camp = grandleon::campaign;
namespace client = grandleon::client;
namespace sim = grandleon::simulation;
namespace storage = grandleon::storage;
namespace core = grandleon::core;
int failures = 0;
void check(bool yes, const char* message) { if (!yes) { ++failures; std::cerr << "FAIL: " << message << '\n'; } }

gc::GameSource source() {
    gc::GameSource s;
    s.game_id[0] = 47;
    s.title = "Personal characters";
    s.required_engine = {{0,1,0},{0,1,99}};
    s.weapon_types = {{10,"Sword",{11}}, {11,"Focus"}, {12,"Bow"}};
    s.classes = {{30,"Knight",{8,2,20,0,3},{10}}, {31,"Mage",{8,2,20,0,3},{11}}};
    for (auto& c : s.classes) c.states_allowed_weapon_types = true;
    s.weapons = {{40,"Sword",10,2,1,1}, {41,"Focus",11,2,1,1}, {42,"Loot sword",10,5,1,2}, {43,"Bow",12,5,2,3}};
    s.unit_types = {{60,"Scholar",31,80,{41},{}}, {61,"Enemy",30,81,{40},{}}};
    s.maps = {{70,"Field",4,3,std::vector<std::uint64_t>(12,1)}};
    s.factions = {{80,"Allies"},{81,"Enemies"}};
    s.objectives = {{90,"Win",gc::ObjectiveKind::defeat_all_opponents}};
    s.encounters = {{100,"First",70,{90},{{1000,201,201,60,gc::EncounterSide::first,0,0},{1001,202,202,60,gc::EncounterSide::first,0,1},{1002,301,0,61,gc::EncounterSide::second,3,0}}}};
    s.campaigns = {{110,"Campaign",111,{{111,gc::CampaignNodeKind::encounter,100,{}, {113}, {{112,1,gc::ConditionCombinator::all,{{gc::CampaignPredicateKind::objective_result,90,gc::ObjectiveOutcome::satisfied}}}}},{112,gc::CampaignNodeKind::terminal},{113,gc::CampaignNodeKind::terminal}},{{201,"Lia",60,0},{202,"Mira",60,0}}}};
    auto& hero=s.campaigns[0].roster[0];
    hero.weapon_affinities={10,11}; hero.states_weapon_affinities=true;
    hero.starting_weapons={40}; hero.states_starting_weapons=true;
    hero.defeat_policy=gc::DefeatPolicy::withdraw;
    s.campaigns[0].grants={{0,1,0,42},{0,1,0,43}};
    return s;
}
pf::LoadedPackage package(const gc::GameSource& s) {
    auto compiled=gc::compile(s);
    check(bool(compiled),"source compiles");
    for(const auto& d:compiled.diagnostics) std::cerr<<gc::diagnostic_name(d.code)<<" "<<d.path<<'\n';
    if(!compiled)return {};
    auto loaded=pf::load_mock_package(compiled.package,{{0,1,0},pf::TargetProfile::desktop,0,64,10000});
    check(bool(loaded),"package loads"); return loaded.package;
}
void begin(client::CampaignSession& session, bool expected_resume=false) {
    client::SlotFailure failure;bool refused=false,resumed=false;
    check(session.begin(failure,refused,resumed)==client::CampaignSessionError::none,"session begins");
    check(!refused && resumed==expected_resume,"save resumes without refusal");
}
const sim::UnitDefinition* hero(const client::CampaignSession::PreparedBoard& board) {
    const auto id=board.encounter.binding.battle_of(camp::PersistentEntityId{1}).value;
    for(const auto& unit:board.encounter.encounter.definition.units)if(unit.id==id)return &unit;
    return nullptr;
}
void equipment_and_resume() {
    auto p=package(source());storage::MemorySlotStorage device;client::PackageBoards boards{p};
    client::CampaignSessionOptions options;options.slot="personal";
    client::CampaignSession session{p,110,boards,device,options};begin(session);
    auto board=session.prepare_board();check(board.error==client::CampaignSessionError::none,"personal board prepares");
    check(hero(board)&&hero(board)->weapon_ids==std::vector<sim::ContentId>{40},"Mage role keeps personal sword kit");
    check(bool(sim::create_encounter(board.encounter.encounter.definition)),"personal weapon definitions resolve into a playable board");
    const camp::DefinitionRef loot{p.game_id,core::ContentCategory::weapon,42}, bow{p.game_id,core::ContentCategory::weapon,43}, sword{p.game_id,core::ContentCategory::weapon,40};
    check(session.give_item({1},bow).error==client::ManagementError::disallowed_weapon,"unsupported family refuses usable gift");
    check(session.store().size()==2,"rejected gift leaves unrestricted shared store intact");
    check(bool(session.give_item({1},loot)),"personal sword affinity accepts sword outside class");
    board=session.prepare_board();
    check(hero(board)&&hero(board)->weapon_ids==std::vector<sim::ContentId>({40,42}),"new loot enters usable loadout");
    check(bool(sim::create_encounter(board.encounter.encounter.definition)),"inventory-only weapon and advantage definitions resolve lazily");
    check(bool(session.take_item({1},sword)),"personal starting weapon returns to shared store");
    board=session.prepare_board();check(hero(board)&&hero(board)->weapon_ids==std::vector<sim::ContentId>{42},"removed personal kit does not regenerate");
    options.resume=true;client::CampaignSession resumed{p,110,boards,device,options};begin(resumed,true);
    board=resumed.prepare_board();check(hero(board)&&hero(board)->weapon_ids==std::vector<sim::ContentId>{42},"saved personal inventory reopens unchanged");
    check(bool(resumed.give_item({2},bow)),"absent affinities preserve legacy runtime permission");
    board=resumed.prepare_board();check(bool(sim::create_encounter(board.encounter.encounter.definition)),"legacy inventory weapon also resolves if absent from initial map kits");
    auto empty=source();empty.campaigns[0].roster[0].starting_weapons.clear();empty.campaigns[0].roster[0].weapon_affinities.clear();
    auto ep=package(empty);client::PackageBoards eb{ep};storage::MemorySlotStorage ed;
    options.resume=false;client::CampaignSession es{ep,110,eb,ed,options};begin(es);
    auto unarmed=es.prepare_board();check(hero(unarmed)&&hero(unarmed)->weapon_ids.empty()&&hero(unarmed)->power==0,"explicit empty personal kit is unarmed without role weapon power");
}
void compiler_and_decoder() {
    auto s=source();auto p=package(s);auto read=pr::load_campaign(p,110);
    check(bool(read)&&read.definition.members[0].rules.weapon_affinities==std::vector<std::uint64_t>({10,11}),"multiple affinities round-trip");
    check(read.definition.members[0].rules.starting_weapons==std::vector<std::uint64_t>{40},"personal kit round-trips");
    const auto* section=p.find(pf::SectionType::member_rules);
    check(section&&(section->flags&pf::section_flag_required)!=0,"rule-bearing section is required");
    auto legacy=s;auto& m=legacy.campaigns[0].roster[0];m.weapon_affinities.clear();m.states_weapon_affinities=false;m.starting_weapons.clear();m.states_starting_weapons=false;m.defeat_policy=gc::DefeatPolicy::inherit;
    const auto before=gc::compile(legacy).package;auto old=package(legacy);check(old.find(pf::SectionType::member_rules)==nullptr,"absent rules emit no extension");
    check(before==gc::compile(legacy).package,"legacy package deterministic byte identity");
    auto invalid=s;invalid.campaigns[0].roster[0].weapon_affinities={11};check(!gc::compile(invalid),"personal kit must match personal permission");
    invalid=s;invalid.unit_types[1].starting_weapons={41};check(!gc::compile(invalid),"personal override never bypasses enemy class validation");
    invalid=s;invalid.campaigns[0].roster[0].defeat_policy=static_cast<gc::DefeatPolicy>(255);check(!gc::compile(invalid),"programmatic invalid policy rejected");
    invalid=s;invalid.campaigns[0].roster[0].weapon_affinities={10,10};check(!gc::compile(invalid),"duplicate affinities rejected");
    invalid=s;invalid.campaigns[0].roster[0].starting_weapons={999};check(!gc::compile(invalid),"unknown personal weapon rejected");
    const auto* record=p.find(pf::SectionType::member_rules,110);if(!record)return;
    for (const std::uint32_t flags : {0U, 2U, 3U}) {
        auto bad=p;
        for (auto& entry:bad.sections) if(entry.type==pf::SectionType::member_rules)entry.flags=flags;
        check(!pr::load_campaign(bad,110),"personal rule section must be required without unknown flags");
    }
    {auto bad=p;for(auto& entry:bad.sections)if(entry.type==pf::SectionType::member_rules)entry.records[0].stable_id=999;
        check(!pr::load_campaign(bad,110),"orphan personal rule records cannot be silently ignored");}
    const auto offset=record->payload_offset;
    for(const std::uint8_t flags:{std::uint8_t{0},std::uint8_t{8},std::uint8_t{255}}){auto bad=p;bad.bytes[offset+10]=flags;check(!pr::load_campaign(bad,110),"unknown or empty flags rejected");}
    {auto bad=p;bad.bytes[offset]=255;bad.bytes[offset+1]=255;check(!pr::load_campaign(bad,110),"hostile row count bounded");}
    {auto bad=p;bad.bytes[offset+11]=255;bad.bytes[offset+12]=255;check(!pr::load_campaign(bad,110),"hostile affinity count bounded");}
    {auto bad=p;bad.bytes[offset+2]=0;bad.bytes[offset+3]=0;check(!pr::load_campaign(bad,110),"unknown member rejected");}
    {auto bad=p;bad.bytes[offset+13]=99;check(!pr::load_campaign(bad,110),"unknown affinity reference rejected");}
    {auto bad=p;bad.bytes[offset+21]=10;check(!pr::load_campaign(bad,110),"duplicate affinity payload rejected");}
    {auto bad=p;bad.bytes[offset+record->payload_size-1]=9;check(!pr::load_campaign(bad,110),"invalid serialized defeat enum rejected");}
}
void defeat_commands_and_outcomes() {
    for(const auto policy:{gc::DefeatPolicy::permanent,gc::DefeatPolicy::withdraw,gc::DefeatPolicy::lose_battle}) {
        auto s=source();s.campaigns[0].roster[0].defeat_policy=policy;
        auto p=package(s);storage::MemorySlotStorage device;client::PackageBoards boards{p};client::CampaignSessionOptions options;options.slot="loss";
        client::CampaignSession session{p,110,boards,device,options};begin(session);
        auto board=session.prepare_board();auto definition=board.encounter.encounter.definition;
        auto id=board.encounter.binding.battle_of({1}).value;
        for(auto& unit:definition.units){if(unit.id==id){unit.health=1;unit.position={2,0};}}
        // Enemy attack is legal after the first side waits. A second ally lives.
        auto created=sim::create_encounter(definition);check(bool(created),"loss fixture starts");if(!created)continue;
        client::BattleReport report;
        auto waiting=created.encounter.apply({sim::CommandType::wait,id,{},0});check(bool(waiting),"hero yields a real turn");
        sim::UnitId enemy=0;for(const auto& u:definition.units)if(u.side==sim::Side::second)enemy=u.id;
        auto attack=created.encounter.apply({sim::CommandType::attack,enemy,{},id});check(bool(attack),"enemy actually defeats named hero");
        report.events=attack.events;report.final_snapshot=created.encounter.snapshot();report.objectives=report.final_snapshot.objectives;report.canonical_hash=created.encounter.canonical_hash();report.outcome=report.final_snapshot.outcome;
        if(policy==gc::DefeatPolicy::lose_battle){
            check(report.outcome==sim::Outcome::second_side_won,"required hero loses while another ally survives");
            check(report.objectives[0].state==sim::ObjectiveState::failed,"authored goal fails for authored defeat route");
        }else{
            check(report.outcome==sim::Outcome::ongoing,"ordinary casualty does not end a live battle");
            // Commit a finished report with the same real casualty to inspect
            // persistent consequences independently of the remaining fight.
            report.outcome=sim::Outcome::first_side_won;
            report.objectives[0].state=sim::ObjectiveState::satisfied;
        }
        client::BattleAftermath aftermath;check(session.commit_battle(report,aftermath)==client::CampaignSessionError::none,"casualty commits through shared campaign path");
        const bool permanent=policy==gc::DefeatPolicy::permanent;
        check(session.roster()[0].availability==(permanent?camp::Availability::dead:camp::Availability::available),"per-member permanent versus withdrawal retained");
        check(aftermath.completion.target.stable_id==(policy==gc::DefeatPolicy::lose_battle?113:112),"defeat follows existing authored branch");
        check(session.save()==storage::StorageError::none,"casualty saves without new save format");
        options.resume=true;client::CampaignSession resumed{p,110,boards,device,options};begin(resumed,true);
        check(resumed.roster()[0].availability==session.roster()[0].availability,"casualty policy survives reopen");
    }
    sim::EncounterDefinition def;def.width=3;def.height=1;
    def.units={{1,60,sim::Side::first,{0,0},1,1},{2,61,sim::Side::second,{1,0},20,20},{3,60,sim::Side::first,{2,0},20,1}};
    def.units[0].defeat_ends_battle=true;
    def.objectives={{90,sim::ObjectiveKind::defeat_target,sim::Side::first,1}};
    auto battle=sim::create_encounter(def);check(bool(battle),"conflicting objective fixture is valid");
    if(battle){check(bool(battle.encounter.apply({sim::CommandType::wait,1,{},0})),"conflict fixture yields turn");check(bool(battle.encounter.apply({sim::CommandType::attack,2,{},1})),"conflict attack accepted");check(battle.encounter.snapshot().outcome==sim::Outcome::second_side_won,"required loss takes precedence over an objective satisfied by same defeat");}
}

void personal_inventory_save_mode_is_checked_without_overwriting() {
    for (const bool carried : {false, true}) {
        auto authored = source();
        authored.campaigns[0].grants.clear();
        if (carried) {
            authored.campaigns[0].inventory_mode = gc::InventoryMode::carried;
            authored.encounters[0].inventory_mode = gc::InventoryMode::carried;
            authored.unit_types[0].states_carry_capacity = true;
            authored.unit_types[0].carry_capacity = 2;
        }
        const auto p = package(authored);
        client::PackageBoards boards{p};
        storage::MemorySlotStorage device;
        client::CampaignSessionOptions options;
        options.slot = "inventory-mode";
        client::CampaignSession initial{p, 110, boards, device, options};
        begin(initial);
        check(initial.save() == storage::StorageError::none, "initial campaign saves");
        const auto checkpoint = camp::load_campaign(device.read(options.slot).bytes, {});
        check(bool(checkpoint), "initial checkpoint decodes");
        auto save = checkpoint.save;
        check(save.carried_inventory == carried, "new campaign records its ownership rules");
        if (carried) {
            const camp::DefinitionRef sword{p.game_id, core::ContentCategory::weapon, 40};
            check(initial.take_item({1}, sword).error == client::ManagementError::shared_supplies_disabled,
                  "personal equipment cannot be sent to shared supplies");
            check(initial.give_item({2}, sword).error == client::ManagementError::shared_supplies_disabled,
                  "distant characters cannot receive equipment through shared supplies");
            check(device.read(options.slot).bytes == camp::save_campaign(save),
                  "refused shared transfers do not alter checkpoint");
        }
        const auto correct = camp::save_campaign(save);
        check(device.write(options.slot, correct) == storage::StorageError::none, "matching checkpoint writes");
        options.resume = true;
        client::CampaignSession matching{p, 110, boards, device, options};
        begin(matching, true);
        save.carried_inventory = !carried;
        const auto incompatible = camp::save_campaign(save);
        check(device.write(options.slot, incompatible) == storage::StorageError::none, "opposite-mode checkpoint writes");
        client::CampaignSession mismatched{p, 110, boards, device, options};
        client::SlotFailure failure;
        bool refused = false, resumed = false;
        check(mismatched.begin(failure, refused, resumed) == client::CampaignSessionError::incompatible_inventory_save,
              "mode mismatch stops the session instead of founding a replacement");
        check(refused && !resumed, "incompatible ownership is a refused resume");
        check(device.read(options.slot).bytes == incompatible, "refusal preserves exact checkpoint bytes");
    }
}


void a_member_with_an_empty_pack_enters_battle_unarmed() {
    auto authored = source();
    auto& mage = authored.classes[1];
    mage.allowed_weapon_types.clear();
    mage.states_allowed_weapon_types = false;
    authored.campaigns.front().grants.clear();
    authored.campaigns.front().inventory_mode = gc::InventoryMode::carried;
    authored.encounters.front().inventory_mode = gc::InventoryMode::carried;
    const auto p = package(authored);

    // Mira has no personal overrides. Her role starts with a focus worth two
    // power, but the campaign no longer has that weapon in her pack.
    const camp::PersistentEntityId mira{2};
    camp::CampaignState state;
    state.units.push_back({mira, {p.game_id, core::ContentCategory::unit_type, 60},
                           camp::Availability::available});
    auto board = cr::load_encounter_for_campaign(p, 110, 100, state, {{202, mira}});
    check(bool(board), "the campaign accepts a carried hero with an empty pack");
    if (!board) return;
    const auto battle = sim::create_encounter(board.encounter.definition);
    check(bool(battle), "the hero with an empty pack takes the field");
    if (!battle) return;

    const auto snapshot = battle.encounter.snapshot();
    const auto id = board.binding.battle_of(mira).value;
    const auto placed = std::find_if(snapshot.units.begin(), snapshot.units.end(),
        [id](const auto& unit) { return unit.id == id; });
    check(placed != snapshot.units.end() && placed->carried_inventory.empty() &&
          placed->weapon_ids.empty() && placed->power == 0,
          "losing the last weapon removes its power even when the class can use every family");
}

void malformed_personal_inventory_metadata_is_refused() {
    auto authored = source();
    authored.campaigns[0].grants.clear();
    authored.campaigns[0].inventory_mode = gc::InventoryMode::carried;
    authored.encounters[0].inventory_mode = gc::InventoryMode::carried;
    authored.unit_types[0].states_carry_capacity = true;
    authored.unit_types[0].carry_capacity = 2;
    authored.unit_types[1].drop_gold = 11;
    const auto good = package(authored);
    check(bool(pr::load_campaign(good, 110)), "complete physical inventory metadata loads");
    auto bad = good;
    const auto role = bad.find(pf::SectionType::unit_loot, 60);
    check(role != nullptr, "personal rules record exists");
    if (!role) return;
    bad.bytes[role->payload_offset + 1] = 65;
    check(!pr::load_campaign(bad, 110), "out-of-range capacity in package is refused");
    bad = good;
    for (auto& section : bad.sections) if (section.type == pf::SectionType::unit_loot) section.flags = 0;
    check(!pr::load_campaign(bad, 110), "equipment rules cannot be optional for older players");
    bad = good;
    for (auto& section : bad.sections) if (section.type == pf::SectionType::unit_loot) section.records[0].stable_id = 9999;
    check(!pr::load_campaign(bad, 110), "orphan archetype rules are refused");
    bad = good;
    bad.sections.erase(std::remove_if(bad.sections.begin(), bad.sections.end(), [](const auto& section) {
        return section.type == pf::SectionType::currencies;
    }), bad.sections.end());
    check(!pr::load_campaign(bad, 110), "gold reward requires a currency definition");
    bad = good;
    bad.sections.erase(std::remove_if(bad.sections.begin(), bad.sections.end(), [](const auto& section) {
        return section.type == pf::SectionType::encounter_inventory;
    }), bad.sections.end());
    check(!pr::load_campaign(bad, 110), "campaign cannot silently enter an encounter with different ownership rules");
    bad = good;
    bad.sections.erase(std::remove_if(bad.sections.begin(), bad.sections.end(), [](const auto& section) {
        return section.type == pf::SectionType::campaign_inventory;
    }), bad.sections.end());
    check(!pr::load_campaign(bad, 110), "carried encounter cannot silently resume as legacy campaign");
    auto standalone = authored;
    standalone.campaigns.clear();
    standalone.encounters[0].inventory_mode = static_cast<gc::InventoryMode>(2);
    check(!gc::compile(standalone), "standalone invalid mode is refused rather than omitted");
}

void starting_progression_and_resume() {
    auto authored = source();
    const auto strength = static_cast<std::size_t>(core::StartingStat::strength);
    const auto health = static_cast<std::size_t>(core::StartingStat::health);
    auto& home = authored.unit_types.front();
    home.starting_stats.ranges[strength] = {1, 4};
    home.growth.chance[static_cast<std::size_t>(camp::GrowableStat::health)] = 100;
    auto& foe = authored.unit_types.back();
    foe.starting_stats.ranges[health] = {2, 4};
    foe.starting_stats.vary_enemies = true;
    authored.campaigns.front().roster[1].start = {3, true};
    authored.encounters.front().enemy_levels = {2, 1};

    const auto p = package(authored);
    const auto roles = pr::load_campaign(p, 110);
    check(roles && roles.definition.members[1].start.level == 3 &&
        roles.definition.members[1].start.fixed_stats, "named character start metadata round-trips");
    client::PackageBoards boards{p};
    storage::MemorySlotStorage device;
    client::CampaignSessionOptions options;
    options.slot = "rolled";
    options.local_players = 1;
    options.starting_stat_seed = 4187;
    client::CampaignSession session{p, 110, boards, device, options};
    begin(session);
    const auto board = session.prepare_board();
    const auto* first = hero(board);
    check(first && first->strength == 2 + core::roll_starting_stats(
        home.starting_stats.ranges, options.starting_stat_seed, 1)[strength],
        "founding character receives its own seeded starting roll");
    if (!first) return;
    const auto expected_strength = first->strength;
    const auto find_unit = [](const auto& units, auto id) {
        return std::find_if(units.begin(), units.end(), [id](const auto& unit) { return unit.id == id; });
    };
    const auto& definition = board.encounter.encounter.definition;
    const auto second = find_unit(definition.units, board.encounter.binding.battle_of({2}).value);
    check(second != definition.units.end() && second->strength == 2 && second->health == 10,
        "fixed character uses the exact baseline and earns only level-three growth");
    const auto company = session.roster();
    check(company.size() == 2 && company[1].progression.level == 3 &&
        company[1].progression.experience == 200, "level-three start carries the cumulative XP");

    const auto created = sim::create_encounter(definition);
    check(bool(created), "varied enemy board starts");
    if (!created) return;
    const auto solo = created.encounter.snapshot();
    const auto enemy = find_unit(solo.units, 1002U);
    check(enemy != solo.units.end() && enemy->maximum_health >= 10 && enemy->maximum_health <= 12,
        "leveled enemy rolls within its authored limits");

    check(session.save() == storage::StorageError::none, "starting rolls save through the usual campaign slot");
    options.resume = true;
    options.starting_stat_seed = 822;
    client::CampaignSession resumed{p, 110, boards, device, options};
    begin(resumed, true);
    const auto resumed_board = resumed.prepare_board();
    const auto* restored = hero(resumed_board);
    const auto checkpoint = camp::load_campaign(device.read(options.slot).bytes, {});
    check(restored && restored->strength == expected_strength && checkpoint &&
        cr::starting_seed(checkpoint.save.state, p.game_id) == 4187,
        "resume preserves the seed and starting rolls despite starting a new process seed");

    options.resume = false;
    options.local_players = 2;
    options.slot = "rolled-duo";
    client::PackageBoards duo_boards{p, 2};
    client::CampaignSession duo{p, 110, duo_boards, device, options};
    begin(duo);
    const auto duo_board = duo.prepare_board();
    const auto two_players = sim::create_encounter(duo_board.encounter.encounter.definition);
    check(bool(two_players), "2P exact enemy board starts");
    if (!two_players) return;
    const auto duo_snapshot = two_players.encounter.snapshot();
    const auto plain_enemy = find_unit(duo_snapshot.units, 1002U);
    check(plain_enemy != duo_snapshot.units.end() && plain_enemy->maximum_health == 8,
        "the 2P level-one override keeps exact enemy stats even with variation enabled");

    authored.unit_types[0].starting_stats.ranges[strength] = {3, 1};
    check(!gc::compile(authored), "the compiler refuses reversed starting ranges");
}

void battle_only_ally() {
    auto authored = source();
    auto& battle = authored.encounters.front();
    gc::Placement ally{1003, 303, 0, 60, gc::EncounterSide::first, 2, 0};
    ally.battle_only = true;
    ally.local_player = 2;
    ally.minimum_players = 2;
    battle.placements.push_back(ally);
    authored.classes[0].base_stats.health = 1;
    authored.classes[0].base_stats.defense = 0;

    auto invalid = authored;
    invalid.encounters[0].placements.back().battle_only = false;
    invalid.encounters[0].placements.back().minimum_players = 1;
    check(!gc::compile(invalid), "a missing member does not implicitly create a battle-only ally");
    invalid = authored;
    invalid.encounters[0].placements.back().source_key_id = 202;
    check(!gc::compile(invalid), "a temporary ally cannot claim a roster member's source key");
    invalid = authored;
    invalid.encounters[0].deployment = {98, {}, 2};
    check(!gc::compile(invalid), "a battle-only ally does not make a roster cap of two meaningful");

    auto next_battle = battle;
    next_battle.id = 101;
    next_battle.placements.pop_back();
    authored.encounters.push_back(next_battle);
    auto& next = authored.campaigns[0].nodes[1];
    next.kind = gc::CampaignNodeKind::encounter;
    next.encounter_id = next_battle.id;
    next.unconditional_targets = {113};
    authored.campaigns[0].player_mode = gc::LocalPlayerMode::choice;
    const auto p = package(authored);
    const auto solo = pr::load_encounter(p, 100);
    check(solo && solo.definition.units.size() == 3, "the co-op extra is absent in solo");

    storage::MemorySlotStorage device;
    client::PackageBoards boards{p, 2};
    client::CampaignSessionOptions options;
    options.slot = "temporary";
    options.local_players = 2;
    client::CampaignSession session{p, 110, boards, device, options};
    begin(session);
    const auto prepared = session.prepare_board();
    if (prepared.error != client::CampaignSessionError::none) {
        check(false, "the co-op battle opens with a battle-only ally");
        return;
    }
    const auto& units = prepared.encounter.encounter.definition.units;
    const auto temporary = std::find_if(units.begin(), units.end(),
        [&ally](const auto& unit) { return unit.id == ally.id; });
    check(temporary != units.end() && temporary->local_player == 2 &&
        temporary->weapon_ids == std::vector<sim::ContentId>{41},
        "the temporary ally belongs to Player 2 and uses the archetype weapon");
    check(prepared.encounter.binding.persistent_of({ally.id}).value == 0 &&
        session.management().placeable.size() == 2,
        "the ally is unbound and does not appear in roster deployment");

    auto created = sim::create_encounter(prepared.encounter.encounter.definition);
    check(bool(created), "the co-op board plays");
    if (!created) return;
    const auto strike = created.encounter.apply({sim::CommandType::attack, ally.id, {}, 1002});
    const auto snapshot = created.encounter.snapshot();
    check(strike && snapshot.outcome == sim::Outcome::first_side_won,
        "the temporary ally can win the encounter with a real attack");
    if (snapshot.outcome != sim::Outcome::first_side_won) return;
    client::BattleReport report;
    report.events = strike.events;
    report.final_snapshot = snapshot;
    report.objectives = snapshot.objectives;
    report.canonical_hash = created.encounter.canonical_hash();
    report.outcome = snapshot.outcome;
    client::BattleAftermath aftermath;
    check(session.commit_battle(report, aftermath) == client::CampaignSessionError::none &&
        aftermath.progression.rewards.empty() && aftermath.roster.size() == 2,
        "an extra's battle does not create a persistent character or XP award");
    check(session.save() == storage::StorageError::none, "the following stage checkpoints");
    options.resume = true;
    client::CampaignSession resumed{p, 110, boards, device, options};
    begin(resumed, true);
    const auto resumed_board = resumed.prepare_board();
    check(resumed_board.error == client::CampaignSessionError::none &&
        resumed_board.encounter.encounter.definition.units.size() == 3 && resumed.roster().size() == 2,
        "the temporary ally is gone from the next battle after resuming");
}

int main(){a_member_with_an_empty_pack_enters_battle_unarmed();starting_progression_and_resume();malformed_personal_inventory_metadata_is_refused();personal_inventory_save_mode_is_checked_without_overwriting();compiler_and_decoder();equipment_and_resume();defeat_commands_and_outcomes();battle_only_ally();return failures?1:0;}
