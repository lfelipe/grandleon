# SPDX-License-Identifier: MIT
extends RefCounted

var leaf_mesh: ArrayMesh
var snow_mesh: ArrayMesh
var rock_mesh: ArrayMesh
var branch_mesh: CylinderMesh
var foliage_texture: Texture2D
var bark_texture: Texture2D
var foliage_normal: ImageTexture
var bark_normal: ImageTexture
var grass_blades := 24
var materials: Dictionary = {}
var grass_mesh: ArrayMesh
var motion_enabled := true
var theme := 0
var _grass_chunks: Dictionary = {}
var _border_tree_chunks: Dictionary = {}
const LEAF_TONES := [
	[Color("547443"), Color("627b43"), Color("426b49"), Color("647e4c")],
	[Color("b46c38"), Color("a87e3e"), Color("93533b"), Color("b58a4d")],
	[Color("c2d0c9"), Color("aabeb5"), Color("cdd6ce"), Color("b3c5c0")],
	[Color("62604c"), Color("72634e"), Color("504f46"), Color("7c725c")],
]


func set_theme(value: int) -> void:
	value = clampi(value, 0, LEAF_TONES.size() - 1)
	if theme != value:
		theme = value
		materials.clear()


func _init() -> void:
	var mobile := OS.has_feature("android")
	var tree := Engine.get_main_loop() as SceneTree
	var settings := tree.root.get_node_or_null(^"RenderQuality") if tree != null else null
	var quality: Dictionary = settings.profile(settings.effective()) if mobile and settings != null else {}
	var tree_lod: Vector2i = quality.get("tree_lod", Vector2i(16, 8))
	grass_blades = int(quality.get("grass_blades", 24))
	leaf_mesh = _weathered_sphere(0.12, 713, tree_lod.x, tree_lod.y)
	snow_mesh = _weathered_sphere(0.08, 713, 8, 4)
	rock_mesh = _weathered_sphere(0.29, 491)
	branch_mesh = CylinderMesh.new()
	branch_mesh.bottom_radius = 1.0
	branch_mesh.top_radius = 0.65
	branch_mesh.height = 1.0
	branch_mesh.radial_segments = 10
	branch_mesh.rings = 0
	foliage_texture = _authored_or_grain_texture("res://art/materials/foliage_canopy.png", false)
	bark_texture = _authored_or_grain_texture("res://art/materials/tree_bark.png", true)
	if not mobile:
		foliage_normal = _grain_normal(foliage_texture)
		bark_normal = _grain_normal(bark_texture)
	grass_mesh = ArrayMesh.new()
	var arrays := []
	arrays.resize(Mesh.ARRAY_MAX)
	arrays[Mesh.ARRAY_VERTEX] = PackedVector3Array([Vector3(-0.08, 0, 0), Vector3(0.08, 0, 0), Vector3(-0.045, 0.55, 0.03), Vector3(0.045, 0.55, 0.03), Vector3(0.11, 1, 0.09)])
	arrays[Mesh.ARRAY_NORMAL] = PackedVector3Array([Vector3.UP, Vector3.UP, Vector3.UP, Vector3.UP, Vector3.UP])
	arrays[Mesh.ARRAY_TEX_UV] = PackedVector2Array([Vector2(0, 0), Vector2(1, 0), Vector2(0, 0.55), Vector2(1, 0.55), Vector2(0.5, 1)])
	arrays[Mesh.ARRAY_INDEX] = PackedInt32Array([0, 2, 1, 1, 2, 3, 2, 4, 3])
	grass_mesh.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES, arrays)


func _weathered_sphere(strength: float, seed_value: int, segments := 16, rings := 8) -> ArrayMesh:
	var sphere := SphereMesh.new()
	sphere.radial_segments = segments
	sphere.rings = rings
	var arrays := sphere.surface_get_arrays(0)
	var vertices: PackedVector3Array = arrays[Mesh.ARRAY_VERTEX]
	var noise := FastNoiseLite.new()
	noise.seed = seed_value
	noise.frequency = 4.0
	for i in vertices.size():
		var p := vertices[i]
		var amount := 1.0 + noise.get_noise_3dv(p) * strength
		vertices[i] = p * Vector3(amount, 1.0 + (amount - 1.0) * 0.7, amount)
	arrays[Mesh.ARRAY_VERTEX] = vertices
	var mesh := ArrayMesh.new()
	mesh.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES, arrays)
	return mesh


