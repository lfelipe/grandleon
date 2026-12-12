# SPDX-License-Identifier: MIT
class_name GrandleonBoardView3D
extends SubViewportContainer

const ArtLibrary = preload("res://scripts/art_library.gd")
const Locomotion = preload("res://scripts/locomotion.gd")
const AmbientMotion = preload("res://scripts/ambient_motion.gd")
const MotionPath = preload("res://scripts/motion_path.gd")
const PresentationFacing = preload("res://scripts/presentation_facing.gd")
const TerrainSceneSelector = preload("res://scripts/terrain_scene_selector.gd")
const NaturalGround = preload("res://scripts/natural_ground.gd")
const NaturalScenery = preload("res://scripts/natural_scenery.gd")
const GraphicsProfiles = preload("res://scripts/graphics_profiles.gd")
const SceneryStyle = preload("res://scripts/scenery_style.gd")
const SettlementScenery = preload("res://scripts/settlement_scenery.gd")
const StoneKeep = preload("res://scripts/stone_keep.gd")
const TerrainMarkerShader = preload("res://shaders/terrain_marker.gdshader")
const SettlementGroundShader = preload("res://shaders/settlement_ground.gdshader")
const VisualVisibility = preload("res://scripts/visual_visibility.gd")
const MobileLayout = preload("res://scripts/mobile_layout.gd")
const UnitSpriteShader = preload("res://shaders/unit_sprite.gdshader")
const TiltShiftShader = preload("res://shaders/tilt_shift.gdshader")
const ContactShadowShader = preload("res://shaders/contact_shadow.gdshader")
const SEASONAL_LIGHT := [
	[Color("f6dfb8"), Color("6bbbd2"), Color("a2b4a0"), -54.0, 0.0035],
	[Color("ffc67d"), Color("6a78b8"), Color("b68c65"), -38.0, 0.0048],
	[Color("e6f2ff"), Color("85a8c4"), Color("a6bdce"), -47.0, 0.0056],
	[Color("d99268"), Color("5e5664"), Color("6c5655"), -42.0, 0.0077],
]
const CURSOR_COLOURS := [Color("69d9ff"), Color("ffca63")]
const DEFAULT_DECORATIVE_DEPTH := 3
const BRIDGE_DECK_HEIGHT := 0.12
const BRIDGE_DECK_WIDTH := 0.38
const TERRAIN_NAMES := [
	"water", "road", "forest", "mountain", "sand", "snow", "swamp",
	"hills", "ruins", "grass", "farmland", "bamboo", "paved"
]
const ARCHETYPE_NAMES := [
	"knight", "archer", "mage", "stormcaller", "healer", "commander",
	"rogue", "beast"
]
const TERRAIN_COLOURS := [
	Color("287da3"), Color("a87a4f"), Color("316b45"), Color("65717a"),
	Color("c39a60"), Color("dce7e8"), Color("496c58"), Color("78915b"),
	Color("77736f"), Color("568451"), Color("987b51"), Color("47785e"),
	Color("7d858b")
]

var art = ArtLibrary.new()
var render_profile := "diorama"
var profile_config: Dictionary = {}
var snapshot: Dictionary = {}
var terrain: Array = []
var terrain_features: Array = []
var route_identity: Dictionary = {}
var surroundings: Dictionary = {}
var visual_visibility: Dictionary = {}
var terrain_theme := 0
var seats: Array = []
var selected_units: Array[int] = [0, 0]
var action_modes: Array[String] = ["move", "move"]
var initiative_preview_unit := 0
var highlight_styles: Array[String] = ["move", "move"]
var highlight_tiles: Array = [[], []]
var threat_tiles: Array = []
var global_threat_tiles: Array = []
var _threat_cells := {}
var _destination_previews: Array[Node3D] = [null, null]
var _destination_keys := ["", ""]
var camera_impulse_enabled := true
var battle_speed := 1.0

var _viewport: SubViewport
var _world: Node3D
var _camera: Camera3D
var _environment: Environment
var _key_light: DirectionalLight3D
var _fill_light: DirectionalLight3D
var _camera_quarter_turns := 0
var _camera_yaw := 0.0
var _camera_yaw_target := 0.0
var _pan_velocity := Vector2.ZERO
var _terrain_root: Node3D
var _marker_root: Node3D
var _cursor_root: Node3D
var _route_renderers: Array[MeshInstance3D] = []
var _movement_routes := [[], []]
var _ability_areas := [[], []]
var _threat_root: Node3D
var _unit_root: Node3D
var _effect_root: Node3D
var _unit_nodes: Dictionary = {}
var _unit_targets: Dictionary = {}
var _unit_authoritative_positions: Dictionary = {}
var _unit_motion_states: Dictionary = {}
var _unit_lunge_states: Dictionary = {}
var _pending_motion_records: Dictionary = {}
var _unit_stride_distances: Dictionary = {}
var _unit_sprites: Dictionary = {}
var _unit_sprite_facing_right: Dictionary = {}
var _unit_sprite_native_right: Dictionary = {}
var _unit_sprite_directional: Dictionary = {}
var _unit_sprite_headings: Dictionary = {}
var _health_sprites: Dictionary = {}
var _health_trails := preload("res://scripts/board_health_trails.gd").new()
var _health_textures: Dictionary = {}
var _attack_forecast: Dictionary = {}
var _unit_animators: Dictionary = {}
var _unit_animation_clips: Dictionary = {}
var _unit_animation_states: Dictionary = {}
var _unit_animation_lock_until: Dictionary = {}
var _unit_sprite_states: Dictionary = {}
var _unit_sprite_started: Dictionary = {}
var _authored_units: Dictionary = {}
var _pending_unit_removal: Dictionary = {}
var _unit_flash_until: Dictionary = {}
var _unit_flash_colours: Dictionary = {}
var _unit_dissolve_start: Dictionary = {}
var _camera_punch_until := 0
var _camera_punch_amount := 0.0
var _landmark_cells: Dictionary = {}
var _landmark_anchors: Dictionary = {}
var _castle_bounds := Rect2i()
var _castle_roof: Node3D
var _castle_roof_material: StandardMaterial3D
var _castle_upper_materials: Array[StandardMaterial3D] = []
var _castle_reveal_progress := 0.0
var _castle_reveal_target := 0.0
var _castle_revealed := false
var _modular_castle_roof_count := 0
var _visibility = VisualVisibility.new()
var _visibility_cover_root: Node3D
var _visibility_cover_materials: Dictionary = {}
var _materials: Dictionary = {}
var _box_meshes: Dictionary = {}
var _cylinder_meshes: Dictionary = {}
var _sphere_mesh: SphereMesh
var _effects: Array[Dictionary] = []
var _impact_texture: Texture2D
var _slash_texture: Texture2D
var _projectile_texture: Texture2D
var _magic_texture: Texture2D
var _aura_texture: Texture2D
var _camera_base_position := Vector3.ZERO
var _camera_tactical_offset := Vector3.ZERO
var _camera_focus_current := Vector3(0, 0.15, 0)
var _camera_focus_target := Vector3(0, 0.15, 0)
var _camera_size_target := 8.4
var _camera_shake_until := 0
var _camera_shake_strength := 0.0
var _camera_shake_offset := Vector3.ZERO
var _units_by_id: Dictionary = {}
var _unit_sprite_frame_cache: Dictionary = {}
var _sight_unseen_material: StandardMaterial3D
var _sight_shroud_material: StandardMaterial3D
var _scenery_geometries_cache: Dictionary = {}
var _combat_camera_active := false
var _combat_camera_progress := 0.0
var _combat_camera_start_transform := Transform3D.IDENTITY
var _combat_camera_focus_transform := Transform3D.IDENTITY
var _combat_camera_start_size := 8.4
var _combat_camera_focus_size := 4.8
var _combat_camera_actor_id := 0
var _combat_camera_target_id := 0
var _overview_elapsed := 0.0
var _overview_duration := 0.0
var _overview_from := Vector3.ZERO
var _overview_to := Vector3.ZERO
var _pulse := 0.0
var _ambient_motion_enabled := true
var _ambient_particles: Array[CPUParticles3D] = []
var _soft_particle_texture: GradientTexture2D
var _scenery_occluders: Array[Dictionary] = []
var _scenery_cutout_masks: Dictionary = {}
var _watch_ruin_topology: Dictionary[Vector2i, Array] = {}
var _natural_ground
var _natural_scenery
var _settlement_scenery = SettlementScenery.new()
var _has_custom_terrain_bindings := false
var _occlusion_elapsed := 0.0
var _ambient_props: Array[Dictionary] = []
var _ambient_water_materials: Dictionary = {}


func is_unit_moving(unit_id: int) -> bool:
	return _unit_motion_states.has(unit_id) or _pending_motion_records.has(unit_id)


func set_ambient_motion_enabled(value: bool) -> void:
	_ambient_motion_enabled = value
	_update_ambient_particles()
	_health_trails.enabled = value
	if not value:
		for record: Dictionary in _health_trails.active.values():
			_update_health_bar(record.unit)
		_health_trails.active.clear()
	if _natural_ground != null:
		_natural_ground.set_motion_enabled(value)
	if _natural_scenery != null:
		_natural_scenery.set_motion_enabled(value)
	for material: ShaderMaterial in _ambient_water_materials.values():
		material.set_shader_parameter("ambient_strength", 1.0 if value else 0.0)
	if not value:
		_update_ambient_terrain()


func set_profile(value: String, config := {}) -> void:
	render_profile = value if value in ["diorama", "voxel-sprites", "voxel"] else "diorama"
	profile_config = config if config is Dictionary else {}
	var bindings: Dictionary = profile_config.get("assets", {}).get("terrainScenes", {})
	var builtin: Dictionary = GraphicsProfiles.new().profile(render_profile).get("assets", {}).get("terrainScenes", {})
	_has_custom_terrain_bindings = not bindings.is_empty() and bindings != builtin
	art.configure_profile(profile_config)
	_unit_sprite_headings.clear()
	_update_surrounding_background()


func set_camera_impulse_enabled(value: bool) -> void:
	camera_impulse_enabled = value
	if not camera_impulse_enabled:
		_camera_shake_until = 0
		_camera_shake_strength = 0.0
		if _camera != null:
			_camera.position = _camera_base_position


func _ready() -> void:
	# The battlefield is the screen. Interface cards float over its quiet edges
	# only when they have an immediate job, rather than permanently reserving a
	# frame around the game.
	position = Vector2.ZERO
	size = Vector2(1920, 1080)
	mouse_filter = Control.MOUSE_FILTER_IGNORE
	stretch = true

	_viewport = SubViewport.new()
	_viewport.render_target_update_mode = SubViewport.UPDATE_ALWAYS
	_viewport.transparent_bg = false
	add_child(_viewport)
	if not stretch:
		_viewport.size = Vector2i(size)
	resized.connect(_resize_board_viewport)
	get_viewport().size_changed.connect(_update_mobile_render_scale)

	_world = Node3D.new()
	_viewport.add_child(_world)
	_terrain_root = Node3D.new()
	_marker_root = Node3D.new()
	_cursor_root = Node3D.new()
	_threat_root = Node3D.new()
	_unit_root = Node3D.new()
	_effect_root = Node3D.new()
	_world.add_child(_terrain_root)
	_world.add_child(_marker_root)
	_world.add_child(_cursor_root)
	_world.add_child(_threat_root)
	_world.add_child(_unit_root)
	_world.add_child(_effect_root)
	var route_material := StandardMaterial3D.new()
	route_material.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
	route_material.cull_mode = BaseMaterial3D.CULL_DISABLED
	route_material.vertex_color_use_as_albedo = true
	for seat in 2:
		var route := MeshInstance3D.new()
		route.material_override = route_material
		route.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
		_world.add_child(route)
		_route_renderers.append(route)
	_create_environment()
	RenderQuality.changed.connect(_apply_render_quality)
	_apply_render_quality()
	set_process(true)


func _update_mobile_render_scale() -> void:
	if _viewport == null:
		return
	var to_screen := get_viewport().get_screen_transform() * get_global_transform_with_canvas()
	var level: String = RenderQuality.effective()
	var render_scale := float(RenderQuality.profile(level).scale)
	if OS.has_feature("android"):
		var native_scale := MobileLayout.native_3d_scale(to_screen, 1.35 if level == "high" else 1.0)
		var short_edge := maxf(1.0, minf(size.x, size.y))
		var floor_scale := (720.0 if level == "high" else 540.0) / short_edge
		render_scale = minf(native_scale, maxf(render_scale * native_scale, floor_scale))
	if not is_equal_approx(_viewport.scaling_3d_scale, render_scale):
		_viewport.scaling_3d_mode = Viewport.SCALING_3D_MODE_BILINEAR
		_viewport.scaling_3d_scale = render_scale


func _resize_board_viewport() -> void:
	if _viewport == null:
		return
	if not stretch:
		_viewport.size = Vector2i(Vector2(maxf(size.x, 2.0), maxf(size.y, 2.0)))
	_update_mobile_render_scale()
	for seat: Dictionary in seats:
		if seat.get("active", false):
			_focus_tactical_camera(Vector2i(seat.get("cursor", Vector2i.ZERO)))
			break


func _apply_render_quality() -> void:
	_update_mobile_render_scale()
	var level: String = RenderQuality.effective()
	var tier := 0 if level == "low" else (1 if level == "medium" else 2)
	if _natural_ground != null:
		_natural_ground.set_quality_tier(tier)
	for sprite: Sprite3D in _unit_sprites.values():
		if is_instance_valid(sprite) and sprite.material_override is ShaderMaterial:
			(sprite.material_override as ShaderMaterial).set_shader_parameter("rim_lighting", tier >= 1)
	if _tilt_shift_rect != null and not OS.has_feature("android"):
		_tilt_shift_rect.visible = tilt_shift_enabled and _ambient_motion_enabled and tier >= 1
		if _tilt_shift_rect.material is ShaderMaterial:
			(_tilt_shift_rect.material as ShaderMaterial).set_shader_parameter("blur_strength", 1.35 if tier >= 2 else 0.85)
	if _key_light == null: return
	var quality: Dictionary = RenderQuality.profile(level)
	_viewport.msaa_3d = quality.msaa
	_key_light.shadow_enabled = bool(quality.shadows)
	_key_light.directional_shadow_mode = DirectionalLight3D.SHADOW_ORTHOGONAL
	_key_light.directional_shadow_max_distance = float(quality.shadow_distance)
	_environment.glow_enabled = level == "high"
	_update_ambient_particles()
	for light: Node in get_tree().get_nodes_in_group(&"board_point_lights"):
		if _world.is_ancestor_of(light):
			light.visible = bool(quality.shadows)


func _create_environment() -> void:
	var lighting: Dictionary = profile_config.get("lighting", {})
	var world_environment := WorldEnvironment.new()
	_environment = Environment.new()
	_environment.background_mode = Environment.BG_COLOR
	_environment.background_color = _configured_colour(lighting, "background", Color("07131d"))
	_environment.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	_environment.ambient_light_color = _configured_colour(lighting, "ambient", Color("7693a1"))
	_environment.ambient_light_energy = float(lighting.get("ambientEnergy", 0.42))
	_environment.tonemap_mode = Environment.TONE_MAPPER_FILMIC
	_environment.glow_intensity = 0.28
	_environment.glow_bloom = 0.0
	_environment.glow_hdr_threshold = 1.15
	_environment.glow_blend_mode = Environment.GLOW_BLEND_MODE_ADDITIVE
	_environment.adjustment_enabled = true
	_environment.adjustment_contrast = 1.04
	_environment.adjustment_saturation = 1.06
	world_environment.environment = _environment
	_world.add_child(world_environment)
	_update_surrounding_background()

	var key := DirectionalLight3D.new()
	_key_light = key
	key.rotation_degrees = _configured_vector(lighting.get("keyRotation", []), Vector3(-54, -38, 0))
	key.light_color = _configured_colour(lighting, "key", Color("f1d7ad"))
	key.light_energy = float(lighting.get("keyEnergy", 1.08))
	key.shadow_enabled = true
	key.shadow_blur = 1.6
	key.shadow_normal_bias = 1.5
	_world.add_child(key)

	var fill := DirectionalLight3D.new()
	_fill_light = fill
	fill.rotation_degrees = _configured_vector(lighting.get("fillRotation", []), Vector3(-35, 142, 0))
	fill.light_color = _configured_colour(lighting, "fill", Color("6bbbd2"))
	fill.light_energy = float(lighting.get("fillEnergy", 0.30))
	_world.add_child(fill)

	_camera = Camera3D.new()
	_camera.projection = Camera3D.PROJECTION_ORTHOGONAL
	var camera_config: Dictionary = profile_config.get("camera", {})
	_camera.size = float(camera_config.get("size", 8.4))
	_camera_size_target = _camera.size
	_world.add_child(_camera)
	_camera.position = _configured_vector(camera_config.get("position", []), Vector3(7.7, 10.8, 8.8))
	_camera_focus_current = _configured_vector(
		camera_config.get("target", []), Vector3(0, 0.15, 0)
	)
	_camera_focus_target = _camera_focus_current
	_camera_tactical_offset = _camera.position - _camera_focus_current
	_camera_base_position = _camera.position
	_camera.look_at(_camera_focus_current, Vector3.UP)
	_camera.make_current()
	_apply_seasonal_lighting()


func _apply_seasonal_lighting() -> void:
	if _key_light == null:
		return
	var lighting: Dictionary = profile_config.get("lighting", {})
	var season: Array = SEASONAL_LIGHT[clampi(terrain_theme, 0, SEASONAL_LIGHT.size() - 1)]
	_key_light.light_color = _configured_colour(lighting, "key", season[0]).lerp(season[0], 0.85)
	_fill_light.light_color = _configured_colour(lighting, "fill", season[1]).lerp(season[1], 0.85)
	var rotation := _configured_vector(lighting.get("keyRotation", []), Vector3(-54, -38, 0))
	rotation.x += float(season[3]) + 54.0
	_key_light.rotation_degrees = rotation
	var authored_ambient := _configured_colour(lighting, "ambient", Color("7693a1"))
	_environment.ambient_light_color = authored_ambient.lerp(season[1], 0.22)
	_environment.background_color = season[2].darkened(0.68)
	_environment.fog_enabled = true
	_environment.fog_mode = Environment.FOG_MODE_DEPTH
	_environment.fog_light_color = season[2]
	_environment.fog_depth_begin = 22.0
	_environment.fog_depth_end = 44.0
	_environment.fog_density = clampf(float(season[4]) * 95.0, 0.28, 0.65)
	_environment.fog_sky_affect = 0.0
	_ensure_tilt_shift_overlay()


var _tilt_shift_rect: ColorRect
var tilt_shift_enabled := true


func set_tilt_shift_enabled(enabled: bool) -> void:
	tilt_shift_enabled = enabled
	_ensure_tilt_shift_overlay()


func _ensure_tilt_shift_overlay() -> void:
	if OS.has_feature("android"):
		if _tilt_shift_rect != null:
			_tilt_shift_rect.visible = false
		return
	if _tilt_shift_rect == null and is_inside_tree():
		_tilt_shift_rect = ColorRect.new()
		_tilt_shift_rect.name = "Hd2dTiltShift"
		_tilt_shift_rect.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
		_tilt_shift_rect.mouse_filter = Control.MOUSE_FILTER_IGNORE
		var mat := ShaderMaterial.new()
		mat.shader = TiltShiftShader
		_tilt_shift_rect.material = mat
		add_child(_tilt_shift_rect)
	if _tilt_shift_rect != null:
		_tilt_shift_rect.visible = tilt_shift_enabled and _ambient_motion_enabled and RenderQuality.effective() != "low"


func configure(
	new_snapshot: Dictionary, new_terrain: Array, new_theme: int,
	new_surroundings: Dictionary = {}, new_terrain_features: Array = [],
	new_route_identity: Dictionary = {}
) -> void:
	_overview_duration = 0.0
	_overview_elapsed = 0.0
	_health_trails.clear()
	for seat in 2:
		set_movement_route(seat, [])
	snapshot = new_snapshot
	terrain = new_snapshot.get("sight_terrain", new_terrain)
	terrain_features = new_snapshot.get("sight_terrain_features", new_terrain_features).duplicate()
	route_identity = new_route_identity.duplicate(true)
	terrain_theme = new_theme
	_apply_seasonal_lighting()
	surroundings = new_surroundings.duplicate(true)
	_update_surrounding_background()
	_rebuild_terrain()
	_configure_visual_visibility()
	update_snapshot(new_snapshot)
	_rebuild_cursors()


func set_surroundings(value: Dictionary) -> void:
	var previous_signature := _surroundings_visual_signature(surroundings)
	var next_signature := _surroundings_visual_signature(value)
	surroundings = value.duplicate(true)
	_update_surrounding_background()
	# The runtime publishes an explicit `mode: none` record immediately after
	# battle_begins. It is visually identical to the legacy empty record that
	# configure() already rendered. Avoid building every mesh a second time on
	# startup; authored edge modes still rebuild when their visual contract differs.
	if previous_signature != next_signature:
		_rebuild_terrain()
	_configure_visual_visibility()


func _surroundings_visual_signature(value: Dictionary) -> Dictionary:
	var mode := String(value.get("mode", "none"))
	if mode == "none":
		return {"kind": "legacy_edge", "depth": DEFAULT_DECORATIVE_DEPTH}
	if mode == "solid":
		return {"kind": "solid", "colour": int(value.get("colour", 0))}
	if mode in ["automatic", "continue"]:
		return {
			"kind": "continued_edge",
			"depth": clampi(int(value.get("depth", 0)), 0, 8),
		}
	if mode in ["manual", "fill", "blend"]:
		return {
			"kind": "authored_edge",
			"depth": clampi(int(value.get("depth", 0)), 0, 8),
			"terrain": value.get("terrain", []).duplicate(),
		}
	return {"kind": "no_edge"}


func set_visual_visibility(value: Dictionary, previous: VisualVisibility = null) -> void:
	visual_visibility = value.duplicate(true)
	_configure_visual_visibility()
	_visibility.carry_exploration_from(previous)
	_update_castle_reveal_target()
	_update_castle_reveal(0.0)


func visual_visibility_state() -> VisualVisibility:
	return _visibility


func update_snapshot(value: Dictionary) -> void:
	var sight_changed: bool = snapshot.get("player_sight", []) != value.get("player_sight", [])
	snapshot = value
	if value.has("player_sight"):
		if terrain != value.sight_terrain or terrain_features != value.sight_terrain_features:
			terrain = value.sight_terrain
			terrain_features = value.sight_terrain_features
			_rebuild_terrain()
			sight_changed = true
		if sight_changed:
			_configure_visual_visibility()
	var now_msec := Time.get_ticks_msec()
	_health_trails.observe(value.get("units", []), now_msec)
	_units_by_id.clear()
	var present: Dictionary = {}
	for unit: Dictionary in snapshot.get("units", []):
		var id := int(unit.id)
		var previous_unit: Dictionary = _units_by_id.get(id, {})
		_units_by_id[id] = unit
		if not unit.get("on_board", false):
			if _unit_nodes.has(id):
				_update_health_bar(unit)
			continue
		present[id] = true
		var destination := Vector2(int(unit.x), int(unit.y))
		var previous: Vector2 = _unit_authoritative_positions.get(id, destination)
		var target := _cell_position(int(unit.x), int(unit.y))
		target.y = _surface_height(int(unit.x), int(unit.y)) + 0.04
		_unit_targets[id] = target
		if not _unit_nodes.has(id):
			_create_unit(unit, target)
		elif previous != destination:
			var node: Node3D = _unit_nodes[id]
			var record: Dictionary = _pending_motion_records.get(id, {})
			var is_undo := record.is_empty() and bool(previous_unit.get("has_moved", false)) and not bool(unit.get("has_moved", false))
			if is_undo:
				# Instant authoritative snap on Undo Move so units never walk
				# diagonally through walls or play phantom footsteps on revert.
				_unit_motion_states.erase(id)
				node.position = target
			else:
				var visual_origin := _cell_from_world(node.position)
				var animation_config: Dictionary = profile_config.get("animation", {})
				var move_speed := float(animation_config.get("moveSpeed", 10.0)) * maxf(1.0, battle_speed)
				var motion_state := MotionPath.begin(
					visual_origin, previous, destination, record, now_msec, move_speed
				)
				motion_state.stride_origin = float(_unit_stride_distances.get(id, 0.0))
				_unit_motion_states[id] = motion_state
			_pending_motion_records.erase(id)
		_unit_authoritative_positions[id] = destination
		_update_health_bar(unit)
	for id: Variant in _unit_nodes.keys():
		if not present.has(id):
			var remove_after := int(_unit_animation_lock_until.get(id, 0))
			var unit_cell := _cell_from_world((_unit_nodes[id] as Node3D).position).round()
			if remove_after > now_msec and (not _visibility.uses_native_sight() or outcome_cell_is_visible(Vector2i(unit_cell))):
				_pending_unit_removal[id] = remove_after
			else:
				_remove_unit(int(id))
	_update_castle_reveal_target()
	_rebuild_markers()


func _classify_element_colours(action: String, content_id: int, definitions: Dictionary) -> Dictionary:
	var label := ""
	if not definitions.is_empty():
		var bucket := "abilities" if action == "ability" else "weapons"
		for entry: Variant in definitions.get(bucket, []):
			if entry is Dictionary and int(entry.get("id", 0)) == content_id:
				label = String(entry.get("name", "")).to_lower()
				break
	if label.contains("fire") or label.contains("flame") or label.contains("ember") or label.contains("burn") or label.contains("pyre") or label.contains("blaze"):
		return {"kind": "fire", "primary": Color("ff7b3b"), "secondary": Color("ffd466")}
	if label.contains("thunder") or label.contains("bolt") or label.contains("lightning") or label.contains("storm") or label.contains("spark") or label.contains("shock"):
		return {"kind": "lightning", "primary": Color("8ce8ff"), "secondary": Color("f2fbff")}
	if label.contains("frost") or label.contains("ice") or label.contains("snow") or label.contains("freeze") or label.contains("chill") or label.contains("blizzard"):
		return {"kind": "frost", "primary": Color("7ed4ff"), "secondary": Color("dff6ff")}
	if label.contains("wind") or label.contains("gale") or label.contains("tempest") or label.contains("cyclone"):
		return {"kind": "wind", "primary": Color("6ef0b4"), "secondary": Color("d0ffec")}
	if label.contains("heal") or label.contains("mend") or label.contains("holy") or label.contains("light") or label.contains("prayer") or label.contains("sanct") or label.contains("blessing"):
		return {"kind": "holy", "primary": Color("75f0a8"), "secondary": Color("fff1a8")}
	return {"kind": "arcane", "primary": _effect_colour("magic", Color("b58cff")), "secondary": Color("9ec6ff")}


