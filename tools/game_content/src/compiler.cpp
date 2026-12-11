// SPDX-License-Identifier: MIT
#include <grandleon/game_content/compiler.hpp>
#include <grandleon/core/currency.hpp>

#include <grandleon/simulation/encounter.hpp>

#include <algorithm>
#include <limits>
#include <map>
#include <set>
#include <utility>

namespace grandleon::game_content {
namespace {

using Bytes = std::vector<std::uint8_t>;

void put_u16(Bytes& out, std::uint16_t value) {
    out.push_back(static_cast<std::uint8_t>(value & 0xffU));
    out.push_back(static_cast<std::uint8_t>(value >> 8U));
}

void put_i16(Bytes& out, std::int16_t value) {
    put_u16(out, static_cast<std::uint16_t>(value));
}

void put_u32(Bytes& out, std::uint32_t value) {
    for (unsigned shift = 0; shift < 32; shift += 8) {
        out.push_back(static_cast<std::uint8_t>((value >> shift) & 0xffU));
    }
}

void put_u64(Bytes& out, std::uint64_t value) {
    for (unsigned shift = 0; shift < 64; shift += 8) {
        out.push_back(static_cast<std::uint8_t>((value >> shift) & 0xffU));
    }
}

void put_string(Bytes& out, const std::string& value) {
    put_u16(out, static_cast<std::uint16_t>(value.size()));
    out.insert(out.end(), value.begin(), value.end());
}

void put_stats(Bytes& out, Stats stats) {
    put_i16(out, stats.health);
    put_i16(out, stats.strength);
    put_i16(out, stats.defense);
    put_i16(out, stats.resistance);
    out.push_back(stats.movement);
    out.push_back(stats.action_points);
    out.push_back(stats.speed);
}

void put_ids(Bytes& out, const std::vector<StableId>& ids) {
    put_u16(out, static_cast<std::uint16_t>(ids.size()));
    for (StableId id : ids) {
        put_u64(out, id);
    }
}

struct ResolvedSurroundingTerrain final {
    std::vector<StableId> ids;
    std::vector<std::uint8_t> kinds;
};

ResolvedSurroundingTerrain resolve_surrounding_terrain(const Map& map) {
    const MapSurroundings& outside = map.surroundings;
    if (outside.mode == MapSurroundingMode::manual) {
        return {outside.terrain, outside.terrain_kinds};
    }
    if (outside.mode != MapSurroundingMode::fill &&
        outside.mode != MapSurroundingMode::blend) {
        return {};
    }
    ResolvedSurroundingTerrain result;
    const std::int32_t depth = outside.depth;
    const std::int32_t width = map.width;
    const std::int32_t height = map.height;
    if (depth <= 0 || width <= 0 || height <= 0 ||
        map.terrain.size() != static_cast<std::size_t>(width) * static_cast<std::size_t>(height)) {
        return {};
    }
    const std::size_t expected =
        static_cast<std::size_t>(width + depth * 2) *
            static_cast<std::size_t>(height + depth * 2) -
        static_cast<std::size_t>(width) * static_cast<std::size_t>(height);
    result.ids.reserve(expected);
    result.kinds.reserve(expected);
    for (std::int32_t y = -depth; y < height + depth; ++y) {
        for (std::int32_t x = -depth; x < width + depth; ++x) {
            if (x >= 0 && y >= 0 && x < width && y < height) continue;
            const std::int32_t nearest_x = std::clamp(x, 0, width - 1);
            const std::int32_t nearest_y = std::clamp(y, 0, height - 1);
            const std::size_t nearest =
                static_cast<std::size_t>(nearest_y) * static_cast<std::size_t>(width) +
                    static_cast<std::size_t>(nearest_x);
            const std::int32_t outside_x =
                x < 0 ? -x : (x >= width ? x - width + 1 : 0);
            const std::int32_t outside_y =
                y < 0 ? -y : (y >= height ? y - height + 1 : 0);
            const std::uint32_t distance = static_cast<std::uint32_t>(
                std::max(outside_x, outside_y)
            );
            const std::uint32_t sample =
                (static_cast<std::uint32_t>(x + depth) * 1103515245U) ^
                (static_cast<std::uint32_t>(y + depth) * 12345U);
            const bool use_fill = outside.mode == MapSurroundingMode::fill ||
                distance >= outside.depth ||
                (outside.depth > 0U && sample % outside.depth < distance);
            result.ids.push_back(
                use_fill ? outside.fill_terrain : map.terrain[nearest]
            );
            result.kinds.push_back(use_fill ? outside.fill_terrain_kind : (
                nearest < map.terrain_kinds.size()
                    ? map.terrain_kinds[nearest]
                    : terrain_kind_unknown
            ));
        }
    }
    return result;
}

template <typename Definition>
bool validate_identity(
    const std::vector<Definition>& definitions,
    std::string_view category,
    std::vector<Diagnostic>& diagnostics
) {
    std::set<StableId> ids;
    bool valid = true;
    for (const Definition& definition : definitions) {
        const std::string path =
            std::string(category) + "[" + std::to_string(definition.id) + "]";
        if (definition.id == 0) {
            diagnostics.push_back(
                {DiagnosticCode::missing_id, path + ".id", 0}
            );
            valid = false;
        } else if (!ids.insert(definition.id).second) {
            diagnostics.push_back(
                {DiagnosticCode::duplicate_id, path + ".id", definition.id}
            );
            valid = false;
        }
        if (definition.name.empty()) {
            diagnostics.push_back(
                {DiagnosticCode::missing_name, path + ".name", definition.id}
            );
            valid = false;
        } else if (
            definition.name.size() >
            std::numeric_limits<std::uint16_t>::max()
        ) {
            diagnostics.push_back(
                {DiagnosticCode::name_too_long, path + ".name", definition.id}
            );
            valid = false;
        }
    }
    return valid;
}

// Every string this compiler writes carries a `uint16` length, and every list
// it writes carries a `uint16` or `uint8` count. Neither width fails when it is
// exceeded: it wraps, and the record that comes back declares a length nothing
// wrote, leaving the bytes past it to be read as whatever the next field
// happens to be. `validate_identity` bounds a definition's own name; these two
// bound everything else, before a byte is encoded, so the answer is a
// diagnostic naming the field rather than a package that decodes into garbage.
void validate_text(
    const std::string& value,
    std::string path,
    StableId id,
    std::vector<Diagnostic>& diagnostics
) {
    if (value.size() <= std::numeric_limits<std::uint16_t>::max()) return;
    diagnostics.push_back({DiagnosticCode::name_too_long, std::move(path), id});
}

void validate_count(
    std::size_t count,
    std::size_t limit,
    std::string path,
    StableId id,
    std::vector<Diagnostic>& diagnostics
) {
    if (count <= limit) return;
    diagnostics.push_back(
        {DiagnosticCode::invalid_range, std::move(path), id}
    );
}

// The two widths a count is written in. Named so a call site says which field
// of the record it is bounding rather than repeating a number.
inline constexpr std::size_t count_limit_u16 =
    std::numeric_limits<std::uint16_t>::max();
inline constexpr std::size_t count_limit_u8 =
    std::numeric_limits<std::uint8_t>::max();

template <typename Definition>
std::set<StableId> id_set(const std::vector<Definition>& definitions) {
    std::set<StableId> result;
    for (const Definition& definition : definitions) {
        result.insert(definition.id);
    }
    return result;
}

void validate_reference(
    StableId value,
    const std::set<StableId>& allowed,
    std::string path,
    std::vector<Diagnostic>& diagnostics
) {
    if (value == 0 || allowed.find(value) == allowed.end()) {
        diagnostics.push_back(
            {DiagnosticCode::missing_reference, std::move(path), value}
        );
    }
}

void validate_references(
    const std::vector<StableId>& values,
    const std::set<StableId>& allowed,
    const std::string& path,
    std::vector<Diagnostic>& diagnostics
) {
    std::set<StableId> seen;
    for (StableId value : values) {
        validate_reference(value, allowed, path, diagnostics);
        if (!seen.insert(value).second) {
            diagnostics.push_back(
                {DiagnosticCode::duplicate_reference, path, value}
            );
        }
    }
    if (values.size() > std::numeric_limits<std::uint16_t>::max()) {
        diagnostics.push_back(
            {
                DiagnosticCode::invalid_range,
                path,
                static_cast<StableId>(values.size())
            }
        );
    }
}

template <typename Definition, typename Encoder>
package_format::SectionSource make_section(
    package_format::SectionType type,
    const std::vector<Definition>& definitions,
    Encoder encode
) {
    std::vector<const Definition*> ordered;
    ordered.reserve(definitions.size());
    for (const Definition& definition : definitions) {
        ordered.push_back(&definition);
    }
    std::sort(
        ordered.begin(),
        ordered.end(),
        [](const Definition* lhs, const Definition* rhs) {
            return lhs->id < rhs->id;
        }
    );

    package_format::SectionSource section;
    section.type = type;
    section.records.reserve(ordered.size());
    for (const Definition* definition : ordered) {
        section.records.push_back({definition->id, encode(*definition)});
    }
    return section;
}

// The same question the engine's `can_enter` answers, asked here so a project
// is refused with a path an author can read rather than by a runtime that can
// only say "invalid unit". The compiler keeps its own copy of the vocabulary
// for the same reason every other encoded enumeration here does: it writes the
// wire format, and the wire format is the contract.
bool crossing_admits(std::uint8_t passability, std::uint8_t crossings) noexcept {
    if (passability == passability_open) return true;
    if ((crossings & crossing_every) != 0U) return true;
    if (passability == passability_water) {
        return (crossings & crossing_water) != 0U;
    }
    if (passability == passability_heights) {
        return (crossings & crossing_heights) != 0U;
    }
    return false;
}

// The range one delta-able stat may hold on a class.
//
// These are the bounds that stat's own class field admits and nothing else,
// which is one rule rather than eleven and cannot drift from the stat line
// because it *is* the stat line's bounds: an author may make a character
// anything they could have made a class, and nothing they could not.
//
// `movement`'s floor is one rather than the source schema's zero, because a
// class with movement zero is already refused as `invalid_stat`. The engine can
// hold a unit that cannot move; an author cannot write one, and a delta must
// not become the way around that.
//
// The four the damage arithmetic reads stop at `simulation::maximum_stat`, and
// they ask the engine for it rather than writing the number out: it is the same
// bound `create_encounter` and the package loader hold a unit to, and a delta
// this let through would land a character on a board that refuses to open.
// `skill`, `luck` and `evasion` are percentage points on a hit chance the rules
// clamp before reading, so the engine asks only that they not be negative and
// what an `int16` holds is genuinely their bound.
struct SpecificStatBounds final {
    std::int32_t minimum{};
    std::int32_t maximum{};
};

[[nodiscard]] SpecificStatBounds bounds_of(SpecificStat stat) noexcept {
    constexpr std::int32_t damage_stat = simulation::maximum_stat;
    constexpr std::int32_t chance = 32767;
    switch (stat) {
        case SpecificStat::health: return {1, 32767};
        case SpecificStat::movement: return {1, 255};
        case SpecificStat::action_points: return {1, 255};
        case SpecificStat::speed: return {1, 255};
        case SpecificStat::skill:
        case SpecificStat::luck:
        case SpecificStat::evasion: return {0, chance};
        case SpecificStat::strength:
        case SpecificStat::defense:
        case SpecificStat::resistance:
        case SpecificStat::magic: return {0, damage_stat};
    }
    return {0, 0};
}

// What that stat holds on the class the member's unit type names, which is the
// number a delta is added to.
[[nodiscard]] std::int32_t base_of(
    const Stats& stats,
    SpecificStat stat
) noexcept {
    switch (stat) {
        case SpecificStat::health: return stats.health;
        case SpecificStat::strength: return stats.strength;
        case SpecificStat::defense: return stats.defense;
        case SpecificStat::resistance: return stats.resistance;
        case SpecificStat::movement: return stats.movement;
        case SpecificStat::action_points: return stats.action_points;
        case SpecificStat::skill: return stats.skill;
        case SpecificStat::luck: return stats.luck;
        case SpecificStat::evasion: return stats.evasion;
        case SpecificStat::magic: return stats.magic;
        case SpecificStat::speed: return stats.speed;
    }
    return 0;
}

// Whether what an author wrote about one character beyond their class can be
// believed.
//
// Three refusals, and the order they are decided in is the point of the
// function. A stated object holding nothing, and a delta of zero, are refused
// without looking at any class at all. They are wrong on their own terms, and
// they are the same kind of wrong wherever the member's references point. The
// bounds are decided last and only when the class is in hand, because a delta
// whose base cannot be determined is not a delta problem: a member whose unit
// type or whose unit type's class does not resolve is already
// `missing_reference`, and reporting a bad number on top of a bad reference
// would tell an author to fix the wrong thing.
//
// Nothing is clamped. If this returns without a diagnostic, the number the
// author wrote is the number that reaches the board.
void validate_specificity(
    const CampaignMember& member,
    const std::map<StableId, const UnitType*>& unit_types_by_id,
    const std::map<StableId, const UnitClass*>& classes_by_id,
    const std::string& member_path,
    std::vector<Diagnostic>& diagnostics
) {
    if (!member.states_specificity) return;
    const std::string path = member_path + ".specificity";
    // Stated and saying nothing. This is a claim that a character is specific
    // without saying how, and it is distinct from omitting the object, which is
    // a character who is exactly their class and is what most members are.
    //
    // Emptiness is judged on what the author *stated* rather than on what the
    // numbers came to, so that a specificity whose only content is a zero delta
    // is answered by the diagnostic about that zero rather than by this one.
    // The author who wrote it made a mistake about a stat, not about whether to
    // write a specificity at all, and both analyzers say the same.
    bool stated_anything = member.specificity.reach_bonus != 0U;
    for (const bool stated : member.specificity.stated) {
        stated_anything = stated_anything || stated;
    }
    if (!stated_anything) {
        diagnostics.push_back(
            {DiagnosticCode::invalid_specificity, path, member.id}
        );
        return;
    }

    const UnitType* type = nullptr;
    const auto found_type = unit_types_by_id.find(member.unit_type_id);
    if (found_type != unit_types_by_id.end()) type = found_type->second;
    const UnitClass* unit_class = nullptr;
    if (type != nullptr) {
        const auto found_class = classes_by_id.find(type->class_id);
        if (found_class != classes_by_id.end()) unit_class = found_class->second;
    }

    for (std::size_t index = 0; index < specific_stat_count; ++index) {
        const auto stat = static_cast<SpecificStat>(index);
        const std::int16_t delta = member.specificity.stat_deltas[index];
        const std::string stat_path =
            path + ".stats." + std::string(specific_stat_name(stat));
        // A delta of zero is an author saying nothing with a number, and
        // omitting the stat is how nothing is said. Refused rather than
        // dropped, because two members with the same effective line would
        // otherwise be able to encode differently.
        //
        // Only reachable for a stat the author actually wrote: an omitted stat
        // never reaches the record, so a zero here is a stated zero.
        if (delta == 0) {
            if (!member.specificity.stated[index]) continue;
            diagnostics.push_back(
                {DiagnosticCode::invalid_specificity, stat_path, member.id}
            );
            continue;
        }
        if (unit_class == nullptr) continue;
        const SpecificStatBounds limits = bounds_of(stat);
        const std::int32_t landed =
            base_of(unit_class->base_stats, stat) + delta;
        if (landed < limits.minimum || landed > limits.maximum) {
            diagnostics.push_back(
                {DiagnosticCode::invalid_specificity, stat_path, member.id}
            );
        }
    }
}

}  // namespace

// The art library's faction colour menu, in its own order
// (tools/placeholder_art/placeholder_art/characters.py). Colour is
// presentation data: it travels in the package's presentation section, no rule
// reads it, and it never enters canonical state.
std::uint8_t faction_colour_index(std::string_view name) noexcept {
    constexpr std::string_view menu[faction_colour_count] = {
        "blue", "red", "green", "violet", "amber", "bone",
    };
    for (std::uint8_t index = 0; index < faction_colour_count; ++index) {
        if (menu[index] == name) return index;
    }
    return faction_colour_unchosen;
}

std::uint8_t resolved_faction_colour(
    const Faction& faction,
    std::size_t position
) noexcept {
    if (faction.colour != faction_colour_unchosen) return faction.colour;
    return static_cast<std::uint8_t>(position % faction_colour_count);
}

// The art library's terrain registry, in its own keyword match order
// (tools/placeholder_art/placeholder_art/terrain.py, mirrored into the
// generated tools/placeholder_art/assets/themes.h that the console reads). The
// order settles ambiguity between words rather than between layers: "mountain
// road" is a road, and grass is last because it is also open ground's name.
std::uint8_t terrain_kind_index(std::string_view name) noexcept {
    struct Kind final {
        std::string_view keywords[2];
    };
    constexpr Kind kinds[terrain_kind_count] = {
        {{"water", "river"}},   {{"bridge", "road"}},
        {{"forest", "wood"}},   {{"mountain", "rock"}},
        {{"sand", "desert"}},   {{"snow", "ice"}},
        {{"swamp", "marsh"}},   {{"hill", "highland"}},
        {{"ruin", "rubble"}},   {{"grass", "plain"}},
        // Appended after grass, which is why adding them cannot change how a
        // name authored before they existed resolves: grass is the fallback
        // for open ground and is still reached first.
        {{"farm", "field"}},    {{"bamboo", "thicket"}},
        {{"pave", "cobble"}},
    };
    std::string lowered(name);
    for (char& character : lowered) {
        if (character >= 'A' && character <= 'Z') {
            character = static_cast<char>(character + ('a' - 'A'));
        }
    }
    for (std::uint8_t index = 0; index < terrain_kind_count; ++index) {
        for (const std::string_view keyword : kinds[index].keywords) {
            if (lowered.find(keyword) != std::string::npos) return index;
        }
    }
    return terrain_kind_unknown;
}

// The gameplay half of the terrain vocabulary, keyed on the same kind index
// the art library uses. Water is water; a mountain is a climb. Everything else
// is open ground: whether a cell takes somebody and what it charges them are
// two questions, and ground that should be slow rather than shut answers the
// first with "anyone" and the second in `terrain_movement_cost`.
std::uint8_t terrain_passability(std::uint8_t kind) noexcept {
    switch (kind) {
        case 0U: return passability_water;    // water, river
        case 3U: return passability_heights;  // mountain, rock
        default: return passability_open;
    }
}

// The price half, keyed on the same kind index again.
//
// Two prices, not a scale. Ground is either ordinary or it is heavy going, and
// a third band would be a number an author has to learn rather than a fact they
// can see: a marsh reading "three" against a forest's "two" is a distinction
// nobody can read off a board.
//
// What is heavy going is what a character has to get *through* rather than walk
// *on*: undergrowth in a forest or a bamboo thicket, water underfoot in a
// marsh, rubble in a ruin, a slope in a hill, and loose footing in sand. Sand
// is the one kind here named for what is under the boot rather than for what
// stands on it, and it is slow in every game in this genre that has bothered to
// have it.
//
// Snow charges nothing, and it is the one entry worth arguing about. In a
// winter setting snow is not a feature of the ground, it is the ground: it is
// what grass is in a temperate one, the fill a whole board is painted in before
// anything is placed on it. Pricing it makes a winter map uniformly slower than
// a summer one, which is a change to the movement allowance wearing a terrain
// costume. A price that lands on every cell of a board tells a player nothing
// about any cell of it. Deep snow that is meant to bog a character down is a
// marsh with a white sprite, which the marsh entry already prices.
//
// Water and a mountainside charge one, to the few who may enter them at all.
// Being able to swim or climb is the whole of what those cells ask; asking a
// premium on top would price a character's own element against them.
std::uint8_t terrain_movement_cost(std::uint8_t kind) noexcept {
    switch (kind) {
        case 2U:   // forest, wood
        case 4U:   // sand, desert
        case 6U:   // swamp, marsh
        case 7U:   // hill, highland
        case 8U:   // ruin, rubble
        case 11U:  // bamboo, thicket
            return 2U;
        default:
            return movement_cost_step;
    }
}

std::uint8_t crossing_bit(std::string_view name) noexcept {
    if (name == "water") return crossing_water;
    if (name == "heights") return crossing_heights;
    return crossing_none;
}

// The art library's biome and season menu, in its own order
// (tools/placeholder_art/placeholder_art/themes.py). Like faction colour, a
// theme is source data rather than package data: no rule reads it.
std::uint8_t theme_index(std::string_view name) noexcept {
    constexpr std::string_view menu[theme_count] = {
        "temperate", "autumn", "winter", "ashland",
    };
    for (std::uint8_t index = 0; index < theme_count; ++index) {
        if (menu[index] == name) return index;
    }
    return theme_count;
}

std::uint8_t title_emblem_index(std::string_view name) noexcept {
    constexpr std::string_view menu[title_emblem_count] = {
        "auto", "sword_crest", "halberd_shield", "crown_laurel", "star_compass",
        "torii_moon", "skull_flag", "leaf_stag", "anchor_cutlass", "none",
    };
    for (std::uint8_t index = 0; index < title_emblem_count; ++index) {
        if (menu[index] == name) return index;
    }
    return title_emblem_count;
}

std::uint8_t title_typography_index(std::string_view name) noexcept {
    constexpr std::string_view menu[title_typography_count] = {
        "classic_serif", "engraved_gold", "clean_scifi", "brush_ink",
    };
    for (std::uint8_t index = 0; index < title_typography_count; ++index) {
        if (menu[index] == name) return index;
    }
    return title_typography_count;
}

std::uint8_t title_palette_index(std::string_view name) noexcept {
    constexpr std::string_view menu[title_palette_count] = {
        "auto", "royal_slate_gold", "crimson_iron", "forest_parchment",
        "obsidian_arcane", "frost_silver", "amber_hearth",
    };
    for (std::uint8_t index = 0; index < title_palette_count; ++index) {
        if (menu[index] == name) return index;
    }
    return title_palette_count;
}

std::uint8_t title_backdrop_index(std::string_view name) noexcept {
    constexpr std::string_view menu[title_backdrop_count] = {
        "auto_stage", "orchard_dawn", "keep_dusk", "deepwood_mist",
        "winter_pass", "ashland_eclipse",
        "sengoku_moon", "pirate_harbor", "scifi_citadel",
        "mythical_sanctuary", "undead_citadel",
    };
    for (std::uint8_t index = 0; index < title_backdrop_count; ++index) {
        if (menu[index] == name) return index;
    }
    return title_backdrop_count;
}

std::uint8_t title_music_index(std::string_view name) noexcept {
    constexpr std::string_view menu[title_music_count] = {
        "cedar_overture", "banners_afar", "willow_village",
        "stone_and_shadow", "drums_at_the_gate", "first_light",
    };
    for (std::uint8_t index = 0; index < title_music_count; ++index) {
        if (menu[index] == name) return index;
    }
    return title_music_count;
}

// The art library's character style menu, in its own order
// (tools/placeholder_art/placeholder_art/styles.py). Presentation only, like
// the theme menu above: a style says which drawing of an archetype is used and
// nothing else, so no rule reads it and no canonical hash can move with it.
std::uint8_t character_style_index(std::string_view name) noexcept {
    constexpr std::string_view menu[character_style_count] = {
        "medieval",
        "scifi",
        "mythical",
        "nature",
        "sengoku",
        "undead",
        "pirates",
    };
    for (std::uint8_t index = 0; index < character_style_count; ++index) {
        if (menu[index] == name) return index;
    }
    return character_style_count;
}

// The art library's figure menu, in its own order
// (tools/placeholder_art/placeholder_art/figures.py). Presentation only, like
// the style menu above: a figure says at what build a role is drawn and
// nothing else, so no rule reads it and no canonical hash can move with it.
std::uint8_t character_figure_index(std::string_view name) noexcept {
    constexpr std::string_view menu[character_figure_count] = {
        "first",
        "second",
    };
    for (std::uint8_t index = 0; index < character_figure_count; ++index) {
        if (menu[index] == name) return index;
    }
    return character_figure_count;
}

// The art library's scene backdrop menu, in its own order
// (tools/placeholder_art/placeholder_art/backdrops.py). Presentation only,
// like the two menus above: a backdrop says what a conversation between maps
// is drawn against and nothing else.
std::uint8_t backdrop_index(std::string_view name) noexcept {
    constexpr std::string_view menu[backdrop_count] = {
        "throne_hall",
        "night_camp",
        "deep_wood",
        "mountain_dusk",
        "open_sea",
        "star_field",
        "crypt",
        "tavern_hearth",
        "village_square",
        "war_tent",
        "ancient_ruins",
        "desert_bazaar",
        "command_bridge",
    };
    for (std::uint8_t index = 0; index < backdrop_count; ++index) {
        if (menu[index] == name) return index;
    }
    return backdrop_count;
}

// The art library's character archetype roster, in its own order
// (tools/placeholder_art/placeholder_art/characters.py, mirrored into the
// generated tools/placeholder_art/assets/styles.h). The order settles which
// archetype a name spelling two of them wears, and it is the order every
// client searched in before this function existed.
std::uint8_t archetype_index(std::string_view name) noexcept {
    std::string lowered(name);
    for (char& character : lowered) {
        if (character >= 'A' && character <= 'Z') {
            character = static_cast<char>(character + ('a' - 'A'));
        }
    }
    for (std::uint8_t index = 0; index < archetype_count; ++index) {
        if (lowered.find(character_archetype_ids[index]) != std::string::npos) return index;
    }
    return archetype_unnamed;
}

std::uint8_t character_archetype_index(std::string_view id) noexcept {
    for (std::uint8_t index = 0; index < archetype_count; ++index) {
        if (character_archetype_ids[index] == id) return index;
    }
    return archetype_unnamed;
}

std::uint8_t resolved_archetype(
    const GameSource& source,
    const UnitType& unit_type
) noexcept {
    if (unit_type.character_archetype != archetype_unnamed) {
        return unit_type.character_archetype;
    }
    for (const UnitClass& unit_class : source.classes) {
        if (unit_class.id != unit_type.class_id) continue;
        const std::uint8_t named = archetype_index(unit_class.name);
        if (named != archetype_unnamed) return named;
        break;
    }
    const std::uint8_t named = archetype_index(unit_type.name);
    return named == archetype_unnamed ? archetype_default : named;
}

//: The style a unit type is drawn in: its own if it names one, and otherwise
//: the game's. This is the whole of the resolution: a project style is a
//: default, never a gate, so any style the menu holds is legal on any
//: character.
std::uint8_t resolved_character_style(
    const GameSource& source,
    const UnitType& unit_type
) noexcept {
    return unit_type.character_style == character_style_unnamed
        ? source.character_style
        : unit_type.character_style;
}

//: The body a unit type is drawn with: its own if it names one, and otherwise
//: the game's. The same resolution as the style beside it, one axis over.
std::uint8_t resolved_character_figure(
    const GameSource& source,
    const UnitType& unit_type
) noexcept {
    return unit_type.character_figure == character_figure_unnamed
        ? source.character_figure
        : unit_type.character_figure;
}

//: Whether any character in this game names a style of its own. The one thing
//: the presentation section's style record is conditioned on: a game where
//: nobody does compiles to the bytes it always did, down to the record not
//: being there.
bool draws_any_style_override(const GameSource& source) noexcept {
    for (const UnitType& unit_type : source.unit_types) {
        if (unit_type.character_style != character_style_unnamed) return true;
    }
    return false;
}

//: The same question about the figure axis, asked separately because the two
//: records are separate. A game that dresses one character in another setting
//: pays for the style join and not for the figure join, and the other way
//: round.
bool draws_any_figure_override(const GameSource& source) noexcept {
    for (const UnitType& unit_type : source.unit_types) {
        if (unit_type.character_figure != character_figure_unnamed) return true;
    }
    return false;
}

std::string_view diagnostic_name(DiagnosticCode code) noexcept {
    switch (code) {
        case DiagnosticCode::missing_id: return "missing_id";
        case DiagnosticCode::duplicate_id: return "duplicate_id";
        case DiagnosticCode::missing_name: return "missing_name";
        case DiagnosticCode::name_too_long: return "name_too_long";
        case DiagnosticCode::missing_reference: return "missing_reference";
        case DiagnosticCode::duplicate_reference: return "duplicate_reference";
        case DiagnosticCode::invalid_stat: return "invalid_stat";
        case DiagnosticCode::invalid_range: return "invalid_range";
        case DiagnosticCode::disallowed_weapon: return "disallowed_weapon";
        case DiagnosticCode::invalid_map: return "invalid_map";
        case DiagnosticCode::invalid_placement: return "invalid_placement";
        case DiagnosticCode::missing_opening_ally: return "missing_opening_ally";
        case DiagnosticCode::missing_opening_opponent: return "missing_opening_opponent";
        case DiagnosticCode::incomplete_pair: return "incomplete_pair";
        case DiagnosticCode::empty_roster: return "empty_roster";
        case DiagnosticCode::invalid_member: return "invalid_member";
        case DiagnosticCode::invalid_deployment: return "invalid_deployment";
        case DiagnosticCode::invalid_grant: return "invalid_grant";
        case DiagnosticCode::invalid_objective: return "invalid_objective";
        case DiagnosticCode::objective_target_recruited_after_battle:
            return "objective_target_recruited_after_battle";
        case DiagnosticCode::invalid_arrival: return "invalid_arrival";
        case DiagnosticCode::invalid_specificity:
            return "invalid_specificity";
        case DiagnosticCode::invalid_transition: return "invalid_transition";
        case DiagnosticCode::undecided_encounter:
            return "undecided_encounter";
        case DiagnosticCode::invalid_weapon_type:
            return "invalid_weapon_type";
        case DiagnosticCode::invalid_localization:
            return "invalid_localization";
    }
    return "unknown";
}

std::string_view specific_stat_name(SpecificStat stat) noexcept {
    switch (stat) {
        case SpecificStat::health: return "health";
        case SpecificStat::strength: return "strength";
        case SpecificStat::defense: return "defense";
        case SpecificStat::resistance: return "resistance";
        case SpecificStat::movement: return "movement";
        case SpecificStat::action_points: return "actionPoints";
        case SpecificStat::skill: return "skill";
        case SpecificStat::luck: return "luck";
        case SpecificStat::evasion: return "evasion";
        case SpecificStat::magic: return "magic";
        case SpecificStat::speed: return "speed";
    }
    return "unknown";
}

CompileResult compile(const GameSource& source) {
    CompileResult result;
    if (source.title.empty()) {
        result.diagnostics.push_back(
            {DiagnosticCode::missing_name, "manifest.title", 0}
        );
    } else if (
        source.title.size() > std::numeric_limits<std::uint16_t>::max()
    ) {
        result.diagnostics.push_back(
            {DiagnosticCode::name_too_long, "manifest.title", 0}
        );
    }
    validate_identity(source.weapon_types, "weapon_types", result.diagnostics);
    validate_identity(source.item_types, "item_types", result.diagnostics);
    validate_identity(source.classes, "classes", result.diagnostics);
    validate_identity(source.weapons, "weapons", result.diagnostics);
    validate_identity(source.items, "items", result.diagnostics);
    validate_identity(source.unit_types, "unit_types", result.diagnostics);
    validate_identity(source.maps, "maps", result.diagnostics);
    validate_identity(source.factions, "factions", result.diagnostics);
    // The presentation record lists every faction behind a `uint16` count, so
    // the project's faction list is bounded by that width and not by the
    // section's own record count.
    validate_count(
        source.factions.size(), count_limit_u16, "factions", 0,
        result.diagnostics
    );
    validate_identity(source.abilities, "abilities", result.diagnostics);
    validate_identity(source.objectives, "objectives", result.diagnostics);
    // The count and the kind are one authored fact. Checked here as well as at
    // the source, because this compiler is reachable from a native model that
    // never passed through the JSON reader, and the engine can only refuse the
    // whole encounter.
    for (const Objective& objective : source.objectives) {
        const bool counts = objective.kind == ObjectiveKind::survive_rounds;
        const bool reaches = objective.kind == ObjectiveKind::reach_tiles;
        if (counts != (objective.rounds != 0) || reaches != !objective.exit_tiles.empty() ||
            objective.exit_tiles.size() > 16U ||
            std::set(objective.exit_tiles.begin(), objective.exit_tiles.end()).size() != objective.exit_tiles.size()) {
            result.diagnostics.push_back({DiagnosticCode::invalid_objective, "objectives", objective.id});
        }
    }
    validate_identity(source.dialogues, "dialogues", result.diagnostics);
    validate_identity(source.encounters, "encounters", result.diagnostics);
    validate_identity(source.campaigns, "campaigns", result.diagnostics);

    const auto weapon_type_ids = id_set(source.weapon_types);
    const auto item_type_ids = id_set(source.item_types);
    const auto class_ids = id_set(source.classes);
    const auto weapon_ids = id_set(source.weapons);
    const auto item_ids = id_set(source.items);
    const auto unit_type_ids = id_set(source.unit_types);
    auto role_matchups = source.role_matchups;
    std::sort(role_matchups.pairs.begin(), role_matchups.pairs.end(), [](const auto& left, const auto& right) {
        return left.pair() < right.pair();
    });
    if (!role_matchups.valid()) {
        result.diagnostics.push_back({DiagnosticCode::invalid_range, "roleMatchups.pairs", 0});
    }
    for (const auto& role_pair : role_matchups.pairs) {
        if (!unit_type_ids.count(role_pair.strong) || !unit_type_ids.count(role_pair.weak)) {
            result.diagnostics.push_back({DiagnosticCode::missing_reference, "roleMatchups.pairs", 0});
        }
    }
    const auto map_ids = id_set(source.maps);
    const auto ability_ids = id_set(source.abilities);
    const auto objective_ids = id_set(source.objectives);
    const auto dialogue_ids = id_set(source.dialogues);
    const auto encounter_ids = id_set(source.encounters);
    const auto faction_ids = id_set(source.factions);
    std::map<StableId, const UnitClass*> classes_by_id;
    std::map<StableId, StableId> weapon_type_by_weapon_id;
    for (const UnitClass& definition : source.classes) {
        classes_by_id.emplace(definition.id, &definition);
    }
    for (const Weapon& definition : source.weapons) {
        weapon_type_by_weapon_id.emplace(definition.id, definition.type_id);
    }

    // Which types a type beats. Each names a type the project defines, and none
    // of them is the type itself.
    for (const WeaponType& definition : source.weapon_types) {
        const std::string path =
            "weapon_types[" + std::to_string(definition.id) + "].strong_against";
        for (const StableId beaten : definition.strong_against) {
            if (beaten == definition.id) {
                result.diagnostics.push_back(
                    {DiagnosticCode::invalid_weapon_type, path, definition.id}
                );
                continue;
            }
            validate_reference(
                beaten, weapon_type_ids, path, result.diagnostics
            );
        }
    }

    for (const UnitClass& definition : source.classes) {
        validate_references(
            definition.allowed_weapon_types,
            weapon_type_ids,
            "classes[" + std::to_string(definition.id) +
                "].allowed_weapon_types",
            result.diagnostics
        );
        if (definition.base_stats.health <= 0 ||
            definition.base_stats.strength < 0 ||
            definition.base_stats.defense < 0 ||
            definition.base_stats.resistance < 0 ||
            definition.base_stats.skill < 0 ||
            definition.base_stats.luck < 0 ||
            definition.base_stats.evasion < 0 ||
            definition.base_stats.magic < 0 ||
            definition.base_stats.movement == 0) {
            result.diagnostics.push_back(
                {
                    DiagnosticCode::invalid_stat,
                    "classes[" + std::to_string(definition.id) +
                        "].base_stats",
                    definition.id
                }
            );
        }
    }
    for (const Weapon& definition : source.weapons) {
        // A type, if this weapon claims one. Zero is legacy unclassified
        // content rather than a broken reference, on the same terms a unit
        // type's faction is optional below.
        if (definition.type_id != 0) {
            validate_reference(
                definition.type_id,
                weapon_type_ids,
                "weapons[" + std::to_string(definition.id) + "].type_id",
                result.diagnostics
            );
        }
        if (definition.minimum_range == 0 ||
            definition.maximum_range < definition.minimum_range) {
            result.diagnostics.push_back(
                {
                    DiagnosticCode::invalid_range,
                    "weapons[" + std::to_string(definition.id) + "].range",
                    definition.id
                }
            );
        }
        // Accuracy is a whole percentage and nothing else. A hundred and ten
        // is not a very accurate weapon, it is an author who meant something
        // the rules cannot express, and the roll would silently round it to
        // certainty, so it is refused here where an author can still see it.
        if (definition.accuracy > 100U) {
            result.diagnostics.push_back(
                {
                    DiagnosticCode::invalid_range,
                    "weapons[" + std::to_string(definition.id) + "].accuracy",
                    definition.id
                }
            );
        }
    }
    for (const Ability& definition : source.abilities) {
        if (definition.accuracy > 100U) {
            result.diagnostics.push_back(
                {
                    DiagnosticCode::invalid_range,
                    "abilities[" + std::to_string(definition.id) +
                        "].accuracy",
                    definition.id
                }
            );
        }
    }
    for (const Item& definition : source.items) {
        // A type, if this item claims one, on the weapon type's exact terms.
        if (definition.type_id != 0) {
            validate_reference(
                definition.type_id,
                item_type_ids,
                "items[" + std::to_string(definition.id) + "].type_id",
                result.diagnostics
            );
        }
        // Every field is either read or refused. A restoring item that gives
        // back nothing is an item authored to be wasted, and power on an item
        // that restores nothing is a number the rules would never read. The
        // ability record still carries that second shape unrefused (a
        // restoring ability may name an `accuracy` no cast ever rolls), and
        // this is the field pair where it is refused rather than repeated.
        const bool restores = definition.kind == ItemKind::restore;
        if ((restores && definition.power <= 0) ||
            (!restores && definition.power != 0)) {
            result.diagnostics.push_back(
                {
                    DiagnosticCode::invalid_range,
                    "items[" + std::to_string(definition.id) + "].power",
                    definition.id
                }
            );
        }
    }
    std::map<StableId, const UnitType*> unit_types_by_id;
    for (const UnitType& definition : source.unit_types) {
        unit_types_by_id.emplace(definition.id, &definition);
        const std::string path =
            "unit_types[" + std::to_string(definition.id) + "]";
        const auto base = classes_by_id.find(definition.class_id);
        for (std::size_t index = 0; index < core::starting_stat_count; ++index) {
            const auto& range = definition.starting_stats.ranges[index];
            const auto stat = static_cast<SpecificStat>(index);
            const auto bounds = bounds_of(stat);
            const auto value = base == classes_by_id.end() ? 0 : base_of(base->second->base_stats, stat);
            if (!range.valid() || (range.authored() && base != classes_by_id.end() &&
                (value + range.low < bounds.minimum || value + range.high > bounds.maximum))) {
                result.diagnostics.push_back({DiagnosticCode::invalid_range,
                    path + ".startingStats." + std::string(specific_stat_name(stat)), definition.id});
            }
        }
        if (definition.character_archetype > archetype_unnamed) {
            result.diagnostics.push_back({
                DiagnosticCode::invalid_range,
                path + ".character_archetype", definition.id
            });
        }
        validate_reference(
            definition.class_id,
            class_ids,
            path + ".class_id",
            result.diagnostics
        );
        if (definition.faction_id != 0) {
            validate_reference(
                definition.faction_id, faction_ids, path + ".faction_id",
                result.diagnostics
            );
        }
        validate_references(
            definition.starting_weapons,
            weapon_ids,
            path + ".starting_weapons",
            result.diagnostics
        );
        validate_references(
            definition.starting_items,
            item_ids,
            path + ".starting_items",
            result.diagnostics
        );
        validate_references(
            definition.abilities,
            ability_ids,
            path + ".abilities",
            result.diagnostics
        );
        // A growth chance is a whole percentage and nothing else, on exactly
        // the terms a weapon's accuracy is: the authored number is the rolled
        // number, so one hundred and ten is not enthusiasm, it is a rule the
        // engine cannot express, and it is refused where the author can see it.
        for (std::size_t index = 0; index < growable_stat_count; ++index) {
            if (definition.growth.chance[index] > 100U) {
                result.diagnostics.push_back(
                    {
                        DiagnosticCode::invalid_range,
                        path + ".growth_rates",
                        definition.id
                    }
                );
                break;
            }
        }
        // What this one leaves behind. The identity must resolve, exactly as
        // every other reference must: an author naming a tonic that does not
        // exist has written a drop nothing can ever be, and the compiler is
        // where that is cheapest to hear. The *encounter* deliberately does not
        // resolve it: a drop is recorded rather than handed over, so no board
        // has to register an item nobody on it carries. That is precisely why
        // the check has to happen here instead.
        if (definition.drop_item != 0) {
            validate_reference(
                definition.drop_item,
                item_ids,
                path + ".drop_item",
                result.diagnostics
            );
        }
        // And it is authored as a pair or not at all, in both directions.
        // Honouring one half would leave an author wondering why the picket
        // never drops anything; refusing says which half is missing. A chance
        // of zero never reaches here (the source reader bounds it at one)
        // because "leaves nothing" is already spelled by authoring neither.
        if ((definition.drop_item == 0) != (definition.drop_chance == 0)) {
            result.diagnostics.push_back(
                {
                    DiagnosticCode::incomplete_pair,
                    path + (definition.drop_item == 0 ? ".drop_chance"
                                                      : ".drop_item"),
                    definition.id
                }
            );
        }
        if (definition.drop_chance > 100U) {
            result.diagnostics.push_back(
                {
                    DiagnosticCode::invalid_range,
                    path + ".drop_chance",
                    definition.id
                }
            );
        }
        // Zero experience per level is a level threshold no amount of
        // experience reaches, and division by it has no answer at all.
        if (definition.experience_per_level == 0U) {
            result.diagnostics.push_back(
                {
                    DiagnosticCode::invalid_range,
                    path + ".experience_per_level",
                    definition.id
                }
            );
        }
        const auto found_class = classes_by_id.find(definition.class_id);
        // What the class permits, asked only of a class that states an
        // allowance. One that states none has unrestricted access, and reading
        // its silence as "permits nothing" would refuse every legacy project in
        // existence while claiming the author had written something they had
        // not. A class that states an *empty* allowance did write something:
        // "no weapon type". It is held to it.
        if (found_class != classes_by_id.end() &&
            found_class->second->states_allowed_weapon_types) {
            const UnitClass& unit_class = *found_class->second;
            const std::set<StableId> allowed_weapon_types(
                unit_class.allowed_weapon_types.begin(),
                unit_class.allowed_weapon_types.end()
            );
            for (StableId weapon_id : definition.starting_weapons) {
                const auto found_weapon =
                    weapon_type_by_weapon_id.find(weapon_id);
                if (found_weapon != weapon_type_by_weapon_id.end() &&
                    allowed_weapon_types.find(found_weapon->second) ==
                        allowed_weapon_types.end()) {
                    result.diagnostics.push_back(
                        {
                            DiagnosticCode::disallowed_weapon,
                            path + ".starting_weapons",
                            weapon_id
                        }
                    );
                }
            }
        }
    }
    std::map<StableId, const Map*> maps_by_id;
    // The terrain join the package carries: one entry per distinct terrain
    // identity in the whole project, so a client that holds only identities
    // can still say what each one draws as. Keyed rather than per-cell because
    // a cell's identity and its kind are resolved from the same authored name,
    // which makes the kind a property of the identity.
    std::map<StableId, std::uint8_t> terrain_kinds;
    for (const Map& definition : source.maps) {
        maps_by_id.emplace(definition.id, &definition);
        const std::uint64_t cell_count =
            static_cast<std::uint64_t>(definition.width) * definition.height;
        if (definition.width == 0 || definition.height == 0 ||
            definition.terrain.size() != cell_count) {
            result.diagnostics.push_back(
                {
                    DiagnosticCode::invalid_map,
                    "maps[" + std::to_string(definition.id) + "].terrain",
                    definition.id
                }
            );
        }
        for (std::size_t cell = 0; cell < definition.terrain.size(); ++cell) {
            // A source built in memory rather than parsed may carry no kinds
            // at all; such a project simply has no join to write.
            if (cell >= definition.terrain_kinds.size()) break;
            const std::uint8_t kind = definition.terrain_kinds[cell];
            const auto placed = terrain_kinds.emplace(
                definition.terrain[cell], kind
            );
            if (!placed.second && placed.first->second != kind) {
                // One identity drawn two ways would make the join a lie, and
                // keeping the first would make the board wrong on whichever
                // map lost. Parsing cannot produce it, because identity and
                // kind come from the same string, so it is checked rather than
                // assumed.
                result.diagnostics.push_back(
                    {
                        DiagnosticCode::invalid_map,
                        "maps[" + std::to_string(definition.id) +
                            "].terrain[" + std::to_string(cell) + "]",
                        definition.id
                    }
                );
            }
        }
        const MapSurroundings& outside = definition.surroundings;
        const std::uint64_t outer_width =
            static_cast<std::uint64_t>(definition.width) +
            2U * outside.depth;
        const std::uint64_t outer_height =
            static_cast<std::uint64_t>(definition.height) +
            2U * outside.depth;
        const std::uint64_t expected_perimeter =
            outer_width * outer_height - cell_count;
        const ResolvedSurroundingTerrain resolved_outside =
            resolve_surrounding_terrain(definition);
        const bool sound =
            outside.mode == MapSurroundingMode::none
                ? (!outside.states_colour && outside.depth == 0 &&
                   outside.terrain.empty())
            : outside.mode == MapSurroundingMode::solid
                ? (outside.states_colour && outside.depth == 0 &&
                   outside.terrain.empty())
            : outside.mode == MapSurroundingMode::automatic
                ? (!outside.states_colour && outside.depth >= 1 &&
                   outside.depth <= 8 && outside.terrain.empty())
            : outside.mode == MapSurroundingMode::manual
                ? (!outside.states_colour && outside.depth >= 1 &&
                   outside.depth <= 8 &&
                   outside.terrain.size() == expected_perimeter &&
                   outside.terrain_kinds.size() == outside.terrain.size())
            : outside.mode == MapSurroundingMode::fill ||
                    outside.mode == MapSurroundingMode::blend
                ? (!outside.states_colour && outside.depth >= 1 &&
                   outside.depth <= 8 && outside.fill_terrain != 0 &&
                   outside.terrain.empty() &&
                   resolved_outside.ids.size() == expected_perimeter &&
                   resolved_outside.kinds.size() == expected_perimeter)
                : false;
        if (!sound) {
            result.diagnostics.push_back(
                {
                    DiagnosticCode::invalid_map,
                    "maps[" + std::to_string(definition.id) +
                        "].surroundings",
                    definition.id
                }
            );
        }
        for (std::size_t cell = 0; cell < outside.terrain.size(); ++cell) {
            if (cell >= outside.terrain_kinds.size()) break;
            const std::uint8_t kind = outside.terrain_kinds[cell];
            const auto placed = terrain_kinds.emplace(
                outside.terrain[cell], kind
            );
            if (!placed.second && placed.first->second != kind) {
                result.diagnostics.push_back(
                    {
                        DiagnosticCode::invalid_map,
                        "maps[" + std::to_string(definition.id) +
                            "].surroundings.terrain[" +
                            std::to_string(cell) + "]",
                        definition.id
                    }
                );
            }
        }
        if (outside.fill_terrain != 0) {
            const auto placed = terrain_kinds.emplace(
                outside.fill_terrain, outside.fill_terrain_kind
            );
            if (!placed.second &&
                placed.first->second != outside.fill_terrain_kind) {
                result.diagnostics.push_back(
                    {
                        DiagnosticCode::invalid_map,
                        "maps[" + std::to_string(definition.id) +
                            "].surroundings.terrainId",
                        definition.id
                    }
                );
            }
        }
        const MapVisualVisibility& visibility =
            definition.visual_visibility;
        std::set<std::uint32_t> visibility_cells;
        bool visibility_sound = visibility.reveal_radius <= 8U;
        for (const std::uint32_t cell : visibility.hidden_cells) {
            if (cell >= cell_count || !visibility_cells.insert(cell).second) {
                visibility_sound = false;
                break;
            }
        }
        if (!visibility_sound) {
            result.diagnostics.push_back(
                {
                    DiagnosticCode::invalid_map,
                    "maps[" + std::to_string(definition.id) +
                        "].visual_visibility",
                    definition.id
                }
            );
        }
    }
    std::map<StableId, const Objective*> objectives_by_id;
    for (const Objective& definition : source.objectives) {
        objectives_by_id.emplace(definition.id, &definition);
    }
    std::set<StableId> event_flags;
    std::map<StableId, std::set<std::uint16_t>> reply_results;
    bool has_hidden_items = false;
    bool has_entry_areas = false;
    for (const auto& encounter : source.encounters) {
        for (const auto& placement : encounter.placements) {
            if (placement.talk_flag_id != 0) event_flags.insert(placement.talk_flag_id);
        }
    }
    for (const Encounter& definition : source.encounters) {
        const std::string path =
            "encounters[" + std::to_string(definition.id) + "]";
        if (!definition.enemy_levels.valid()) {
            result.diagnostics.push_back(
                {DiagnosticCode::invalid_placement, path + ".enemy_levels", definition.id}
            );
        }
        validate_reference(
            definition.map_id, map_ids, path + ".map_id", result.diagnostics
        );
        validate_references(
            definition.objective_ids, objective_ids,
            path + ".objective_ids", result.diagnostics
        );
        // A board has to say how it is won or lost. The runtime reads the
        // objective count before anything else and refuses a payload that
        // declares none, so emitting one would be emitting a Stage that cannot
        // be opened at all -- and the author would not find out until a console
        // reached it. `undecided_encounter` says why.
        if (definition.objective_ids.empty()) {
            result.diagnostics.push_back(
                {DiagnosticCode::undecided_encounter,
                 path + ".objective_ids",
                 definition.id}
            );
        }
        // Who this board's objectives are about. `encounter_loader` resolves an
        // objective's target against the placements of the encounter that names
        // it and refuses the whole encounter when it cannot, so a target
        // nothing places is not a battle played badly. It is a battle no
        // client can load, and the author would hear about it first from a
        // device. This compiler is the only component holding the objective
        // registry and the placements at once, which is why the check is here.
        //
        // The key matched is the placement's `source_key_id`, which is exactly
        // what the runtime matches. For a placement that fields a roster member
        // that key is the *member's*, not the tile's: the character is who the
        // objective is about, and they are the same character on every board
        // that places them.
        std::set<StableId> placement_keys;
        for (const Placement& placement : definition.placements) {
            if (!placement.enemy_levels.valid() ||
                (placement.enemy_levels.specified() &&
                 placement.side != EncounterSide::second)) {
                result.diagnostics.push_back(
                    {DiagnosticCode::invalid_placement, path + ".placements.level", placement.id}
                );
            }
            // A target must exist in every supported player configuration.
            // Conditional enemies may still speak and arrive, but making one
            // the win condition would leave the one-player form without the
            // character its objective names.
            if (placement.minimum_players == 1) {
                placement_keys.insert(placement.source_key_id);
            }
        }
        const auto found_map = maps_by_id.find(definition.map_id);
        if (definition.allied_sight_radius != 0U) {
            const bool uses_other_actions = std::any_of(definition.placements.begin(),
                definition.placements.end(), [&](const auto& placement) {
                    const auto role = unit_types_by_id.find(placement.unit_type_id);
                    return placement.talk_flag_id != 0U || placement.conversation.result_flag != 0U ||
                        placement.arrival_round != 0U || (role != unit_types_by_id.end() &&
                            (!role->second->abilities.empty() || !role->second->starting_items.empty()));
                });
            if (definition.inventory_mode != InventoryMode::legacy || definition.battle_merchant ||
                !definition.deployment.tiles.empty() || definition.deployment.capacity != 0U ||
                !definition.entry_areas.empty() ||
                !definition.hidden_items.empty() || uses_other_actions) {
                result.diagnostics.push_back(
                    {DiagnosticCode::invalid_placement, path + ".alliedSightRadius", definition.id}
                );
            }
        }
        if (definition.battle_merchant) {
            const auto& merchant = *definition.battle_merchant;
            const auto merchant_path = path + ".battleMerchant";
            if (definition.inventory_mode != InventoryMode::carried || found_map == maps_by_id.end() ||
                !core::valid_battle_merchant(merchant, found_map->second->width, found_map->second->height)) {
                result.diagnostics.push_back({DiagnosticCode::invalid_placement, merchant_path, definition.id});
            }
            validate_reference(merchant.item_id, item_ids, merchant_path + ".itemId", result.diagnostics);
            const auto occupies_merchant = [&](std::int16_t x, std::int16_t y) {
                return x == merchant.x && y == merchant.y;
            };
            const bool conflicts = std::any_of(definition.placements.begin(), definition.placements.end(),
                [&](const auto& placement) {
                    return occupies_merchant(placement.x, placement.y) || (placement.states_two_player_position &&
                        occupies_merchant(placement.two_player_x, placement.two_player_y));
                }) || std::any_of(definition.deployment.tiles.begin(), definition.deployment.tiles.end(),
                [&](const auto& tile) { return occupies_merchant(tile.x, tile.y); });
            if (conflicts) {
                result.diagnostics.push_back({DiagnosticCode::invalid_placement, merchant_path, definition.id});
            }
        }
        const auto crossings_for = [&](StableId unit_type) -> std::uint8_t {
            const auto role = unit_types_by_id.find(unit_type);
            if (role == unit_types_by_id.end()) return crossing_none;
            const auto unit_class = classes_by_id.find(role->second->class_id);
            return unit_class == classes_by_id.end() ? crossing_none : unit_class->second->crossings;
        };
        std::set<StableId> area_ids;
        std::set<StableId> gated_arrivals;
        if (!definition.entry_areas.empty()) has_entry_areas = true;
        validate_count(definition.entry_areas.size(), 32U, path + ".entryAreas", definition.id, result.diagnostics);
        for (const auto& area : definition.entry_areas) {
            const auto area_path = path + ".entryAreas";
            if (area.id == 0 || !area_ids.insert(area.id).second ||
                area.tiles.empty() || area.tiles.size() > 16U || area.arrivals.size() > 32U ||
                (area.dialogue_id == 0 && area.arrivals.empty()) ||
                std::set(area.tiles.begin(), area.tiles.end()).size() != area.tiles.size() ||
                std::any_of(area.tiles.begin(), area.tiles.end(), [&found_map, &maps_by_id](const auto& cell) {
                    return found_map == maps_by_id.end() || cell.first < 0 || cell.second < 0 ||
                        cell.first >= found_map->second->width || cell.second >= found_map->second->height;
                })) {
                result.diagnostics.push_back({DiagnosticCode::invalid_placement, area_path, area.id});
            }
            if (area.dialogue_id != 0U) {
                validate_reference(area.dialogue_id, dialogue_ids, area_path + ".dialogue", result.diagnostics);
            }
            for (const auto id : area.arrivals) {
                const auto placement = std::find_if(definition.placements.begin(), definition.placements.end(),
                    [id](const Placement& candidate) { return candidate.id == id; });
                if (placement == definition.placements.end() || placement->arrival_round != 0 ||
                    placement->member_id != 0 || placement->talk_flag_id != 0 ||
                    !gated_arrivals.insert(id).second) {
                    result.diagnostics.push_back({DiagnosticCode::invalid_arrival, area_path, id});
                }
            }
        }
        for (StableId objective_id : definition.objective_ids) {
            const auto found_objective = objectives_by_id.find(objective_id);
            if (found_objective == objectives_by_id.end()) continue;
            const ObjectiveKind kind = found_objective->second->kind;
            if (kind != ObjectiveKind::defeat_target &&
                kind != ObjectiveKind::protect_target && kind != ObjectiveKind::reach_tiles) {
                continue;
            }
            validate_reference(
                found_objective->second->target_placement_id, placement_keys,
                path + ".objective_ids.target_placement_id",
                result.diagnostics
            );
            if (kind != ObjectiveKind::reach_tiles || found_map == maps_by_id.end()) continue;
            const Objective& objective = *found_objective->second;
            const auto unit = std::find_if(definition.placements.begin(), definition.placements.end(),
                [&objective](const Placement& placement) { return placement.source_key_id == objective.target_placement_id; });
            const auto side = objective.side == ObjectiveSide::first ? EncounterSide::first : EncounterSide::second;
            const Map& map = *found_map->second;
            if (unit == definition.placements.end() || unit->side != side ||
                unit->arrival_round != 0 || gated_arrivals.count(unit->id) != 0) {
                result.diagnostics.push_back({DiagnosticCode::invalid_objective,
                    path + ".objective_ids.escort_target", objective.id});
                continue;
            }
            const auto crossings = crossings_for(unit->unit_type_id);
            if (std::any_of(objective.exit_tiles.begin(), objective.exit_tiles.end(),
                    [&map, crossings](const auto& tile) {
                        if (tile[0] >= map.width || tile[1] >= map.height) return true;
                        const auto cell = static_cast<std::size_t>(tile[1]) * map.width + tile[0];
                        if (cell >= map.terrain_kinds.size()) return false;
                        return !crossing_admits(terrain_passability(map.terrain_kinds[cell]), crossings);
                    })) {
                result.diagnostics.push_back({DiagnosticCode::invalid_objective,
                    path + ".objective_ids.exit_tiles", objective.id});
            }
        }
        // What the encounter record's own widths admit: the arrangement, each
        // patrol route inside it, and the deployment region.
        validate_count(
            definition.placements.size(), count_limit_u16, path + ".placements",
            definition.id, result.diagnostics
        );
        validate_count(
            definition.deployment.tiles.size(), count_limit_u16,
            path + ".deployment.tiles", definition.id, result.diagnostics
        );
        std::set<StableId> placement_ids;
        std::set<std::pair<std::int16_t, std::int16_t>> solo_placement_tiles;
        std::set<std::pair<std::int16_t, std::int16_t>> two_placement_tiles;
        bool has_opening_ally = false;
        bool has_opening_opponent = false;
        std::set<std::pair<std::int16_t, std::int16_t>> hidden_cells;
        if (!definition.hidden_items.empty()) has_hidden_items = true;
        validate_count(definition.hidden_items.size(), core::maximum_hidden_items, path + ".hidden_items",
                       definition.id, result.diagnostics);
        for (const auto& hidden : definition.hidden_items) {
            const bool on_map = found_map != maps_by_id.end() && hidden.x >= 0 && hidden.y >= 0 &&
                                hidden.x < found_map->second->width && hidden.y < found_map->second->height;
            if (!on_map || definition.inventory_mode != InventoryMode::carried ||
                hidden.flag == 0 || !event_flags.insert(hidden.flag).second ||
                !hidden_cells.emplace(hidden.x, hidden.y).second) {
                result.diagnostics.push_back({
                    DiagnosticCode::invalid_placement, path + ".hidden_items", hidden.flag
                });
            }
            validate_reference(hidden.item, hidden.weapon ? weapon_ids : item_ids,
                               path + ".hidden_items.item", result.diagnostics);
        }
        for (const Placement& placement : definition.placements) {
            const auto& offer = placement.conversation;
            if (!offer.questions.empty()) {
                if (!core::valid_map_conversation(offer) || placement.talk_flag_id == 0 ||
                    placement.arrival_round != 0 || !event_flags.insert(offer.result_flag).second) {
                    result.diagnostics.push_back({
                        DiagnosticCode::invalid_placement, path + ".placements.talk", placement.id
                    });
                } else {
                    auto& results = reply_results[offer.result_flag];
                    for (const auto& question : offer.questions) {
                        for (const auto& answer : question.answers) {
                            if (answer.next == 0) results.insert(answer.result);
                        }
                    }
                }
            }
            validate_count(
                placement.patrol.size(), count_limit_u16,
                path + ".placements.patrol", placement.id, result.diagnostics
            );
            validate_reference(
                placement.unit_type_id, unit_type_ids,
                path + ".placements.unit_type_id", result.diagnostics
            );
            if (placement.battle_only &&
                (placement.side != EncounterSide::first || placement.member_id != 0)) {
                result.diagnostics.push_back({
                    DiagnosticCode::invalid_placement, path + ".placements.battle_only", placement.id
                });
            }
            // A placement's name is written as a length-prefixed string like
            // every other, so it is bounded like every other: before a byte is
            // encoded, rather than by a `uint16` that wrapped.
            validate_text(
                placement.name, path + ".placements.name", placement.id,
                result.diagnostics
            );
            const bool on_board =
                found_map != maps_by_id.end() && placement.x >= 0 &&
                placement.y >= 0 &&
                placement.x < static_cast<std::int16_t>(
                                  found_map->second->width
                              ) &&
                placement.y < static_cast<std::int16_t>(
                                  found_map->second->height
                              );
            // Only the opening arrangement is judged against itself. A
            // character who comes in on the sixth round does not share the
            // board with the characters standing on it at the opening, and
            // where its tile is held when its round comes it takes the nearest
            // one it could stand on instead. So two waves may be authored onto
            // one tile, and a wave onto a tile somebody starts on.
            const bool timed_arrival = placement.arrival_round != 0;
            const bool arrives = timed_arrival || gated_arrivals.count(placement.id) != 0;
            if (!arrives) {
                has_opening_ally = has_opening_ally || placement.side == EncounterSide::first;
                has_opening_opponent = has_opening_opponent ||
                    (placement.side == EncounterSide::second && placement.minimum_players == 1);
            }
            const std::int16_t two_x = placement.states_two_player_position
                ? placement.two_player_x
                : placement.x;
            const std::int16_t two_y = placement.states_two_player_position
                ? placement.two_player_y
                : placement.y;
            const bool two_on_board =
                found_map != maps_by_id.end() && two_x >= 0 && two_y >= 0 &&
                two_x < static_cast<std::int16_t>(found_map->second->width) &&
                two_y < static_cast<std::int16_t>(found_map->second->height);
            const bool solo_tile_taken =
                !arrives && placement.minimum_players == 1 &&
                !solo_placement_tiles.emplace(placement.x, placement.y).second;
            const bool two_tile_taken =
                !arrives &&
                !two_placement_tiles.emplace(two_x, two_y).second;
            if (placement.id == 0 ||
                !placement_ids.insert(placement.id).second ||
                solo_tile_taken || two_tile_taken ||
                (found_map != maps_by_id.end() &&
                 (!on_board || !two_on_board)) ||
                (arrives && placement.states_two_player_position)) {
                result.diagnostics.push_back(
                    {
                        DiagnosticCode::invalid_placement,
                        path + ".placements",
                        placement.id
                    }
                );
                continue;
            }
            if (placement.minimum_players < 1 ||
                placement.minimum_players > 2 ||
                (placement.minimum_players > 1 &&
                 !(
                     (placement.side == EncounterSide::second &&
                      placement.member_id == 0) ||
                     (placement.side == EncounterSide::first &&
                      (placement.member_id != 0 || placement.battle_only) &&
                      placement.local_player == 2)
                 ))) {
                result.diagnostics.push_back(
                    {
                        DiagnosticCode::invalid_placement,
                        path + ".placements.minimum_players", placement.id
                    }
                );
                continue;
            }
            if (placement.local_player < 1 ||
                placement.local_player > 2 ||
                (placement.local_player > 1 &&
                 placement.side != EncounterSide::first)) {
                result.diagnostics.push_back(
                    {
                        DiagnosticCode::invalid_placement,
                        path + ".placements.local_player", placement.id
                    }
                );
                continue;
            }
            // A roster member cannot be a wave. `campaign_runtime` joins a
            // member to a placement to field them, and counts who takes the
            // field against the deployment capacity; somebody who is not on the
            // board at the opening is neither fielded nor withheld, and
            // answering that is a campaign design question rather than a rule.
            // Refused here so an author is told rather than surprised.
            // An arrival nothing could honour, and a roster member who cannot
            // be one. Both are said at the placement's own path.
            const bool half_stated =
                (placement.arrival_every == 0) !=
                (placement.arrival_times == 0);
            if ((timed_arrival &&
                 (placement.member_id != 0 || placement.arrival_round < 2 ||
                  placement.arrival_times > 64)) ||
                (!timed_arrival && (placement.arrival_every != 0 ||
                              placement.arrival_times != 0)) ||
                half_stated) {
                result.diagnostics.push_back(
                    {
                        DiagnosticCode::invalid_arrival,
                        path + ".placements",
                        placement.id
                    }
                );
                continue;
            }
            // A character may not begin standing where it could never walk.
            // Caught here, with the placement's own path, because the engine
            // can only refuse the whole encounter. It is asked of an arriving
            // character too: the tile it is authored onto is where it will try
            // to come in, and a tile it could never stand on is content the
            // author meant something else by.
            if (!on_board) continue;
            const Map& map = *found_map->second;
            const std::size_t cell =
                static_cast<std::size_t>(placement.y) * map.width +
                static_cast<std::size_t>(placement.x);
            if (cell >= map.terrain_kinds.size()) continue;
            const auto crossings = crossings_for(placement.unit_type_id);
            const std::size_t two_cell =
                static_cast<std::size_t>(two_y) * map.width +
                static_cast<std::size_t>(two_x);
            const bool base_admits = crossing_admits(
                terrain_passability(map.terrain_kinds[cell]), crossings
            );
            const bool two_admits =
                two_cell < map.terrain_kinds.size() &&
                crossing_admits(
                    terrain_passability(map.terrain_kinds[two_cell]), crossings
                );
            if (!base_admits || !two_admits) {
                result.diagnostics.push_back(
                    {
                        DiagnosticCode::invalid_placement,
                        path + ".placements",
                        placement.id
                    }
                );
            }
        }
        for (const Moment& moment : definition.moments) {
            if (moment.minimum_players < 1 || moment.minimum_players > 2) {
                result.diagnostics.push_back(
                    {
                        DiagnosticCode::invalid_range,
                        path + ".moments.minimum_players", moment.id
                    }
                );
            }
        }
        if (!has_opening_ally) {
            result.diagnostics.push_back(
                {DiagnosticCode::missing_opening_ally, path + ".placements", definition.id}
            );
        }
        if (!has_opening_opponent) {
            result.diagnostics.push_back(
                {DiagnosticCode::missing_opening_opponent, path + ".placements", definition.id}
            );
        }
        // The deployment region, checked here rather than at the map because
        // the region belongs to the battle: two encounters on one map may state
        // different regions or none. An encounter that states none has nothing
        // to check and no phase, which is every encounter written before this.
        const DeploymentZone& zone = definition.deployment;
        if (!zone.tiles.empty() || zone.id != 0 || zone.capacity != 0) {
            const std::string zone_path = path + ".deployment";
            auto refuse = [&result, &zone_path, &zone]() {
                result.diagnostics.push_back(
                    {DiagnosticCode::invalid_deployment, zone_path, zone.id}
                );
            };
            std::set<std::pair<std::int16_t, std::int16_t>> zone_tiles;
            // A deployment says at least one of the two things it can say. One
            // that says neither is an author who wrote the object and then
            // wrote nothing in it, and reading it as "no phase and no cap"
            // would silently drop the field they typed.
            bool sound = zone.id != 0 &&
                (!zone.tiles.empty() || zone.capacity != 0);
            // A cap no company could ever exceed refuses nothing, ever. The
            // board has as many roster placements as it has, and a cap at
            // or above that number is a knob that cannot turn, which is an
            // author's mistake and not a permissive setting.
            if (zone.capacity != 0) {
                std::size_t roster_placements = 0;
                for (const Placement& placement : definition.placements) {
                    if (placement.side == EncounterSide::first && !placement.battle_only) {
                        ++roster_placements;
                    }
                }
                if (static_cast<std::size_t>(zone.capacity) >=
                    roster_placements) {
                    sound = false;
                }
            }
            for (const PatrolPoint& tile : zone.tiles) {
                if (!zone_tiles.emplace(tile.x, tile.y).second) {
                    sound = false;
                    continue;
                }
                if (found_map == maps_by_id.end()) continue;
                const Map& map = *found_map->second;
                if (tile.x < 0 || tile.y < 0 ||
                    tile.x >= static_cast<std::int16_t>(map.width) ||
                    tile.y >= static_cast<std::int16_t>(map.height)) {
                    sound = false;
                }
            }
            // Everybody the region arranges must be able to stand on every one
            // of its tiles, because the phase offers each of them every tile
            // and `Encounter::apply` deliberately keeps no second copy of the
            // terrain rule. A region straddling a river is therefore refused
            // here, where the author is, rather than becoming a tile that is
            // lit for the flier and refused for the walker.
            std::uint8_t arranged_crossings = crossing_every;
            bool anybody_inside = false;
            for (const Placement& placement : definition.placements) {
                if (placement.side != EncounterSide::first) continue;
                if (zone_tiles.count({placement.x, placement.y}) == 0) continue;
                anybody_inside = true;
                std::uint8_t crossings = crossing_none;
                const auto found_unit_type =
                    unit_types_by_id.find(placement.unit_type_id);
                if (found_unit_type != unit_types_by_id.end()) {
                    const auto found_placed_class =
                        classes_by_id.find(found_unit_type->second->class_id);
                    if (found_placed_class != classes_by_id.end()) {
                        crossings = found_placed_class->second->crossings;
                    }
                }
                arranged_crossings =
                    static_cast<std::uint8_t>(arranged_crossings & crossings);
            }
            if (found_map != maps_by_id.end() && anybody_inside) {
                const Map& map = *found_map->second;
                for (const auto& tile : zone_tiles) {
                    if (tile.first < 0 || tile.second < 0 ||
                        tile.first >= static_cast<std::int16_t>(map.width) ||
                        tile.second >= static_cast<std::int16_t>(map.height)) {
                        continue;
                    }
                    const std::size_t cell =
                        static_cast<std::size_t>(tile.second) * map.width +
                        static_cast<std::size_t>(tile.first);
                    if (cell < map.terrain_kinds.size() &&
                        !crossing_admits(
                            terrain_passability(map.terrain_kinds[cell]),
                            arranged_crossings
                        )) {
                        sound = false;
                    }
                }
            }
            // A region no first-side placement stands inside is a region
            // nobody can be arranged in: the phase would open with nothing to
            // do and the author would never learn why. A deployment that
            // states only a capacity states no region, so there is nobody to
            // be inside one and nothing here to answer.
            if (!sound || (!zone.tiles.empty() && !anybody_inside)) refuse();
        }
    }
    // Who a scene says its speakers are. The join from a speaker string to a
    // cast entry was made by the source reader, which is the component holding
    // both lists; what is left here is the one check that needs the rest of
    // the project: that the unit type a scene casts is a unit type this
    // project has. Presentation only, and checked all the same: a portrait
    // resolved through a unit type nothing declares would draw a client's
    // fallback and never say why.
    for (const Dialogue& definition : source.dialogues) {
        const std::string path =
            "dialogues[" + std::to_string(definition.id) + "]";
        for (std::size_t index = 0; index < definition.cast.size(); ++index) {
            validate_reference(
                definition.cast[index].unit_type_id, unit_type_ids,
                path + ".cast[" + std::to_string(index) + "].unit_type_id",
                result.diagnostics
            );
        }
        // What the record's own widths admit. A line's words are the one text
        // in the whole package that never passes through `validate_identity`,
        // and a cast is counted in a single byte because a line names its
        // speaker in one.
        validate_count(
            definition.lines.size(), count_limit_u16, path + ".lines",
            definition.id, result.diagnostics
        );
        validate_count(
            definition.cast.size(), count_limit_u8, path + ".cast",
            definition.id, result.diagnostics
        );
        for (std::size_t index = 0; index < definition.lines.size(); ++index) {
            const std::string line_path =
                path + ".lines[" + std::to_string(index) + "]";
            validate_text(
                definition.lines[index].speaker, line_path + ".speaker",
                definition.id, result.diagnostics
            );
            validate_text(
                definition.lines[index].text, line_path + ".text",
                definition.id, result.diagnostics
            );
        }
    }
    std::map<StableId, const Encounter*> encounters_by_id;
    for (const Encounter& definition : source.encounters) {
        encounters_by_id.emplace(definition.id, &definition);
    }
    for (const Campaign& definition : source.campaigns) {
        const std::string path =
            "campaigns[" + std::to_string(definition.id) + "]";
        // What the campaign record's own widths admit: the flow, the company,
        // and what the company is granted. The specificity tail is counted out
        // of the roster, so bounding the roster bounds it too.
        validate_count(
            definition.nodes.size(), count_limit_u16, path + ".nodes",
            definition.id, result.diagnostics
        );
        validate_count(
            definition.roster.size(), count_limit_u16, path + ".roster",
            definition.id, result.diagnostics
        );
        validate_count(
            definition.grants.size(), count_limit_u16, path + ".grants",
            definition.id, result.diagnostics
        );
        // Who this campaign can ever hold, and what each of them is. Built
        // before the nodes are walked because a node's placements are checked
        // against it, and a node's recruits are part of it.
        std::map<StableId, const CampaignMember*> members_by_id;
        std::set<StableId> weapon_copy_ids;
        std::size_t founding_members = 0;
        for (const CampaignMember& member : definition.roster) {
            const std::string member_path = path + ".roster";
            if (member.id == 0 ||
                !members_by_id.emplace(member.id, &member).second) {
                result.diagnostics.push_back(
                    {DiagnosticCode::duplicate_id, member_path, member.id}
                );
                continue;
            }
            if (member.name.empty()) {
                result.diagnostics.push_back(
                    {DiagnosticCode::missing_name, member_path, member.id}
                );
            }
            // A member's name is written into the campaign record directly
            // rather than through `validate_identity`, so its width is bounded
            // here or nowhere.
            validate_text(
                member.name, member_path + ".name", member.id,
                result.diagnostics
            );
            validate_reference(
                member.unit_type_id, unit_type_ids,
                member_path + ".unit_type_id", result.diagnostics
            );
            validate_specificity(
                member, unit_types_by_id, classes_by_id, member_path,
                result.diagnostics
            );
            if (member.start.level == 0 || member.start.level > core::maximum_starting_level) {
                result.diagnostics.push_back({DiagnosticCode::invalid_range, member_path + ".startingLevel", member.id});
            }
            validate_references(member.weapon_affinities, weapon_type_ids,
                                member_path + ".weapon_affinities", result.diagnostics);
            validate_references(member.starting_weapons, weapon_ids,
                                member_path + ".starting_weapons", result.diagnostics);
            for (const auto& copy : member.starting_weapon_copies) {
                const auto copy_path = member_path + ".startingWeaponCopies";
                if (copy.copy_id == 0 || copy.copy_id == UINT64_MAX || !weapon_copy_ids.insert(copy.copy_id).second)
                    result.diagnostics.push_back({DiagnosticCode::duplicate_id, copy_path, copy.copy_id});
                validate_reference(copy.weapon_id, weapon_ids, copy_path, result.diagnostics);
            }
            if (!member.starting_weapon_copies.empty() && definition.inventory_mode != InventoryMode::carried)
                result.diagnostics.push_back({DiagnosticCode::invalid_range,
                    member_path + ".startingWeaponCopies", member.id});
            if ((!member.states_weapon_affinities && !member.weapon_affinities.empty()) ||
                (!member.states_starting_weapons && !member.starting_weapons.empty()) ||
                static_cast<std::uint8_t>(member.defeat_policy) > 3U) {
                result.diagnostics.push_back({DiagnosticCode::invalid_range,
                    member_path + ".character_rules", member.id});
            }
            const auto type = unit_types_by_id.find(member.unit_type_id);
            if (type != unit_types_by_id.end()) {
                const auto& kit = member.states_starting_weapons
                    ? member.starting_weapons : type->second->starting_weapons;
                const auto cls = classes_by_id.find(type->second->class_id);
                const bool constrained = member.states_weapon_affinities ||
                    (member.states_starting_weapons && cls != classes_by_id.end() &&
                     cls->second->states_allowed_weapon_types);
                if (constrained) {
                    const auto& allowed = member.states_weapon_affinities
                        ? member.weapon_affinities : cls->second->allowed_weapon_types;
                    for (const StableId weapon : kit) {
                        const auto family = weapon_type_by_weapon_id.find(weapon);
                        if (family != weapon_type_by_weapon_id.end() &&
                            std::find(allowed.begin(), allowed.end(), family->second) == allowed.end()) {
                            result.diagnostics.push_back({DiagnosticCode::disallowed_weapon,
                                member_path + ".starting_weapons", weapon});
                        }
                    }
                }
            }
            if (member.join_node_id == 0) ++founding_members;
        }
        validate_count(weapon_copy_ids.size(), core::maximum_weapon_copies,
                       path + ".roster.startingWeaponCopies", definition.id, result.diagnostics);
        // A campaign nobody can be founded from: no roster at all, or a roster
        // whose every member joins later. Both leave a company somebody would
        // otherwise have to invent, and inventing one is exactly what this
        // compiler declines to do.
        if (founding_members == 0) {
            result.diagnostics.push_back(
                {DiagnosticCode::empty_roster, path + ".roster", definition.id}
            );
        }
        std::set<StableId> node_ids;
        for (const CampaignNode& node : definition.nodes) {
            if (node.id == 0 || !node_ids.insert(node.id).second) {
                result.diagnostics.push_back(
                    {DiagnosticCode::duplicate_id, path + ".nodes", node.id}
                );
            }
            if (node.kind == CampaignNodeKind::encounter) {
                validate_reference(
                    node.encounter_id, encounter_ids,
                    path + ".nodes.encounter_id", result.diagnostics
                );
            }
        }
        validate_reference(
            definition.entry_node_id, node_ids, path + ".entry_node_id",
            result.diagnostics
        );
        // A member who joins along the way joins at a node this campaign
        // holds. Checked once, here, rather than once per node.
        for (const CampaignMember& member : definition.roster) {
            if (member.join_node_id == 0) continue;
            validate_reference(
                member.join_node_id, node_ids, path + ".roster.join_node_id",
                result.diagnostics
            );
        }
        // What this campaign puts in its store by authoring. Each list (the
        // founding stock and each node's grants) is its own namespace, so an
        // item granted at the abbey and again at the ford is two grants and not
        // a duplicate, while one list naming an item twice is an author
        // answering "how many" twice with two different numbers.
        //
        // An item and a weapon are counted apart, because an identity is only
        // unique within a category: an item and a weapon may share a source key
        // and therefore share a stable id, and one store holding both is not
        // holding the same thing twice.
        std::set<std::pair<StableId, StableId>> granted;
        std::set<std::pair<StableId, StableId>> granted_weapons;
        for (const CampaignItemGrant& grant : definition.grants) {
            if (definition.inventory_mode == InventoryMode::carried) {
                result.diagnostics.push_back({DiagnosticCode::invalid_range,
                    path + ".grants", definition.id});
            }
            const std::string grant_path =
                grant.join_node_id == 0 ? path + ".starting_store"
                                        : path + ".nodes.grants";
            // Naming both is naming two things in one grant, and naming
            // neither is naming none: either way there is no one thing being
            // handed over, which is what a grant is.
            const bool names_one =
                (grant.item_id == 0) != (grant.weapon_id == 0);
            const StableId subject =
                grant.grants_a_weapon() ? grant.weapon_id : grant.item_id;
            auto& seen = grant.grants_a_weapon() ? granted_weapons : granted;
            if (!names_one || grant.quantity == 0 ||
                !seen.emplace(grant.join_node_id, subject).second) {
                result.diagnostics.push_back(
                    {DiagnosticCode::invalid_grant, grant_path, subject}
                );
                continue;
            }
            if (grant.grants_a_weapon()) {
                validate_reference(
                    grant.weapon_id, weapon_ids, grant_path + ".weapon_id",
                    result.diagnostics
                );
            } else {
                validate_reference(
                    grant.item_id, item_ids, grant_path + ".item_id",
                    result.diagnostics
                );
            }
            if (grant.join_node_id != 0) {
                validate_reference(
                    grant.join_node_id, node_ids,
                    grant_path + ".join_node_id", result.diagnostics
                );
            }
        }
        for (const CampaignNode& node : definition.nodes) {
            validate_references(
                node.unconditional_targets, node_ids,
                path + ".nodes.targets", result.diagnostics
            );
            // The scenes this node presents when it is entered. Checked on
            // exactly the terms every other reference is, and for the reason
            // the dialogue cast's unit types are: a scene the project does not
            // hold is not a scene played badly, it is a scene that never plays
            // at all, and a campaign that silently skips a cutscene tells its
            // author nothing.
            validate_references(
                node.dialogue_ids, dialogue_ids, path + ".nodes.dialogue_ids",
                result.diagnostics
            );
            validate_count(
                node.conditional_targets.size(), count_limit_u16,
                path + ".nodes.transitions", node.id, result.diagnostics
            );
            // At most one conditionless fallback, which is what the runtime
            // will accept: `campaign::load_campaign` refuses a second with
            // `unsupported_flow`, because more than one would make the taken
            // edge depend on authoring order.
            if (node.unconditional_targets.size() > 1) {
                result.diagnostics.push_back(
                    {
                        DiagnosticCode::invalid_transition,
                        path + ".nodes.targets",
                        node.id
                    }
                );
            }
            // And no two conditional transitions may share a priority. The
            // lowest matching value wins independently of array order, and two
            // transitions holding one value make that untrue: the runtime
            // stable-sorts, so the winner becomes whichever was written first.
            // Nothing downstream can detect this, which is why it is refused
            // here.
            std::set<std::uint16_t> priorities;
            for (const CampaignConditionalTarget& branch :
                 node.conditional_targets) {
                if (!priorities.insert(branch.priority).second) {
                    result.diagnostics.push_back(
                        {
                            DiagnosticCode::invalid_transition,
                            path + ".nodes.transitions.priority",
                            node.id
                        }
                    );
                }
            }
            for (const CampaignConditionalTarget& branch :
                 node.conditional_targets) {
                validate_reference(
                    branch.target_id, node_ids,
                    path + ".nodes.transitions.target_id", result.diagnostics
                );
                validate_count(
                    branch.predicates.size(), count_limit_u16,
                    path + ".nodes.transitions.when", node.id,
                    result.diagnostics
                );
                for (const CampaignPredicate& predicate : branch.predicates) {
                    if (predicate.kind == CampaignPredicateKind::world_flag_equals) {
                        const auto reply = reply_results.find(predicate.subject);
                        if (reply != reply_results.end() &&
                            (predicate.value_type != 2 || predicate.value < 1 ||
                             predicate.value > 32767 ||
                             reply->second.count(static_cast<std::uint16_t>(predicate.value)) == 0)) {
                            result.diagnostics.push_back({
                                DiagnosticCode::invalid_transition, path + ".nodes.transitions.when.reply",
                                node.id
                            });
                        }
                    }
                    // A world flag names no record, so there is nothing to
                    // resolve it against: the key *is* the identity. Objective
                    // and inventory predicates name records in their own
                    // sections and are resolved against them.
                    if (predicate.kind ==
                        CampaignPredicateKind::objective_result) {
                        validate_reference(
                            predicate.subject, objective_ids,
                            path + ".nodes.transitions.when.objective_id",
                            result.diagnostics
                        );
                    } else if (predicate.kind ==
                               CampaignPredicateKind::inventory_at_least) {
                        validate_reference(
                            predicate.subject, item_ids,
                            path + ".nodes.transitions.when.item_id",
                            result.diagnostics
                        );
                        if (predicate.value < 1 ||
                            predicate.value >
                                static_cast<std::int64_t>(
                                    std::numeric_limits<std::uint32_t>::max()
                                )) {
                            result.diagnostics.push_back(
                                {
                                    DiagnosticCode::invalid_range,
                                    path + ".nodes.transitions.when.quantity",
                                    node.id
                                }
                            );
                        }
                    }
                }
            }
            if (node.kind != CampaignNodeKind::encounter) continue;
            const auto found = encounters_by_id.find(node.encounter_id);
            if (found == encounters_by_id.end()) continue;
            // First-side placements field a unique roster member or an
            // explicitly battle-only ally. The roster joins by source key.
            std::set<StableId> fielded;
            for (const Placement& placement : found->second->placements) {
                const std::string placement_path = path + ".nodes.placements";
                const auto member = members_by_id.find(placement.member_id);
                if (placement.side == EncounterSide::second) {
                    if (placement.member_id != 0) {
                        result.diagnostics.push_back(
                            {
                                DiagnosticCode::invalid_member, placement_path,
                                placement.member_id
                            }
                        );
                    }
                    continue;
                }
                if (placement.battle_only) {
                    if (members_by_id.count(placement.source_key_id) != 0) {
                        result.diagnostics.push_back({
                            DiagnosticCode::invalid_member, placement_path, placement.id
                        });
                    }
                    continue;
                }
                if (placement.member_id == 0 ||
                    member == members_by_id.end() ||
                    !fielded.insert(placement.member_id).second ||
                    member->second->unit_type_id != placement.unit_type_id) {
                    result.diagnostics.push_back(
                        {
                            DiagnosticCode::invalid_member, placement_path,
                            placement.id
                        }
                    );
                }
                if (member != members_by_id.end() && member->second->join_node_id == node.id &&
                    std::any_of(found->second->objective_ids.begin(), found->second->objective_ids.end(),
                        [&](StableId id) {
                            const auto objective = objectives_by_id.find(id);
                            return objective != objectives_by_id.end() &&
                                objective->second->target_placement_id == placement.source_key_id;
                        })) {
                    result.diagnostics.push_back({
                        DiagnosticCode::objective_target_recruited_after_battle,
                        path + ".nodes.objective_ids", placement.member_id
                    });
                }
            }
        }
    }

    // Localization is optional presentation, but once authored it must remain
    // wholly portable. Every count and string is checked against the exact
    // width the package writes, and identities are unique within their natural
    // language scope. Native callers receive the same refusal as JSON callers
    // instead of being able to make a package the source schema could not.
    if (source.source_language.empty() ||
        source.source_language.size() >
            std::numeric_limits<std::uint16_t>::max()) {
        result.diagnostics.push_back(
            {DiagnosticCode::invalid_localization, "localization.sourceLanguage", 0}
        );
    }
    if (source.translations.size() > count_limit_u16) {
        result.diagnostics.push_back(
            {DiagnosticCode::invalid_localization, "localization.languages", 0}
        );
    }
    std::set<std::string> localization_languages;
    for (const TranslationCatalog& catalog : source.translations) {
        const std::string path = "localization[" + catalog.language + "]";
        if (catalog.language.empty() ||
            catalog.language.size() >
                std::numeric_limits<std::uint16_t>::max() ||
            catalog.language == source.source_language ||
            !localization_languages.insert(catalog.language).second) {
            result.diagnostics.push_back(
                {DiagnosticCode::invalid_localization, path + ".language", 0}
            );
        }
        std::set<std::string> message_ids;
        for (const TranslationEntry& entry : catalog.entries) {
            if (entry.id.empty() || entry.source.empty() || entry.text.empty() ||
                entry.id.size() > std::numeric_limits<std::uint16_t>::max() ||
                entry.source.size() > std::numeric_limits<std::uint16_t>::max() ||
                entry.text.size() > std::numeric_limits<std::uint16_t>::max() ||
                !message_ids.insert(entry.id).second) {
                result.diagnostics.push_back(
                    {DiagnosticCode::invalid_localization,
                     path + ".entries[" + entry.id + "]", 0}
                );
            }
        }
    }

    // Inventory rules are explicit; importing an old campaign never enables them.
    for (const auto& type : source.unit_types) {
        const auto path = "unit_types[" + std::to_string(type.id) + "]";
        if (type.drop_gold > 32767U || type.drop_weapon_chance > 100U ||
            type.carry_capacity > 64U || (!type.states_carry_capacity && type.carry_capacity))
            result.diagnostics.push_back({DiagnosticCode::invalid_range,path+".inventory",type.id});
        if ((type.drop_weapon_id == 0U) != (type.drop_weapon_chance == 0U))
            result.diagnostics.push_back({DiagnosticCode::incomplete_pair,path+".drop_weapon",type.id});
        if(type.drop_weapon_id) validate_reference(type.drop_weapon_id,weapon_ids,path+".drop_weapon_id",result.diagnostics);
        if(type.states_carry_capacity && type.starting_weapons.size()+type.starting_items.size()>type.carry_capacity)
            result.diagnostics.push_back({DiagnosticCode::invalid_range,path+".carry_capacity",type.id});
    }
    for (const auto& encounter : source.encounters) {
        if (static_cast<unsigned>(encounter.inventory_mode) > 1U)
            result.diagnostics.push_back({DiagnosticCode::invalid_range, "encounters.inventory_mode", encounter.id});
        if (encounter.inventory_mode != InventoryMode::carried) {
            for (const auto& placement : encounter.placements) {
                const auto role = unit_types_by_id.find(placement.unit_type_id);
                if (role != unit_types_by_id.end() && (role->second->states_carry_capacity || role->second->drop_weapon_id))
                    result.diagnostics.push_back({DiagnosticCode::invalid_range, "encounters.inventory_mode", encounter.id});
            }
        }
    }
    for (const auto& campaign : source.campaigns) {
        const bool carried=campaign.inventory_mode==InventoryMode::carried;
        const auto path="campaigns["+std::to_string(campaign.id)+"]";
        if(static_cast<unsigned>(campaign.inventory_mode)>1U)
            result.diagnostics.push_back({DiagnosticCode::invalid_range,path+".inventory_mode",campaign.id});
        const auto check_role=[&](StableId id) {
            const auto type=unit_types_by_id.find(id);
            if(type!=unit_types_by_id.end() && !carried &&
               (type->second->states_carry_capacity || type->second->drop_weapon_id))
                result.diagnostics.push_back({DiagnosticCode::invalid_range,path+".inventory_mode",id});
        };
        for(const auto& member:campaign.roster){
            check_role(member.unit_type_id);
            if(member.carry_capacity>64U || (!member.states_carry_capacity && member.carry_capacity) ||
               (member.states_carry_capacity && !carried))
                result.diagnostics.push_back({DiagnosticCode::invalid_range,path+".roster.carry_capacity",member.id});
            const auto type=unit_types_by_id.find(member.unit_type_id);
            if(type==unit_types_by_id.end()) continue;
            const auto& role=*type->second;
            const auto& weapons=member.states_starting_weapons?member.starting_weapons:role.starting_weapons;
            const bool stated=member.states_carry_capacity || role.states_carry_capacity;
            const auto capacity=member.states_carry_capacity?member.carry_capacity:role.carry_capacity;
            if (carried && stated &&
                weapons.size() + role.starting_items.size() + member.starting_weapon_copies.size() > capacity)
                result.diagnostics.push_back({DiagnosticCode::invalid_range,path+".roster.carry_capacity",member.id});
        }
        for (const auto& node : campaign.nodes) {
            const bool present = !node.shop_offers.empty();
            const auto shop_path = path + ".nodes.shop";
            if (node.states_shop != present || (present &&
                (!carried || node.kind != CampaignNodeKind::encounter || node.shop_offers.size() > 32U)))
                result.diagnostics.push_back({DiagnosticCode::invalid_range, shop_path, node.id});
            std::set<StableId> offers;
            const auto encounter = encounters_by_id.find(node.encounter_id);
            if (encounter != encounters_by_id.end() && encounter->second->battle_merchant) {
                offers.insert(encounter->second->battle_merchant->offer_id);
            }
            for (const auto& offer : node.shop_offers) {
                if (!offer.id || !offers.insert(offer.id).second || !offer.price || offer.price > 32767U ||
                    ((offer.item_id == 0U) == (offer.weapon_id == 0U)) ||
                    (offer.states_stock ? offer.stock == 0U : offer.stock != 0U))
                    result.diagnostics.push_back({DiagnosticCode::invalid_range, shop_path, node.id});
                if (offer.item_id) validate_reference(offer.item_id, item_ids, shop_path, result.diagnostics);
                if (offer.weapon_id) validate_reference(offer.weapon_id, weapon_ids, shop_path, result.diagnostics);
            }
        }
        for(const auto& node:campaign.nodes){
            for(const auto& encounter:source.encounters){
                if(encounter.id!=node.encounter_id || node.kind!=CampaignNodeKind::encounter) continue;
                if(encounter.inventory_mode!=campaign.inventory_mode)
                    result.diagnostics.push_back({DiagnosticCode::invalid_range,path+".inventory_mode",encounter.id});
                for(const auto& placement:encounter.placements) check_role(placement.unit_type_id);
            }
        }
    }
    if (!result.diagnostics.empty()) {
        return result;
    }

    package_format::PackageSource package;
    package.game_id = source.game_id;
    package.content_revision = source.content_revision;
    package.required_engine = source.required_engine;
    package.target = source.target;
    package.required_features = source.required_features;
    if (!reply_results.empty()) {
        package.required_features |= package_format::feature_map_conversations;
    }
    if (has_hidden_items) package.required_features |= package_format::feature_hidden_items;
    if (has_entry_areas) package.required_features |= package_format::feature_entry_areas;
    if (std::any_of(source.encounters.begin(), source.encounters.end(),
                    [](const auto& encounter) { return encounter.battle_merchant.has_value(); })) {
        package.required_features |= package_format::feature_battle_merchants;
    }
    package.sections = {
        package_format::SectionSource{
            package_format::SectionType::manifest,
            1,
            0,
            package_format::section_flag_required,
            {
                package_format::RecordSource{
                    package_format::manifest_title_record_id,
                    [&source] {
                        Bytes bytes;
                        put_string(bytes, source.title);
                        return bytes;
                    }()
                }
            }
        },
        // Presentation: the choices an author made about how the game looks
        // and what its content looks like, in one optional section so that a
        // reader which does not know it skips it and a package written before
        // it existed still loads. Everything here is written resolved (a
        // faction's colour, a cell's terrain kind, a unit type's archetype),
        // so no presenter re-derives a rule. Nothing here is read by a rule.
        //
        // Three records, each addressed by an identity the format owns. They
        // are independent: a reader that knows only the first finds it by its
        // identity and is unaffected by the two beside it.
        package_format::SectionSource{
            package_format::SectionType::presentation,
            1,
            0,
            0,
            {
                package_format::RecordSource{
                    package_format::presentation_record_id,
                    [&source] {
                        Bytes bytes;
                        bytes.push_back(source.theme);
                        put_u16(
                            bytes,
                            static_cast<std::uint16_t>(source.factions.size())
                        );
                        for (std::size_t index = 0;
                             index < source.factions.size(); ++index) {
                            const Faction& faction = source.factions[index];
                            put_u64(bytes, faction.id);
                            bytes.push_back(
                                resolved_faction_colour(faction, index)
                            );
                        }
                        return bytes;
                    }()
                },
                // Terrain identity to art-library terrain kind. A cell's
                // identity is a hash of the authored name, so without this a
                // client can tell two cells apart and can draw neither.
                package_format::RecordSource{
                    package_format::presentation_terrain_record_id,
                    [&terrain_kinds] {
                        Bytes bytes;
                        put_u32(
                            bytes,
                            static_cast<std::uint32_t>(terrain_kinds.size())
                        );
                        // `std::map` walks ascending, which is the order the
                        // reader requires and the order a client searches.
                        for (const auto& entry : terrain_kinds) {
                            put_u64(bytes, entry.first);
                            bytes.push_back(entry.second);
                        }
                        return bytes;
                    }()
                },
                // Unit type identity to art-library archetype. The keyword
                // convention runs over class and unit type names, which a
                // package does carry, but running it is authoring semantics
                // and belongs here rather than in every renderer.
                package_format::RecordSource{
                    package_format::presentation_archetype_record_id,
                    [&source] {
                        std::map<StableId, std::uint8_t> archetypes;
                        for (const UnitType& unit_type : source.unit_types) {
                            archetypes.emplace(
                                unit_type.id,
                                resolved_archetype(source, unit_type)
                            );
                        }
                        Bytes bytes;
                        put_u32(
                            bytes,
                            static_cast<std::uint32_t>(archetypes.size())
                        );
                        for (const auto& entry : archetypes) {
                            put_u64(bytes, entry.first);
                            bytes.push_back(entry.second);
                        }
                        return bytes;
                    }()
                }
            }
        },
        make_section(
            package_format::SectionType::weapon_types,
            source.weapon_types,
            [source_advantage = source.weapon_advantage](const WeaponType& value) {
                Bytes bytes;
                put_string(bytes, value.name);
                // Which types this one has the advantage over, and what that
                // advantage is worth. Written only when there are any, so a
                // type with no advantage anywhere - which is every weapon type
                // authored before a game could draw a triangle - is the record
                // it always was, down to the byte.
                //
                // The two numbers are the project's and are the same on every
                // type that carries them. They are written here rather than
                // once somewhere else for the reason a campaign carries the
                // loss rule and an encounter carries its turn order: a package
                // is read one record at a time by runtimes that never see a
                // project, so a rule has to be where the thing it governs is.
                if (!value.strong_against.empty()) {
                    put_u16(
                        bytes,
                        static_cast<std::uint16_t>(value.strong_against.size())
                    );
                    for (const StableId beaten : value.strong_against) {
                        put_u64(bytes, beaten);
                    }
                    put_i16(bytes, source_advantage.damage);
                    bytes.push_back(source_advantage.accuracy);
                }
                return bytes;
            }
        ),
        make_section(
            package_format::SectionType::item_types,
            source.item_types,
            [](const ItemType& value) {
                Bytes bytes;
                put_string(bytes, value.name);
                return bytes;
            }
        ),
        make_section(
            package_format::SectionType::classes,
            source.classes,
            [](const UnitClass& value) {
                Bytes bytes;
                put_string(bytes, value.name);
                put_stats(bytes, value.base_stats);
                bytes.push_back(value.acts_after_attacking ? 1U : 0U);
                put_ids(bytes, value.allowed_weapon_types);
                // Appended after the weapon types a class may hold, so a
                // package written before classes could cross anything still
                // reads: a record that ends here is a walker.
                bytes.push_back(value.crossings);
                // And appended again, after the crossings byte, for the same
                // reason: a record that ends here is a class from a package
                // written before a blow could be dodged, and all four of these
                // are zero for it. Written in `GrowableStat` order so the one
                // list this repository keeps of them is the one list.
                put_i16(bytes, value.base_stats.skill);
                put_i16(bytes, value.base_stats.luck);
                put_i16(bytes, value.base_stats.evasion);
                put_i16(bytes, value.base_stats.magic);
                return bytes;
            }
        ),
        make_section(
            package_format::SectionType::weapons,
            source.weapons,
            [](const Weapon& value) {
                Bytes bytes;
                put_string(bytes, value.name);
                put_u64(bytes, value.type_id);
                put_i16(bytes, value.power);
                bytes.push_back(value.minimum_range);
                bytes.push_back(value.maximum_range);
                // Appended after the band, so a package written before an
                // attack could miss still reads: a record that ends here is a
                // weapon that always lands, which is exactly what it was.
                bytes.push_back(value.accuracy);
                return bytes;
            }
        ),
        make_section(
            package_format::SectionType::items,
            source.items,
            [](const Item& value) {
                Bytes bytes;
                put_string(bytes, value.name);
                put_u64(bytes, value.type_id);
                put_u16(bytes, value.stack_limit);
                // What spending it does, appended after the stack limit, so a
                // package written before an item could be spent still reads: a
                // record that ends here is an item nothing can do anything
                // with, which is exactly what it was.
                bytes.push_back(static_cast<std::uint8_t>(value.kind));
                put_i16(bytes, value.power);
                return bytes;
            }
        ),
        make_section(
            package_format::SectionType::unit_types,
            source.unit_types,
            [](const UnitType& value) {
                Bytes bytes;
                put_string(bytes, value.name);
                put_u64(bytes, value.class_id);
                put_u64(bytes, value.faction_id);
                put_ids(bytes, value.starting_weapons);
                put_ids(bytes, value.starting_items);
                put_ids(bytes, value.abilities);
                // Appended last, for the reason a weapon's accuracy was: a
                // reader that stops after the ability list still reads every
                // field it knew about, so a build older than growth decodes a
                // package written with it and sees the unit type it always saw.
                put_u16(bytes, value.experience_award);
                put_u16(bytes, value.experience_per_level);
                for (std::size_t index = 0; index < growable_stat_count;
                     ++index) {
                    bytes.push_back(value.growth.chance[index]);
                }
                // And the drop after that, for the same reason again: a record
                // that ends before these nine bytes is a unit type from a
                // package written before a defeated character left anything
                // behind, and zero is exactly what "leaves nothing" means. It
                // is written whether or not anything was authored, because the
                // convention this section already keeps is that a tail is a
                // fixed shape once it exists: a reader discriminates on the
                // block's length, not on a flag.
                put_u64(bytes, value.drop_item);
                bytes.push_back(value.drop_chance);
                return bytes;
            }
        ),
        make_section(
            package_format::SectionType::maps,
            source.maps,
            [](const Map& value) {
                Bytes bytes;
                put_string(bytes, value.name);
                put_u16(bytes, value.width);
                put_u16(bytes, value.height);
                put_u32(bytes, static_cast<std::uint32_t>(value.terrain.size()));
                for (StableId terrain : value.terrain) put_u64(bytes, terrain);
                // What each cell asks of whoever stands in it and what it
                // charges them, one byte per cell each, appended after the
                // identities in that order. A map built in memory with no kinds
                // resolved carries neither, and reads as open ground where
                // every step costs one, the same answer a package written
                // before either field gives.
                //
                // The two blocks are written together or not at all, so a
                // reader tells the three shapes apart by what is left: nothing,
                // one byte per cell, or two. A package carrying only the first
                // is one written before ground had a price, and it still means
                // what it meant.
                if (value.terrain_kinds.size() == value.terrain.size()) {
                    for (std::uint8_t kind : value.terrain_kinds) {
                        bytes.push_back(terrain_passability(kind));
                    }
                    for (std::uint8_t kind : value.terrain_kinds) {
                        bytes.push_back(terrain_movement_cost(kind));
                    }
                }
                return bytes;
            }
        ),
        [&source]() {
            package_format::SectionSource section;
            section.type = package_format::SectionType::map_surroundings;
            section.flags = 0;
            std::vector<const Map*> ordered;
            for (const Map& map : source.maps) {
                if (map.surroundings.mode != MapSurroundingMode::none) {
                    ordered.push_back(&map);
                }
            }
            std::sort(
                ordered.begin(), ordered.end(),
                [](const Map* lhs, const Map* rhs) {
                    return lhs->id < rhs->id;
                }
            );
            for (const Map* map : ordered) {
                const MapSurroundings& outside = map->surroundings;
                const ResolvedSurroundingTerrain resolved =
                    resolve_surrounding_terrain(*map);
                Bytes bytes;
                bytes.push_back(static_cast<std::uint8_t>(outside.mode));
                bytes.push_back(outside.depth);
                bytes.push_back(static_cast<std::uint8_t>(
                    (outside.colour >> 16U) & 0xffU
                ));
                bytes.push_back(static_cast<std::uint8_t>(
                    (outside.colour >> 8U) & 0xffU
                ));
                bytes.push_back(static_cast<std::uint8_t>(
                    outside.colour & 0xffU
                ));
                put_u32(
                    bytes,
                    static_cast<std::uint32_t>(resolved.ids.size())
                );
                for (StableId terrain : resolved.ids) {
                    put_u64(bytes, terrain);
                }
                section.records.push_back({map->id, std::move(bytes)});
            }
            return section;
        }(),
        [&source]() {
            package_format::SectionSource section;
            section.type = package_format::SectionType::map_visual_visibility;
            section.flags = 0;
            std::vector<const Map*> ordered;
            for (const Map& map : source.maps) {
                if (!map.visual_visibility.hidden_cells.empty()) {
                    ordered.push_back(&map);
                }
            }
            std::sort(
                ordered.begin(), ordered.end(),
                [](const Map* lhs, const Map* rhs) {
                    return lhs->id < rhs->id;
                }
            );
            for (const Map* map : ordered) {
                Bytes bytes;
                bytes.push_back(map->visual_visibility.reveal_radius);
                put_u32(
                    bytes,
                    static_cast<std::uint32_t>(
                        map->visual_visibility.hidden_cells.size()
                    )
                );
                for (const std::uint32_t cell :
                     map->visual_visibility.hidden_cells) {
                    put_u32(bytes, cell);
                }
                section.records.push_back({map->id, std::move(bytes)});
            }
            return section;
        }(),
        make_section(
            package_format::SectionType::factions,
            source.factions,
            [](const Faction& value) {
                Bytes bytes;
                put_string(bytes, value.name);
                return bytes;
            }
        ),
        make_section(
            package_format::SectionType::objectives,
            source.objectives,
            [](const Objective& value) {
                Bytes bytes;
                put_string(bytes, value.name);
                bytes.push_back(static_cast<std::uint8_t>(value.kind));
                bytes.push_back(static_cast<std::uint8_t>(value.side));
                put_u64(bytes, value.target_placement_id);
                // The count, as a tail written only for the kind that can read
                // one. Every objective of every other kind therefore writes the
                // bytes it always wrote, and a reader that stops where it
                // always stopped reads exactly the objective it always did.
                if (value.kind == ObjectiveKind::survive_rounds) {
                    put_u16(bytes, value.rounds);
                } else if (value.kind == ObjectiveKind::reach_tiles) {
                    bytes.push_back(static_cast<std::uint8_t>(value.exit_tiles.size()));
                    for (const auto& [x, y] : value.exit_tiles) {
                        put_u16(bytes, x);
                        put_u16(bytes, y);
                    }
                }
                return bytes;
            }
        ),
        make_section(
            package_format::SectionType::abilities,
            source.abilities,
            [](const Ability& value) {
                Bytes bytes;
                put_string(bytes, value.name);
                bytes.push_back(static_cast<std::uint8_t>(value.kind));
                bytes.push_back(static_cast<std::uint8_t>(value.damage_type));
                bytes.push_back(static_cast<std::uint8_t>(value.area));
                put_i16(bytes, value.power);
                bytes.push_back(value.minimum_range);
                bytes.push_back(value.maximum_range);
                bytes.push_back(value.radius);
                // Appended last, for the reason a weapon's accuracy is: an
                // ability record that ends before it always lands.
                bytes.push_back(value.accuracy);
                return bytes;
            }
        ),
        make_section(
            package_format::SectionType::dialogue,
            source.dialogues,
            [](const Dialogue& value) {
                Bytes bytes;
                put_string(bytes, value.name);
                put_u16(bytes, static_cast<std::uint16_t>(value.lines.size()));
                for (const DialogueLine& line : value.lines) {
                    put_string(bytes, line.speaker);
                    put_string(bytes, line.text);
                }
                // Two optional tails, and the shape of them is what keeps
                // every older package byte-identical.
                //
                // A scene that casts nobody writes what it wrote before a
                // cast existed: the backdrop byte, and only when it names a
                // backdrop. That is nothing at all for a scene naming
                // neither, which is every scene in every package written
                // before either field did.
                //
                // A scene that casts somebody writes the longer tail: the
                // backdrop byte unconditionally, zero for a scene naming none
                // and legal only here, then the cast, then one
                // byte per line saying which entry speaks it. The reader
                // consumes a record to its exact end and tells the three
                // cases apart by how much is left: nothing, exactly one byte,
                // or more than one. No flag, no version, no section.
                if (value.cast.empty()) {
                    if (value.backdrop != 0) bytes.push_back(value.backdrop);
                    return bytes;
                }
                bytes.push_back(value.backdrop);
                bytes.push_back(
                    static_cast<std::uint8_t>(value.cast.size())
                );
                for (const DialogueCastEntry& entry : value.cast) {
                    put_u64(bytes, entry.unit_type_id);
                }
                for (const DialogueLine& line : value.lines) {
                    bytes.push_back(line.cast_entry);
                }
                return bytes;
            }
        ),
        make_section(
            package_format::SectionType::encounters,
            source.encounters,
            [](const Encounter& value) {
                Bytes bytes;
                put_string(bytes, value.name);
                put_u64(bytes, value.map_id);
                bytes.push_back(static_cast<std::uint8_t>(value.turn_order));
                put_ids(bytes, value.objective_ids);
                put_u16(
                    bytes, static_cast<std::uint16_t>(value.placements.size())
                );
                for (const Placement& placement : value.placements) {
                    put_u64(bytes, placement.id);
                    put_u64(bytes, placement.source_key_id);
                    put_u64(bytes, placement.unit_type_id);
                    bytes.push_back(
                        static_cast<std::uint8_t>(placement.side)
                    );
                    put_i16(bytes, placement.x);
                    put_i16(bytes, placement.y);
                    bytes.push_back(
                        static_cast<std::uint8_t>(placement.behavior)
                    );
                    put_u16(
                        bytes,
                        static_cast<std::uint16_t>(placement.patrol.size())
                    );
                    for (const PatrolPoint& point : placement.patrol) {
                        put_i16(bytes, point.x);
                        put_i16(bytes, point.y);
                    }
                }
                // The deployment region, as a tail: absent from every record
                // written before troops could be arranged, and absent from
                // every encounter that authors none, so a reader that stops
                // after the placements reads exactly the encounter it always
                // did. Written only when there is a region, which is what
                // makes "no region" and "a package from before regions" the
                // same bytes and therefore the same meaning.
                //
                // The capacity is a further tail inside it, written only when
                // there is one, so an encounter that states a region and no cap
                // writes exactly the bytes it wrote before caps existed. A
                // deployment that states only a cap therefore writes a tile
                // count of zero, which is malformed on its own and is why the
                // reader decides after it has looked for the capacity.
                if (!value.deployment.tiles.empty() ||
                    value.deployment.capacity != 0) {
                    put_u64(bytes, value.deployment.id);
                    put_u16(
                        bytes,
                        static_cast<std::uint16_t>(
                            value.deployment.tiles.size()
                        )
                    );
                    for (const PatrolPoint& tile : value.deployment.tiles) {
                        put_i16(bytes, tile.x);
                        put_i16(bytes, tile.y);
                    }
                    if (value.deployment.capacity != 0) {
                        put_u16(bytes, value.deployment.capacity);
                    }
                }
                return bytes;
            }
        ),
        make_section(
            package_format::SectionType::campaigns,
            source.campaigns,
            [&source](const Campaign& value) {
                Bytes bytes;
                put_string(bytes, value.name);
                put_u64(bytes, value.entry_node_id);
                put_u16(bytes, static_cast<std::uint16_t>(value.nodes.size()));
                for (const CampaignNode& node : value.nodes) {
                    put_u64(bytes, node.id);
                    bytes.push_back(static_cast<std::uint8_t>(node.kind));
                    put_u64(bytes, node.encounter_id);
                    put_ids(bytes, node.dialogue_ids);
                    put_ids(bytes, node.unconditional_targets);
                    put_u16(
                        bytes,
                        static_cast<std::uint16_t>(
                            node.conditional_targets.size()
                        )
                    );
                    for (const CampaignConditionalTarget& branch :
                         node.conditional_targets) {
                        put_u64(bytes, branch.target_id);
                        put_u16(bytes, branch.priority);
                        bytes.push_back(
                            static_cast<std::uint8_t>(branch.combinator)
                        );
                        put_u16(
                            bytes,
                            static_cast<std::uint16_t>(
                                branch.predicates.size()
                            )
                        );
                        for (const CampaignPredicate& predicate :
                             branch.predicates) {
                            // The subject, then one byte that is either the
                            // objective's outcome or a kind above the two codes
                            // an outcome can take. A campaign whose every
                            // predicate asks about an objective therefore
                            // spends no byte on a tag at all.
                            put_u64(bytes, predicate.subject);
                            if (predicate.kind ==
                                CampaignPredicateKind::world_flag_equals) {
                                bytes.push_back(static_cast<std::uint8_t>(
                                    CampaignPredicateKind::world_flag_equals
                                ));
                                // The tail, written only for the new kind, so
                                // it costs nothing to a package that does not
                                // use it.
                                bytes.push_back(predicate.value_type);
                                put_u64(
                                    bytes,
                                    static_cast<std::uint64_t>(predicate.value)
                                );
                                continue;
                            }
                            if (predicate.kind ==
                                CampaignPredicateKind::inventory_at_least) {
                                bytes.push_back(static_cast<std::uint8_t>(
                                    CampaignPredicateKind::inventory_at_least
                                ));
                                put_u32(
                                    bytes,
                                    static_cast<std::uint32_t>(predicate.value)
                                );
                                continue;
                            }
                            bytes.push_back(
                                static_cast<std::uint8_t>(predicate.result)
                            );
                        }
                    }
                }
                // The company, after the flow because it was learned after the
                // flow: a reader that stops at the last node reads exactly the
                // campaign it always did, and one that carries on reads who
                // plays it. Founding members carry a join node of zero.
                put_u16(
                    bytes, static_cast<std::uint16_t>(value.roster.size())
                );
                for (const CampaignMember& member : value.roster) {
                    put_u64(bytes, member.id);
                    put_string(bytes, member.name);
                    put_u64(bytes, member.unit_type_id);
                    put_u64(bytes, member.join_node_id);
                }
                // What the campaign puts in its store by authoring, after the
                // company for the same reason the company came after the flow.
                // Written only when there is any, so a campaign that grants
                // nothing writes exactly the bytes it wrote before grants
                // existed. A grant carrying a join node of zero is the founding
                // stock, on the same convention a founding member carries.
                //
                // Written also when nobody grants anything but somebody is
                // written to be more than their class, because the tail after
                // this one is positional and needs this one's place held. A
                // count of zero reads back as no grants, which is the same
                // campaign either way; what it must not do is let the reader
                // mistake a specificity count for a grant count.
                std::size_t specific_members = 0;
                for (const CampaignMember& member : value.roster) {
                    if (!member.specificity.empty()) ++specific_members;
                }
                // Whether the project said anything at all about what a fall
                // costs. The two settings share one answer because they share
                // one tail: writing either means writing both bytes, and a
                // project that states neither must write neither, which is the
                // whole of the byte-identity claim below.
                //
                // Note what is *not* asked here. A project stating
                // `characterLoss: "permanent"` in so many words states the
                // value an absent rule already means, so it writes no tail and
                // compiles to the bytes it always did, the same courtesy the
                // turn order extends to a board that authors alternating.
                const bool states_a_loss_rule =
                    source.character_loss != CharacterLoss::permanent ||
                    source.invulnerable_for_testing;
                // Item grants and weapon grants are two tables, not one table
                // of tagged records. The store's table is exactly the table it
                // has always been, so every campaign that hands over no weapon
                // writes the bytes it always wrote and every golden built on
                // one still holds; weapons take a tail of their own at the end,
                // which is how each of the three tails before it was added.
                std::size_t item_grants = 0;
                std::size_t weapon_grants = 0;
                for (const CampaignItemGrant& grant : value.grants) {
                    (grant.grants_a_weapon() ? weapon_grants : item_grants)++;
                }
                if (item_grants != 0 || specific_members != 0 ||
                    states_a_loss_rule || weapon_grants != 0) {
                    put_u16(bytes, static_cast<std::uint16_t>(item_grants));
                    for (const CampaignItemGrant& grant : value.grants) {
                        if (grant.grants_a_weapon()) continue;
                        put_u64(bytes, grant.join_node_id);
                        put_u64(bytes, grant.item_id);
                        put_u32(bytes, grant.quantity);
                    }
                }
                // What the author made of individual characters, after the
                // store for the same reason the store came after the company.
                // Written only when somebody is written to be more than their
                // class, so a campaign whose members are all exactly their unit
                // types writes not one byte of this and is the campaign it
                // always was, which is what every golden depends on.
                //
                // Sparse: only the stats an author named are written, in
                // `SpecificStat` order. A stated zero never reaches here,
                // because the compiler refused it, so every delta written is a
                // delta that changes something and the decoder can read a
                // second entry for one stat as the malformed record it is.
                //
                // The founding roster and every node's recruits are one loop,
                // because they are one table: a recruit is a member of the
                // company from the moment they join.
                //
                // Written also when nobody is written to be anything but their
                // class and the project stated a loss rule, for the reason the
                // store's count is written above when nobody grants anything:
                // the tail after this one is positional and needs this one's
                // place held. A count of zero reads back as nobody authored,
                // which is the same campaign either way.
                if (specific_members != 0 || states_a_loss_rule ||
                    weapon_grants != 0) {
                    put_u16(
                        bytes, static_cast<std::uint16_t>(specific_members)
                    );
                    for (const CampaignMember& member : value.roster) {
                        const CampaignMemberSpecificity& specificity =
                            member.specificity;
                        if (specificity.empty()) continue;
                        put_u64(bytes, member.id);
                        std::uint8_t written = 0;
                        for (std::size_t index = 0;
                             index < specific_stat_count; ++index) {
                            if (specificity.stat_deltas[index] != 0) ++written;
                        }
                        bytes.push_back(written);
                        for (std::size_t index = 0;
                             index < specific_stat_count; ++index) {
                            const std::int16_t delta =
                                specificity.stat_deltas[index];
                            if (delta == 0) continue;
                            bytes.push_back(static_cast<std::uint8_t>(index));
                            put_i16(bytes, delta);
                        }
                        bytes.push_back(specificity.reach_bonus);
                    }
                }
                // What a fall costs the company, and whether the company can
                // fall at all. Two bytes, after the characters for the same
                // reason the characters came after the store.
                //
                // These are the project's words rather than the campaign's,
                // and they are written on every campaign a project holds. That
                // is not a duplication to be tidied away: a package is read one
                // campaign at a time by runtimes that never see a project, so
                // the rule has to be where the company is. The same reasoning
                // puts each encounter's resolved turn order on the encounter.
                //
                // Written only when the project stated something, so a project
                // that states neither setting produces the campaign records it
                // always produced, down to the last byte, and every golden and
                // every console expectation built on them still holds.
                if (states_a_loss_rule || weapon_grants != 0) {
                    bytes.push_back(
                        static_cast<std::uint8_t>(source.character_loss)
                    );
                    bytes.push_back(source.invulnerable_for_testing ? 1U : 0U);
                }
                // The weapons the company is handed, after the loss rule for
                // the reason the loss rule came after the characters. Written
                // only when a weapon is handed over at all, so a campaign that
                // hands over none - which is every campaign written before a
                // weapon could be handed over - writes not one byte of this.
                //
                // The record is the store's record exactly: which node, which
                // identity, how many. It needs no tag saying it names a weapon
                // because everything in this table does, which is the whole
                // reason there are two tables rather than one.
                if (weapon_grants != 0) {
                    put_u16(bytes, static_cast<std::uint16_t>(weapon_grants));
                    for (const CampaignItemGrant& grant : value.grants) {
                        if (!grant.grants_a_weapon()) continue;
                        put_u64(bytes, grant.join_node_id);
                        put_u64(bytes, grant.weapon_id);
                        put_u32(bytes, grant.quantity);
                    }
                }
                return bytes;
            }
        ),
        // Who can be talked to, per encounter. Built by hand rather than
        // through `make_section` because the record is not one definition but
        // the talkable subset of one encounter's placements.
        //
        // **A record exists only for an encounter somebody is talkable on, and
        // the section only when at least one does.** The empty-section pruning
        // below then removes it entirely, so a project where nobody authors a
        // `talk` produces a package with no directory entry for this at all,
        // which is the byte-identity claim, made total rather than argued.
        //
        // Required, deliberately. A runtime that skipped this section would
        // place the false enemy as an ordinary enemy, offer no talk, and play a
        // different game whose campaign flag never rises. A silent divergence
        // is refused rather than dropped, so a runtime that cannot read this
        // section declines the package with `unsupported_required_section`.
        [&source]() {
            package_format::SectionSource section;
            section.type = package_format::SectionType::talks;
            std::vector<const Encounter*> ordered;
            for (const Encounter& encounter : source.encounters) {
                bool any = false;
                for (const Placement& placement : encounter.placements) {
                    any = any || placement.talk_flag_id != 0;
                }
                if (any) ordered.push_back(&encounter);
            }
            std::sort(
                ordered.begin(),
                ordered.end(),
                [](const Encounter* lhs, const Encounter* rhs) {
                    return lhs->id < rhs->id;
                }
            );
            for (const Encounter* encounter : ordered) {
                Bytes bytes;
                std::uint16_t count = 0;
                for (const Placement& placement : encounter->placements) {
                    if (placement.talk_flag_id != 0) ++count;
                }
                put_u16(bytes, count);
                for (const Placement& placement : encounter->placements) {
                    if (placement.talk_flag_id == 0) continue;
                    put_u64(bytes, placement.id);
                    put_u64(bytes, placement.talk_flag_id);
                }
                section.records.push_back({encounter->id, std::move(bytes)});
            }
            return section;
        }(),
        [&source]() {
            package_format::SectionSource section;
            section.type = package_format::SectionType::map_conversations;
            for (const auto& encounter : source.encounters) {
                for (const auto& placement : encounter.placements) {
                    const auto& offer = placement.conversation;
                    if (offer.questions.empty()) continue;
                    Bytes bytes;
                    put_u64(bytes, offer.result_flag);
                    put_string(bytes, offer.key);
                    bytes.push_back(static_cast<std::uint8_t>(offer.questions.size()));
                    for (const auto& question : offer.questions) {
                        put_u16(bytes, question.id);
                        put_string(bytes, question.text);
                        bytes.push_back(static_cast<std::uint8_t>(question.answers.size()));
                        for (const auto& answer : question.answers) {
                            put_u16(bytes, answer.result);
                            put_u16(bytes, answer.next);
                            put_string(bytes, answer.text);
                        }
                    }
                    section.records.push_back({placement.id, std::move(bytes)});
                }
            }
            std::sort(section.records.begin(), section.records.end(),
                      [](const auto& lhs, const auto& rhs) { return lhs.stable_id < rhs.stable_id; });
            return section;
        }(),
        [&source]() {
            package_format::SectionSource section;
            section.type = package_format::SectionType::hidden_items;
            for (const auto& encounter : source.encounters) {
                if (encounter.hidden_items.empty()) continue;
                Bytes bytes;
                put_u16(bytes, static_cast<std::uint16_t>(encounter.hidden_items.size()));
                for (const auto& hidden : encounter.hidden_items) {
                    put_u64(bytes, hidden.flag);
                    put_u64(bytes, hidden.item);
                    put_i16(bytes, hidden.x);
                    put_i16(bytes, hidden.y);
                    bytes.push_back(static_cast<std::uint8_t>(hidden.weapon));
                    bytes.push_back(static_cast<std::uint8_t>(hidden.glint));
                }
                section.records.push_back({encounter.id, std::move(bytes)});
            }
            std::sort(section.records.begin(), section.records.end(),
                      [](const auto& lhs, const auto& rhs) { return lhs.stable_id < rhs.stable_id; });
            return section;
        }(),
        [&source]() {
            package_format::SectionSource section;
            section.type = package_format::SectionType::entry_areas;
            for (const auto& encounter : source.encounters) {
                if (encounter.entry_areas.empty()) continue;
                Bytes bytes;
                put_u16(bytes, static_cast<std::uint16_t>(encounter.entry_areas.size()));
                for (const auto& area : encounter.entry_areas) {
                    put_u64(bytes, area.id);
                    put_u64(bytes, area.dialogue_id);
                    bytes.push_back(static_cast<std::uint8_t>(area.tiles.size()));
                    for (const auto& [x, y] : area.tiles) {
                        put_i16(bytes, x);
                        put_i16(bytes, y);
                    }
                    put_ids(bytes, area.arrivals);
                }
                section.records.push_back({encounter.id, std::move(bytes)});
            }
            std::sort(section.records.begin(), section.records.end(),
                      [](const auto& lhs, const auto& rhs) { return lhs.stable_id < rhs.stable_id; });
            return section;
        }(),
        // This required section is sparse so battles without authored levels
        // keep the package they already produced.
        [&source]() {
            package_format::SectionSource section;
            section.type = package_format::SectionType::enemy_levels;
            for (const Encounter& encounter : source.encounters) {
                const auto count = std::count_if(
                    encounter.placements.begin(), encounter.placements.end(),
                    [](const Placement& placement) {
                        return placement.enemy_levels.specified();
                    }
                );
                if (!encounter.enemy_levels.specified() && count == 0) continue;
                Bytes bytes{encounter.enemy_levels.level,
                            encounter.enemy_levels.two_player_level};
                put_u16(bytes, static_cast<std::uint16_t>(count));
                for (const Placement& placement : encounter.placements) {
                    if (!placement.enemy_levels.specified()) continue;
                    put_u64(bytes, placement.id);
                    bytes.push_back(placement.enemy_levels.level);
                    bytes.push_back(placement.enemy_levels.two_player_level);
                }
                section.records.push_back({encounter.id, std::move(bytes)});
            }
            std::sort(section.records.begin(), section.records.end(),
                      [](const auto& lhs, const auto& rhs) {
                          return lhs.stable_id < rhs.stable_id;
                      });
            return section;
        }(),
        [&role_matchups, enabled = source.role_matchups_enabled]() {
            package_format::SectionSource section;
            section.type = package_format::SectionType::role_matchups;
            if (!enabled || !role_matchups.active()) return section;
            Bytes bytes;
            put_u16(bytes, static_cast<std::uint16_t>(role_matchups.damage));
            put_u16(bytes, static_cast<std::uint16_t>(role_matchups.pairs.size()));
            for (const auto& pair : role_matchups.pairs) {
                put_u64(bytes, pair.strong);
                put_u64(bytes, pair.weak);
            }
            section.records.push_back({package_format::role_matchups_record_id, std::move(bytes)});
            return section;
        }(),
        // What is said during a battle, per encounter. Built by hand and pruned
        // for the talks section's reasons, and optional where that one is
        // required: a runtime that skips this plays the same battle without the
        // words, which is a quieter game rather than a different one.
        //
        // The placement a moment is about is written as the author's own
        // placement identity, not as a unit identifier: the latter is derived
        // per encounter and is a different number every time the character
        // appears, which is the same reason a talk's flag is authored.
        [&source]() {
            package_format::SectionSource section;
            section.type = package_format::SectionType::moments;
            // Optional, and said here because the default is required: a
            // runtime that cannot read this plays the same battle in silence.
            section.flags = 0;
            std::vector<const Encounter*> ordered;
            bool carries_player_conditions = false;
            for (const Encounter& encounter : source.encounters) {
                if (!encounter.moments.empty()) ordered.push_back(&encounter);
                carries_player_conditions = carries_player_conditions ||
                    std::any_of(
                        encounter.moments.begin(), encounter.moments.end(),
                        [](const Moment& moment) {
                            return moment.minimum_players > 1;
                        }
                    );
            }
            section.schema_minor = carries_player_conditions ? 1U : 0U;
            std::sort(
                ordered.begin(),
                ordered.end(),
                [](const Encounter* lhs, const Encounter* rhs) {
                    return lhs->id < rhs->id;
                }
            );
            for (const Encounter* encounter : ordered) {
                Bytes bytes;
                put_u16(
                    bytes, static_cast<std::uint16_t>(encounter->moments.size())
                );
                for (const Moment& moment : encounter->moments) {
                    put_u64(bytes, moment.id);
                    bytes.push_back(static_cast<std::uint8_t>(moment.trigger));
                    put_u64(bytes, moment.placement_id);
                    put_u64(bytes, moment.dialogue_id);
                    if (carries_player_conditions) {
                        bytes.push_back(moment.minimum_players);
                    }
                }
                section.records.push_back({encounter->id, std::move(bytes)});
            }
            return section;
        }(),
        // When a placement comes in, per encounter. Built by hand for the
        // reason the talks section is, and pruned the same way: a record exists
        // only for an encounter something arrives on, and the section only when
        // at least one does, so a project with no waves produces a package with
        // no directory entry for this at all.
        //
        // Required, deliberately and for the talks section's exact reason. A
        // runtime that skipped it would stand every wave on the board at the
        // opening and play a different battle, and a survive map would be a
        // brawl. A silent divergence is refused rather than dropped.
        [&source]() {
            package_format::SectionSource section;
            section.type = package_format::SectionType::arrivals;
            std::vector<const Encounter*> ordered;
            for (const Encounter& encounter : source.encounters) {
                bool any = false;
                for (const Placement& placement : encounter.placements) {
                    any = any || placement.arrival_round != 0;
                }
                if (any) ordered.push_back(&encounter);
            }
            std::sort(
                ordered.begin(),
                ordered.end(),
                [](const Encounter* lhs, const Encounter* rhs) {
                    return lhs->id < rhs->id;
                }
            );
            for (const Encounter* encounter : ordered) {
                Bytes bytes;
                std::uint16_t count = 0;
                for (const Placement& placement : encounter->placements) {
                    if (placement.arrival_round != 0) ++count;
                }
                put_u16(bytes, count);
                for (const Placement& placement : encounter->placements) {
                    if (placement.arrival_round == 0) continue;
                    put_u64(bytes, placement.id);
                    put_u16(bytes, placement.arrival_round);
                    put_u16(bytes, placement.arrival_every);
                    put_u16(bytes, placement.arrival_times);
                }
                section.records.push_back({encounter->id, std::move(bytes)});
            }
            return section;
        }(),
        // Opposing placements that only join a battle for a larger local
        // party. Required when present: a reader that ignored it would field
        // every extra enemy in a one-player game. Like arrivals, the sparse
        // section is omitted entirely when nobody authors the rule, preserving
        // every older package byte for byte.
        [&source]() {
            package_format::SectionSource section;
            section.type = package_format::SectionType::placement_scaling;
            std::vector<const Encounter*> ordered;
            for (const Encounter& encounter : source.encounters) {
                const bool any = std::any_of(
                    encounter.placements.begin(), encounter.placements.end(),
                    [](const Placement& placement) {
                        return placement.minimum_players > 1;
                    }
                );
                if (any) ordered.push_back(&encounter);
            }
            std::sort(
                ordered.begin(), ordered.end(),
                [](const Encounter* lhs, const Encounter* rhs) {
                    return lhs->id < rhs->id;
                }
            );
            for (const Encounter* encounter : ordered) {
                Bytes bytes;
                std::uint16_t count = 0;
                for (const Placement& placement : encounter->placements) {
                    if (placement.minimum_players > 1) ++count;
                }
                put_u16(bytes, count);
                for (const Placement& placement : encounter->placements) {
                    if (placement.minimum_players <= 1) continue;
                    put_u64(bytes, placement.id);
                    bytes.push_back(placement.minimum_players);
                }
                section.records.push_back({encounter->id, std::move(bytes)});
            }
            return section;
        }(),
        // Allied placements assigned to the second local person. Required
        // when present: a reader that ignored it would give player one both
        // armies and silently turn co-op back into shared units. Player one is
        // the zero-cost default, so projects authored before split ownership
        // remain byte-identical.
        [&source]() {
            package_format::SectionSource section;
            section.type = package_format::SectionType::placement_players;
            std::vector<const Encounter*> ordered;
            for (const Encounter& encounter : source.encounters) {
                const bool any = std::any_of(
                    encounter.placements.begin(), encounter.placements.end(),
                    [](const Placement& placement) {
                        return placement.local_player > 1;
                    }
                );
                if (any) ordered.push_back(&encounter);
            }
            std::sort(
                ordered.begin(), ordered.end(),
                [](const Encounter* lhs, const Encounter* rhs) {
                    return lhs->id < rhs->id;
                }
            );
            for (const Encounter* encounter : ordered) {
                Bytes bytes;
                std::uint16_t count = 0;
                for (const Placement& placement : encounter->placements) {
                    if (placement.local_player > 1) ++count;
                }
                put_u16(bytes, count);
                for (const Placement& placement : encounter->placements) {
                    if (placement.local_player <= 1) continue;
                    put_u64(bytes, placement.id);
                    bytes.push_back(placement.local_player);
                }
                section.records.push_back({encounter->id, std::move(bytes)});
            }
            return section;
        }(),
        // Two-player opening coordinates, sparse beside the ordinary position
        // for the same reason ownership and scaling are sparse: projects whose
        // layouts do not change produce exactly their historical records.
        [&source]() {
            package_format::SectionSource section;
            section.type =
                package_format::SectionType::placement_two_player_positions;
            std::vector<const Encounter*> ordered;
            for (const Encounter& encounter : source.encounters) {
                const bool any = std::any_of(
                    encounter.placements.begin(), encounter.placements.end(),
                    [](const Placement& placement) {
                        return placement.states_two_player_position;
                    }
                );
                if (any) ordered.push_back(&encounter);
            }
            std::sort(
                ordered.begin(), ordered.end(),
                [](const Encounter* lhs, const Encounter* rhs) {
                    return lhs->id < rhs->id;
                }
            );
            for (const Encounter* encounter : ordered) {
                Bytes bytes;
                std::uint16_t count = 0;
                for (const Placement& placement : encounter->placements) {
                    if (placement.states_two_player_position) ++count;
                }
                put_u16(bytes, count);
                for (const Placement& placement : encounter->placements) {
                    if (!placement.states_two_player_position) continue;
                    put_u64(bytes, placement.id);
                    put_i16(bytes, placement.two_player_x);
                    put_i16(bytes, placement.two_player_y);
                }
                section.records.push_back({encounter->id, std::move(bytes)});
            }
            return section;
        }(),
        // The campaign's local-player launch policy. One record per campaign,
        // including the one-player default, so a package that carries this
        // section never asks a client to infer intent from placement data.
        // Required: ignoring it could silently seat the wrong number of people
        // and therefore field a different authored encounter.
        [&source]() {
            package_format::SectionSource section;
            section.type = package_format::SectionType::campaign_players;
            std::vector<const Campaign*> ordered;
            ordered.reserve(source.campaigns.size());
            for (const Campaign& campaign : source.campaigns) {
                ordered.push_back(&campaign);
            }
            std::sort(
                ordered.begin(), ordered.end(),
                [](const Campaign* lhs, const Campaign* rhs) {
                    return lhs->id < rhs->id;
                }
            );
            for (const Campaign* campaign : ordered) {
                Bytes bytes;
                bytes.push_back(
                    static_cast<std::uint8_t>(campaign->player_mode)
                );
                section.records.push_back({campaign->id, std::move(bytes)});
            }
            return section;
        }(),
        [&source]() {
            package_format::SectionSource section;
            section.type = package_format::SectionType::member_rules;
            for (const Campaign& campaign : source.campaigns) {
                Bytes rows;
                std::uint16_t count = 0;
                for (const CampaignMember& member : campaign.roster) {
                    const auto policy = static_cast<std::uint8_t>(member.defeat_policy);
                    const std::uint8_t flags =
                        (member.states_weapon_affinities ? 1U : 0U) |
                        (member.states_starting_weapons ? 2U : 0U) |
                        (policy != 0U ? 4U : 0U) |
                        (member.states_carry_capacity ? 8U : 0U);
                    if (flags == 0U) continue;
                    ++count;
                    put_u64(rows, member.id);
                    rows.push_back(flags);
                    if (member.states_weapon_affinities) put_ids(rows, member.weapon_affinities);
                    if (member.states_starting_weapons) put_ids(rows, member.starting_weapons);
                    if (policy != 0U) rows.push_back(policy);
                    if (member.states_carry_capacity) put_u16(rows,member.carry_capacity);
                }
                if (count == 0U) continue;
                Bytes bytes;
                put_u16(bytes, count);
                bytes.insert(bytes.end(), rows.begin(), rows.end());
                section.records.push_back({campaign.id, std::move(bytes)});
            }
            return section;
        }(),
        // Permission to replace an authored character name. The authored name
        // stays in the ordinary campaign record and remains required; this
        // optional sparse join only says which defaults a player may replace.
        // A campaign with none emits no record and a project with none emits
        // no section, preserving older package bytes and their fixed names.
        [&source]() {
            package_format::SectionSource section;
            section.type =
                package_format::SectionType::player_nameable_members;
            section.flags = 0;
            std::vector<const Campaign*> ordered;
            for (const Campaign& campaign : source.campaigns) {
                const bool any = std::any_of(
                    campaign.roster.begin(), campaign.roster.end(),
                    [](const CampaignMember& member) {
                        return member.player_nameable;
                    }
                );
                if (any) ordered.push_back(&campaign);
            }
            std::sort(
                ordered.begin(), ordered.end(),
                [](const Campaign* lhs, const Campaign* rhs) {
                    return lhs->id < rhs->id;
                }
            );
            for (const Campaign* campaign : ordered) {
                Bytes bytes;
                std::uint16_t count = 0;
                for (const CampaignMember& member : campaign->roster) {
                    if (member.player_nameable) ++count;
                }
                put_u16(bytes, count);
                for (const CampaignMember& member : campaign->roster) {
                    if (member.player_nameable) put_u64(bytes, member.id);
                }
                section.records.push_back({campaign->id, std::move(bytes)});
            }
            return section;
        }(),
        // What the author called a placement, one record each, keyed by the
        // placement's own identity, which is already namespaced by its
        // encounter, so a record needs no enclosing list and no encounter
        // beside it. The record is exactly a length-prefixed string in the
        // leading position every named section writes one in, so
        // `package_runtime::content_name` reads it with no new decoder.
        //
        // Pruned the way `talks` is: a record exists only for a placement
        // somebody named, and the section only when at least one does, so a
        // project where nobody names a placement produces a package with no
        // directory entry for this at all.
        //
        // **Optional**, where `talks` and `arrivals` are required, and the
        // difference is what a name is. A runtime that skipped a talk or a wave
        // would play a different battle; a runtime that skips this draws the
        // same battle under a derived name. Nothing here is read by a rule.
        [&source]() {
            package_format::SectionSource section;
            section.type = package_format::SectionType::placement_names;
            section.flags = 0;
            std::vector<const Placement*> named;
            for (const Encounter& encounter : source.encounters) {
                for (const Placement& placement : encounter.placements) {
                    if (!placement.name.empty()) named.push_back(&placement);
                }
            }
            std::sort(
                named.begin(),
                named.end(),
                [](const Placement* lhs, const Placement* rhs) {
                    return lhs->id < rhs->id;
                }
            );
            for (const Placement* placement : named) {
                Bytes bytes;
                put_string(bytes, placement->name);
                section.records.push_back({placement->id, std::move(bytes)});
            }
            return section;
        }()
    };

    package_format::SectionSource healing_experience;
    healing_experience.type = package_format::SectionType::healing_experience;
    for (const auto& unit : source.unit_types) {
        if (unit.healing_experience == 0) continue;
        Bytes bytes;
        put_u16(bytes, unit.healing_experience);
        healing_experience.records.push_back({unit.id, std::move(bytes)});
    }
    std::sort(healing_experience.records.begin(), healing_experience.records.end(),
              [](const auto& lhs, const auto& rhs) { return lhs.stable_id < rhs.stable_id; });
    if (!healing_experience.records.empty()) {
        package.sections.push_back(std::move(healing_experience));
    }
    package_format::SectionSource starting_ranges;
    starting_ranges.type = package_format::SectionType::starting_stat_ranges;
    for (const auto& unit : source.unit_types) {
        if (!unit.starting_stats.authored()) continue;
        Bytes bytes{static_cast<std::uint8_t>(unit.starting_stats.vary_enemies)};
        for (const auto& range : unit.starting_stats.ranges) {
            put_u16(bytes, static_cast<std::uint16_t>(range.low));
            put_u16(bytes, static_cast<std::uint16_t>(range.high));
        }
        starting_ranges.records.push_back({unit.id, std::move(bytes)});
    }
    package_format::SectionSource character_starts;
    character_starts.type = package_format::SectionType::character_starts;
    for (const auto& campaign : source.campaigns) {
        const auto count = std::count_if(campaign.roster.begin(), campaign.roster.end(),
            [](const CampaignMember& member) { return member.start.authored(); });
        if (count == 0) continue;
        Bytes bytes;
        put_u16(bytes, static_cast<std::uint16_t>(count));
        for (const auto& member : campaign.roster) {
            if (!member.start.authored()) continue;
            put_u64(bytes, member.id);
            bytes.push_back(member.start.level);
            bytes.push_back(static_cast<std::uint8_t>(member.start.fixed_stats));
        }
        character_starts.records.push_back({campaign.id, std::move(bytes)});
    }
    for (auto* section : {&starting_ranges, &character_starts}) {
        if (section->records.empty()) continue;
        std::sort(section->records.begin(), section->records.end(),
            [](const auto& lhs, const auto& rhs) { return lhs.stable_id < rhs.stable_id; });
        package.sections.push_back(std::move(*section));
    }

    if (source.allow_battle_retry) {
        package.sections.front().records.push_back({
            package_format::manifest_battle_retry_record_id, {1U}
        });
    }
    if (source.show_end_statistics) {
        package.sections.front().records.push_back({
            package_format::manifest_end_statistics_record_id, {1U}
        });
    }
    // Which of the art library's styles each character is drawn in and which
    // body it is drawn with, appended to the presentation section beside the
    // archetype join they complete: that record says which role a unit type
    // wears, and these say whose hand drew it and at what build.
    //
    // Appended here rather than written inline above, and written at all only
    // when some character names a style of its own, because the absence of the
    // record is itself the statement: *every character follows the game's
    // style*. It is the statement every project written before this field
    // existed makes. A game where nobody overrides emits no record, no
    // directory entry and no byte, so it compiles byte-identical.
    //
    // When it is written it is written whole: every unit type, resolved, in
    // the same shape the archetype record uses. A reader then needs nothing
    // but this record to answer the question, and in particular does not need
    // the project's own style, which no package has ever carried.
    if (draws_any_style_override(source) || draws_any_figure_override(source)) {
        // One join per axis, each written only if its own axis was authored,
        // and each written whole when it is. The shape is the archetype
        // record's: a count, then identities ascending with one resolved byte
        // apiece, so the reader that already walks that record walks these.
        const auto drawing_join = [&source](
            std::uint8_t (*resolve)(const GameSource&, const UnitType&) noexcept
        ) {
            std::map<StableId, std::uint8_t> chosen;
            for (const UnitType& unit_type : source.unit_types) {
                chosen.emplace(unit_type.id, resolve(source, unit_type));
            }
            Bytes bytes;
            put_u32(bytes, static_cast<std::uint32_t>(chosen.size()));
            // `std::map` walks ascending, which is the order the reader
            // requires and the order a client searches.
            for (const auto& entry : chosen) {
                put_u64(bytes, entry.first);
                bytes.push_back(entry.second);
            }
            return bytes;
        };
        for (package_format::SectionSource& section : package.sections) {
            if (section.type != package_format::SectionType::presentation) {
                continue;
            }
            if (draws_any_style_override(source)) {
                section.records.push_back(
                    package_format::RecordSource{
                        package_format::presentation_style_record_id,
                        drawing_join(resolved_character_style)
                    }
                );
            }
            if (draws_any_figure_override(source)) {
                section.records.push_back(
                    package_format::RecordSource{
                        package_format::presentation_figure_record_id,
                        drawing_join(resolved_character_figure)
                    }
                );
            }
            break;
        }
    }
    // Portable presentation defaults a player may override locally. Enabled
    // close-ups are the historical behavior, so that choice writes nothing:
    // an old package and a current package asking for the old default remain
    // identical here. A disabled authored default gets its own one-byte record
    // rather than widening the theme/faction record old readers already know;
    // those readers skip the new identity and continue using their old default.
    if (!source.battle_closeups) {
        for (package_format::SectionSource& section : package.sections) {
            if (section.type != package_format::SectionType::presentation) {
                continue;
            }
            section.records.push_back(
                package_format::RecordSource{
                    package_format::presentation_preferences_record_id,
                    {0U}
                }
            );
            break;
        }
    }
    if (!source.title_screen.is_default()) {
        for (package_format::SectionSource& section : package.sections) {
            if (section.type != package_format::SectionType::presentation) {
                continue;
            }
            Bytes bytes;
            bytes.push_back(1U);
            bytes.push_back(source.title_screen.emblem);
            bytes.push_back(source.title_screen.typography);
            bytes.push_back(source.title_screen.palette);
            bytes.push_back(source.title_screen.backdrop);
            bytes.push_back(source.title_screen.title_music);
            put_string(bytes, source.title_screen.subtitle);
            put_string(bytes, source.title_screen.credit_line);
            section.records.push_back(
                package_format::RecordSource{
                    package_format::presentation_title_screen_record_id,
                    std::move(bytes)
                }
            );
            break;
        }
    }
    // Manual translations travel with every target in one optional record.
    // A runtime that does not know the section skips it and uses the source
    // strings already present in normal content records. A runtime that does
    // know it compares each entry's source snapshot before using its text, so
    // edited copy never silently displays an obsolete translation. Drafts
    // marked fuzzy are kept in the source project and omitted here.
    {
        std::vector<const TranslationCatalog*> catalogs;
        catalogs.reserve(source.translations.size());
        for (const TranslationCatalog& catalog : source.translations) {
            catalogs.push_back(&catalog);
        }
        std::sort(
            catalogs.begin(), catalogs.end(),
            [](const TranslationCatalog* left,
               const TranslationCatalog* right) {
                return left->language < right->language;
            }
        );
        Bytes bytes;
        put_string(bytes, source.source_language);
        put_u16(bytes, static_cast<std::uint16_t>(catalogs.size()));
        for (const TranslationCatalog* catalog : catalogs) {
            put_string(bytes, catalog->language);
            std::vector<const TranslationEntry*> entries;
            entries.reserve(catalog->entries.size());
            for (const TranslationEntry& entry : catalog->entries) {
                if (!entry.fuzzy) entries.push_back(&entry);
            }
            std::sort(
                entries.begin(), entries.end(),
                [](const TranslationEntry* left,
                   const TranslationEntry* right) {
                    return left->id < right->id;
                }
            );
            put_u32(bytes, static_cast<std::uint32_t>(entries.size()));
            for (const TranslationEntry* entry : entries) {
                put_string(bytes, entry->id);
                put_string(bytes, entry->source);
                put_string(bytes, entry->text);
            }
        }
        package.sections.push_back(
            package_format::SectionSource{
                package_format::SectionType::localizations,
                1,
                0,
                0,
                {package_format::RecordSource{
                    package_format::localization_record_id, std::move(bytes)
                }}
            }
        );
    }
    // Sparse required records preserve all old bytes when these rules are absent.
    {
        package_format::SectionSource rules;
        rules.type=package_format::SectionType::unit_loot;
        const bool any_carried=std::any_of(source.encounters.begin(),source.encounters.end(),[](const auto& encounter){
            return encounter.inventory_mode==InventoryMode::carried;
        });
        for(const auto& role:source.unit_types){
            const auto cls=classes_by_id.find(role.class_id);
            const bool permitted=any_carried && cls!=classes_by_id.end() && cls->second->states_allowed_weapon_types;
            if(!role.states_carry_capacity && !role.drop_gold && !role.drop_weapon_id && !permitted) continue;
            Bytes bytes;
            bytes.push_back(static_cast<std::uint8_t>((role.states_carry_capacity?1U:0U)|(permitted?2U:0U)));
            put_u16(bytes,role.carry_capacity);put_u16(bytes,role.drop_gold);
            bytes.push_back(role.drop_weapon_chance);put_u64(bytes,role.drop_weapon_id);
            put_ids(bytes,permitted?cls->second->allowed_weapon_types:std::vector<StableId>{});
            rules.records.push_back({role.id,std::move(bytes)});
        }
        if(!rules.records.empty()) package.sections.push_back(std::move(rules));
        if(std::any_of(source.unit_types.begin(),source.unit_types.end(),[](const auto& type){return type.drop_gold!=0;}) ||
           std::any_of(source.campaigns.begin(),source.campaigns.end(),[](const auto& campaign){
               return std::any_of(campaign.nodes.begin(),campaign.nodes.end(),[](const auto& node){return !node.shop_offers.empty();});
           })){
            package_format::SectionSource currencies;
            currencies.type=package_format::SectionType::currencies;
            Bytes name;put_string(name,"Gold");
            currencies.records.push_back({core::gold_currency_id,std::move(name)});
            package.sections.push_back(std::move(currencies));
        }
        package_format::SectionSource campaigns;
        campaigns.type=package_format::SectionType::campaign_inventory;
        for(const auto& campaign:source.campaigns)
            if(campaign.inventory_mode==InventoryMode::carried) campaigns.records.push_back({campaign.id,{1U}});
        if(!campaigns.records.empty()) package.sections.push_back(std::move(campaigns));
        package_format::SectionSource encounters;
        encounters.type=package_format::SectionType::encounter_inventory;
        for(const auto& encounter:source.encounters)
            if(encounter.inventory_mode==InventoryMode::carried) encounters.records.push_back({encounter.id,{1U}});
        if(!encounters.records.empty()) package.sections.push_back(std::move(encounters));
    }
    {
        package_format::SectionSource shops;
        shops.type = package_format::SectionType::campaign_shops;
        for (const auto& campaign : source.campaigns) {
            const auto count = std::count_if(campaign.nodes.begin(), campaign.nodes.end(),
                [](const auto& node) { return !node.shop_offers.empty(); });
            if (!count) continue;
            Bytes bytes;
            put_u16(bytes, static_cast<std::uint16_t>(count));
            for (const auto& node : campaign.nodes) {
                if (node.shop_offers.empty()) continue;
                put_u64(bytes, node.id);
                put_u16(bytes, static_cast<std::uint16_t>(node.shop_offers.size()));
                for (const auto& offer : node.shop_offers) {
                    put_u64(bytes, offer.id);
                    put_u32(bytes, static_cast<std::uint32_t>(offer.weapon_id ? core::ContentCategory::weapon : core::ContentCategory::item));
                    put_u64(bytes, offer.weapon_id ? offer.weapon_id : offer.item_id);
                    put_u16(bytes, offer.price);
                    put_u16(bytes, offer.states_stock ? offer.stock : 0U);
                }
            }
            shops.records.push_back({campaign.id, std::move(bytes)});
        }
        if (!shops.records.empty()) package.sections.push_back(std::move(shops));
    }
    {
        package_format::SectionSource merchants;
        merchants.type = package_format::SectionType::battle_merchants;
        merchants.flags = package_format::section_flag_required;
        for (const auto& encounter : source.encounters) {
            if (!encounter.battle_merchant) continue;
            const auto& merchant = *encounter.battle_merchant;
            Bytes bytes;
            put_u64(bytes, merchant.offer_id);
            put_u64(bytes, merchant.item_id);
            put_i16(bytes, merchant.x);
            put_i16(bytes, merchant.y);
            put_u16(bytes, merchant.price);
            put_u16(bytes, merchant.stock);
            merchants.records.push_back({encounter.id, std::move(bytes)});
        }
        if (!merchants.records.empty()) package.sections.push_back(std::move(merchants));
    }
    {
        package_format::SectionSource sight;
        sight.type = package_format::SectionType::allied_sight;
        sight.flags = package_format::section_flag_required;
        for (const auto& encounter : source.encounters) {
            if (encounter.allied_sight_radius != 0U)
                sight.records.push_back({encounter.id, Bytes{encounter.allied_sight_radius}});
        }
        if (!sight.records.empty()) {
            package.required_features |= package_format::feature_allied_sight;
            package.sections.push_back(std::move(sight));
        }
    }
    {
        package_format::SectionSource condition;
        condition.type = package_format::SectionType::weapon_condition;
        condition.flags = package_format::section_flag_required;
        for (const auto& campaign : source.campaigns) {
            Bytes rows;
            std::uint16_t count{};
            for (const auto& member : campaign.roster) {
                for (const auto& copy : member.starting_weapon_copies) {
                    ++count;
                    put_u64(rows, member.id);
                    put_u64(rows, copy.copy_id);
                    put_u64(rows, copy.weapon_id);
                    put_u16(rows, copy.uses);
                }
            }
            if (count == 0) continue;
            Bytes bytes;
            put_u16(bytes, count);
            bytes.insert(bytes.end(), rows.begin(), rows.end());
            condition.records.push_back({campaign.id, std::move(bytes)});
        }
        if (!condition.records.empty()) {
            package.required_features |= package_format::feature_weapon_condition;
            package.sections.push_back(std::move(condition));
        }
    }
    package.sections.erase(
        std::remove_if(
            package.sections.begin() + 1,
            package.sections.end(),
            [](const package_format::SectionSource& section) {
                return section.records.empty();
            }
        ),
        package.sections.end()
    );
    result.package = package_format::write_mock_package(package);
    return result;
}

}  // namespace grandleon::game_content
