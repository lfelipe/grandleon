# SPDX-License-Identifier: MIT
# Run against a staged app with -- --catalog-test-url=http://127.0.0.1:PORT/catalog.json
extends SceneTree
var failed := false
var localization: Node

func _initialize() -> void:
	call_deferred("_run")

func check(value: bool, message: String) -> void:
	if not value:
		failed = true
		push_error(message)

func _find_button(node: Node, text: String) -> Button:
	for child: Node in node.get_children():
		if child is Button and child.text == text: return child
		var result := _find_button(child, text)
		if result != null: return result
	return null

func _campaign_button(node: Node, id: String, text: String) -> Button:
	for child: Node in node.get_children():
		if child is Button and child.text == text and child.get_meta("campaign_id", "") == id: return child
		var result := _campaign_button(child, id, text)
		if result != null: return result
	return null

func _idle(browser: Control) -> void:
	var deadline := Time.get_ticks_msec() + 20000
	while browser.busy and Time.get_ticks_msec() < deadline:
		await process_frame
	check(not browser.busy, "Catalogue request exceeded bounded test wait")

func _check_player_choice_focus(home: Control, launch: Button) -> void:
	launch.grab_focus()
	launch.pressed.emit()
	await process_frame
	check(root.gui_get_focus_owner() == home.player_one_button, "Player choice initially focuses the solo button")
	check(launch.get_focus_mode_with_override() == Control.FOCUS_NONE, "Player choice keeps the underlying launcher out of focus navigation")
	var down := InputEventAction.new()
	down.action = &"ui_down"
	down.pressed = true
	root.push_input(down, true)
	down.pressed = false
	root.push_input(down, true)
	check(root.gui_get_focus_owner() == home.player_two_button, "Down moves from one player to two players")
	var cancel := InputEventJoypadButton.new()
	cancel.button_index = JOY_BUTTON_B
	cancel.pressed = true
	root.push_input(cancel, true)
	check(not home.player_choice_overlay.visible and root.gui_get_focus_owner() == launch,
		"Cancelling restores focus to the launcher")

func _home_catalog_keys(home: Control) -> Array:
	var keys: Array = []
	for button: Button in home.games_list.find_children("*", "Button", true, false):
		var key: Array = button.get_meta("game_focus", [])
		if key.size() == 2 and key[0] == "catalog":
			keys.append(key[1])
	return keys

func _home_pager(home: Control, direction: int) -> Button:
	for button: Button in home.games_list.find_children("*", "Button", true, false):
		if button.get_meta("game_focus", []) == ["catalog_page", direction]:
			return button
	return null

func _browser_card_keys(browser: Control) -> Array:
	var keys: Array = []
	for card: Node in browser.rows.get_children():
		var actions := card.find_children("*", "Button", true, false)
		keys.append(actions[0].get_meta("catalog_action")[0])
	return keys

func _check_scrolling_focus(scroll: ScrollContainer, first: Control, action: StringName, label: String) -> void:
	scroll.scroll_vertical = 0
	first.grab_focus()
	await process_frame
	var input := InputEventAction.new()
	input.action = action
	for _step in 16:
		input.pressed = true
		root.push_input(input, true)
		input.pressed = false
		root.push_input(input, true)
		await process_frame
		var focused := root.gui_get_focus_owner()
		if focused == null or not scroll.is_ancestor_of(focused):
			break
		if not scroll.get_global_rect().encloses(focused.get_global_rect()):
			check(false, label + " moved focus offscreen")
			return
		if focused != first and scroll.scroll_vertical > 0:
			return
	check(false, label + " did not reach the next visible rows")

