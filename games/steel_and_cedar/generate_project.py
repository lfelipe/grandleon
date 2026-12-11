#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Generate the Steel and Cedar cross-platform demo campaign."""

from __future__ import annotations

import json
from pathlib import Path


WATCH_ROUNDS = 12

TERRAIN_CODES = {
    "F": "forest", "A": "farmland", "R": "road", "G": "grass",
    "H": "hills", "W": "water", "B": "bridge", "C": "bamboo",
    "P": "paved", "U": "ruins", "M": "mountain",
    # Keeping "mountain" in each landmark identity makes all four cells
    # impassable on every target, including a renderer that has no landmark art.
    "T": "mountain_ancient_grove", "V": "mountain_village_house",
    "c": "mountain_abandoned_cart", "w": "mountain_village_well",
    "t": "mountain_watchtower", "g": "mountain_walled_garden",
    "l": "mountain_town_wall",
    # The final keep is terrain, not a non-interactive decoration. Its walls
    # stay blocked while the doors, chamber and dais retain paved movement.
    "K": "mountain_castle_wall", "D": "paved_castle_door",
    "I": "paved_castle_floor", "Q": "paved_castle_dais",
    # These campaign landmarks retain the movement kind named by their prefix.
    # Godot can therefore select exact close-view scenery without changing one
    # tactical cost or blocking a previously walkable cell.
    "X": "farmland_orchard_tree", "Y": "forest_orchard_tree",
    "Z": "paved_orchard_bell", "O": "ruins_watch_ruin",
    "S": "paved_signal_beacon", "E": "road_signal_beacon",
}

# The opening is intentionally one screen. Every later board is larger than a
# console viewport, so its routes, threats and co-op partners cannot all be
# watched without scrolling.
MAP_ROWS = {
    "bell_orchard": (
        "YXXRGYYH", "GRXRGGRH", "YRZZRGRY",
        "YRGRPPRY", "GRGRXRGH", "YXXRGYYH",
    ),
    "orchard_storehouse": (
        "FYXRRRGGU",
        "GARRRPPGU",
        "RXlPPPlGR",
        "RRRPPPlGG",
        "YGlRRRGAF",
        "YXXRGGAFF",
    ),
    "courier_ford": (
        "TTFGRWFFFH",
        "TTRRRBERRG",
        "FFGFRWGRGF",
        "HGGRRWHHGR",
        "GGRGFWGRRG",
        "GRRRRBERFG",
        "FFHGRWFFFH",
    ),
    "cedar_deepwood": (),
    "cedar_watch": (),
    "gate_village": (),
    "twin_gate": (),
}


def village_rows() -> tuple[str, ...]:
    """Homes face streets; the market and loading yard lead to the east gate."""
    cells = [["G"] * 18 for _ in range(12)]
    def area(x: int, y: int, width: int, height: int, code: str) -> None:
        for row in range(y, y + height):
            for column in range(x, x + width):
                cells[row][column] = code
    # Fields lie outside the settlement, rather than between every house.
    area(0, 0, 2, 3, "F")
    area(2, 0, 12, 1, "A")
    area(0, 5, 2, 3, "A")
    area(3, 11, 11, 1, "A")
    # A main street, a quieter southern lane, and a connecting western alley.
    area(0, 3, 17, 1, "R")
    area(0, 10, 16, 1, "R")
    area(2, 3, 1, 8, "R")
    area(9, 7, 1, 5, "R")
    area(6, 4, 7, 4, "P") # Market square, with room around the well.
    area(13, 4, 3, 4, "P") # Loading yard beside the gate.
    area(17, 0, 1, 12, "P") # The road continues towards the keep.
    for x, y in [(3, 1), (7, 2), (11, 1), (3, 8), (7, 9), (11, 8)]:
        area(x, y, 2, 2, "V")
    # The rear lane bends behind the recessed middle cottage.
    area(6, 11, 4, 1, "R")
    area(8, 5, 2, 2, "w")
    area(5, 8, 2, 2, "g") # Adjoins the southern cottages.
    area(13, 5, 2, 2, "c") # Leaves a clear route to the gate.
    for y in [0, 1, 2, 3, 4, 8, 9, 10, 11]:
        area(16, y, 1, 1, "l")
    area(14, 1, 2, 2, "t") # Joins the east wall, guarding the main street.
    for y in [5, 6, 7]:
        area(15, y, 3, 1, "P")
    return tuple("".join(row) for row in cells)


def woodland_rows() -> tuple[str, ...]:
    """Two clearings join around old groves beside a continuous brook."""
    cells = [["F"] * 14 for _ in range(9)]
    def area(x, y, width, height, code):
        for row in range(y, y + height):
            for column in range(x, x + width): cells[row][column] = code
    area(1, 1, 5, 3, "G")
    area(2, 5, 7, 3, "G")
    area(8, 1, 4, 4, "G")
    area(8, 7, 4, 1, "G")
    for y in range(9):
        cells[y][12] = "W"
    # One-cell brook with a wooded far bank, crossed by three short bridges.
    # Keeping water off the map edge prevents automatic surroundings from
    # turning the brook into a broad lake beyond the tactical area.
    for y in (2, 4, 6):
        cells[y][12] = "B"
        cells[y][13] = "R"
    for x, y in [(0, 2), (1, 2), (1, 1), (2, 1), (3, 1), (4, 1), (5, 1),
                 (5, 2), (5, 3), (5, 4), (6, 4), (7, 4), (8, 4), (9, 4),
                 (10, 4), (10, 3), (11, 3), (11, 2),
                 (1, 7), (2, 7), (3, 7), (4, 7), (5, 7), (6, 7), (7, 7),
                 (8, 7), (9, 7), (10, 7), (11, 7), (11, 6), (8, 6), (8, 5)]:
        cells[y][x] = "R"
    area(6, 2, 2, 2, "T")
    area(9, 5, 2, 2, "T")
    return tuple("".join(row) for row in cells)


def watch_rows() -> tuple[str, ...]:
    """A single ruined court, four approaches and a ridge behind it."""
    cells = [["G"] * 16 for _ in range(12)]
    for y in range(12):
        for x in range(16):
            if y < 2 or y > 9: cells[y][x] = "H"
            if (x < 3 or x > 12) and (y < 3 or y > 8): cells[y][x] = "F"
            if 5 <= x <= 10 and 3 <= y <= 8: cells[y][x] = "P"
            if (3 <= y <= 8 and x in (2, 3, 12, 13)) or (x in (7, 8) and (y < 3 or y > 8)):
                cells[y][x] = "R"
    for x in range(5): cells[5][x] = "R"
    for x in range(11, 16): cells[6][x] = "R"
    for x, y in [(6,3),(7,3),(8,3),(5,4),(9,4),(5,7),(9,7),(6,8),(7,8),(8,8)]: cells[y][x] = "O"
    for x, y, code in [(8,0,"E"),(7,1,"S"),(2,3,"E"),(13,8,"E"),(8,10,"S"),(7,11,"E")]: cells[y][x] = code
    return tuple("".join(row) for row in cells)


