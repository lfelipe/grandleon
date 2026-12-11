// SPDX-License-Identifier: MIT
#include <grandleon/game_content/compiler.hpp>
#include <grandleon/game_content/source_project.hpp>
#include <grandleon/package_format/package.hpp>
#include <grandleon/simulation/encounter.hpp>

// The art library's generated registries. The content reader mirrors the theme
// menu, the character style menu and the terrain keyword table; these are what
// prove the copies agree.
#include "backdrops.h"
#include "styles.h"
#include "themes.h"

#include <algorithm>
#include <array>
#include <iostream>
#include <string>
#include <string_view>

namespace gc = grandleon::game_content;
namespace pf = grandleon::package_format;

namespace {

int failures = 0;

void expect(bool condition, std::string_view message) {
    if (!condition) {
        std::cerr << "FAIL: " << message << '\n';
        ++failures;
    }
}

constexpr std::string_view source = R"json({
  "schemaVersion": "1.5.0",
  "sourceLanguage": "en",
  "packageId": "d05f4dc5-592f-4c6a-9093-f4090a722ffc",
  "gameId": "vertical.demo",
  "title": "Vertical Demo",
  "contentRevision": "1.2.3",
  "translations": [{
    "language":"pt-BR",
    "entries":[{
      "id":"campaigns.demo.members.blue_one.name",
      "source":"Blue One",
      "text":"Azul Um"
    }]
  }],
  "weaponTypes": [{"id":"blade","name":"Blade"}],
  "itemTypes": [{"id":"healing","name":"Healing"}],
  "classes": [{
    "id":"vanguard","name":"Vanguard",
    "baseStats":{"health":20,"strength":7,"defense":6,"movement":5},
    "allowedWeaponTypeIds":["blade"]
  }],
  "factions": [
    {"id":"blue","name":"Blue"},
    {"id":"red","name":"Red"}
  ],
  "unitTypes": [
    {"id":"blue_unit","name":"Blue unit","classId":"vanguard",
     "factionId":"blue","startingWeaponIds":["sword"]},
    {"id":"red_unit","name":"Red unit","classId":"vanguard",
     "factionId":"red","startingWeaponIds":["sword"]}
  ],
  "weapons": [{
    "id":"sword","name":"Sword","weaponTypeId":"blade","power":3,"range":1
  }],
  "items": [{
    "id":"tonic","name":"Tonic","itemTypeId":"healing","stackLimit":5
  }],
  "maps": [{
    "id":"field","name":"Field","width":2,"height":1,
    "terrain":["plain","plain"]
  }],
  "objectives": [{
    "id":"defeat_all_opponents","name":"Defeat all opponents"
  }],
  "campaigns": [{
    "id":"demo","name":"Demo campaign",
    "roster":[{"id":"blue_one","name":"Blue One","unitTypeId":"blue_unit"}],
    "flow":{
      "contractVersion":"1.0.0","entryNodeId":"battle",
      "nodes":[
        {"id":"battle","name":"Battle","kind":"encounter","mapId":"field",
         "objectiveIds":["defeat_all_opponents"],
         "placements":[
           {"id":"blue_1","memberId":"blue_one","unitTypeId":"blue_unit",
            "side":"first","x":0,"y":0},
           {"id":"red_1","unitTypeId":"red_unit","side":"second","x":1,"y":0}
         ],
         "transitions":[{"id":"done","targetNodeId":"end","priority":0}]},
        {"id":"end","name":"End","kind":"terminal","transitions":[]}
      ]
    }
  }]
})json";

bool has_source_diagnostic(
    const gc::SourceParseResult& result,
    gc::SourceDiagnosticCode code
) {
    return std::any_of(
        result.diagnostics.begin(),
        result.diagnostics.end(),
        [code](const gc::SourceDiagnostic& diagnostic) {
            return diagnostic.code == code;
        }
    );
}

std::string source_with(std::string_view needle, std::string_view replacement);

void compiles_canonical_vertical_project() {
    const auto parsed = gc::parse_source_project_json(source);
    expect(static_cast<bool>(parsed), "canonical vertical project parses");
    expect(parsed.source.maps.size() == 1, "map is mapped");
    expect(parsed.source.source_language == "en", "source language is mapped");
    expect(
        parsed.source.translations.size() == 1 &&
            parsed.source.translations.front().language == "pt-BR" &&
            parsed.source.translations.front().entries.front().text == "Azul Um",
        "manual translation catalogs are mapped without replacing source copy"
    );
    expect(parsed.source.factions.size() == 2, "factions are mapped");
    expect(parsed.source.encounters.size() == 1, "encounter node is mapped");
    expect(
        parsed.source.encounters.front().placements.size() == 2,
        "encounter placements are mapped"
    );
    const auto compiled = gc::compile(parsed.source);
    // Said only when it fails, and said by name: a refusal here is a rule this
    // fixture broke, and "canonical vertical project compiles" alone sends the
    // reader looking through every rule the compiler has.
    if (!compiled) {
        for (const gc::Diagnostic& diagnostic : compiled.diagnostics) {
            std::cerr << "  refused: " << gc::diagnostic_name(diagnostic.code)
                      << " at " << diagnostic.path << '\n';
        }
    }
    expect(static_cast<bool>(compiled), "canonical vertical project compiles");
    const auto loaded = pf::load_mock_package(
        compiled.package,
        {{0, 1, 0}, pf::TargetProfile::desktop, 0, 32, 1024}
    );
    expect(static_cast<bool>(loaded), "vertical package loads");
    expect(
        loaded.package.find(
            pf::SectionType::localizations,
            pf::localization_record_id
        ) != nullptr,
        "source language and translations travel in the portable package"
    );
    expect(
        loaded.package.find(pf::SectionType::encounters) != nullptr,
        "vertical package contains encounters"
    );
}

void rejects_unsupported_gameplay() {
    std::string extended{source};
    const std::string needle = R"json("stackLimit":5)json";
    const auto position = extended.find(needle);
    extended.insert(
        position + needle.size(),
        R"json(,"extensions":{"custom":true})json"
    );
    const auto parsed = gc::parse_source_project_json(extended);
    expect(!static_cast<bool>(parsed), "unsupported extension rejects project");
    expect(
        has_source_diagnostic(
            parsed, gc::SourceDiagnosticCode::unsupported_content
        ),
        "unsupported gameplay has stable diagnostic"
    );
}

// Both persistent-state predicates (`worldFlagEquals` and `inventoryAtLeast`)
// compile into the package.
void compiles_a_world_flag_predicate() {
    const std::string needle =
        R"json("targetNodeId":"end","priority":0)json";
    const std::string conditions[] = {
        R"json(,"when":{"kind":"worldFlagEquals","flagId":"heard-him-out","value":true})json",
        R"json(,"when":{"kind":"worldFlagEquals","flagId":"heard-him-out","value":3})json",
        R"json(,"when":{"kind":"inventoryAtLeast","itemId":"tonic","quantity":2})json",
    };
    for (const std::string& condition : conditions) {
        std::string conditional{source};
        const auto position = conditional.find(needle);
        conditional.insert(position + needle.size(), condition);
        const auto parsed = gc::parse_source_project_json(conditional);
        expect(
            static_cast<bool>(parsed),
            "a world-flag or inventory predicate parses rather than being refused"
        );
        expect(
            !has_source_diagnostic(
                parsed, gc::SourceDiagnosticCode::unsupported_content
            ),
            "and earns no unsupported diagnostic on the way"
        );
        const auto compiled = gc::compile(parsed.source);
        expect(
            static_cast<bool>(compiled),
            "and compiles cleanly into a native package"
        );
    }

    // A string world value stays refused: the campaign state's vocabulary is
    // boolean and integer, and hashing a string into a number nobody authored
    // would be answering a question the author did not ask.
    std::string stringy{source};
    stringy.insert(
        stringy.find(needle) + needle.size(),
        R"json(,"when":{"kind":"worldFlagEquals","flagId":"h","value":"yes"})json"
    );
    const auto refused = gc::parse_source_project_json(stringy);
    expect(
        !static_cast<bool>(refused) &&
            has_source_diagnostic(
                refused, gc::SourceDiagnosticCode::unsupported_content
            ),
        "a world flag compared against a string is refused by name"
    );
}

void rejects_malformed_json() {
    const auto parsed = gc::parse_source_project_json("{");
    expect(!static_cast<bool>(parsed), "malformed JSON is rejected");
    expect(
        has_source_diagnostic(parsed, gc::SourceDiagnosticCode::invalid_json),
        "malformed JSON has syntax diagnostic"
    );
}

void instantiates_a_template_without_float_round_tripping() {
    const auto instantiated = gc::instantiate_source_project_json(
        source,
        "a4c74d57-4859-49d3-b44c-53f04451d65f",
        "new.road",
        "The \"New\" Road"
    );
    expect(static_cast<bool>(instantiated), "a canonical template instantiates");
    expect(
        instantiated.json.find(R"json("health": 20)json") !=
            std::string::npos &&
            instantiated.json.find("20.0") == std::string::npos,
        "template integers remain integer tokens"
    );
    expect(
        instantiated.json.find(R"json("title": "The \"New\" Road")json") !=
            std::string::npos,
        "template strings are escaped"
    );
    const auto parsed = gc::parse_source_project_json(instantiated.json);
    expect(static_cast<bool>(parsed), "the instantiated template parses again");

    const auto malformed = gc::instantiate_source_project_json(
        "{", "a4c74d57-4859-49d3-b44c-53f04451d65f", "new.road", "New"
    );
    expect(!malformed, "a malformed template is refused");
    expect(
        !malformed.diagnostics.empty() &&
            malformed.diagnostics.front().code ==
                gc::SourceDiagnosticCode::invalid_json,
        "a malformed template keeps its source diagnostic"
    );
}