func present_events(events: Array, action := "", content_id := 0, definitions: Dictionary = {}) -> void:
	var now := Time.get_ticks_msec()
	var seen_strikes: Array[Vector2i] = []
	var elem := _classify_element_colours(action, content_id, definitions)
	var elem_primary: Color = elem.primary
	var elem_secondary: Color = elem.secondary
	var elem_kind := String(elem.kind)
	for event: Dictionary in events:
		var kind := String(event.get("kind", ""))
		var unit_id := int(event.get("unit_id", 0))
		var related_id := int(event.get("related_unit_id", 0))
		if event.has("x") and kind in ["unit_damaged", "attack_missed", "unit_restored", "unit_endured", "unit_defeated", "unit_talked"]:
			if not outcome_cell_is_visible(Vector2i(event.x, event.y)):
				continue
		match kind:
			"unit_moved":
				_pending_motion_records[unit_id] = {
					"route": event.get("route", []).duplicate(true),
					"duration_msec": roundi(float(event.get("duration_msec", 0)) / battle_speed),
				}
			"unit_damaged":
				var is_counter := seen_strikes.has(Vector2i(unit_id, related_id))
				var delay_ms := roundi(240.0 / maxf(0.5, battle_speed)) if (is_counter and _ambient_motion_enabled) else 0
				seen_strikes.append(Vector2i(related_id, unit_id))
				_face_unit_toward(related_id, unit_id)
				_play_unit_animation(
					related_id, "ability" if action == "ability" else "attack",
					480 if action == "ability" else 430, true
				)
				_play_unit_animation(unit_id, "hurt", 300, true)
				_spawn_combat_effect(related_id, unit_id, action, content_id, true, delay_ms, elem_primary)
				if action in ["attack", "ability"]:
					_start_lunge(related_id, unit_id, now + delay_ms)
				var impact_col := elem_primary if action == "ability" else Color("ff776f")
				_flash_unit(unit_id, impact_col, now + delay_ms + 260)
				_spawn_impact(unit_id, impact_col, 460)
				if action == "ability" and _unit_nodes.has(unit_id):
					var pillar_dur := 480 if elem_kind == "lightning" else 420
					_spawn_energy_pillar(_unit_nodes[unit_id].position, elem_secondary, now + delay_ms + 90, pillar_dur)
					if elem_kind in ["fire", "frost", "wind"] and RenderQuality.effective() != "low":
						_spawn_cast_aura(_unit_nodes[unit_id].position + Vector3(0.0, 0.35, 0.0), elem_primary, now + delay_ms + 110)
				var heavy_hit := int(event.get("amount", 0)) >= 8
				if heavy_hit:
					_punch_camera(0.42, 260)
				_shake_camera(240, 0.048 if heavy_hit else 0.035)
			"attack_missed":
				var is_counter := seen_strikes.has(Vector2i(unit_id, related_id))
				var delay_ms := roundi(240.0 / maxf(0.5, battle_speed)) if (is_counter and _ambient_motion_enabled) else 0
				seen_strikes.append(Vector2i(related_id, unit_id))
				_face_unit_toward(related_id, unit_id)
				_play_unit_animation(
					related_id, "ability" if action == "ability" else "attack",
					480 if action == "ability" else 430, true
				)
				_spawn_combat_effect(related_id, unit_id, action, content_id, false, delay_ms, elem_primary)
				_start_dodge(related_id, unit_id, now + delay_ms)
			"unit_restored":
				_face_unit_toward(related_id, unit_id)
				_play_unit_animation(related_id, "ability", 480, true)
				_spawn_combat_effect(related_id, unit_id, action, content_id, true, 0, Color("75f0a8"))
				_flash_unit(unit_id, Color("75e7a0"), now + 360)
				_spawn_impact(unit_id, Color("75e7a0"), 520)
				if _unit_nodes.has(unit_id):
					_spawn_energy_pillar(_unit_nodes[unit_id].position, Color("75f0a8"), now + 60, 520)
					_spawn_cast_aura(_unit_nodes[unit_id].position + Vector3(0.0, 0.25, 0.0), Color("fff1a8"), now + 120)
			"item_used":
				_play_unit_animation(unit_id, "ability", 420, true)
			"unit_talked":
				_face_unit_toward(related_id, unit_id)
				_face_unit_toward(unit_id, related_id)
				_play_unit_animation(related_id, "talk", 480, true)
				_play_unit_animation(unit_id, "idle", 480, true)
				_spawn_impact(unit_id, Color("68dce8"), 620)
			"unit_defeated":
				_play_unit_animation(unit_id, "defeat", 900, true)
				_flash_unit(unit_id, Color("ff524f"), now + 420)
				_unit_dissolve_start[unit_id] = now + 90
				_spawn_impact(unit_id, Color("ff7842"), 780)
				_punch_camera(0.65, 340)
				_shake_camera(340, 0.062)
			"unit_endured":
				_flash_unit(unit_id, Color("ffca63"), now + 420)
				_spawn_impact(unit_id, Color("ffca63"), 560)
				if _unit_nodes.has(unit_id):
					_spawn_cast_aura(_unit_nodes[unit_id].position + Vector3(0.0, 0.45, 0.0), Color("ffe380"), now + 30)
				_shake_camera(200, 0.032)


func set_seats_without_focus(value: Array) -> void:
	seats = value.duplicate(true)
	_rebuild_cursors()


func set_seats(value: Array) -> void:
	var previous := seats
	seats = value.duplicate(true)
	var focus_seat := -1
	for index in min(2, seats.size()):
		var next_seat: Dictionary = seats[index]
		if not bool(next_seat.get("active", false)):
			continue
		if index >= previous.size():
			focus_seat = index
			break
		var prior_seat: Dictionary = previous[index]
		if Vector2i(prior_seat.get("cursor", Vector2i(-1, -1))) != Vector2i(
			next_seat.get("cursor", Vector2i.ZERO)
		):
			focus_seat = index
			break
	if focus_seat < 0:
		for index in min(2, seats.size()):
			if bool(seats[index].get("active", false)):
				focus_seat = index
				break
	if focus_seat >= 0:
		_focus_tactical_camera(Vector2i(seats[focus_seat].get("cursor", Vector2i.ZERO)))
	_rebuild_cursors()


func set_selected(seat: int, unit_id: int, mode: String) -> void:
	if selected_units[seat] != unit_id or mode != "move":
		set_movement_route(seat, [])
	if selected_units[seat] != unit_id or mode != "ability":
		_ability_areas[seat] = []
	selected_units[seat] = unit_id
	action_modes[seat] = mode
	_rebuild_markers()


func set_highlights(seat: int, value: Array, style := "") -> void:
	highlight_tiles[seat] = value
	highlight_styles[seat] = action_modes[seat] if style.is_empty() else style
	_rebuild_markers()


func set_attack_forecast(health_after: Dictionary) -> void:
	if _attack_forecast == health_after:
		return
	var previous := _attack_forecast
	_attack_forecast = health_after
	for unit: Dictionary in snapshot.get("units", []):
		var id := int(unit.id)
		if previous.has(id) or health_after.has(id):
			_update_health_bar(unit)

func set_ability_area(seat: int, tiles: Array) -> void:
	if _ability_areas[seat] != tiles:
		_ability_areas[seat] = tiles
		_rebuild_markers()


func set_movement_route(seat: int, cells: Array[Vector2i]) -> void:
	if _route_renderers.is_empty() or _movement_routes[seat] == cells:
		return
	_movement_routes[seat] = cells
	_rebuild_movement_route(seat)

func _rebuild_movement_route(seat: int) -> void:
	var cells: Array = _movement_routes[seat]
	if cells.size() < 2:
		_route_renderers[seat].mesh = null
		return
	var mesh := ImmediateMesh.new()
	mesh.surface_begin(Mesh.PRIMITIVE_TRIANGLES)
	var colour: Color = CURSOR_COLOURS[seat]
	for index in range(1, cells.size()):
		var from := Vector2(cells[index - 1])
		var to := Vector2(cells[index])
		var offset := Vector3(from.y - to.y, 0, to.x - from.x)
		var last := index == cells.size() - 1
		var previous := _route_sample(from, to, 0.0, seat)
		for step in range(1, 5):
			var fraction := float(step) * 0.25 * (0.75 if last else 1.0)
			var at := _route_sample(from, to, fraction, seat)
			_route_strip(mesh, previous, at, offset * 0.067, Color("172834"))
			_route_strip(mesh, previous + Vector3.UP * 0.006, at + Vector3.UP * 0.006,
				offset * 0.036, colour)
			previous = at
		if _threat_cells.has(cells[index]):
			for fraction: float in [0.57, 0.72]:
				var a := _route_sample(from, to, fraction - 0.033, seat) + Vector3.UP * 0.012
				var b := _route_sample(from, to, fraction + 0.033, seat) + Vector3.UP * 0.012
				_route_strip(mesh, a, b, offset * 0.13, Color("271922"))
				_route_strip(mesh, a.lerp(b, 0.20) + Vector3.UP * 0.002,
					a.lerp(b, 0.80) + Vector3.UP * 0.002, offset * 0.105, Color("ffe99a"))
		if last:
			var tip := _route_sample(from, to, 1.0, seat)
			_route_triangle(mesh, tip, previous + offset * 0.14, previous - offset * 0.14, colour)
	mesh.surface_end()
	_route_renderers[seat].mesh = mesh


func _route_sample(from: Vector2, to: Vector2, fraction: float, seat: int) -> Vector3:
	return _motion_world_position({
		"from": from, "to": to, "position": from.lerp(to, fraction), "segment_progress": fraction,
	}) + Vector3.UP * (0.045 + seat * 0.009)


func _route_strip(mesh: ImmediateMesh, from: Vector3, to: Vector3, side: Vector3, colour: Color) -> void:
	_route_triangle(mesh, from - side, to - side, to + side, colour)
	_route_triangle(mesh, from - side, to + side, from + side, colour)


func _route_triangle(mesh: ImmediateMesh, a: Vector3, b: Vector3, c: Vector3, colour: Color) -> void:
	mesh.surface_set_color(colour)
	mesh.surface_add_vertex(a)
	mesh.surface_add_vertex(b)
	mesh.surface_add_vertex(c)


func set_threat_tiles(value: Array, global_tiles: Array = []) -> void:
	if (threat_tiles == value and global_threat_tiles == global_tiles) or _threat_root == null:
		return
	threat_tiles = value
	global_threat_tiles = global_tiles
	_threat_root.hide()
	_threat_root.queue_free()
	_threat_root = Node3D.new()
	_world.add_child(_threat_root)
	var focus := _marker_cells(threat_tiles)
	var danger := _marker_cells(global_tiles)
	_threat_cells = danger.duplicate()
	_threat_cells.merge(focus, true)
	for seat in _route_renderers.size():
		if not _movement_routes[seat].is_empty():
			_rebuild_movement_route(seat)
	for cell: Vector2i in danger:
		if not focus.has(cell):
			_marker_at(cell.x, cell.y, Color("f97763"), 0.16, 1.0, false, _threat_root,
				_marker_edges(cell, danger))
	for cell: Vector2i in focus:
		_marker_at(cell.x, cell.y, Color("f97763"), 0.30, 1.0, false, _threat_root,
			_marker_edges(cell, focus))


func set_destination_preview(seat: int, unit: Dictionary, cell: Vector2i, tiles: Array, cost: String) -> void:
	var key := str([unit.get("id", 0), cell, tiles, cost])
	if _destination_keys[seat] == key:
		return
	_destination_keys[seat] = key
	if is_instance_valid(_destination_previews[seat]):
		_destination_previews[seat].hide()
		_destination_previews[seat].queue_free()
	_destination_previews[seat] = null
	if unit.is_empty():
		return
	var preview := Node3D.new()
	_world.add_child(preview)
	_destination_previews[seat] = preview
	for tile: Dictionary in tiles:
		_marker_at(int(tile.x), int(tile.y), Color("ed9567"), 0.22, 0.92, true, preview)
	var destination := _cell_position(cell.x, cell.y) + Vector3.UP * _surface_height(cell.x, cell.y)
	var source := _unit_sprites.get(int(unit.id)) as Sprite3D
	if source != null:
		var ghost := Sprite3D.new()
		var info := art.character_frame(unit, "idle", 0.0)
		ghost.texture = art.character_frame_texture(info)
		ghost.hframes = source.hframes
		ghost.vframes = source.vframes
		ghost.frame = source.frame
		ghost.flip_h = source.flip_h
		ghost.pixel_size = source.pixel_size
		ghost.billboard = BaseMaterial3D.BILLBOARD_ENABLED
		ghost.shaded = false
		ghost.modulate = Color(0.84, 0.96, 1.0, 0.48)
		ghost.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
		ghost.position = source.position + destination
		preview.add_child(ghost)
	var label := Label3D.new()
	label.text = cost
	label.font_size = 45
	label.outline_size = 10
	label.modulate = Color("fff2bd")
	label.pixel_size = 0.0045
	label.billboard = BaseMaterial3D.BILLBOARD_ENABLED
	label.position = destination + Vector3.UP * 1.45
	preview.add_child(label)


func cell_at(screen_position: Vector2) -> Vector2i:
	if snapshot.is_empty() or _camera == null:
		return Vector2i(-1, -1)
	var local := screen_position - global_position
	if local.x < 0 or local.y < 0 or local.x >= size.x or local.y >= size.y:
		return Vector2i(-1, -1)
	var ray_origin := _camera.project_ray_origin(local)
	var ray_direction := _camera.project_ray_normal(local)
	var hit: Variant = Plane(Vector3.UP, 0.24).intersects_ray(ray_origin, ray_direction)
	if hit == null:
		hit = Plane(Vector3.UP, 0.0).intersects_ray(ray_origin, ray_direction)
	if hit == null:
		return Vector2i(-1, -1)
	var point: Vector3 = hit
	var w := int(snapshot.width)
	var h := int(snapshot.height)
	var cell := Vector2i(
		floori(point.x + float(w) * 0.5),
		floori(point.z + float(h) * 0.5)
	)
	if cell.x >= 0 and cell.y >= 0 and cell.x < w and cell.y < h:
		var refined_hit: Variant = Plane(Vector3.UP, _surface_height(cell.x, cell.y)).intersects_ray(ray_origin, ray_direction)
		if refined_hit != null:
			var rp: Vector3 = refined_hit
			var refined := Vector2i(floori(rp.x + float(w) * 0.5), floori(rp.z + float(h) * 0.5))
			if refined.x >= 0 and refined.y >= 0 and refined.x < w and refined.y < h:
				cell = refined
	if cell.x < 0 or cell.y < 0 or cell.x >= w or cell.y >= h:
		return Vector2i(-1, -1)
	return cell


# Touch selection follows the visible figure instead of projecting its head
# onto a different ground tile. Ground picking remains separate for movement.
func _is_unit_figure_visible(id: int) -> bool:
	var node: Node3D = _unit_nodes.get(id)
	if node == null or not node.is_visible_in_tree():
		return false
	if _unit_sprites.has(id):
		var sprite: Sprite3D = _unit_sprites[id]
		return sprite.is_visible_in_tree() and sprite.modulate.a > 0.01
	var cell := _cell_from_world(node.position)
	return _visibility.visibility_at(roundi(cell.y) * int(snapshot.get("width", 0)) + roundi(cell.x)) > 0.01


func unit_cell_at(screen_position: Vector2) -> Vector2i:
	var result := Vector2i(-1, -1)
	if _camera == null:
		return result
	var local := screen_position - global_position
	if not Rect2(Vector2.ZERO, size).has_point(local):
		return result
	var closest := INF
	for unit: Dictionary in snapshot.get("units", []):
		var id := int(unit.get("id", 0))
		if not unit.get("on_board", false) or not _unit_nodes.has(id):
			continue
		var node: Node3D = _unit_nodes[id]
		if not _is_unit_figure_visible(id):
			continue
		var centre := node.global_position + Vector3.UP * 0.45 * GraphicsProfiles.MAP_FIGURE_SCALE
		var half_size := Vector2(0.25, 0.4) * GraphicsProfiles.MAP_FIGURE_SCALE
		if _unit_sprites.has(id):
			var sprite: Sprite3D = _unit_sprites[id]
			centre = sprite.global_position
			half_size = Vector2(sprite.get_aabb().size.x * 0.58, sprite.get_aabb().size.y) * 0.5
			half_size *= Vector2(sprite.global_basis.get_scale().x, sprite.global_basis.get_scale().y)
		if _camera.is_position_behind(centre):
			continue
		var projected := _camera.unproject_position(centre)
		var right := _camera.unproject_position(centre + _camera.global_basis.x * half_size.x)
		var up := _camera.unproject_position(centre + _camera.global_basis.y * half_size.y)
		var extent := Vector2(projected.distance_to(right), projected.distance_to(up))
		if not Rect2(projected - extent, extent * 2.0).has_point(local):
			continue
		var depth := -(_camera.global_transform.affine_inverse() * centre).z
		if depth < closest:
			closest = depth
			result = Vector2i(int(unit.x), int(unit.y))
	return result


func cell_is_visible(cell: Vector2i) -> bool:
	return _visibility.cell_is_visible(cell)


func screen_position_for_cell(cell: Vector2i) -> Vector2:
	if _camera == null or snapshot.is_empty():
		return global_position + size * 0.5
	var at := _cell_position(cell.x, cell.y)
	at.y = _surface_height(cell.x, cell.y) + 1.15
	if _camera.is_position_behind(at):
		return Vector2.INF
	return global_position + _camera.unproject_position(at)


func screen_position_for_ground(cell: Vector2i) -> Vector2:
	var at := _cell_position(cell.x, cell.y)
	at.y = _surface_height(cell.x, cell.y) + 0.04
	if _camera == null or _camera.is_position_behind(at): return Vector2.INF
	return global_position + _camera.unproject_position(at)

func screen_position_for_objective_unit(id: int) -> Vector2:
	if _camera == null or not _is_unit_figure_visible(id): return Vector2.INF
	var at: Vector3 = _unit_nodes[id].position
	if not outcome_cell_is_visible(Vector2i(_cell_from_world(at).round())): return Vector2.INF
	at += Vector3.UP * 0.95 + _camera.global_basis.x * 0.32
	if _camera.is_position_behind(at): return Vector2.INF
	return global_position + _camera.unproject_position(at)

func screen_position_for_glint(cell: Vector2i) -> Vector2:
	if _camera == null or snapshot.is_empty():
		return Vector2.INF
	var at := _cell_position(cell.x, cell.y)
	at.y = _surface_height(cell.x, cell.y) + 0.16
	if _camera.is_position_behind(at):
		return Vector2.INF
	return global_position + _camera.unproject_position(at)

func screen_position_for_outcome(cell: Vector2i) -> Vector2:
	var point := screen_position_for_cell(cell)
	return point - Vector2(0, 12) if point.is_finite() else Vector2.INF

func outcome_cell_is_visible(cell: Vector2i) -> bool:
	return _cell_is_valid(cell) and _visibility.visibility_at(cell.y * int(snapshot.width) + cell.x) >= 0.5


func begin_combat_focus(actor_cell: Vector2i, target_cell: Vector2i) -> bool:
	if _camera == null or snapshot.is_empty():
		return false
	if not _cell_is_valid(actor_cell) or not _cell_is_valid(target_cell):
		return false
	var actor_at := _cell_position(actor_cell.x, actor_cell.y)
	var target_at := _cell_position(target_cell.x, target_cell.y)
	actor_at.y = _surface_height(actor_cell.x, actor_cell.y) + 0.72
	target_at.y = _surface_height(target_cell.x, target_cell.y) + 0.72
	var pair_axis := Vector3(target_at.x - actor_at.x, 0.0, target_at.z - actor_at.z)
	var pair_distance := pair_axis.length()
	if pair_distance < 0.01:
		return false
	# Combat events may have armed an impulse in the same frame. The drone move
	# starts from the stable tactical camera, not a random shake offset.
	_camera_shake_until = 0
	_camera_shake_strength = 0.0
	_camera.position = _camera_base_position
	_combat_camera_start_transform = _camera.transform
	_combat_camera_start_size = _camera.size
	var pair_direction := pair_axis / pair_distance
	# Pick the perpendicular side closest to the current tactical camera view
	# so the camera glides in cleanly instead of whipping ~180 degrees around.
	var view_forward := Vector3(pair_direction.z, 0.0, -pair_direction.x)
	var current_forward := -_combat_camera_start_transform.basis.z
	current_forward.y = 0.0
	if current_forward.length_squared() > 0.0001 and view_forward.dot(current_forward) < 0.0:
		view_forward = -view_forward
	var midpoint := (actor_at + target_at) * 0.5
	midpoint.y = maxf(actor_at.y, target_at.y) + 0.22
	var aspect := 16.0 / 9.0
	if _viewport != null and _viewport.size.y > 0:
		aspect = float(_viewport.size.x) / float(_viewport.size.y)
	var desired_size := pair_distance / maxf(0.01, 0.38 * aspect)
	_combat_camera_focus_size = clampf(
		desired_size, 2.15, maxf(2.15, _combat_camera_start_size * 0.96)
	)
	var horizontal_distance := clampf(_combat_camera_focus_size * 0.82 + 1.3, 3.1, 10.0)
	var camera_height := clampf(horizontal_distance * 0.72, 2.8, 7.6)
	var focus_position := midpoint - view_forward * horizontal_distance
	focus_position.y += camera_height
	_combat_camera_focus_transform = _looking_transform(focus_position, midpoint)
	_combat_camera_actor_id = int(unit_at(actor_cell).get("id", 0))
	_combat_camera_target_id = int(unit_at(target_cell).get("id", 0))
	_combat_camera_active = true
	set_combat_focus_progress(0.0)
	return true


func set_combat_focus_progress(value: float) -> void:
	if not _combat_camera_active or _camera == null:
		return
	_combat_camera_progress = clampf(value, 0.0, 1.0)
	var eased := smoothstep(0.0, 1.0, _combat_camera_progress)
	_camera.transform = _combat_camera_start_transform.interpolate_with(
		_combat_camera_focus_transform, eased
	)
	_camera.size = lerpf(_combat_camera_start_size, _combat_camera_focus_size, eased)
	if _combat_camera_actor_id != 0 and _combat_camera_target_id != 0:
		_face_unit_toward(_combat_camera_actor_id, _combat_camera_target_id)
		_face_unit_toward(_combat_camera_target_id, _combat_camera_actor_id)


func end_combat_focus() -> void:
	if not _combat_camera_active or _camera == null:
		return
	var actor_id := _combat_camera_actor_id
	var target_id := _combat_camera_target_id
	_camera.transform = _combat_camera_start_transform
	_camera.size = _combat_camera_start_size
	_camera_base_position = _camera.position
	_combat_camera_active = false
	_combat_camera_progress = 0.0
	_combat_camera_actor_id = 0
	_combat_camera_target_id = 0
	if actor_id != 0 and target_id != 0:
		_face_unit_toward(actor_id, target_id)
		_face_unit_toward(target_id, actor_id)


func combat_focus_state() -> Dictionary:
	return {
		"active": _combat_camera_active,
		"progress": _combat_camera_progress,
		"start_transform": _combat_camera_start_transform,
		"focus_transform": _combat_camera_focus_transform,
		"current_transform": _camera.transform if _camera != null else Transform3D.IDENTITY,
		"start_size": _combat_camera_start_size,
		"focus_size": _combat_camera_focus_size,
		"current_size": _camera.size if _camera != null else 0.0,
	}


func tactical_camera_state() -> Dictionary:
	return {
		"current": _camera_focus_current,
		"target": _camera_focus_target,
	}


func tactical_focus_for_cell(
	cell: Vector2i, camera_size: float, aspect: float
) -> Vector3:
	var width := float(snapshot.get("width", 0))
	var height := float(snapshot.get("height", 0))
	if width <= 0.0 or height <= 0.0:
		return Vector3(0, _camera_focus_current.y, 0)
	# Account for diagonal isometric framing so outer corners remain reachable
	# on larger maps while small boards stay cleanly centered and bounded.
	var diag_scale := 0.72 if (width >= 10.0 or height >= 8.0) else 0.82
	var visible_width := maxf(1.0, camera_size * aspect * diag_scale)
	var visible_height := maxf(1.0, camera_size * (0.72 if (width >= 10.0 or height >= 8.0) else 0.90))
	var horizontal_travel := clampf((width - visible_width) * 0.5, 0.0, width * 0.5)
	var vertical_travel := clampf((height - visible_height) * 0.5, 0.0, height * 0.5)
	var cell_position := _cell_position(cell.x, cell.y)
	return Vector3(
		clampf(cell_position.x, -horizontal_travel, horizontal_travel),
		_camera_focus_current.y,
		clampf(cell_position.z, -vertical_travel, vertical_travel)
	)


func _clamp_view_focus(point: Vector3) -> Vector3:
	var width := float(snapshot.get("width", 0))
	var height := float(snapshot.get("height", 0))
	var aspect := float(_viewport.size.x) / maxf(1.0, float(_viewport.size.y)) if _viewport != null else 16.0 / 9.0
	var diag_scale := 0.72 if (width >= 10.0 or height >= 8.0) else 0.82
	var travel_x := clampf((width - _camera.size * aspect * diag_scale) * 0.5, 0.0, width * 0.5)
	var travel_z := clampf((height - _camera.size * (0.72 if (width >= 10.0 or height >= 8.0) else 0.90)) * 0.5, 0.0, height * 0.5)
	return Vector3(clampf(point.x, -travel_x, travel_x), _camera_focus_target.y, clampf(point.z, -travel_z, travel_z))


func rotate_view(quarter_turns: int) -> void:
	if _camera == null or _combat_camera_active or stage_overview_active() or snapshot.is_empty():
		return
	_camera_quarter_turns = posmod(_camera_quarter_turns + quarter_turns, 4)
	_camera_yaw_target += float(quarter_turns) * PI * 0.5
	_update_tactical_camera(0)