def keep_rows() -> tuple[str, ...]:
    """An upper ward, loading court and connected walls below the keep."""
    cells = [["G"] * 20 for _ in range(14)]
    def area(x, y, width, height, code):
        for row in range(y, y + height):
            for column in range(x, x + width): cells[row][column] = code
    area(0, 0, 20, 2, "H")
    area(0, 12, 20, 2, "H")
    area(18, 0, 2, 14, "H")
    area(17, 0, 3, 3, "M")
    area(0, 2, 2, 10, "F")
    area(4, 3, 9, 8, "P")
    area(2, 4, 2, 2, "R")
    area(2, 9, 2, 2, "R")
    area(8, 2, 5, 1, "R")
    area(9, 0, 2, 3, "R")
    area(9, 11, 2, 3, "R")
    area(12, 3, 1, 8, "R")
    # A collapsed barracks foundation offers cover in the otherwise exposed
    # ward. Keep it one recognisable footprint, not scattered rubble tiles.
    area(6, 6, 3, 2, "U")
    area(6, 1, 2, 2, "c") # Loading bay beside the upper service road.
    area(9, 4, 2, 2, "t")
    # Fortify the upper flank and connect it to the keep, while leaving both
    # companies a broad, direct approach to its two door cells.
    for x, y in [(11,4),(12,4),(11,5)]: cells[y][x] = "l"
    # The existing six-by-six hidden-room footprint and entry stay intact.
    area(13, 4, 6, 6, "K")
    area(14, 5, 4, 4, "I")
    area(13, 6, 1, 2, "D")
    area(17, 6, 1, 2, "Q")
    return tuple("".join(row) for row in cells)


MAP_ROWS["cedar_deepwood"] = woodland_rows()
MAP_ROWS["cedar_watch"] = watch_rows()
MAP_ROWS["twin_gate"] = keep_rows()


MAP_ROWS["gate_village"] = village_rows()


def stat_block(health: int, movement: int, strength: int, defense: int,
               resistance: int, skill: int, speed: int, magic: int = 0) -> dict:
    stats = {
        "health": health, "movement": movement, "strength": strength,
        "defense": defense, "resistance": resistance, "skill": skill,
        "luck": 2, "evasion": 2, "actionPoints": 2, "speed": speed,
    }
    if magic:
        stats["magic"] = magic
    return stats


def class_record(key: str, name: str, weapon: str, stats: dict) -> dict:
    return {
        "id": key, "name": name, "baseStats": stats,
        "allowedWeaponTypeIds": [weapon],
    }


def unit(key: str, name: str, unit_class: str, faction: str, weapon: str,
         style: str, figure: str, abilities: tuple[str, ...] = (),
         experience: int = 0, notes: str = "") -> dict:
    value = {
        "id": key, "name": name, "classId": unit_class,
        "factionId": faction, "startingWeaponIds": [weapon],
        "characterStyleId": style, "characterFigureId": figure,
        "carryCapacity": 5,
    }
    if abilities:
        value["abilityIds"] = list(abilities)
    if notes:
        value["notes"] = notes
    if faction == "concord":
        value["experiencePerLevel"] = 80
        value["startingItemIds"] = ["field_tonic"]
    else:
        value["experienceAward"] = experience
        value["dropGold"] = 2
    return value