func _authored_or_grain_texture(path: String, bark: bool) -> Texture2D:
	if ResourceLoader.exists(path, "Texture2D"):
		var loaded := ResourceLoader.load(path, "Texture2D")
		if loaded is Texture2D:
			return loaded as Texture2D
	return _grain_texture(bark)


func _grain_texture(bark: bool) -> ImageTexture:
	var image := Image.create(128, 128, false, Image.FORMAT_RGB8)
	var noise := FastNoiseLite.new()
	noise.seed = 318 if bark else 875
	noise.frequency = 0.075
	for y in 128:
		for x in 128:
			var value := 0.80 + noise.get_noise_2d(x * (2.5 if bark else 1.0), y * (0.35 if bark else 1.0)) * 0.24
			if not bark:
				value += noise.get_noise_2d(x * 3.0, y * 3.0) * 0.10
			image.set_pixel(x, y, Color(value, value, value))
	image.generate_mipmaps()
	return ImageTexture.create_from_image(image)


func _grain_normal(texture: Texture2D) -> ImageTexture:
	var height := texture.get_image()
	if height == null:
		return null
	if height.is_compressed():
		height = height.duplicate()
		height.decompress()
	height.bump_map_to_normal_map(2.0)
	height.generate_mipmaps()
	return ImageTexture.create_from_image(height)


func _material(key: String, colour: Color, bark := false) -> StandardMaterial3D:
	if not materials.has(key):
		var material := StandardMaterial3D.new()
		material.albedo_color = colour
		material.albedo_texture = bark_texture if bark else foliage_texture
		material.normal_texture = bark_normal if bark else foliage_normal
		material.normal_enabled = material.normal_texture != null
		material.normal_scale = 0.24
		material.roughness = 0.94
		materials[key] = material
	return materials[key]


func _batch(parent: Node3D, mesh: Mesh, transforms: Array[Transform3D], material: Material, shadows := true) -> void:
	var multimesh := MultiMesh.new()
	multimesh.transform_format = MultiMesh.TRANSFORM_3D
	multimesh.mesh = mesh
	multimesh.instance_count = transforms.size()
	for i in transforms.size():
		multimesh.set_instance_transform(i, transforms[i])
	var instance := MultiMeshInstance3D.new()
	instance.multimesh = multimesh
	instance.material_override = material
	if mesh == grass_mesh or not shadows:
		instance.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
	parent.add_child(instance)


func tree(parent: Node3D, seed_value: int, orchard := false, woodland_neighbours := 2,
		border_height := NAN) -> Node3D:
	var variation := posmod(seed_value, 4)
	var phase := float(posmod(seed_value * 73, 360)) * PI / 180.0
	var scale_value := 0.88 + float(posmod(seed_value * 19, 29)) * 0.01
	var crown := 1.0
	var stature := 1.0
	if not orchard:
		crown = [0.80, 1.18, 0.92, 1.05][variation]
		stature = [1.11, 0.90, 1.23, 1.02][variation]
		stature *= 0.76 if woodland_neighbours <= 1 else 1.10 if woodland_neighbours >= 4 else 1.0
	var tree_scale := Vector3(crown, stature, crown) * scale_value
	var branches: Array[Transform3D] = []
	var leaves: Array[Transform3D] = []
	var height := 0.68 if orchard else 0.83
	branches.append(Transform3D(Basis.IDENTITY.scaled(Vector3(0.055, height, 0.055)), Vector3(0, height * 0.5, 0)))
	for i in (6 if orchard else 10):
		var level := float(i / 3)
		var angle := phase + float(i) * 2.4
		var spread := 0.20 if orchard else 0.24 - level * 0.045
		if theme >= 2:
			spread = 0.29 - level * 0.025
		var end := Vector3(cos(angle) * spread, 0.57 + level * (0.06 if orchard else 0.16), sin(angle) * spread)
		var start := Vector3(0, 0.32 + level * 0.10, 0)
		var delta := end - start
		var basis := Basis(Quaternion(Vector3.UP, delta.normalized())) * Basis.from_scale(Vector3(0.019, delta.length(), 0.019))
		branches.append(Transform3D(basis, (start + end) * 0.5))
		if theme >= 2:
			for side in [-1.0, 1.0]:
				var fork_angle: float = angle + float(side) * 0.65
				var tip := end + Vector3(cos(fork_angle) * 0.17, 0.13, sin(fork_angle) * 0.17)
				var twig := tip - end
				var twig_basis := Basis(Quaternion(Vector3.UP, twig.normalized())) * Basis.from_scale(Vector3(0.010, twig.length(), 0.010))
				branches.append(Transform3D(twig_basis, (end + tip) * 0.5))
				if theme == 2:
					var snow := Basis(Vector3.UP, -fork_angle) * Basis.from_scale(Vector3(0.18, 0.022, 0.055))
					leaves.append(Transform3D(snow, (end + tip) * 0.5 + Vector3(0, 0.02, 0)))
			continue
		var size := Vector3(0.56, 0.48, 0.52) if orchard else Vector3(0.55 - level * 0.075, 0.43 - level * 0.045, 0.51 - level * 0.065)
		leaves.append(Transform3D(Basis(Vector3.UP, angle) * Basis.from_scale(size), end + Vector3(0, 0.13, 0)))
	if theme < 2:
		leaves.append(Transform3D(Basis.IDENTITY.scaled(Vector3(0.48, 0.45, 0.44) if orchard else Vector3(0.30, 0.42, 0.28)), Vector3(0, 0.87 if orchard else 1.12, 0)))
	var tones: Array = LEAF_TONES[theme]
	var bark: Color = [Color("65503b"), Color("65503b"), Color("646663"), Color("47413b")][theme]
	if not is_nan(border_height):
		var world := parent.transform * Transform3D(Basis.from_scale(tree_scale), Vector3.UP * border_height)
		_queue_border_tree(world, 0, branches, bark)
		if not leaves.is_empty():
			_queue_border_tree(world, variation + 1, leaves, tones[variation])
		return null
	var tree_root := Node3D.new()
	tree_root.set_meta("ambient_tree", true)
	tree_root.scale = tree_scale
	parent.add_child(tree_root)
	_batch(tree_root, branch_mesh, branches, _material("bark", bark, true))
	if not leaves.is_empty():
		_batch(tree_root, snow_mesh if theme == 2 else leaf_mesh, leaves, _material("leaves_%d" % variation, tones[variation]))
	return tree_root


