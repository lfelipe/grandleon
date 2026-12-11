# SPDX-License-Identifier: MIT
extends RefCounted

# Two-cell-square scenery shares the house footprint. Keep every solid part
# inside that footprint; neighbouring roads remain clear.
const StoneKeep = preload("res://scripts/stone_keep.gd")
var console_detail := false
var materials := {}
var meshes := {}
var patterned_textures := {}

func build(parent: Node3D, kind: String, variation: int) -> Node3D:
	var root := Node3D.new()
	root.name = kind.to_pascal_case()
	root.set_meta("landmark_style", kind)
	parent.add_child(root)
	match kind:
		"abandoned_cart": _cart(root, variation)
		"village_well": _well(root)
		"watchtower": _tower(root, variation)
		"walled_garden": _garden(root, variation)
		"village_house": _house(root, variation)
	return root

func _material(name: String, colour: String, masonry := false) -> StandardMaterial3D:
	if materials.has(name): return materials[name]
	var value := StandardMaterial3D.new()
	value.albedo_color = Color(colour)
	value.roughness = 0.96
	if masonry:
		StoneKeep.apply_masonry(value)
		value.uv1_scale = Vector3(2, 2, 1)
	elif name.contains("roof") or name.contains("wood") or name == "bucket":
		value.albedo_texture = _patterned_texture(name.contains("roof"))
	materials[name] = value
	return value

func _patterned_texture(roof: bool) -> Texture2D:
	if not patterned_textures.has(roof):
		var path := "res://art/materials/roof_shingles.png" if roof else "res://art/materials/timber_planks.png"
		if ResourceLoader.exists(path, "Texture2D"):
			var loaded := ResourceLoader.load(path, "Texture2D")
			if loaded is Texture2D:
				patterned_textures[roof] = loaded
				return loaded as Texture2D
		var image := Image.create(64, 64, false, Image.FORMAT_RGB8)
		for y in 64:
			for x in 64:
				var seam := (y % 8 == 0 or posmod(x + (y / 8 % 2) * 8, 16) == 0) if roof else x % 16 == 0
				var grain := float(posmod(x * 13 + y * 29, 11)) * 0.009
				var shade := 0.63 + grain if seam else 0.85 + grain
				image.set_pixel(x, y, Color(shade, shade, shade))
		image.generate_mipmaps()
		patterned_textures[roof] = ImageTexture.create_from_image(image)
	return patterned_textures[roof]

func _box(parent: Node3D, at: Vector3, dimensions: Vector3, material: Material) -> MeshInstance3D:
	var node := MeshInstance3D.new()
	var key := "box:%s" % dimensions
	if not meshes.has(key):
		var shape := BoxMesh.new()
		shape.size = dimensions
		meshes[key] = shape
	var mesh: BoxMesh = meshes[key]
	node.mesh = mesh
	node.position = at
	node.material_override = material
	parent.add_child(node)
	return node

func _cylinder(parent: Node3D, at: Vector3, radius: float, height: float, material: Material) -> MeshInstance3D:
	var node := MeshInstance3D.new()
	var key := "cylinder:%s:%s" % [radius, height]
	if not meshes.has(key):
		var shape := CylinderMesh.new()
		shape.top_radius = radius
		shape.bottom_radius = radius
		shape.height = height
		shape.radial_segments = 16
		shape.rings = 0
		meshes[key] = shape
	var mesh: CylinderMesh = meshes[key]
	node.mesh = mesh
	node.position = at
	node.material_override = material
	parent.add_child(node)
	return node

func _ring(parent: Node3D, at: Vector3, inner: float, outer: float, material: Material) -> MeshInstance3D:
	var node := MeshInstance3D.new()
	var key := "ring:%s:%s" % [inner, outer]
	if not meshes.has(key):
		var shape := TorusMesh.new()
		shape.inner_radius = inner
		shape.outer_radius = outer
		shape.rings = 16
		shape.ring_segments = 8
		meshes[key] = shape
	var mesh: TorusMesh = meshes[key]
	node.mesh = mesh
	node.position = at
	node.material_override = material
	parent.add_child(node)
	return node