void updates_one_map_cell_without_retyping_the_project() {
    const auto updated = gc::update_source_map_cell_json(
        source, "field", 1, 0, "forest"
    );
    expect(static_cast<bool>(updated), "a canonical map cell is editable");
    expect(
        updated.json.find(R"json("terrain": [
        "plain",
        "forest")json") != std::string::npos,
        "only the selected terrain cell changes"
    );
    expect(
        updated.json.find("20.0") == std::string::npos &&
            updated.json.find(R"json("health": 20)json") !=
                std::string::npos,
        "map editing preserves unrelated integer tokens"
    );
    const auto parsed = gc::parse_source_project_json(updated.json);
    expect(static_cast<bool>(parsed), "an edited project parses again");
    expect(
        parsed && parsed.source.maps.front().terrain_kinds.size() == 2 &&
            parsed.source.maps.front().terrain_kinds[1] == 2,
        "the edited terrain reaches the native presentation mapping"
    );

    const auto outside = gc::update_source_map_cell_json(
        source, "field", 2, 0, "forest"
    );
    expect(!outside, "a cell outside the map is refused");
    expect(outside.json.empty(), "a refused edit returns no partial source");
    expect(
        !outside.diagnostics.empty() &&
            outside.diagnostics.front().path == "$.maps[0].terrain",
        "an out-of-map edit points at the terrain field"
    );

    const auto missing = gc::update_source_map_cell_json(
        source, "elsewhere", 0, 0, "forest"
    );
    expect(!missing, "an unknown map is refused");
    expect(
        !missing.diagnostics.empty() &&
            missing.diagnostics.front().path == "$.maps",
        "an unknown map has a stable diagnostic location"
    );

    const auto filled = gc::update_source_map_terrain_json(
        source, "field", {"water", "water"}
    );
    expect(static_cast<bool>(filled), "a complete terrain edit is accepted");
    expect(
        filled.json.find(R"json("terrain": [
        "water",
        "water")json") != std::string::npos,
        "a batch edit replaces the complete terrain array"
    );
    const auto wrong_length = gc::update_source_map_terrain_json(
        source, "field", {"water"}
    );
    expect(!wrong_length, "a short terrain replacement is refused");
    expect(
        wrong_length.json.empty() && !wrong_length.diagnostics.empty() &&
            wrong_length.diagnostics.front().path == "$.maps[0].terrain",
        "a short terrain replacement returns no partial project"
    );

    const auto solid_outside = gc::set_source_map_surroundings_json(
        source, "field", "solid", "#1234ab", 0, {}
    );
    const auto solid_parsed = gc::parse_source_project_json(
        solid_outside.json
    );
    expect(
        solid_parsed && solid_parsed.source.maps.front().surroundings.mode ==
                            gc::MapSurroundingMode::solid &&
            solid_parsed.source.maps.front().surroundings.colour == 0x1234abU,
        "a map can choose the colour beyond its tactical dimensions"
    );
    const auto automatic_outside = gc::set_source_map_surroundings_json(
        solid_outside.json, "field", "automatic", "", 3, {}
    );
    const auto automatic_parsed = gc::parse_source_project_json(
        automatic_outside.json
    );
    expect(
        automatic_parsed &&
            automatic_parsed.source.maps.front().surroundings.mode ==
                gc::MapSurroundingMode::automatic &&
            automatic_parsed.source.maps.front().surroundings.depth == 3,
        "a map can ask the renderer to continue its edge automatically"
    );
    const auto continued_outside = gc::set_source_map_surroundings_json(
        automatic_outside.json, "field", "continue", "", 2, {}
    );
    expect(
        continued_outside.json.find(R"json("mode": "continue")json") !=
            std::string::npos &&
            gc::parse_source_project_json(continued_outside.json)
                    .source.maps.front().surroundings.mode ==
                gc::MapSurroundingMode::automatic,
        "continue is the friendly spelling of the legacy automatic policy"
    );
    const auto blended_outside = gc::set_source_map_surroundings_json(
        continued_outside.json, "field", "blend", "", 3, {}, "forest"
    );
    const auto blended_parsed = gc::parse_source_project_json(
        blended_outside.json
    );
    expect(
        blended_parsed &&
            blended_parsed.source.maps.front().surroundings.mode ==
                gc::MapSurroundingMode::blend &&
            blended_parsed.source.maps.front().surroundings.fill_terrain != 0,
        "a natural blend retains its chosen outside terrain"
    );
    expect(
        !gc::set_source_map_surroundings_json(
            source, "field", "fill", "", 2, {}, ""
        ),
        "a terrain fill without a terrain choice is refused"
    );
    const std::vector<std::string> manual_cells{
        "water", "water", "mountain", "mountain", "water",
        "mountain", "water", "mountain", "mountain", "water",
    };
    const auto manual_outside = gc::set_source_map_surroundings_json(
        automatic_outside.json, "field", "manual", "", 1, manual_cells
    );
    const auto manual_parsed = gc::parse_source_project_json(
        manual_outside.json
    );
    expect(
        manual_parsed && manual_parsed.source.maps.front().surroundings.mode ==
                             gc::MapSurroundingMode::manual &&
            manual_parsed.source.maps.front().surroundings.terrain.size() ==
                10,
        "a one-cell manual ring has exactly its outer rectangle perimeter"
    );
    expect(
        !gc::set_source_map_surroundings_json(
            source, "field", "manual", "", 1, {"water"}
        ),
        "a partially populated manual ring is refused"
    );
    const auto visibility = gc::set_source_map_visual_visibility_json(
        source, "field", 1, {0, 1}
    );
    const auto visibility_parsed = gc::parse_source_project_json(
        visibility.json
    );
    expect(
        visibility_parsed &&
            visibility_parsed.source.maps.front()
                    .visual_visibility.reveal_radius == 1 &&
            visibility_parsed.source.maps.front()
                    .visual_visibility.hidden_cells ==
                std::vector<std::uint32_t>({0, 1}),
        "a map can author presentation-only covered cells and reveal radius"
    );
    expect(
        !gc::set_source_map_visual_visibility_json(
            source, "field", 2, {0, 0}
        ) &&
            !gc::set_source_map_visual_visibility_json(
                source, "field", 2, {2}
            ),
        "duplicate and out-of-map covered cells are refused"
    );
    const auto clipped_visibility = gc::resize_source_map_json(
        visibility.json, "field", 1, 1, "forest"
    );
    const auto clipped_visibility_parsed = gc::parse_source_project_json(
        clipped_visibility.json
    );
    expect(
        clipped_visibility_parsed &&
            clipped_visibility_parsed.source.maps.front()
                    .visual_visibility.hidden_cells ==
                std::vector<std::uint32_t>({0}),
        "shrinking a map clips covered cells outside its new bounds"
    );
    const auto cleared_visibility = gc::set_source_map_visual_visibility_json(
        visibility.json, "field", 2, {}
    );
    expect(
        cleared_visibility &&
            cleared_visibility.json.find("visualVisibility") ==
                std::string::npos,
        "clearing the mask restores the backward-compatible omitted shape"
    );
    const auto resized_manual = gc::resize_source_map_json(
        manual_outside.json, "field", 3, 2, "forest"
    );
    const auto resized_manual_parsed = gc::parse_source_project_json(
        resized_manual.json
    );
    expect(
        resized_manual_parsed &&
            resized_manual_parsed.source.maps.front().surroundings.terrain
                    .size() == 14,
        "resizing a map preserves and fills a complete manual perimeter"
    );

    const auto enlarged = gc::resize_source_map_json(
        source, "field", 3, 2, "forest"
    );
    expect(static_cast<bool>(enlarged), "a map can grow from its top-left origin");
    const auto enlarged_parsed = gc::parse_source_project_json(enlarged.json);
    expect(
        enlarged_parsed && enlarged_parsed.source.maps.front().width == 3 &&
            enlarged_parsed.source.maps.front().height == 2 &&
            enlarged_parsed.source.maps.front().terrain_kinds ==
                std::vector<std::uint8_t>({9, 9, 2, 2, 2, 2}),
        "growth preserves old rows and fills newly exposed cells"
    );
    const auto reduced = gc::resize_source_map_json(
        source, "field", 1, 1, "forest"
    );
    const auto reduced_parsed = gc::parse_source_project_json(reduced.json);
    expect(
        reduced_parsed && reduced_parsed.source.maps.front().width == 1 &&
            reduced_parsed.source.maps.front().terrain.size() == 1,
        "shrinkage clips terrain outside the new bounds"
    );
    expect(
        !gc::resize_source_map_json(source, "field", 0, 1, "forest"),
        "a zero-width resize is refused"
    );
    const auto invalid_fill = gc::resize_source_map_json(
        source, "field", 3, 2, "not valid"
    );
    expect(
        !invalid_fill && invalid_fill.json.empty(),
        "an invalid fill identity cannot produce resized source"
    );

    const auto added = gc::add_source_map_json(
        source, "second_field", "Second Field", 3, 2, "forest"
    );
    expect(static_cast<bool>(added), "a canonical map can be appended");
    const auto added_parsed = gc::parse_source_project_json(added.json);
    expect(
        added_parsed && added_parsed.source.maps.size() == 2 &&
            added_parsed.source.maps.back().width == 3 &&
            added_parsed.source.maps.back().height == 2 &&
            added_parsed.source.maps.back().terrain_kinds ==
                std::vector<std::uint8_t>(6, 2),
        "a new map has the requested dimensions and fill terrain"
    );
    expect(
        added.json.find("20.0") == std::string::npos &&
            added.json.find(R"json("health": 20)json") !=
                std::string::npos,
        "map creation preserves unrelated integer tokens"
    );
    const auto duplicate = gc::add_source_map_json(
        source, "field", "Other Field", 2, 2, "forest"
    );
    expect(
        !duplicate && duplicate.json.empty(),
        "a duplicate map identity cannot produce source"
    );
    const auto invalid_id = gc::add_source_map_json(
        source, "Bad Map", "Bad Map", 2, 2, "forest"
    );
    expect(
        !invalid_id && invalid_id.json.empty(),
        "a non-portable map identity cannot produce source"
    );

    const auto chapter = gc::add_source_campaign_chapter_json(
        source,
        "demo",
        "battle",
        "chapter_2_map",
        "Chapter Two",
        "chapter_2_story",
        "Before Chapter Two",
        "chapter_2_battle",
        "Chapter Two Battle",
        "forest"
    );
    expect(
        static_cast<bool>(chapter),
        "one command can add a complete next campaign chapter"
    );
    const auto chapter_parsed = gc::parse_source_project_json(chapter.json);
    expect(
        chapter_parsed && chapter_parsed.source.maps.size() == 2 &&
            chapter_parsed.source.encounters.size() == 2 &&
            chapter_parsed.source.campaigns.front().nodes.size() == 4 &&
            chapter_parsed.source.encounters.back().placements.size() == 2,
        "a next chapter contains a map, story moment, and cloned battle setup"
    );
    expect(
        chapter_parsed && static_cast<bool>(gc::compile(chapter_parsed.source)),
        "the new linear chapter remains playable"
    );
    expect(
        chapter.json.find(R"json("targetNodeId": "chapter_2_story")json") !=
                std::string::npos &&
            chapter.json.find(R"json("targetNodeId": "chapter_2_battle")json") !=
                std::string::npos &&
            chapter.json.find(R"json("targetNodeId": "end")json") !=
                std::string::npos,
        "the prior encounter routes through the new story and battle"
    );
    const auto duplicate_chapter = gc::add_source_campaign_chapter_json(
        chapter.json,
        "demo",
        "battle",
        "chapter_2_map",
        "Another Map",
        "another_story",
        "Another Story",
        "another_battle",
        "Another Battle",
        "forest"
    );
    expect(
        !duplicate_chapter && duplicate_chapter.json.empty(),
        "a chapter cannot replace an existing map identity"
    );

    const auto third_chapter = gc::add_source_campaign_chapter_json(
        chapter.json,
        "demo",
        "chapter_2_battle",
        "chapter_3_map",
        "Chapter Three",
        "chapter_3_story",
        "Before Chapter Three",
        "chapter_3_battle",
        "Chapter Three Battle",
        "forest"
    );
    expect(
        static_cast<bool>(third_chapter),
        "a second complete chapter can extend the linear route"
    );
    const auto moved_chapter = gc::move_source_campaign_chapter_json(
        third_chapter.json, "demo", "chapter_3_story", -1
    );
    expect(
        static_cast<bool>(moved_chapter),
        "a complete story and battle chapter can move earlier"
    );
    const auto moved_chapter_parsed =
        gc::parse_source_project_json(moved_chapter.json);
    expect(
        moved_chapter_parsed &&
            static_cast<bool>(gc::compile(moved_chapter_parsed.source)),
        "a reordered campaign remains playable"
    );
    const auto restored_chapter = gc::move_source_campaign_chapter_json(
        moved_chapter.json, "demo", "chapter_3_story", 1
    );
    expect(
        restored_chapter && restored_chapter.json == third_chapter.json,
        "moving the same chapter later restores the complete source"
    );
    expect(
        !gc::move_source_campaign_chapter_json(
            third_chapter.json, "demo", "chapter_2_story", -1
        ),
        "the first complete chapter cannot move earlier"
    );
    expect(
        !gc::move_source_campaign_chapter_json(
            third_chapter.json, "demo", "chapter_2_story", 0
        ),
        "an ambiguous chapter direction is refused"
    );

    const auto branched_chapters = gc::add_source_campaign_branch_json(
        third_chapter.json,
        "demo",
        "chapter_2_battle",
        "chapter_3_story",
        "defeat_all_opponents",
        "defeat",
        "branch_map",
        "Fallen Detour",
        "branch_story",
        "After the Fall",
        "branch_battle",
        "Fallen Detour Battle",
        "forest"
    );
    expect(
        static_cast<bool>(branched_chapters),
        "a chapter route can retain an alternate outcome"
    );
    const auto moved_branched_chapter =
        gc::move_source_campaign_chapter_json(
            branched_chapters.json, "demo", "chapter_3_story", -1
        );
    expect(
        static_cast<bool>(moved_branched_chapter) &&
            moved_branched_chapter.json.find(
                R"json("targetNodeId": "branch_story")json"
            ) != std::string::npos,
        "chapter movement preserves its neighbor's alternate route"
    );

    const auto branch = gc::add_source_campaign_branch_json(
        source,
        "demo",
        "battle",
        "end",
        "defeat_all_opponents",
        "defeat",
        "alternate_map",
        "Fallen Road",
        "alternate_story",
        "After the Fall",
        "alternate_battle",
        "Fallen Road Battle",
        "forest"
    );
    expect(
        static_cast<bool>(branch),
        "one command can add a complete alternate campaign chapter"
    );
    const auto branch_parsed = gc::parse_source_project_json(branch.json);
    expect(
        branch_parsed && branch_parsed.source.maps.size() == 2 &&
            branch_parsed.source.encounters.size() == 2 &&
            branch_parsed.source.campaigns.front().nodes.size() == 4 &&
            branch_parsed.source.encounters.back().placements.size() == 2,
        "an alternate chapter contains a map, story, and cloned battle setup"
    );
    expect(
        branch_parsed && static_cast<bool>(gc::compile(branch_parsed.source)),
        "the new alternate chapter remains playable"
    );
    expect(
        branch.json.find(R"json("result": "victory")json") !=
                std::string::npos &&
            branch.json.find(R"json("result": "defeat")json") !=
                std::string::npos &&
            branch.json.find(R"json("targetNodeId": "alternate_story")json") !=
                std::string::npos &&
            branch.json.find(R"json("targetNodeId": "alternate_battle")json") !=
                std::string::npos &&
            branch.json.find(R"json("targetNodeId": "end")json") !=
                std::string::npos,
        "the existing result and alternate result lead through both paths"
    );
    const auto wrong_branch_objective = gc::add_source_campaign_branch_json(
        source,
        "demo",
        "battle",
        "end",
        "not_the_battle_goal",
        "defeat",
        "alternate_map",
        "Fallen Road",
        "alternate_story",
        "After the Fall",
        "alternate_battle",
        "Fallen Road Battle",
        "forest"
    );
    expect(
        !wrong_branch_objective && wrong_branch_objective.json.empty(),
        "an alternate chapter cannot branch on another encounter's objective"
    );

    const auto moved = gc::move_source_placement_json(
        enlarged.json, "demo", "battle", "red_1", 2, 1
    );
    expect(static_cast<bool>(moved), "an encounter placement can move");
    const auto moved_parsed = gc::parse_source_project_json(moved.json);
    expect(
        moved_parsed &&
            moved_parsed.source.encounters.front().placements[1].x == 2 &&
            moved_parsed.source.encounters.front().placements[1].y == 1,
        "a placement move reaches the native encounter"
    );
    expect(
        moved.json.find("20.0") == std::string::npos &&
            moved.json.find(R"json("health": 20)json") !=
                std::string::npos,
        "placement movement preserves unrelated integer tokens"
    );
    const auto occupied = gc::move_source_placement_json(
        enlarged.json, "demo", "battle", "red_1", 0, 0
    );
    expect(
        !occupied && occupied.json.empty(),
        "an opening placement cannot move onto another opening unit"
    );
    const auto placement_outside = gc::move_source_placement_json(
        enlarged.json, "demo", "battle", "red_1", 3, 0
    );
    expect(
        !placement_outside && placement_outside.json.empty(),
        "a placement cannot move outside its encounter map"
    );

    const auto added_enemy = gc::add_source_placement_json(
        enlarged.json, "demo", "battle", "red_2", "red_unit", "second",
        "", 2, 1
    );
    const auto added_enemy_parsed =
        gc::parse_source_project_json(added_enemy.json);
    expect(
        added_enemy && added_enemy_parsed &&
            added_enemy_parsed.source.encounters.front().placements.size() ==
                3 &&
            gc::compile(added_enemy_parsed.source),
        "an enemy placement can be added without a roster member"
    );
    const auto scaled_enemy =
        gc::set_source_placement_minimum_players_json(
            added_enemy.json, "demo", "battle", "red_2", 2
        );
    const auto scaled_enemy_parsed =
        gc::parse_source_project_json(scaled_enemy.json);
    expect(
        scaled_enemy && scaled_enemy_parsed &&
            scaled_enemy_parsed.source.encounters.front()
                    .placements.back().minimum_players == 2 &&
            gc::compile(scaled_enemy_parsed.source),
        "an opposing placement can be made a portable two-player addition"
    );
    const auto restored_enemy =
        gc::set_source_placement_minimum_players_json(
            scaled_enemy.json, "demo", "battle", "red_2", 1
        );
    expect(
        restored_enemy &&
            restored_enemy.json.find("minimumPlayers") == std::string::npos,
        "restoring an always-present placement removes the optional field"
    );
    const auto player_two = gc::set_source_placement_player_json(
        enlarged.json, "demo", "battle", "blue_1", 2
    );
    const auto player_two_parsed = gc::parse_source_project_json(player_two.json);
    expect(
        player_two && player_two_parsed &&
            player_two_parsed.source.encounters.front()
                    .placements.front().local_player == 2 &&
            gc::compile(player_two_parsed.source),
        "an allied placement can be assigned to player two portably"
    );
    const auto conditional_player_two =
        gc::set_source_placement_minimum_players_json(
            player_two.json, "demo", "battle", "blue_1", 2
        );
    const auto conditional_player_two_parsed =
        gc::parse_source_project_json(conditional_player_two.json);
    expect(
        conditional_player_two && conditional_player_two_parsed &&
            conditional_player_two_parsed.source.encounters.front()
                    .placements.front().local_player == 2 &&
            conditional_player_two_parsed.source.encounters.front()
                    .placements.front().minimum_players == 2,
        "a Player 2 ally can belong only to the distinct co-op variant"
    );
    const auto conditional_back_to_one = gc::set_source_placement_player_json(
        conditional_player_two.json, "demo", "battle", "blue_1", 1
    );
    expect(
        conditional_back_to_one &&
            conditional_back_to_one.json.find("minimumPlayers") ==
                std::string::npos,
        "returning that ally to Player 1 also returns it to the solo baseline"
    );
    const auto player_one = gc::set_source_placement_player_json(
        player_two.json, "demo", "battle", "blue_1", 1
    );
    expect(
        player_one && player_one.json.find(R"json("player")json") ==
                          std::string::npos,
        "restoring player one removes the optional ownership field"
    );
    expect(
        !gc::set_source_placement_player_json(
            enlarged.json, "demo", "battle", "red_1", 2
        ),
        "an opposing placement cannot be assigned to a local player"
    );
    expect(
        !gc::set_source_placement_minimum_players_json(
            enlarged.json, "demo", "battle", "blue_1", 2
        ),
        "a Player 1 ally cannot be removed from the solo baseline"
    );
    const auto talkable_enemy = gc::set_source_placement_talkable_json(
        enlarged.json, "demo", "battle", "red_1", true
    );
    const auto talkable_enemy_parsed =
        gc::parse_source_project_json(talkable_enemy.json);
    expect(
        talkable_enemy && talkable_enemy_parsed &&
            talkable_enemy_parsed.source.encounters.front()
                    .placements[1].talk_flag_id != 0 &&
            gc::compile(talkable_enemy_parsed.source),
        "an opposing character can gain the portable Talk action"
    );
    expect(
        talkable_enemy.json.find(R"json("talk": {)json") !=
                std::string::npos &&
            talkable_enemy.json.find(R"json("flagId": "talk_)json") !=
                std::string::npos,
        "Talk receives a hidden generated world-memory identity"
    );
    const auto talk_scene = gc::add_source_placement_talk_dialogue_json(
        talkable_enemy.json, "demo", "battle", "red_1",
        "A Conversation at the Bridge", "deep_wood", "Red One",
        "There is another way through this crossing."
    );
    const auto talk_scene_parsed =
        gc::parse_source_project_json(talk_scene.json);
    expect(
        talk_scene && talk_scene_parsed &&
            talk_scene_parsed.source.dialogues.size() == 1 &&
            talk_scene_parsed.source.encounters.front().moments.size() == 1 &&
            talk_scene_parsed.source.encounters.front().moments.front().trigger ==
                gc::MomentTrigger::character_talked &&
            gc::compile(talk_scene_parsed.source),
        "a talkable character can receive a portable in-battle conversation"
    );
    expect(
        talk_scene.json.find(R"json("id": "talk_scene_)json") !=
                std::string::npos &&
            talk_scene.json.find(R"json("id": "talk_moment_)json") !=
                std::string::npos &&
            talk_scene.json.find(R"json("kind": "characterTalked")json") !=
                std::string::npos,
        "Talk conversation and moment identities are generated behind the editor"
    );
    expect(
        !gc::remove_source_placement_json(
            talk_scene.json, "demo", "battle", "red_1"
        ),
        "a speaker asks the author to remove Talk before removing the character"
    );
    expect(
        !gc::add_source_placement_talk_dialogue_json(
            talk_scene.json, "demo", "battle", "red_1", "Duplicate Talk",
            "", "Red One", "Again."
        ),
        "one Talk choice cannot accidentally receive two conversations"
    );
    expect(
        !gc::add_source_placement_talk_dialogue_json(
            enlarged.json, "demo", "battle", "red_1", "Too Soon", "",
            "Red One", "Not yet."
        ),
        "a conversation cannot attach before its opponent is talkable"
    );
    const auto quiet_scene = gc::set_source_placement_talkable_json(
        talk_scene.json, "demo", "battle", "red_1", false
    );
    const auto quiet_scene_parsed =
        gc::parse_source_project_json(quiet_scene.json);
    expect(
        quiet_scene && quiet_scene_parsed &&
            quiet_scene_parsed.source.dialogues.empty() &&
            quiet_scene_parsed.source.encounters.front().moments.empty() &&
            quiet_scene.json.find(R"json("talk")json") == std::string::npos,
        "removing Talk also removes its unshared in-battle conversation"
    );
    const auto quiet_enemy = gc::set_source_placement_talkable_json(
        talkable_enemy.json, "demo", "battle", "red_1", false
    );
    expect(
        quiet_enemy && quiet_enemy.json.find(R"json("talk")json") ==
                           std::string::npos,
        "Talk can be removed before an outcome uses its memory"
    );
    expect(
        !gc::set_source_placement_talkable_json(
            enlarged.json, "demo", "battle", "blue_1", true
        ),
        "an allied placement cannot become a Talk opponent"
    );
    const std::string talk_flag = "talk_" + std::to_string(
        grandleon::core::stable_content_id_v1("demo/battle/red_1/talk")
    );
    std::string routed_talk = talkable_enemy.json;
    const std::string talk_target = R"json("targetNodeId": "end")json";
    const auto talk_target_at = routed_talk.find(talk_target);
    if (talk_target_at != std::string::npos) {
        routed_talk.insert(
            talk_target_at + talk_target.size(),
            R"json(,
              "when": {
                "flagId": ")json" + talk_flag + R"json(",
                "kind": "worldFlagEquals",
                "value": true
              })json"
        );
    }
    expect(
        static_cast<bool>(gc::parse_source_project_json(routed_talk)),
        "a generated Talk memory can route the campaign"
    );
    expect(
        !gc::set_source_placement_talkable_json(
            routed_talk, "demo", "battle", "red_1", false
        ),
        "Talk cannot be removed while an outcome still uses its memory"
    );
    expect(
        !gc::remove_source_placement_json(
            routed_talk, "demo", "battle", "red_1"
        ),
        "a speaker cannot be removed while an outcome uses its conversation"
    );
    const auto chapter_from_talk = gc::add_source_campaign_chapter_json(
        talkable_enemy.json,
        "demo",
        "battle",
        "talk_chapter_map",
        "Talk Chapter",
        "talk_chapter_story",
        "Before Talk Chapter",
        "talk_chapter_battle",
        "Talk Chapter Battle",
        "forest"
    );
    const auto chapter_from_talk_parsed =
        gc::parse_source_project_json(chapter_from_talk.json);
    expect(
        chapter_from_talk && chapter_from_talk_parsed &&
            chapter_from_talk_parsed.source.encounters.back()
                    .placements[1].talk_flag_id == 0,
        "a new linear chapter does not inherit another battle's Talk memory"
    );
    const auto branch_from_talk = gc::add_source_campaign_branch_json(
        talkable_enemy.json,
        "demo",
        "battle",
        "end",
        "defeat_all_opponents",
        "defeat",
        "talk_branch_map",
        "Talk Branch",
        "talk_branch_story",
        "Before Talk Branch",
        "talk_branch_battle",
        "Talk Branch Battle",
        "forest"
    );
    const auto branch_from_talk_parsed =
        gc::parse_source_project_json(branch_from_talk.json);
    expect(
        branch_from_talk && branch_from_talk_parsed &&
            branch_from_talk_parsed.source.encounters.back()
                    .placements[1].talk_flag_id == 0,
        "an alternate chapter does not inherit another battle's Talk memory"
    );
    expect(
        !gc::add_source_placement_json(
            enlarged.json, "demo", "battle", "red_1", "red_unit", "second",
            "", 2, 1
        ),
        "a duplicate placement identity is refused"
    );
    expect(
        !gc::add_source_placement_json(
            enlarged.json, "demo", "battle", "red_2", "red_unit", "second",
            "", 0, 0
        ),
        "a placement cannot be added onto an occupied opening tile"
    );
    expect(
        !gc::add_source_placement_json(
            enlarged.json, "demo", "battle", "blue_2", "blue_unit", "first",
            "", 2, 1
        ),
        "an allied placement must name its campaign member"
    );

    std::string two_member_source{source};
    const std::string one_member =
        R"json("roster":[{"id":"blue_one","name":"Blue One","unitTypeId":"blue_unit"}])json";
    const std::string two_members =
        R"json("roster":[{"id":"blue_one","name":"Blue One","unitTypeId":"blue_unit"},{"id":"blue_two","name":"Blue Two","unitTypeId":"blue_unit"}])json";
    two_member_source.replace(
        two_member_source.find(one_member), one_member.size(), two_members
    );
    const auto two_member_map = gc::resize_source_map_json(
        two_member_source, "field", 3, 2, "forest"
    );
    const auto added_ally = gc::add_source_placement_json(
        two_member_map.json, "demo", "battle", "blue_2", "blue_unit",
        "first", "blue_two", 2, 1
    );
    const auto added_ally_parsed = gc::parse_source_project_json(added_ally.json);
    expect(
        added_ally && added_ally_parsed &&
            gc::compile(added_ally_parsed.source),
        "an available campaign member can be added as an allied placement"
    );

    const auto removed_enemy = gc::remove_source_placement_json(
        added_enemy.json, "demo", "battle", "red_1"
    );
    const auto removed_enemy_parsed =
        gc::parse_source_project_json(removed_enemy.json);
    expect(
        removed_enemy && removed_enemy_parsed &&
            removed_enemy_parsed.source.encounters.front().placements.size() ==
                2 &&
            gc::compile(removed_enemy_parsed.source),
        "one enemy can be removed while another keeps the encounter playable"
    );
    const auto removed_only_ally = gc::remove_source_placement_json(
        enlarged.json, "demo", "battle", "blue_1"
    );
    expect(
        !removed_only_ally && removed_only_ally.json.empty(),
        "removing the only ally cannot break a playable encounter"
    );

    const auto deployed = gc::set_source_deployment_tiles_json(
        enlarged.json, "demo", "battle", "blue_start",
        {{0, 0}, {0, 1}, {1, 1}}
    );
    const auto deployed_parsed = gc::parse_source_project_json(deployed.json);
    expect(
        deployed && deployed_parsed &&
            deployed_parsed.source.encounters.front().deployment.id != 0 &&
            deployed_parsed.source.encounters.front().deployment.tiles.size() ==
                3 &&
            gc::compile(deployed_parsed.source),
        "a complete deployment region can be added atomically"
    );
    expect(
        !gc::set_source_deployment_tiles_json(
            deployed.json, "demo", "battle", "other_start", {{0, 0}}
        ),
        "an existing deployment cannot be edited through another identity"
    );
    expect(
        !gc::set_source_deployment_tiles_json(
            enlarged.json, "demo", "battle", "blue_start", {{2, 1}}
        ),
        "a playable project cannot gain a region containing no ally"
    );
    expect(
        !gc::set_source_deployment_tiles_json(
            enlarged.json, "demo", "battle", "blue_start", {{0, 0}, {0, 0}}
        ),
        "a deployment region cannot repeat a tile"
    );
    expect(
        !gc::set_source_deployment_tiles_json(
            enlarged.json, "demo", "battle", "blue_start", {{3, 0}}
        ),
        "a deployment tile cannot leave its encounter map"
    );
    const auto cleared = gc::set_source_deployment_tiles_json(
        deployed.json, "demo", "battle", "blue_start", {}
    );
    const auto cleared_parsed = gc::parse_source_project_json(cleared.json);
    expect(
        cleared && cleared_parsed &&
            cleared_parsed.source.encounters.front().deployment.id == 0 &&
            cleared_parsed.source.encounters.front().deployment.tiles.empty() &&
            gc::compile(cleared_parsed.source),
        "clearing a region removes a capacity-free deployment rule"
    );

    const auto capacity_zone = gc::set_source_deployment_tiles_json(
        added_ally.json, "demo", "battle", "ranked_start",
        {{0, 0}, {2, 1}}
    );
    std::string with_capacity = capacity_zone.json;
    const std::string id_field = R"json("id": "ranked_start",)json";
    const auto id_at = with_capacity.find(id_field);
    if (id_at != std::string::npos) {
        with_capacity.insert(id_at, R"json("capacity": 1,
          )json");
    }
    const auto capacity_parsed = gc::parse_source_project_json(with_capacity);
    expect(
        capacity_zone && id_at != std::string::npos && capacity_parsed &&
            gc::compile(capacity_parsed.source),
        "the fixture can carry a valid capacity beside its region"
    );
    const auto region_cleared = gc::set_source_deployment_tiles_json(
        with_capacity, "demo", "battle", "ranked_start", {}
    );
    const auto region_cleared_parsed =
        gc::parse_source_project_json(region_cleared.json);
    expect(
        region_cleared && region_cleared_parsed &&
            region_cleared_parsed.source.encounters.front()
                    .deployment.capacity == 1 &&
            region_cleared_parsed.source.encounters.front()
                .deployment.tiles.empty() &&
            gc::compile(region_cleared_parsed.source),
        "clearing region tiles preserves an independent deployment capacity"
    );

    const auto survived = gc::add_source_encounter_objective_json(
        source, "demo", "battle", "hold_three", "Hold for three rounds",
        "surviveRounds", "first", "", 3
    );
    const auto survived_parsed = gc::parse_source_project_json(survived.json);
    expect(
        survived && survived_parsed &&
            survived_parsed.source.objectives.size() == 2 &&
            survived_parsed.source.objectives.back().rounds == 3 &&
            survived_parsed.source.encounters.front().objective_ids.size() ==
                2 &&
            gc::compile(survived_parsed.source),
        "a survive objective is created and attached atomically"
    );
    const auto targeted = gc::add_source_encounter_objective_json(
        source, "demo", "battle", "fell_red", "Defeat Red One",
        "defeatTarget", "first", "red_1", 0
    );
    const auto targeted_parsed = gc::parse_source_project_json(targeted.json);
    expect(
        targeted && targeted_parsed &&
            targeted_parsed.source.objectives.back().target_placement_id != 0 &&
            gc::compile(targeted_parsed.source),
        "a targeted objective can name a placement on its encounter"
    );
    expect(
        !gc::add_source_encounter_objective_json(
            source, "demo", "battle", "fell_missing", "Missing target",
            "defeatTarget", "first", "nobody", 0
        ),
        "a playable encounter cannot gain an objective with no target"
    );
    expect(
        !gc::add_source_encounter_objective_json(
            source, "demo", "battle", "defeat_all_opponents", "Duplicate",
            "defeatAllOpponents", "first", "", 0
        ),
        "an objective identity cannot replace an existing definition"
    );
    expect(
        !gc::add_source_encounter_objective_json(
            source, "demo", "battle", "bad_count", "Bad count",
            "defeatAllOpponents", "first", "", 3
        ),
        "a round count is refused on a kind that cannot read it"
    );

    const auto selected = gc::set_source_encounter_objectives_json(
        survived.json, "demo", "battle", {"hold_three"}
    );
    const auto selected_parsed = gc::parse_source_project_json(selected.json);
    expect(
        selected && selected_parsed &&
            selected_parsed.source.encounters.front().objective_ids.size() ==
                1 &&
            selected_parsed.source.encounters.front().objective_ids.front() ==
                survived_parsed.source.objectives.back().id &&
            selected_parsed.source.objectives.size() == 2 &&
            gc::compile(selected_parsed.source),
        "encounter membership can select an existing shared objective"
    );
    expect(
        !gc::set_source_encounter_objectives_json(
            survived.json, "demo", "battle", {}
        ),
        "an encounter cannot remove its final objective"
    );
    expect(
        !gc::set_source_encounter_objectives_json(
            survived.json, "demo", "battle", {"missing"}
        ),
        "objective membership cannot name a missing definition"
    );
    expect(
        !gc::set_source_encounter_objectives_json(
            survived.json, "demo", "battle", {"hold_three", "hold_three"}
        ),
        "objective membership cannot repeat an identity"
    );
}