func _queue_border_tree(world: Transform3D, palette: int, parts: Array[Transform3D], colour: Color) -> void:
	var page := Vector3i(floori(world.origin.x / 6.0), floori(world.origin.z / 6.0), palette)
	var key := "border_tree_%d" % palette
	if not materials.has(key):
		var material := ShaderMaterial.new()
		material.shader = preload("res://shaders/border_trees.gdshader")
		material.set_shader_parameter("tree_colour", colour)
		material.set_shader_parameter("grain", bark_texture if palette == 0 else foliage_texture)
		material.set_shader_parameter("motion_strength", 1.0 if motion_enabled else 0.0)
		materials[key] = material
	if not _border_tree_chunks.has(page):
		var batch: Array[Transform3D] = []
		_border_tree_chunks[page] = batch
	var batch: Array[Transform3D] = _border_tree_chunks[page]
	for part in parts:
		batch.append(world * part)


func flush_border_trees(parent: Node3D) -> void:
	for page: Vector3i in _border_tree_chunks:
		var mesh: Mesh = branch_mesh if page.z == 0 else snow_mesh if theme == 2 else leaf_mesh
		_batch(parent, mesh, _border_tree_chunks[page], materials["border_tree_%d" % page.z], false)
	_border_tree_chunks.clear()


func seasonal_cutout(texture: Texture2D, season := -1) -> ShaderMaterial:
	if season < 0:
		season = theme
	var key := "seasonal_cutout_%d_%d" % [texture.get_instance_id(), season]
	if not materials.has(key):
		var material := ShaderMaterial.new()
		material.shader = preload("res://shaders/seasonal_cutout.gdshader")
		material.set_shader_parameter("source_texture", texture)
		material.set_shader_parameter("season", season)
		materials[key] = material
	return materials[key]


func rock(parent: Node3D, at: Vector3, size: Vector3, seed_value: int) -> void:
	var instance := MeshInstance3D.new()
	instance.mesh = rock_mesh
	instance.position = at
	instance.scale = size
	instance.rotation.y = float(posmod(seed_value * 71, 360)) * PI / 180.0
	var tones := [Color("797b71"), Color("777d7b"), Color("887e6c")]
	if theme == 2:
		tones = [Color("a4b0b0"), Color("929fa3"), Color("b3bcb6")]
	elif theme == 3:
		tones = [Color("5f5f59"), Color("68655d"), Color("72695c")]
	instance.material_override = _material("stone_%d" % posmod(seed_value, 3), tones[posmod(seed_value, 3)])
	parent.add_child(instance)