func _exercise_browser_page_draw(browser: Control) -> void:
	var expected = browser.catalog_entries.map(func(entry): return entry.key)
	browser.rows.get_child(0).find_children("*", "Button", true, false)[0].grab_focus()
	browser._show_page(1, true)
	check(_browser_card_keys(browser) == expected.slice(12, 15), "Page navigation makes the first three cards available immediately")
	var first: Button = browser.rows.get_child(0).find_children("*", "Button", true, false)[0]
	check(not first.disabled, "The first page batch has usable actions")
	browser._render_entries()
	check(_browser_card_keys(browser) == expected.slice(12, 15), "An unchanged snapshot leaves the pending page batches in place")
	first.grab_focus()
	for frame in 6:
		await process_frame
		await RenderingServer.frame_post_draw
	check(root.gui_get_focus_owner() == first, "Finishing a page keeps focus on its usable first card")
	browser._show_page(0, true)
	browser._show_page(2, true)
	for frame in 6:
		await process_frame
		await RenderingServer.frame_post_draw
	check(_browser_card_keys(browser) == expected.slice(24, 36), "A second page turn replaces all pending cards from the earlier page")
	browser._show_page(1, true)
	browser.hide()
	await process_frame
	await RenderingServer.frame_post_draw
	check(_browser_card_keys(browser) == expected.slice(12, 15), "A hidden Browser stops adding page cards")
	browser.show()
	await process_frame
	await RenderingServer.frame_post_draw
	check(_browser_card_keys(browser) == expected.slice(12, 24), "Reopening shows the complete page without stale or duplicate cards")
	await _check_scrolling_focus(browser.scroll, browser.rows.get_child(0).find_children("*", "Button", true, false)[0],
		&"ui_down", "Controller navigation through Browser cards")

func _exercise_home_pages(home: Control) -> void:
	var catalog: Node = home.catalog
	var bundled: Button = home.first_button
	check(bundled != null, "Home starts with a bundled game button")
	var installed: Array = catalog.entries_snapshot().filter(func(entry): return entry.installed)
	check(installed.size() == 2, "Both downloaded campaigns reach the shared Home snapshot")
	if installed.size() != 2:
		return
	for index in 24:
		var entry: Dictionary = installed[0].duplicate(true)
		entry.id = "home-fixture-%02d" % index
		entry.title = "Home fixture %02d" % index
		if not catalog._write_atomic(catalog._installed_pointer(entry), JSON.stringify(entry).to_utf8_buffer()):
			check(false, "Home pagination fixture writes an installation pointer")
			return
	await home.browser.refresh_catalog()
	check(home._catalog_games_dirty and not home.home_frame.visible, "Hidden Home defers rebuilding its game list")
	if DisplayServer.get_name() != "headless":
		await _exercise_browser_page_draw(home.browser)
	home.browser.close()
	check(home.first_button == bundled, "Applying downloads preserves the existing bundled button")
	var expected: Array = catalog.entries_snapshot().filter(func(entry): return entry.installed).map(func(entry): return entry.key)
	check(_home_catalog_keys(home) == expected.slice(0, 12), "Home initially renders the first page of downloads")
	if DisplayServer.get_name() != "headless":
		await _check_scrolling_focus(home.games_list.get_parent(), bundled, &"ui_focus_next", "Keyboard navigation through Home campaigns")
	var next := _home_pager(home, 1)
	check(next != null and not next.disabled, "Home offers the next downloaded page")
	if next == null:
		return
	next.grab_focus()
	next.pressed.emit()
	await process_frame
	check(_home_catalog_keys(home) == expected.slice(12, 24), "Home reaches the second page in order")
	check(home.first_button == bundled, "Paging replaces only downloaded buttons")
	check(root.gui_get_focus_owner() == _home_pager(home, 1), "Focus stays on Next between full pages")
	_home_pager(home, 1).pressed.emit()
	await process_frame
	check(_home_catalog_keys(home) == expected.slice(24), "The partial final Home page includes remaining downloads")
	check(root.gui_get_focus_owner() == _home_pager(home, -1), "Focus moves to Previous at the last page")
	_home_pager(home, -1).pressed.emit()
	await process_frame
	check(_home_catalog_keys(home) == expected.slice(12, 24), "Previous restores the adjacent downloads")
	var source := FileAccess.get_file_as_string("res://content/templates/starter_campaign.json")
	var project: Dictionary = home.library.create_project("Catalog focus fixture", source)
	check(project.ok, "A local authored project is available alongside downloads")
	if not project.ok:
		return
	home._refresh_games()
	await process_frame
	var project_button := _find_button(home.games_list, "Catalog focus fixture")
	check(project_button != null, "Home exposes the authored project")
	if project_button == null:
		return
	project_button.grab_focus()
	check(root.gui_get_focus_owner() == project_button, "The authored project starts focused")
	var extra: Dictionary = installed[0].duplicate(true)
	extra.id = "home-focus-fixture"
	extra.title = "Catalog focus download"
	if not catalog._write_atomic(catalog._installed_pointer(extra), JSON.stringify(extra).to_utf8_buffer()):
		check(false, "Home can publish new metadata while an authored project has focus")
		return
	catalog._entries_changed()
	await catalog.wait_for_entries()
	await process_frame
	check(is_instance_valid(project_button) and root.gui_get_focus_owner() == project_button,
		"Refreshing Home downloads preserves focus on the existing authored project")