void maps_authored_resistance() {
    std::string with_resistance{source};
    const std::string needle = R"json("health":20,)json";
    with_resistance.insert(
        with_resistance.find(needle) + needle.size(),
        R"json("resistance":4,)json"
    );
    const auto parsed = gc::parse_source_project_json(with_resistance);
    expect(static_cast<bool>(parsed), "a project with resistance parses");
    expect(
        parsed.source.classes.size() == 1 &&
            parsed.source.classes.front().base_stats.resistance == 4,
        "authored resistance is mapped"
    );
    const auto defaulted = gc::parse_source_project_json(source);
    expect(
        static_cast<bool>(defaulted) &&
            defaulted.source.classes.front().base_stats.resistance == 0,
        "omitted resistance defaults to zero"
    );
}

// The last stat a board will open on, and the first one it will not.
//
// The compiler asks `simulation::maximum_stat` for both ends rather than
// naming a number, so this test says nothing the engine does not: raise the
// engine's bound and the accepted value rises with it. What it pins is that
// the seam is exactly one number wide: a project at the bound compiles, a
// project one past it is refused before a package exists, and the refusal
// quotes what the author wrote and what they may write.
void refuses_a_stat_the_rules_cannot_execute() {
    constexpr std::int64_t bound = grandleon::simulation::maximum_stat;
    const std::string needle = R"json("strength":7)json";
    const auto with_strength = [&needle](std::int64_t value) {
        std::string project{source};
        const auto at = project.find(needle);
        project.replace(
            at, needle.size(), R"json("strength":)json" + std::to_string(value)
        );
        return project;
    };

    const auto at_the_bound = gc::parse_source_project_json(with_strength(bound));
    expect(
        static_cast<bool>(at_the_bound) &&
            at_the_bound.source.classes.front().base_stats.strength == bound,
        "a stat at the bound the rules hold compiles, and arrives unchanged"
    );

    const auto past_it = gc::parse_source_project_json(with_strength(bound + 1));
    expect(
        !past_it, "a stat one past that bound is refused rather than written"
    );
    const auto found = std::find_if(
        past_it.diagnostics.begin(), past_it.diagnostics.end(),
        [](const gc::SourceDiagnostic& diagnostic) {
            return diagnostic.path == "$.classes[0].baseStats.strength";
        }
    );
    expect(
        found != past_it.diagnostics.end(),
        "the refusal names the record and the field the number is in"
    );
    if (found == past_it.diagnostics.end()) return;
    expect(
        found->detail.find(std::to_string(bound + 1)) != std::string::npos,
        "the refusal quotes the number the author wrote"
    );
    expect(
        found->detail.find(std::to_string(bound)) != std::string::npos,
        "and the largest one they may write"
    );
    expect(
        found->detail.find("bounded_stat") == std::string::npos &&
            found->detail.find("int16") == std::string::npos,
        "in words an author can act on without reading the engine"
    );
}

// Three stats the same size that are not bounded the same way. They are
// percentage points on a hit chance the rules clamp to nought and a hundred
// before anything reads them, so they reach no arithmetic that can overflow;
// the engine asks only that they not be negative, and narrowing them to the
// damage bound would refuse content no board would ever refuse.
void keeps_the_whole_range_for_the_chance_stats() {
    constexpr std::int64_t widest = 32767;
    std::string project{source};
    const std::string needle = R"json("health":20,)json";
    project.insert(
        project.find(needle) + needle.size(),
        R"json("skill":32767,"luck":32767,"evasion":32767,)json"
    );
    const auto parsed = gc::parse_source_project_json(project);
    expect(
        static_cast<bool>(parsed),
        "skill, luck and evasion take the whole of what the field holds"
    );
    if (!parsed) return;
    const auto& stats = parsed.source.classes.front().base_stats;
    expect(
        stats.skill == widest && stats.luck == widest &&
            stats.evasion == widest,
        "and arrive unchanged"
    );
}

void maps_authored_accuracy() {
    // Omitted and authored are distinct spellings of the same field, and the
    // omitted one has to mean certainty rather than zero. A weapon that reads
    // as never landing would be the worst possible default.
    std::string with_accuracy{source};
    const std::string needle = R"json("power":3,)json";
    with_accuracy.insert(
        with_accuracy.find(needle) + needle.size(), R"json("accuracy":90,)json"
    );
    const auto parsed = gc::parse_source_project_json(with_accuracy);
    expect(static_cast<bool>(parsed), "a project with accuracy parses");
    expect(
        parsed.source.weapons.size() == 1 &&
            parsed.source.weapons.front().accuracy == 90,
        "authored weapon accuracy is mapped"
    );
    const auto defaulted = gc::parse_source_project_json(source);
    expect(
        static_cast<bool>(defaulted) &&
            defaulted.source.weapons.front().accuracy == 100,
        "omitted accuracy always lands"
    );

    // And the bound is the schema's: a percentage, not an arbitrary number.
    std::string overconfident{source};
    overconfident.insert(
        overconfident.find(needle) + needle.size(), R"json("accuracy":120,)json"
    );
    const auto refused = gc::parse_source_project_json(overconfident);
    expect(
        has_source_diagnostic(
            refused, gc::SourceDiagnosticCode::invalid_value
        ),
        "an accuracy outside a percentage is refused by the reader"
    );
}

void maps_authored_item_effects() {
    // The same two spellings an accuracy has, and the same rule about what the
    // absent one means: an item with no authored effect is one nothing can do
    // anything with, which is what every item written before items could be
    // spent was. Reading the absence as a restore of zero would turn every
    // keepsake in every shipped project into something a character can waste
    // an activation drinking.
    std::string with_effect{source};
    const std::string needle = R"json("stackLimit":5)json";
    with_effect.insert(
        with_effect.find(needle) + needle.size(),
        R"json(,"kind":"restore","power":4)json"
    );
    const auto parsed = gc::parse_source_project_json(with_effect);
    expect(static_cast<bool>(parsed), "a project with an item effect parses");
    expect(
        parsed.source.items.size() == 1 &&
            parsed.source.items.front().kind == gc::ItemKind::restore &&
            parsed.source.items.front().power == 4,
        "an authored restoring item is mapped"
    );
    const auto defaulted = gc::parse_source_project_json(source);
    expect(
        static_cast<bool>(defaulted) &&
            defaulted.source.items.front().kind == gc::ItemKind::none &&
            defaulted.source.items.front().power == 0,
        "an item with no authored effect does nothing a battle can apply"
    );

    // And the vocabulary is closed: a kind this build does not know is an
    // author meaning something the rules cannot express.
    std::string unknown{source};
    unknown.insert(
        unknown.find(needle) + needle.size(), R"json(,"kind":"poison")json"
    );
    expect(
        has_source_diagnostic(
            gc::parse_source_project_json(unknown),
            gc::SourceDiagnosticCode::invalid_value
        ),
        "an item kind the rules have no verb for is refused by the reader"
    );
}

void maps_authored_growth() {
    // Three fields with three different absences, and each absence has to mean
    // the thing an author who wrote nothing meant. Nothing to defeat, a hundred
    // a level, and no chance of growing at all: exactly what every unit type
    // written before growth existed says.
    const std::string needle =
        R"json({"id":"blue_unit","name":"Blue unit","classId":"vanguard",)json";
    std::string growing{source};
    growing.insert(
        growing.find(needle) + needle.size(),
        R"json("experienceAward":45,"experiencePerLevel":30,)json"
        R"json("growthRates":{"health":70,"defense":25,"actionPoints":5},)json"
    );
    const auto parsed = gc::parse_source_project_json(growing);
    expect(static_cast<bool>(parsed), "a project with growth parses");
    expect(
        parsed.source.unit_types.size() == 2 &&
            parsed.source.unit_types.front().experience_award == 45 &&
            parsed.source.unit_types.front().experience_per_level == 30,
        "the award and the level cost are mapped"
    );
    expect(
        parsed.source.unit_types.size() == 2 &&
            parsed.source.unit_types.front().growth.chance ==
                std::array<std::uint8_t, gc::growable_stat_count>{
                    70, 0, 25, 0, 0, 5
                },
        "and each named chance lands in the slot a level-up rolls it from, "
        "while a stat the block does not name stays at nothing"
    );

    const auto defaulted = gc::parse_source_project_json(source);
    expect(
        static_cast<bool>(defaulted) &&
            defaulted.source.unit_types.front().experience_award == 0 &&
            defaulted.source.unit_types.front().experience_per_level ==
                gc::default_experience_per_level &&
            defaulted.source.unit_types.front().growth.chance ==
                std::array<std::uint8_t, gc::growable_stat_count>{},
        "and a unit type that says nothing is worth nothing, costs a hundred a "
        "level, and never grows"
    );

    // The bound is the schema's here too: a percentage, not a number.
    std::string overconfident{source};
    overconfident.insert(
        overconfident.find(needle) + needle.size(),
        R"json("growthRates":{"strength":140},)json"
    );
    expect(
        has_source_diagnostic(
            gc::parse_source_project_json(overconfident),
            gc::SourceDiagnosticCode::invalid_value
        ),
        "a growth chance outside a percentage is refused by the reader"
    );
}

void maps_authored_faction_colour() {
    const std::string needle = R"json({"id":"red","name":"Red")json";
    std::string chosen{source};
    chosen.insert(
        chosen.find(needle) + needle.size(), R"json(,"color":"violet")json"
    );
    const auto parsed = gc::parse_source_project_json(chosen);
    expect(static_cast<bool>(parsed), "a project choosing a colour parses");
    expect(
        parsed.source.factions.size() == 2 &&
            parsed.source.factions[1].colour ==
                gc::faction_colour_index("violet"),
        "an authored faction colour is mapped"
    );
    expect(
        parsed.source.factions[0].colour == gc::faction_colour_unchosen,
        "a faction that chose nothing stays unchosen, so a presenter can "
        "fall back to its position"
    );

    std::string invented{source};
    invented.insert(
        invented.find(needle) + needle.size(), R"json(,"color":"chartreuse")json"
    );
    const auto refused = gc::parse_source_project_json(invented);
    expect(
        !static_cast<bool>(refused),
        "a colour the art library does not offer is refused"
    );
    expect(
        has_source_diagnostic(refused, gc::SourceDiagnosticCode::invalid_value),
        "the refusal names the value, not the syntax"
    );
}

void maps_authored_theme() {
    const std::string needle = R"json("contentRevision":)json";
    const auto insert_theme = [&needle](const char* name) {
        std::string project{source};
        const auto at = project.find(needle);
        project.insert(at, std::string(R"json("themeId":")json") + name + "\",");
        return project;
    };

    const auto parsed = gc::parse_source_project_json(insert_theme("winter"));
    expect(static_cast<bool>(parsed), "a project choosing a season parses");
    expect(
        parsed.source.theme == gc::theme_index("winter"),
        "an authored theme is mapped"
    );

    const auto defaulted = gc::parse_source_project_json(source);
    expect(
        static_cast<bool>(defaulted) &&
            defaulted.source.theme == gc::default_theme,
        "a project that names no season takes the default theme, so it is "
        "drawn exactly as it was before the menu existed"
    );

    const auto refused = gc::parse_source_project_json(insert_theme("monsoon"));
    expect(
        !static_cast<bool>(refused),
        "a season the art library does not offer is refused"
    );
    expect(
        has_source_diagnostic(refused, gc::SourceDiagnosticCode::invalid_value),
        "the refusal names the value, not the syntax"
    );
}

// The game's recommendation for the optional close combat view. It is
// portable presentation rather than a rule: omission keeps the historical
// enabled default, an explicit recommendation survives compilation, and a
// player's local display choice remains outside this source entirely.
void maps_the_battle_closeup_default() {
    const std::string needle = R"json("contentRevision":)json";
    const auto with_flag = [&needle](const char* value) {
        std::string project{source};
        const auto at = project.find(needle);
        project.insert(
            at, std::string(R"json("battleCloseups":)json") + value + ","
        );
        return project;
    };

    const auto silent = gc::parse_source_project_json(source);
    const auto enabled = gc::parse_source_project_json(with_flag("true"));
    const auto disabled = gc::parse_source_project_json(with_flag("false"));
    expect(
        silent && enabled && disabled &&
            silent.source.battle_closeups == gc::default_battle_closeups &&
            enabled.source.battle_closeups &&
            !disabled.source.battle_closeups,
        "an authored close-up recommendation maps with the historical enabled "
        "default"
    );

    const auto silent_package = gc::compile(silent.source);
    const auto enabled_package = gc::compile(enabled.source);
    const auto disabled_package = gc::compile(disabled.source);
    expect(
        silent_package && enabled_package && disabled_package &&
            silent_package.package == enabled_package.package &&
            silent_package.package != disabled_package.package,
        "stating the old close-up default costs no package byte, while opting "
        "out reaches portable presentation"
    );

    const auto refused = gc::parse_source_project_json(with_flag("\"off\""));
    expect(
        !refused && has_source_diagnostic(
            refused, gc::SourceDiagnosticCode::invalid_value
        ),
        "a close-up recommendation must be a boolean rather than a private "
        "client vocabulary"
    );
}

