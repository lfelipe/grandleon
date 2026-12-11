# SPDX-License-Identifier: MIT
extends Control

signal answered(answer_id: int)

const MobileLayout = preload("res://scripts/mobile_layout.gd")

var questions: Array
var prompt: Label
var buttons: VBoxContainer
var speaker: Label
var first_answer: Button
var close_button: Button
var _panel: PanelContainer
var _text_scale := 1.0

func _ready() -> void:
	set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	mouse_filter = Control.MOUSE_FILTER_STOP
	var shade := ColorRect.new()
	shade.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	shade.color = Color(0.018, 0.032, 0.052, 0.68)
	add_child(shade)
	var panel := PanelContainer.new()
	_panel = panel
	add_child(panel)
	panel.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	panel.anchor_left = 0.06 if OS.has_feature("android") else 0.16
	panel.anchor_right = 0.94 if OS.has_feature("android") else 0.84
	panel.anchor_top = 0.10 if OS.has_feature("android") else 0.20
	panel.anchor_bottom = 0.90 if OS.has_feature("android") else 0.80
	if OS.has_feature("android"):
		panel.grow_horizontal = Control.GROW_DIRECTION_END
		panel.grow_vertical = Control.GROW_DIRECTION_END
		panel.set_anchors_and_offsets_preset(Control.PRESET_TOP_LEFT)
		get_viewport().size_changed.connect(_layout_safe_area)
		_layout_safe_area()
	var style := StyleBoxFlat.new()
	style.bg_color = Color("101e2b")
	style.set_corner_radius_all(20)
	for side in [SIDE_LEFT, SIDE_TOP, SIDE_RIGHT, SIDE_BOTTOM]:
		style.set_content_margin(side, 26)
	panel.add_theme_stylebox_override("panel", style)
	var scroll := ScrollContainer.new()
	scroll.horizontal_scroll_mode = ScrollContainer.SCROLL_MODE_DISABLED
	scroll.follow_focus = true
	panel.add_child(scroll)
	var content := VBoxContainer.new()
	content.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	content.add_theme_constant_override("separation", 12)
	scroll.add_child(content)
	speaker = Label.new()
	speaker.add_theme_color_override("font_color", Color("69d9ff"))
	content.add_child(speaker)
	prompt = Label.new()
	prompt.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	content.add_child(prompt)
	buttons = VBoxContainer.new()
	buttons.add_theme_constant_override("separation", 10)
	content.add_child(buttons)
	close_button = Button.new()
	close_button.text = Localization.text("map.cancel")
	close_button.pressed.connect(hide)
	content.add_child(close_button)
	_apply_scale()
	hide()

func _layout_safe_area() -> void:
	var safe := MobileLayout.current_rect(get_viewport())
	_panel.position = safe.position + safe.size * Vector2(0.06, 0.10)
	_panel.size = safe.size * Vector2(0.88, 0.80)

func set_text_scale(value: float) -> void:
	_text_scale = clampf(value, 1.0, 1.20)
	_apply_scale()

func _density() -> float:
	return MobileLayout.units_per_dp(get_viewport()) if OS.has_feature("android") else 1.0

func _apply_scale() -> void:
	var d := _density()
	var s := _text_scale
	if speaker != null: speaker.add_theme_font_size_override("font_size", roundi(maxf(26.0, 20.0 * d) * s))
	if prompt != null: prompt.add_theme_font_size_override("font_size", roundi(maxf(24.0, 18.0 * d) * s))
	var btn_h := maxf(54.0, 48.0 * d)
	var btn_font := roundi(maxf(22.0, 17.0 * d) * s)
	if close_button != null:
		close_button.custom_minimum_size.y = btn_h
		close_button.add_theme_font_size_override("font_size", btn_font)
	if buttons != null:
		for child: Node in buttons.get_children():
			if child is Button:
				child.custom_minimum_size.y = btn_h
				child.add_theme_font_size_override("font_size", btn_font)

func start(character: String, pages: Array) -> void:
	if pages.is_empty(): return
	speaker.text = character
	if close_button != null: close_button.text = Localization.text("map.cancel")
	questions = pages
	_apply_scale()
	show()
	_show_question(questions[0])

func _show_question(question: Dictionary) -> void:
	prompt.text = str(question.text)
	for child: Node in buttons.get_children():
		buttons.remove_child(child)
		child.queue_free()
	first_answer = null
	var d := _density()
	var btn_h := maxf(56.0, 48.0 * d)
	var btn_font := roundi(maxf(22.0, 17.0 * d) * _text_scale)
	for answer: Dictionary in question.answers:
		var button := Button.new()
		button.text = str(answer.text)
		button.alignment = HORIZONTAL_ALIGNMENT_LEFT
		button.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
		button.custom_minimum_size.y = btn_h
		button.add_theme_font_size_override("font_size", btn_font)
		button.pressed.connect(_choose.bind(answer))
		buttons.add_child(button)
		if first_answer == null: first_answer = button
	if first_answer != null: first_answer.grab_focus()

func _choose(answer: Dictionary) -> void:
	var next := int(answer.next)
	if next == 0:
		hide()
		answered.emit(int(answer.id))
		return
	for question: Dictionary in questions:
		if int(question.id) == next:
			_show_question(question)
			return

func step_focus(direction: int) -> void:
	var all_buttons: Array[Button] = []
	for child: Node in buttons.get_children():
		if child is Button and not child.disabled:
			all_buttons.append(child)
	if close_button != null and not close_button.disabled:
		all_buttons.append(close_button)
	if all_buttons.is_empty(): return
	var idx := all_buttons.find(get_viewport().gui_get_focus_owner())
	all_buttons[wrapi(idx + direction, 0, all_buttons.size())].grab_focus()

func activate_answer() -> void:
	var focused := get_viewport().gui_get_focus_owner()
	if focused is Button and is_ancestor_of(focused):
		focused.pressed.emit()
