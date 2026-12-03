# The authoring source contract

**`schemas/source/v1/` is the field reference.** Every field's type, bounds and
meaning is a `description` string in the schema, and the editor renders those
strings as the author's own help text. This document holds only what a schema
cannot state: identities, cross-field rules, the diagnostics that enforce them,
and the handful of places where a rule lives in the compiler rather than in the
schema.

Release 0.6.0 uses schema `1.5.0`. The schema shipped with 0.5.0 upgrades
directly from `1.4.0` to `1.5.0`, preserving authored choices and omissions.
Older projects first follow their existing upgrade path through `1.4.0`, which
records English as the source language for projects that predate language
metadata.
Authors normally use the editor; the public files exist so projects stay
portable, scriptable, source-controlled, and buildable headlessly.

## Role matchups and starting stats

A project can define `roleMatchups` with a damage adjustment and strong/weak
role pairs. Each unordered pair appears once. The player applies the inverse
adjustment in the reverse direction. Unlisted roles are neutral. Set
`enabled` to false to select weapon-family rules and keep the stored pairs.

A role's optional `startingStats` gives `minDelta` and `maxDelta` for a stat,
relative to its class baseline. Both totals must fit the stat's allowed range.
Characters keep their starting rolls in their campaign save. `varyEnemies`
applies the same ranges after enemy growth for levels above one. A named
character's `fixedStartingStats` uses the baseline plus personal modifiers.
Their `startingLevel` includes growth and XP for each prior level and applies
when they join.

## Carried inventories and enemy loot

A campaign explicitly sets `inventoryMode: "carried"` to use personal physical
inventories. Omission preserves legacy behavior. Opening, importing, migrating
or cloning a source record never enables this mode. New creator templates
explicitly author it and a five-copy capacity; existing projects opt in through
an author action.

`UnitType.carryCapacity` sets the capacity of a reusable archetype, from 0 to
64 weapon/item copies. `CampaignMember.carryCapacity` replaces it for that named
hero and survives role changes. Omitted personal capacity inherits the role;
omitted role capacity is unlimited. Zero means no carried copies. Each copy,
including an equipped weapon, uses one slot; gold uses none. Starting kits over
the effective capacity are refused, never truncated. A campaign using an
explicit capacity must enable carried inventory; the compiler does not ignore it.
Equipment stays with individual characters: `startingStore` and node equipment
`grants` must be empty in this mode. Assign starting equipment to characters or
archetypes and loot to enemy drop settings. Legacy campaigns retain their stores.

`dropGold` authors guaranteed gold from 1 to 32767. `dropWeaponId` and
`dropWeaponChance` are authored together; chance is 1 to 100. They coexist with
the existing `dropItemId`/`dropChance` pair. A campaign using weapon drops must
explicitly enable carried inventories. Physical weapon/item loot belongs to
the unit that collects it, and leaving it or exchanging an owned copy keeps the
uncollected copy on the battlefield. It is never automatically sent to shared
supplies. Weapon affinities govern use, not possession. Gold remains a separate
company wallet. These fields introduce no shops, weapon wear or repairs.

## Identity

Three components: an immutable 128-bit `packageId` in lowercase canonical text;
a content category (class, unit type, weapon, item, map, dialogue, …); and a
stable source key, a lowercase identifier mapped to a 64-bit compiled ID by
`stable_content_id_v1`. The fully qualified compiled reference is
`(packageId, category, stableId)`, so equal keys in different categories or
packages do not collide. **A compiler must detect and reject a hash collision
within one package and category.** A display name or filename is never identity.

Renaming `packageId` creates a different package. Renaming a stable source key
changes its compiled identity and therefore needs an explicit migration map for
saves, portable rosters and any other durable reference. A content revision
does not change identity.

Persistent entity IDs, battle-local IDs, save envelopes and roster mappings are
separate contracts. They may carry a fully qualified content reference but must
never redefine one or infer it from save layout.

## Versions

`CONTRIBUTING.md` states the obligation on a schema change, and
`engine/campaign/include/grandleon/campaign/migration.hpp` argues the migration
rules at length. Two things belong here:

- **A reader places a document before it validates it.** The schemas describe
  the one version that reader writes, so validating first turns every other
  version into `must be equal to constant`, which is true and useless to the
  person holding the file. Reading `schemaVersion` first is the difference
  between a refusal and an offer.
- **The native compiler migrates nothing.** It reads exactly the current
  version and names both versions and the way up when it meets any other.

Unknown ordinary fields are errors, which catches misspellings. Unknown values
inside the bounded `extensions` object are preserved. Preserving bytes is not
understanding them, so required extension behaviour must also appear in the
manifest capability list.

## Languages and source copy

`sourceLanguage` says which language the ordinary player-facing strings use.
Those strings stay where they have always been: names remain on their content,
and dialogue remains in its lines. A `translations` catalog adds a stable
message identity, the exact source string the author reviewed, and the manual
translation. It never replaces the source.

The source snapshot is deliberate. If the current source no longer equals the
snapshot, editors report the translation as outdated and runtimes use the
current source string. A draft marked `fuzzy` stays in the project and is omitted
from game exports until reviewed. Missing languages and missing messages follow
the same fallback. This makes incomplete work visible without producing blank labels or
shipping a translation for an older line. Catalogs compile into the optional
`localizations` package section, so every export carries the same reviewed work
while runtimes that do not yet present language selection continue to use their
ordinary source strings.

## Typed weapon and item compatibility

Weapon types and item types are distinct categories so each can gain rules
without overloading a generic type identity. The links remain optional so
projects created before typed equipment continue to import without invented
assignments:

- omitted `weaponTypes`, `itemTypes`, `weaponTypeId` or `itemTypeId` is legacy
  unclassified content, and stays omitted through a no-edit round trip;
- omitted `allowedWeaponTypeIds` is legacy unrestricted access; present but
  empty permits no weapon type at all;
- a weapon with no type has **unknown** compatibility, not known compatibility.

New typed content should select an explicit type even though legacy imports
stay valid. A future major version may require type assignments, through a
migration.

## Character appearance

A unit type may set `characterArchetypeId` to a library archetype such as
`mage` or `archer`. It changes the artwork, not combat rules. When omitted,
legacy class/unit name inference still applies. Copying a role records its
resolved appearance so a custom name cannot accidentally change the artwork.

## Personal character rules

Campaign roster members may set `weaponAffinityTypeIds`, `startingWeaponIds`
and `defeatPolicy`. Affinities replace the role's weapon permissions for that
character; they stay with the character through role changes. An omitted list
inherits existing behaviour, while an empty list permits no weapon families
or supplies no starting weapons. Personal starting weapons must match the
character's affinities. Incompatible inventory remains owned but cannot be
equipped in battle.

`defeatPolicy` accepts `inherit`, `permanent`, `withdraw` or `loseBattle`.
The last choice loses the battle when the deployed character is defeated,
even if a victory condition is satisfied at the same time. That character
withdraws rather than dying permanently. A required character who is benched
or has not arrived does not trigger a loss. Existing authored defeat routes
decide what happens next.

Explicit personal rules compile into a required package section, so older
players refuse those packages instead of ignoring the rules. Projects that
omit the fields retain their previous compiled representation and save format.

## What a cell's name decides

A map's `terrain` is a list of authored names, one per cell. What a cell is
drawn as, what it lets through, and what it charges all follow from that name
by one keyword convention, resolved in `tools/game_content/src/compiler.cpp`
(`terrain_kind_index`). Two properties an author has to know:

**Each kind answers to two keywords, and the match is a substring.**

| Kind | Keywords | Passability | Cost |
|---|---|---|---:|
| water | `water`, `river` | swimmers only | 1 |
| road | `bridge`, `road` | anyone | 1 |
| forest | `forest`, `wood` | anyone | **2** |
| heights | `mountain`, `rock` | climbers only | 1 |
| sand | `sand`, `desert` | anyone | **2** |
| snow | `snow`, `ice` | anyone | 1 |
| marsh | `swamp`, `marsh` | anyone | **2** |
| hill | `hill`, `highland` | anyone | **2** |
| ruin | `ruin`, `rubble` | anyone | **2** |
| grass | `grass`, `plain` | anyone | 1 |
| farm | `farm`, `field` | anyone | 1 |
| bamboo | `bamboo`, `thicket` | anyone | **2** |
| paving | `pave`, `cobble` | anyone | 1 |