func screen_direction_to_grid(direction: Vector2i) -> Vector2i:
	match _camera_quarter_turns:
		1: return Vector2i(direction.y, -direction.x)
		2: return -direction
		3: return Vector2i(-direction.y, direction.x)
		_: return direction


func camera_quarter_turns() -> int:
	return _camera_quarter_turns


func set_render_suspended(value: bool) -> void:
	var mode := SubViewport.UPDATE_DISABLED if value else SubViewport.UPDATE_ALWAYS
	if _viewport.render_target_update_mode != mode:
		_viewport.render_target_update_mode = mode


func pan_view(screen_delta: Vector2) -> void:
	if _camera == null or _combat_camera_active or stage_overview_active() or snapshot.is_empty():
		return
	var centre := size * 0.5
	var ground := Plane(Vector3.UP, 0)
	var from: Variant = ground.intersects_ray(_camera.project_ray_origin(centre), _camera.project_ray_normal(centre))
	var to: Variant = ground.intersects_ray(_camera.project_ray_origin(centre - screen_delta), _camera.project_ray_normal(centre - screen_delta))
	if from == null or to == null:
		return
	_camera_focus_target = _clamp_view_focus(_camera_focus_target + Vector3(to) - Vector3(from))
	_camera_focus_current = _camera_focus_target
	_update_tactical_camera(0)


func fling_view(velocity: Vector2) -> void:
	_pan_velocity = velocity if _ambient_motion_enabled else Vector2.ZERO


func zoom_view(factor: float) -> void:
	zoom_view_at(factor, global_position + size * 0.5)


func zoom_view_at(factor: float, screen_position: Vector2) -> void:
	if _camera == null or _combat_camera_active or stage_overview_active() or snapshot.is_empty() or factor <= 0:
		return
	var at := screen_position - global_position
	var before_size := _camera_size_target
	var ground := Plane(Vector3.UP, 0)
	var anchor: Variant = ground.intersects_ray(_camera.project_ray_origin(at), _camera.project_ray_normal(at))
	_camera_size_target = clampf(before_size / factor, 3.0, 14.0)
	var focus := _camera_focus_target
	if anchor != null:
		var offset := Vector3(anchor) - _camera_focus_current
		focus += offset * (1.0 - _camera_size_target / before_size)
	_camera_focus_target = _clamp_view_focus(focus)
	if not _ambient_motion_enabled:
		_camera.size = _camera_size_target
		_camera_focus_current = _camera_focus_target
	_update_tactical_camera(0)


func begin_stage_overview(home: Vector2i) -> void:
	if _camera == null or snapshot.is_empty():
		return
	var width := int(snapshot.width)
	var height := int(snapshot.height)
	var far_cell := Vector2i(width - 1 if home.x * 2 < width - 1 else 0,
		height - 1 if home.y * 2 < height - 1 else 0)
	var aspect := float(_viewport.size.x) / maxf(1.0, float(_viewport.size.y))
	_overview_to = tactical_focus_for_cell(home, _camera.size, aspect)
	_overview_from = tactical_focus_for_cell(far_cell, _camera.size, aspect)
	_overview_elapsed = 0.0
	if _overview_from.distance_squared_to(_overview_to) < 0.04:
		_overview_duration = 0.0
	else:
		_overview_duration = 4.0 if width > 12 or height > 9 else (2.5 if width > 8 or height > 6 else 1.5)
	_camera_focus_current = _overview_from
	_camera_focus_target = _overview_to
	_update_tactical_camera(0)


func stage_overview_active() -> bool:
	return _overview_elapsed < _overview_duration


func finish_stage_overview() -> void:
	_overview_elapsed = _overview_duration
	_camera_focus_current = _overview_to
	_camera_focus_target = _overview_to
	_update_tactical_camera(0)


func _focus_tactical_camera(cell: Vector2i) -> void:
	if _camera == null or snapshot.is_empty() or not _cell_is_valid(cell):
		return
	var aspect := 16.0 / 9.0
	if _viewport != null and _viewport.size.y > 0:
		aspect = float(_viewport.size.x) / float(_viewport.size.y)
	_camera_focus_target = tactical_focus_for_cell(cell, _camera.size, aspect)


func _cell_is_valid(cell: Vector2i) -> bool:
	return (
		cell.x >= 0 and cell.y >= 0
		and cell.x < int(snapshot.get("width", 0))
		and cell.y < int(snapshot.get("height", 0))
	)


func _looking_transform(position: Vector3, target: Vector3) -> Transform3D:
	var forward := (target - position).normalized()
	var right := forward.cross(Vector3.UP).normalized()
	var up := right.cross(forward).normalized()
	return Transform3D(Basis(right, up, -forward).orthonormalized(), position)


func unit_at(cell: Vector2i) -> Dictionary:
	for unit: Dictionary in snapshot.get("units", []):
		if unit.get("on_board", false) and int(unit.x) == cell.x and int(unit.y) == cell.y:
			return unit
	return {}


func _process(delta: float) -> void:
	_pulse += delta
	if _ambient_motion_enabled:
		_update_ambient_terrain()
	var now_msec := Time.get_ticks_msec()
	if now_msec < _hit_stop_until_msec:
		_update_camera_shake(now_msec)
		return
	for record: Dictionary in _health_trails.active.values():
		_update_health_bar(record.unit)
	_update_effects(now_msec)
	if _pan_velocity.length_squared() > 9.0:
		pan_view(_pan_velocity * delta)
		_pan_velocity *= exp(-delta * 8.0)
	_update_tactical_camera(delta)
	_update_camera_shake(now_msec)
	if _materials.has("relay_glow"):
		var relay_material: StandardMaterial3D = _materials.relay_glow
		relay_material.emission_energy_multiplier = 0.62 + sin(_pulse * 2.4) * 0.18
	for id: Variant in _pending_unit_removal.keys():
		if now_msec >= int(_pending_unit_removal[id]):
			_remove_unit(int(id))
	var active_unit := int(snapshot.get("active_unit_id", 0))
	for id: Variant in _unit_nodes.keys():
		var node: Node3D = _unit_nodes[id]
		var target: Vector3 = _unit_targets.get(id, node.position)
		var settled := target
		var travel := Vector3.ZERO
		var moving := false
		var stride_distance := float(_unit_stride_distances.get(id, 0.0))
		if _unit_motion_states.has(id):
			var sampled: Dictionary = MotionPath.sample(
				_unit_motion_states[id], now_msec
			)
			settled = _motion_world_position(sampled)
			moving = not bool(sampled.done)
			stride_distance = (
				float(_unit_motion_states[id].get("stride_origin", 0.0))
				+ float(sampled.get("distance", 0.0))
			)
			var previous_stride := float(_unit_stride_distances.get(id, 0.0))
			_unit_stride_distances[id] = stride_distance
			if moving and floori(previous_stride) != floori(stride_distance) and visible:
				PCAudio.play_cue("move")
				_spawn_footstep(settled)
			var direction := Vector2(sampled.direction)
			travel = Vector3(direction.x, 0, direction.y)
			if sampled.done:
				_unit_motion_states.erase(id)
		var animation_config: Dictionary = profile_config.get("animation", {})
		var animation_locked := now_msec < int(_unit_animation_lock_until.get(id, 0))
		var gait := Locomotion.pose(stride_distance, animation_config)
		if moving and not animation_locked:
			_face_unit_in_direction(
				int(id), travel,
				minf(1.0, delta * float(animation_config.get("turnSpeed", 12.0)))
			)
		if moving:
			settled.y += float(gait.bob)
		if _unit_lunge_states.has(id):
			settled += _sample_lunge(int(id), now_msec)
		if moving and _authored_units.has(id) and not animation_locked:
			_play_unit_animation(int(id), "move")
			_sync_unit_stride_animation(int(id), float(gait.animation_time))
		elif _authored_units.has(id) and not animation_locked:
			_play_unit_animation(int(id), "idle")
		node.position = settled
		if _unit_sprites.has(id):
			if not animation_locked:
				_set_sprite_animation(int(id), "move" if moving else "idle")
			var sprite: Sprite3D = _unit_sprites[id]
			var unit := _unit_by_id(int(id))
			if not unit.is_empty():
				_apply_sprite_frame(
					sprite, unit, int(id), now_msec,
					stride_distance if moving else -1.0
				)
			sprite.rotation.z = float(gait.sway) if moving else 0.0
			var material := sprite.material_override as ShaderMaterial
			var remaining := int(_unit_flash_until.get(id, 0)) - now_msec
			material.set_shader_parameter("flash_amount", clampf(float(remaining) / 120.0, 0.0, 0.76))
			material.set_shader_parameter("flash_colour", _unit_flash_colours.get(id, Color.WHITE))
			material.set_shader_parameter("acted", unit.get("has_acted", false) and unit.get("on_board", false))
			if _unit_dissolve_start.has(id):
				var elapsed := float(now_msec - int(_unit_dissolve_start[id])) * battle_speed
				material.set_shader_parameter("dissolve_amount", clampf(elapsed / 660.0, 0.0, 1.0))
			else:
				material.set_shader_parameter("dissolve_amount", 0.0)
		var halo := node.get_node_or_null("SelectionHalo") as MeshInstance3D
		if halo != null:
			halo.visible = int(id) in selected_units or int(id) == initiative_preview_unit or int(id) == active_unit
			if halo.visible and _ambient_motion_enabled:
				halo.scale = Vector3.ONE * (1.0 + sin(_pulse * 4.0) * 0.06)
	# Follow the rendered unit, not its already-accepted destination. The keep
	# therefore opens as the character crosses the doorway during locomotion,
	# while the board, camera, and unit continue their existing paths unchanged.
	_update_castle_reveal_target()
	_update_castle_reveal(delta)
	_update_castle_unit_presentation()
	_update_scenery_occlusion(delta)


func _update_tactical_camera(delta: float) -> void:
	if _camera == null or _combat_camera_active:
		return
	if stage_overview_active():
		_overview_elapsed = minf(_overview_duration, _overview_elapsed + maxf(0.0, delta))
		var progress := _overview_elapsed / _overview_duration
		_camera_focus_current = _overview_from.lerp(_overview_to, smoothstep(0.0, 1.0, progress))
		_camera_focus_target = _overview_to
	else:
		var blend := 1.0 - exp(-maxf(0.0, delta) * 7.5)
		_camera_focus_current = _camera_focus_current.lerp(_camera_focus_target, blend)
	var yaw_blend := 1.0 - exp(-maxf(0.0, delta) * 10.0) if _ambient_motion_enabled and delta > 0.0 else 1.0
	var punch_offset := 0.0
	var now_cam := Time.get_ticks_msec()
	if now_cam < _camera_punch_until and camera_impulse_enabled and _ambient_motion_enabled:
		var remain := clampf(float(_camera_punch_until - now_cam) / 280.0, 0.0, 1.0)
		punch_offset = -_camera_punch_amount * sin(remain * PI)
	if delta > 0.0 and _ambient_motion_enabled:
		_camera.size = lerpf(_camera.size, maxf(3.2, _camera_size_target + punch_offset), 1.0 - exp(-delta * 11.0))
		if absf(_camera.size - _camera_size_target) < 0.004:
			_camera.size = _camera_size_target
	elif not _ambient_motion_enabled:
		_camera.size = _camera_size_target
	var yaw := lerpf(_camera_yaw, _camera_yaw_target, yaw_blend)
	if absf(yaw - _camera_yaw_target) < 0.001:
		yaw = _camera_yaw_target
	_camera_tactical_offset = _camera_tactical_offset.rotated(Vector3.UP, yaw - _camera_yaw)
	_camera_yaw = yaw
	_camera_base_position = _camera_focus_current + _camera_tactical_offset
	_camera.position = _camera_base_position
	_camera.look_at(_camera_focus_current, Vector3.UP)


func _rebuild_terrain() -> void:
	if snapshot.is_empty() or terrain.is_empty() or _terrain_root == null:
		return
	_scenery_occluders.clear()
	_scenery_geometries_cache.clear()
	_watch_ruin_topology.clear()
	_occlusion_elapsed = 0.0
	_ambient_props.clear()
	_ambient_particles.clear()
	_ambient_water_materials.clear()
	_terrain_root.hide()
	_terrain_root.queue_free()
	_terrain_root = Node3D.new()
	_world.add_child(_terrain_root)
	_detect_cluster_landmarks()
	_detect_castle_landmark()
	var width := int(snapshot.width)
	var height := int(snapshot.height)
	var depth := _surrounding_depth()
	var natural_batches: Dictionary = {}
	if _uses_natural_terrain():
		_prepare_natural_terrain(width, height, depth)
	_box(
		_terrain_root, Vector3(0, -0.30, 0),
		Vector3(
			float(width + depth * 2) + 0.18,
			0.18,
			float(height + depth * 2) + 0.18
		),
		_material("foundation", _palette("foundation", Color("0d1820")), 1.0)
	)
	if _uses_natural_terrain() and not snapshot.has("player_sight"):
		_build_terrain_skirt(width, height, depth)
	var ring_index := 0
	for outside_y in range(-depth, height + depth):
		for outside_x in range(-depth, width + depth):
			if outside_x >= 0 and outside_y >= 0 and outside_x < width and outside_y < height:
				continue
			var outside_kind := _surrounding_kind(outside_x, outside_y, ring_index)
			if _uses_natural_terrain():
				_build_natural_tile(outside_x, outside_y, outside_kind, natural_batches)
			elif String(profile_config.get("terrainRenderer", render_profile)) == "voxel":
				_build_voxel_tile(outside_x, outside_y, outside_kind)
			else:
				_build_diorama_tile(outside_x, outside_y, outside_kind)
			ring_index += 1
	var sight: Array = snapshot.get("player_sight", [])
	for y in height:
		for x in width:
			var index := y * width + x
			if not sight.is_empty() and int(sight[index]) == 0:
				continue
			var kind := int(terrain[index]) if index < terrain.size() else 9
			if kind == 255:
				kind = 9
			if _uses_natural_terrain():
				_build_natural_tile(x, y, kind, natural_batches)
				continue
			if not _landmark_cells.has(Vector2i(x, y)) and _create_authored_tile(x, y, kind):
				continue
			if String(profile_config.get("terrainRenderer", render_profile)) == "voxel":
				_build_voxel_tile(x, y, kind)
			else:
				_build_diorama_tile(x, y, kind)
	# Chunked material batches preserve tile detail and keep offscreen terrain culled.
	for key: Vector3i in natural_batches:
		var ground := MeshInstance3D.new()
		ground.name = "NaturalGround"
		ground.mesh = natural_batches[key].commit()
		ground.material_override = _natural_ground.material_for(key.z)
		ground.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
		_terrain_root.add_child(ground)
	if _natural_scenery != null:
		_natural_scenery.flush_grass(_terrain_root)
		_natural_scenery.flush_border_trees(_terrain_root)
	_build_cluster_landmarks()
	_build_castle_landmark()
	_build_biome_atmosphere()


func _build_terrain_skirt(width: int, height: int, depth: int) -> void:
	var builder := SurfaceTool.new()
	builder.begin(Mesh.PRIMITIVE_TRIANGLES)
	var left := -depth
	var right := width + depth
	var top := -depth
	var bottom := height + depth
	var corners := [Vector2i(left, top), Vector2i(right, top), Vector2i(right, bottom), Vector2i(left, bottom)]
	var surface := Color("73644f").lerp(Color(SEASONAL_LIGHT[terrain_theme][2]), 0.33)
	for side in corners.size():
		var start: Vector2i = corners[side]
		var end: Vector2i = corners[(side + 1) % 4]
		var step := Vector2i((end - start).sign())
		var count := absi(end.x - start.x) + absi(end.y - start.y)
		var normal := Vector3(step.y, 0, -step.x)
		for offset in count:
			var a := start + step * offset
			var b := a + step
			var point_a := _cell_position(a.x, a.y) - Vector3(0.5, 0, 0.5)
			var point_b := _cell_position(b.x, b.y) - Vector3(0.5, 0, 0.5)
			point_a.y = _natural_ground.corner_height(a)
			point_b.y = _natural_ground.corner_height(b)
			for layer in 4:
				var t0 := float(layer) / 4.0
				var t1 := float(layer + 1) / 4.0
				var a0 := point_a + normal * t0 * 0.34 - Vector3.UP * t0 * 3.4
				var b0 := point_b + normal * t0 * 0.34 - Vector3.UP * t0 * 3.4
				var a1 := point_a + normal * t1 * 0.34 - Vector3.UP * t1 * 3.4
				var b1 := point_b + normal * t1 * 0.34 - Vector3.UP * t1 * 3.4
				var c0 := surface.darkened(t0 * 0.52 + float(posmod(offset * 11 + layer * 5, 8)) * 0.012)
				var c1 := surface.darkened(t1 * 0.58 + float(posmod(offset * 11 + layer * 5, 8)) * 0.012)
				builder.set_color(c0); builder.add_vertex(a0)
				builder.set_color(c0); builder.add_vertex(b0)
				builder.set_color(c1); builder.add_vertex(a1)
				builder.set_color(c1); builder.add_vertex(a1)
				builder.set_color(c0); builder.add_vertex(b0)
				builder.set_color(c1); builder.add_vertex(b1)
	builder.generate_normals()
	var skirt := MeshInstance3D.new()
	skirt.mesh = builder.commit()
	var material := StandardMaterial3D.new()
	material.vertex_color_use_as_albedo = true
	material.roughness = 1.0
	material.cull_mode = BaseMaterial3D.CULL_DISABLED
	skirt.material_override = material
	skirt.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
	_terrain_root.add_child(skirt)


func _build_biome_atmosphere() -> void:
	if snapshot.has("player_sight") or not _uses_natural_terrain():
		return
	var colours := [Color("e0cf8390"), Color("ce763fbb"), Color("ebf4ffff"), Color("dc843bbb")]
	var motes := _make_particles(_terrain_root, colours[terrain_theme], 0.045 if terrain_theme == 1 else 0.028)
	_ambient_particles.append(motes)
	motes.position.y = 2.5
	motes.emission_shape = CPUParticles3D.EMISSION_SHAPE_BOX
	motes.emission_box_extents = Vector3(float(snapshot.width) * 0.5, 0.7, float(snapshot.height) * 0.5)
	motes.amount = 22 if OS.has_feature("android") else 48
	motes.lifetime = 5.5
	motes.gravity = Vector3(0.016, -0.048 if terrain_theme in [1, 2] else 0.012, 0.008)
	motes.initial_velocity_min = 0.03
	motes.initial_velocity_max = 0.14
	motes.angle_min = -180.0
	motes.angle_max = 180.0
	motes.angular_velocity_min = -20.0
	motes.angular_velocity_max = 20.0
	motes.emitting = _ambient_motion_enabled and RenderQuality.effective() != "low"


func _update_ambient_particles() -> void:
	var enabled := _ambient_motion_enabled and RenderQuality.effective() != "low"
	for particles: CPUParticles3D in _ambient_particles:
		particles.emitting = enabled


func _make_particles(parent: Node3D, colour: Color, radius: float, soft := false) -> CPUParticles3D:
	var particles := CPUParticles3D.new()
	particles.emitting = false
	particles.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
	var quad := QuadMesh.new()
	quad.size = Vector2.ONE * radius
	var material := StandardMaterial3D.new()
	material.albedo_color = colour
	material.billboard_mode = BaseMaterial3D.BILLBOARD_ENABLED
	material.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA
	material.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
	if soft:
		if _soft_particle_texture == null:
			var falloff := Gradient.new()
			falloff.colors = PackedColorArray([Color.WHITE, Color(1.0, 1.0, 1.0, 0.0)])
			_soft_particle_texture = GradientTexture2D.new()
			_soft_particle_texture.gradient = falloff
			_soft_particle_texture.width = 32
			_soft_particle_texture.height = 32
			_soft_particle_texture.fill = GradientTexture2D.FILL_RADIAL
			_soft_particle_texture.fill_from = Vector2(0.5, 0.5)
			_soft_particle_texture.fill_to = Vector2(1.0, 0.5)
		material.albedo_texture = _soft_particle_texture
	quad.material = material
	particles.mesh = quad
	parent.add_child(particles)
	return particles


func _spawn_footstep(at: Vector3) -> void:
	if not _ambient_motion_enabled or RenderQuality.effective() == "low":
		return
	var cell := Vector2i(_cell_from_world(at).round())
	if not outcome_cell_is_visible(cell):
		return
	var kind: int = _natural_ground.kind_at(cell) if _natural_ground != null else 9
	var dust := _make_particles(_effect_root, Color(_terrain_colour(kind).lightened(0.45), 0.46), 0.065)
	dust.position = at + Vector3.UP * 0.04
	dust.amount = 5
	dust.lifetime = 0.35
	dust.one_shot = true
	dust.explosiveness = 1.0
	dust.gravity = Vector3.UP * 0.2
	dust.initial_velocity_max = 0.20
	dust.finished.connect(dust.queue_free)
	dust.emitting = true


func _uses_natural_terrain() -> bool:
	# The landscape belongs to the authored theme, independent of campaign IDs
	# or unit styles. Explicit scenes retain their original placement and shape.
	return (
		not _has_custom_terrain_bindings
		and String(profile_config.get("landscapeRenderer", "natural")) == "natural"
		and terrain_theme in [0, 1, 2, 3]
	)


func _natural_terrain_family() -> String:
	return "natural_" + str(["temperate", "autumn", "winter", "ashland"][terrain_theme]) if _uses_natural_terrain() else "default"


func _detect_cluster_landmarks() -> void:
	_landmark_cells.clear()
	_landmark_anchors.clear()
	var width := int(snapshot.get("width", 0))
	var height := int(snapshot.get("height", 0))
	for y in range(maxi(0, height - 1)):
		for x in range(maxi(0, width - 1)):
			var anchor := Vector2i(x, y)
			if _landmark_cells.has(anchor):
				continue
			var cells := [
				anchor, Vector2i(x + 1, y),
				Vector2i(x, y + 1), Vector2i(x + 1, y + 1),
			]
			var complete := true
			var anchor_index := y * width + x
			var landmark_kind := (
				str(terrain_features[anchor_index])
				if anchor_index < terrain_features.size() else ""
			)
			if (
				not SceneryStyle.is_house_kind(landmark_kind)
				and not SceneryStyle.is_cutout_landmark(landmark_kind)
				and landmark_kind not in ["ancient_grove", "abandoned_cart", "village_well", "watchtower", "walled_garden"]
			):
				continue
			for cell: Vector2i in cells:
				var index := cell.y * width + cell.x
				if (
					index >= terrain.size() or index >= terrain_features.size()
					or int(terrain[index]) != 3
					or str(terrain_features[index]) != landmark_kind
					or _landmark_cells.has(cell)
				):
					complete = false
					break
			if not complete:
				continue
			_landmark_anchors[anchor] = landmark_kind
			for cell: Vector2i in cells:
				_landmark_cells[cell] = landmark_kind


func _build_cluster_landmarks() -> void:
	for anchor_value: Variant in _landmark_anchors:
		var anchor: Vector2i = anchor_value
		if str(_landmark_anchors[anchor]) == "ancient_grove":
			_build_ancient_grove(anchor)
		elif SceneryStyle.is_house_kind(str(_landmark_anchors[anchor])):
			_build_village_house(anchor, str(_landmark_anchors[anchor]))
		elif SceneryStyle.is_cutout_landmark(str(_landmark_anchors[anchor])):
			_build_landmark_cutout(anchor, str(_landmark_anchors[anchor]))
		else:
			var kind := str(_landmark_anchors[anchor])
			var prop: Node3D = _settlement_scenery.build(_terrain_root, kind, _village_house_variation(anchor))
			prop.position = _landmark_centre(anchor) + Vector3(0, 0.20, 0)
			_register_ambient_terrain(prop, 9)
			_scenery_occluders.append({"node": prop, "alpha": 1.0, "blocked": false, "materials": []})


func _detect_castle_landmark() -> void:
	_castle_bounds = Rect2i()
	_castle_roof = null
	_castle_roof_material = null
	_castle_upper_materials.clear()
	_castle_reveal_progress = 0.0
	_castle_reveal_target = 0.0
	_castle_revealed = false
	_castle_bounds = TerrainSceneSelector.keep_bounds(terrain_features,
		int(snapshot.get("width", 0)), int(snapshot.get("height", 0)))


func _build_castle_landmark() -> void:
	if _castle_bounds.size == Vector2i.ZERO or snapshot.has("player_sight"):
		return
	# The keep is part of the board, not a billboard hovering over it. Its wall,
	# doorway, floor and dais geometry are built by the authored cells below.
	# This grounded roof only occludes the four-by-four room until an allied unit
	# crosses a doorway, then fades away like local fog of war.
	var room_min := _castle_bounds.position + Vector2i.ONE
	var room_max := _castle_bounds.end - Vector2i(2, 2)
	var first := _cell_position(room_min.x, room_min.y)
	var last := _cell_position(room_max.x, room_max.y)
	var centre := (first + last) * 0.5
	_castle_roof = Node3D.new()
	_castle_roof.position = centre
	_castle_roof.set_meta("landmark_style", "medieval_castle_roof")
	_castle_roof.set_meta("castle_layer", "roof")
	_castle_roof.set_meta("grounded_bounds", _castle_bounds)
	_terrain_root.add_child(_castle_roof)
	_castle_roof_material = StandardMaterial3D.new()
	_castle_roof_material.albedo_color = Color("aaa191")
	StoneKeep.apply_masonry(_castle_roof_material)
	_castle_roof_material.roughness = 0.92
	_castle_roof_material.transparency = BaseMaterial3D.TRANSPARENCY_DISABLED
	_castle_roof_material.cull_mode = BaseMaterial3D.CULL_BACK
	var light: StandardMaterial3D = _castle_roof_material.duplicate()
	light.albedo_color = Color("b9b09d")
	var dark: StandardMaterial3D = _castle_roof_material.duplicate()
	dark.albedo_color = Color("323b39")
	dark.albedo_texture = null
	var banner: StandardMaterial3D = _castle_roof_material.duplicate()
	banner.albedo_color = Color("8e3631")
	banner.albedo_texture = null
	_castle_upper_materials.assign([_castle_roof_material, light, dark, banner])
	_castle_upper_materials.append(StoneKeep.upper_storey(_castle_roof, _castle_roof_material, light, dark, banner))
	_update_castle_reveal_target()