func _wheel(parent: Node3D, at: Vector3, fallen := false) -> void:
	var wheel := Node3D.new()
	parent.add_child(wheel)
	wheel.position = at
	if not fallen: wheel.rotation.x = PI * 0.5
	_ring(wheel, Vector3.ZERO, 0.20, 0.26, _material("iron", "45423d"))
	var hub := _material("hub", "68503a")
	if console_detail:
		_box(wheel, Vector3.ZERO, Vector3(0.12, 0.12, 0.12), hub)
	else:
		_cylinder(wheel, Vector3.ZERO, 0.065, 0.12, hub)
	var spoke_count := 2 if console_detail else 4
	for index in spoke_count:
		var spoke := _box(wheel, Vector3.ZERO, Vector3(0.43, 0.035, 0.035), _material("wood", "886846"))
		spoke.rotation.y = index * PI / spoke_count

func _cart(root: Node3D, variation: int) -> void:
	var wood := _material("wood", "886846")
	var dark := _material("dark_wood", "503c2c")
	var bed := Node3D.new()
	root.add_child(bed)
	bed.position.y = 0.42
	bed.rotation.z = -0.09 if variation % 2 == 0 else 0.07
	if console_detail:
		_box(bed, Vector3.ZERO, Vector3(1.005, 0.07, 0.73), wood)
	else:
		for index in 6:
			_box(bed, Vector3((index - 2.5) * 0.17, 0, 0), Vector3(0.155, 0.07, 0.73), wood)
	for z in [-0.36, 0.36]:
		for layer in 3:
			_box(bed, Vector3(0, 0.12 + layer * 0.09, z), Vector3(1.08, 0.075, 0.055), wood)
	for x in [-0.45, 0.45]:
		_box(bed, Vector3(x, 0.17, 0.34), Vector3(0.055, 0.49, 0.07), dark)
		_box(bed, Vector3(x, 0.17, -0.34), Vector3(0.055, 0.49, 0.07), dark)
		_box(root, Vector3(x, 0.29, 0), Vector3(0.07, 0.07, 1.0), dark)
		_wheel(root, Vector3(x, 0.26, -0.49))
	_wheel(root, Vector3(0.45, 0.26, 0.49))
	_wheel(root, Vector3(-0.52, 0.065, 0.65), true)
	for z in [-0.20, 0.20]:
		var shaft := _box(root, Vector3(0.67, 0.32, z), Vector3(0.51, 0.05, 0.05), dark)
		shaft.rotation.z = -0.18
	# Cargo belongs in the cart's bed, with a spare cask beside the broken
	# wheel. Nothing extends into the neighbouring playable road.
	_crate(bed, Vector3(-0.22, 0.21, -0.06), 0.34)
	_crate(bed, Vector3(0.22, 0.15, 0.10), 0.22)
	_cylinder(root, Vector3(0.56, 0.16, -0.67), 0.15, 0.32, _material("cask", "94734b"))
	if not console_detail:
		_ring(root, Vector3(0.56, 0.25, -0.67), 0.145, 0.16, _material("iron", "45423d"))
	for index in 3:
		var plank := _box(root, Vector3(-0.48 + index * 0.31, 0.04, -0.72), Vector3(0.42, 0.045, 0.08), wood)
		plank.rotation.y = 0.3 + index * 0.5

func _crate(root: Node3D, at: Vector3, size: float) -> void:
	var wood := _material("crate_wood", "a08352")
	_box(root, at, Vector3(size, size, size), wood)
	if console_detail:
		return
	var edge := _material("crate_edges", "594831")
	for side in [-1.0, 1.0]:
		_box(root, at + Vector3(0, side * size * 0.35, size * 0.51), Vector3(size, size * 0.10, 0.025), edge)
		_box(root, at + Vector3(size * 0.51, 0, side * size * 0.35), Vector3(0.025, size, size * 0.10), edge)