**The order of that table settles ambiguity, first match winning.** A cell named
`"mountain road"` is a **road**, because road is tried before heights. Grass
sits late because it is also open ground's own name, and the three kinds after
it were appended, which is why adding a kind cannot change how a name authored
before it existed resolves. A name matching nothing is open ground at cost 1, so
a game acquires neither a wall nor a tax by naming its own ground.

The prices are two, not a scale, and they are built into the compiler: a
project cannot state its own yet.

A class says what its characters cross that open ground is not. `flying` admits
every terrain there is, including any added later. `crossings` names terrain the
class enters on its own account, from the closed vocabulary `water` and
`heights`. Omitting `traversal` is a class that walks: open ground and nothing
else. A placement standing on terrain its class cannot enter is
`invalid_placement` at that placement's path.

## Outside the tactical map

A map's optional `surroundings` describes only what a client draws beyond the
`width` by `height` tactical rectangle. It never appends simulation cells, so a
manual perimeter using grass is just as unreachable as one using mountain art.
Clients that do not expose an exterior may ignore the optional package section
without changing a command, objective, movement range, or canonical hash.

`solid` states one `#RRGGBB` colour and no depth. `automatic` states a depth and
no cells; the PC renderer continues the nearest authored edge terrain without
making those copies visitable. `manual` states both a depth and the complete outer
perimeter in row-major order, skipping the playable interior. Its exact length
is `(width + 2*depth) * (height + 2*depth) - width * height`. The creator uses
the automatic result to seed a new manual ring and recommends depth three for
the current PC camera. A smaller valid depth is an explicit choice that may
leave the normal client background visible at an extreme camera position.

Resizing preserves manual cells whose outside coordinates still exist. A
playable cell exposed by a shrink keeps its terrain, and a newly introduced
outside coordinate uses the resize fill terrain, leaving a complete perimeter
that can be repainted rather than an invalid partial one.

## Interior visibility

A map's optional `visualVisibility` is a presentation layer over playable map
cells. `hiddenCells` lists `{x, y}` cells that begin visually covered, and
`revealRadius` says how many Manhattan steps around a friendly unit are
uncovered after that unit enters the covered area. Revealed cells remain
explored for the current battle. Separate buildings can share one mask: entering
one disconnected group does not uncover another distant group.

This data never enters the encounter rules. It does not change passability,
movement range, targeting, AI knowledge, objectives, enemy turns, saves, or the
canonical battle hash. A client that does not implement the optional
presentation record draws the board fully visible and plays the same battle.
Removing every covered cell removes the optional object; resizing clips cells
outside the new map bounds. Broader gameplay fog of war—including sight
blockers, hidden enemies, per-player knowledge, night rules, and console
presentation—remains future work rather than an implied part of this field.

## Rules the schema cannot express

Everything below is enforced by the analyzers, the compiler, or both; the schema
cannot state any of it.

**Campaign flow.** Membership array order never defines execution order.
Conditional transition priorities are unique per node and the **lowest matching
value wins, independently of array order**. At most one conditionless fallback
per node, considered only when no condition matches. Cycles are structurally
valid but advance at most once per completed-node event. Conditions are closed
typed data over objective results, inventory quantities and typed world flags,
never expression strings, so a campaign's shape is provable by a validator that
runs no game code. An `objectiveResult` asks about exactly `victory` or
`defeat`: the schema types `result` as a free identifier because it was written
before the runtime had a vocabulary, and
`tests/fixtures/source_projects/invalid/campaign-flow-routing.json` pins both
analyzers and the compiler to the same two. `flow` is optional to the schema so
a campaign can be a portable registry, and **not** optional to a playable
package. A campaign holding no node has no node to enter, and the compiler
refuses it by name.

**Placements and objectives.** Placement identifiers are unique within their
encounter, and coordinates fall inside the referenced map. A `defeatTarget` or
`protectTarget` names its placement through `targetPlacementId`, which must be
on the board of every encounter naming that objective. **A placement that fields
a roster member is named by the member, not by the tile.** The character is who
the objective is about, and is the same character on every board. A placement
fielding nobody is named by its own `id`.