def map_record(key: str, name: str) -> dict:
    rows = MAP_ROWS[key]
    width, height = len(rows[0]), len(rows)
    assert all(len(row) == width for row in rows)
    terrain = [TERRAIN_CODES[cell] for row in rows for cell in row]
    assert len(set(terrain)) >= 5
    result = {
        "id": key, "name": name, "width": width, "height": height,
        "terrain": terrain, "surroundings": {"mode": "automatic", "depth": 5},
    }
    if key == "twin_gate":
        # The room remains ordinary authoritative terrain. This record only
        # asks every player to cover its walkable door/floor/dais cells until
        # a friendly unit enters, then reveal nearby cells for presentation.
        hidden = [
            {"x": index % width, "y": index // width}
            for index, value in enumerate(terrain)
            if value in {
                "paved_castle_door", "paved_castle_floor",
                "paved_castle_dais",
            }
        ]
        assert len(hidden) == 18
        result["visualVisibility"] = {
            "revealRadius": 8,
            "hiddenCells": hidden,
        }
    return result


def placement(key: str, unit_type: str, side: str, x: int, y: int,
              *, member: str = "", player: int = 1, behavior: str = "",
              coop: bool = False, arrival: dict | None = None,
              name: str = "", two_position: tuple[int, int] | None = None) -> dict:
    value = {
        "id": key, "unitTypeId": unit_type, "side": side, "x": x, "y": y,
    }
    if member:
        value["memberId"] = member
    if player == 2:
        value["player"] = 2
    if behavior:
        value["behavior"] = behavior
    if coop:
        value["minimumPlayers"] = 2
    if arrival:
        value["arrival"] = arrival
    if name:
        value["name"] = name
    if two_position:
        value["twoPlayerPosition"] = {"x": two_position[0], "y": two_position[1]}
    return value


def wave(prefix: str, unit_type: str, x: int, y: int,
         rounds: tuple[int, ...], *, coop: bool = False,
         behavior: str = "pursue") -> list[dict]:
    """Author individually controlled arrivals instead of inert wave copies.

    Recurring placement copies deliberately have no separate policy binding in
    the portable runtime. That is useful for stationary formations, but Cedar
    Watch needs every announced arrival to keep its own hold-or-advance order.
    Each entry is therefore explicit, visible in the editor, and independently
    testable.
    """
    return [
        placement(
            f"{prefix}_{round_number}", unit_type, "second", x, y,
            behavior=behavior, coop=coop, arrival={"round": round_number},
        )
        for round_number in rounds
    ]


def dialogue(key: str, name: str, lines: tuple[tuple[str, str], ...],
             cast: dict[str, str], background: str = "") -> dict:
    speakers = {speaker for speaker, _text in lines}
    value = {
        "id": key, "name": name,
        "cast": [{"speaker": speaker, "unitTypeId": unit_type}
                 for speaker, unit_type in cast.items() if speaker in speakers],
        "lines": [{"speaker": speaker, "text": text} for speaker, text in lines],
    }
    if background:
        value["backgroundId"] = background
    return value


def outcome_transitions(stage: str, objective: str, target: str,
                        *, compound: tuple[str, ...] = ()) -> list[dict]:
    if compound:
        won = {
            "kind": "all",
            "conditions": [
                {"kind": "objectiveResult", "objectiveId": item, "result": "victory"}
                for item in compound
            ],
        }
    else:
        won = {"kind": "objectiveResult", "objectiveId": objective, "result": "victory"}
    return [
        {"id": f"{stage}_won", "targetNodeId": target, "priority": 0, "when": won},
        {
            "id": f"{stage}_lost", "targetNodeId": "campaign_defeat", "priority": 1,
            "when": {"kind": "objectiveResult", "objectiveId": objective, "result": "defeat"},
        },
    ]


def detour_on_win(stage: str, main_target: str, detour: str,
                  flag: str, value: bool | int) -> list[dict]:
    routes = outcome_transitions(stage, "defeat_all", main_target)
    for route in routes:
        route["priority"] += 1
    return [{
        "id": f"{stage}_detour", "targetNodeId": detour, "priority": 0,
        "when": {"kind": "all", "conditions": [
            routes[0]["when"], {"kind": "worldFlagEquals", "flagId": flag, "value": value},
        ]},
    }, *routes]


def story_node(key: str, name: str, scene: str, target: str) -> dict:
    return {
        "id": key, "name": name, "kind": "story", "dialogueIds": [scene],
        "transitions": [{"id": f"{key}_next", "targetNodeId": target, "priority": 0}],
    }


def build_project() -> dict:
    classes = [
        class_record("knight", "Knight", "blade", stat_block(15, 4, 5, 4, 2, 5, 4)),
        # The four protagonists are a campaign company, not disposable copies
        # of the rank-and-file classes they fight. Their modest durability and
        # movement edge lets a small 1P/2P roster survive several encounters
        # without making ordinary enemies irrelevant.
        class_record("field_commander", "Commander", "blade", stat_block(24, 5, 7, 6, 5, 8, 6)),
        class_record("archer", "Archer", "bow", stat_block(11, 4, 4, 2, 2, 8, 7)),
        class_record("vanguard_archer", "Archer", "bow", stat_block(17, 5, 6, 4, 4, 10, 8)),
        class_record("healer", "Healer", "focus", stat_block(18, 5, 3, 4, 8, 7, 6, 8)),
        class_record("rogue", "Rogue", "blade", stat_block(11, 5, 4, 2, 2, 8, 8)),
        class_record("vanguard_rogue", "Rogue", "blade", stat_block(18, 6, 7, 4, 4, 10, 9)),
        class_record("mage", "Mage", "focus", stat_block(11, 4, 2, 2, 5, 6, 6, 6)),
        class_record("castellan", "Commander", "blade", stat_block(22, 4, 6, 5, 3, 6, 5)),
        class_record("warlord", "Commander", "blade", stat_block(27, 4, 7, 6, 5, 7, 6, 5)),
    ]
    unit_types = [
        unit(
            "rowan_vale", "Commander Rowan Vale", "field_commander",
            "concord", "concord_blade", "medieval", "first",
            notes="ALLIED COMMANDER: persistent protect target and visual anchor for the shared commander treatment.",
        ),
        unit("akari_mori", "Akari Mori", "vanguard_archer", "concord", "cedar_officer_bow", "sengoku", "second"),
        unit("tomas_reed", "Tomas Reed", "healer", "concord", "pilgrim_focus", "medieval", "second", ("field_mend",)),
        unit("ren_sato", "Ren Sato", "vanguard_rogue", "concord", "cedar_scout_blade", "sengoku", "first"),
        unit("red_retainer", "Red Retainer", "knight", "war_host", "war_spear", "sengoku", "first", experience=45),
        unit("march_sword", "March Sword", "knight", "war_host", "march_blade", "medieval", "second", experience=45),
        unit("cedar_archer", "Cedar Archer", "archer", "war_host", "cedar_bow", "sengoku", "second", experience=40),
        unit("march_archer", "March Archer", "archer", "war_host", "march_bow", "medieval", "first", experience=40),
        unit("gate_mystic", "Gate Mystic", "mage", "war_host", "war_focus", "sengoku", "second", ("wind_lance",), 60),
        unit("court_knife", "Court Knife", "rogue", "war_host", "scout_blade", "medieval", "first", experience=50),
        unit("castellan_vere_unit", "Castellan Vere", "castellan", "war_host", "war_spear", "medieval", "second", experience=120),
        unit(
            "lord_masatora_unit", "Lord Masatora", "warlord", "war_host",
            "gate_glaive", "sengoku", "first", ("gatefall",), 300,
            notes="FINAL BOSS COMMANDER: named visual anchor for the shared boss treatment.",
        ),
    ]
    by_id = {role["id"]: role for role in unit_types}
    by_id["rowan_vale"]["growthRates"] = {"health": 75, "strength": 35, "defense": 30}
    by_id["tomas_reed"].update(healingExperience=18, growthRates={"health": 70, "resistance": 45, "magic": 40})
    by_id["akari_mori"]["growthRates"] = {"health": 65, "strength": 30, "skill": 45}
    by_id["ren_sato"]["growthRates"] = {"health": 65, "strength": 35, "evasion": 40}
    by_id["march_sword"].update(dropWeaponId="march_blade", dropWeaponChance=15)
    by_id["gate_mystic"].update(dropWeaponId="war_focus", dropWeaponChance=15)
    by_id["castellan_vere_unit"]["dropGold"] = 10
    by_id["lord_masatora_unit"].update(
        dropGold=25, dropWeaponId="gate_glaive", dropWeaponChance=100,
    )
    # One existing orchard opponent demonstrates a guaranteed physical pickup.
    # The reusable officer keeps the ordinary sword's combat rules and art.
    unit_types.append(dict(
        by_id["march_sword"], id="march_sergeant", name="March Sergeant",
        dropWeaponChance=100,
    ))
    unit_types.append(dict(by_id["red_retainer"], id="gate_shield", name="Gate Shield"))
    unit_types.append(unit("ford_witness", "Cedar Witness", "rogue", "concord", "scout_blade", "sengoku", "second"))
    maps = [
        map_record("bell_orchard", "The Bell Orchard"),
        map_record("cedar_deepwood", "Cedar Deepwood"),
        map_record("cedar_watch", "Cedar Watch"),
        map_record("gate_village", "Gate Village"),
        map_record("twin_gate", "Twin Gate Keep"),
        map_record("orchard_storehouse", "Orchard Storehouse"),
        map_record("courier_ford", "Courier Ford"),
    ]
    cast = {
        "Rowan": "rowan_vale", "Akari": "akari_mori",
        "Tomas": "tomas_reed", "Ren": "ren_sato",
        "Vere": "castellan_vere_unit", "Masatora": "lord_masatora_unit",
        "Witness": "ford_witness",
    }
    dialogues = [
        dialogue("opening", "The Orchard Bell", (
            ("Rowan", "The treaty bell only tolls when the border is breached, yet it rang from a deserted orchard. Someone is baiting the March to draw steel."),
            ("Tomas", "Any patrol within earshot will answer before asking who pulled the rope. If we do not silence this lie now, both valleys burn by nightfall."),
            ("Rowan", "Stay at my flank, old friend. We take the bell, unmask whoever paid for it, and leave enough survivors to swear the truth."),
        ), cast, "deep_wood"),
        dialogue("orchard_orders", "The First Exchange", (
            ("Tomas", "Keep to the lane so you reach them before they form a line. My bell can mend your wounds from behind, so long as I stay within reach."),
            ("Rowan", "Cut down one threat at a time instead of trading blows with all three. Hold the road and they break."),
            ("Tomas", "Wait, something glints in the grass beside the bell frame. Look it over before we march out; whoever rang it left in a hurry."),
        ), cast),
        dialogue("orchard_coop", "The Cedar Answer", (
            ("Akari", "Cedar heard that cursed bell too, Commander. Keep your March steel on the upper road; Ren and I will sweep the southern lane."),
            ("Ren", "Funny way to start a truce, fighting back-to-back with strangers. Just hold the high ground while we clear their bowmen."),
        ), cast),
        dialogue("orchard_won", "A Paid Lie", (
            ("Tomas", "Silver from the March and stamped copper from Cedar, tucked inside the same sergeant's purse."),
            ("Rowan", "No border accident, then. Someone hired blades from both sides to stage a clash. Their courier's tracks head east into Cedar Deepwood."),
            ("Tomas", "I lifted the sergeant's sword off the grass. If an enemy corners me, steel hits harder up close, though I still prefer ringing my bell from afar and can mend wounds either way."),
        ), cast, "night_camp"),
        dialogue("deepwood_orders", "Under the Cedar", (
            ("Tomas", "The cedar canopy hides their bowmen along the clearings. Advance behind the old groves before stepping into the open."),
            ("Rowan", "Clear the ambush on the near path, then corner that Cedar courier by the brook. Hail him if you get close; he may talk rather than die for a forged seal."),
        ), cast),
        dialogue("deepwood_coop", "Separate Trails", (
            ("Akari", "My scouts know the southern cedar trail by heart. We'll slip behind their ridge and cut off the courier at the bridges."),
            ("Ren", "Let the March draw their eyes up north, Akari. We'll flush the brook crossing from below and meet them on the watch road."),
        ), cast),
        dialogue("deepwood_won", "The False Order", (
            ("Rowan", "Look at this wax: Castellan Vere's own March signet, ordering patrols to torch Cedar villages."),
            ("Tomas", "And the courier's satchel carries Lord Masatora's Cedar crest, commanding the exact same raid in reverse. Both courts are being fed the other's terror."),
            ("Rowan", "Cedar Watch sits high enough for both capitals to see its beacons. If we light the signal and hold the ridge, neither lord can bury the truth."),
        ), cast, "war_tent"),
        dialogue("watch_orders", "Twelve Rounds", (
            ("Tomas", "The hilltop fire is lit, Rowan: twelve rounds before both capitals relay the answer. First the west road, then the east steps, and the north ridge won't stay silent for long."),
            ("Rowan", "Hold the ruined court and meet each assault on our terms. Keep the beacon burning and don't let them drag us out into the dark."),
        ), cast),
        dialogue("watch_coop", "Two Fronts", (
            ("Akari", "Cedar's banner holds the eastern steps, even if it means crossing blades with men who once wore my crest. Keep the western court standing, Rowan."),
            ("Ren", "Twelve rounds of arrows and war cries with March knights at our backs. If we live to dawn, Tomas owes us the finest tea in the valley."),
        ), cast),
        dialogue("watch_won", "Answering Fires", (
            ("Tomas", "Look to the horizons: blue lanterns over the March, crimson smoke above Cedar! Both capitals answered the call."),
            ("Rowan", "The lie is dead, but Castellan Vere is already barricading Gate Village to burn the original treaty record. We break into the streets before he puts a torch to it."),
        ), cast, "ancient_ruins"),
        dialogue("village_orders", "The Village Gate", (
            ("Rowan", "The north street reaches the square fast, though the cottages box us in. The southern lane gives us room to flank behind their archers."),
            ("Tomas", "Mind those red-cloaked Gate Shields guarding the square. Ordinary blades glance off their pavises, but your Concord Sword can crack their guard."),
            ("Rowan", "Then I'll shatter their shields myself. Weigh the odds before each strike, and press straight for Castellan Vere at the east gate."),
        ), cast),
        dialogue("village_coop", "Streets Apart", (
            ("Akari", "We'll sweep the southern cottages and seal off Vere's eastern gate before he bolts."),
            ("Ren", "Leave the southern Gate Shield to me; my scout blade slips right through their guard. Meet us at the well, Rowan."),
        ), cast),
        dialogue("village_won", "The Last Banner", (
            ("Vere", "Laugh all you like, Vale. Masatora promised one border under one iron crown, then barred Twin Gate Keep behind him and left me to take your blades."),
            ("Rowan", "You sold both valleys for a seat at a tyrant's table, Vere. The treaty record stays with us, and Masatora answers next."),
            ("Tomas", "The keep lies just beyond the east gate. Catch your breath, Rowan; whatever Masatora built behind those doors won't fall easily."),
        ), cast, "village_square"),
        dialogue("gate_parley", "What Peace Costs", (
            ("Masatora", "Two realms, two nervous courts, and a treaty that rots every generation. One gate, one law, one hand on the glaive: that is the only peace that lasts."),
            ("Rowan", "A cage is not peace, Masatora. You paid soldiers to murder neighbors so fear would hand you a throne."),
            ("Masatora", "Then step through the double doors and prove your mercy is stronger than my steel. The Twin Gate awaits."),
        ), cast, "throne_hall"),
        dialogue("gate_orders", "The Twin Gate", (
            ("Tomas", "Break the outer ward and force the keep's double doors. Once we step across the threshold, his throne room opens before us."),
            ("Tomas", "Watch his glaive when we engage him: Gatefall sweeps his mark and every adjacent tile in a cross. Keep space between us inside those doors."),
            ("Rowan", "Clear the yard, watch the flanks, and end this war at its source."),
        ), cast),
        dialogue("gate_coop", "Steel and Cedar", (
            ("Akari", "March takes the upper ward; Cedar sweeps the lower court. We've come too far to let one tyrant divide this valley again."),
            ("Ren", "One last charge, Commander. Clear your gate, we'll clear ours, and we'll corner Masatora together inside his own hall."),
        ), cast),
        dialogue("gate_coop_victory", "Both Banners", (
            ("Akari", "Masatora falls, and Cedar heard the truth from its own banners, not from a conquering court."),
            ("Rowan", "And the March saw Cedar bleed beside us to save a shared border. That is a treaty no forged seal can undo."),
        ), cast),
        dialogue("ending", "An Open Gate", (
            ("Tomas", "Word came down from the border tower this morning. The March cast a new bronze bell for the Twin Gate."),
            ("Rowan", "Good. Hang it beside Cedar's war drum, open to the wind and both valleys. No single hand should ever ring out a war in secret again."),
        ), cast, "tavern_hearth"),
        dialogue("ending_ledger", "The Names in the Ledger", (
            ("Tomas", "The Seal Keeper's ledger named every quartermaster and broker who profited from the false warrants. Both courts hold their own copies, and the cells beneath the keep are full."),
        ), cast, "war_tent"),
        dialogue("ending_witness", "The Witness Speaks", (
            ("Rowan", "Hana laid her copied scrolls before both councils in open session. With a Cedar clerk swearing beside a March commander, neither court could claim the other stood alone."),
        ), cast, "throne_hall"),
        dialogue("storehouse_orders", "The Hidden Dispatch", (
            ("Tomas", "That dispatch led us straight to their paymaster's yard, and the Seal Keeper is already packing his strongbox. Check the glinting cache inside the walls before we bring him down; his ledger will be hidden with his supplies."),
        ), cast),
        dialogue("storehouse_coop", "Around the Garden", (
            ("Akari", "Cedar circles below the garden wall to cut off his retreat. Pin the Seal Keeper inside the yard."),
        ), cast),
        dialogue("ford_recruit", "The Clerk at the Ford", (
            ("Witness", "Hold your blades! The courier sent word you were coming. I am Hana, clerk to the Cedar border post, and I copied Masatora's real orders before they burned the archive."),
            ("Rowan", "You risked treason to bring us proof?"),
            ("Witness", "I watched my brother die in the last border war over a lie half as brazen as this. Get me across the ford, and I will lay this scroll before both courts myself."),
        ), cast, "deep_wood"),
        dialogue("ford_orders", "Across the Ford", (
            ("Witness", "Both bridges lead to the eastern signal posts. Once I reach either beacon on the far bank, the watch riders can carry me straight to the courts."),
            ("Rowan", "Shield Hana from their bowmen on the high bank. Clear whichever crossing opens first and see her safely across."),
        ), cast),
        dialogue("ford_coop", "Split Crossing", (
            ("Ren", "I'll take the southern span and pull their archers downstream. Rowan, punch through the northern bridge and get Hana across."),
        ), cast),
        dialogue("defeat", "The Signal Fades", (
            ("Tomas", "Fall back to the trees, Rowan. The road is still ours to walk tomorrow, so long as we live to walk it."),
            ("Rowan", "Remember where their line held. We mend our wounds and strike back."),
        ), cast, "mountain_dusk"),
    ]

    def moments(shared_id: str, shared_dialogue: str,
                coop_id: str, coop_dialogue: str) -> list[dict]:
        return [
            {"id": shared_id, "when": {"kind": "stageOpens"},
             "dialogueId": shared_dialogue},
            {"id": coop_id, "when": {"kind": "stageOpens"},
             "dialogueId": coop_dialogue, "minimumPlayers": 2},
        ]

    courier = placement("deepwood_courier_guard", "red_retainer", "second", 9, 4,
                        behavior="pursue", name="Cedar courier")
    courier["talk"] = {
        "flagId": "spoke_to_courier", "replyFlagId": "courier_reply", "nextReplyId": 3,
        "questions": [{
            "id": 1, "text": "My escort has a second copy of the orders. Will you meet them at the ford?",
            "answers": [{"id": 1, "text": "Show us the way."}, {"id": 2, "text": "We have to press on."}],
        }],
    }
    nodes = [story_node("prologue", "The Orchard Bell", "opening", "bell_orchard")]
    nodes.append({
        "id": "bell_orchard", "name": "I — The Bell Orchard", "kind": "encounter",
        "mapId": "bell_orchard", "turnOrder": "sideBlocks",
        "placements": [
            # Solo still begins close to the centre road. In co-op, Rowan and
            # Tomas move to the upper orchard road while Akari and Ren take
            # the lower one promised by their stage-open dialogue. This keeps
            # the tutorial compact without interleaving the two armies in one
            # vertical deployment column.
            placement(
                "rowan_orchard", "rowan_vale", "first", 1, 2,
                member="rowan", two_position=(1, 1),
            ),
            placement(
                "tomas_orchard", "tomas_reed", "first", 1, 3,
                member="tomas", two_position=(2, 1),
            ),
            placement(
                "akari_orchard", "akari_mori", "first", 1, 4,
                member="akari", player=2, coop=True,
            ),
            placement(
                "ren_orchard", "ren_sato", "first", 2, 4,
                member="ren", player=2, coop=True,
            ),
            placement("orchard_sword", "march_sergeant", "second", 5, 1, behavior="pursue"),
            placement("orchard_retainer", "red_retainer", "second", 6, 4, behavior="pursue"),
            placement("orchard_archer", "cedar_archer", "second", 5, 4, behavior="hold"),
            placement("orchard_coop", "march_sword", "second", 7, 2, behavior="pursue", coop=True),
        ],
        "hiddenItems": [{
            "flagId": "found_orchard_dispatch", "itemId": "field_tonic",
            "x": 2, "y": 3, "glint": True,
        }],
        "objectiveIds": ["defeat_all"],
        "moments": moments("orchard_begins", "orchard_orders", "orchard_cedar_arrives", "orchard_coop"),
        "transitions": detour_on_win("orchard", "orchard_camp", "orchard_storehouse",
                                     "found_orchard_dispatch", True),
    })
    nodes.append(story_node("orchard_camp", "A Paid Lie", "orchard_won", "cedar_deepwood"))
    nodes.append({
        "id": "cedar_deepwood", "name": "II — Cedar Deepwood", "kind": "encounter",
        "shop": {"offers": [
            {"id": "field_tonics", "itemId": "field_tonic", "price": 2, "stock": 4},
            {"id": "deepwood_war_fan", "weaponId": "war_focus", "price": 4, "stock": 1},
        ]},
        "mapId": "cedar_deepwood", "turnOrder": "sideBlocks",
        "placements": [
            placement("rowan_deepwood", "rowan_vale", "first", 5, 3, member="rowan", two_position=(3, 1)),
            placement("tomas_deepwood", "tomas_reed", "first", 5, 5, member="tomas", two_position=(3, 2)),
            placement("akari_deepwood", "akari_mori", "first", 3, 7, member="akari", player=2, coop=True),
            placement("ren_deepwood", "ren_sato", "first", 3, 6, member="ren", player=2, coop=True),
            placement("deepwood_north_blade", "march_sword", "second", 5, 1, behavior="pursue"),
            placement("deepwood_north_bow", "cedar_archer", "second", 10, 1, behavior="hold"),
            courier,
            placement("deepwood_south_knife", "court_knife", "second", 5, 7, behavior="pursue"),
            placement("deepwood_east_guard", "march_sword", "second", 12, 4, behavior="hold"),
            placement("deepwood_coop_north", "march_archer", "second", 11, 2, behavior="hold", coop=True),
            placement("deepwood_coop_south", "red_retainer", "second", 11, 6, behavior="pursue", coop=True),
        ],
        "hiddenItems": [{
            "flagId": "found_deepwood_cache", "itemId": "field_tonic",
            "x": 8, "y": 2, "glint": True,
        }],
        "objectiveIds": ["defeat_all"],
        "moments": moments("deepwood_begins", "deepwood_orders", "deepwood_cedar_front", "deepwood_coop"),
        "transitions": detour_on_win("deepwood", "deepwood_camp", "ford_rendezvous", "courier_reply", 1),
    })
    nodes.append(story_node("deepwood_camp", "The False Order", "deepwood_won", "cedar_watch"))
    nodes.append({
        "id": "cedar_watch", "name": "III — Cedar Watch", "kind": "encounter",
        "mapId": "cedar_watch", "turnOrder": "sideBlocks",
        "placements": [
            placement("rowan_watch", "rowan_vale", "first", 7, 6, member="rowan", two_position=(4, 5)),
            placement("tomas_watch", "tomas_reed", "first", 6, 6, member="tomas", two_position=(4, 6)),
            placement("akari_watch", "akari_mori", "first", 11, 5, member="akari", player=2, coop=True),
            placement("ren_watch", "ren_sato", "first", 11, 6, member="ren", player=2, coop=True),
            placement("watch_open_west", "court_knife", "second", 1, 3, behavior="pursue"),
            placement("watch_open_east", "march_archer", "second", 14, 8, behavior="pursue"),
            *wave("watch_wave_west", "march_sword", 0, 5, (2,)),
            *wave("watch_wave_west", "march_sword", 3, 5, (8,)),
            *wave("watch_wave_west", "march_sword", 0, 5, (11,)),
            *wave("watch_wave_east", "red_retainer", 15, 6, (4,)),
            *wave("watch_wave_east", "red_retainer", 10, 6, (9,)),
            *wave("watch_wave_north", "gate_mystic", 8, 2, (6,)),
            *wave("watch_wave_north", "cedar_archer", 8, 1, (10,)),
            # The southern mystics answer Cedar's second army. Keeping them
            # out of solo leaves Rowan and Tomas three readable approaches to
            # manage instead of asking two units to cover all four edges.
            *wave("watch_wave_south", "gate_mystic", 7, 11, (5,), coop=True),
            *wave("watch_wave_south", "gate_mystic", 7, 11, (10,), coop=True, behavior="hold"),
            *wave("watch_coop_east", "march_sword", 15, 3, (3, 8), coop=True),
            *wave("watch_coop_east", "march_sword", 15, 3, (11,), coop=True, behavior="hold"),
            *wave("watch_coop_west", "red_retainer", 0, 8, (6, 10), coop=True),
            *wave("watch_coop_south", "march_archer", 8, 11, (7,), coop=True),
            *wave("watch_coop_south", "march_archer", 8, 11, (11,), coop=True, behavior="hold"),
        ],
        "objectiveIds": ["hold_watch", "protect_rowan"],
        "moments": moments("watch_begins", "watch_orders", "watch_cedar_front", "watch_coop"),
        # Protect objectives remain pending while their target lives; making
        # one a victory predicate would leave a won defense with no campaign
        # edge. Its failed result is still the loss branch below, while the
        # survival objective is the positive result that advances the story.
        "transitions": outcome_transitions(
            "watch", "protect_rowan", "watch_camp", compound=("hold_watch",)
        ),
    })
    nodes.append(story_node("watch_camp", "Answering Fires", "watch_won", "gate_village"))
    nodes.append({
        "id": "gate_village", "name": "IV — Gate Village", "kind": "encounter",
        "mapId": "gate_village", "turnOrder": "sideBlocks",
        "placements": [
            placement("rowan_village", "rowan_vale", "first", 7, 5, member="rowan", two_position=(2, 3)),
            placement("tomas_village", "tomas_reed", "first", 7, 6, member="tomas", two_position=(2, 4)),
            placement("akari_village", "akari_mori", "first", 2, 8, member="akari", player=2, coop=True),
            placement("ren_village", "ren_sato", "first", 2, 9, member="ren", player=2, coop=True),
            placement("castellan_vere", "castellan_vere_unit", "second", 15, 5, behavior="hold", name="Castellan Vere"),
            placement("village_north_flank", "court_knife", "second", 6, 2, behavior="pursue"),
            placement("village_south_flank", "gate_shield", "second", 6, 7, behavior="pursue"),
            placement("village_square_guard", "gate_shield", "second", 10, 5, behavior="pursue"),
            placement("village_north_bow", "cedar_archer", "second", 13, 1, behavior="hold"),
            placement("village_south_bow", "march_archer", "second", 13, 10, behavior="hold"),
            placement("village_coop_north", "gate_mystic", "second", 14, 3, behavior="hold", coop=True),
            placement("village_coop_south", "court_knife", "second", 14, 8, behavior="pursue", coop=True),
            placement("village_coop_gate", "red_retainer", "second", 16, 6, behavior="pursue", coop=True, arrival={"round": 5}),
        ],
        "hiddenItems": [{
            "flagId": "found_village_cache", "itemId": "field_tonic",
            "x": 7, "y": 8, "glint": True,
        }],
        "objectiveIds": ["fell_castellan", "protect_rowan"],
        "moments": moments("village_begins", "village_orders", "village_cedar_front", "village_coop"),
        "transitions": outcome_transitions(
            "village", "protect_rowan", "village_camp",
            compound=("fell_castellan",),
        ),
    })
    nodes.append(story_node("village_camp", "The Last Banner", "village_won", "gate_parley"))
    nodes.append(story_node("gate_parley", "What Peace Costs", "gate_parley", "twin_gate"))
    nodes.append({
        "id": "twin_gate", "name": "V — Twin Gate Keep", "kind": "encounter",
        "mapId": "twin_gate", "turnOrder": "sideBlocks",
        "shop": {"offers": [
            {"id": "keep_tonics", "itemId": "field_tonic", "price": 3, "stock": 3},
            {"id": "keep_glaive", "weaponId": "gate_glaive", "price": 8, "stock": 1},
        ]},
        "placements": [
            # The two companies still own separate high and low approaches,
            # but both start beyond the empty outer apron. This preserves the
            # rendezvous decision without spending several turns walking into
            # the part of the keep where choices begin.
            placement("rowan_gate", "rowan_vale", "first", 6, 6, member="rowan", two_position=(3, 4)),
            placement("tomas_gate", "tomas_reed", "first", 5, 6, member="tomas", two_position=(3, 5)),
            placement("akari_gate", "akari_mori", "first", 3, 9, member="akari", player=2, coop=True),
            placement("ren_gate", "ren_sato", "first", 3, 10, member="ren", player=2, coop=True),
            placement("lord_masatora", "lord_masatora_unit", "second", 16, 6, behavior="hold", name="Lord Masatora"),
            placement("gate_north_guard", "red_retainer", "second", 12, 3, behavior="pursue"),
            placement("gate_south_guard", "march_sword", "second", 12, 10, behavior="pursue", coop=True),
            # Two-player armies can answer a second long-range guard; in solo,
            # the centre mystic already supplies ranged pressure behind the
            # high-stair melee line.
            placement("gate_center_mystic", "gate_mystic", "second", 13, 7, behavior="hold"),
            placement("gate_west_knife", "court_knife", "second", 8, 2, behavior="pursue"),
            placement("gate_wave_high", "red_retainer", "second", 10, 0, behavior="pursue", coop=True, arrival={"round": 4}),
            placement("gate_wave_low", "march_sword", "second", 10, 13, behavior="pursue", coop=True, arrival={"round": 6}),
        ],
        "hiddenItems": [{
            "flagId": "found_keep_cache", "itemId": "field_tonic",
            "x": 7, "y": 6, "glint": True,
        }],
        "objectiveIds": ["fell_masatora", "protect_rowan"],
        "moments": moments("gate_begins", "gate_orders", "gate_cedar_front", "gate_coop") + [{
            "id": "gate_two_armies_win",
            "when": {"kind": "characterFalls", "placementId": "lord_masatora"},
            "dialogueId": "gate_coop_victory", "minimumPlayers": 2,
        }],
        "transitions": outcome_transitions(
            "gate", "protect_rowan", "epilogue",
            compound=("fell_masatora",),
        ),
    })
    nodes.extend((
        {
            "id": "orchard_storehouse", "name": "Orchard Storehouse", "kind": "encounter",
            "mapId": "orchard_storehouse",
            "placements": [
                placement("rowan_storehouse", "rowan_vale", "first", 2, 1, member="rowan"),
                placement("tomas_storehouse", "tomas_reed", "first", 1, 1, member="tomas"),
                placement("akari_storehouse", "akari_mori", "first", 1, 4, member="akari", player=2, coop=True),
                placement("ren_storehouse", "ren_sato", "first", 2, 5, member="ren", player=2, coop=True),
                placement("storehouse_guard", "march_sword", "second", 5, 2, behavior="hold", name="Seal Keeper"),
                placement("storehouse_archer", "march_archer", "second", 6, 1, behavior="hold"),
                placement("storehouse_coop", "red_retainer", "second", 6, 4, behavior="pursue", coop=True),
            ],
            "hiddenItems": [{"flagId": "recovered_orchard_ledger", "itemId": "field_tonic", "x": 4, "y": 3, "glint": True}],
            "objectiveIds": ["fell_seal_keeper", "protect_rowan"],
            "moments": moments("storehouse_open", "storehouse_orders", "storehouse_flank", "storehouse_coop"),
            "transitions": outcome_transitions("storehouse", "protect_rowan", "orchard_camp",
                                               compound=("fell_seal_keeper",)),
        },
        {
            "id": "ford_rendezvous", "name": "The Witness Joins", "kind": "story",
            "dialogueIds": ["ford_recruit"],
            "recruits": [{"id": "ford_witness", "name": "Cedar Witness", "unitTypeId": "ford_witness"}],
            "transitions": [{"id": "rendezvous_ford", "targetNodeId": "courier_ford", "priority": 0}],
        },
        {
            "id": "courier_ford", "name": "Courier Ford", "kind": "encounter",
            "mapId": "courier_ford",
            "placements": [
                placement("rowan_ford", "rowan_vale", "first", 3, 1, member="rowan"),
                placement("tomas_ford", "tomas_reed", "first", 3, 2, member="tomas"),
                placement("akari_ford", "akari_mori", "first", 3, 5, member="akari", player=2, coop=True),
                placement("ren_ford", "ren_sato", "first", 2, 5, member="ren", player=2, coop=True),
                placement("ford_witness", "ford_witness", "first", 4, 3, member="ford_witness"),
                placement("ford_escort", "red_retainer", "second", 7, 1, behavior="hold"),
                placement("ford_archer", "cedar_archer", "second", 7, 3, behavior="hold"),
                placement("ford_sentry", "court_knife", "second", 8, 5, behavior="pursue"),
                placement("ford_coop", "march_sword", "second", 7, 5, behavior="pursue", coop=True),
            ],
            "objectiveIds": ["escort_witness", "protect_rowan"],
            "moments": moments("ford_open", "ford_orders", "ford_split", "ford_coop"),
            "transitions": outcome_transitions("ford", "escort_witness", "deepwood_camp") + [
                {"id": "ford_lost_rowan", "priority": 2, "targetNodeId": "campaign_defeat",
                 "when": {"kind": "objectiveResult", "objectiveId": "protect_rowan", "result": "defeat"}},
            ],
        },
        story_node("epilogue", "An Open Gate", "ending", "epilogue_witness_check"),
        {
            "id": "epilogue_witness_check", "name": "Testimony", "kind": "story",
            "transitions": [
                {"id": "remember_witness", "priority": 0, "targetNodeId": "epilogue_witness",
                 "when": {"kind": "objectiveResult", "objectiveId": "escort_witness", "result": "victory"}},
                {"id": "skip_witness", "priority": 1, "targetNodeId": "epilogue_ledger_check"},
            ],
        },
        story_node("epilogue_witness", "The Witness Speaks", "ending_witness", "epilogue_ledger_check"),
        {
            "id": "epilogue_ledger_check", "name": "Evidence", "kind": "story",
            "transitions": [
                {"id": "remember_ledger", "priority": 0, "targetNodeId": "epilogue_ledger",
                 "when": {"kind": "worldFlagEquals", "flagId": "recovered_orchard_ledger", "value": True}},
                {"id": "skip_ledger", "priority": 1, "targetNodeId": "campaign_complete"},
            ],
        },
        story_node("epilogue_ledger", "The Names in the Ledger", "ending_ledger", "campaign_complete"),
        {"id": "campaign_complete", "name": "Both Banners Fly", "kind": "terminal", "transitions": []},
        story_node("campaign_defeat", "The Signal Fades", "defeat", "campaign_failed"),
        {"id": "campaign_failed", "name": "Try the Road Again", "kind": "terminal", "transitions": []},
    ))

    project = {
        "schemaVersion": "1.5.0",
        "sourceLanguage": "en",
        "packageId": "751d322d-dc60-4c6d-a1e1-821e4dd7c617",
        "gameId": "grandleon.steel_and_cedar",
        "title": "Steel and Cedar",
        "contentRevision": "0.6.0",
        "showEndStatistics": True,
        "themeId": "temperate",
        "characterStyleId": "medieval",
        "characterFigureId": "first",
        "titleScreen": {
            "subtitle": "A Grandleon Tactical Demo",
            "creditLine": "Grandleon Demo - github.com/lfelipe/grandleon",
            "emblemId": "sword_crest",
            "typographyStyle": "classic_serif",
            "paletteId": "royal_slate_gold",
        },
        "defaultTurnOrder": "sideBlocks",
        "characterLoss": "recoverable",
        "roleMatchups": {"damage": 2, "pairs": [
            {"strongRoleId": "rowan_vale", "weakRoleId": "gate_shield"},
            {"strongRoleId": "ren_sato", "weakRoleId": "gate_shield"},
        ]},
        "weaponTypes": [
            {"id": "blade", "name": "Blade"},
            {"id": "bow", "name": "Bow"},
            {"id": "focus", "name": "Focus"},
        ],
        "itemTypes": [{"id": "field_supplies", "name": "Field Supplies"}],
        "classes": classes,
        "weapons": [
            {"id": "march_blade", "name": "March Sword", "weaponTypeId": "blade", "power": 2, "minimumRange": 1, "maximumRange": 1, "accuracy": 95},
            {"id": "concord_blade", "name": "Concord Sword", "weaponTypeId": "blade", "power": 3, "minimumRange": 1, "maximumRange": 1, "accuracy": 100},
            {"id": "scout_blade", "name": "Scout Knife", "weaponTypeId": "blade", "power": 2, "minimumRange": 1, "maximumRange": 1, "accuracy": 100},
            {"id": "cedar_scout_blade", "name": "Cedar Scout Knife", "weaponTypeId": "blade", "power": 3, "minimumRange": 1, "maximumRange": 1, "accuracy": 100},
            {"id": "war_spear", "name": "War Spear", "weaponTypeId": "blade", "power": 3, "minimumRange": 1, "maximumRange": 1, "accuracy": 90},
            {"id": "gate_glaive", "name": "Gate Glaive", "weaponTypeId": "blade", "power": 4, "minimumRange": 1, "maximumRange": 2, "accuracy": 95},
            {"id": "cedar_bow", "name": "Cedar Bow", "weaponTypeId": "bow", "power": 2, "minimumRange": 2, "maximumRange": 3, "accuracy": 95},
            {"id": "cedar_officer_bow", "name": "Cedar Officer Bow", "weaponTypeId": "bow", "power": 3, "minimumRange": 2, "maximumRange": 3, "accuracy": 100},
            {"id": "march_bow", "name": "March Longbow", "weaponTypeId": "bow", "power": 2, "minimumRange": 2, "maximumRange": 3, "accuracy": 90},
            {"id": "pilgrim_focus", "name": "Pilgrim Bell", "weaponTypeId": "focus", "power": 1, "minimumRange": 1, "maximumRange": 2, "accuracy": 100},
            {"id": "war_focus", "name": "War Fan", "weaponTypeId": "focus", "power": 2, "minimumRange": 1, "maximumRange": 2, "accuracy": 95},
        ],
        "items": [{
            "id": "field_tonic", "name": "Field Tonic",
            "itemTypeId": "field_supplies", "stackLimit": 5,
            "kind": "restore", "power": 8,
        }],
        "factions": [
            {"id": "concord", "name": "The Concord", "color": "blue"},
            {"id": "war_host", "name": "The War Host", "color": "red"},
        ],
        "abilities": [
            {"id": "field_mend", "name": "Field Mend", "kind": "restore", "damageType": "physical", "areaShape": "single", "power": 8, "minimumRange": 1, "maximumRange": 2},
            {"id": "wind_lance", "name": "Wind Lance", "kind": "damage", "damageType": "magical", "areaShape": "single", "power": 4, "minimumRange": 1, "maximumRange": 3, "accuracy": 95},
            {"id": "gatefall", "name": "Gatefall", "kind": "damage", "damageType": "magical", "areaShape": "cross", "power": 5, "minimumRange": 1, "maximumRange": 3, "radius": 1, "accuracy": 90},
        ],
        "unitTypes": unit_types,
        "maps": maps,
        "objectives": [
            {"id": "defeat_all", "name": "Defeat every opponent", "kind": "defeatAllOpponents", "side": "first"},
            {"id": "hold_watch", "name": "Hold Cedar Watch for twelve rounds", "kind": "surviveRounds", "side": "first", "rounds": WATCH_ROUNDS},
            {"id": "protect_rowan", "name": "Keep Commander Rowan standing", "kind": "protectTarget", "side": "first", "targetPlacementId": "rowan"},
            {"id": "fell_castellan", "name": "Defeat Castellan Vere", "kind": "defeatTarget", "side": "first", "targetPlacementId": "castellan_vere"},
            {"id": "fell_masatora", "name": "Defeat Lord Masatora", "kind": "defeatTarget", "side": "first", "targetPlacementId": "lord_masatora"},
            {"id": "fell_seal_keeper", "name": "Defeat the seal keeper", "kind": "defeatTarget", "side": "first", "targetPlacementId": "storehouse_guard"},
            {"id": "escort_witness", "name": "Escort the witness across either bridge", "kind": "reachTiles", "side": "first", "targetPlacementId": "ford_witness", "exitTiles": [{"x": 6, "y": 1}, {"x": 6, "y": 5}]},
        ],
        "dialogues": dialogues,
        "campaigns": [{
            "id": "steel_and_cedar", "name": "Steel and Cedar", "playerMode": "choice",
            "inventoryMode": "carried",
            "roster": [
                {"id": "rowan", "name": "Ser Rowan Vale", "unitTypeId": "rowan_vale"},
                {"id": "tomas", "name": "Tomas Reed", "unitTypeId": "tomas_reed",
                 "weaponAffinityTypeIds": ["focus", "blade"]},
                {"id": "akari", "name": "Akari Mori", "unitTypeId": "akari_mori"},
                {"id": "ren", "name": "Ren Sato", "unitTypeId": "ren_sato"},
            ],
            "objectiveIds": ["defeat_all", "hold_watch", "protect_rowan", "fell_castellan", "fell_masatora", "fell_seal_keeper", "escort_witness"],
            "dialogueIds": [scene["id"] for scene in dialogues],
            "flow": {"contractVersion": "1.0.0", "entryNodeId": "prologue", "nodes": nodes},
        }],
        "notes": "Five main battles and two optional detours. Rowan and Tomas can pursue a hidden dispatch and follow an offer from a Cedar courier. In 2P, Akari and Ren lead a separate army with its own routes, dialogue and opposition.",
    }
    encounters = [node for node in nodes if node["kind"] == "encounter"]
    assert len(encounters) == 7
    assert all(any(p.get("player") == 2 and p.get("minimumPlayers") == 2 and
                       p["side"] == "first"
                   for p in node["placements"]) for node in encounters)
    # Every reinforcement has a policy and the console working set is bounded.
    assert all(len(node["placements"]) <= 32 for node in encounters)
    assert all(
        any(moment.get("minimumPlayers") == 2 for moment in node["moments"])
        for node in encounters
    )
    assert all(
        len(MAP_ROWS[node["mapId"]][0]) >= 14 and len(MAP_ROWS[node["mapId"]]) >= 9
        for node in encounters[1:5]
    )
    assert {unit["characterStyleId"] for unit in unit_types} == {"medieval", "sengoku"}
    return project


def main() -> None:
    root = Path(__file__).resolve().parent
    project = build_project()
    output = root / "source" / "project.json"
    output.parent.mkdir(parents=True, exist_ok=True)
    # Translations are authored in the project/editor, independently of map
    # generation. Retain those authored strings when rebuilding the campaign.
    if output.is_file():
        authored = json.loads(output.read_text(encoding="utf-8"))
        if "translations" in authored:
            project["translations"] = authored["translations"]
    output.write_text(json.dumps(project, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    print(f"wrote {output}")


if __name__ == "__main__":
    main()