void maps_authored_character_style() {
    const std::string needle = R"json("contentRevision":)json";
    const auto insert_style = [&needle](const char* name) {
        std::string project{source};
        const auto at = project.find(needle);
        project.insert(
            at, std::string(R"json("characterStyleId":")json") + name + "\","
        );
        return project;
    };

    const auto parsed = gc::parse_source_project_json(insert_style("medieval"));
    expect(
        static_cast<bool>(parsed), "a project choosing a character style parses"
    );
    expect(
        parsed.source.character_style == gc::character_style_index("medieval"),
        "an authored character style is mapped"
    );

    const auto defaulted = gc::parse_source_project_json(source);
    expect(
        static_cast<bool>(defaulted) &&
            defaulted.source.character_style == gc::default_character_style,
        "a project that names no character style takes the default style, so "
        "its characters are drawn exactly as they were before the menu existed"
    );

    // The second entry on the menu: a project that names it is drawn in it,
    // and it is not the default, so naming it is a visible choice.
    const auto second = gc::parse_source_project_json(insert_style("scifi"));
    expect(
        static_cast<bool>(second) &&
            second.source.character_style == gc::character_style_index("scifi"),
        "a project choosing the sci-fi style is mapped to it"
    );
    expect(
        gc::character_style_index("scifi") != gc::default_character_style,
        "the sci-fi style is a choice away from the default, not the default"
    );

    // Every commissioned style beyond the default pair. Each maps
    // to its own index, and no two styles share one, so the menu the schema,
    // the generator, the editor and this reader agree on is still one list in
    // one order.
    for (const auto* named :
         {"mythical", "nature", "sengoku", "undead", "pirates"}) {
        const auto parsed = gc::parse_source_project_json(insert_style(named));
        expect(
            static_cast<bool>(parsed) &&
                parsed.source.character_style == gc::character_style_index(named),
            "a project choosing a commissioned style is mapped to it"
        );
        expect(
            gc::character_style_index(named) != gc::default_character_style,
            "a commissioned style is a choice away from the default"
        );
    }
    expect(
        gc::character_style_index("mythical") != gc::character_style_index("nature")
            && gc::character_style_index("nature")
                   != gc::character_style_index("sengoku"),
        "every style on the menu holds its own index"
    );
    // Every name on the menu resolves to its own index, and every index on the
    // menu is claimed. Written as a sweep rather than as a pair so a style
    // appended later is covered by the assertion rather than by a reader
    // remembering to widen it.
    bool claimed[gc::character_style_count] = {};
    for (const auto* named :
         {"medieval", "scifi", "mythical", "nature", "sengoku", "undead",
          "pirates"}) {
        const auto index = gc::character_style_index(named);
        expect(index < gc::character_style_count, "a menu name resolves");
        expect(!claimed[index], "every style on the menu holds its own index");
        claimed[index] = true;
    }
    for (std::uint8_t index = 0; index < gc::character_style_count; ++index) {
        expect(claimed[index], "every index on the menu is a style a name reaches");
    }

    // The menu is appended to, never inserted into, and this is where that is
    // asserted rather than assumed. The index is what a compiled project
    // carries and what a console build resolves its art through, so a style
    // added anywhere but the end would not add a style. It would silently
    // change the drawing every project past the insertion point compiles to
    // use, with no field of any record having changed. It is also what lets two
    // commissions be drawn at once without either rewriting the other's art.
    // Written out rather than read from the library's own header: the check
    // beside `styles.h` below proves the reader and the generator agree with
    // each other, which any permutation would also satisfy. This one is the
    // list itself, so moving an entry has to be done here, deliberately.
    constexpr std::array<std::string_view, gc::character_style_count> menu = {
        "medieval", "scifi", "mythical", "nature", "sengoku", "undead",
        "pirates",
    };
    for (std::uint8_t index = 0; index < gc::character_style_count; ++index) {
        expect(
            gc::character_style_index(menu[index]) == index,
            "every style on the menu holds the index its position gives it, and "
            "an added style takes the next one rather than moving another"
        );
    }

    const auto refused = gc::parse_source_project_json(insert_style("gothic"));
    expect(
        !static_cast<bool>(refused),
        "a character style the art library does not offer is refused"
    );
    expect(
        has_source_diagnostic(refused, gc::SourceDiagnosticCode::invalid_value),
        "the refusal names the value, not the syntax"
    );

    // The style is presentation, so it may not disturb the choice beside it.
    const auto both = gc::parse_source_project_json(insert_style("medieval"));
    expect(
        both.source.theme == gc::default_theme,
        "choosing a character style leaves the season alone"
    );
}

// A character drawn in a style of its own. The project's style is a default
// and a theme, never a gate: any style the library holds is legal on any
// character, and a character that names none follows the game.
//
// Four things are worth asserting, and the third is the one the whole shape
// rests on: that an authored style is carried, that a character naming none
// carries the "names none" marker rather than a style, that the two resolve in
// that order (the game's, then the character's), and that a style the library
// does not hold is refused with the path naming the character rather than the
// project.
void maps_a_characters_own_style() {
    const std::string needle = R"json("factionId":"red",)json";
    const auto with_unit_style = [&needle](const char* name) {
        std::string project{source};
        const auto at = project.find(needle) + needle.size();
        project.insert(
            at, std::string(R"json("characterStyleId":")json") + name + "\","
        );
        return project;
    };
    // The project holds two characters in source order: the blue one, which
    // never names a style here, and the red one, which is the one the helper
    // above dresses.
    const auto plain = gc::parse_source_project_json(source);
    expect(static_cast<bool>(plain), "the vertical project still parses");
    expect(
        plain.source.unit_types.size() == 2,
        "the vertical project holds the two characters this asserts over"
    );
    expect(
        plain.source.unit_types.back().character_style ==
            gc::character_style_unnamed,
        "a character that names no style of its own carries the marker for "
        "'follows the game', not a style — which is what every character "
        "authored before this field existed says"
    );

    const auto raised = gc::parse_source_project_json(with_unit_style("undead"));
    expect(static_cast<bool>(raised), "a character naming its own style parses");
    expect(
        raised.source.unit_types.back().character_style ==
            gc::character_style_index("undead"),
        "a character's own style is mapped"
    );
    expect(
        raised.source.unit_types.front().character_style ==
            gc::character_style_unnamed,
        "and it is that character's alone: the one beside it still follows "
        "the game"
    );
    expect(
        raised.source.character_style == gc::default_character_style,
        "a character drawn as undead does not make the game an undead game"
    );

    // Every style on the menu is legal on a character, because the project's
    // choice is a default and never a gate. Written as a sweep so a style
    // appended later is covered rather than remembered.
    for (const auto* named :
         {"medieval", "scifi", "mythical", "nature", "sengoku", "undead",
          "pirates"}) {
        const auto parsed = gc::parse_source_project_json(with_unit_style(named));
        expect(
            static_cast<bool>(parsed) &&
                parsed.source.unit_types.back().character_style ==
                    gc::character_style_index(named),
            "any style the library holds may be named by any character"
        );
    }

    // The figure axis, on the same terms and asserted the same way. A figure
    // is the build a role is drawn at rather than the role, so it combines
    // freely with any style: the two are independent choices about the same
    // drawing, and neither gates the other.
    const std::string figure_needle = R"json("factionId":"blue",)json";
    const auto with_unit_figure = [&figure_needle](const char* name) {
        std::string project{source};
        const auto at = project.find(figure_needle) + figure_needle.size();
        project.insert(
            at, std::string(R"json("characterFigureId":")json") + name + "\","
        );
        return project;
    };
    expect(
        plain.source.unit_types.front().character_figure ==
            gc::character_figure_unnamed,
        "a character that names no figure carries the marker for 'follows the "
        "game', which is what every character drawn before figures says"
    );
    for (const auto* named : {"first", "second"}) {
        const auto parsed = gc::parse_source_project_json(with_unit_figure(named));
        expect(
            static_cast<bool>(parsed) &&
                parsed.source.unit_types.front().character_figure ==
                    gc::character_figure_index(named),
            "any figure the library draws may be named by any character"
        );
    }
    const auto bad_figure =
        gc::parse_source_project_json(with_unit_figure("stooped"));
    expect(
        !static_cast<bool>(bad_figure) &&
            has_source_diagnostic(
                bad_figure, gc::SourceDiagnosticCode::invalid_value
            ),
        "a figure the art library does not draw is refused by name"
    );

    // The menu is appended to, never inserted into, for the reason the style
    // menu is: the index is what a package carries and what a console build
    // resolves its art through, so moving an entry would silently redraw every
    // character past it.
    constexpr std::array<std::string_view, gc::character_figure_count>
        figure_menu = {"first", "second"};
    for (std::uint8_t index = 0; index < gc::character_figure_count; ++index) {
        expect(
            gc::character_figure_index(figure_menu[index]) == index,
            "every figure on the menu holds the index its position gives it"
        );
    }
    expect(
        gc::character_figure_index("first") == gc::default_character_figure,
        "the first figure is the default, so a project that names none is "
        "drawn exactly as it was before figures existed"
    );

    const auto refused = gc::parse_source_project_json(with_unit_style("gothic"));
    expect(
        !static_cast<bool>(refused),
        "a character style the art library does not offer is refused on a "
        "character too"
    );
    expect(
        has_source_diagnostic(refused, gc::SourceDiagnosticCode::invalid_value),
        "the refusal names the value, not the syntax"
    );
    bool named_the_character = false;
    for (const auto& diagnostic : refused.diagnostics) {
        named_the_character = named_the_character ||
            diagnostic.path.find("unitTypes") != std::string::npos;
    }
    expect(
        named_the_character,
        "and the path names the character, because a project may hold a "
        "hundred and only one of them is wrong"
    );
}

void maps_explicit_character_archetypes_and_preserves_cloned_appearance() {
    const std::string needle = R"json("factionId":"blue",)json";
    const auto with_archetype = [&needle](std::string_view value) {
        std::string project{source};
        project.insert(project.find(needle) + needle.size(),
                       "\"characterArchetypeId\":" + std::string(value) + ",");
        return project;
    };
    const auto plain = gc::parse_source_project_json(source);
    expect(plain && plain.source.unit_types.front().character_archetype ==
                       gc::archetype_unnamed,
           "an omitted visual archetype retains legacy inference");
    constexpr std::array<std::string_view, 8> ids{
        "knight", "archer", "mage", "stormcaller",
        "healer", "commander", "rogue", "beast",
    };
    for (std::uint8_t index = 0; index < ids.size(); ++index) {
        const auto parsed = gc::parse_source_project_json(
            with_archetype("\"" + std::string(ids[index]) + "\"")
        );
        expect(parsed && parsed.source.unit_types.front().character_archetype == index,
               "every exact archetype ID maps to its established presentation byte");
        expect(gc::character_archetype_index(ids[index]) == index &&
                   gc::character_archetype_ids[index] == ids[index],
               "exact source lookup and clone serialization share the art-library order");
    }
    for (const std::string_view invalid : {
             "\"scholar\"", "\"Mage\"", "\"royal mage\"", "\"mage \"", "\"\"",
             "2", "null", "true", "[]", "{}"
         }) {
        const auto parsed = gc::parse_source_project_json(with_archetype(invalid));
        expect(!parsed && std::any_of(
            parsed.diagnostics.begin(), parsed.diagnostics.end(),
            [](const gc::SourceDiagnostic& diagnostic) {
                return diagnostic.path == "$.unitTypes[0].characterArchetypeId";
            }), "invalid archetype values are rejected at the character's exact field");
    }
    const auto explicit_default = gc::parse_source_project_json(with_archetype("\"knight\""));
    expect(explicit_default && gc::compile(explicit_default.source).package ==
                                  gc::compile(plain.source).package,
           "recording the inferred default introduces no package bytes or format changes");

    for (const bool infer_from_class : {false, true}) {
        std::string mage_source{source};
        const std::string old_name = infer_from_class ? "Vanguard" : "Blue unit";
        mage_source.replace(mage_source.find(old_name), old_name.size(), "Mage");
        for (const bool independent_class : {false, true}) {
            const auto copied = independent_class
                ? gc::add_source_role_from_template_json(
                      mage_source, "blue_unit", "scholar", "scholar_class", "Scholar")
                : gc::add_source_unit_type_from_template_json(
                      mage_source, "blue_unit", "scholar", "Scholar");
            const auto reopened = gc::parse_source_project_json(copied.json);
            expect(copied && reopened, "copied appearance survives source serialization and reopen");
            if (!reopened) continue;
            const auto& scholar = reopened.source.unit_types.back();
            expect(scholar.name == "Scholar" && scholar.character_archetype == 2 &&
                       gc::resolved_archetype(reopened.source, scholar) == 2 &&
                       reopened.source.unit_types.front().character_archetype == gc::archetype_unnamed,
                   "copying a Mage preserves its appearance and the exact custom name without rewriting its template");
            if (independent_class) {
                expect(reopened.source.classes.back().name == "Scholar",
                       "an independent class keeps the author's exact custom name");
            }
            auto renamed = reopened.source;
            renamed.unit_types.back().name = "Sage";
            for (auto& role : renamed.classes) {
                if (role.id == scholar.class_id) role.name = "Healer";
            }
            expect(gc::resolved_archetype(renamed, renamed.unit_types.back()) == 2,
                   "later class and role renames cannot redraw a cloned character");
            const auto compiled = gc::compile(renamed);
            const auto loaded = pf::load_mock_package(
                compiled.package, {{0, 1, 0}, pf::TargetProfile::desktop, 0, 32, 1024}
            );
            expect(compiled && loaded, "the renamed role remains a valid portable package");
            if (!loaded) continue;
            const auto* record = loaded.package.find(
                pf::SectionType::presentation, pf::presentation_archetype_record_id
            );
            bool retained = false;
            if (record != nullptr) {
                for (std::uint32_t offset = 4; offset + 9 <= record->payload_size; offset += 9) {
                    std::uint64_t id = 0;
                    for (unsigned byte = 0; byte < 8; ++byte) {
                        id |= static_cast<std::uint64_t>(loaded.package.bytes[record->payload_offset + offset + byte]) << (byte * 8U);
                    }
                    if (id == scholar.id) retained = loaded.package.bytes[record->payload_offset + offset + 8] == 2;
                }
            }
            expect(retained, "the compiled presentation still draws the renamed Scholar as the original Mage");
        }
    }
    const auto explicit_beast = gc::add_source_role_from_template_json(
        with_archetype("\"beast\""), "blue_unit", "companion", "companion_class", "Companion");
    const auto beast = gc::parse_source_project_json(explicit_beast.json);
    expect(beast && beast.source.unit_types.back().character_archetype == 7,
           "cloning also preserves an already-explicit visual archetype");
}

// What a conversation between maps is drawn against. The fourth presentation
// choice and the first authored per record rather than per project, so the
// three things worth asserting are that a named backdrop is carried, that a
// scene naming none carries nothing (the byte the package writes is the
// difference between a rewritten campaign and an untouched one), and that the
// menu is one list in one order.
void maps_a_scene_backdrop() {
    const std::string needle = R"json("objectives":)json";
    const auto with_scene = [&needle](const std::string& scene) {
        std::string project{source};
        const auto at = project.find(needle);
        project.insert(at, R"json("dialogues": [{"id":"opening",)json" + scene +
                               R"json("name":"Opening"}],)json");
        return project;
    };

    const auto named = gc::parse_source_project_json(
        with_scene(R"json("backgroundId":"throne_hall",)json"));
    expect(
        static_cast<bool>(named), "a scene choosing a backdrop parses"
    );
    expect(
        named.source.dialogues.size() == 1 &&
            named.source.dialogues.front().backdrop ==
                gc::backdrop_index("throne_hall") + 1,
        "an authored backdrop is carried as its menu index plus one"
    );

    const auto silent = gc::parse_source_project_json(with_scene(""));
    expect(
        static_cast<bool>(silent) && silent.source.dialogues.size() == 1 &&
            silent.source.dialogues.front().backdrop == 0,
        "a scene that names no backdrop carries nothing, which is what keeps "
        "every campaign written before backdrops existed byte-identical"
    );

    // Every name on the menu resolves to its own index and every index is
    // claimed, written as a sweep so a backdrop appended later is covered.
    constexpr std::array<std::string_view, gc::backdrop_count> menu = {
        "throne_hall", "night_camp", "deep_wood", "mountain_dusk", "open_sea",
        "star_field", "crypt",
        "tavern_hearth", "village_square", "war_tent",
        "ancient_ruins", "desert_bazaar", "command_bridge",
    };
    bool claimed[gc::backdrop_count] = {};
    for (const auto& name : menu) {
        const auto index = gc::backdrop_index(name);
        expect(index < gc::backdrop_count, "a menu name resolves");
        expect(!claimed[index], "every backdrop holds its own index");
        claimed[index] = true;
    }
    for (std::uint8_t index = 0; index < gc::backdrop_count; ++index) {
        expect(claimed[index], "every index on the menu is a backdrop a name reaches");
        expect(
            gc::backdrop_index(menu[index]) == index,
            "every backdrop holds the index its position gives it, so an added "
            "backdrop takes the next one rather than moving another"
        );
    }

    const auto refused = gc::parse_source_project_json(
        with_scene(R"json("backgroundId":"observatory",)json"));
    expect(
        !static_cast<bool>(refused),
        "a backdrop the art library does not offer is refused"
    );
    expect(
        has_source_diagnostic(refused, gc::SourceDiagnosticCode::invalid_value),
        "the refusal names the value, not the syntax"
    );

    // Presentation, so it disturbs neither choice beside it.
    expect(
        named.source.theme == gc::default_theme &&
            named.source.character_style == gc::default_character_style,
        "choosing a backdrop leaves the season and the style alone"
    );
}

// Who a scene's speakers are. The join from a speaker string to a character is
// made here, by the one component that holds the cast and the lines together,
// so what is worth asserting is that it lands on the right entry, that a
// speaker nobody cast lands on none, and that the two ways a cast can be
// self-contradictory are refused rather than settled by picking one.
void maps_a_scene_cast() {
    const std::string needle = R"json("objectives":)json";
    const auto with_scene = [&needle](const std::string& body) {
        std::string project{source};
        const auto at = project.find(needle);
        project.insert(at, R"json("dialogues": [{"id":"opening",)json" + body +
                               R"json("name":"Opening"}],)json");
        return project;
    };
    constexpr std::string_view lines =
        R"json("lines":[{"speaker":"Ana","text":"One"},)json"
        R"json({"speaker":"Bo","text":"Two"},)json"
        R"json({"speaker":"Ana","text":"Three"},)json"
        R"json({"speaker":"Nobody","text":"Four"}],)json";

    const auto cast = gc::parse_source_project_json(with_scene(
        R"json("cast":[{"speaker":"Ana","unitTypeId":"blue_unit"},)json"
        R"json({"speaker":"Bo","unitTypeId":"red_unit"}],)json" +
        std::string{lines}
    ));
    expect(static_cast<bool>(cast), "a scene naming its cast parses");
    const auto& scene = cast.source.dialogues.front();
    expect(
        scene.cast.size() == 2 &&
            scene.cast[0].unit_type_id ==
                grandleon::core::stable_content_id_v1("blue_unit") &&
            scene.cast[1].unit_type_id ==
                grandleon::core::stable_content_id_v1("red_unit"),
        "a cast entry carries the unit type identity it names"
    );
    expect(
        scene.lines.size() == 4 && scene.lines[0].cast_entry == 1 &&
            scene.lines[1].cast_entry == 2 && scene.lines[2].cast_entry == 1,
        "every line is joined to the entry its speaker names, and one "
        "character speaking twice is the same entry both times"
    );
    expect(
        scene.lines[3].cast_entry == 0,
        "a speaker the cast does not name is joined to nobody, which is what "
        "every line carried before a scene could name anybody"
    );

    // A scene with lines and no cast at all: every line names nobody, which is
    // the state that keeps every package written before this byte-identical.
    const auto silent =
        gc::parse_source_project_json(with_scene(std::string{lines}));
    expect(
        static_cast<bool>(silent) &&
            silent.source.dialogues.front().cast.empty(),
        "a scene that casts nobody carries no cast"
    );
    bool any_named = false;
    for (const auto& line : silent.source.dialogues.front().lines) {
        if (line.cast_entry != 0) any_named = true;
    }
    expect(!any_named, "and joins none of its lines to anybody");

    // Two answers to "who is Ana" is a question this reader must not settle by
    // picking one.
    const auto twice = gc::parse_source_project_json(with_scene(
        R"json("cast":[{"speaker":"Ana","unitTypeId":"blue_unit"},)json"
        R"json({"speaker":"Ana","unitTypeId":"red_unit"}],)json" +
        std::string{lines}
    ));
    expect(
        !static_cast<bool>(twice) &&
            has_source_diagnostic(
                twice, gc::SourceDiagnosticCode::invalid_value
            ),
        "one speaker cast twice is refused"
    );

    // What renaming a speaker leaves behind. Its symptom on screen is the old
    // drawing rather than an error, so it has to be an error here.
    const auto unspoken = gc::parse_source_project_json(with_scene(
        R"json("cast":[{"speaker":"Ana","unitTypeId":"blue_unit"},)json"
        R"json({"speaker":"Cy","unitTypeId":"red_unit"}],)json" +
        std::string{lines}
    ));
    expect(
        !static_cast<bool>(unspoken) &&
            has_source_diagnostic(
                unspoken, gc::SourceDiagnosticCode::invalid_value
            ),
        "a cast entry that speaks no line is refused"
    );
    bool named_the_entry = false;
    for (const auto& diagnostic : unspoken.diagnostics) {
        if (diagnostic.path == "$.dialogues[0].cast[1].speaker") {
            named_the_entry = true;
        }
    }
    expect(
        named_the_entry,
        "and the refusal names the entry an author can find, at the position "
        "it was authored at"
    );

    // Presentation, so it disturbs neither the backdrop beside it nor the
    // words themselves. The approved display name is not the cast's to change.
    expect(
        cast.source.dialogues.front().backdrop == 0 &&
            scene.lines[0].speaker == "Ana" &&
            scene.lines[3].speaker == "Nobody",
        "casting a scene leaves its backdrop and every speaker string alone"
    );
}