func _update_castle_reveal_target() -> void:
	var positions: Array = []
	for id: Variant in _unit_nodes:
		var unit := _unit_by_id(int(id)).duplicate()
		var visual := _cell_from_world((_unit_nodes[id] as Node3D).position)
		unit["x"] = visual.x
		unit["y"] = visual.y
		positions.append(unit)
	_visibility.reveal_from_positions(positions)
	var state := _visibility.presentation_state()
	_castle_revealed = int(state.explored_count) > 0
	_castle_reveal_target = 1.0 if _castle_revealed else 0.0


func _update_castle_reveal(delta: float) -> void:
	_visibility.advance(delta, _ambient_motion_enabled)
	var state := _visibility.presentation_state()
	_castle_reveal_progress = float(state.progress)
	for index: int in _visibility_cover_materials:
		var cover_material: StandardMaterial3D = _visibility_cover_materials[index]
		var cover_colour := cover_material.albedo_color
		cover_colour.a = float(cover_material.get_meta("visibility_opacity", 0.82)) * (1.0 - _visibility.visibility_at(index))
		cover_material.albedo_color = cover_colour
	if _castle_roof == null or _castle_roof_material == null:
		return
	var eased := smoothstep(0.0, 1.0, _castle_reveal_progress)
	var roof_colour := _castle_roof_material.albedo_color
	roof_colour.a = 1.0 - eased
	for material: StandardMaterial3D in _castle_upper_materials:
		var colour := material.albedo_color
		colour.a = roof_colour.a
		material.albedo_color = colour
		material.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA if colour.a < 0.999 else BaseMaterial3D.TRANSPARENCY_DISABLED
	_castle_roof.visible = roof_colour.a > 0.01
	_castle_roof.set_meta("castle_reveal", _castle_reveal_progress)


func _update_castle_unit_presentation() -> void:
	# Units in the room stay hidden under its closed roof, then become visible on
	# the live castle floor as the roof fades. This changes presentation only;
	# simulation coordinates and movement remain authoritative.
	var width := int(snapshot.get("width", 0))
	for id: Variant in _unit_nodes:
		var alpha := 1.0
		var foreground := false
		var visual := _cell_from_world((_unit_nodes[id] as Node3D).position)
		var cell := Vector2i(roundi(visual.x), roundi(visual.y))
		if cell.x >= 0 and cell.y >= 0 and cell.x < width:
			var index := cell.y * width + cell.x
			alpha = _visibility.visibility_at(index)
			foreground = alpha > 0.0 and alpha < 1.0
		if _unit_sprites.has(id):
			var sprite: Sprite3D = _unit_sprites[id]
			var tint := sprite.modulate
			tint.a = alpha
			sprite.modulate = tint
			(sprite.material_override as ShaderMaterial).set_shader_parameter("visibility", alpha)
			var unit_root := _unit_nodes[id] as Node3D
			for decal_name in ["ContactShadow", "SelectionHalo"]:
				var decal := unit_root.get_node_or_null(decal_name) as MeshInstance3D
				if decal != null and alpha < 0.5:
					decal.hide()
				elif decal != null and decal_name == "ContactShadow":
					decal.show()
			sprite.no_depth_test = foreground
			sprite.render_priority = 2 if foreground else 0
		elif _unit_nodes.has(id):
			(_unit_nodes[id] as Node3D).visible = alpha > 0.01
		if _health_sprites.has(id):
			var health: Sprite3D = _health_sprites[id]
			var health_tint := health.modulate
			health_tint.a = alpha
			health.modulate = health_tint
			health.no_depth_test = foreground
			health.render_priority = 2 if foreground else 0


func castle_presentation_state() -> Dictionary:
	var reveal := smoothstep(0.0, 1.0, _castle_reveal_progress)
	return {
		"bounds": _castle_bounds,
		"valid_footprint": _castle_bounds.size == Vector2i(6, 6),
		"modular_roof_cells": _modular_castle_roof_count,
		"revealed": _castle_revealed,
		"terrain_family": _natural_terrain_family(),
		"target": _castle_reveal_target,
		"progress": _castle_reveal_progress,
		"roof_alpha": 1.0 - reveal if _castle_roof != null else -1.0,
		"interior_visibility": reveal if _castle_roof != null else -1.0,
	}


func visibility_presentation_state() -> Dictionary:
	return _visibility.presentation_state()


func _configure_visual_visibility() -> void:
	_visibility.configure(
		visual_visibility, terrain_features,
		int(snapshot.get("width", 0)), int(snapshot.get("height", 0)),
		_castle_bounds.size == Vector2i(6, 6), snapshot.get("player_sight", [])
	)
	_visibility_cover_materials.clear()
	if _visibility_cover_root != null:
		_visibility_cover_root.hide()
		_visibility_cover_root.queue_free()
	_visibility_cover_root = Node3D.new()
	_visibility_cover_root.name = "VisualVisibility"
	_terrain_root.add_child(_visibility_cover_root)
	var width := int(snapshot.get("width", 0))
	_modular_castle_roof_count = 0
	for index: int in _visibility.hidden_cells():
		var x := index % width
		var y := index / width
		if _visibility.uses_native_sight():
			_build_sight_cover(x, y, index, null)
			continue
		var material := StandardMaterial3D.new()
		material.albedo_color = Color(0.025, 0.045, 0.065, 0.82)
		material.roughness = 1.0
		material.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA
		material.cull_mode = BaseMaterial3D.CULL_DISABLED
		var modular_roof := _castle_roof == null and _terrain_feature_at(x, y) in ["castle_floor", "castle_dais"]
		if modular_roof:
			material.albedo_color = Color("aaa191")
			StoneKeep.apply_masonry(material)
			material.set_meta("visibility_opacity", 1.0)
			_modular_castle_roof_count += 1
		var cover := _box(
			_visibility_cover_root,
			_cell_position(x, y) + Vector3(0, _surface_height(x, y) + (1.26 if modular_roof else 0.055), 0),
			Vector3(0.998, 0.18, 0.998) if modular_roof else Vector3(0.96, 0.035, 0.96), material
		)
		cover.set_meta("visual_visibility_cell", index)
		_visibility_cover_materials[index] = material


func _shared_sight_material(unseen: bool) -> StandardMaterial3D:
	if unseen:
		if _sight_unseen_material == null:
			_sight_unseen_material = StandardMaterial3D.new()
			_sight_unseen_material.albedo_color = Color("182130")
			_sight_unseen_material.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
			_sight_unseen_material.transparency = BaseMaterial3D.TRANSPARENCY_DISABLED
			_sight_unseen_material.cull_mode = BaseMaterial3D.CULL_DISABLED
		return _sight_unseen_material
	if _sight_shroud_material == null:
		_sight_shroud_material = StandardMaterial3D.new()
		_sight_shroud_material.albedo_color = Color(Color("182130"), 0.58)
		_sight_shroud_material.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
		_sight_shroud_material.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA
		_sight_shroud_material.cull_mode = BaseMaterial3D.CULL_DISABLED
	return _sight_shroud_material


func _build_sight_cover(x: int, y: int, index: int, _material: StandardMaterial3D) -> void:
	var unseen := _visibility.is_unseen(index)
	var shared := _shared_sight_material(unseen)
	var at := _cell_position(x, y)
	var cover: MeshInstance3D
	if not unseen and _uses_natural_terrain() and _natural_ground != null and _river_crossing_axis(x, y) == 0:
		cover = MeshInstance3D.new()
		cover.mesh = _natural_ground.mesh_for(Vector2i(x, y))
		cover.position = at + Vector3(0, 0.012, 0)
		cover.material_override = shared
		_visibility_cover_root.add_child(cover)
	else:
		at.y = _surface_height(x, y) + 0.04
		cover = _box(_visibility_cover_root, at, Vector3(1.0, 0.035, 1.0), shared)
	cover.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
	cover.set_meta("visual_visibility_cell", index)


func _landmark_centre(anchor: Vector2i) -> Vector3:
	var centre := (_cell_position(anchor.x, anchor.y) + _cell_position(anchor.x + 1, anchor.y + 1)) * 0.5
	if _uses_natural_terrain() and _natural_ground != null:
		# Existing cutouts were grounded on the old 0.20-high landmark pads.
		centre.y = _natural_ground.height_at(anchor) - 0.20
	return centre


func _build_village_house(anchor: Vector2i, kind := "village_house") -> void:
	var centre := _landmark_centre(anchor)
	var family := kind.trim_suffix("_house") if kind != "village_house" else _landmark_visual_style("village_house")
	var placement := SceneryStyle.house_at(anchor, family)
	centre += Vector3(float(placement.offset[0]), 0, float(placement.offset[1]))
	if _build_house_cutout(centre, int(placement.drawing), bool(placement.mirror), family):
		_build_house_foundation(anchor, centre)
		return
	# Missing art keeps the footprint visible; exported builds include the assets.
	_build_medieval_village_house(centre, _village_house_variation(anchor), bool(placement.mirror))


func _build_house_foundation(anchor: Vector2i, centre: Vector3) -> void:
	if not _uses_natural_terrain() or _natural_ground == null:
		return
	var surface: float = _natural_ground.height_at(anchor)
	_settlement_ground_patch(Vector3(centre.x, surface + 0.022, centre.z), Vector2(1.52, 1.21),
		"foundation", Color(0.38, 0.32, 0.24, 0.75))
	var best := INF
	var street := Vector3.ZERO
	for edge: Vector2i in TerrainSceneSelector.CARDINAL_OFFSETS:
		for lane in 2:
			var road := anchor + (
				Vector2i(lane, -1 if edge.y < 0 else 2) if edge.y != 0
				else Vector2i(-1 if edge.x < 0 else 2, lane)
			)
			if not _cell_is_valid(road) or _natural_ground.kind_at(road) not in [1, 12]:
				continue
			var at := _cell_position(road.x, road.y)
			var distance := centre.distance_squared_to(at)
			if distance < best:
				best = distance
				street = at - Vector3(edge.x, 0, edge.y) * 0.48
	if best == INF:
		return
	var door := Vector2(centre.x, centre.z)
	var end := Vector2(street.x, street.z)
	var direction := end - door
	var midpoint := door.lerp(end, 0.53)
	var path := _settlement_ground_patch(Vector3(midpoint.x, surface + 0.016, midpoint.y),
		Vector2(0.41, direction.length() + 0.22), "doorstep", Color(0.43, 0.34, 0.23, 0.69))
	path.rotation.y = atan2(direction.x, direction.y)


func _settlement_ground_patch(at: Vector3, extent: Vector2, style: String, tint: Color) -> MeshInstance3D:
	var material_key := "settlement_ground_%s" % style
	if not _materials.has(material_key):
		var material := ShaderMaterial.new()
		material.shader = SettlementGroundShader
		material.set_shader_parameter("tint", tint)
		_materials[material_key] = material
	var patch := MeshInstance3D.new()
	var plane := PlaneMesh.new()
	plane.size = extent
	patch.mesh = plane
	patch.material_override = _materials[material_key]
	patch.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
	patch.position = at
	_terrain_root.add_child(patch)
	return patch


func _landmark_visual_style(kind: String) -> String:
	var values: Dictionary = profile_config.get("landmarks", {})
	var configured := String(values.get("%sStyle" % kind, "")).strip_edges().to_lower()
	if not configured.is_empty():
		return configured
	for candidate: String in ["medieval", "sengoku", "pirates", "scifi", "mythical", "nature", "undead"]:
		if kind.begins_with(candidate + "_"):
			return candidate
	return "medieval"


func _village_house_variation(anchor: Vector2i) -> int:
	return int(SceneryStyle.house_at(anchor).drawing)


func _build_medieval_village_house(centre: Vector3, variation: int, mirror := false) -> void:
	if _build_house_cutout(centre, variation, mirror):
		return
	var house := Node3D.new()
	house.position = centre
	house.rotation.y = PI * 0.5 if variation in [1, 3] else 0.0
	house.set_meta("landmark_style", "medieval")
	house.set_meta("landmark_variation", variation)
	_terrain_root.add_child(house)

	var plaster_base := _palette("housePlaster", Color("d8c39b"))
	var roof_base := _palette("houseRoof", Color("8d4935"))
	var plaster_colours := [
		plaster_base, plaster_base.darkened(0.08),
		plaster_base.lightened(0.08), plaster_base.darkened(0.15),
	]
	var roof_colours := [
		roof_base, roof_base.darkened(0.18),
		Color("76513b"), roof_base.lightened(0.10),
	]
	var timber := _material(
		"medieval_house_timber", _palette("houseTimber", Color("563824")), 0.98
	)
	var plaster := _material(
		"medieval_house_plaster_%d" % variation,
		plaster_colours[variation], 0.94
	)
	var roof := _material(
		"medieval_house_roof_%d" % variation,
		roof_colours[variation], 0.98
	)
	var stone := _material(
		"medieval_house_stone", _palette("houseStone", Color("716b5e")), 1.0
	)
	var stone_light := _material(
		"medieval_house_stone_light",
		_palette("houseStoneLight", Color("908878")), 1.0
	)
	var door := _material(
		"medieval_house_door", _palette("houseDoor", Color("34261d")), 1.0
	)
	var window := _material(
		"medieval_house_window", _palette("houseWindow", Color("80a8a4")), 0.34
	)
	var chimney := _material(
		"medieval_house_chimney", _palette("houseChimney", Color("664a3c")), 1.0
	)

	var width: float = [1.54, 1.68, 1.48, 1.64][variation]
	var depth: float = [1.42, 1.34, 1.52, 1.38][variation]
	var wall_height: float = [0.72, 0.78, 0.92, 0.74][variation]
	var wall_y := 0.24 + wall_height * 0.5
	var wall_top := 0.24 + wall_height
	_box(house, Vector3(0, 0.12, 0), Vector3(width + 0.10, 0.24, depth + 0.10), stone)
	_box(house, Vector3(0, wall_y, 0), Vector3(width, wall_height, depth), plaster)

	# Irregular foundation stones keep the base from reading as one clean box.
	for stone_index in 5:
		var stone_x := -width * 0.38 + float(stone_index) * width * 0.19
		var stone_width := width * (0.17 if stone_index % 2 == 0 else 0.15)
		_box(
			house, Vector3(stone_x, 0.17, depth * 0.5 + 0.055),
			Vector3(stone_width, 0.16, 0.08),
			stone_light if stone_index % 2 == 0 else stone
		)

	# Heavy posts, belts and braces carry the Medieval visual language from the
	# reference art into real board geometry.
	for x_offset in [-width * 0.46, width * 0.46]:
		for z_offset in [-depth * 0.46, depth * 0.46]:
			_box(house, Vector3(x_offset, wall_y, z_offset), Vector3(0.09, wall_height + 0.06, 0.09), timber)
	for z_offset in [-depth * 0.505, depth * 0.505]:
		_box(house, Vector3(0, 0.34, z_offset), Vector3(width + 0.08, 0.08, 0.065), timber)
		_box(house, Vector3(0, wall_top - 0.08, z_offset), Vector3(width + 0.08, 0.08, 0.065), timber)
	for x_offset in [-width * 0.30, width * 0.30]:
		var brace := _box(
			house, Vector3(x_offset, wall_y, depth * 0.51),
			Vector3(0.065, wall_height * 0.72, 0.065), timber
		)
		brace.rotation_degrees.z = 31.0 if x_offset < 0.0 else -31.0

	var roof_y := wall_top + 0.20
	var roof_half := width * 0.62
	for roof_side in [-1, 1]:
		var roof_panel := _box(
			house, Vector3(float(roof_side) * width * 0.25, roof_y, 0),
			Vector3(roof_half, 0.13, depth + 0.28), roof
		)
		roof_panel.rotation_degrees.z = float(roof_side) * -31.0
	_box(house, Vector3(0, roof_y + 0.20, 0), Vector3(0.10, 0.10, depth + 0.31), timber)

	# Doors and windows face a road-facing side of the rotated building.
	var front_z := depth * 0.505
	var door_x := width * (0.24 if variation % 2 == 0 else -0.24)
	_box(house, Vector3(door_x, 0.47, front_z + 0.038), Vector3(0.34, 0.58, 0.045), door)
	_box(house, Vector3(-door_x, 0.58, front_z + 0.042), Vector3(0.32, 0.27, 0.05), timber)
	_box(house, Vector3(-door_x, 0.58, front_z + 0.048), Vector3(0.24, 0.19, 0.055), window)
	_box(house, Vector3(-width * 0.505, 0.58, -depth * 0.12), Vector3(0.05, 0.30, 0.30), timber)
	_box(house, Vector3(-width * 0.512, 0.58, -depth * 0.12), Vector3(0.055, 0.21, 0.21), window)

	if variation != 2:
		var chimney_x := width * (-0.28 if variation == 0 else 0.27)
		_box(house, Vector3(chimney_x, wall_top + 0.38, -depth * 0.16), Vector3(0.20, 0.64, 0.22), chimney)
		_box(house, Vector3(chimney_x, wall_top + 0.71, -depth * 0.16), Vector3(0.27, 0.09, 0.29), chimney)

	# Two variants gain an asymmetric lean-to or porch, giving a settlement a
	# believable family of buildings rather than six colour-swapped clones.
	if variation in [1, 3]:
		var side := 1.0 if variation == 1 else -1.0
		var annex_x := side * (width * 0.5 + 0.18)
		_box(house, Vector3(annex_x, 0.31, -0.10), Vector3(0.42, 0.48, depth * 0.68), plaster)
		var annex_roof := _box(
			house, Vector3(annex_x + side * 0.02, 0.62, -0.10),
			Vector3(0.54, 0.10, depth * 0.78), roof
		)
		annex_roof.rotation_degrees.z = side * -12.0


func _build_house_cutout(centre: Vector3, variation: int, mirror := false, family := "medieval") -> bool:
	var style: Dictionary = SceneryStyle.document().houses
	var path: String = "res://" + str(style.drawings[variation % style.drawings.size()])
	if not ResourceLoader.exists(path):
		return false
	var resource: Resource = load(path)
	if not resource is Texture2D:
		return false
	var house := Sprite3D.new()
	house.texture = resource as Texture2D
	# Match the consoles' canvas and plant its lower edge on the plot. A fixed
	# centre height buried the doorway and foundation when the camera tilted.
	var side := float(style.portableCanvasSide)
	var up_y := absf(_camera.global_basis.y.y) if _camera != null else cos(deg_to_rad(40.0))
	house.position = centre + Vector3(0, 0.20 + side * 0.5 * up_y, 0)
	house.pixel_size = side / float(house.texture.get_height())
	house.flip_h = mirror
	house.billboard = BaseMaterial3D.BILLBOARD_ENABLED
	house.alpha_cut = SpriteBase3D.ALPHA_CUT_DISCARD
	house.shaded = true
	house.double_sided = true
	house.set_meta("landmark_style", family)
	house.set_meta("landmark_variation", variation)
	house.set_meta("landmark_asset", path)
	_terrain_root.add_child(house)
	if _natural_scenery != null:
		house.material_override = _natural_scenery.seasonal_cutout(house.texture, 0)
	var contact := _ground_decal(_terrain_root, side * 0.85, 0, Color("151d196a"))
	contact.position = centre + Vector3.UP * 0.22
	_register_scenery_cutout(house)
	return true


func _build_landmark_cutout(anchor: Vector2i, kind: String) -> void:
	var entry := SceneryStyle.landmark_entry(kind)
	if entry.is_empty():
		return
	var path := "res://" + str(entry.get("drawing", ""))
	if not ResourceLoader.exists(path):
		return
	var resource: Resource = load(path)
	if not resource is Texture2D:
		return
	var centre := _landmark_centre(anchor)
	var sprite := Sprite3D.new()
	sprite.texture = resource as Texture2D
	var side := float(entry.get("portableCanvasSide", 2.0))
	var up_y := absf(_camera.global_basis.y.y) if _camera != null else cos(deg_to_rad(40.0))
	sprite.position = centre + Vector3(0, 0.20 + side * 0.5 * up_y, 0)
	sprite.pixel_size = side / maxf(1.0, float(sprite.texture.get_height()))
	sprite.billboard = BaseMaterial3D.BILLBOARD_ENABLED
	sprite.alpha_cut = SpriteBase3D.ALPHA_CUT_DISCARD
	sprite.shaded = true
	sprite.double_sided = true
	sprite.set_meta("landmark_style", kind)
	sprite.set_meta("landmark_asset", path)
	_terrain_root.add_child(sprite)
	if _natural_scenery != null:
		sprite.material_override = _natural_scenery.seasonal_cutout(sprite.texture, 0)
	var contact := _ground_decal(_terrain_root, side * 0.80, 0, Color("151d196a"))
	contact.position = centre + Vector3.UP * 0.22
	_build_house_foundation(anchor, centre)
	_register_scenery_cutout(sprite)


func _build_ancient_grove(anchor: Vector2i) -> void:
	var centre := _landmark_centre(anchor)
	if _build_ancient_grove_cutout(centre):
		return
	_tree(centre + Vector3(-0.30, 0.10, 0.16), 1.45, render_profile == "voxel")
	_tree(centre + Vector3(0.34, 0.10, -0.24), 1.16, render_profile == "voxel")
	_tree(centre + Vector3(0.40, 0.10, 0.42), 0.88, render_profile == "voxel")


func _build_ancient_grove_cutout(centre: Vector3) -> bool:
	var style: Dictionary = SceneryStyle.document().ancientGrove
	var default_path := "res://" + str(style.drawing)
	var path := default_path
	var dedicated_biome := false
	if terrain_theme == 2 and ResourceLoader.exists("res://art/map_features/winter_pine_cluster_2x2.png"):
		path = "res://art/map_features/winter_pine_cluster_2x2.png"
		dedicated_biome = true
	elif terrain_theme == 3 and ResourceLoader.exists("res://art/map_features/ashland_spires_2x2.png"):
		path = "res://art/map_features/ashland_spires_2x2.png"
		dedicated_biome = true
	elif terrain.count(11) >= 4 and ResourceLoader.exists("res://art/map_features/bamboo_shrine_2x2.png"):
		path = "res://art/map_features/bamboo_shrine_2x2.png"
		dedicated_biome = true
	elif terrain.count(4) >= 6 and ResourceLoader.exists("res://art/map_features/desert_oasis_2x2.png"):
		path = "res://art/map_features/desert_oasis_2x2.png"
		dedicated_biome = true
	elif terrain.count(6) >= 6 and ResourceLoader.exists("res://art/map_features/swamp_cypress_2x2.png"):
		path = "res://art/map_features/swamp_cypress_2x2.png"
		dedicated_biome = true
	elif _landmark_visual_style("village_house") == "scifi" and ResourceLoader.exists("res://art/map_features/scifi_relay_array_2x2.png"):
		path = "res://art/map_features/scifi_relay_array_2x2.png"
		dedicated_biome = true
	elif _landmark_visual_style("village_house") == "pirates" and ResourceLoader.exists("res://art/map_features/pirate_shipwreck_2x2.png"):
		path = "res://art/map_features/pirate_shipwreck_2x2.png"
		dedicated_biome = true
	if not ResourceLoader.exists(path):
		return false
	var resource: Resource = load(path)
	if not resource is Texture2D:
		return false
	var tex := resource as Texture2D
	var grove := Sprite3D.new()
	grove.texture = tex
	grove.position = centre + Vector3(0, float(style.centreAboveGround) + 0.20, 0)
	var base_height := 1086.0 * float(style.pixelSize)
	grove.pixel_size = base_height / maxf(1.0, float(tex.get_height())) if dedicated_biome else float(style.pixelSize)
	grove.billboard = BaseMaterial3D.BILLBOARD_ENABLED
	grove.alpha_cut = SpriteBase3D.ALPHA_CUT_DISCARD
	grove.shaded = true
	grove.double_sided = true
	if _natural_scenery != null and not dedicated_biome:
		grove.material_override = _natural_scenery.seasonal_cutout(grove.texture)
	grove.set_meta("landmark_style", "ancient_grove")
	grove.set_meta("landmark_asset", path)
	_terrain_root.add_child(grove)
	var contact := _ground_decal(_terrain_root, 1.45, 0, Color("17271858"))
	contact.position = centre + Vector3.UP * 0.22
	_register_scenery_cutout(grove)
	return true


func _surrounding_depth() -> int:
	if snapshot.has("player_sight"):
		return 0
	var mode := String(surroundings.get("mode", "none"))
	# Older packages did not author a surroundings policy. Continue their edge
	# visually in 3D so a compatible map still sits in a world, not over void.
	if mode == "none":
		return mini(DEFAULT_DECORATIVE_DEPTH, int(RenderQuality.profile(RenderQuality.effective()).border_depth)) if OS.has_feature("android") else DEFAULT_DECORATIVE_DEPTH
	if mode not in ["automatic", "continue", "manual", "fill", "blend"]:
		return 0
	return clampi(int(surroundings.get("depth", 0)), 0, 8)


func _surrounding_kind(x: int, y: int, ring_index: int) -> int:
	if String(surroundings.get("mode", "none")) in ["manual", "fill", "blend"]:
		var outside: Array = surroundings.get("terrain", [])
		if ring_index < outside.size():
			var authored := int(outside[ring_index])
			return 9 if authored == 255 else authored
	var width := int(snapshot.width)
	var height := int(snapshot.height)
	var nearest_x := clampi(x, 0, width - 1)
	var nearest_y := clampi(y, 0, height - 1)
	var index := nearest_y * width + nearest_x
	var edge_kind := int(terrain[index]) if index < terrain.size() else 9
	return 9 if edge_kind == 255 else edge_kind


func _update_surrounding_background() -> void:
	if _environment == null:
		return
	var lighting: Dictionary = profile_config.get("lighting", {})
	if String(surroundings.get("mode", "none")) != "solid":
		_environment.background_color = _configured_colour(
			lighting, "background", Color("07131d")
		)
		return
	var encoded := int(surroundings.get("colour", 0))
	_environment.background_color = Color8(
		(encoded >> 16) & 255, (encoded >> 8) & 255, encoded & 255
	)