**The company.** Two members naming one unit type are two people: a member's
identity, not its type, carries a level, a wound and a death between battles. A
member's `id` is unique across `roster` and every node's `recruits` together.
**Persistent identities are assigned in authored order: `roster` first, then
each node's recruits in flow order.** The same content therefore always founds
the same company, and a save written by one run is read by the next. A campaign
stating no founding member is `empty_roster` and is refused rather than played
with an invented company.

**Local players.** A campaign's optional `playerMode` is its launch policy, not
a battle rule. `one` always launches one local control, `two` requires two, and
`choice` lets the players decide when they start. The chosen count then decides
whether authored Player 2 ownership is separate and whether opposing placements
with `minimumPlayers: 2` are fielded. Omitting the field means `one` in current
source. Migration from 1.2.0 writes it explicitly and infers `choice` when the
campaign already contains Player 2 ownership or two-player scaling. A full
editor control and combination guidance are planned for the 0.5 authoring pass.

**Specificities.** A `specificity` holds signed `stats` deltas over the class's
line and a `rangeBonus`. Deltas apply where earned level-up gains apply, one step
earlier, so an authored specificity and an earned gain stack rather than
replacing each other. A delta must land inside the range that stat's own
`statBlock` field admits:

| Diagnostic | When |
|---|---|
| `SOURCE_CAMPAIGN_STAT_DELTA_OUT_OF_RANGE` | the delta left the stat's range. Reported **only** when the member's unit type and its class both resolve: a delta whose base nothing states is an unresolved reference and is reported as one |
| `SOURCE_CAMPAIGN_STAT_DELTA_ZERO` | a delta of nought; leaving the stat out is how a member says nothing about it |
| `SOURCE_CAMPAIGN_SPECIFICITY_EMPTY` | a `specificity` holding neither a stat nor a `rangeBonus`. It claims a character is specific without saying how |

**The store.** `startingStore` is the company's shared store at founding; what
one character carries is their unit type's `startingItemIds`. A node's `grants`
is an **event**, not a statement of how much the store should hold: a node
reached again round a cycle grants again. One item identity appears once per
list; a second is `SOURCE_CAMPAIGN_GRANT_ITEM_DUPLICATE` at that entry's
`itemId`. Two nodes may grant the same item.

**Deployment.** A `deployment` states a region, a `capacity`, or both; one
stating neither is `SOURCE_CAMPAIGN_DEPLOYMENT_EMPTY`. The region states
*where*; ***who*** falls out of the placements already written. A first-side
placement inside the region is a default the player may move, one outside it is
fixed, so an author pins a character by placing them outside. Tiles must be on
the map, appear once, and hold at least one first-side placement
(`SOURCE_CAMPAIGN_DEPLOYMENT_TILE_DUPLICATE`, `…_OUT_OF_BOUNDS`,
`…_UNOCCUPIED`). `capacity` is a maximum rather than a quota: fewer is legal and
the engine never benches anybody to make a party fit. A cap at or above the
number of first-side placements can never refuse anybody and is
`SOURCE_CAMPAIGN_DEPLOYMENT_CAPACITY_UNREACHABLE`.

One deployment rule is **the compiler's alone**: every tile of the region must
be ground that *every* character the region arranges could stand on, because the
phase offers each of them every tile. The analyzers do not resolve a unit type
through its class to its crossings, and half of that rule in two places would be
worse than the whole of it in one.

**Naming.** A placement's `name` is what every client calls that character on
that board, and it is the only way anybody on the **second side** is named at
all. A character nobody named is called after their unit type, with an ordinal
appended only when the board holds more than one of that kind. Three
`line-captain` placements read `LINE CAPTAIN 1`, `2`, `3`; a lone one reads
`LINE CAPTAIN`. **The ordinal runs in ascending placement identity**, so a
console and Godot number a crowd the same way. A first-side placement naming
a `memberId` takes the roster's name; a `name` beside it is accepted and ignored.

Set `battleOnly: true` on a first-side placement to field an archetype for
this battle. Omit `memberId` and give the placement an ID distinct from the
campaign's heroes and later recruits. These allies carry their archetype's
starting gear, support the same `player` and `minimumPlayers` settings as
other allies, and deploy outside any cap on roster heroes.