// The order the turns come in is a rule, and the only one a project may state
// once for every battle. The reader resolves it where the encounter's byte is
// already decided: a board that states its own keeps it, a board that states
// nothing takes the game's default, and a project that states no default is the
// project it always was, byte for byte.
void maps_the_game_wide_turn_order() {
    const std::string needle = R"json("contentRevision":)json";
    const auto insert_default = [&needle](const char* name) {
        std::string project{source};
        const auto at = project.find(needle);
        project.insert(
            at, std::string(R"json("defaultTurnOrder":")json") + name + "\","
        );
        return project;
    };
    const auto with_board_order = [](const std::string& project,
                                     const char* name) {
        const std::string board = R"json("kind":"encounter",)json";
        std::string result{project};
        const auto at = result.find(board) + board.size();
        result.insert(
            at, std::string(R"json("turnOrder":")json") + name + "\","
        );
        return result;
    };

    const auto defaulted = gc::parse_source_project_json(source);
    expect(
        static_cast<bool>(defaulted) &&
            defaulted.source.encounters.front().turn_order ==
                gc::TurnOrder::alternating,
        "a project that states no default leaves a board that states nothing "
        "alternating, which is what it always was"
    );

    const auto inherited =
        gc::parse_source_project_json(insert_default("initiative"));
    expect(
        static_cast<bool>(inherited) &&
            inherited.source.encounters.front().turn_order ==
                gc::TurnOrder::initiative,
        "a board that states no turn order takes the game's default"
    );

    const auto overridden = gc::parse_source_project_json(
        with_board_order(insert_default("initiative"), "sideBlocks")
    );
    expect(
        static_cast<bool>(overridden) &&
            overridden.source.encounters.front().turn_order ==
                gc::TurnOrder::side_blocks,
        "a board that states its own turn order keeps it against the default"
    );

    // The one that would be silently wrong if the default were applied over an
    // authored value: alternating is both the fallback and a real choice, so a
    // board authoring it must survive a project defaulting to something else.
    const auto authored_alternating = gc::parse_source_project_json(
        with_board_order(insert_default("sideBlocks"), "alternating")
    );
    expect(
        static_cast<bool>(authored_alternating) &&
            authored_alternating.source.encounters.front().turn_order ==
                gc::TurnOrder::alternating,
        "a board that authors alternating keeps it under a different default"
    );

    // The package does not grow and does not move: stating the default a
    // project already had produces the same bytes, because the resolution
    // happens before the one byte an encounter has always carried.
    const auto stated =
        gc::parse_source_project_json(insert_default("alternating"));
    const auto silent_bytes = gc::compile(defaulted.source);
    const auto stated_bytes = gc::compile(stated.source);
    expect(
        static_cast<bool>(silent_bytes) && static_cast<bool>(stated_bytes) &&
            silent_bytes.package == stated_bytes.package,
        "stating the default a project already had compiles to the same bytes"
    );

    const auto refused = gc::parse_source_project_json(insert_default("speed"));
    expect(
        !static_cast<bool>(refused),
        "a turn order the simulation does not offer is refused"
    );
    expect(
        has_source_diagnostic(refused, gc::SourceDiagnosticCode::invalid_value),
        "the refusal names the value, not the syntax"
    );
}

void maps_the_campaign_player_mode() {
    const auto with_mode = [](std::string_view mode) {
        return source_with(
            R"json("id":"demo","name":"Demo campaign",)json",
            std::string(R"json("id":"demo","name":"Demo campaign","playerMode":")json") +
                std::string(mode) + "\","
        );
    };

    const auto omitted = gc::parse_source_project_json(source);
    const auto one = gc::parse_source_project_json(with_mode("one"));
    const auto two = gc::parse_source_project_json(with_mode("two"));
    const auto choice = gc::parse_source_project_json(with_mode("choice"));
    expect(
        omitted && one && two && choice &&
            omitted.source.campaigns.front().player_mode ==
                gc::LocalPlayerMode::one &&
            one.source.campaigns.front().player_mode ==
                gc::LocalPlayerMode::one &&
            two.source.campaigns.front().player_mode ==
                gc::LocalPlayerMode::two &&
            choice.source.campaigns.front().player_mode ==
                gc::LocalPlayerMode::choice,
        "campaign launch policy maps one, two, choice, and the legacy solo "
        "default without changing battle ownership"
    );

    const auto unknown = gc::parse_source_project_json(with_mode("crowd"));
    expect(
        !unknown && has_source_diagnostic(
            unknown, gc::SourceDiagnosticCode::invalid_value
        ),
        "a player mode outside the portable vocabulary is refused"
    );
}

// What a fall costs the company is a rule too, and the second one a project may
// state once for the whole game. Unlike the turn order it is not resolved away
// in the reader: it is carried on the source and written on every campaign
// record. So what is asserted here is that the words arrive, that a word off
// the menu is refused, and that a project saying nothing is the project it
// always was, byte for byte.
void maps_the_character_loss_rule() {
    const std::string needle = R"json("contentRevision":)json";
    const auto with_rule = [&needle](const char* name) {
        std::string project{source};
        const auto at = project.find(needle);
        project.insert(
            at, std::string(R"json("characterLoss":")json") + name + "\","
        );
        return project;
    };

    const auto silent = gc::parse_source_project_json(source);
    expect(
        static_cast<bool>(silent) &&
            silent.source.character_loss == gc::CharacterLoss::permanent,
        "a project that states no rule loses a fallen character for good, "
        "which is the only thing a fall ever meant before this"
    );

    const auto carried = gc::parse_source_project_json(with_rule("recoverable"));
    expect(
        static_cast<bool>(carried) &&
            carried.source.character_loss == gc::CharacterLoss::recoverable,
        "a project that states its characters are carried off says so on the "
        "source the compiler reads"
    );

    // The two settings are separate, and stating one must not answer for the
    // other: a project that only changes what a fall costs protects nobody.
    expect(
        static_cast<bool>(carried) && !carried.source.invulnerable_for_testing,
        "and asks for no testing invulnerability by saying it, because the "
        "testing aid is not a value of this rule"
    );

    // The package does not grow and does not move. Two claims here, and both
    // matter: a project that says nothing writes no tail, and a project that
    // says in words the thing an absent rule already means writes no tail
    // either. A board authoring alternating is shown the same courtesy.
    const auto stated_default = gc::parse_source_project_json(
        with_rule("permanent")
    );
    const auto silent_bytes = gc::compile(silent.source);
    const auto stated_bytes = gc::compile(stated_default.source);
    const auto carried_bytes = gc::compile(carried.source);
    expect(
        static_cast<bool>(silent_bytes) && static_cast<bool>(stated_bytes) &&
            silent_bytes.package == stated_bytes.package,
        "stating permanent loss in so many words compiles to the same bytes as "
        "stating nothing, so no golden and no console expectation moves"
    );
    expect(
        static_cast<bool>(carried_bytes) &&
            carried_bytes.package != silent_bytes.package,
        "and stating a rule the campaign did not already follow does reach the "
        "package, so the claim above is about silence and not about the tail "
        "never being written"
    );

    const auto refused = gc::parse_source_project_json(with_rule("invincible"));
    expect(
        !static_cast<bool>(refused),
        "a fate for a fallen character that is not on the menu is refused "
        "rather than replaced, because falling back to permanent loss would "
        "hide a misspelling that costs a player their characters"
    );
    expect(
        has_source_diagnostic(refused, gc::SourceDiagnosticCode::invalid_value),
        "the refusal names the value, not the syntax"
    );
}

// The testing aid beside it. Deliberately not a third value of the rule above,
// and deliberately in the package all the same: it changes what the rules do,
// so two people holding the same package must get the same battles.
void maps_the_testing_invulnerability() {
    const std::string needle = R"json("contentRevision":)json";
    const auto with_flag = [&needle](const char* value) {
        std::string project{source};
        const auto at = project.find(needle);
        project.insert(
            at, std::string(R"json("invulnerableForTesting":)json") + value + ","
        );
        return project;
    };

    const auto silent = gc::parse_source_project_json(source);
    expect(
        static_cast<bool>(silent) && !silent.source.invulnerable_for_testing,
        "a project that asks for nothing protects nobody, which is what every "
        "project before this setting existed did"
    );

    const auto asked = gc::parse_source_project_json(with_flag("true"));
    expect(
        static_cast<bool>(asked) && asked.source.invulnerable_for_testing,
        "a project that asks for it says so on the source the compiler reads"
    );
    expect(
        static_cast<bool>(asked) &&
            asked.source.character_loss == gc::CharacterLoss::permanent,
        "and says nothing about what a fall costs, because these are two "
        "settings and not one"
    );

    // Written down as false is the same project as one that never mentioned
    // it, for the same reason an empty menu is: absent is how nothing is said.
    const auto declined = gc::parse_source_project_json(with_flag("false"));
    const auto silent_bytes = gc::compile(silent.source);
    const auto declined_bytes = gc::compile(declined.source);
    const auto asked_bytes = gc::compile(asked.source);
    expect(
        static_cast<bool>(declined) && !declined.source.invulnerable_for_testing,
        "asking for it and saying no is asking for nothing"
    );
    expect(
        static_cast<bool>(silent_bytes) && static_cast<bool>(declined_bytes) &&
            silent_bytes.package == declined_bytes.package,
        "and compiles to the same bytes as a project that never mentioned it"
    );
    expect(
        static_cast<bool>(asked_bytes) &&
            asked_bytes.package != silent_bytes.package,
        "while asking for it reaches the package, because it is canonical: a "
        "client that could switch it on for itself would be a client whose "
        "battles nobody else could reproduce"
    );

    const auto refused = gc::parse_source_project_json(with_flag(R"json("yes")json"));
    expect(
        !static_cast<bool>(refused),
        "and a value that is not a yes or a no is refused"
    );
    expect(
        has_source_diagnostic(refused, gc::SourceDiagnosticCode::invalid_value),
        "the refusal names the value, not the syntax"
    );
}

// What a class crosses is a rule, so the reader carries the authored words
// into the bits the engine acts on, refuses a word the vocabulary does not
// hold, and leaves a class that says nothing walking.
void maps_authored_traversal() {
    const std::string needle = R"json("allowedWeaponTypeIds":["blade"])json";
    const auto with_traversal = [&needle](const char* fields) {
        std::string project{source};
        const auto at = project.find(needle);
        project.insert(
            at + needle.size(),
            std::string(R"json(,"traversal":{)json") + fields + "}"
        );
        return project;
    };

    const auto walker = gc::parse_source_project_json(source);
    expect(
        static_cast<bool>(walker) &&
            walker.source.classes.front().crossings == gc::crossing_none,
        "a class that authors no traversal walks, which is what every class "
        "did before terrain could stop anyone"
    );

    const auto flier = gc::parse_source_project_json(
        with_traversal(R"json("flying":true)json")
    );
    expect(
        static_cast<bool>(flier) &&
            flier.source.classes.front().crossings == gc::crossing_every,
        "an authored flier crosses everything"
    );

    const auto grounded = gc::parse_source_project_json(
        with_traversal(R"json("flying":false)json")
    );
    expect(
        static_cast<bool>(grounded) &&
            grounded.source.classes.front().crossings == gc::crossing_none,
        "authoring flight as false is a walker, not a flier"
    );

    const auto wader = gc::parse_source_project_json(
        with_traversal(R"json("crossings":["water"])json")
    );
    expect(
        static_cast<bool>(wader) &&
            wader.source.classes.front().crossings == gc::crossing_water,
        "a named crossing is carried on its own"
    );

    const auto both = gc::parse_source_project_json(
        with_traversal(R"json("crossings":["water","heights"])json")
    );
    expect(
        static_cast<bool>(both) &&
            both.source.classes.front().crossings ==
                static_cast<std::uint8_t>(
                    gc::crossing_water | gc::crossing_heights
                ),
        "two named crossings are both carried"
    );

    const auto refused = gc::parse_source_project_json(
        with_traversal(R"json("crossings":["lava"])json")
    );
    expect(
        !static_cast<bool>(refused),
        "a crossing the vocabulary does not name is refused"
    );
    expect(
        has_source_diagnostic(refused, gc::SourceDiagnosticCode::invalid_value),
        "the refusal names the value, not the syntax"
    );
}

void agrees_with_the_art_library() {
    expect(
        grandleon_theme_count == static_cast<int>(gc::theme_count),
        "the theme menu is one list: the reader holds as many as the library"
    );
    for (int index = 0; index < grandleon_theme_count; ++index) {
        expect(
            gc::theme_index(grandleon_theme_names[index]) == index,
            "every theme resolves to its own position in the library's menu"
        );
    }
    expect(
        grandleon_character_style_count ==
            static_cast<int>(gc::character_style_count),
        "the character style menu is one list: the reader holds as many as "
        "the library"
    );
    for (int index = 0; index < grandleon_character_style_count; ++index) {
        expect(
            gc::character_style_index(grandleon_character_style_names[index]) ==
                index,
            "every character style resolves to its own position in the "
            "library's menu"
        );
    }
    expect(
        gc::character_style_index("gothic") == gc::character_style_count,
        "a style the library does not hold resolves to no menu position"
    );
    expect(
        grandleon_character_figure_count ==
            static_cast<int>(gc::character_figure_count),
        "the figure menu is one list: the reader holds as many as the library"
    );
    for (int index = 0; index < grandleon_character_figure_count; ++index) {
        expect(
            gc::character_figure_index(
                grandleon_character_figure_names[index]
            ) == index,
            "every figure resolves to its own position in the library's menu"
        );
    }
    expect(
        gc::character_figure_index("stooped") == gc::character_figure_count,
        "a figure the library does not draw resolves to no menu position"
    );
    expect(
        grandleon_backdrop_count == static_cast<int>(gc::backdrop_count),
        "the backdrop menu is one list: the reader holds as many as the library"
    );
    for (int index = 0; index < grandleon_backdrop_count; ++index) {
        expect(
            gc::backdrop_index(grandleon_backdrop_names[index]) == index,
            "every backdrop resolves to its own position in the library's menu"
        );
    }
    expect(
        gc::backdrop_index("observatory") == gc::backdrop_count,
        "a backdrop the library does not hold resolves to no menu position"
    );
    // The bands are the whole of a backdrop, so a library that published an
    // empty one, or one whose bands did not fill the frame, would be a
    // backdrop no client could draw. Checked against the header every client
    // reads rather than against the generator that wrote it.
    for (int index = 0; index < grandleon_backdrop_count; ++index) {
        const int bands = grandleon_backdrop_band_count[index];
        expect(bands > 0, "every backdrop names at least one band");
        int rows = 0;
        for (int band = 0; band < bands; ++band) {
            rows += grandleon_backdrop_bands[index][band][1];
            expect(
                grandleon_backdrop_bands[index][band][0] ==
                    rows - grandleon_backdrop_bands[index][band][1],
                "a band begins where the band above it ended"
            );
        }
        expect(
            rows == grandleon_backdrop_rows,
            "a backdrop's bands fill the frame exactly, top to bottom"
        );
    }
    expect(
        grandleon_archetype_count == static_cast<int>(gc::archetype_count),
        "the archetype roster is one list: the reader holds as many as the "
        "library"
    );
    for (int index = 0; index < grandleon_archetype_count; ++index) {
        expect(
            gc::archetype_index(grandleon_archetype_names[index]) == index,
            "every archetype the library publishes selects its own position"
        );
    }
    expect(
        gc::archetype_index("quartermaster") == gc::archetype_unnamed,
        "a name the roster does not spell selects no archetype"
    );
    expect(
        gc::archetype_default < gc::archetype_count,
        "the archetype a unit type that names none wears is drawable"
    );
    expect(
        grandleon_terrain_kind_count == static_cast<int>(gc::terrain_kind_count),
        "the terrain registry is one list"
    );
    for (int kind = 0; kind < grandleon_terrain_kind_count; ++kind) {
        for (int word = 0; word < grandleon_terrain_keyword_count; ++word) {
            const char* keyword = grandleon_terrain_keywords[kind][word];
            if (keyword == nullptr) continue;
            expect(
                gc::terrain_kind_index(keyword) == kind,
                "every keyword the library publishes selects its own terrain"
            );
        }
    }
    // The convention itself, not just the table: a name is matched by the
    // words inside it, in the library's order.
    expect(
        gc::terrain_kind_index("Stone Bridge") ==
            gc::terrain_kind_index("road"),
        "a name is matched case-insensitively by the words inside it"
    );
    expect(
        gc::terrain_kind_index("mountain road") ==
            gc::terrain_kind_index("road"),
        "an ambiguous name is settled by the library's match order"
    );
    expect(
        gc::terrain_kind_index("crystal") == gc::terrain_kind_unknown,
        "a name the library does not know resolves to no terrain, so a "
        "presenter can draw its own fallback"
    );
}

void caps_json_nesting_depth() {
    // The parser also runs on the Nintendo 64's small stack, so nesting must
    // fail as a diagnostic well before it can exhaust the stack.
    std::string deep = "{\"a\":";
    for (int level = 0; level < 200; ++level) deep += "[";
    deep += "1";
    for (int level = 0; level < 200; ++level) deep += "]";
    deep += "}";
    const auto parsed = gc::parse_source_project_json(deep);
    expect(!static_cast<bool>(parsed), "deep nesting is rejected");
    expect(
        has_source_diagnostic(parsed, gc::SourceDiagnosticCode::invalid_json),
        "deep nesting is a syntax diagnostic, not a crash"
    );

    // The canonical project sits nowhere near the cap and still parses.
    expect(
        static_cast<bool>(gc::parse_source_project_json(source)),
        "ordinary nesting is untouched by the cap"
    );
}

// The canonical project with one substring swapped, which is how every case
// below states the single thing it is about.
std::string source_with(std::string_view needle, std::string_view replacement) {
    std::string document{source};
    const auto position = document.find(needle);
    if (position == std::string::npos) return document;
    document.replace(position, needle.size(), replacement);
    return document;
}