func _build_diorama_tile(x: int, y: int, kind: int) -> void:
	if _landmark_cells.has(Vector2i(x, y)):
		kind = 2 if str(_landmark_cells[Vector2i(x, y)]) == "ancient_grove" else 9
	var centre := _cell_position(x, y)
	_box(_terrain_root, centre + Vector3(0, -0.12, 0), Vector3(0.97, 0.22, 0.97), _material("edge", _palette("edge", Color("182733")), 0.92))
	var colour := _terrain_colour(kind)
	var slab_height := 0.10
	if kind == 0:
		var water := _palette("water", Color("287da3"))
		water.a = 0.84
		_box(_terrain_root, centre + Vector3(0, -0.015, 0), Vector3(0.92, 0.08, 0.92), _material("water", water, 0.12, true, true))
		_box(_terrain_root, centre + Vector3(0.18, 0.035, -0.12), Vector3(0.34, 0.015, 0.045), _material("water_glint", _palette("waterFoam", Color("85e5f3")), 0.16, true, true))
		return
	if kind == 3:
		slab_height = 0.22
	elif kind == 7:
		slab_height = 0.16
	_box(_terrain_root, centre + Vector3(0, slab_height * 0.5, 0), Vector3(0.92, slab_height, 0.92), _material("terrain_%d" % kind, colour, 0.82))
	if kind == 2:
		_tree(centre + Vector3(-0.18, slab_height, 0.12), 0.9, false)
		_tree(centre + Vector3(0.20, slab_height, -0.18), 0.67, false)
	elif kind == 3:
		_cone(_terrain_root, centre + Vector3(-0.12, slab_height + 0.34, 0.08), 0.39, 0.03, 0.68, _material("stone", _palette("stone", Color("7d8990")), 0.94), 6)
		_cone(_terrain_root, centre + Vector3(0.22, slab_height + 0.24, -0.15), 0.28, 0.02, 0.48, _material("stone_dark", _palette("stoneDark", Color("59666e")), 0.96), 6)
	elif kind == 4:
		_sphere(_terrain_root, centre + Vector3(0.22, slab_height + 0.045, -0.17), Vector3(0.12, 0.07, 0.09), _material("sandstone", _palette("sandstone", Color("947550")), 0.96))
	elif kind == 8:
		_box(_terrain_root, centre + Vector3(-0.26, slab_height + 0.20, -0.20), Vector3(0.13, 0.40, 0.13), _material("ruin", _palette("ruin", Color("8b8b82")), 0.96))
		_box(_terrain_root, centre + Vector3(0.20, slab_height + 0.12, 0.20), Vector3(0.42, 0.10, 0.12), _material("ruin", _palette("ruin", Color("8b8b82")), 0.96))
		_relay_beacon(centre, slab_height, false)
	elif kind == 1 and _touches_water(x, y):
		_bridge(centre, slab_height, false)
	elif kind in [9, 10] and (x * 5 + y * 3) % 4 == 0:
		_cone(_terrain_root, centre + Vector3(0.24, slab_height + 0.10, -0.22), 0.06, 0.0, 0.20, _material("grass_tip", _palette("grassTip", Color("80a95b")), 0.84), 4)


func _prepare_natural_terrain(width: int, height: int, depth: int) -> void:
	_natural_ground = NaturalGround.new()
	_natural_ground.set_theme(terrain_theme)
	if _natural_scenery == null:
		_natural_scenery = NaturalScenery.new()
	_natural_scenery.set_theme(terrain_theme)
	var configured_heights: Dictionary = profile_config.get("surfaceHeights", {})
	for kind in TERRAIN_NAMES.size():
		_natural_ground.heights[kind] = float(configured_heights.get(TERRAIN_NAMES[kind], configured_heights.get("default", 0.10)))
	var outside_index := 0
	for y in range(-depth, height + depth):
		for x in range(-depth, width + depth):
			var kind := 9
			if x >= 0 and y >= 0 and x < width and y < height:
				kind = int(terrain[y * width + x])
			else:
				kind = _surrounding_kind(x, y, outside_index)
				outside_index += 1
			var cell := Vector2i(x, y)
			if _landmark_cells.get(cell, "") == "ancient_grove": kind = 2
			_natural_ground.cells[cell] = 0 if _river_crossing_axis(x, y) else (9 if kind == 255 else kind)
			var feature := _terrain_feature_at(x, y)
			if not feature.is_empty() and feature not in ["orchard_tree", "none"]:
				for dz in range(-1, 2):
					for dx in range(-1, 2):
						_natural_ground.flattened[Vector2i(x + dx, y + dz)] = true
	_natural_ground.set_motion_enabled(_ambient_motion_enabled)
	_natural_scenery.set_motion_enabled(_ambient_motion_enabled)


func _build_natural_tile(x: int, y: int, kind: int, batches: Dictionary) -> void:
	if _landmark_cells.get(Vector2i(x, y), "") == "ancient_grove": kind = 2
	var cell := Node3D.new()
	cell.set_meta("terrain_family", _natural_terrain_family())
	cell.set_meta("terrain_kind", kind)
	cell.position = _cell_position(x, y)
	_terrain_root.add_child(cell)
	var variation: int = absi(x * 17 + y * 31 + kind * 13)
	cell.set_meta("terrain_variant", variation % 4)
	var crossing := _river_crossing_axis(x, y)
	const CHUNK_SIDE := 6.0
	var key := Vector3i(floori(x / CHUNK_SIDE), floori(y / CHUNK_SIDE), 0 if crossing else kind)
	if not batches.has(key):
		var builder := SurfaceTool.new()
		builder.begin(Mesh.PRIMITIVE_TRIANGLES)
		batches[key] = builder
	var surface: SurfaceTool = batches[key]
	var mobile := OS.has_feature("android")
	var outside := x < 0 or y < 0 or x >= int(snapshot.width) or y >= int(snapshot.height)
	var divisions := (2 if outside else 4) if mobile else 6
	surface.append_from(_natural_ground.mesh_for(Vector2i(x, y), divisions), 0, Transform3D(Basis.IDENTITY, cell.position))
	var top: float = _natural_ground.height_at(Vector2i(x, y))
	if crossing:
		_build_river_bridge(cell, top, crossing)
		return
	var height_sampler := func(uv: Vector2) -> float:
		return _natural_ground.sample_height(Vector2i(x, y), uv)
	var feature := _terrain_feature_at(x, y)
	if feature.begins_with("castle_"):
		_build_medieval_castle_cell(cell, feature, top, variation)
		return
	# These identities are authored landmarks with unchanged walkability. Keep
	# the props edge-weighted or overhead so they explain the place without
	# pretending that a portable passable cell is blocked.
	match feature:
		"town_wall":
			var neighbours: Array[bool] = []
			for offset: Vector2i in [Vector2i.UP, Vector2i.RIGHT, Vector2i.DOWN, Vector2i.LEFT]:
				neighbours.append(_terrain_feature_at(x + offset.x, y + offset.y) in ["town_wall", "watchtower"])
			var wall: Node3D = _settlement_scenery.build_wall(cell, neighbours)
			wall.position.y = top
			return
		"orchard_tree":
			_build_medieval_orchard_tree(cell, top, variation)
			return
		"orchard_bell":
			if _terrain_feature_at(x - 1, y) != "orchard_bell":
				_build_medieval_orchard_bell(cell, top)
			return
		"signal_beacon":
			_build_medieval_signal_beacon(cell, top, variation)
			return
		"watch_ruin":
			_build_medieval_watch_ruin(cell, top, _watch_ruin_edges(Vector2i(x, y)), variation)
			return
	if _landmark_cells.has(Vector2i(x, y)):
		# Multi-cell source art already includes its roots and foundation stones.
		# Ordinary outcrops on these cells would grow through the authored prop.
		return
	match kind:
		2:
			var cluster := TerrainSceneSelector.cluster_context(terrain, int(snapshot.width), int(snapshot.height), x, y, kind)
			if int(cluster.family_neighbours) <= 1 and variation % 5 == 0:
				_natural_scenery.grass(cell, variation, top, false, height_sampler)
				return
			var tree: Node3D = _natural_scenery.tree(cell, variation, false, int(cluster.family_neighbours),
				top if mobile and outside else NAN)
			if tree == null:
				return
			tree.position.y = top
			_scenery_occluders.append({"node": tree, "alpha": 1.0, "blocked": false, "materials": []})
			_register_ambient_terrain(tree, kind)
		3:
			_natural_scenery.rock(cell, Vector3(-0.15, top + 0.20, 0.05), Vector3(0.67, 0.65, 0.57), variation)
			_natural_scenery.rock(cell, Vector3(0.22, top + 0.10, -0.18), Vector3(0.39, 0.36, 0.35), variation + 1)
		8:
			if variation % 3 == 0:
				var ruin := _material("medieval_keep_ruin", Color("81786a"), 1.0)
				_box(cell, Vector3(-0.22, top + 0.15, 0.16), Vector3(0.14, 0.30, 0.16), ruin)
				var fallen := _box(cell, Vector3(0.14, top + 0.07, -0.15), Vector3(0.38, 0.10, 0.13), ruin)
				fallen.rotation.y = 0.35 if variation % 2 == 0 else -0.35
		9:
			if variation % 4 == 0:
				_natural_scenery.grass(cell, variation, top, false, height_sampler)
		10:
			var ends := Vector2(
				0.16 if _natural_ground.kind_at(Vector2i(x, y - 1)) != 10 else 0.0,
				0.16 if _natural_ground.kind_at(Vector2i(x, y + 1)) != 10 else 0.0
			)
			var growth := 0.77 + float(posmod((x / 3) * 19 + (y / 3) * 13, 7)) * 0.067
			_natural_scenery.grass(cell, variation, top, true, height_sampler, ends, growth)
		11:
			_natural_scenery.bamboo(cell, variation, top, height_sampler)


func _terrain_feature_at(x: int, y: int) -> String:
	var width := int(snapshot.get("width", 0))
	var height := int(snapshot.get("height", 0))
	if x < 0 or y < 0 or x >= width or y >= height:
		return ""
	var index := y * width + x
	return str(terrain_features[index]) if index < terrain_features.size() else ""


func _medieval_landmark(parent: Node3D, style: String) -> Node3D:
	var landmark := Node3D.new()
	landmark.set_meta("landmark_style", style)
	parent.add_child(landmark)
	_scenery_occluders.append({"node": landmark, "alpha": 1.0, "blocked": false, "materials": []})
	return landmark


func _register_scenery_cutout(sprite: Sprite3D) -> void:
	var key := sprite.texture.get_instance_id()
	if not _scenery_cutout_masks.has(key):
		var mask := sprite.texture.get_image()
		if mask == null or (mask.is_compressed() and mask.decompress() != OK):
			return
		mask.resize(64, 64, Image.INTERPOLATE_BILINEAR)
		_scenery_cutout_masks[key] = mask
	_scenery_occluders.append({"node": sprite, "alpha": 1.0, "blocked": false,
		"mask": _scenery_cutout_masks[key], "fade_material": null})


func _cutout_blocks_rays(sprite: Sprite3D, mask: Image, rays: Array) -> bool:
	if not sprite.is_visible_in_tree():
		return false
	var centre := sprite.global_position
	var forward := _camera.global_basis.z
	var right := _camera.global_basis.x
	var up := _camera.global_basis.y
	var size_world := Vector2(sprite.texture.get_size()) * sprite.pixel_size
	for ray: Array in rays:
		var origin: Vector3 = ray[0]
		var direction: Vector3 = ray[1] - origin
		var denominator := forward.dot(direction)
		if is_zero_approx(denominator):
			continue
		var t := forward.dot(centre - origin) / denominator
		if t <= 0.0 or t >= 1.0:
			continue
		var offset := origin + direction * t - centre
		var u := 0.5 + offset.dot(right) / size_world.x
		var v := 0.5 - offset.dot(up) / size_world.y
		if u < 0.0 or u >= 1.0 or v < 0.0 or v >= 1.0:
			continue
		var x := floori(u * 64)
		if mask.get_pixel(63 - x if sprite.flip_h else x, floori(v * 64)).a >= 0.45:
			return true
	return false


# Fade whole props rather than individual beams, so scenery stays readable.
# Test rays against the rendered unit positions, including while walking. This
# is presentation only; unexplored castle rooms keep their own visibility rules.
func _update_scenery_occlusion(delta: float) -> void:
	if _camera == null or _scenery_occluders.is_empty():
		return
	_occlusion_elapsed += delta
	var refresh := _occlusion_elapsed >= 0.08
	if refresh:
		_occlusion_elapsed = 0.0
	var rays: Array = []
	if refresh:
		var sprite_config: Dictionary = profile_config.get("sprite", {})
		var body_height := float(sprite_config.get("worldHeight", 0.8)) * GraphicsProfiles.MAP_FIGURE_SCALE
		var right := _camera.global_basis.x * 0.18 * GraphicsProfiles.MAP_FIGURE_SCALE
		for id: int in _unit_nodes:
			if not _is_unit_figure_visible(id):
				continue
			var unit_node: Node3D = _unit_nodes[id]
			for height_fraction: float in [0.45, 0.85]:
				for offset: float in [-1.0, 0.0, 1.0]:
					var end: Vector3 = unit_node.global_position + Vector3.UP * body_height * height_fraction + right * offset
					if _camera.is_position_behind(end):
						continue
					rays.append([_camera.project_ray_origin(_camera.unproject_position(end)), end])
	for entry: Dictionary in _scenery_occluders:
		var prop: Node3D = entry.node
		var cutout := prop as Sprite3D
		if refresh:
			var nearby := rays
			if OS.has_feature("android") and prop.has_meta("ambient_tree"):
				nearby = rays.filter(func(ray: Array) -> bool:
					var distance: Vector3 = ray[1] - prop.global_position
					return absf(distance.x) + absf(distance.z) <= 3.5
				)
			entry.blocked = _cutout_blocks_rays(cutout, entry.mask, nearby) if cutout else _scenery_blocks_rays(prop, nearby)
		var target := 0.42 if bool(entry.blocked) else 1.0
		var alpha := move_toward(float(entry.alpha), target, delta * 3.5)
		if is_equal_approx(alpha, float(entry.alpha)):
			continue
		entry.alpha = alpha
		if cutout:
			if cutout.material_override is ShaderMaterial:
				if entry.fade_material == null:
					entry.fade_material = cutout.material_override.duplicate()
					cutout.material_override = entry.fade_material
				entry.fade_material.set_shader_parameter("opacity", alpha)
			else:
				cutout.alpha_cut = (
					SpriteBase3D.ALPHA_CUT_DISABLED if alpha < 0.999
					else SpriteBase3D.ALPHA_CUT_DISCARD
				)
				cutout.modulate.a = alpha
			continue
		if entry.materials.is_empty():
			# Materials are normally shared across the map. Duplicate only this
			# prop's overrides on first fade; distant matching props stay opaque.
			for child: GeometryInstance3D in _scenery_geometries(prop):
				if child.material_override is StandardMaterial3D:
					var material: StandardMaterial3D = child.material_override.duplicate()
					child.material_override = material
					entry.materials.append(material)
		for material: StandardMaterial3D in entry.materials:
			material.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA if alpha < 0.999 else BaseMaterial3D.TRANSPARENCY_DISABLED
			material.albedo_color.a = alpha


func _scenery_blocks_rays(prop: Node3D, rays: Array) -> bool:
	for child: GeometryInstance3D in _scenery_geometries(prop):
		if not child.is_visible_in_tree():
			continue
		var inverse: Transform3D = child.global_transform.affine_inverse()
		var bounds: AABB = child.get_aabb() if child is MeshInstance3D else (child as MultiMeshInstance3D).multimesh.get_aabb()
		for ray: Array in rays:
			if bounds.intersects_segment(inverse * Vector3(ray[0]), inverse * Vector3(ray[1])) != null:
				return true
	return false


func _scenery_geometries(prop: Node3D) -> Array[GeometryInstance3D]:
	var key := prop.get_instance_id()
	if _scenery_geometries_cache.has(key):
		return _scenery_geometries_cache[key]
	var result: Array[GeometryInstance3D] = []
	for child in prop.get_children():
		if child is MeshInstance3D or child is MultiMeshInstance3D:
			result.append(child)
		if child is Node3D:
			result.append_array(_scenery_geometries(child))
	_scenery_geometries_cache[key] = result
	return result


func _build_medieval_castle_cell(
	parent: Node3D, feature: String, top: float, _variation: int
) -> void:
	var stone := _material("medieval_castle_stone", Color("756c60"), 0.94)
	var stone_light := _material(
		"medieval_castle_stone_light", Color("928575"), 0.92
	)
	var stone_dark := _material(
		"medieval_castle_stone_dark", Color("4d4b48"), 0.96
	)
	var floor_inlay := _material(
		"medieval_castle_floor_inlay", Color("64615b"), 0.96
	)
	match feature:
		"castle_wall":
			parent.set_meta("landmark_style", "medieval_castle_wall")
			StoneKeep.apply_masonry(stone)
			StoneKeep.apply_masonry(stone_light)
			var cell := Vector2i(_cell_from_world(parent.position))
			var local := cell - _castle_bounds.position
			if _castle_bounds.size != Vector2i(6, 6):
				# Modular masonry follows authored walls on larger/irregular plans.
				# No global rectangle or fixed six-cell shell may cover the court.
				var north := _terrain_feature_at(cell.x, cell.y - 1) in ["castle_wall", "castle_door"]
				var south := _terrain_feature_at(cell.x, cell.y + 1) in ["castle_wall", "castle_door"]
				var west := _terrain_feature_at(cell.x - 1, cell.y) in ["castle_wall", "castle_door"]
				var east := _terrain_feature_at(cell.x + 1, cell.y) in ["castle_wall", "castle_door"]
				var upright := (north or south) and not (west or east)
				var wall_size := Vector3(0.56, 1.24, 0.998) if upright else Vector3(0.998, 1.24, 0.56)
				if (north or south) and (west or east): wall_size = Vector3(0.998, 1.24, 0.998)
				StoneKeep.box(parent, Vector3(0, top + 0.62, 0), wall_size, stone)
				StoneKeep.box(parent, Vector3(0, top + 1.28, 0), Vector3(wall_size.x, 0.10, wall_size.z), stone_light)
				for tooth in [-0.32, 0.32]:
					StoneKeep.box(parent, Vector3(0 if upright else tooth, top + 1.44, tooth if upright else 0), Vector3(0.28, 0.24, 0.28), stone_light)
			elif local.x in [0, 5] and local.y in [0, 5]:
				StoneKeep.column(parent, Vector3(0, 0.67, 0), 0.47, 0.90, stone)
			else:
				var at := Vector3(0, top + 0.34, 0)
				var size := Vector3(0.998, 0.68, 0.56)
				if local.x in [0, 5]:
					at.x = -0.20 if local.x == 0 else 0.20
					size = Vector3(0.56, 0.68, 0.998)
				else:
					at.z = -0.20 if local.y == 0 else 0.20
				StoneKeep.box(parent, at, size, stone)
			_scenery_occluders.append({"node": parent, "alpha": 1.0, "blocked": false, "materials": []})
		"castle_door":
			parent.set_meta("landmark_style", "medieval_castle_door")
			var cell := Vector2i(_cell_from_world(parent.position))
			if _terrain_feature_at(cell.x, cell.y - 1) == "castle_door":
				return
			StoneKeep.apply_masonry(stone)
			StoneKeep.apply_masonry(stone_light)
			for offset in [-0.45, 1.45]:
				StoneKeep.box(parent, Vector3(0, top + 0.66, offset), Vector3(0.48, 1.32, 0.18), stone)
			for i in 9:
				var z := float(i - 4) * 0.20
				var arch_y := 1.18 + sqrt(maxf(0, 1.0 - z * z / 0.81)) * 0.28
				StoneKeep.box(parent, Vector3(0, arch_y, z + 0.5), Vector3(0.50, 0.16, 0.19), stone_light)
			var iron := _material("castle_raised_portcullis", Color("353c39"), 0.8)
			for i in 7:
				StoneKeep.box(parent, Vector3(-0.04, 1.46, float(i - 3) * 0.23 + 0.5), Vector3(0.035, 0.32, 0.035), iron)
			StoneKeep.box(parent, Vector3(-0.04, 1.36, 0.5), Vector3(0.04, 0.035, 1.62), iron)
			# Warm gatepost lanterns pick out the walkable arch, without a UI
			# marker or light spilling across the covered interior. These solid
			# colours also survive the shared console geometry export.
			var lantern_frame := _material("castle_gate_lantern_frame", Color("544a38"), 0.85)
			var lantern_light := _material("castle_gate_lantern_light", Color("edb85c"), 0.75, false, true)
			lantern_light.emission_energy_multiplier = 1.6
			for offset in [-0.45, 1.45]:
				StoneKeep.box(parent, Vector3(-0.30, top + 0.88, offset), Vector3(0.16, 0.30, 0.22), lantern_frame)
				StoneKeep.box(parent, Vector3(-0.39, top + 0.88, offset), Vector3(0.06, 0.19, 0.14), lantern_light)
				_point_light(parent, Vector3(-0.52, top + 0.91, offset), Color("ff9b42"), 2.8, 0.62)
			StoneKeep.box(parent, Vector3(-0.27, 1.46, 0.5), Vector3(0.08, 0.18, 0.16), lantern_light)
			# The board camera can hide the arch beneath the terrace edge. A
			# short gold pennant above it keeps the entrance readable from there.
			StoneKeep.box(parent, Vector3(-0.34, 1.88, 0.5), Vector3(0.06, 0.80, 0.06), lantern_frame)
			StoneKeep.box(parent, Vector3(-0.34, 2.10, 0.68), Vector3(0.06, 0.26, 0.32), lantern_light)
		"castle_dais":
			parent.set_meta("landmark_style", "medieval_castle_interior")
			_box(
				parent, Vector3(0, top + 0.10, 0), Vector3(0.84, 0.20, 0.84),
				stone_light
			)
			_box(
				parent, Vector3(-0.26, top + 0.215, 0),
				Vector3(0.12, 0.03, 0.72), floor_inlay
			)
		"castle_floor":
			parent.set_meta("landmark_style", "medieval_castle_interior")


func _build_medieval_orchard_tree(parent: Node3D, top: float, variation: int) -> void:
	var tree := _medieval_landmark(parent, "orchard_tree")
	var offsets := [
		Vector3(-0.20, 0, 0.14), Vector3(0.18, 0, -0.17),
		Vector3(-0.17, 0, -0.18), Vector3(0.20, 0, 0.16),
	]
	var offset: Vector3 = offsets[variation % offsets.size()]
	var crown: Node3D = _natural_scenery.tree(tree, variation, true)
	crown.position = offset + Vector3(0, top, 0)
	# A tended soil basin and a pair of low timber supports make the orchard
	# read as planted rows rather than isolated trees on a flat field.
	_cylinder(tree, offset + Vector3(0, top + 0.018, 0), 0.27, 0.036,
		_material("orchard_mulch", Color("65523a"), 0.98), 12)
	var stake := _material("orchard_stake", Color("98805b"), 0.95)
	for side in [-1.0, 1.0]:
		_box(tree, offset + Vector3(side * 0.15, top + 0.12, 0.06), Vector3(0.035, 0.24, 0.035), stake)

	if terrain_theme < 2:
		var fruit := _material("medieval_orchard_fruit", Color("a55238"), 0.90)
		_sphere(crown, Vector3(-0.22, 0.68, -0.11), Vector3(0.065, 0.065, 0.065), fruit)
		_sphere(crown, Vector3(0.23, 0.62, 0.15), Vector3(0.055, 0.055, 0.055), fruit)
	_register_ambient_terrain(tree, 2)


func _build_medieval_orchard_bell(parent: Node3D, top: float) -> void:
	var bell := _medieval_landmark(parent, "orchard_bell")
	# This landmark spans two passable paved cells. Keep the posts at the
	# outer corners and the bell above a walking unit: the old narrow frame
	# put both posts on cell centres and forced every legal east/west walk
	# visibly through the wood and hanging bell.
	bell.position = Vector3(0.5, 0, -0.38)
	var timber := _material("medieval_orchard_bell_timber", Color("7a5337"), 0.96)
	var timber_light := _material("medieval_orchard_bell_beam", Color("966c45"), 0.94)
	var stone := _material("medieval_orchard_bell_stone", Color("918878"), 0.96)
	var bronze := _material("medieval_orchard_bell_bronze", Color("b8833e"), 0.62)
	if ResourceLoader.exists("res://art/materials/timber_planks.png", "Texture2D"):
		var plank_tex := ResourceLoader.load("res://art/materials/timber_planks.png", "Texture2D") as Texture2D
		timber.albedo_texture = plank_tex
		timber_light.albedo_texture = plank_tex
	StoneKeep.apply_masonry(stone)
	for post_x in [-0.90, 0.90]:
		_box(bell, Vector3(post_x, top + 0.10, 0), Vector3(0.24, 0.16, 0.18), stone)
		_box(bell, Vector3(post_x, top + 0.92, 0), Vector3(0.12, 1.60, 0.12), timber)
	_box(bell, Vector3(0, top + 1.75, 0), Vector3(2.04, 0.14, 0.16), timber_light)
	_box(bell, Vector3(0, top + 1.57, 0), Vector3(0.07, 0.28, 0.07), timber)
	_cone(bell, Vector3(0, top + 1.38, 0), 0.17, 0.10, 0.25, bronze, 10)
	_sphere(bell, Vector3(0, top + 1.23, 0), Vector3(0.045, 0.045, 0.045), bronze)