func _run() -> void:
	localization = root.get_node("Localization")
	var url := ""
	for arg: String in OS.get_cmdline_user_args():
		if arg.begins_with("--catalog-test-url="): url = arg.trim_prefix("--catalog-test-url=")
	if url.is_empty():
		push_error("An explicit local catalogue URL is required")
		quit(2)
		return
	var catalog = load("res://scripts/campaign_catalog.gd").new("user://catalog-ui-test-" + str(Time.get_ticks_usec()), "")
	var home = load(get_script().resource_path.get_base_dir().path_join("campaign_browser_home.gd")).new()
	home.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	home.catalog = catalog
	root.add_child(home)
	await process_frame
	await _idle(home.browser)
	check(home.browse_button != null, "Hub must expose Browse campaigns")
	home.browse_button.pressed.emit()
	await _idle(home.browser)
	home.browser.source_input.text = "http://example.com/unsafe.json"
	_find_button(home.browser, localization.text("catalog.add")).pressed.emit()
	check(home.browser.status.text == localization.text("catalog.error.invalid_url"), "Invalid source must have a human error")
	home.browser.source_input.text = url
	_find_button(home.browser, localization.text("catalog.add")).pressed.emit()
	await _idle(home.browser)
	var details: String = home.browser._entry_details({"playerMode": "choice", "languages": ["en", "es", "pt-BR"]})
	check(details.contains(localization.text("catalog.mode.choice")) and details.contains("EN, ES, PT-BR"), "Cards must show player choice and readable language codes")
	check(home.browser._entry_details({"playerMode": "two", "languages": ["es"]}).contains(localization.text("catalog.mode.two")), "Fixed two-player cards must identify their mode")
	check(home.browser._source_name({"source_url": "https://raw.githubusercontent.com/alice/campaigns/main/catalog.json"}).contains("alice/campaigns"), "Source fallback must identify repository owner")
	check(home.browser._source_name({"source_url": "https://example.org/catalog.json", "source_title": "My campaigns"}).contains("My campaigns"), "Cards must preserve human catalogue title")
	var unavailable := 0
	for entry: Dictionary in catalog.entries():
		if not entry.available: unavailable += 1
	check(unavailable == 1, "Unsupported custom artwork must stay unavailable")
	check(catalog.entries().size() == 3, "Visible Add catalogue button must refresh actual HTTP metadata")
	var download := _campaign_button(home.browser, "steel", localization.text("catalog.download"))
	check(download != null and not download.disabled, "Compatible native campaign must offer download")
	if download != null:
		check(download.mouse_filter == Control.MOUSE_FILTER_PASS
			and home.browser.rows.get_child(0).mouse_filter == Control.MOUSE_FILTER_PASS,
			"Card and download button must pass touch drags to the scroll container")
		download.pressed.emit()
		await _idle(home.browser)
	for arg: String in OS.get_cmdline_user_args():
		if arg.begins_with("--catalog-test-capture="):
			await RenderingServer.frame_post_draw
			root.get_texture().get_image().save_png(arg.trim_prefix("--catalog-test-capture="))
	var play := _find_button(home.browser, localization.text("catalog.play"))
	var unavailable_download := _campaign_button(home.browser, "custom", localization.text("catalog.download"))
	check(unavailable_download != null and unavailable_download.disabled, "Unsupported custom artwork must disable Download")
	check(play != null, "Verified native package must offer Play")
	if play != null:
		check(play.mouse_filter == Control.MOUSE_FILTER_PASS, "Play button must pass touch drags to the scroll container")
		await _check_player_choice_focus(home, play)
		play.pressed.emit()
	check(home.player_choice_overlay.visible, "Downloaded campaign must reuse real player choice")
	check(not home.pending_save_scope.is_empty(), "Downloaded launch must isolate its saves")
	var offline = load("res://scripts/campaign_catalog.gd").new(catalog.storage_root, "")
	root.add_child(offline)
	check(offline.sources().size() == 1, "Added sources must persist")
	var installed := false
	for entry: Dictionary in offline.entries():
		if entry.installed:
			installed = bool(offline.read_launch(entry).get("ok", false))
	check(installed, "Cached campaign must launch without a refresh or network")
	offline.queue_free()
	var scope: String = home.pending_save_scope
	home._choose_players(1)
	check(home.observed_launch.players == 1 and home.observed_launch.save_scope == scope, "Player choice must stage selected count and source scope")
	var two_download := _campaign_button(home.browser, "fixed-two", localization.text("catalog.download"))
	check(two_download != null and not two_download.disabled, "Fixed two-player campaign must offer download")
	var installed_play := _campaign_button(home.browser, "steel", localization.text("catalog.play"))
	if installed_play != null and two_download != null:
		installed_play.grab_focus()
		home.browser.refresh_button.pressed.emit()
		check(two_download.disabled and not installed_play.disabled, "Refresh disables downloads and keeps cached Play available")
		await _idle(home.browser)
		check(_campaign_button(home.browser, "fixed-two", localization.text("catalog.download")) == two_download and not two_download.disabled,
			"Unchanged refresh retains the Download button and restores its availability")
		check(_campaign_button(home.browser, "steel", localization.text("catalog.play")) == installed_play and root.gui_get_focus_owner() == installed_play,
			"Unchanged refresh retains the focused Play button")
	if two_download != null: two_download.pressed.emit()
	await _idle(home.browser)
	check(_campaign_button(home.browser, "steel", localization.text("catalog.play")) == installed_play,
		"Installing another campaign keeps the existing Play button")
	check(installed_play != null and is_instance_valid(installed_play) and root.gui_get_focus_owner() == installed_play,
		"Installing another campaign keeps focus on the unchanged card")
	var two_play := _campaign_button(home.browser, "fixed-two", localization.text("catalog.play"))
	check(two_play != null, "Actual authored two-player package must verify and install")
	if two_play != null: two_play.pressed.emit()
	check(home.player_choice_overlay.visible and not home.player_one_button.visible and home.player_two_button.visible, "Fixed two-player campaign offers co-op controls without a 1p option")
	home.player_two_button.pressed.emit()
	check(not home.player_choice_overlay.visible and home.observed_launch.players == 2, "Local co-op starts the fixed two-player campaign with two players")
	await _exercise_home_pages(home)
	if home.first_button != null:
		await _check_player_choice_focus(home, home.first_button)
	var context = root.get_node("LaunchContext")
	context.stage_package(PackedByteArray([1]), "test", false, 1, "", "", "es", scope)
	var staged: Dictionary = context.take_package()
	check(staged.save_scope == scope and staged.language == "es", "LaunchContext must preserve optional scope and language")
	context.stage_package(PackedByteArray([1]), "test")
	check(context.take_package().save_scope.is_empty(), "Existing launches must keep unscoped saves")
	var main_script = load("res://scripts/main.gd")
	var save_root := ProjectSettings.globalize_path("user://campaigns")
	check(main_script._scoped_campaign_save_root(save_root, scope).begins_with(save_root + "/downloaded/"), "Downloaded saves must stay under campaign root")
	check(main_script._scoped_campaign_save_root(save_root, "") == save_root, "Built-in save root must stay unchanged")
	check(not main_script._scoped_campaign_save_root(save_root, "../../escape").contains(".."), "Scope must never escape save root")
	var player_only = load("res://scripts/home_menu.gd").new()
	player_only.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	player_only.creator_enabled = false
	root.add_child(player_only)
	check(player_only.browser == null and player_only.catalog == null, "Standalone player must not browse or refresh catalogues")
	player_only.queue_free()
	home.queue_free()
	var leaving_home = load("res://scripts/home_menu.gd").new()
	var leaving_catalog = load("res://scripts/campaign_catalog.gd").new("user://catalog-leaving-home-" + str(Time.get_ticks_usec()), url)
	leaving_home.catalog = leaving_catalog
	root.add_child(leaving_home)
	var browser_status: String = leaving_home.browser.status.text
	root.remove_child(leaving_home)
	await process_frame
	check(leaving_home.browser.status.text == browser_status and leaving_catalog.sources()[0].reason.is_empty(),
		"Leaving Home before its deferred refresh must not query the catalogue")
	leaving_home.free()
	await process_frame
	await process_frame
	print("campaign browser real HTTP + GUI + native package integration: ", "FAIL" if failed else "PASS")
	root.get_node("PCAudio").request_quit(2 if failed else 0)