func _well(root: Node3D) -> void:
	var stone := _material("stone", "a79b86", true)
	var wood := _material("dark_wood", "503c2c")
	_cylinder(root, Vector3(0, 0.025, 0), 0.51, 0.05, _material("well_depth", "172729"))
	var courses := 2 if console_detail else 3
	var stones := 8 if console_detail else 12
	for layer in courses:
		for index in stones:
			var angle := (index + 0.5 * (layer % 2)) * TAU / float(stones)
			var block := _box(root, Vector3(cos(angle) * 0.40, 0.12 + layer * (0.22 if console_detail else 0.15), sin(angle) * 0.40), Vector3(0.30 if console_detail else 0.205, 0.20 if console_detail else 0.14, 0.15), stone)
			block.rotation.y = -angle + PI * 0.5
	for x in [-0.57, 0.57]:
		_box(root, Vector3(x, 0.70, 0), Vector3(0.095, 1.40, 0.095), wood)
	_box(root, Vector3(0, 1.35, 0), Vector3(1.30, 0.10, 0.10), wood)
	for side: float in [-1.0, 1.0]:
		var sunward := side > 0.0
		var roof := _box(root, Vector3(0, 1.43, side * 0.22), Vector3(1.40, 0.075, 0.49),
			_material("roof_lit" if sunward else "roof_shaded", "946343" if sunward else "684632"))
		roof.rotation.x = side * 0.39
	var axle := _cylinder(root, Vector3(0, 0.95, 0), 0.055, 1.2, wood)
	axle.rotation.z = PI * 0.5
	_cylinder(root, Vector3(0.07, 0.70, 0), 0.012, 0.48, _material("rope", "b9a77c"))
	_cylinder(root, Vector3(0.07, 0.46, 0), 0.10, 0.16, _material("bucket", "70583f"))
	for index in 5:
		var p := Vector3(cos(index * 1.4) * 0.70, 0.025, sin(index * 1.4) * 0.70)
		_box(root, p, Vector3(0.22, 0.05, 0.17), stone)

func _tower(root: Node3D, variation: int) -> void:
	var stone := _material("stone", "a79b86", true)
	_cylinder(root, Vector3(0, 0.70, 0), 0.65, 1.40, stone)
	_ring(root, Vector3(0, 1.42, 0), 0.50, 0.72, stone)
	# Short curtains physically join this gate tower to the adjoining east wall.
	for z in [-0.50, 0.50]:
		_box(root, Vector3(0.69, 0.35, z), Vector3(0.58, 0.70, 0.16), stone)

	_cylinder(root, Vector3(0, 1.43, 0), 0.48, 0.035, _material("floor", "62584a"))
	for index in 8:
		var angle := index * TAU / 8.0
		var tooth := _box(root, Vector3(cos(angle) * 0.59, 1.64, sin(angle) * 0.59), Vector3(0.24, 0.31, 0.20), stone)
		tooth.rotation.y = -angle
	# Recesses read as slits rather than large modern windows.
	_box(root, Vector3(0, 0.92, 0.653), Vector3(0.08, 0.30, 0.008), _material("slit", "2c2c2a"))
	_box(root, Vector3(0.653, 0.87, 0), Vector3(0.008, 0.25, 0.08), _material("slit", "2c2c2a"))
	var banner := Node3D.new()
	banner.position = Vector3(-0.23, 1.33, 0.66)
	banner.set_meta("ambient_cloth", true)
	root.add_child(banner)
	_box(banner, Vector3(0, -0.21, 0), Vector3(0.19, 0.42, 0.025), _material("banner_%d" % (variation % 2), "6b4538" if variation % 2 == 0 else "586b55"))

func _garden(root: Node3D, variation: int) -> void:
	var stone := _material("garden_stone", "8b8776", true)
	_box(root, Vector3(0, 0.025, 0), Vector3(1.70, 0.05, 1.70), _material("earth", "5d5140"))
	for side in [-1.0, 1.0]:
		_box(root, Vector3(side * 0.81, 0.24, 0), Vector3(0.16, 0.48, 1.78), stone)
	_box(root, Vector3(0, 0.24, -0.81), Vector3(1.78, 0.48, 0.16), stone)
	if not meshes.has("leaf"):
		var leaf := SphereMesh.new()
		leaf.radial_segments = 12
		leaf.rings = 6
		meshes["leaf"] = leaf
	for row in 3:
		_box(root, Vector3(0, 0.055, (row - 1) * 0.42), Vector3(1.30, 0.04, 0.27), _material("soil", "463d30"))
		for column in 3:
			for layer in (1 if console_detail else 3):
				var leaf := MeshInstance3D.new()
				leaf.mesh = meshes["leaf"]
				leaf.material_override = _material("crop_%d" % (layer % 2), "83945d" if layer % 2 else "566c44")
				leaf.position = Vector3((column - 1) * 0.40, 0.10 + layer * 0.03, (row - 1) * 0.42)
				leaf.scale = Vector3(0.27 - layer * 0.035, 0.10, 0.18)
				leaf.rotation.y = layer * 1.7 + variation
				root.add_child(leaf)
	var wood := _material("dark_wood", "503c2c")
	for x in [-0.58, 0.58]:
		_box(root, Vector3(x, 0.41, -0.63), Vector3(0.045, 0.76, 0.045), wood)
	for y in [0.35, 0.63]:
		_box(root, Vector3(0, y, -0.63), Vector3(1.32, 0.035, 0.035), wood)