void updates_one_dialogue_line_without_retyping_the_project() {
    std::string with_dialogue = source_with(
        R"json("campaigns": [{)json",
        R"json("dialogues": [{
    "id":"briefing","name":"Briefing",
    "cast":[{"speaker":"Guide","unitTypeId":"blue_unit"}],
    "lines":[
      {"speaker":"Guide","text":"The old line."},
      {"speaker":"Guide","text":"The second line."}
    ]
  }],
  "campaigns": [{)json"
    );
    const std::string_view entries = R"json("entries":[)json";
    with_dialogue.insert(with_dialogue.find(entries) + entries.size(), R"json(
      {"id":"dialogues.briefing.lines.0.text","source":"The old line.","text":"Primeira fala."},
      {"id":"dialogues.briefing.lines.1.text","source":"The second line.","text":"Segunda fala."},
      {"id":"dialogues.briefing.lines.1.speaker","source":"Guide","text":"Guia"},
    )json");
    const auto translation = [](const gc::SourceParseResult& parsed, std::string_view id) {
        if (!parsed || parsed.source.translations.empty()) return std::string{};
        const auto& messages = parsed.source.translations.front().entries;
        const auto found = std::find_if(messages.begin(), messages.end(),
            [id](const auto& entry) { return entry.id == id; });
        return found == messages.end() ? std::string{} : found->text;
    };
    const auto updated = gc::update_source_dialogue_line_json(
        with_dialogue, "briefing", 0, "Guide", "A new \"portable\" line."
    );
    expect(static_cast<bool>(updated), "one dialogue line is editable");
    const auto parsed = gc::parse_source_project_json(updated.json);
    expect(
        parsed && parsed.source.dialogues.size() == 1 &&
            parsed.source.dialogues.front().lines.size() == 2 &&
            parsed.source.dialogues.front().lines.front().speaker == "Guide" &&
            parsed.source.dialogues.front().lines.front().text ==
                "A new \"portable\" line." &&
            parsed.source.dialogues.front().lines.back().text ==
                "The second line.",
        "the selected line changes and its neighbour does not"
    );
    expect(
        updated.json.find("20.0") == std::string::npos &&
            updated.json.find(R"json("health": 20)json") !=
                std::string::npos,
        "dialogue editing preserves unrelated integer tokens"
    );
    expect(
        !gc::update_source_dialogue_line_json(
            with_dialogue, "briefing", 2, "Guide", "Outside"
        ),
        "a dialogue line outside the scene is refused"
    );
    expect(
        !gc::update_source_dialogue_line_json(
            with_dialogue, "missing", 0, "Guide", "Outside"
        ),
        "an unknown dialogue is refused"
    );
    expect(
        !gc::update_source_dialogue_line_json(
            with_dialogue, "briefing", 0, "Guide",
            std::string(4097, 'x')
        ),
        "text wider than the source schema is refused"
    );
    expect(
        !gc::update_source_dialogue_line_json(
            with_dialogue, "briefing", 0, "", "Still here"
        ) &&
            !gc::update_source_dialogue_line_json(
                with_dialogue, "briefing", 0, "Guide", ""
            ),
        "a dialogue line cannot lose its speaker or text"
    );

    const auto inserted = gc::insert_source_dialogue_line_json(
        with_dialogue, "briefing", 0, "Scout", "The road is open."
    );
    const auto parsed_inserted =
        gc::parse_source_project_json(inserted.json);
    expect(
        inserted && parsed_inserted &&
            parsed_inserted.source.dialogues.front().lines.size() == 3 &&
            parsed_inserted.source.dialogues.front().lines[0].text ==
                "The old line." &&
            parsed_inserted.source.dialogues.front().lines[1].speaker ==
                "Scout" &&
            parsed_inserted.source.dialogues.front().lines[1].text ==
                "The road is open." &&
            parsed_inserted.source.dialogues.front().lines[2].text ==
                "The second line." &&
            gc::compile(parsed_inserted.source),
        "a new line is inserted after the selected line and stays playable"
    );
    expect(
        translation(parsed_inserted, "dialogues.briefing.lines.1.text").empty() &&
            translation(parsed_inserted, "dialogues.briefing.lines.2.text") == "Segunda fala." &&
            translation(parsed_inserted, "dialogues.briefing.lines.2.speaker") == "Guia",
        "insertion leaves the new line untranslated and moves the later text and speaker together"
    );

    const auto moved = gc::move_source_dialogue_line_json(
        inserted.json, "briefing", 1, 0
    );
    const auto parsed_moved = gc::parse_source_project_json(moved.json);
    expect(
        moved && parsed_moved &&
            parsed_moved.source.dialogues.front().lines.front().text ==
                "The road is open." &&
            parsed_moved.source.dialogues.front().lines[1].text ==
                "The old line.",
        "a dialogue line can move earlier without changing its neighbours"
    );
    const auto later = gc::move_source_dialogue_line_json(moved.json, "briefing", 1, 2);
    const auto parsed_later = gc::parse_source_project_json(later.json);
    expect(
        translation(parsed_later, "dialogues.briefing.lines.1.text") == "Segunda fala." &&
            translation(parsed_later, "dialogues.briefing.lines.2.text") == "Primeira fala.",
        "moving a translated line later keeps each translation with its line"
    );

    const auto removed = gc::remove_source_dialogue_line_json(
        moved.json, "briefing", 0
    );
    const auto parsed_removed = gc::parse_source_project_json(removed.json);
    expect(
        removed && parsed_removed &&
            parsed_removed.source.dialogues.front().lines.size() == 2 &&
            parsed_removed.source.dialogues.front().lines.front().text ==
                "The old line." &&
            gc::compile(parsed_removed.source),
        "a selected line can be removed while the scene stays playable"
    );

    const auto one_line = gc::remove_source_dialogue_line_json(
        removed.json, "briefing", 1
    );
    const auto parsed_one_line = gc::parse_source_project_json(one_line.json);
    expect(
        translation(parsed_one_line, "dialogues.briefing.lines.0.text") == "Primeira fala." &&
            translation(parsed_one_line, "dialogues.briefing.lines.1.text").empty() &&
            translation(parsed_one_line, "dialogues.briefing.lines.1.speaker").empty() &&
            translation(parsed_one_line, "campaigns.demo.members.blue_one.name") == "Azul Um",
        "removal drops only the deleted line's translations"
    );
    expect(
        one_line &&
            !gc::remove_source_dialogue_line_json(
                one_line.json, "briefing", 0
            ),
        "the creator cannot remove a scene's final line"
    );
    expect(
        !gc::insert_source_dialogue_line_json(
            with_dialogue, "briefing", 2, "Guide", "Outside"
        ) &&
            !gc::move_source_dialogue_line_json(
                with_dialogue, "briefing", 0, 2
            ),
        "line insertion and movement refuse positions outside the scene"
    );

    const auto recast = gc::set_source_dialogue_line_character_json(
        with_dialogue, "briefing", 0, "Scout", "red_unit",
        "The scout found a road."
    );
    const auto parsed_recast = gc::parse_source_project_json(recast.json);
    expect(
        recast && parsed_recast &&
            parsed_recast.source.dialogues.front().cast.size() == 2 &&
            parsed_recast.source.dialogues.front().lines[0].speaker ==
                "Scout" &&
            parsed_recast.source.dialogues.front().lines[0].cast_entry == 2 &&
            parsed_recast.source.dialogues.front().lines[1].cast_entry == 1 &&
            gc::compile(parsed_recast.source),
        "choosing a character recasts one line without disturbing another"
    );
    const auto recast_last_old_line =
        gc::set_source_dialogue_line_character_json(
            recast.json, "briefing", 1, "Scout", "red_unit",
            "The second scout line."
        );
    const auto parsed_last_old =
        gc::parse_source_project_json(recast_last_old_line.json);
    expect(
        recast_last_old_line && parsed_last_old &&
            parsed_last_old.source.dialogues.front().cast.size() == 1 &&
            parsed_last_old.source.dialogues.front().cast.front().speaker ==
                "Scout" &&
            parsed_last_old.source.dialogues.front().lines[0].cast_entry == 1 &&
            parsed_last_old.source.dialogues.front().lines[1].cast_entry == 1,
        "a cast entry is removed when its final spoken line changes speaker"
    );
    const auto without_character_art =
        gc::set_source_dialogue_line_character_json(
            recast_last_old_line.json, "briefing", 0, "Scout", "",
            "The scout stays unnamed."
        );
    const auto parsed_without_character =
        gc::parse_source_project_json(without_character_art.json);
    expect(
        without_character_art && parsed_without_character &&
            parsed_without_character.source.dialogues.front().cast.empty() &&
            parsed_without_character.source.dialogues.front().lines[0]
                    .cast_entry == 0 &&
            parsed_without_character.source.dialogues.front().lines[1]
                    .cast_entry == 0 &&
            gc::compile(parsed_without_character.source),
        "character art can be removed without removing the spoken lines"
    );
    expect(
        !gc::set_source_dialogue_line_character_json(
            with_dialogue, "briefing", 0, "Scout", "missing_unit",
            "Nobody can draw this."
        ),
        "a dialogue line cannot cast an unknown portable character"
    );

    const auto with_backdrop = gc::set_source_dialogue_backdrop_json(
        with_dialogue, "briefing", "night_camp"
    );
    const auto parsed_backdrop =
        gc::parse_source_project_json(with_backdrop.json);
    expect(
        with_backdrop && parsed_backdrop &&
            parsed_backdrop.source.dialogues.front().backdrop ==
                gc::backdrop_index("night_camp") + 1 &&
            gc::compile(parsed_backdrop.source),
        "a scene backdrop is editable without changing its portable story"
    );
    const auto cleared_backdrop = gc::set_source_dialogue_backdrop_json(
        with_backdrop.json, "briefing", ""
    );
    const auto parsed_cleared =
        gc::parse_source_project_json(cleared_backdrop.json);
    expect(
        cleared_backdrop && parsed_cleared &&
            parsed_cleared.source.dialogues.front().backdrop == 0 &&
            cleared_backdrop.json.find("backgroundId") == std::string::npos,
        "flat presentation removes the optional backdrop field"
    );
    expect(
        !gc::set_source_dialogue_backdrop_json(
            with_dialogue, "briefing", "private_backdrop"
        ),
        "a backdrop outside the shared art library is refused"
    );
}

void placement_edits_use_each_opening_formation() {
    const auto with_guard = source_with(
        R"json("placements":[)json",
        R"json("placements":[
           {"id":"coop_guard","unitTypeId":"red_unit","side":"second","x":1,"y":1,
            "minimumPlayers":2,"twoPlayerPosition":{"x":0,"y":1}},)json"
    );
    const auto fixture = gc::resize_source_map_json(with_guard, "field", 2, 2, "plain");
    const auto initial = gc::parse_source_project_json(fixture.json);
    expect(initial && gc::compile(initial.source), "both opening formations compile with the guard's override");
    const auto moved = gc::move_source_placement_json(fixture.json, "demo", "battle", "blue_1", 1, 1);
    expect(static_cast<bool>(moved), "move accepts a tile unused in both formations");
    const auto added = gc::add_source_placement_json(
        fixture.json, "demo", "battle", "red_2", "red_unit", "second", "", 1, 1
    );
    expect(static_cast<bool>(added), "add accepts a tile unused in both formations");
    expect(!gc::move_source_placement_json(fixture.json, "demo", "battle", "blue_1", 0, 1),
        "moving onto a co-op opening tile is refused");
    expect(!gc::move_source_placement_json(fixture.json, "demo", "battle", "blue_1", 1, 0),
        "moving onto a shared opening tile is refused");
}

void chapter_reuse_preserves_reinforcement_triggers() {
    auto fixture = source_with(
        R"json("placements":[)json",
        R"json("entryAreas":[
           {"id":"gate","name":"Gate","tiles":[{"x":1,"y":0}],
            "wavePlacementIds":["wave"]}
         ],
         "placements":[
           {"id":"wave","unitTypeId":"red_unit","side":"second","x":1,"y":0},)json"
    );
    const auto initial = gc::parse_source_project_json(fixture);
    expect(initial && gc::compile(initial.source),
        "an entry reinforcement can wait on an opening opponent's cell");
    const auto moved = gc::move_source_placement_json(
        fixture, "demo", "battle", "wave", 0, 0
    );
    expect(static_cast<bool>(moved),
        "an entry reinforcement can move to another occupied opening cell");
    const auto moved_opening = gc::move_source_placement_json(
        fixture, "demo", "battle", "blue_1", 1, 0
    );
    expect(!moved_opening,
        "two opening placements still cannot share a cell");
    const auto next = gc::add_source_campaign_chapter_json(
        fixture, "demo", "battle", "next_map", "Next Map", "next_story",
        "Next Story", "next_battle", "Next Battle", "forest"
    );
    const auto alternate = gc::add_source_campaign_branch_json(
        fixture, "demo", "battle", "end", "defeat_all_opponents", "defeat",
        "alternate_map", "Alternate Map", "alternate_story", "Alternate Story",
        "alternate_battle", "Alternate Battle", "forest"
    );
    for (const auto* chapter : {&next, &alternate}) {
        const auto parsed = gc::parse_source_project_json(chapter->json);
        expect(*chapter && parsed && parsed.source.encounters.size() == 2 &&
            gc::compile(parsed.source),
            "new chapters preserve playable entry-gated reinforcements");
        if (!parsed || parsed.source.encounters.size() != 2) continue;
        const auto& encounter = parsed.source.encounters.back();
        expect(encounter.entry_areas.size() == 1 &&
            encounter.entry_areas[0].arrivals ==
                std::vector<gc::StableId>{encounter.placements.front().id},
            "the copied trigger points to the new chapter's own wave");
    }
}

void adds_and_renames_campaign_members_without_retyping_the_project() {
    const auto added = gc::add_source_campaign_member_json(
        source, "demo", "", "blue_two", "Blue Two", "blue_unit"
    );
    const auto parsed_added = gc::parse_source_project_json(added.json);
    expect(
        added && parsed_added &&
            parsed_added.source.campaigns.front().roster.size() == 2 &&
            parsed_added.source.campaigns.front().roster[1].name ==
                "Blue Two" &&
            parsed_added.source.campaigns.front().roster[1].join_node_id == 0 &&
            !parsed_added.source.campaigns.front().roster[1].player_nameable &&
            gc::compile(parsed_added.source),
        "a character can join fixed-name by default and remain playable"
    );
    const auto renamed = gc::rename_source_campaign_member_json(
        added.json, "demo", "blue_two", "Cobalt"
    );
    const auto parsed_renamed = gc::parse_source_project_json(renamed.json);
    expect(
        renamed && parsed_renamed &&
            parsed_renamed.source.campaigns.front().roster[1].name ==
                "Cobalt" &&
            parsed_renamed.source.campaigns.front().roster[1].id ==
                parsed_added.source.campaigns.front().roster[1].id,
        "renaming a character preserves persistent identity"
    );
    const auto nameable =
        gc::set_source_campaign_member_player_nameable_json(
            renamed.json, "demo", "blue_two", true
        );
    const auto parsed_nameable =
        gc::parse_source_project_json(nameable.json);
    expect(
        nameable && parsed_nameable &&
            parsed_nameable.source.campaigns.front()
                .roster[1]
                .player_nameable &&
            parsed_nameable.source.campaigns.front().roster[1].name ==
                "Cobalt" &&
            gc::compile(parsed_nameable.source),
        "name choice permission keeps a required playable authored default"
    );
    const auto fixed = gc::set_source_campaign_member_player_nameable_json(
        nameable.json, "demo", "blue_two", false
    );
    const auto parsed_fixed = gc::parse_source_project_json(fixed.json);
    expect(
        fixed && parsed_fixed &&
            !parsed_fixed.source.campaigns.front()
                 .roster[1]
                 .player_nameable &&
            fixed.json.find("playerNameable") == std::string::npos,
        "fixing a name removes the optional field and restores the old shape"
    );
    const auto recruited = gc::add_source_campaign_member_json(
        nameable.json, "demo", "battle", "blue_three", "Blue Three",
        "blue_unit"
    );
    const auto parsed_recruited =
        gc::parse_source_project_json(recruited.json);
    expect(
        recruited && parsed_recruited &&
            parsed_recruited.source.campaigns.front().roster.size() == 3 &&
            parsed_recruited.source.campaigns.front().roster[2].name ==
                "Blue Three" &&
            parsed_recruited.source.campaigns.front().roster[2].join_node_id !=
                0 &&
            gc::compile(parsed_recruited.source),
        "a character can join after a named chapter and remain playable"
    );
    expect(
        !gc::add_source_campaign_member_json(
            added.json, "demo", "", "blue_two", "Duplicate", "blue_unit"
        ) &&
            !gc::add_source_campaign_member_json(
                source, "demo", "missing", "late_one", "Late One",
                "blue_unit"
            ) &&
            !gc::add_source_campaign_member_json(
                source, "demo", "", "unknown_one", "Unknown",
                "missing_unit"
            ),
        "duplicate characters and unknown join or role identities are refused"
    );
    expect(
        !gc::rename_source_campaign_member_json(
            source, "demo", "blue_one", ""
        ) &&
            !gc::rename_source_campaign_member_json(
                source, "demo", "missing", "Nobody"
            ) &&
            !gc::set_source_campaign_member_player_nameable_json(
                source, "demo", "missing", true
            ),
        "character name options need a real character and a visible default"
    );

    const auto tougher = gc::set_source_campaign_member_modifier_json(
        source, "demo", "blue_one", "health", 3
    );
    const auto farther = gc::set_source_campaign_member_modifier_json(
        tougher.json, "demo", "blue_one", "rangeBonus", 2
    );
    const auto parsed_farther = gc::parse_source_project_json(farther.json);
    expect(
        tougher && farther && parsed_farther,
        "a campaign character can receive portable stat and range modifiers"
    );
    if (parsed_farther) {
        const auto& specific_member =
            parsed_farther.source.campaigns.front().roster.front();
        expect(
            specific_member.specificity.stat_deltas[0] == 3 &&
                specific_member.specificity.reach_bonus == 2 &&
                gc::compile(parsed_farther.source),
            "character modifiers remain valid portable campaign data"
        );
    }
    const auto default_health =
        gc::set_source_campaign_member_modifier_json(
            farther.json, "demo", "blue_one", "health", 0
        );
    const auto default_everything =
        gc::set_source_campaign_member_modifier_json(
            default_health.json, "demo", "blue_one", "rangeBonus", 0
        );
    const auto parsed_default =
        gc::parse_source_project_json(default_everything.json);
    expect(
        default_health && default_everything && parsed_default,
        "role-default modifier edits remain valid source"
    );
    if (parsed_default) {
        expect(
            default_health.json.find(R"json("rangeBonus": 2)json") !=
                std::string::npos,
            "clearing one modifier preserves the other modifier"
        );
        expect(
            default_everything.json.find("specificity") == std::string::npos,
            "clearing the final modifier removes the specificity object"
        );
        expect(
            parsed_default.source.campaigns.front().roster.front()
                .specificity.empty(),
            "clearing modifiers restores the role's portable defaults"
        );
    }
    expect(
        !gc::set_source_campaign_member_modifier_json(
            source, "demo", "blue_one", "health", -20
        ) &&
            !gc::set_source_campaign_member_modifier_json(
                source, "demo", "blue_one", "rangeBonus", 33
            ) &&
            !gc::set_source_campaign_member_modifier_json(
                source, "demo", "blue_one", "criticalChance", 1
            ) &&
            !gc::set_source_campaign_member_modifier_json(
                source, "demo", "missing", "health", 1
            ),
        "impossible, unknown, and ownerless character modifiers are refused"
    );
}

void creates_a_role_from_a_known_good_template() {
    const auto added = gc::add_source_unit_type_from_template_json(
        source, "blue_unit", "trail_guard", "Trail Guard"
    );
    const auto parsed = gc::parse_source_project_json(added.json);
    expect(
        added && parsed && parsed.source.unit_types.size() == 3 &&
            parsed.source.unit_types.back().id ==
                grandleon::core::stable_content_id_v1("trail_guard") &&
            parsed.source.unit_types.back().name == "Trail Guard" &&
            parsed.source.unit_types.back().class_id ==
                grandleon::core::stable_content_id_v1("vanguard") &&
            parsed.source.unit_types.back().faction_id ==
                grandleon::core::stable_content_id_v1("blue") &&
            parsed.source.unit_types.back().starting_weapons.size() == 1 &&
            gc::compile(parsed.source),
        "a copied role keeps its valid portable gameplay and presentation"
    );
    expect(
        !gc::add_source_unit_type_from_template_json(
            source, "missing", "new_role", "New Role"
        ) &&
            !gc::add_source_unit_type_from_template_json(
                source, "blue_unit", "blue_unit", "Duplicate"
            ) &&
            !gc::add_source_unit_type_from_template_json(
                source, "blue_unit", "new_role", ""
            ),
        "role creation refuses missing templates, duplicate ids, and empty names"
    );

    const auto independent = gc::add_source_role_from_template_json(
        source, "blue_unit", "trail_warden", "trail_warden_baseline",
        "Trail Warden"
    );
    const auto independent_parsed =
        gc::parse_source_project_json(independent.json);
    expect(
        independent && independent_parsed &&
            independent_parsed.source.unit_types.size() == 3 &&
            independent_parsed.source.classes.size() == 2 &&
            independent_parsed.source.unit_types.back().class_id ==
                grandleon::core::stable_content_id_v1(
                    "trail_warden_baseline"
                ) &&
            independent_parsed.source.classes.back().id ==
                grandleon::core::stable_content_id_v1(
                    "trail_warden_baseline"
                ) &&
            independent_parsed.source.classes.back().name == "Trail Warden" &&
            independent_parsed.source.classes.back().base_stats.health ==
                independent_parsed.source.classes.front().base_stats.health &&
            gc::compile(independent_parsed.source),
        "a creator role copy owns an independent working class baseline"
    );
    expect(
        !gc::add_source_role_from_template_json(
            source, "blue_unit", "trail_warden", "vanguard",
            "Trail Warden"
        ) &&
            !gc::add_source_role_from_template_json(
                source, "blue_unit", "trail_warden", "Bad Baseline",
                "Trail Warden"
            ),
        "independent role creation refuses duplicate and invalid baselines"
    );
}