**Talking.** A `talk` on a placement makes that character talkable on that board
and names the world flag raised when somebody talks them off it. Talking takes
them off the board **alive**: no defeat event, no experience, nobody recorded
dead. So an objective demanding their defeat **fails**, one demanding their
protection stays pending and can never fail, and one demanding the defeat of
every opponent is satisfied when the last has been defeated *or* has departed.
A kill objective and a talk mark on one character is a deliberate fork whose two
routes exclude each other.

**Arrivals.** `round` is at least two. The first round is the one the battle
opens in, and somebody there when it opens is an ordinary placement. `every` and
`times` are authored together or not at all. An arriving tile is judged in
bounds and passable, but **not** against the tiles other placements hold: a
character arriving on the sixth round does not share the board with the opening
arrangement, so two waves may name one tile. Where the tile is held when the
round comes, the engine stands the character on the nearest one it could stand
on. A placement naming a `memberId` may not also arrive
(`SOURCE_CAMPAIGN_ARRIVAL_MEMBER`): who takes the field counts against the
deployment capacity, and somebody absent at the opening is neither fielded nor
withheld.

## Omission is not a default

Across every optional field (presentation choices, `defaultTurnOrder`,
`characterLoss`, `deployment`, `talk`, `arrival`), omitted, empty and explicitly
written are three different states, and readers never write a default into a
project merely by opening it. A no-edit round trip leaves an absent field
absent. A value a menu does not hold is **refused** rather than replaced, with
`invalid_value` at that field's own path, because a reader that quietly drew the
default would hide the mistake.

The compiled package follows: a section is written only when some record
authors the thing, so a project naming nothing compiles to the bytes it always
did, down to the records not being there. Two consequences worth knowing:

- **Required versus optional sections.** Talks and arrivals are *required*
  sections: a runtime that skipped one would play a different battle, so it
  declines the package instead. Placement names are optional, because a runtime
  skipping them draws the same battle under a derived name.
- **Positional tails.** `characterLoss` and `invulnerableForTesting` ride one
  two-byte tail on the campaign record, appended after the member
  specificities. Because the tails before it are positional, a project that
  states a loss rule and authors no specificities writes a specificity count of
  zero to hold the tail's place.

## Script bindings are inert

A binding is typed authoring-time data: an owner-local slot, an expected future
API version, a lexically validated relative path, an entry-point name and closed
typed parameter values. It is not source code, a module, a command line or an
expression. Editors and validators may display, preserve, index, rename and
validate bindings, and **must never execute them** or interpret parameter
strings as HTML, JavaScript, URLs, templates, filesystem paths or shell
commands. `apiVersion` records an expectation for a future contract, not current
executability.

**Version `1.0.0` defines no package signing, author identity, provenance,
sandboxing, permission grants or native-plugin loading, and no security
guarantee for future capability implementations.** Those need separate threat
models and durable contracts first. Until then script bindings must not be
presented as signed, authenticated, safe-to-execute, or as an extension
mechanism for arbitrary project code.

### Shops before battles

An encounter node may carry `shop: {offers: [...]}` in a campaign with
`inventoryMode: "carried"`. Each offer has a stable `id`, exactly one `itemId`
or `weaponId`, and a gold `price` from 1 to 32767. Optional `stock` is from 1
to 65535; omitted stock is unlimited. A shop has 1 to 32 offers, and their IDs are
unique within the node. Keep those IDs when editing or reordering a shop:
finite stock is remembered for the campaign, battle and offer together.

A purchase gives one physical copy to the chosen living recruited hero. Gold,
capacity and remaining stock are checked together; a refused purchase changes
none of them. Weapon affinities govern use, not possession. Healing potions
are ordinary items with `kind: "restore"` and an authored `power`.

The 0.6 schema upgrade preserves any authored shops, stock, prices and
inventory settings, including when those fields are absent.

### Tracked starting weapons

A member in a carried-inventory campaign can declare `startingWeaponCopies`.
Each entry names a campaign-unique copy `id`, a `weaponId` and remaining
`uses` from 0 to 65535. These copies join the ordinary starting weapons when
the member is recruited and count toward the same pack capacity. They keep
their identities when transferred between members and can remain in a pack
after reaching zero uses. Packages with tracked weapons require a player
with support for weapon condition.