func grass(parent: Node3D, seed_value: int, top: float, crop := false, height_sampler := Callable(),
		row_ends := Vector2.ZERO, growth := 1.0) -> void:
	var transforms: Array[Transform3D] = []
	var blades := 24 if crop else grass_blades
	for i in blades:
		var phase := float(posmod(seed_value * 31 + i * 137, 360)) * PI / 180.0
		var radius := 0.30 * sqrt((float(i) + 0.5) / float(blades))
		var at := Vector3(cos(phase) * radius, top, sin(phase) * radius)
		if crop:
			at.x = float(i % 3 - 1) * 0.26
			at.z = lerpf(-0.47 + row_ends.x, 0.47 - row_ends.y, float(i / 3) / 7.0)
		if height_sampler.is_valid():
			at.y = height_sampler.call(Vector2(at.x + 0.5, at.z + 0.5))
		var size := (0.10 + float(i % 5) * 0.018) * growth
		transforms.append(Transform3D(Basis(Vector3.UP, phase).scaled(Vector3(0.30, size, 0.30)), at))
	var key := "crop_blades" if crop else "grass_blades"
	if not materials.has(key):
		var material := ShaderMaterial.new()
		material.shader = preload("res://shaders/natural_grass.gdshader")
		var crop_tones := [Color("718052"), Color("9b834d"), Color("b6bda7"), Color("716551")]
		var grass_tones := [Color("516b38"), Color("807b45"), Color("b6c2b8"), Color("666752")]
		material.set_shader_parameter("blade_colour", crop_tones[theme] if crop else grass_tones[theme])
		material.set_shader_parameter("motion_strength", 1.0 if motion_enabled else 0.0)
		materials[key] = material
	if not OS.has_feature("android"):
		_batch(parent, grass_mesh, transforms, materials[key])
		return
	var page := Vector3i(floori(parent.position.x / 6.0), floori(parent.position.z / 6.0), int(crop))
	if not _grass_chunks.has(page):
		var batch: Array[Transform3D] = []
		_grass_chunks[page] = batch
	var batch: Array[Transform3D] = _grass_chunks[page]
	for transform in transforms:
		batch.append(parent.transform * transform)


func flush_grass(parent: Node3D) -> void:
	for page: Vector3i in _grass_chunks:
		_batch(parent, grass_mesh, _grass_chunks[page], materials["crop_blades" if page.z else "grass_blades"])
	_grass_chunks.clear()


func bamboo(parent: Node3D, seed_value: int, top: float, height_sampler := Callable()) -> void:
	var stalks: Array[Transform3D] = []
	var leaves: Array[Transform3D] = []
	for i in 3:
		var x := float(i - 1) * 0.22
		var z := sin(float(seed_value + i)) * 0.18
		var height := 0.76 + float(posmod(seed_value + i, 4)) * 0.10
		var floor_height: float = height_sampler.call(Vector2(x + 0.5, z + 0.5)) if height_sampler.is_valid() else top
		stalks.append(Transform3D(Basis.IDENTITY.scaled(Vector3(0.025, height, 0.025)), Vector3(x, floor_height + height * 0.5, z)))
		for node in 4:
			stalks.append(Transform3D(Basis.IDENTITY.scaled(Vector3(0.032, 0.023, 0.032)), Vector3(x, floor_height + float(node + 1) * height * 0.20, z)))
		for leaf in 4:
			var angle := float(leaf) * 2.4 + float(seed_value)
			var at := Vector3(x + cos(angle) * 0.12, floor_height + height * 0.7 + float(leaf % 2) * 0.13, z + sin(angle) * 0.12)
			leaves.append(Transform3D(Basis(Vector3.UP, angle).scaled(Vector3(0.30, 0.04, 0.07)), at))
	var stems := [Color("70834a"), Color("7e804a"), Color("a1b19b"), Color("64644d")]
	var foliage := [Color("486c38"), Color("727348"), Color("a8bbae"), Color("555a43")]
	_batch(parent, branch_mesh, stalks, _material("bamboo_stem", stems[theme], true))
	_batch(parent, leaf_mesh, leaves, _material("bamboo_leaves", foliage[theme]))


func set_motion_enabled(enabled: bool) -> void:
	motion_enabled = enabled
	for material: Material in materials.values():
		if material is ShaderMaterial:
			material.set_shader_parameter("motion_strength", 1.0 if enabled else 0.0)


func set_animation_time(seconds: float) -> void:
	for material: Material in materials.values():
		if material is ShaderMaterial:
			material.set_shader_parameter("animation_time", seconds)