void authors_campaign_supplies_without_editing_grant_arrays() {
    const auto founded = gc::set_source_campaign_grant_json(
        source, "demo", "", "item", "tonic", 2
    );
    const auto rewarded = gc::set_source_campaign_grant_json(
        founded.json, "demo", "battle", "weapon", "sword", 1
    );
    const auto parsed = gc::parse_source_project_json(rewarded.json);
    expect(
        founded && rewarded && parsed &&
            parsed.source.campaigns.front().grants.size() == 2 &&
            parsed.source.campaigns.front().grants[0].quantity == 2 &&
            !parsed.source.campaigns.front().grants[0].grants_a_weapon() &&
            parsed.source.campaigns.front().grants[0].join_node_id == 0 &&
            parsed.source.campaigns.front().grants[1].quantity == 1 &&
            parsed.source.campaigns.front().grants[1].grants_a_weapon() &&
            parsed.source.campaigns.front().grants[1].join_node_id != 0 &&
            gc::compile(parsed.source),
        "founding supplies and chapter rewards remain playable portable data"
    );
    const auto increased = gc::set_source_campaign_grant_json(
        rewarded.json, "demo", "", "item", "tonic", 4
    );
    const auto removed_reward = gc::set_source_campaign_grant_json(
        increased.json, "demo", "battle", "weapon", "sword", 0
    );
    const auto removed_all = gc::set_source_campaign_grant_json(
        removed_reward.json, "demo", "", "item", "tonic", 0
    );
    const auto parsed_increased =
        gc::parse_source_project_json(increased.json);
    expect(
        increased && removed_reward && removed_all && parsed_increased &&
            parsed_increased.source.campaigns.front().grants.size() == 2 &&
            parsed_increased.source.campaigns.front().grants[0].quantity == 4,
        "a named supply can be adjusted and removed without duplicate grants"
    );
    expect(
        removed_all.json.find("startingStore") == std::string::npos &&
            removed_all.json.find("grants") == std::string::npos,
        "removing the final supplies removes empty optional grant lists"
    );
    expect(
        !gc::set_source_campaign_grant_json(
            source, "missing", "", "item", "tonic", 1
        ) &&
            !gc::set_source_campaign_grant_json(
                source, "demo", "missing", "item", "tonic", 1
            ) &&
            !gc::set_source_campaign_grant_json(
                source, "demo", "", "spell", "tonic", 1
            ) &&
            !gc::set_source_campaign_grant_json(
                source, "demo", "", "item", "missing", 1
            ) &&
            !gc::set_source_campaign_grant_json(
                source, "demo", "", "item", "tonic", -1
            ) &&
            !gc::set_source_campaign_grant_json(
                source, "demo", "", "item", "tonic", 65536
            ),
        "supplies need known owners, kinds, identities, and bounded quantities"
    );
}

void chooses_shared_presentation_without_changing_gameplay_source() {
    const auto winter = gc::set_source_project_presentation_json(
        source, "themeId", "winter"
    );
    const auto mythical = gc::set_source_project_presentation_json(
        winter.json, "characterStyleId", "mythical"
    );
    const auto second = gc::set_source_project_presentation_json(
        mythical.json, "characterFigureId", "second"
    );
    const auto parsed = gc::parse_source_project_json(second.json);
    expect(
        winter && mythical && second && parsed &&
            parsed.source.theme == gc::theme_index("winter") &&
            parsed.source.character_style ==
                gc::character_style_index("mythical") &&
            parsed.source.character_figure ==
                gc::character_figure_index("second") &&
            gc::compile(parsed.source),
        "shared world, character style, and figure choices remain playable"
    );
    const auto defaulted = gc::set_source_project_presentation_json(
        second.json, "themeId", ""
    );
    expect(
        defaulted &&
            defaulted.json.find("themeId") == std::string::npos,
        "clearing an explicit presentation choice restores its portable default"
    );
    expect(
        !gc::set_source_project_presentation_json(
            source, "themeId", "private_theme"
        ) &&
            !gc::set_source_project_presentation_json(
                source, "characterStyleId", "private_style"
            ) &&
            !gc::set_source_project_presentation_json(
                source, "assetPath", "/private/art"
            ),
        "presentation accepts only shared fields and art-library choices"
    );
}

void authors_role_loadouts_without_retyping_unit_types() {
    const auto without_weapon = gc::set_source_unit_type_kit_entry_json(
        source, "blue_unit", "weapon", "sword", false
    );
    const auto with_weapon = gc::set_source_unit_type_kit_entry_json(
        without_weapon.json, "blue_unit", "weapon", "sword", true
    );
    const auto with_item = gc::set_source_unit_type_kit_entry_json(
        with_weapon.json, "blue_unit", "item", "tonic", true
    );
    const auto parsed = gc::parse_source_project_json(with_item.json);
    expect(
        without_weapon && with_weapon && with_item && parsed &&
            parsed.source.unit_types.front().starting_weapons.size() == 1 &&
            parsed.source.unit_types.front().starting_items.size() == 1 &&
            gc::compile(parsed.source),
        "a role's named starting weapons and items remain portable and playable"
    );
    const auto duplicate = gc::set_source_unit_type_kit_entry_json(
        with_item.json, "blue_unit", "item", "tonic", true
    );
    const auto removed_item = gc::set_source_unit_type_kit_entry_json(
        duplicate.json, "blue_unit", "item", "tonic", false
    );
    expect(
        duplicate && duplicate.json == with_item.json && removed_item &&
            removed_item.json.find("startingItemIds") == std::string::npos,
        "role loadout toggles are idempotent and remove empty optional lists"
    );

    const std::string with_ability_definition = source_with(
        R"json(  "maps": [{)json",
        R"json(  "abilities": [{
    "id":"spark","name":"Spark","kind":"damage",
    "damageType":"magical","areaShape":"single","power":2,
    "minimumRange":1,"maximumRange":2
  }],
  "maps": [{)json"
    );
    const auto with_ability = gc::set_source_unit_type_kit_entry_json(
        with_ability_definition, "blue_unit", "ability", "spark", true
    );
    const auto parsed_ability =
        gc::parse_source_project_json(with_ability.json);
    expect(
        with_ability && parsed_ability &&
            parsed_ability.source.unit_types.front().abilities.size() == 1 &&
            gc::compile(parsed_ability.source),
        "a named ability can join the same portable role loadout"
    );
    expect(
        !gc::set_source_unit_type_kit_entry_json(
            source, "missing", "item", "tonic", true
        ) &&
            !gc::set_source_unit_type_kit_entry_json(
                source, "blue_unit", "spell", "tonic", true
            ) &&
            !gc::set_source_unit_type_kit_entry_json(
                source, "blue_unit", "item", "missing", true
            ),
        "role loadouts refuse unknown roles, categories, and assets"
    );
}

void creates_and_attaches_one_portable_dialogue_scene() {
    const std::string with_story = source_with(
        R"json("entryNodeId":"battle",
      "nodes":[)json",
        R"json("entryNodeId":"intro",
      "nodes":[
        {"id":"intro","name":"Introduction","kind":"story",
         "transitions":[{"id":"begin","targetNodeId":"battle","priority":0}]},)json"
    );
    const auto added = gc::add_source_dialogue_scene_json(
        with_story, "demo", "intro", "scene_1", "A New Signal",
        "star_field", "Blue One", "blue_unit",
        "There is another road beyond the bridge."
    );
    if (!added) {
        for (const gc::SourceDiagnostic& diagnostic : added.diagnostics) {
            std::cerr << "  scene refused: "
                      << gc::source_diagnostic_name(diagnostic.code) << " at "
                      << diagnostic.path << ": " << diagnostic.detail << '\n';
        }
    }
    expect(static_cast<bool>(added), "one complete dialogue scene is creatable");
    const auto parsed = gc::parse_source_project_json(added.json);
    expect(
        parsed && parsed.source.dialogues.size() == 1 &&
            parsed.source.dialogues.front().name == "A New Signal" &&
            parsed.source.dialogues.front().cast.size() == 1 &&
            parsed.source.dialogues.front().lines.size() == 1 &&
            parsed.source.campaigns.front().nodes.front().dialogue_ids.size() ==
                1,
        "the new scene, portrait cast, opening line, and story attachment map"
    );
    expect(
        parsed && gc::compile(parsed.source),
        "the project remains playable after the scene is attached"
    );
    expect(
        added.json.find("20.0") == std::string::npos &&
            added.json.find(R"json("health": 20)json") != std::string::npos,
        "scene creation preserves unrelated integer tokens"
    );
    expect(
        !gc::add_source_dialogue_scene_json(
            added.json, "demo", "intro", "scene_1", "Duplicate",
            "star_field", "Blue One", "blue_unit", "Again."
        ),
        "a duplicate scene identity is refused"
    );
    expect(
        !gc::add_source_dialogue_scene_json(
            with_story, "demo", "battle", "scene_2", "Wrong Node",
            "star_field", "Blue One", "blue_unit", "Not here."
        ),
        "scene creation refuses a battle node on the story attachment path"
    );
    const auto closing = gc::add_source_dialogue_scene_json(
        added.json, "demo", "end", "scene_2", "The Crossing at Dawn",
        "star_field", "Blue One", "blue_unit", "The ferry can sail again."
    );
    const auto with_ending = gc::parse_source_project_json(closing.json);
    expect(closing && with_ending && gc::compile(with_ending.source),
           "a closing scene attaches through the native authoring path");
    if (with_ending) {
        const auto& terminal = with_ending.source.campaigns.front().nodes.back();
        expect(terminal.kind == gc::CampaignNodeKind::terminal &&
               terminal.dialogue_ids == std::vector{grandleon::core::stable_content_id_v1("scene_2")} &&
               terminal.unconditional_targets.empty() && terminal.conditional_targets.empty(),
               "the ending plays its own dialogue and remains terminal");
    }
    expect(
        !gc::add_source_dialogue_scene_json(
            with_story, "demo", "intro", "scene_2", "Unknown Cast",
            "star_field", "Blue One", "missing_unit", "Not here."
        ),
        "scene creation refuses a cast member the project cannot draw"
    );
}

// Both halves of the typed-compatibility bridge `SOURCE_FORMAT.md` describes.
// Omitting the allowance is legacy unrestricted access; stating an empty one is
// an author saying "no weapon type" and meaning it. The reader could not tell
// the two apart, so it read every legacy project as the second.
void an_omitted_weapon_allowance_is_unrestricted() {
    const auto unrestricted = gc::parse_source_project_json(
        source_with(R"json(,
    "allowedWeaponTypeIds":["blade"])json", "")
    );
    expect(
        static_cast<bool>(unrestricted),
        "a class may state no weapon allowance"
    );
    expect(
        !unrestricted.source.classes.front().states_allowed_weapon_types,
        "and the reader records that it stated none"
    );
    expect(
        static_cast<bool>(gc::compile(unrestricted.source)),
        "a class that states none permits the weapons its units carry"
    );

    const auto forbids_everything = gc::parse_source_project_json(
        source_with(R"json("allowedWeaponTypeIds":["blade"])json",
                    R"json("allowedWeaponTypeIds":[])json")
    );
    expect(
        static_cast<bool>(forbids_everything) &&
            forbids_everything.source.classes.front()
                .states_allowed_weapon_types,
        "an empty allowance is still an allowance the author stated"
    );
    expect(
        !static_cast<bool>(gc::compile(forbids_everything.source)),
        "and it permits no weapon type at all"
    );
}

// `weapon.schema.json` and `item.schema.json` require neither, and
// `SOURCE_FORMAT.md` calls omitting them legacy unclassified content. The
// reader required both, which made a doc-blessed project shape uncompilable.
void a_weapon_or_item_may_state_no_type() {
    std::string document{source};
    for (const std::string_view typed : {
             R"json("weaponTypeId":"blade",)json",
             R"json("itemTypeId":"healing",)json",
         }) {
        const auto position = document.find(typed);
        expect(position != std::string::npos, "the fixture states both types");
        document.erase(position, typed.size());
    }
    // The one class in the fixture states an allowance, and an untyped weapon
    // has unknown compatibility rather than known compatibility, so the
    // allowance goes with the type.
    const auto position =
        document.find(R"json(,
    "allowedWeaponTypeIds":["blade"])json");
    document.erase(position, std::string_view(R"json(,
    "allowedWeaponTypeIds":["blade"])json").size());

    const auto parsed = gc::parse_source_project_json(document);
    expect(
        static_cast<bool>(parsed),
        "unclassified weapons and items are not missing values"
    );
    expect(
        static_cast<bool>(gc::compile(parsed.source)),
        "and an unclassified project compiles"
    );
}

// The one enumeration in the reader where answering a word it does not know by
// picking one would do real damage. A fireball spelled `Magical` taken as
// physical is reduced by defense instead of resistance, reads nothing from
// magic, and is never mentioned to the author, so it is refused by name.
void refuses_a_damage_type_the_vocabulary_does_not_hold() {
    const std::string_view spark =
        R"json("objectives": [{)json";
    for (const auto& [written, accepted] : std::initializer_list<
             std::pair<std::string_view, bool>>{
             {R"json("damageType":"magical",)json", true},
             {R"json("damageType":"physical",)json", true},
             {R"json("damageType":"Magical",)json", false},
             {R"json("damageType":"holy",)json", false},
         }) {
        std::string document{source};
        const auto position = document.find(spark);
        document.insert(
            position,
            std::string(R"json("abilities": [{"id":"fireball","name":"Fireball",
    "kind":"damage",)json") + std::string(written) +
                R"json("power":4,"minimumRange":1,"maximumRange":2}],
  )json"
        );
        const auto parsed = gc::parse_source_project_json(document);
        expect(
            static_cast<bool>(parsed) == accepted,
            std::string("a damage type of '") + std::string(written) +
                "' is answered by the vocabulary"
        );
    }
}

// The cap is asked of the authored array before a single entry is read.
// Reading first would make sixty thousand entries take seventy seconds to be
// told they are fifty-nine thousand too many, because every one would be read,
// allocated and compared against every entry before it. Asserted by shape
// rather than by clock: nothing past the cap is looked at, so a fault authored
// past it earns no diagnostic of its own.
void caps_a_cast_before_reading_it() {
    std::string entries;
    for (int index = 0; index < 2'000; ++index) {
        // Two entries share a speaker, and both sit far past the cap.
        const int named = index == 501 ? 500 : index;
        entries += index == 0 ? "" : ",";
        entries += R"json({"speaker":"Speaker )json" +
            std::to_string(named) + R"json(","unitTypeId":"blue_unit"})json";
    }
    const auto parsed = gc::parse_source_project_json(source_with(
        R"json("objectives": [{)json",
        R"json("dialogues": [{"id":"crowd","name":"Crowd","cast":[)json" +
            entries + R"json(]}],
  "objectives": [{)json"
    ));
    expect(!static_cast<bool>(parsed), "a cast of two thousand is refused");
    expect(
        parsed.diagnostics.front().path == "$.dialogues[0].cast",
        "at the cast's own path, before anything else is said"
    );
    // Two hundred and fifty-five entries kept, each speaking no line, plus the
    // cap itself. The number is decided by the cap and not by what was
    // authored, which is the whole of the claim: the two thousandth entry costs
    // nothing because it is never read.
    expect(
        parsed.diagnostics.size() == 256,
        "the work is bounded by the cap rather than by the authored size"
    );
    expect(
        std::none_of(
            parsed.diagnostics.begin(),
            parsed.diagnostics.end(),
            [](const gc::SourceDiagnostic& diagnostic) {
                return diagnostic.detail.find("cast twice") !=
                       std::string::npos;
            }
        ),
        "and a speaker repeated past the cap is never compared against"
    );
}

// A scene may author a cast and no lines, which the schema allows. The
// reconciliation runs whether or not `lines` is present, so the presence of one
// key never decides whether a documented refusal exists at all.
void reconciles_a_cast_against_no_lines_at_all() {
    const auto parsed = gc::parse_source_project_json(source_with(
        R"json("objectives": [{)json",
        R"json("dialogues": [{"id":"quiet","name":"Quiet",
    "cast":[{"speaker":"Kestrel","unitTypeId":"blue_unit"}]}],
  "objectives": [{)json"
    ));
    expect(
        !static_cast<bool>(parsed),
        "a cast entry that speaks no line is refused with no lines at all"
    );
    expect(
        parsed.diagnostics.size() == 1 &&
            parsed.diagnostics.front().path ==
                "$.dialogues[0].cast[0].speaker",
        "at the entry's own authored position"
    );
}

// `common.schema.json` states the package identity as lowercase hex with a
// version nibble in [1-5] and a variant nibble in [89ab]. The reader accepted
// any hex in any case, so agreement was by convention. This identity is the
// one authored string that reaches the package bytes unhashed.
void holds_a_package_identity_to_the_shape_the_schema_states() {
    for (const auto& [identity, accepted] : std::initializer_list<
             std::pair<std::string_view, bool>>{
             {"d05f4dc5-592f-4c6a-9093-f4090a722ffc", true},
             {"D05F4DC5-592F-4C6A-9093-F4090A722FFC", false},
             {"d05f4dc5-592f-0c6a-9093-f4090a722ffc", false},
             {"d05f4dc5-592f-4c6a-0093-f4090a722ffc", false},
         }) {
        const auto parsed = gc::parse_source_project_json(source_with(
            "d05f4dc5-592f-4c6a-9093-f4090a722ffc", identity
        ));
        expect(
            static_cast<bool>(parsed) == accepted,
            std::string("package identity '") + std::string(identity) +
                "' is judged as the schema judges it"
        );
    }
}

// `map.schema.json` caps a board at 256 on a side. The reader allowed 65535,
// and the only thing that refused such a board downstream was a placement
// coordinate cast going negative.
void holds_a_board_to_the_size_the_schema_states() {
    expect(
        static_cast<bool>(gc::parse_source_project_json(
            source_with(R"json("width":2)json", R"json("width":256)json")
        )),
        "a board may be as wide as the schema allows"
    );
    expect(
        !static_cast<bool>(gc::parse_source_project_json(
            source_with(R"json("width":2)json", R"json("width":257)json")
        )),
        "and no wider"
    );
}

// JSON names four whitespace characters. `std::isspace` names more, and answers
// according to the C locale besides.
void accepts_only_the_whitespace_json_names() {
    std::string tabbed{source};
    tabbed.insert(tabbed.find('{') + 1, "\t\r\n ");
    expect(
        static_cast<bool>(gc::parse_source_project_json(tabbed)),
        "the four JSON calls whitespace are skipped"
    );

    std::string vertical{source};
    vertical.insert(vertical.find('{') + 1, "\v");
    expect(
        !static_cast<bool>(gc::parse_source_project_json(vertical)),
        "and a vertical tab, which JSON forbids, is not"
    );
}