func _build_medieval_signal_beacon(
	parent: Node3D, top: float, variation: int
) -> void:
	var beacon := _medieval_landmark(parent, "signal_beacon")
	var side := -1.0 if variation % 2 == 0 else 1.0
	beacon.position = Vector3(0.22 * side, 0, -0.20 if variation % 3 == 0 else 0.18)
	var stone := _material("medieval_signal_stone", Color("736d62"), 1.0)
	var iron := _material("medieval_signal_iron", Color("393733"), 0.88)
	var ember := _material("medieval_signal_ember", Color("d67b2f"), 0.40, false, true)
	ember.emission_energy_multiplier = 1.8
	_box(beacon, Vector3(0, top + 0.07, 0), Vector3(0.30, 0.14, 0.30), stone)
	for post: Vector3 in [Vector3(-0.09, top + 0.33, 0), Vector3(0.09, top + 0.33, 0)]:
		_cylinder(beacon, post, 0.025, 0.52, iron, 7)
	_cone(beacon, Vector3(0, top + 0.55, 0), 0.16, 0.11, 0.13, iron, 9)
	var flame := Node3D.new()
	flame.name = "SignalFlame"
	flame.position.y = top + 0.60
	flame.set_meta("ambient_flame", true)
	beacon.add_child(flame)
	_cone(flame, Vector3(0, 0.12, 0), 0.10, 0.02, 0.30, ember, 8)
	_sphere(flame, Vector3(0.03, 0.07, 0), Vector3(0.08, 0.13, 0.07), ember)
	var beacon_energy := 0.52 if terrain_theme == 0 else 0.85
	flame.set_meta("point_light", _point_light(flame, Vector3(0, 0.18, 0), Color("ff9b42"), 3.4, beacon_energy))
	_register_ambient_terrain(flame, 8)
	for smoke: bool in [true, false]:
		var particles := _make_particles(beacon, Color("85756b60") if smoke else Color("ffbb61d0"),
			0.26 if smoke else 0.075, true)
		particles.position.y = top + 0.80
		particles.amount = 5 if smoke else 3
		particles.lifetime = 1.6 if smoke else 0.70
		particles.direction = Vector3.UP
		particles.spread = 14.0
		particles.initial_velocity_min = 0.21
		particles.initial_velocity_max = 0.46
		particles.gravity = Vector3(0.11, 0.12, 0.03)
		particles.emitting = _ambient_motion_enabled and RenderQuality.effective() != "low"
		_ambient_particles.append(particles)


func _point_light(parent: Node3D, at: Vector3, colour: Color, radius: float, energy: float) -> OmniLight3D:
	var light := OmniLight3D.new()
	light.position = at
	light.light_color = colour
	light.omni_range = radius
	light.light_energy = energy
	light.set_meta("base_energy", energy)
	light.visible = RenderQuality.effective() != "low"
	parent.add_child(light)
	light.add_to_group(&"board_point_lights")
	return light


func _watch_ruin_edges(cell: Vector2i) -> Array:
	if _watch_ruin_topology.has(cell):
		return _watch_ruin_topology[cell]
	var component: Array[Vector2i] = [cell]
	var seen := {cell: true}
	var sum := Vector2.ZERO
	var index := 0
	while index < component.size():
		var tile := component[index]
		index += 1
		sum += Vector2(tile)
		for direction: Vector2i in TerrainSceneSelector.CARDINAL_OFFSETS:
			var neighbour := tile + direction
			if not seen.has(neighbour) and _terrain_feature_at(neighbour.x, neighbour.y) == "watch_ruin":
				component.append(neighbour)
				seen[neighbour] = true
	var centre := sum / float(component.size())
	for tile in component:
		var horizontal := seen.has(tile + Vector2i.LEFT) or seen.has(tile + Vector2i.RIGHT)
		var vertical := seen.has(tile + Vector2i.UP) or seen.has(tile + Vector2i.DOWN)
		var edges: Array[int] = []
		if horizontal or not vertical:
			edges.append(0 if tile.y <= centre.y else 1)
		if vertical:
			edges.append(2 if tile.x <= centre.x else 3)
		_watch_ruin_topology[tile] = edges
	return _watch_ruin_topology[cell]


func _build_medieval_watch_ruin(
	parent: Node3D, top: float, edges: Array, variation: int
) -> void:
	var ruin := _medieval_landmark(parent, "watch_ruin")
	var stone := _material(
		"medieval_watch_stone_%d" % (variation % 2),
		Color("888072") if variation % 2 == 0 else Color("968c7c"), 0.96
	)
	StoneKeep.apply_masonry(stone)
	for edge: int in edges:
		var horizontal := edge < 2
		var side := -0.34 if edge % 2 == 0 else 0.34
		var offset := Vector3(0, 0, side) if horizontal else Vector3(side, 0, 0)
		var height := 0.20 + float(variation % 2) * 0.08
		var dimensions := Vector3(0.78, height, 0.16) if horizontal else Vector3(0.16, height, 0.78)
		_box(ruin, offset + Vector3(0, top + height * 0.5, 0), dimensions, stone)
		var fragment := _box(
			ruin, offset + Vector3(0.18 if horizontal else 0, top + height + 0.06, 0.18 if not horizontal else 0),
			Vector3(0.22, 0.12, 0.18), stone
		)
		fragment.rotation.y = 0.22 if variation % 2 == 0 else -0.22


func _build_voxel_tile(x: int, y: int, kind: int) -> void:
	if _landmark_cells.has(Vector2i(x, y)):
		kind = 2 if str(_landmark_cells[Vector2i(x, y)]) == "ancient_grove" else 9
	var centre := _cell_position(x, y)
	_box(_terrain_root, centre + Vector3(0, -0.14, 0), Vector3(0.94, 0.26, 0.94), _material("voxel_edge", _palette("edge", Color("17232d")), 1.0))
	var top := 0.10
	if kind == 0:
		var water := _palette("water", Color("287da3"))
		water.a = 0.88
		_box(_terrain_root, centre + Vector3(0, -0.01, 0), Vector3(0.88, 0.08, 0.88), _material("voxel_water", water, 0.18, true, true))
		for offset: Vector3 in [Vector3(-0.22, 0.045, -0.22), Vector3(0.22, 0.055, 0.12)]:
			_box(_terrain_root, centre + offset, Vector3(0.28, 0.025, 0.08), _material("voxel_foam", _palette("waterFoam", Color("77dfea")), 0.3, true, true))
		return
	if kind == 3:
		top = 0.22
	_box(_terrain_root, centre + Vector3(0, top * 0.5, 0), Vector3(0.88, top, 0.88), _material("voxel_terrain_%d" % kind, _terrain_colour(kind), 0.96))
	if kind == 2:
		_tree(centre + Vector3(-0.18, top, 0.12), 0.82, true)
		_tree(centre + Vector3(0.22, top, -0.18), 0.62, true)
	elif kind == 3:
		_box(_terrain_root, centre + Vector3(-0.12, top + 0.16, 0.04), Vector3(0.60, 0.30, 0.58), _material("voxel_stone_dark", _palette("stoneDark", Color("58656d")), 1.0))
		_box(_terrain_root, centre + Vector3(-0.16, top + 0.40, 0.02), Vector3(0.40, 0.20, 0.38), _material("voxel_stone", _palette("stone", Color("75838a")), 1.0))
		_box(_terrain_root, centre + Vector3(-0.20, top + 0.57, -0.02), Vector3(0.20, 0.14, 0.18), _material("voxel_stone_light", _palette("stoneLight", Color("929b9d")), 1.0))
	elif kind == 4:
		_box(_terrain_root, centre + Vector3(0.23, top + 0.055, -0.18), Vector3(0.16, 0.11, 0.13), _material("voxel_sandstone", _palette("sandstone", Color("99754c")), 1.0))
	elif kind == 8:
		_box(_terrain_root, centre + Vector3(-0.25, top + 0.22, -0.20), Vector3(0.16, 0.44, 0.16), _material("voxel_ruin", _palette("ruin", Color("85877f")), 1.0))
		_box(_terrain_root, centre + Vector3(0.16, top + 0.10, 0.18), Vector3(0.45, 0.12, 0.15), _material("voxel_ruin", _palette("ruin", Color("85877f")), 1.0))
		_relay_beacon(centre, top, true)
	elif kind == 1 and _touches_water(x, y):
		_bridge(centre, top, true)
	elif kind in [9, 10] and (x + y * 3) % 3 == 0:
		for offset: Vector3 in [Vector3(-0.22, top + 0.08, 0.20), Vector3(0.24, top + 0.06, -0.18)]:
			_box(_terrain_root, centre + offset, Vector3(0.06, 0.16, 0.06), _material("voxel_grass_tip", _palette("grassTip", Color("86a95b")), 1.0))


func _tree(at: Vector3, scale_value: float, voxel: bool) -> void:
	var trunk := _material("trunk", _palette("trunk", Color("654733")), 1.0)
	var leaves := _material("leaves", _palette("leaves", Color("3f8151")), 0.94)
	if voxel:
		_box(_terrain_root, at + Vector3(0, 0.19 * scale_value, 0), Vector3(0.12, 0.38, 0.12) * scale_value, trunk)
		_box(_terrain_root, at + Vector3(0, 0.48 * scale_value, 0), Vector3(0.48, 0.36, 0.44) * scale_value, leaves)
		_box(_terrain_root, at + Vector3(0, 0.69 * scale_value, 0), Vector3(0.30, 0.20, 0.28) * scale_value, _material("leaves_light", _palette("leavesLight", Color("5a9b5d")), 0.94))
	else:
		_cylinder(_terrain_root, at + Vector3(0, 0.18 * scale_value, 0), 0.065 * scale_value, 0.36 * scale_value, trunk, 7)
		_cone(_terrain_root, at + Vector3(0, 0.52 * scale_value, 0), 0.34 * scale_value, 0.04, 0.55 * scale_value, leaves, 7)


func _bridge(centre: Vector3, top: float, voxel: bool) -> void:
	var wood := _material("bridge", _palette("bridge", Color("9b6d3f")), 0.96)
	for step in 4:
		var z := -0.33 + float(step) * 0.22
		_box(_terrain_root, centre + Vector3(0, top + 0.09, z), Vector3(0.76, 0.10, 0.17), wood)
	if not voxel:
		for x_offset in [-0.38, 0.38]:
			_box(_terrain_root, centre + Vector3(x_offset, top + 0.22, 0), Vector3(0.045, 0.28, 0.82), _material("bridge_rail", _palette("bridgeRail", Color("60462f")), 0.96))


func _relay_beacon(centre: Vector3, top: float, voxel: bool) -> void:
	var ruin := _material("relay_frame", _palette("ruin", Color("7c807a")), 0.72)
	var glow := _material("relay_glow", _palette("relayGlow", Color("68dce8")), 0.18, false, true)
	if voxel:
		_box(_terrain_root, centre + Vector3(0, top + 0.24, 0), Vector3(0.22, 0.48, 0.22), ruin)
		_box(_terrain_root, centre + Vector3(0, top + 0.53, 0), Vector3(0.38, 0.10, 0.12), ruin)
		_box(_terrain_root, centre + Vector3(0, top + 0.69, 0), Vector3(0.12, 0.22, 0.12), glow)
	else:
		_cylinder(_terrain_root, centre + Vector3(0, top + 0.25, 0), 0.12, 0.50, ruin, 6)
		_box(_terrain_root, centre + Vector3(0, top + 0.55, 0), Vector3(0.42, 0.08, 0.10), ruin)
		_sphere(_terrain_root, centre + Vector3(0, top + 0.69, 0), Vector3(0.10, 0.10, 0.10), glow)


func _river_crossing_axis(x: int, y: int) -> int:
	var width := int(snapshot.get("width", 0))
	var height := int(snapshot.get("height", 0))
	if x < 0 or y < 0 or x >= width or y >= height or terrain[y * width + x] != 1: return 0
	if y > 0 and y + 1 < height and terrain[(y-1)*width+x] == 0 and terrain[(y+1)*width+x] == 0: return 1
	if x > 0 and x + 1 < width and terrain[y*width+x-1] == 0 and terrain[y*width+x+1] == 0: return 2
	return 0


func _build_river_bridge(parent: Node3D, top: float, axis: int) -> void:
	var bridge := Node3D.new()
	bridge.name = "RiverBridge"
	bridge.set_meta("river_crossing_axis", axis)
	if axis == 2: bridge.rotation.y = PI * 0.5
	parent.add_child(bridge)
	var wood := _material("river_bridge_wood", Color("a87747"), 0.92)
	var rail := _material("river_bridge_rail", Color("7c5d3d"), 0.92)
	if ResourceLoader.exists("res://art/materials/timber_planks.png", "Texture2D"):
		var plank_tex := ResourceLoader.load("res://art/materials/timber_planks.png", "Texture2D") as Texture2D
		wood.albedo_texture = plank_tex
		rail.albedo_texture = plank_tex
	for step in 6:
		_box(bridge, Vector3(-0.445 + step * 0.178, top + BRIDGE_DECK_HEIGHT * 0.5, 0),
			Vector3(0.168, BRIDGE_DECK_HEIGHT, BRIDGE_DECK_WIDTH), wood)
	for side in [-1.0, 1.0]:
		_box(bridge, Vector3(0, top + 0.25, side * 0.22), Vector3(1.06, 0.055, 0.045), rail)
		for end in [-0.46, 0.46]:
			_box(bridge, Vector3(end, top + 0.12, side * 0.22), Vector3(0.055, 0.29, 0.055), rail)


func _touches_water(x: int, y: int) -> bool:
	if snapshot.is_empty():
		return false
	var width := int(snapshot.width)
	var height := int(snapshot.height)
	for offset: Vector2i in [Vector2i.UP, Vector2i.RIGHT, Vector2i.DOWN, Vector2i.LEFT]:
		var nx := x + offset.x
		var ny := y + offset.y
		if nx >= 0 and ny >= 0 and nx < width and ny < height:
			if int(terrain[ny * width + nx]) == 0:
				return true
	return false


func _create_unit(unit: Dictionary, target: Vector3) -> void:
	var root := Node3D.new()
	root.position = target
	_unit_root.add_child(root)
	var id := int(unit.id)
	_unit_nodes[id] = root
	_unit_stride_distances[id] = 0.0
	if _create_authored_character(root, unit):
		pass
	elif String(profile_config.get("characterRenderer", render_profile)) == "voxel":
		var figure := Node3D.new()
		figure.scale = Vector3.ONE * GraphicsProfiles.MAP_FIGURE_SCALE
		root.add_child(figure)
		_create_voxel_figure(figure, unit)
	else:
		_create_sprite_figure(root, unit, id)
	var sprite_config: Dictionary = profile_config.get("sprite", {})
	if int(unit.get("archetype", -1)) == 5:
		# A shared gold base marks commanders while their authored faction
		# colour remains untouched on the figure itself.
		var command_material := _material(
			"commander_marker", Color("f4cc62"), 0.38, true
		)
		_cylinder(
			root, Vector3(0, 0.012, 0), 0.36, 0.018,
			command_material, 32, Vector3(1.0, 1.0, 0.70)
		)
	var shadow_colour := Color(0.01, 0.02, 0.025, float(sprite_config.get("shadowOpacity", 0.46)))
	var radius := float(sprite_config.get("shadowRadius", 0.27))
	_ground_decal(root, radius * 3.1, 0.020, shadow_colour).name = "ContactShadow"
	var halo := _ground_decal(root, 0.94, 0.029, Color("f8d57bb8"), true)
	halo.name = "SelectionHalo"
	halo.hide()
	_create_health_bar(root, id)
	_update_health_bar(unit)


func _create_sprite_figure(root: Node3D, unit: Dictionary, id: int) -> void:
	var sprite := Sprite3D.new()
	sprite.billboard = BaseMaterial3D.BILLBOARD_ENABLED
	sprite.texture_filter = BaseMaterial3D.TEXTURE_FILTER_NEAREST
	sprite.alpha_cut = SpriteBase3D.ALPHA_CUT_DISCARD
	sprite.shaded = true
	var material := ShaderMaterial.new()
	material.shader = UnitSpriteShader
	material.set_shader_parameter("rim_lighting", RenderQuality.effective() != "low")
	sprite.material_override = material
	root.add_child(sprite)
	if not OS.has_feature("android"):
		# Lightweight alpha-scissor directional sun shadow caster paired with ContactShadow AO.
		var caster := Sprite3D.new()
		caster.name = "SunShadowCaster"
		caster.billboard = BaseMaterial3D.BILLBOARD_FIXED_Y
		caster.alpha_cut = SpriteBase3D.ALPHA_CUT_DISCARD
		caster.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_SHADOWS_ONLY
		sprite.add_child(caster)
	_unit_sprites[id] = sprite
	_unit_sprite_facing_right[id] = true
	_set_sprite_animation(id, "idle", true)
	_apply_sprite_frame(sprite, unit, id, Time.get_ticks_msec())


func _apply_sprite_frame(
	sprite: Sprite3D, unit: Dictionary, id: int, now_msec: int,
	stride_distance := -1.0
) -> void:
	var state := String(_unit_sprite_states.get(id, "idle"))
	var started := int(_unit_sprite_started.get(id, now_msec))
	var elapsed := float(maxi(0, now_msec - started)) / 1000.0
	if state == "idle":
		# The generated idle cells are separate illustrations, not registered
		# in-between frames. Alternating them makes resting limbs snap back
		# and forth. Hold one silhouette and apply breathing below instead.
		elapsed = 0.0
	if state == "move" and stride_distance >= 0.0:
		var animation_config: Dictionary = profile_config.get("animation", {})
		elapsed = float(Locomotion.pose(
			stride_distance, animation_config
		).animation_time)
	var heading := String(_unit_sprite_headings.get(id, ""))
	var info := art.character_frame(unit, state, elapsed, heading)
	var frame_sig := "%s|%d|%s|%s|%d" % [
		String(info.get("path", "")), int(info.frame), heading,
		String(info.get("team_colour", "")), int(sprite.flip_h)
	]
	if _unit_sprite_frame_cache.get(id, "") != frame_sig:
		_unit_sprite_frame_cache[id] = frame_sig
		sprite.texture = art.texture(String(info.path))
		var pixel := render_profile == "pixel" or Vector2i(info.cell_size).y < 128
		sprite.texture_filter = BaseMaterial3D.TEXTURE_FILTER_NEAREST if pixel else BaseMaterial3D.TEXTURE_FILTER_LINEAR_WITH_MIPMAPS_ANISOTROPIC
		var material := sprite.material_override as ShaderMaterial
		material.set_shader_parameter("sheet", sprite.texture)
		material.set_shader_parameter("pixel_art", pixel)
		var mask_path := String(info.team_mask_path)
		material.set_shader_parameter("tinted", not mask_path.is_empty())
		if not mask_path.is_empty():
			var faction: Color = art.team_colour(String(info.team_colour))
			material.set_shader_parameter("team_mask", art.texture(mask_path))
			material.set_shader_parameter("alpha_mask", art.team_mask_uses_alpha(mask_path))
			material.set_shader_parameter("faction", Vector3(faction.r, faction.g, faction.b))
		sprite.hframes = int(info.columns)
		sprite.vframes = int(info.rows)
		sprite.frame = int(info.frame)
		var caster := sprite.get_node_or_null("SunShadowCaster") as Sprite3D
		if caster != null:
			caster.texture = sprite.texture
			caster.hframes = sprite.hframes
			caster.vframes = sprite.vframes
			caster.frame = sprite.frame
			caster.flip_h = sprite.flip_h
			caster.pixel_size = sprite.pixel_size
		_unit_sprite_native_right[id] = bool(info.get("faces_right", true))
		_unit_sprite_directional[id] = bool(info.get("directional_flip", true))
	var cell_size: Vector2i = info.cell_size
	var pivot := PresentationFacing.pivot_for_flip(
		Vector2(info.pivot), sprite.flip_h
	)
	var sprite_config: Dictionary = profile_config.get("sprite", {})
	var world_height := float(sprite_config.get(
		"worldHeight", float(cell_size.y) * float(sprite_config.get("pixelSize", 0.025))
	)) * GraphicsProfiles.MAP_FIGURE_SCALE
	sprite.pixel_size = world_height / maxf(1.0, float(cell_size.y))
	var ground_offset := float(sprite_config.get("groundOffset", 0.118))
	var world_width := float(cell_size.x) * sprite.pixel_size
	var idle := AmbientMotion.pose(_pulse, id,
		_ambient_motion_enabled and state == "idle")
	sprite.scale.y = idle.x
	sprite.position = Vector3(
		(0.5 - pivot.x) * world_width,
		ground_offset + (pivot.y - 0.5) * world_height,
		0
	)
	# A full billboard stretches along the camera's up vector. Compensate
	# in that plane so breathing keeps the original foot contact point.
	if _camera != null:
		var parent := sprite.get_parent() as Node3D
		var billboard_up := parent.basis.inverse() * _camera.basis.y
		sprite.position += billboard_up * (pivot.y - 0.5) * world_height * (idle.x - 1.0)


func _ground_decal(parent: Node3D, width: float, lift: float, tint: Color, ring := false) -> MeshInstance3D:
	var decal := MeshInstance3D.new()
	var plane := PlaneMesh.new()
	plane.size = Vector2(width, width * 0.78)
	decal.mesh = plane
	decal.position.y = lift
	decal.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
	var material := ShaderMaterial.new()
	material.shader = ContactShadowShader
	material.set_shader_parameter("tint", tint)
	material.set_shader_parameter("ring", 1.0 if ring else 0.0)
	decal.material_override = material
	parent.add_child(decal)
	return decal


func _create_health_bar(root: Node3D, id: int) -> void:
	var sprite_config: Dictionary = profile_config.get("sprite", {})
	var health := Sprite3D.new()
	var height := float(sprite_config.get("healthBarHeight", 1.03)) * GraphicsProfiles.MAP_FIGURE_SCALE
	health.position = Vector3(0, height, 0)
	health.pixel_size = float(sprite_config.get("healthBarScale", 0.011))
	health.billboard = BaseMaterial3D.BILLBOARD_ENABLED
	health.texture_filter = BaseMaterial3D.TEXTURE_FILTER_NEAREST
	health.alpha_cut = SpriteBase3D.ALPHA_CUT_DISCARD
	health.shaded = false
	root.add_child(health)
	_health_sprites[id] = health


func _update_health_bar(unit: Dictionary) -> void:
	var id := int(unit.id)
	if not _health_sprites.has(id):
		return
	var ratio := clampf(
		float(unit.get("health", 0)) /
		maxf(1.0, float(unit.get("maximum_health", 1))),
		0.0, 1.0
	)
	var step := _health_step(ratio)
	var owner := 0
	if String(unit.get("side", "")) == "first":
		owner = clampi(int(unit.get("player", 1)), 1, 2)
	var spent := bool(unit.get("has_acted", false))
	var after := step
	var substep := 0
	if _attack_forecast.has(id):
		var after_ratio := clampf(float(_attack_forecast[id]) /
			maxf(1.0, float(unit.get("maximum_health", 1))), 0.0, 1.0)
		after = _health_step(after_ratio)
		if after == step and not is_equal_approx(after_ratio, ratio):
			substep = 1 if after_ratio > ratio else -1
	var key := "%d:%d:%d:%d:%d" % [step, owner, int(spent), after, substep]
	var trail := _health_step(_health_trails.shown(id, Time.get_ticks_msec()) / maxf(float(unit.get("maximum_health", 1)), 1.0))
	var sprite: Sprite3D = _health_sprites[id]
	if trail > step and after == step and not substep:
		var trail_key := "%s:%d" % [key, trail]
		if sprite.get_meta("trail_key", "") != trail_key:
			sprite.texture = _make_health_texture(step, owner, spent, after, substep, trail)
			sprite.set_meta("trail_key", trail_key)
		return
	if sprite.has_meta("trail_key"): sprite.remove_meta("trail_key")
	if not _health_textures.has(key):
		_health_textures[key] = _make_health_texture(step, owner, spent, after, substep)
	sprite.texture = _health_textures[key]


func _health_step(ratio: float) -> int:
	if ratio <= 0.0:
		return 0
	if ratio >= 1.0:
		return 20
	return clampi(roundi(ratio * 20.0), 1, 19)


func _make_health_texture(step: int, owner: int, spent: bool, after: int, substep := 0, trail := 0) -> ImageTexture:
	var image := Image.create(64, 8, false, Image.FORMAT_RGBA8)
	var owner_colour := Color("ff5267")
	if owner == 1:
		owner_colour = Color("69d9ff")
	elif owner == 2:
		owner_colour = Color("ffca63")
	var edge := owner_colour.darkened(0.40) if spent else owner_colour
	image.fill(edge)
	image.fill_rect(Rect2i(1, 1, 62, 6), Color("071018"))
	image.fill_rect(Rect2i(10, 2, 52, 4), Color("21313a"))
	var width := roundi(52.0 * float(step) / 20.0)
	if width > 0:
		image.fill_rect(Rect2i(10, 2, width, 4), edge)
	if trail > step:
		image.fill_rect(Rect2i(10 + width, 2, roundi(52.0 * trail / 20.0) - width, 4), Color("ffe2aa"))
	var projected := roundi(52.0 * float(after) / 20.0) + substep
	if projected != width:
		var light := Color("94f5b3") if projected > width else Color("ffe2aa")
		var dark := Color("265a40") if projected > width else Color("552e37")
		for y in range(2, 6):
			for x in range(10 + mini(width, projected), 10 + maxi(width, projected)):
				image.set_pixel(x, y, light if posmod(x + y, 4) < 2 else dark)
	match owner:
		1:
			image.fill_rect(Rect2i(4, 2, 2, 4), owner_colour)
		2:
			image.fill_rect(Rect2i(2, 2, 2, 4), owner_colour)
			image.fill_rect(Rect2i(6, 2, 2, 4), owner_colour)
		_:
			for y in 3:
				image.fill_rect(Rect2i(4 - y, 2 + y, 2 + y * 2, 1), owner_colour)
	if spent:
		image.fill_rect(Rect2i(2, 4, 6, 1), Color("e3ded1"))
	image.set_pixel(0, 0, Color(0, 0, 0, 0))
	return ImageTexture.create_from_image(image)


