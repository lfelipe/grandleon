# SPDX-License-Identifier: MIT
class_name GrandleonTerrainSceneSelector
extends RefCounted

const CARDINAL_OFFSETS := [
	Vector2i.UP, Vector2i.RIGHT, Vector2i.DOWN, Vector2i.LEFT
]
const FAMILY_BY_KIND := [
	"wetland", "built", "woodland", "upland", "dryland", "upland",
	"wetland", "upland", "built", "field", "field", "woodland", "built"
]


static func keep_bounds(terrain_features: Array, width: int, height: int) -> Rect2i:
	if width <= 0 or height <= 0: return Rect2i()
	var minimum := Vector2i(width, height)
	var maximum := Vector2i(-1, -1)
	for index in mini(width * height, terrain_features.size()):
		if not str(terrain_features[index]).begins_with("castle_"):
			continue
		var cell := Vector2i(index % width, index / width)
		minimum.x = mini(minimum.x, cell.x)
		minimum.y = mini(minimum.y, cell.y)
		maximum.x = maxi(maximum.x, cell.x)
		maximum.y = maxi(maximum.y, cell.y)
	if maximum.x < minimum.x or maximum.y < minimum.y:
		return Rect2i()
	var candidate := Rect2i(minimum, maximum - minimum + Vector2i.ONE)

	# The current art is authored for Steel and Cedar's exact connected keep:
	# a 6x6 shell, two west-facing doors, a 4x4 chamber and a two-cell dais.
	# A partial or differently shaped feature remains ordinary terrain instead
	# of receiving a misleading structure that could hide playable cells.
	if candidate.size != Vector2i(6, 6):
		return Rect2i()
	for local_y in 6:
		for local_x in 6:
			var expected := "castle_floor"
			if local_y in [0, 5] or local_x == 5 or (local_x == 0 and local_y in [1, 4]):
				expected = "castle_wall"
			elif local_x == 0:
				expected = "castle_door"
			elif local_x == 4 and local_y in [2, 3]:
				expected = "castle_dais"
			var cell := candidate.position + Vector2i(local_x, local_y)
			var index := cell.y * width + cell.x
			if index < 0 or index >= terrain_features.size() or str(terrain_features[index]) != expected:
				return Rect2i()
	return candidate


static func select(
	binding: Variant, x: int, y: int, terrain_kind: int,
	cluster_context := {}
) -> Dictionary:
	var candidates: Array = [binding]
	if binding is Dictionary:
		var configured: Variant = binding.get("variants", [])
		if configured is Array:
			for candidate: Variant in configured:
				if candidate is String or candidate is Dictionary:
					candidates.append(candidate)
	var same_mask := int(cluster_context.get("same_mask", 0))
	var family_mask := int(cluster_context.get("family_mask", 0))
	var hash_value := (
		x * 17 + y * 31 + terrain_kind * 13
		+ same_mask * 7 + family_mask * 11
	)
	var index := ((hash_value % candidates.size()) + candidates.size()) % candidates.size()
	var selected := decode(candidates[index])
	selected.variant_index = index
	return selected


static func cluster_context(
	terrain: Array, width: int, height: int,
	x: int, y: int, terrain_kind: int
) -> Dictionary:
	var same_mask := 0
	var family_mask := 0
	var same_neighbours := 0
	var family_neighbours := 0
	var family := _family(terrain_kind)
	for direction in CARDINAL_OFFSETS.size():
		var offset: Vector2i = CARDINAL_OFFSETS[direction]
		var nx := x + offset.x
		var ny := y + offset.y
		if nx < 0 or ny < 0 or nx >= width or ny >= height:
			continue
		var index := ny * width + nx
		if index < 0 or index >= terrain.size():
			continue
		var adjacent := _safe_kind(int(terrain[index]))
		var bit := 1 << direction
		if adjacent == terrain_kind:
			same_mask |= bit
			same_neighbours += 1
		if _family(adjacent) == family:
			family_mask |= bit
			family_neighbours += 1
	var hash_value := (
		x * 73 + y * 151 + terrain_kind * 37
		+ same_mask * 19 + family_mask * 29
	)
	var variation := ((hash_value % 4) + 4) % 4
	return {
		"same_mask": same_mask,
		"family_mask": family_mask,
		"same_neighbours": same_neighbours,
		"family_neighbours": family_neighbours,
		"interior": same_mask == 15,
		"family_interior": family_mask == 15,
		"family": family,
		"variation": variation,
	}


static func decode(binding: Variant) -> Dictionary:
	if binding is Dictionary:
		return {
			"scene": String(binding.get("scene", "")),
			"rotation_y": deg_to_rad(float(binding.get("rotationYDegrees", 0.0))),
		}
	return {"scene": String(binding), "rotation_y": 0.0}


static func _safe_kind(kind: int) -> int:
	return 9 if kind == 255 else clampi(kind, 0, FAMILY_BY_KIND.size() - 1)


static func _family(kind: int) -> String:
	return String(FAMILY_BY_KIND[_safe_kind(kind)])