// Two things the campaign flow states and the reader never read: the contract
// the flow was written against, and (where the flow is absent altogether) the
// fact that there is no node to enter and no runtime that can walk one.
void reads_what_the_campaign_flow_states_about_itself() {
    expect(
        !static_cast<bool>(gc::parse_source_project_json(source_with(
            R"json("contractVersion":"1.0.0")json",
            R"json("contractVersion":"2.0.0")json"
        ))),
        "a flow contract this compiler does not implement is refused"
    );

    const auto flowless = gc::parse_source_project_json(source_with(
        R"json(,
    "flow":{)json",
        R"json(,
    "unusedFlow":{)json"
    ));
    expect(
        !static_cast<bool>(flowless),
        "a campaign with no flow has no node to enter"
    );
    expect(
        has_source_diagnostic(
            flowless, gc::SourceDiagnosticCode::unsupported_content
        ),
        "and is refused as unsupported rather than as a missing required value"
    );
}

// Three components of at most 1023, packed ten bits each. A pre-release
// revision has nowhere to go in thirty bits and dropping its suffix would
// compile two different revisions to one number, so it is refused by name.
void refuses_a_revision_it_cannot_represent() {
    for (const auto& [revision, accepted] : std::initializer_list<
             std::pair<std::string_view, bool>>{
             {"1.2.3", true},
             {"1023.1023.1023", true},
             {"1.2.3-beta", false},
             {"1024.0.0", false},
             {"1.2", false},
         }) {
        const auto parsed = gc::parse_source_project_json(
            source_with("1.2.3", revision)
        );
        expect(
            static_cast<bool>(parsed) == accepted,
            std::string("content revision '") + std::string(revision) +
                "' is judged by what thirty bits can hold"
        );
    }
}

void names_both_versions_when_it_refuses_one() {
    // This compiler migrates nothing, and that is the decision rather than an
    // omission: bringing a project up is a thing an author does once, to a file
    // they keep, and it belongs where the author is. What this end owes them is
    // a refusal they can act on: which version the file is, which version this
    // wants, and where to go. The word "unsupported" alone cannot tell an old
    // file from old tools from a file that was never a project.
    // And **which** way out depends on the direction. An author holding a file
    // from a newer Grandleon who is sent to `upgrade.mjs` is sent to a tool
    // that refuses them: going backwards can only be done by throwing something
    // away, and `upgrade.mjs` says so rather than doing it. Offering a route
    // that cannot work is worse than offering none, so each direction is pinned
    // separately here and a version this end cannot even order promises
    // nothing.
    struct Case final {
        std::string_view declared;
        std::string_view offers;
        std::string_view withholds;
    };
    for (const auto& item : {
             Case{"0.9.0", "upgrade.mjs", "Upgrade the tools"},
             Case{"1.4.0", "upgrade.mjs", "Upgrade the tools"},
             Case{"1.6.0", "Upgrade the tools", "upgrade.mjs"},
             Case{"1.7.0", "Upgrade the tools", "upgrade.mjs"},
             Case{"2.0.0", "Upgrade the tools", "upgrade.mjs"},
             Case{"nonsense", "", "upgrade.mjs"},
         }) {
        const auto parsed = gc::parse_source_project_json(
            source_with(R"json("schemaVersion": "1.5.0")json",
                        std::string(R"json("schemaVersion": ")json") +
                            std::string(item.declared) + "\"")
        );
        expect(!parsed, "a project at another version does not compile");
        bool named = false;
        for (const auto& diagnostic : parsed.diagnostics) {
            if (diagnostic.path != "$.schemaVersion") continue;
            named =
                diagnostic.detail.find(item.declared) != std::string::npos &&
                diagnostic.detail.find(gc::supported_source_schema) !=
                    std::string::npos &&
                (item.offers.empty() ||
                 diagnostic.detail.find(item.offers) != std::string::npos) &&
                diagnostic.detail.find(item.withholds) == std::string::npos;
        }
        expect(
            named,
            std::string("the refusal of '") + std::string(item.declared) +
                "' must name it, name " +
                std::string(gc::supported_source_schema) +
                ", offer the way out that exists for its direction, and not "
                "offer the one that does not"
        );
    }
    expect(
        gc::supported_source_schema == "1.5.0",
        "the version this compiler reads; tools/source_schema/test.mjs holds "
        "it level with the schema and the migration registry"
    );
}

void personal_rules_parse_edit_and_reopen() {
    const auto original = gc::parse_source_project_json(source);
    const auto bytes = gc::compile(original.source).package;
    for (const std::string_view policy : {"inherit", "permanent", "withdraw", "loseBattle"}) {
        const std::string rules = "{\"weaponAffinityTypeIds\":[\"blade\"],\"startingWeaponIds\":[\"sword\"],\"defeatPolicy\":\"" + std::string(policy) + "\"}";
        const auto edited = gc::set_source_campaign_member_rules_json(source, "demo", "blue_one", rules);
        expect(bool(edited), "personal rules use native atomic character edit");
        const auto reopened = gc::parse_source_project_json(edited.json);
        expect(reopened && reopened.source.campaigns[0].roster[0].states_weapon_affinities &&
            reopened.source.campaigns[0].roster[0].states_starting_weapons &&
            reopened.source.campaigns[0].roster[0].starting_weapons.size() == 1,
            "save/reopen retains personal permissions and kit");
        const auto renamed = gc::rename_source_campaign_member_json(edited.json, "demo", "blue_one", "Lia");
        expect(renamed && renamed.json.find("weaponAffinityTypeIds") != std::string::npos,
            "normal character rename preserves personal fields");
        const auto cleared = gc::set_source_campaign_member_rules_json(edited.json, "demo", "blue_one", "{}");
        const auto legacy = gc::parse_source_project_json(cleared.json);
        expect(legacy && gc::compile(legacy.source).package == bytes,
            "removing optional rules restores legacy package bytes");
    }
    const auto empty = gc::set_source_campaign_member_rules_json(source, "demo", "blue_one",
        R"({"weaponAffinityTypeIds":[],"startingWeaponIds":[]})");
    expect(bool(empty), "explicit empty permissions and empty kit remain valid");
    for (const std::string_view bad : {R"({"defeatPolicy":"dead"})", R"({"defeatPolicy":2})", R"({"defeatPolicy":null})", R"({"weaponAffinityTypeIds":"blade"})", R"({"weaponAffinityTypeIds":["blade","blade"]})", R"({"weaponAffinityTypeIds":["unknown"]})", R"({"startingWeaponIds":["unknown"]})", R"({"startingWeaponIds":true})", R"({"weaponAffinityTypeIds":[]})", R"({"unexpected":true})"}) {
        expect(!gc::set_source_campaign_member_rules_json(source, "demo", "blue_one", bad),
            "malformed or incompatible personal rules are refused atomically");
    }
}

void authors_physical_inventory_without_rewriting_legacy_source() {
    const auto legacy = gc::parse_source_project_json(source);
    const auto legacy_bytes = gc::compile(legacy.source).package;
    expect(!legacy.source.unit_types[0].states_carry_capacity &&
        !legacy.source.campaigns[0].roster[0].states_carry_capacity &&
        legacy.source.campaigns[0].inventory_mode == gc::InventoryMode::legacy,
        "omitted inventory rules remain legacy and unlimited");
    const auto enabled = gc::set_source_campaign_inventory_mode_json(source, "demo", "carried");
    expect(bool(enabled), "author explicitly enables carried inventory atomically");
    auto parsed = gc::parse_source_project_json(enabled.json);
    expect(parsed && parsed.source.campaigns[0].inventory_mode == gc::InventoryMode::carried &&
        parsed.source.encounters[0].inventory_mode == gc::InventoryMode::carried &&
        !parsed.source.unit_types[0].states_carry_capacity, "opt-in never invents a capacity");
    auto supplied = parsed.source;
    supplied.campaigns[0].grants.push_back({0, 1, 0, grandleon::core::stable_content_id_v1("sword")});
    expect(!gc::compile(supplied), "personal equipment cannot be authored into shared supplies");
    supplied.campaigns[0].inventory_mode = gc::InventoryMode::legacy;
    for (auto& encounter : supplied.encounters) encounter.inventory_mode = gc::InventoryMode::legacy;
    expect(bool(gc::compile(supplied)), "existing shared-supply campaigns remain valid legacy games");
    const auto capacity = gc::set_source_unit_type_carry_capacity_json(enabled.json, "blue_unit", 5, true);
    expect(bool(capacity), "role capacity uses native atomic edit");
    const auto personal = gc::set_source_campaign_member_rules_json(capacity.json, "demo", "blue_one", R"({"carryCapacity":4})");
    expect(bool(personal), "named hero can override role capacity");
    const auto drops = gc::set_source_unit_type_drops_json(personal.json, "red_unit",
        R"({"dropGold":32767,"dropWeaponId":"sword","dropWeaponChance":75,"dropItemId":"tonic","dropChance":100})");
    expect(bool(drops), "gold, weapon and legacy item rewards coexist");
    parsed = gc::parse_source_project_json(drops.json);
    expect(parsed && parsed.source.unit_types[0].carry_capacity == 5 && parsed.source.unit_types[0].states_carry_capacity &&
        parsed.source.campaigns[0].roster[0].carry_capacity == 4 && parsed.source.campaigns[0].roster[0].states_carry_capacity,
        "save/reopen retains role and personal capacity separately");
    expect(parsed && parsed.source.unit_types[1].drop_gold == 32767 && parsed.source.unit_types[1].drop_weapon_chance == 75 &&
        parsed.source.unit_types[1].drop_weapon_id == grandleon::core::stable_content_id_v1("sword") && parsed.source.unit_types[1].drop_item != 0,
        "parser maps typed gold and weapon drops beside the existing item drop");
    expect(!gc::set_source_campaign_inventory_mode_json(drops.json, "demo", ""),
        "cannot silently disable physical inventory while authored rules need it");
    for (const auto bad : {R"({"dropGold":0})", R"({"dropGold":32768})", R"({"dropGold":true})", R"({"dropGold":1.5})",
        R"({"dropGold":null})", R"({"dropWeaponId":"sword"})", R"({"dropWeaponChance":50})", R"({"dropWeaponId":"missing","dropWeaponChance":100})",
        R"({"dropWeaponId":"sword","dropWeaponChance":0})", R"({"dropWeaponId":"sword","dropWeaponChance":101})",
        R"({"dropItemId":"tonic"})", R"({"dropChance":100})", R"({"name":"renamed"})", R"([])"}) {
        expect(!gc::set_source_unit_type_drops_json(drops.json, "red_unit", bad), "malformed drop edit is refused atomically");
    }
    for (const auto bad : {-1, 65}) expect(!gc::set_source_unit_type_carry_capacity_json(enabled.json, "blue_unit", bad, true), "capacity bounds are strict");
    for (const auto bad : {R"({"carryCapacity":-1})", R"({"carryCapacity":65})", R"({"carryCapacity":null})", R"({"carryCapacity":true})"})
        expect(!gc::set_source_campaign_member_rules_json(enabled.json, "demo", "blue_one", bad), "personal capacity rejects invalid types and ranges");
    expect(!gc::set_source_unit_type_carry_capacity_json(enabled.json, "blue_unit", 0, true), "initial equipment cannot silently exceed zero capacity");
    const auto empty_kit = gc::set_source_campaign_member_rules_json(enabled.json, "demo", "blue_one", R"({"startingWeaponIds":[],"carryCapacity":0})");
    parsed = gc::parse_source_project_json(empty_kit.json);
    expect(parsed && parsed.source.campaigns[0].roster[0].states_carry_capacity && parsed.source.campaigns[0].roster[0].carry_capacity == 0,
        "explicit empty kit and zero capacity stay distinct from omission");
    expect(!gc::set_source_unit_type_drops_json(source, "red_unit", R"({"dropWeaponId":"sword","dropWeaponChance":100})"), "weapon drops require explicit campaign opt-in");
    expect(!gc::set_source_campaign_inventory_mode_json(source, "demo", "shared"), "unsupported inventory mode is refused");
    const auto no_drops = gc::set_source_unit_type_drops_json(drops.json, "red_unit", "{}");
    const auto no_personal = gc::set_source_campaign_member_rules_json(no_drops.json, "demo", "blue_one", "{}");
    const auto no_capacity = gc::set_source_unit_type_carry_capacity_json(no_personal.json, "blue_unit", 0, false);
    const auto restored = gc::set_source_campaign_inventory_mode_json(no_capacity.json, "demo", "");
    parsed = gc::parse_source_project_json(restored.json);
    expect(parsed && gc::compile(parsed.source).package == legacy_bytes, "removing opt-in fields restores identical legacy compiled bytes");
}


void shops_parse_edit_and_reopen_without_legacy_defaults() {
    const auto enabled = gc::set_source_campaign_inventory_mode_json(source, "demo", "carried");
    expect(bool(enabled), "shop fixture explicitly opts into carried inventory");
    const auto before = gc::parse_source_project_json(enabled.json);
    const auto old_bytes = gc::compile(before.source).package;
    const auto shop = R"({"offers":[{"id":"healing","itemId":"tonic","price":1},{"id":"blade","weaponId":"sword","price":32767,"stock":65535}]})";
    const auto edited = gc::set_source_campaign_node_shop_json(enabled.json, "demo", "battle", shop);
    expect(bool(edited), "atomic native shop edit accepts limited weapons and unlimited healing items");
    if (edited) {
        const auto parsed = gc::parse_source_project_json(edited.json);
        expect(bool(parsed), "authored shop survives save/reopen");
        if (parsed) {
            const auto& node = parsed.source.campaigns.front().nodes.front();
            expect(node.states_shop && node.shop_offers.size() == 2U, "shop presence and both offers are retained");
            if (node.shop_offers.size() == 2U) {
                const auto& first = node.shop_offers[0];
                const auto& second = node.shop_offers[1];
                expect(first.item_id != 0U && first.weapon_id == 0U && first.price == 1U && !first.states_stock && first.stock == 0U,
                       "unlimited stock stays omitted, never an invented default");
                expect(second.weapon_id != 0U && second.item_id == 0U && second.price == 32767U && second.states_stock && second.stock == 65535U,
                       "finite stock and price retain their bounded exact values");
            }
            expect(bool(gc::compile(parsed.source)), "real shop source compiles after reopening");
        }
        const auto removed = gc::set_source_campaign_node_shop_json(edited.json, "demo", "battle", "null");
        const auto restored = gc::parse_source_project_json(removed.json);
        expect(restored && !restored.source.campaigns.front().nodes.front().states_shop &&
               gc::compile(restored.source).package == old_bytes,
               "removing an optional shop restores identical shop-free package bytes");
        expect(!gc::set_source_campaign_inventory_mode_json(edited.json, "demo", ""),
               "a shop cannot silently survive switching to legacy inventory");
    }
    expect(!gc::set_source_campaign_node_shop_json(source, "demo", "battle", shop), "shops do not silently opt a legacy campaign into carried mode");
    expect(!gc::set_source_campaign_node_shop_json(enabled.json, "demo", "end", shop), "terminal nodes cannot host shops");
    expect(!gc::set_source_campaign_node_shop_json(enabled.json, "missing", "battle", shop), "unknown shop owner is refused");
    std::string many_offers;
    for (int index = 0; index < 33; ++index) {
        if (index) many_offers += ',';
        many_offers += "{\"id\":\"offer_" + std::to_string(index) + "\",\"itemId\":\"tonic\",\"price\":1}";
        if (index == 31 || index == 32) {
            const auto bounded = gc::set_source_campaign_node_shop_json(
                enabled.json, "demo", "battle", "{\"offers\":[" + many_offers + "]}");
            expect(bool(bounded) == (index == 31), "source shop boundary agrees with the portable 32-offer limit");
        }
    }
    for (const auto bad : {"[]", "true", "{}", R"({"offers":[]})", R"({"offers":[],"name":"Shop"})",
        R"({"offers":[{"id":"x","price":1}]})", R"({"offers":[{"id":"x","itemId":"tonic","weaponId":"sword","price":1}]})",
        R"({"offers":[{"id":"x","itemId":"missing","price":1}]})", R"({"offers":[{"id":"x","weaponId":"missing","price":1}]})",
        R"({"offers":[{"id":"x","itemId":"tonic","price":0}]})", R"({"offers":[{"id":"x","itemId":"tonic","price":32768}]})",
        R"({"offers":[{"id":"x","itemId":"tonic","price":1.5}]})", R"({"offers":[{"id":"x","itemId":"tonic","price":true}]})",
        R"({"offers":[{"id":"x","itemId":"tonic","price":1,"stock":0}]})", R"({"offers":[{"id":"x","itemId":"tonic","price":1,"stock":65536}]})",
        R"({"offers":[{"id":"x","itemId":"tonic","price":1,"stock":null}]})", R"({"offers":[{"id":"x","itemId":"tonic","price":1,"stock":false}]})",
        R"({"offers":[{"id":"bad id","itemId":"tonic","price":1}]})", R"({"offers":[{"id":"x","itemId":"tonic","price":1,"extra":2}]})",
        R"({"offers":[{"id":"x","itemId":"tonic","price":1},{"id":"x","weaponId":"sword","price":2}]})"}) {
        expect(!gc::set_source_campaign_node_shop_json(enabled.json, "demo", "battle", bad),
               "invalid shop edits are refused atomically, with no partial source");
    }
}

}  // namespace

int main() {
    names_both_versions_when_it_refuses_one();
    compiles_canonical_vertical_project();
    an_omitted_weapon_allowance_is_unrestricted();
    a_weapon_or_item_may_state_no_type();
    refuses_a_damage_type_the_vocabulary_does_not_hold();
    caps_a_cast_before_reading_it();
    reconciles_a_cast_against_no_lines_at_all();
    holds_a_package_identity_to_the_shape_the_schema_states();
    holds_a_board_to_the_size_the_schema_states();
    accepts_only_the_whitespace_json_names();
    reads_what_the_campaign_flow_states_about_itself();
    refuses_a_revision_it_cannot_represent();
    rejects_unsupported_gameplay();
    compiles_a_world_flag_predicate();
    rejects_malformed_json();
    instantiates_a_template_without_float_round_tripping();
    updates_one_map_cell_without_retyping_the_project();
    updates_one_dialogue_line_without_retyping_the_project();
    placement_edits_use_each_opening_formation();
    chapter_reuse_preserves_reinforcement_triggers();
    adds_and_renames_campaign_members_without_retyping_the_project();
    creates_a_role_from_a_known_good_template();
    authors_campaign_supplies_without_editing_grant_arrays();
    chooses_shared_presentation_without_changing_gameplay_source();
    authors_role_loadouts_without_retyping_unit_types();
    creates_and_attaches_one_portable_dialogue_scene();
    maps_authored_resistance();
    refuses_a_stat_the_rules_cannot_execute();
    keeps_the_whole_range_for_the_chance_stats();
    maps_authored_accuracy();
    maps_authored_item_effects();
    maps_authored_growth();
    maps_authored_faction_colour();
    maps_authored_theme();
    maps_the_battle_closeup_default();
    maps_authored_character_style();
    maps_a_characters_own_style();
    maps_explicit_character_archetypes_and_preserves_cloned_appearance();
    personal_rules_parse_edit_and_reopen();
    authors_physical_inventory_without_rewriting_legacy_source();
    shops_parse_edit_and_reopen_without_legacy_defaults();
    maps_a_scene_backdrop();
    maps_a_scene_cast();
    maps_the_game_wide_turn_order();
    maps_the_campaign_player_mode();
    maps_the_character_loss_rule();
    maps_the_testing_invulnerability();
    maps_authored_traversal();
    agrees_with_the_art_library();
    caps_json_nesting_depth();
    return failures == 0 ? 0 : 1;
}