func _create_voxel_figure(root: Node3D, unit: Dictionary) -> void:
	var friendly := String(unit.get("side", "")) == "first"
	var colour := Color("e1a846") if friendly else Color("8c62cf")
	var light := colour.lightened(0.22)
	var dark := colour.darkened(0.28)
	var body_material := _material("unit_%s" % colour.to_html(false), colour, 0.72)
	var light_material := _material("unit_light_%s" % colour.to_html(false), light, 0.68)
	var dark_material := _material("unit_dark_%s" % colour.to_html(false), dark, 0.86)
	var metal := _material("unit_metal", Color("b8cad0"), 0.36)
	var archetype := int(unit.get("archetype", 0))

	# Shared eight-to-twelve-cube rig: deliberately simple enough to replace
	# with authored voxel/GLB pieces while already proving scale and readability.
	_box(root, Vector3(-0.10, 0.16, 0), Vector3(0.13, 0.32, 0.14), dark_material)
	_box(root, Vector3(0.10, 0.16, 0), Vector3(0.13, 0.32, 0.14), dark_material)
	_box(root, Vector3(0, 0.47, 0), Vector3(0.34, 0.38, 0.22), body_material)
	_box(root, Vector3(0, 0.75, 0), Vector3(0.24, 0.22, 0.22), light_material)
	_box(root, Vector3(0, 0.77, -0.12), Vector3(0.16, 0.07, 0.04), _material("visor", Color("8ee7ed"), 0.18, true))
	if archetype == 7:
		# Drone/beast: rotate the same vocabulary into a low four-legged read.
		for child: Node in root.get_children():
			child.queue_free()
		_box(root, Vector3(0, 0.31, 0), Vector3(0.50, 0.26, 0.32), body_material)
		_box(root, Vector3(0, 0.42, -0.25), Vector3(0.28, 0.22, 0.24), light_material)
		for offset: Vector3 in [Vector3(-0.18, 0.12, -0.12), Vector3(0.18, 0.12, -0.12), Vector3(-0.18, 0.12, 0.13), Vector3(0.18, 0.12, 0.13)]:
			_box(root, offset, Vector3(0.11, 0.25, 0.11), dark_material)
		_box(root, Vector3(0, 0.44, -0.38), Vector3(0.18, 0.07, 0.04), _material("visor", Color("8ee7ed"), 0.18, true))
	elif archetype == 6:
		_box(root, Vector3(-0.28, 0.43, 0), Vector3(0.08, 0.38, 0.08), metal)
		_box(root, Vector3(0.28, 0.43, 0), Vector3(0.08, 0.38, 0.08), metal)
	elif archetype in [3, 2]:
		_box(root, Vector3(0, 0.98, 0), Vector3(0.08, 0.26, 0.08), light_material)
		_box(root, Vector3(-0.27, 0.52, 0), Vector3(0.18, 0.10, 0.18), light_material)
		_box(root, Vector3(0.27, 0.52, 0), Vector3(0.18, 0.10, 0.18), light_material)
	else:
		_box(root, Vector3(0.28, 0.50, 0), Vector3(0.09, 0.68, 0.09), metal)
		_box(root, Vector3(0.28, 0.86, 0), Vector3(0.20, 0.08, 0.08), light_material)


func _rebuild_markers() -> void:
	if _marker_root == null or snapshot.is_empty():
		return
	_marker_root.queue_free()
	_marker_root = Node3D.new()
	_world.add_child(_marker_root)
	for seat in min(2, highlight_tiles.size()):
		var style := highlight_styles[seat]
		var glyph := int({"attack": 1, "restore": 2, "talk": 3, "ability": 4}.get(style, 0))
		var colour: Color = CURSOR_COLOURS[seat]
		if glyph:
			colour = [Color.WHITE, Color("ff6975"), Color("76f0a5"), Color("dfc16c"), Color("cd9bff")][glyph]
		var covered := _marker_cells(highlight_tiles[seat]) if not glyph else {}
		for tile: Dictionary in highlight_tiles[seat]:
			var position := Vector2i(tile.x, tile.y)
			var edge_mask := 0 if glyph else _marker_edges(position, covered)
			_marker_at(position.x, position.y, colour, 0.28 if glyph else 0.20,
				0.83 if glyph else 1.0, false, null, edge_mask, glyph)
		var area := _marker_cells(_ability_areas[seat])
		for position: Vector2i in area:
			_marker_at(position.x, position.y, Color("dfbdff"), 0.24,
				1.0, false, null, _marker_edges(position, area), 0, 0.009)


func _marker_cells(tiles: Array) -> Dictionary:
	var covered := {}
	for tile: Dictionary in tiles:
		covered[Vector2i(tile.x, tile.y)] = true
	return covered


func _marker_edges(cell: Vector2i, covered: Dictionary) -> int:
	var edges := 0
	for edge in TerrainSceneSelector.CARDINAL_OFFSETS.size():
		if not covered.has(cell + TerrainSceneSelector.CARDINAL_OFFSETS[edge]):
			edges |= 1 << edge
	return edges


func _rebuild_cursors() -> void:
	if _cursor_root == null or snapshot.is_empty():
		return
	_cursor_root.hide()
	_cursor_root.queue_free()
	_cursor_root = Node3D.new()
	_world.add_child(_cursor_root)
	for seat in min(2, seats.size()):
		var value: Dictionary = seats[seat]
		if not value.get("active", false):
			continue
		var cursor: Vector2i = value.get("cursor", Vector2i.ZERO)
		if _cell_is_valid(cursor):
			_player_marker_at(cursor.x, cursor.y, seat)


func _player_marker_at(x: int, y: int, seat: int) -> void:
	var colour: Color = CURSOR_COLOURS[seat]
	var shared: bool = seats.size() >= 2 and seats[1 - seat].get("active", false) and Vector2i(seats[1 - seat].get("cursor", Vector2i(-1, -1))) == Vector2i(x, y)
	var footprint := 0.68 if shared and seat == 1 else 0.9
	_marker_at(x, y, colour, 0.10, footprint, true, _cursor_root, 0, 0, 0.012 * (seat + 1))
	var corner_x := -0.31 if seat == 0 else 0.31
	for pip in seat + 1:
		_box(_cursor_root, _cell_position(x, y) + Vector3(
			corner_x - pip * 0.15, _surface_height(x, y) + 0.15, -0.31),
			Vector3(0.10, 0.23, 0.10), _material("cursor_%d" % seat, colour, 0.96, true, true))


func _marker_at(
	x: int, y: int, colour: Color, alpha: float, scale_value: float,
	outlined := false, parent: Node3D = null, edge_mask := 0, glyph := 0, extra_lift := 0.0
) -> void:
	var ground_wash := parent == _threat_root
	var layer := parent if parent != null else _marker_root
	var marker := MeshInstance3D.new()
	marker.position = _cell_position(x, y)
	var lift := (0.022 if ground_wash else 0.045) + extra_lift
	var natural := _uses_natural_terrain() and _natural_ground != null
	var crossing := _river_crossing_axis(x, y) if natural else 0
	if natural and not crossing:
		marker.mesh = _natural_ground.mesh_for(Vector2i(x, y), 6, scale_value, lift)
	else:
		var plane := PlaneMesh.new()
		var transverse := BRIDGE_DECK_WIDTH - 0.04 if crossing else scale_value
		if crossing and parent == _cursor_root: transverse *= scale_value
		plane.size = Vector2(transverse, scale_value) if crossing == 2 else Vector2(scale_value, transverse)
		marker.mesh = plane
		marker.position.y = _surface_height(x, y) + lift
	var borders := 15 if outlined else edge_mask
	var key := "marker_%s_%0.2f_%d_%d" % [colour.to_html(), alpha, borders, glyph]
	if not _materials.has(key):
		var material := ShaderMaterial.new()
		material.shader = TerrainMarkerShader
		material.set_shader_parameter("tint", Color(colour, alpha))
		material.set_shader_parameter("borders", borders)
		material.set_shader_parameter("glyph", glyph)
		_materials[key] = material
	marker.material_override = _materials[key]
	marker.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
	layer.add_child(marker)


func _cell_position(x: int, y: int) -> Vector3:
	return Vector3(
		float(x) - float(snapshot.get("width", 1)) * 0.5 + 0.5,
		0,
		float(y) - float(snapshot.get("height", 1)) * 0.5 + 0.5
	)


func _cell_from_world(position: Vector3) -> Vector2:
	return Vector2(
		position.x + float(snapshot.get("width", 1)) * 0.5 - 0.5,
		position.z + float(snapshot.get("height", 1)) * 0.5 - 0.5
	)


func _motion_world_position(sampled: Dictionary) -> Vector3:
	var position := Vector2(sampled.position)
	var from := Vector2(sampled.from)
	var to := Vector2(sampled.to)
	var at := Vector3(
		position.x - float(snapshot.get("width", 1)) * 0.5 + 0.5,
		0,
		position.y - float(snapshot.get("height", 1)) * 0.5 + 0.5
	)
	var from_height := _surface_height(roundi(from.x), roundi(from.y))
	var to_height := _surface_height(roundi(to.x), roundi(to.y))
	at.y = lerpf(
		from_height, to_height, float(sampled.segment_progress)
	) + 0.04
	if _uses_natural_terrain() and _natural_ground != null:
		var cell := Vector2i(roundi(position.x), roundi(position.y))
		var uv := position - Vector2(cell) + Vector2(0.5, 0.5)
		var height: float = _natural_ground.sample_height(cell, uv)
		if _river_crossing_axis(cell.x, cell.y):
			height = _surface_height(cell.x, cell.y)
		else:
			var destination := Vector2i(to.round())
			var origin := Vector2i(from.round())
			var progress := float(sampled.segment_progress)
			if _river_crossing_axis(destination.x, destination.y):
				height = lerpf(height, to_height, smoothstep(0.25, 0.5, progress))
			elif _river_crossing_axis(origin.x, origin.y):
				height = lerpf(height, from_height, smoothstep(0.25, 0.5, 1.0 - progress))
		at.y = height + 0.04
	return at


func cell_elevation(cell: Vector2i) -> int:
	if snapshot.is_empty() or terrain.is_empty():
		return 0
	var h := _surface_height(cell.x, cell.y)
	return maxi(0, roundi((h - 0.1) * 4.0))


func _surface_height(x: int, y: int) -> float:
	if snapshot.is_empty() or terrain.is_empty():
		return 0.1
	if _uses_natural_terrain() and _natural_ground != null:
		return _natural_ground.height_at(Vector2i(x, y)) + (BRIDGE_DECK_HEIGHT if _river_crossing_axis(x, y) else 0.0)
	var index := y * int(snapshot.width) + x
	if index < 0 or index >= terrain.size():
		return 0.1
	var kind := int(terrain[index])
	if kind == 255:
		kind = 9
	var heights: Dictionary = profile_config.get("surfaceHeights", {})
	var key: String = String(TERRAIN_NAMES[clampi(kind, 0, TERRAIN_NAMES.size() - 1)])
	return float(heights.get(key, heights.get("default", 0.10)))


func _create_authored_tile(x: int, y: int, kind: int) -> bool:
	var assets: Dictionary = profile_config.get("assets", {})
	var scenes: Dictionary = assets.get("terrainScenes", {})
	var key: String = String(TERRAIN_NAMES[clampi(kind, 0, TERRAIN_NAMES.size() - 1)])
	var binding: Variant = scenes.get(key, "")
	var context := TerrainSceneSelector.cluster_context(
		terrain, int(snapshot.width), int(snapshot.height), x, y, kind
	)
	var selected: Dictionary = TerrainSceneSelector.select(
		binding, x, y, kind, context
	)
	var path := String(selected.get("scene", ""))
	var rotation_y := float(selected.get("rotation_y", 0.0))
	if binding is Dictionary:
		var variants_value: Variant = binding.get("whenAdjacent", {})
		if variants_value is Dictionary:
			for adjacent_name: Variant in variants_value.keys():
				var offset := _adjacent_terrain_offset(x, y, String(adjacent_name))
				if offset == Vector2i.ZERO:
					continue
				var variant: Variant = variants_value[adjacent_name]
				var contextual: Dictionary = TerrainSceneSelector.decode(variant)
				path = String(contextual.get("scene", ""))
				rotation_y = float(contextual.get("rotation_y", 0.0))
				if variant is Dictionary and bool(variant.get("rotateToAdjacent", false)):
					rotation_y = PI * 0.5 if offset.x != 0 else 0.0
				break
	return _instantiate_art_scene(
		path, _cell_position(x, y), assets, rotation_y, kind, context
	)


func _adjacent_terrain_offset(x: int, y: int, terrain_name: String) -> Vector2i:
	var wanted := TERRAIN_NAMES.find(terrain_name)
	if wanted < 0 or snapshot.is_empty():
		return Vector2i.ZERO
	var width := int(snapshot.width)
	var height := int(snapshot.height)
	for offset: Vector2i in [Vector2i.UP, Vector2i.RIGHT, Vector2i.DOWN, Vector2i.LEFT]:
		var nx := x + offset.x
		var ny := y + offset.y
		if nx < 0 or ny < 0 or nx >= width or ny >= height:
			continue
		if int(terrain[ny * width + nx]) == wanted:
			return offset
	return Vector2i.ZERO


func _create_authored_character(parent: Node3D, unit: Dictionary) -> bool:
	var assets: Dictionary = profile_config.get("assets", {})
	var scenes: Dictionary = assets.get("characterScenes", {})
	var index := clampi(int(unit.get("archetype", 0)), 0, ARCHETYPE_NAMES.size() - 1)
	var binding: Variant = scenes.get(ARCHETYPE_NAMES[index], "")
	var path := String(binding.get("scene", "")) if binding is Dictionary else String(binding)
	if path.is_empty() or not ResourceLoader.exists(path):
		return false
	var resource: Resource = load(path)
	if not resource is PackedScene:
		return false
	var scene := resource as PackedScene
	var instance: Node = scene.instantiate()
	if not instance is Node3D:
		instance.free()
		return false
	var node3d := instance as Node3D
	var scene_scale := float(binding.get("scale", assets.get("sceneScale", 1.0))) if binding is Dictionary else float(assets.get("sceneScale", 1.0))
	node3d.scale = Vector3.ONE * scene_scale * GraphicsProfiles.MAP_FIGURE_SCALE
	parent.add_child(node3d)
	var id := int(unit.id)
	_authored_units[id] = true
	var animation_config: Dictionary = profile_config.get("animation", {})
	var player_path := String(binding.get("animationPlayer", animation_config.get("playerPath", "AnimationPlayer"))) if binding is Dictionary else String(animation_config.get("playerPath", "AnimationPlayer"))
	var animator := node3d.get_node_or_null(NodePath(player_path)) as AnimationPlayer
	if animator != null:
		var clips: Dictionary = animation_config.get("clips", {}).duplicate(true)
		if binding is Dictionary and binding.get("clips", {}) is Dictionary:
			for state: Variant in binding.get("clips", {}).keys():
				clips[state] = binding.clips[state]
		_unit_animators[id] = animator
		_unit_animation_clips[id] = clips
		_play_unit_animation(id, "idle")
	return true


func _play_unit_animation(id: int, state: String, lock_msec := 0, restart := false) -> void:
	if lock_msec > 0:
		_unit_animation_lock_until[id] = max(
			int(_unit_animation_lock_until.get(id, 0)),
			Time.get_ticks_msec() + lock_msec
		)
	_set_sprite_animation(id, state, restart)
	if not _unit_animators.has(id):
		return
	var animator: AnimationPlayer = _unit_animators[id]
	if state != "move":
		animator.speed_scale = 1.0
	if not restart and _unit_animation_states.get(id, "") == state:
		return
	var clips: Dictionary = _unit_animation_clips.get(id, {})
	var clip := String(clips.get(state, ""))
	if clip.is_empty() or not animator.has_animation(StringName(clip)):
		return
	animator.play(StringName(clip))
	_unit_animation_states[id] = state


func _sync_unit_stride_animation(id: int, animation_time: float) -> void:
	if not _unit_animators.has(id):
		return
	var animator: AnimationPlayer = _unit_animators[id]
	var clips: Dictionary = _unit_animation_clips.get(id, {})
	var clip := StringName(String(clips.get("move", "")))
	if clip.is_empty() or not animator.has_animation(clip):
		return
	var animation := animator.get_animation(clip)
	if animation == null or animation.length <= 0.0:
		return
	# The board owns translation. Freezing the imported in-place clip and
	# seeking it from travelled distance prevents the feet from cycling while
	# acceleration has barely moved the body, which is the classic slide read.
	animator.speed_scale = 0.0
	animator.seek(fposmod(animation_time, animation.length), true)


func _set_sprite_animation(id: int, state: String, restart := false) -> void:
	if not _unit_sprites.has(id):
		return
	if not restart and String(_unit_sprite_states.get(id, "")) == state:
		return
	_unit_sprite_states[id] = state
	_unit_sprite_started[id] = Time.get_ticks_msec()


func _face_unit_toward(actor_id: int, target_id: int) -> void:
	if not _unit_nodes.has(actor_id) or not _unit_nodes.has(target_id):
		return
	var actor: Node3D = _unit_nodes[actor_id]
	var target: Node3D = _unit_nodes[target_id]
	_face_unit_in_direction(actor_id, target.position - actor.position, 1.0)


func _face_unit_in_direction(id: int, direction: Vector3, turn_weight: float) -> void:
	if not _unit_nodes.has(id):
		return
	var node: Node3D = _unit_nodes[id]
	if _unit_sprites.has(id):
		_unit_sprite_headings[id] = PresentationFacing.cardinal_world(
			direction, String(_unit_sprite_headings.get(id, ""))
		)
		if not bool(_unit_sprite_directional.get(id, true)) or _camera == null:
			return
		var current := bool(_unit_sprite_facing_right.get(id, true))
		var camera_right := (
			_camera.global_transform.basis.x
			if _camera.is_inside_tree()
			else _camera.transform.basis.x
		)
		var faces_right := PresentationFacing.faces_screen_right(
			direction, camera_right, current
		)
		_unit_sprite_facing_right[id] = faces_right
		var native_right := bool(_unit_sprite_native_right.get(id, true))
		var sprite: Sprite3D = _unit_sprites[id]
		sprite.flip_h = native_right != faces_right
		return
	var wanted := PresentationFacing.yaw_for_direction(direction, node.rotation.y)
	node.rotation.y = lerp_angle(node.rotation.y, wanted, clampf(turn_weight, 0.0, 1.0))


func _unit_by_id(id: int) -> Dictionary:
	if _units_by_id.has(id):
		return _units_by_id[id]
	for unit: Dictionary in snapshot.get("units", []):
		if int(unit.get("id", 0)) == id:
			return unit
	return {}


func _flash_unit(id: int, colour: Color, until: int) -> void:
	if not _unit_nodes.has(id):
		return
	_unit_flash_colours[id] = colour
	_unit_flash_until[id] = until


func _start_lunge(actor: int, target: int, now: int) -> void:
	if not _ambient_motion_enabled or not _unit_nodes.has(actor) or not _unit_nodes.has(target):
		return
	var angle := (_unit_nodes[target].position - _unit_nodes[actor].position) as Vector3
	angle.y = 0.0
	if angle.length() > 2.45 or angle.length() < 0.05:
		return
	var direction := angle.normalized()
	_unit_lunge_states[actor] = {"direction": direction, "start": now, "recoil": false, "dodge": false}
	_unit_lunge_states[target] = {"direction": direction, "start": now, "recoil": true, "dodge": false}


func _start_dodge(actor: int, target: int, now: int) -> void:
	if not _ambient_motion_enabled or not _unit_nodes.has(actor) or not _unit_nodes.has(target):
		return
	var angle := (_unit_nodes[target].position - _unit_nodes[actor].position) as Vector3
	angle.y = 0.0
	if angle.length() < 0.05:
		return
	var perp := Vector3(-angle.z, 0.0, angle.x).normalized()
	_unit_lunge_states[target] = {"direction": perp, "start": now, "recoil": false, "dodge": true}
	_spawn_impact(target, Color("a8d2e8"), 280)


func _sample_lunge(id: int, now: int) -> Vector3:
	var record: Dictionary = _unit_lunge_states[id]
	var time := float(now - int(record.start)) * battle_speed
	if time < 0.0:
		return Vector3.ZERO
	if time > 350.0:
		_unit_lunge_states.erase(id)
		return Vector3.ZERO
	var distance := 0.0
	if bool(record.get("dodge", false)):
		var u := clampf(time / 280.0, 0.0, 1.0)
		distance = 0.34 * sin(u * PI)
	elif record.recoil:
		var recoil := maxf(0.0, time - 125.0) * 0.001
		distance = 0.24 * sin(recoil * 27.0) * exp(-recoil * 12.0)
	elif time < 52.0:
		distance = -0.10 * smoothstep(0.0, 52.0, time)
	elif time < 123.0:
		distance = lerpf(-0.10, 0.32, smoothstep(52.0, 123.0, time))
	else:
		distance = 0.32 * (1.0 - smoothstep(178.0, 350.0, time))
	return Vector3(record.direction) * distance


func _spawn_energy_pillar(world_pos: Vector3, colour: Color, start: int, duration_msec: int) -> void:
	if _effect_root == null or not _ambient_motion_enabled:
		return
	var mesh_node := MeshInstance3D.new()
	var cyl := CylinderMesh.new()
	cyl.top_radius = 0.14
	cyl.bottom_radius = 0.32
	cyl.height = 2.4
	cyl.radial_segments = 12
	mesh_node.mesh = cyl
	var mat := StandardMaterial3D.new()
	mat.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
	mat.blend_mode = BaseMaterial3D.BLEND_MODE_ADD
	mat.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA
	mat.cull_mode = BaseMaterial3D.CULL_DISABLED
	mat.no_depth_test = false
	mat.albedo_color = Color(colour.r * 1.45, colour.g * 1.45, colour.b * 1.45, 0.72)
	mesh_node.material_override = mat
	var origin := world_pos + Vector3(0.0, 1.15, 0.0)
	mesh_node.position = origin
	_effect_root.add_child(mesh_node)
	_effects.append({
		"kind": "pillar",
		"node": mesh_node,
		"material": mat,
		"origin": origin,
		"destination": origin,
		"colour": colour,
		"start": start,
		"end": start + maxi(240, duration_msec),
	})


func _spawn_combat_effect(
	actor_id: int, target_id: int, action: String, content_id: int, landed: bool, delay_ms := 0,
	magic_override: Color = Color(0, 0, 0, 0)
) -> void:
	if not _unit_nodes.has(actor_id) or not _unit_nodes.has(target_id):
		return
	var origin: Vector3 = _unit_nodes[actor_id].position + Vector3(0, 0.72, 0)
	var destination: Vector3 = _unit_nodes[target_id].position + Vector3(0, 0.72, 0)
	if not outcome_cell_is_visible(Vector2i(_cell_from_world(origin).round())) and not outcome_cell_is_visible(Vector2i(_cell_from_world(destination).round())):
		return
	var distance := origin.distance_to(destination)
	var kind := "slash"
	var duration := 420
	var colour := _effect_colour("weapon", Color("fff0b0"))
	var texture: Texture2D
	var pixel_size := 0.023
	if action == "ability":
		kind = "magic"
		duration = 540
		colour = magic_override if magic_override.a > 0.5 else _effect_colour("magic", Color("b58cff"))
		texture = _magic_texture_value()
		pixel_size = 0.018
	elif action == "item":
		kind = "aura"
		duration = 560
		colour = _effect_colour("restore", Color("75e7a0"))
		texture = _aura_texture_value()
		pixel_size = 0.024
	elif distance > 1.35:
		kind = "projectile"
		duration = 260 + int(distance * 90.0)
		colour = _effect_colour("projectile", Color("ffca63"))
		texture = _projectile_texture_value()
		pixel_size = 0.021
	else:
		texture = _slash_texture_value()
	if not landed:
		colour = colour.lerp(Color("b7cbd3"), 0.62)
		if kind in ["projectile", "magic"]:
			var flight := destination - origin
			destination += Vector3(-flight.z, 0, flight.x).normalized() * 0.42 + Vector3.UP * 0.12
	var sprite := _effect_sprite(texture, colour, pixel_size)
	if kind == "projectile":
		sprite.billboard = BaseMaterial3D.BILLBOARD_DISABLED
	sprite.position = destination if kind in ["slash", "aura"] else origin
	_effect_root.add_child(sprite)
	var start := Time.get_ticks_msec() + delay_ms
	_effects.append({
		"kind": kind,
		"node": sprite,
		"origin": origin,
		"destination": destination,
		"colour": colour,
		"landed": landed,
		"content_id": content_id,
		"start": start,
		"end": start + duration,
	})
	if kind == "magic":
		_spawn_cast_aura(origin, colour, start)
		if _ambient_motion_enabled and RenderQuality.effective() != "low":
			for orb_i in [1, 2]:
				var orb := _effect_sprite(_magic_texture_value(), colour.lightened(0.2), pixel_size * 0.65)
				orb.position = origin
				_effect_root.add_child(orb)
				_effects.append({
					"kind": "magic",
					"node": orb,
					"origin": origin + Vector3(0.0, 0.08 * float(orb_i), 0.0),
					"destination": destination,
					"colour": colour.lightened(0.15),
					"landed": landed,
					"content_id": content_id,
					"start": start + orb_i * 55,
					"end": start + duration + orb_i * 55,
				})
	elif kind == "projectile" and _ambient_motion_enabled and RenderQuality.effective() != "low":
		var wake := _effect_sprite(_projectile_texture_value(), colour.lightened(0.25), pixel_size * 0.72)
		wake.billboard = BaseMaterial3D.BILLBOARD_DISABLED
		wake.position = origin
		_effect_root.add_child(wake)
		_effects.append({
			"kind": "projectile",
			"node": wake,
			"origin": origin,
			"destination": destination,
			"colour": colour.lightened(0.2),
			"landed": landed,
			"content_id": content_id,
			"start": start + 42,
			"end": start + duration + 42,
		})
	elif kind == "slash" and _ambient_motion_enabled:
		var cross := _effect_sprite(texture, colour.lightened(0.22), pixel_size * 0.85)
		cross.position = destination
		_effect_root.add_child(cross)
		_effects.append({
			"kind": "slash_alt",
			"node": cross,
			"origin": origin,
			"destination": destination,
			"colour": colour.lightened(0.18),
			"landed": landed,
			"content_id": content_id,
			"start": start + 55,
			"end": start + duration + 55,
		})


func _spawn_cast_aura(origin: Vector3, colour: Color, start: int) -> void:
	var sprite := _effect_sprite(_aura_texture_value(), colour, 0.021)
	sprite.position = origin
	_effect_root.add_child(sprite)
	_effects.append({
		"kind": "cast",
		"node": sprite,
		"origin": origin,
		"destination": origin,
		"colour": colour,
		"start": start,
		"end": start + 420,
	})