func build_wall(parent: Node3D, neighbours: Array[bool]) -> Node3D:
	var wall := Node3D.new()
	wall.set_meta("landmark_style", "town_wall")
	parent.add_child(wall)
	var stone := _material("wall_stone", "948d7b", true)
	_box(wall, Vector3(0, 0.39, 0), Vector3(0.23, 0.78, 0.23), stone)
	if not neighbours.has(true): neighbours = [true, false, true, false]
	for index in 4:
		if not neighbours[index]: continue
		var direction := Vector3(0, 0, -1).rotated(Vector3.UP, -index * PI * 0.5)
		var size := Vector3(0.16, 0.70, 0.50) if index % 2 == 0 else Vector3(0.50, 0.70, 0.16)
		_box(wall, direction * 0.25 + Vector3(0, 0.35, 0), size, stone)
		_box(wall, direction * 0.25 + Vector3(0, 0.73, 0), Vector3(size.x + (0.05 if index % 2 == 0 else 0.0), 0.08, size.z + (0.05 if index % 2 else 0.0)), stone)
	var moss := _material("wall_moss", "69764c")
	for side in [-1.0, 1.0]:
		_box(wall, Vector3(side * 0.13, 0.055, 0.05), Vector3(0.11, 0.11, 0.24), moss)
	return wall

func _house(root: Node3D, variation: int) -> void:
	var plaster := _material("plaster", "c5b597")
	var timber := _material("dark_wood", "503c2c")
	var roof := _material("house_roof_%d" % variation, "86543c" if variation % 2 == 0 else "78553d")
	_box(root, Vector3(0, 0.65, 0), Vector3(1.42, 1.30, 1.24), plaster)
	var gable := MeshInstance3D.new()
	var prism := PrismMesh.new()
	prism.size = Vector3(1.42, 0.45, 1.24)
	gable.mesh = prism
	gable.position.y = 1.49
	gable.material_override = plaster
	root.add_child(gable)

	for x in [-0.67, 0.0, 0.67]:
		_box(root, Vector3(x, 0.64, 0.635), Vector3(0.065, 1.28, 0.05), timber)
	for y in [0.10, 0.68, 1.27]:
		_box(root, Vector3(0, y, 0.635), Vector3(1.42, 0.065, 0.05), timber)
	for side in [-1.0, 1.0]:
		var tile := _box(root, Vector3(side * 0.40, 1.49, 0), Vector3(0.94, 0.08, 1.55), roof)
		tile.rotation.z = -side * 0.48
	_box(root, Vector3(-0.29, 0.30, 0.65), Vector3(0.27, 0.58, 0.04), timber)
	var hearth_win := _material("window", "a87c42")
	hearth_win.emission_enabled = true
	hearth_win.emission = Color("ffb854")
	hearth_win.emission_energy_multiplier = 0.75
	for x in [-0.31, 0.31]:
		_box(root, Vector3(x, 0.98, 0.65), Vector3(0.22, 0.26, 0.04), hearth_win)
	_box(root, Vector3(0.39, 1.62, -0.28), Vector3(0.21, 0.62, 0.23), _material("chimney", "9b917d", true))
	# The fixed console cameras see the opposite facade to Godot's cutouts.
	# Give every visible wall architectural detail instead of a blank box.
	for x in [-0.67, 0.0, 0.67]:
		_box(root, Vector3(x, 0.64, -0.635), Vector3(0.065, 1.28, 0.05), timber)
	for y in [0.10, 0.68, 1.27]:
		_box(root, Vector3(0, y, -0.635), Vector3(1.42, 0.065, 0.05), timber)
	for x in [-0.31, 0.31]:
		_box(root, Vector3(x, 0.98, -0.65), Vector3(0.22, 0.26, 0.04), hearth_win)
	for side in [-1.0, 1.0]:
		_box(root, Vector3(side * 0.72, 0.96, 0.15), Vector3(0.04, 0.26, 0.22), hearth_win)
		_box(root, Vector3(side * 0.72, 0.68, 0), Vector3(0.04, 0.06, 1.24), timber)