func _effect_sprite(texture: Texture2D, colour: Color, pixel_size: float) -> Sprite3D:
	var sprite := Sprite3D.new()
	sprite.texture = texture
	sprite.pixel_size = pixel_size
	sprite.billboard = BaseMaterial3D.BILLBOARD_ENABLED
	sprite.texture_filter = BaseMaterial3D.TEXTURE_FILTER_LINEAR
	sprite.shaded = false
	sprite.no_depth_test = true
	sprite.modulate = Color(colour.r * 1.35, colour.g * 1.35, colour.b * 1.35, colour.a)
	var mat := StandardMaterial3D.new()
	mat.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
	mat.blend_mode = BaseMaterial3D.BLEND_MODE_ADD
	mat.billboard_mode = BaseMaterial3D.BILLBOARD_ENABLED
	mat.no_depth_test = true
	mat.albedo_texture = texture
	mat.albedo_color = Color(colour.r * 1.4, colour.g * 1.4, colour.b * 1.4, colour.a)
	sprite.material_override = mat
	return sprite


func _effect_colour(key: String, fallback: Color) -> Color:
	return _configured_colour(profile_config.get("effects", {}), key, fallback)


func _slash_texture_value() -> Texture2D:
	if _slash_texture != null:
		return _slash_texture
	_slash_texture = _replacement_effect_texture("slash")
	if _slash_texture != null:
		return _slash_texture
	var image := Image.create(80, 80, false, Image.FORMAT_RGBA8)
	image.fill(Color(0, 0, 0, 0))
	for y in 80:
		for x in 80:
			var dx := float(x) - 36.0
			var dy := float(y) - 40.0
			var radius := sqrt(dx * dx + dy * dy)
			var angle := atan2(dy, dx)
			var in_sweep := angle > -1.48 and angle < 1.30
			var blade := radius > 23.0 and radius < 31.5 and in_sweep
			var trail := radius > 19.0 and radius <= 23.0 and in_sweep
			if blade or trail:
				var alpha := 1.0 - absf(radius - 27.0) / 8.5 if blade else 0.28
				image.set_pixel(x, y, Color(1, 1, 1, clampf(alpha, 0.18, 1.0)))
	_slash_texture = ImageTexture.create_from_image(image)
	return _slash_texture


func _projectile_texture_value() -> Texture2D:
	if _projectile_texture != null:
		return _projectile_texture
	_projectile_texture = _replacement_effect_texture("projectile")
	if _projectile_texture != null:
		return _projectile_texture
	var image := Image.create(48, 16, false, Image.FORMAT_RGBA8)
	image.fill(Color(0, 0, 0, 0))
	for y in 16:
		for x in 48:
			var shaft := x >= 5 and x <= 37 and absf(float(y) - 7.5) < 1.8
			var head := x >= 34 and x <= 44 and absf(float(y) - 7.5) < float(44 - x) * 0.55
			var tail := x >= 3 and x <= 10 and absf(float(y) - 7.5) < float(x - 2) * 0.35
			if shaft or head or tail:
				image.set_pixel(x, y, Color.WHITE)
	_projectile_texture = ImageTexture.create_from_image(image)
	return _projectile_texture


func _magic_texture_value() -> Texture2D:
	if _magic_texture != null:
		return _magic_texture
	_magic_texture = _replacement_effect_texture("magic")
	if _magic_texture != null:
		return _magic_texture
	var image := Image.create(40, 40, false, Image.FORMAT_RGBA8)
	image.fill(Color(0, 0, 0, 0))
	for y in 40:
		for x in 40:
			var dx := float(x) - 19.5
			var dy := float(y) - 19.5
			var radius := sqrt(dx * dx + dy * dy)
			var core := radius < 7.0
			var ring := radius > 10.5 and radius < 13.5
			var rays := (
				(absf(dx) < 1.4 or absf(dy) < 1.4) and radius < 18.0
			)
			if core or ring or rays:
				var alpha := 1.0 if core or ring else 0.72
				image.set_pixel(x, y, Color(1, 1, 1, alpha))
	_magic_texture = ImageTexture.create_from_image(image)
	return _magic_texture


func _aura_texture_value() -> Texture2D:
	if _aura_texture != null:
		return _aura_texture
	_aura_texture = _replacement_effect_texture("aura")
	if _aura_texture != null:
		return _aura_texture
	var image := Image.create(48, 48, false, Image.FORMAT_RGBA8)
	image.fill(Color(0, 0, 0, 0))
	for y in 48:
		for x in 48:
			var dx := float(x) - 23.5
			var dy := float(y) - 23.5
			var radius := sqrt(dx * dx + dy * dy)
			var ring := radius > 14.0 and radius < 17.5
			var cross := (absf(dx) < 2.2 and absf(dy) < 11.0) or (absf(dy) < 2.2 and absf(dx) < 11.0)
			if ring or cross:
				image.set_pixel(x, y, Color.WHITE)
	_aura_texture = ImageTexture.create_from_image(image)
	return _aura_texture


var _hit_stop_until_msec := 0


func trigger_hit_stop(duration_msec := 55) -> void:
	if not _ambient_motion_enabled:
		return
	_hit_stop_until_msec = maxi(_hit_stop_until_msec, Time.get_ticks_msec() + duration_msec)


func _impact_texture_value() -> Texture2D:
	if _impact_texture == null:
		_impact_texture = _replacement_effect_texture("impact")
		if _impact_texture == null:
			_impact_texture = _make_impact_texture()
	return _impact_texture


func _replacement_effect_texture(key: String) -> Texture2D:
	var effects: Dictionary = profile_config.get("effects", {})
	var textures: Dictionary = effects.get("textures", {})
	var path := String(textures.get(key, ""))
	if path.is_empty() or not ResourceLoader.exists(path):
		return null
	var resource: Resource = load(path)
	return resource as Texture2D if resource is Texture2D else null


func _spawn_impact(id: int, colour: Color, duration_msec: int) -> void:
	if not _unit_nodes.has(id) or _effect_root == null:
		return
	var sprite := _effect_sprite(_impact_texture_value(), colour, 0.022)
	var origin: Vector3 = _unit_nodes[id].position + Vector3(0, 0.67, 0)
	sprite.position = origin
	sprite.scale = Vector3.ONE * 0.45
	_effect_root.add_child(sprite)
	var start := Time.get_ticks_msec()
	_effects.append({
		"kind": "impact",
		"node": sprite,
		"light": _point_light(sprite, Vector3.ZERO, colour, 2.8, 1.5),
		"origin": origin,
		"colour": colour,
		"start": start,
		"end": start + duration_msec,
	})
	# Expanding ground shockwave ring beneath the struck unit.
	var ring := Sprite3D.new()
	ring.texture = _aura_texture_value()
	ring.pixel_size = 0.024
	ring.axis = Vector3.AXIS_Y
	ring.shaded = false
	ring.no_depth_test = false
	var ring_mat := StandardMaterial3D.new()
	ring_mat.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
	ring_mat.blend_mode = BaseMaterial3D.BLEND_MODE_ADD
	ring_mat.cull_mode = BaseMaterial3D.CULL_DISABLED
	ring_mat.albedo_texture = ring.texture
	ring_mat.albedo_color = Color(colour.r * 1.3, colour.g * 1.3, colour.b * 1.3, 0.85)
	ring.material_override = ring_mat
	var ring_origin: Vector3 = _unit_nodes[id].position + Vector3(0, 0.06, 0)
	ring.position = ring_origin
	ring.scale = Vector3.ONE * 0.35
	_effect_root.add_child(ring)
	_effects.append({
		"kind": "cast",
		"node": ring,
		"origin": ring_origin,
		"destination": ring_origin,
		"colour": colour,
		"start": start,
		"end": start + maxi(240, duration_msec),
	})
	if _ambient_motion_enabled and RenderQuality.effective() != "low":
		var sparks := _make_particles(_effect_root, colour.lightened(0.3), 0.043)
		sparks.position = origin
		sparks.amount = 12
		sparks.lifetime = 0.37
		sparks.one_shot = true
		sparks.explosiveness = 1.0
		sparks.spread = 180.0
		sparks.gravity = Vector3.DOWN * 1.9
		sparks.initial_velocity_min = 0.75
		sparks.initial_velocity_max = 2.1
		sparks.finished.connect(sparks.queue_free)
		sparks.emitting = true


func _make_impact_texture() -> ImageTexture:
	var image := Image.create(32, 32, false, Image.FORMAT_RGBA8)
	image.fill(Color(0, 0, 0, 0))
	for y in 32:
		for x in 32:
			var dx := absf(float(x) - 15.5)
			var dy := absf(float(y) - 15.5)
			var diagonal := absf(dx - dy) < 1.35 and maxf(dx, dy) < 13.5
			var cross := (dx < 1.6 and dy < 14.5) or (dy < 1.6 and dx < 14.5)
			var core := dx * dx + dy * dy < 19.0
			if diagonal or cross or core:
				var alpha := clampf(1.0 - maxf(dx, dy) / 18.0, 0.25, 1.0)
				image.set_pixel(x, y, Color(1, 1, 1, alpha))
	return ImageTexture.create_from_image(image)


func _update_effects(now_msec: int) -> void:
	for index in range(_effects.size() - 1, -1, -1):
		var effect: Dictionary = _effects[index]
		var node: Node3D = effect.node
		if now_msec >= int(effect.end) or not is_instance_valid(node):
			if is_instance_valid(node):
				node.queue_free()
			_effects.remove_at(index)
			continue
		if now_msec < int(effect.start):
			node.visible = false
			continue
		node.visible = true
		var progress := clampf(
			float(now_msec - int(effect.start)) /
			float(maxi(1, int(effect.end) - int(effect.start))),
			0.0, 1.0
		)
		var kind := String(effect.get("kind", "impact"))
		var light: OmniLight3D = effect.get("light")
		if is_instance_valid(light):
			light.light_energy = 1.5 * pow(1.0 - progress, 3.0)
		var origin := Vector3(effect.origin)
		var destination := Vector3(effect.get("destination", origin))
		if kind == "pillar":
			var sx := lerpf(1.25, 0.22, progress)
			var sy := lerpf(0.25, 1.35, minf(1.0, progress * 3.0))
			node.scale = Vector3(sx, sy, sx)
			node.rotation.y = progress * 4.5
			var pmat: StandardMaterial3D = effect.get("material")
			if pmat != null:
				var pcol: Color = effect.colour
				pmat.albedo_color = Color(pcol.r * 1.45, pcol.g * 1.45, pcol.b * 1.45, 0.72 * (1.0 - progress))
			continue
		if kind in ["projectile", "magic"]:
			node.position = origin.lerp(destination, progress)
			node.position.y += sin(progress * PI) * (0.45 if kind == "projectile" else 0.72)
			node.scale = Vector3.ONE * (
				lerpf(0.72, 1.08, sin(progress * PI)) if kind == "projectile"
				else lerpf(0.58, 1.38, sin(progress * PI))
			)
			if kind == "projectile" and _camera != null:
				var tangent := destination - origin + Vector3.UP * (cos(progress * PI) * PI * 0.45)
				var along := _camera.unproject_position(node.position + tangent * 0.05)
				var at := _camera.unproject_position(node.position)
				var roll := Basis(Vector3.BACK, -(along - at).angle())
				node.basis = _camera.global_basis.orthonormalized() * roll * Basis.from_scale(node.scale)
			else:
				node.rotation.z = progress * 4.8
		elif kind == "slash":
			node.position = destination
			node.scale = Vector3.ONE * lerpf(0.52, 1.34, minf(1.0, progress * 2.4))
			node.rotation.z = lerpf(-0.72, 0.68, progress)
		elif kind == "slash_alt":
			node.position = destination
			node.scale = Vector3.ONE * lerpf(0.48, 1.24, minf(1.0, progress * 2.4))
			node.rotation.z = lerpf(0.84, -0.58, progress)
		elif kind in ["aura", "cast"]:
			node.position = destination + Vector3(0, progress * 0.24, 0)
			node.scale = Vector3.ONE * lerpf(
				0.38 if kind == "cast" else 0.55,
				1.36 if kind == "cast" else 1.62,
				progress
			)
			node.rotation.z = progress * (4.0 if kind == "cast" else 2.2)
		else:
			node.position = origin + Vector3(0, progress * 0.18, 0)
			node.scale = Vector3.ONE * lerpf(0.45, 1.45, progress)
		if node is Sprite3D:
			var colour: Color = effect.colour
			colour.a = (
				1.0 - progress if kind in ["impact", "slash", "slash_alt", "aura", "cast"]
				else 1.0 - maxf(0.0, progress - 0.76) / 0.24
			)
			(node as Sprite3D).modulate = colour


func _punch_camera(amount: float, duration_msec: int) -> void:
	if not camera_impulse_enabled or not _ambient_motion_enabled:
		return
	_camera_punch_until = max(_camera_punch_until, Time.get_ticks_msec() + duration_msec)
	_camera_punch_amount = maxf(_camera_punch_amount, amount)


func _shake_camera(duration_msec: int, strength: float) -> void:
	if not camera_impulse_enabled:
		return
	_camera_shake_until = max(_camera_shake_until, Time.get_ticks_msec() + duration_msec)
	_camera_shake_strength = maxf(_camera_shake_strength, strength)


func _update_camera_shake(now_msec: int) -> void:
	if _camera == null:
		return
	if _combat_camera_active:
		return
	if now_msec < _camera_shake_until:
		_camera_shake_offset = Vector3(
			sin(_pulse * 77.0), sin(_pulse * 61.0 + 0.8), sin(_pulse * 71.0 + 1.6)
		) * _camera_shake_strength
		_camera.position = _camera_base_position + _camera_shake_offset
	elif _camera_shake_offset.length_squared() > 0.000001:
		_camera_shake_offset = _camera_shake_offset.lerp(Vector3.ZERO, 0.28)
		_camera.position = _camera_base_position + _camera_shake_offset
		_camera_shake_strength = 0.0
	else:
		_camera_shake_offset = Vector3.ZERO
		_camera_shake_strength = 0.0


func _remove_unit(id: int) -> void:
	if _unit_nodes.has(id):
		_unit_nodes[id].hide()
		_unit_nodes[id].queue_free()
	_unit_nodes.erase(id)
	_unit_targets.erase(id)
	_unit_authoritative_positions.erase(id)
	_unit_motion_states.erase(id)
	_unit_lunge_states.erase(id)
	_pending_motion_records.erase(id)
	_unit_stride_distances.erase(id)
	_unit_sprites.erase(id)
	_unit_sprite_frame_cache.erase(id)
	_unit_sprite_facing_right.erase(id)
	_unit_sprite_native_right.erase(id)
	_unit_sprite_directional.erase(id)
	_unit_sprite_headings.erase(id)
	_health_sprites.erase(id)
	_unit_animators.erase(id)
	_unit_animation_clips.erase(id)
	_unit_animation_states.erase(id)
	_unit_animation_lock_until.erase(id)
	_unit_sprite_states.erase(id)
	_unit_sprite_started.erase(id)
	_authored_units.erase(id)
	_pending_unit_removal.erase(id)
	_unit_flash_until.erase(id)
	_unit_flash_colours.erase(id)
	_unit_dissolve_start.erase(id)


func _instantiate_art_scene(
	path: String, at: Vector3, assets: Dictionary, rotation_y := 0.0,
	terrain_kind := -1, cluster_context := {}
) -> bool:
	if path.is_empty() or not ResourceLoader.exists(path):
		return false
	var resource: Resource = load(path)
	if not resource is PackedScene:
		return false
	var scene := resource as PackedScene
	var instance: Node = scene.instantiate()
	if not instance is Node3D:
		instance.free()
		return false
	var node3d := instance as Node3D
	node3d.position = at
	node3d.rotation.y = rotation_y
	node3d.scale = Vector3.ONE * float(assets.get("sceneScale", 1.0))
	_apply_terrain_cluster_presentation(node3d, terrain_kind, cluster_context)
	_terrain_root.add_child(node3d)
	if terrain_kind in [0, 2, 11]:
		_register_ambient_terrain(node3d, terrain_kind)
	return true


func _register_ambient_terrain(node: Node3D, kind: int) -> void:
	if kind == 0 and node is MeshInstance3D:
		var mesh_node := node as MeshInstance3D
		for surface in mesh_node.mesh.get_surface_count():
			var material := mesh_node.get_active_material(surface)
			if material is ShaderMaterial and material.shader.resource_path.ends_with("relay_water.gdshader"):
				var key := material.get_instance_id()
				if not _ambient_water_materials.has(key):
					var local_material := material.duplicate() as ShaderMaterial
					local_material.set_shader_parameter("ambient_strength", 1.0 if _ambient_motion_enabled else 0.0)
					_ambient_water_materials[key] = local_material
				mesh_node.set_surface_override_material(surface, _ambient_water_materials[key])
				mesh_node.extra_cull_margin = 0.02
	var label := String(node.name)
	var whole_tree := label in ["TreeA", "TreeB"] or bool(node.get_meta("ambient_tree", false)) or String(node.get_meta("landmark_style", "")) == "orchard_tree"
	var loose_foliage := label.begins_with("Leaf") or label.begins_with("Grass")
	var cloth := bool(node.get_meta("ambient_cloth", false))
	var flame := bool(node.get_meta("ambient_flame", false))
	if kind != 0 and (whole_tree or loose_foliage or cloth or flame):
		var world := node.position
		var ancestor := node.get_parent()
		while ancestor is Node3D and ancestor != _terrain_root:
			world = (ancestor as Node3D).transform * world
			ancestor = ancestor.get_parent()
		_ambient_props.append({
			"node": node, "rotation": node.rotation, "position": node.position,
			"phase": world.x * 0.73 + world.z * 1.17 + float(_ambient_props.size()) * 0.31,
			"tree": whole_tree, "cloth": cloth, "flame": flame,
		})
		if whole_tree:
			return
	for child in node.get_children():
		if child is Node3D:
			_register_ambient_terrain(child, kind)


func _update_ambient_terrain() -> void:
	if _natural_ground != null:
		_natural_ground.set_animation_time(_pulse)
	if _natural_scenery != null:
		_natural_scenery.set_animation_time(_pulse)
	for prop: Dictionary in _ambient_props:
		var node: Node3D = prop.node
		if not is_instance_valid(node):
			continue
		var phase := float(prop.phase)
		var breeze := (sin(_pulse * 0.88 + phase) + sin(_pulse * 0.39 + phase * 0.7) * 0.35)
		if not _ambient_motion_enabled:
			breeze = 0.0
		if bool(prop.flame):
			var flicker := 0.0
			if _ambient_motion_enabled:
				flicker = sin(_pulse * 8.3 + phase) * 0.08 + sin(_pulse * 13.4 + phase) * 0.04
			node.scale = Vector3(1.0 - flicker * 0.25, 1.0 + flicker, 1.0 - flicker * 0.25)
			node.rotation = Vector3(prop.rotation) + Vector3(flicker * 0.22, 0, flicker * 0.45)
			if node.has_meta("point_light"):
				var light: OmniLight3D = node.get_meta("point_light")
				light.light_energy = float(light.get_meta("base_energy")) * (1.0 + flicker * 2.0)
		elif bool(prop.cloth):
			node.rotation = Vector3(prop.rotation) + Vector3(breeze * 0.025, 0, breeze * 0.012)
		elif bool(prop.tree):
			node.rotation = Vector3(prop.rotation) + Vector3(breeze * 0.010, 0, breeze * 0.018)
		else:
			node.position = Vector3(prop.position) + Vector3(breeze * 0.016, 0, breeze * 0.008)


func _apply_terrain_cluster_presentation(
	instance: Node3D, terrain_kind: int, context: Dictionary
) -> void:
	instance.set_meta("terrain_cluster", context.duplicate(true))
	if terrain_kind not in [2, 3, 4, 5, 6, 7, 8, 9, 10, 11]:
		return
	var same_neighbours := int(context.get("same_neighbours", 0))
	var family_neighbours := int(context.get("family_neighbours", 0))
	var same_mask := int(context.get("same_mask", 0))
	var variation := int(context.get("variation", 0))
	var jitter: float = [-0.025, 0.012, 0.032, -0.008][variation]
	var horizontal_scale := 1.0
	var vertical_scale := 1.0
	match terrain_kind:
		2, 11:
			vertical_scale = clampf(
				0.84 + float(same_neighbours) * 0.09
				+ float(family_neighbours - same_neighbours) * 0.035 + jitter,
				0.82, 1.22
			)
			horizontal_scale = (
				1.08 + jitter if same_mask == 15
				else clampf(0.88 + float(same_neighbours) * 0.025 + jitter, 0.86, 0.98)
			)
		3, 5, 7:
			vertical_scale = clampf(
				0.90 + float(same_neighbours) * 0.045
				+ float(family_neighbours - same_neighbours) * 0.015 + jitter,
				0.88, 1.12
			)
			horizontal_scale = clampf(
				0.93 + float(same_neighbours) * 0.018 + jitter, 0.90, 1.03
			)
		6:
			vertical_scale = clampf(
				0.92 + float(same_neighbours) * 0.035 + jitter, 0.90, 1.08
			)
			horizontal_scale = clampf(
				0.92 + float(same_neighbours) * 0.02 + jitter, 0.90, 1.02
			)
		4, 8, 9, 10:
			vertical_scale = clampf(
				0.94 + float(same_neighbours) * 0.025 + jitter, 0.92, 1.07
			)
			horizontal_scale = clampf(
				0.94 + float(same_neighbours) * 0.015 + jitter, 0.92, 1.02
			)
	var yaw: float = [-0.075, 0.035, 0.085, -0.025][variation]
	for child: Node in instance.get_children():
		if not child is Node3D or _terrain_base_node(String(child.name)):
			continue
		var detail := child as Node3D
		var detail_position := detail.position
		if terrain_kind in [2, 11]:
			detail_position = _inset_from_terrain_edges(
				detail_position, same_mask, 0.075
			)
		detail.position = detail_position.rotated(Vector3.UP, yaw)
		detail.rotation.y += yaw
		var detail_vertical := vertical_scale
		if terrain_kind == 6 and String(detail.name).begins_with("Pool"):
			detail_vertical = 1.0
		detail.scale *= Vector3(
			horizontal_scale, detail_vertical, horizontal_scale
		)
		if same_neighbours <= 1 and variation % 2 == 0:
			if (
				(terrain_kind == 2 and String(detail.name) == "TreeB")
				or (terrain_kind == 11 and String(detail.name) in ["StalkEast", "LeafEast"])
			):
				detail.visible = false


func _terrain_base_node(node_name: String) -> bool:
	return (
		node_name in [
			"Foundation", "Ground", "Soil", "Snow", "Mud",
			"Depth", "Surface", "WaterDepth", "Slab"
		]
		or node_name.begins_with("Slab")
	)


func _inset_from_terrain_edges(
	position: Vector3, same_mask: int, amount: float
) -> Vector3:
	var result := position
	if (same_mask & 1) == 0 and result.z < 0.0:
		result.z += amount
	if (same_mask & 2) == 0 and result.x > 0.0:
		result.x -= amount
	if (same_mask & 4) == 0 and result.z > 0.0:
		result.z -= amount
	if (same_mask & 8) == 0 and result.x < 0.0:
		result.x += amount
	return result


func _terrain_colour(kind: int) -> Color:
	var index := clampi(kind, 0, TERRAIN_COLOURS.size() - 1)
	return _palette(TERRAIN_NAMES[index], TERRAIN_COLOURS[index])


func _palette(key: String, fallback: Color) -> Color:
	return _configured_colour(profile_config.get("palette", {}), key, fallback)


func _configured_colour(values: Dictionary, key: String, fallback: Color) -> Color:
	var encoded := String(values.get(key, ""))
	return Color(encoded) if not encoded.is_empty() and Color.html_is_valid(encoded) else fallback


func _configured_vector(value: Variant, fallback: Vector3) -> Vector3:
	if value is Array and value.size() == 3:
		return Vector3(float(value[0]), float(value[1]), float(value[2]))
	return fallback


func _material(key: String, colour: Color, roughness := 0.8, transparent := false, emissive := false) -> StandardMaterial3D:
	if _materials.has(key):
		return _materials[key]
	var material := StandardMaterial3D.new()
	material.albedo_color = colour
	material.roughness = roughness
	if transparent or colour.a < 1.0:
		material.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA
	if emissive:
		material.emission_enabled = true
		material.emission = Color(colour.r, colour.g, colour.b)
		material.emission_energy_multiplier = 0.55
	_materials[key] = material
	return material


func _box(parent: Node3D, at: Vector3, dimensions: Vector3, material: Material) -> MeshInstance3D:
	# Repeated terrain and props share immutable vertex buffers. Material and
	# transform stay on each instance, including animated doors and roofs.
	if not _box_meshes.has(dimensions):
		var mesh := BoxMesh.new()
		mesh.size = dimensions
		_box_meshes[dimensions] = mesh
	var instance := MeshInstance3D.new()
	instance.mesh = _box_meshes[dimensions]
	instance.material_override = material
	instance.position = at
	parent.add_child(instance)
	return instance


func _cylinder(parent: Node3D, at: Vector3, radius: float, height: float, material: Material, segments: int, scale_value := Vector3.ONE) -> MeshInstance3D:
	var instance := MeshInstance3D.new()
	instance.mesh = _cylinder_mesh(radius, radius, height, segments)
	instance.material_override = material
	instance.position = at
	instance.scale = scale_value
	parent.add_child(instance)
	return instance


func _cone(parent: Node3D, at: Vector3, bottom_radius: float, top_radius: float, height: float, material: Material, segments: int) -> MeshInstance3D:
	var instance := MeshInstance3D.new()
	instance.mesh = _cylinder_mesh(bottom_radius, top_radius, height, segments)
	instance.material_override = material
	instance.position = at
	parent.add_child(instance)
	return instance


func _cylinder_mesh(bottom_radius: float, top_radius: float, height: float, segments: int) -> CylinderMesh:
	var key := Vector4(bottom_radius, top_radius, height, float(segments))
	if not _cylinder_meshes.has(key):
		var mesh := CylinderMesh.new()
		mesh.bottom_radius = bottom_radius
		mesh.top_radius = top_radius
		mesh.height = height
		mesh.radial_segments = segments
		_cylinder_meshes[key] = mesh
	return _cylinder_meshes[key]


func _sphere(parent: Node3D, at: Vector3, scale_value: Vector3, material: Material) -> MeshInstance3D:
	if _sphere_mesh == null:
		_sphere_mesh = SphereMesh.new()
		_sphere_mesh.radial_segments = 8
		_sphere_mesh.rings = 4
	var instance := MeshInstance3D.new()
	instance.mesh = _sphere_mesh
	instance.material_override = material
	instance.position = at
	instance.scale = scale_value
	parent.add_child(instance)
	return instance
