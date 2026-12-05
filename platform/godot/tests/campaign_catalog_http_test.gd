# SPDX-License-Identifier: MIT
extends "native_campaign_play.gd"
const Catalog = preload("res://scripts/campaign_catalog.gd")

class CountingCatalog extends Catalog:
	var installation_reads := 0
	var delay_reads := false
	var validated_entries := 0
	var delay_validation := false

	func _read_json(path: String) -> Variant:
		if path.get_base_dir().get_file() == "installed":
			installation_reads += 1
			if delay_reads:
				OS.delay_usec(1000)
		return super._read_json(path)

	func _validate_source_entry(value: Variant, url: String, source_key: String) -> Dictionary:
		validated_entries += 1
		if delay_validation:
			OS.delay_usec(1000)
		return super._validate_source_entry(value, url, source_key)

class OfflineCatalog extends Node:
	signal entries_ready(entries: Array)
	signal progress(downloaded: int, total: int)
	var listings: Array = []
	var reads := 0

	func entries_snapshot() -> Array:
		reads += 1
		return listings

	func request_entries() -> void:
		pass

	func player_version() -> String:
		return "0.6.0"

	func read_launch(entry: Dictionary) -> Dictionary:
		return {"ok": true, "key": entry.key}

var library: Node
var base := ""
var work := ""
var checks := 0
var busy_refused := false
var progress_events := 0

func _init() -> void:
	call_deferred("_run")

func expect(condition: bool, message: String) -> bool:
	checks += 1
	if not condition:
		push_error("catalog integration: " + message)
		quit(1)
		assert(condition, message)
	return condition

func control(mode: String, extra := {}) -> void:
	var file := FileAccess.open(work.path_join("control.json"), FileAccess.WRITE)
	extra["mode"] = mode
	file.store_string(JSON.stringify(extra))
	file.close()

func first(id := "steel-and-cedar", source := "/a/catalog.json") -> Dictionary:
	for entry: Dictionary in library.entries():
		if entry.id == id and entry.source_url == base + source:
			return entry
	return {}

func _attempt_parallel() -> void:
	busy_refused = (await library.refresh()).get("error") == "busy" and library.add_source(base + "/busy/catalog.json").get("error") == "busy"

func _campaign_button(browser: Control, campaign_id: String, text: String) -> Button:
	for button: Button in browser.find_children("*", "Button", true, false):
		if button.text == text and button.get_meta("campaign_id", "") == campaign_id:
			return button
	return null

func _wait_for_browser(browser: Control) -> void:
	var deadline := Time.get_ticks_msec() + 5000
	while browser.busy and Time.get_ticks_msec() < deadline:
		await process_frame
	expect(not browser.busy, "browser finished its real HTTP request")

func _exercise_large_offline_browser() -> void:
	var model := OfflineCatalog.new()
	root.add_child(model)
	for index in 131:
		var shared := index < 2
		var origin := "North Road" if index % 2 == 0 else "South Road"
		model.listings.append({
			"id": "shared" if shared else "campaign-%d" % index,
			"key": "%s:%d" % [origin, index],
			"source_title": origin, "source_url": "https://example.org/catalog.json",
			"title": "Shared Debut" if shared else "Campaign %d" % index,
			"author": "Avery", "playerMode": "one", "languages": ["en"],
			"available": index != 2, "installed": shared,
			"reason": "incompatible_player" if index == 2 else "",
			"minimumPlayerVersion": "1.2.3", "package": {"sizeBytes": 2048},
		})
	var browser = load("res://scripts/campaign_browser.gd").new()
	browser.configure(model)
	root.add_child(browser)
	expect(browser.rows.get_child_count() == 12 and model.reads == 1, "large cached catalogue renders one page")
	var labels: Array[Node] = browser.rows.find_children("*", "Label", true, false)
	expect(labels.any(func(label): return label.text.contains("2.00 KiB")), "validated download size is visible before installation")
	expect(labels.any(func(label): return label.text.contains("1.2.3") and label.text.contains("0.6.0")),
		"an incompatible entry shows the required and installed player versions")
	browser._show_page(10)
	expect(browser.rows.get_child_count() == 11 and model.reads == 1, "last page reads the cached snapshot")
	browser.search_input.text = "Shared Debut"
	browser.search_input.text_changed.emit(browser.search_input.text)
	expect(browser.page == 0 and browser.rows.get_child_count() == 2, "search resets pages and matches both sources")
	var launched: Array = []
	browser.launch_requested.connect(func(info): launched.append(info.key))
	var choices: Array[Node] = browser.rows.find_children("*", "Button", true, false)
	for button: Button in choices: button.pressed.emit()
	expect(launched == ["North Road:0", "South Road:1"], "same campaign ID launches the selected source")
	browser.search_input.text = "unknown author"
	browser.search_input.text_changed.emit(browser.search_input.text)
	expect(browser.rows.get_child(0).text == root.get_node("Localization").text("catalog.no_matches"), "no matches has a distinct message")
	browser.search_input.text = ""
	browser.installed_only.button_pressed = true
	expect(browser.rows.get_child_count() == 2 and model.reads == 1, "installed filter works offline without rereading files")
	browser.queue_free()
	model.queue_free()

func _exercise_shared_scan(entry: Dictionary) -> void:
	var model := CountingCatalog.new(work.path_join("shared-scan"), entry.source_url)
	root.add_child(model)
	var folder := model._source_dir(entry.source_key).path_join("installed")
	var original: Dictionary = library.installed_entry(entry)
	var blob := model._source_dir(entry.source_key).path_join("packages").path_join(entry.package.sha256 + ".gpk")
	expect(model._write_atomic(blob, FileAccess.get_file_as_bytes(original.path)), "shared scan package written")
	for index in 40:
		var record := entry.duplicate(true)
		record.id = "fixture-%02d" % index
		if not model._write_atomic(model._installed_pointer(record), JSON.stringify(record).to_utf8_buffer()):
			expect(false, "shared scan fixture pointer written")
			return
	var published: Array = []
	model.entries_ready.connect(func(entries: Array): published.append(entries))
	var browser = load("res://scripts/campaign_browser.gd").new()
	browser.configure(model)
	root.add_child(browser)
	await model.wait_for_entries()
	expect(model.installation_reads == 40 and published.size() == 1, "two listeners share one read per installation")
	expect(published[0] == browser.catalog_entries and published[0].is_read_only(), "listeners receive the same complete list")
	model.installation_reads = 0
	model.delay_reads = true
	model._entries_changed()
	while model.installation_reads == 0:
		await process_frame
	expect(model.installation_reads < 40 and published.size() == 1 and browser.catalog_entries.size() == 40,
		"a partial scan keeps the previous complete list visible")
	var removed := DirAccess.get_files_at(folder)[0]
	expect(DirAccess.remove_absolute(folder.path_join(removed)) == OK, "test edits an already scanned pointer")
	var stale_entry: Dictionary = published[0].filter(func(row): return model._installed_pointer(row).get_file() == removed)[0]
	expect(stale_entry.installed and model.read_launch(stale_entry).error == "not_installed", "launch rereads a stale listing and requests a fresh scan")
	model.delay_reads = false
	await model.wait_for_entries()
	expect(published.size() == 2 and published[1].size() == 39, "superseded partial results never publish")
	expect(browser.catalog_entries == model.entries(), "replacement results match the fresh synchronous listing")
	model._entries_changed()
	root.remove_child(browser)
	browser.queue_free()
	root.remove_child(model)
	model.queue_free()
	await process_frame
	expect(published.size() == 2, "leaving the tree cancels pending results")

func _exercise_cold_catalog(entry: Dictionary) -> void:
	var model := CountingCatalog.new(work.path_join("cold-catalog"), entry.source_url)
	root.add_child(model)
	var records: Array[Dictionary] = []
	for index in Catalog.ENTRY_LIMIT:
		var record := entry.duplicate(true)
		record.id = "cold-%03d" % index
		records.append(record)
	var cache := model._source_dir(entry.source_key).path_join("catalog.json")
	var document := {"format": "grandleon-campaign-catalog", "formatVersion": 1,
		"id": "cold-fixture", "title": "Cold fixture", "campaigns": records}
	expect(model._write_atomic(cache, JSON.stringify(document).to_utf8_buffer()), "cold catalog written")
	model.delay_validation = true
	var published: Array = []
	model.entries_ready.connect(func(entries: Array): published.append(entries))
	model.request_entries()
	while model.validated_entries == 0:
		await process_frame
	expect(model.validated_entries < records.size() and model.entries_snapshot().is_empty() and published.is_empty(),
		"cold validation yields without publishing part of a source")
	await model.wait_for_entries()
	expect(model.validated_entries == records.size() and published.size() == 1,
		"cold validation publishes once after checking every entry")
	expect(published[0].size() == records.size() and published[0] == model.entries(),
		"the incremental catalog matches a synchronous listing")

	var detached := CountingCatalog.new(model.storage_root, entry.source_url)
	root.add_child(detached)
	detached.delay_validation = true
	detached.request_entries()
	while detached.validated_entries == 0:
		await process_frame
	root.remove_child(detached)
	await process_frame
	expect(detached.entries_snapshot().is_empty() and detached._catalog_loads.is_empty(),
		"removing the catalog drops its unfinished cached validation")
	detached.queue_free()
	model.queue_free()

func _run() -> void:
	root.get_node("Localization").select_language("en", false)
	base = OS.get_environment("GRANDLEON_CATALOG_TEST_URL")
	work = OS.get_environment("GRANDLEON_CATALOG_TEST_WORK")
	expect(not base.is_empty() and not work.is_empty(), "real HTTP fixture configured")
	_exercise_large_offline_browser()
	var capped := Catalog.new(work.path_join("source-limit"), "")
	for index in Catalog.SOURCE_LIMIT:
		expect(capped.add_source(base + "/limit/%d/catalog.json" % index).ok, "source admitted below the cap")
	expect(capped.add_source(base + "/limit/0/catalog.json").ok, "already registered URL remains accepted at cap")
	expect(capped.add_source(base + "/limit/overflow/catalog.json").error == "source_limit", "source cap has a distinct error")
	capped.free()
	control("valid")
	library = CountingCatalog.new(work.path_join("cache"), base + "/a/catalog.json")
	root.add_child(library)
	var oversized_path := work.path_join("oversized-cache.json")
	var oversized := FileAccess.open(oversized_path, FileAccess.WRITE)
	oversized.store_string("{}".rpad(Catalog.CATALOG_LIMIT + 1))
	oversized.close()
	expect(library._read_json(oversized_path) == null, "oversized local catalog cache is refused")
	for url in ["file:///tmp/catalog.json", "http://example.com/catalog.json", "https://user:pass@example.com/catalog.json", "https://127.0.0.1/catalog.json", "https://10.1.2.3/catalog.json", "https://example.com\\evil"]:
		expect(not library.add_source(url).ok, "unsafe URL refused: " + url)
	expect(library.add_source(base + "/b/catalog.json").ok, "second actual HTTP source added")
	control("slow")
	call_deferred("_attempt_parallel")
	expect((await library.refresh()).ok, "real HTTP catalogs refresh")
	expect(busy_refused, "overlapping network requests refuse busy without dangling timers")
	library.progress.connect(func(_downloaded, _total): progress_events += 1)
	control("valid")
	expect(library.entries().size() == 2, "same id from two sources remains separate")
	var one := first()
	expect(one.available and not one.installed, "compatible builtin listing offered")
	expect(one.source_title == "HTTP fixture", "validated catalog title decorates entries")
	expect((await library.install(one)).ok, "real redirected package download installs")
	library.installation_reads = 0
	var installed_once: Array = library.entries()
	expect(installed_once.any(func(entry): return entry.id == one.id and entry.installed),
		"the installed entry still appears in the listing")
	expect(library.installation_reads == 1, "a refresh reads each saved installation pointer once")
	await _exercise_shared_scan(one)
	await _exercise_cold_catalog(one)
	var launch: Dictionary = library.read_launch(one)
	expect(progress_events > 0, "real request emits progress")
	expect(launch.ok and launch.campaign == "steel_and_cedar" and launch.package.size() == int(one.package.sizeBytes), "native inspected actual Steel and Cedar package launches")
	var initial_hash: String = launch.package.hex_encode().sha256_text()
	control("relative_redirect")
	var redirected := Catalog.new(work.path_join("redirected-cache"), base + "/a/catalog.json")
	root.add_child(redirected)
	expect((await redirected.refresh()).ok, "sibling and parent redirects resolve for a real catalog")
	var redirected_entry: Dictionary = redirected.entries().front()
	expect((await redirected.install(redirected_entry)).ok, "sibling, parent and query redirects resolve for a real package")
	expect(redirected.read_launch(redirected_entry).package == launch.package, "relative redirects preserve the verified package bytes")
	redirected.queue_free()
	control("valid")
	var save_scope: String = launch.save_scope
	var original_session = ClassDB.instantiate("GrandleonSession")
	expect(original_session.start_package(launch.package, launch.campaign, 1, work.path_join("saves").path_join(save_scope), "en"), "original campaign starts in its actual save namespace")
	var played: Dictionary = await _play_to_checkpoint(original_session)
	expect(played.get("ok", false), "original campaign reaches a real first-battle victory")
	var checkpoint: PackedByteArray = original_session.campaign_checkpoint_bytes()
	expect(not checkpoint.is_empty(), "native campaign writes a real checkpoint")
	original_session.stop()
	var other := first("steel-and-cedar", "/b/catalog.json")
	expect((await library.install(other)).ok, "second source installs same id independently")
	expect(library.read_launch(other).save_scope != save_scope, "source-specific save isolation")
	var local_path: String = library.installed_entry(one).path
	# A presentation-only update retains the authored save revision. Compile
	# normally rather than mutating a loaded runtime or patching package bytes.
	var source := FileAccess.get_file_as_string("res://fixtures/source.json")
	var compiler = ClassDB.instantiate("GrandleonProjectCompiler")
	var original_compiled: Dictionary = compiler.compile_source_json(source)
	expect(original_compiled.get("ok", false) and original_compiled.package == launch.package, "served package exactly matches the actual authored source fixture")
	var current_revision: String = str(JSON.parse_string(source).contentRevision)
	source = source.replace('"title": "Steel and Cedar"', '"title": "Steel and Cedar Updated"')
	var compiled: Dictionary = compiler.compile_source_json(source)
	expect(compiled.get("ok", false), "normal compiler produces updated campaign fixture: " + str(compiled.get("diagnostics", [])))
	for policy in ["one", "two"]:
		var policy_source := source.replace('"playerMode": "choice"', '"playerMode": "' + policy + '"')
		var policy_compiled: Dictionary = compiler.compile_source_json(policy_source)
		expect(policy_compiled.ok, "normal compiler accepts canonical policy " + policy)
		var policy_bytes: PackedByteArray = policy_compiled.package
		var policy_file := FileAccess.open(work.path_join(policy + ".gpk"), FileAccess.WRITE)
		policy_file.store_buffer(policy_bytes)
		policy_file.close()
		var policy_hash := HashingContext.new()
		policy_hash.start(HashingContext.HASH_SHA256)
		policy_hash.update(policy_bytes)
		control(policy, {"sha": policy_hash.finish().hex_encode(), "size": policy_bytes.size()})
		expect((await library.refresh()).ok, "canonical policy listing accepted " + policy)
		var policy_entry := first("con" if policy == "one" else "aux")
		expect((await library.install(policy_entry)).ok, "canonical policy package installed " + policy)
		expect(library.read_launch(policy_entry).get("playerMode") == policy, "native policy agrees with catalog " + policy)
		expect(library.installed_entry(policy_entry).path.get_file().ends_with(".gpk"), "Windows reserved id uses safe hashed path " + policy)
	var update: PackedByteArray = compiled.package
	var file := FileAccess.open(work.path_join("updated.gpk"), FileAccess.WRITE)
	file.store_buffer(update)
	file.close()
	var hash := HashingContext.new()
	hash.start(HashingContext.HASH_SHA256)
	hash.update(update)
	var update_info := {"sha": hash.finish().hex_encode(), "size": update.size()}
	control("update", update_info)
	expect((await library.refresh()).ok, "updated catalog refreshed")
	one = first()
	expect(one.update_available and one.installed_version == "0.5.0", "available update keeps installed version pinned")
	var version_browser = load("res://scripts/campaign_browser.gd").new()
	version_browser.configure(library)
	root.add_child(version_browser)
	await library.wait_for_entries()
	var localization := root.get_node("Localization")
	var installed_label: String = localization.text("catalog.installed_version", {"version": one.installed_version})
	var offered_label: String = localization.text("catalog.credit", {"author": one.author, "version": one.version})
	var labels: Array[Node] = version_browser.find_children("*", "Label", true, false)
	expect(labels.any(func(label): return label.text == installed_label) and
		labels.any(func(label): return label.text == offered_label), "update cards display both installed and offered versions")
	version_browser.queue_free()
	expect(library.read_launch(one).package.hex_encode().sha256_text() == initial_hash, "refresh never replaces installed artifact")
	for mode in ["checksum", "size", "corrupt", "missing_campaign", "missing_language", "body_oversized", "unsafe_redirect", "redirect_loop"]:
		control(mode)
		expect((await library.refresh()).ok, "failure fixture metadata valid: " + mode)
		var refused: Dictionary = await library.install(first())
		expect(not refused.ok, "bad install refused: " + mode)
		var expected_errors := {"checksum": "checksum_mismatch", "size": "size_mismatch", "corrupt": "invalid_package", "missing_campaign": "invalid_package", "missing_language": "invalid_package", "body_oversized": "network_error", "unsafe_redirect": "invalid_url", "redirect_loop": "network_error"}
		expect(refused.error == expected_errors[mode], "specific install failure reason: " + mode)
		expect(library.read_launch(one).package.hex_encode().sha256_text() == initial_hash, "failed install retains exact artifact: " + mode)
		expect(FileAccess.file_exists(local_path), "previous blob retained: " + mode)
	for mode in ["incompatible", "external"]:
		control(mode)
		expect((await library.refresh()).ok, "unsupported listing still readable: " + mode)
		var unavailable := first()
		expect(not unavailable.available, "unsupported entry disabled: " + mode)
		expect((await library.install(unavailable)).error == ("incompatible_player" if mode == "incompatible" else "unsupported_assets"), "actionable compatibility reason: " + mode)
		expect(library.read_launch(unavailable).ok, "installed compatible version stays playable")
	control("valid")
	await library.refresh()
	for mode in ["traversal", "duplicate", "late_duplicate", "oversized", "invalid_json", "catalog_too_large", "malformed_assets", "invalid_version", "boolean_format_version", "unsafe_catalog_redirect", "down"]:
		control(mode)
		var refreshed: Dictionary = await library.refresh()
		expect(not refreshed.sources[0].ok, "invalid response rejected: " + mode)
		expect(first().version == "0.5.0" and library.read_launch(first()).ok, "valid cached listing/install retained: " + mode)
	control("update", update_info)
	await library.refresh()
	one = first()
	var pointer_temporary := local_path.get_base_dir().get_base_dir().path_join("installed/entry-" + one.id.sha256_text() + ".json.part")
	DirAccess.make_dir_recursive_absolute(pointer_temporary)
	expect((await library.install(one)).get("error") == "storage_error", "installation pointer write failure reported")
	expect(library.read_launch(one).package.hex_encode().sha256_text() == initial_hash, "pointer write failure retains previous package")
	DirAccess.remove_absolute(pointer_temporary)
	expect((await library.install(one)).ok, "valid update installs atomically")
	var updated_launch: Dictionary = library.read_launch(one)
	expect(updated_launch.ok and updated_launch.save_scope == save_scope, "update preserves version-independent saves")
	expect(updated_launch.package == update and library.installed_entry(one).version == "0.5.1", "exact updated artifact selected")
	control("valid")
	expect((await library.refresh()).ok and not first().update_available, "older catalogue version is not offered as an update")
	var compatible_session = ClassDB.instantiate("GrandleonSession")
	expect(compatible_session.start_package(updated_launch.package, one.campaign, 1, work.path_join("saves").path_join(save_scope), "en"), "compatible updated package starts")
	expect(compatible_session.restore_campaign_checkpoint(checkpoint), "real previous checkpoint restores into compatible updated package")
	compatible_session.stop()
	var revision_parts := current_revision.split(".")
	var breaking_revision := "%s.%d.0" % [revision_parts[0], int(revision_parts[1]) + 1]
	var breaking: Dictionary = compiler.compile_source_json(source.replace('"contentRevision": "%s"' % current_revision, '"contentRevision": "%s"' % breaking_revision))
	expect(breaking.ok, "normal compiler produces an incompatible-revision fixture")
	file = FileAccess.open(work.path_join("updated.gpk"), FileAccess.WRITE)
	file.store_buffer(breaking.package)
	file.close()
	hash = HashingContext.new()
	hash.start(HashingContext.HASH_SHA256)
	hash.update(breaking.package)
	var breaking_update := {"sha": hash.finish().hex_encode(), "size": breaking.package.size(), "version": "0.5.2"}
	control("update", breaking_update)
	expect((await library.refresh()).ok, "incompatible update listing refreshed")
	one = first()
	var browser = load("res://scripts/campaign_browser.gd").new()
	browser.configure(library)
	root.add_child(browser)
	await library.wait_for_entries()
	var update_button_found := false
	for button in browser.find_children("*", "Button", true, false):
		if button.text == "Update" and button.get_meta("campaign_id", "") == one.id:
			update_button_found = true
	expect(update_button_found, "newer incompatible release has a real Update button")
	await browser._install(one)
	var dialog: ConfirmationDialog
	for child in browser.get_children():
		if child is ConfirmationDialog: dialog = child
	expect(dialog != null and dialog.visible and dialog.dialog_text.contains("cannot use your current saves"), "real browser shows incompatible-save choice before installation")
	expect(library.read_launch(one).package == update and library.read_launch(one).save_scope == save_scope, "declining update retains exact playable package and progress namespace")
	dialog.get_cancel_button().pressed.emit()
	await process_frame
	expect(library.read_launch(one).package == update, "Keep installed version leaves current package playable")
	root.size = Vector2i(390, 780)
	root.get_node("Localization").select_language("pt-BR", false)
	await process_frame
	await browser._install(one)
	for child in browser.get_children():
		if child is ConfirmationDialog: dialog = child
	expect(dialog.visible, "incompatible update still requires choice after cancellation")
	expect(dialog.dialog_text.contains("não pode usar"), "Brazilian Portuguese update guidance includes accents")
	expect(dialog.size.x <= root.size.x, "update choice fits a portrait phone viewport")
	dialog.get_ok_button().pressed.emit()
	await _wait_for_browser(browser)
	expect(library.read_launch(one).package == breaking.package, "real confirmation button installs the verified incompatible update")
	browser.queue_free()
	await process_frame
	updated_launch = library.read_launch(one)
	expect(updated_launch.save_scope != save_scope, "incompatible update uses a different save namespace")
	expect(original_session.campaign_checkpoint_bytes() == checkpoint, "updating preserves actual previous checkpoint bytes")
	var fresh_session = ClassDB.instantiate("GrandleonSession")
	expect(fresh_session.start_package(updated_launch.package, one.campaign, 1, work.path_join("saves").path_join(updated_launch.save_scope), "en"), "new revision starts in its fresh namespace")
	expect(not fresh_session.restore_campaign_checkpoint(checkpoint), "native runtime confirms old checkpoint is incompatible")
	fresh_session.stop()
	update = breaking.package
	control("down")
	library.queue_free()
	await process_frame
	library = Catalog.new(work.path_join("cache"), base + "/a/catalog.json")
	root.add_child(library)
	expect(library.entries().size() == 4 and first().installed, "new process library loads offline metadata and removed installed listings")
	expect(library.sources().size() == 2, "added sources persisted")
	expect(library.read_launch(first()).package == update, "offline launch uses validated cached package")
	expect(first().source_title == "HTTP fixture" and library.installed_entry(first()).source_title == "HTTP fixture", "source title persists for offline and installed metadata")
	expect(not (await library.refresh()).ok and library.read_launch(first()).ok, "failed refresh leaves offline launch intact")
	root.get_node("Localization").select_language("en", false)
	browser = load("res://scripts/campaign_browser.gd").new()
	browser.configure(library)
	root.add_child(browser)
	await library.wait_for_entries()
	var offline_launches: Array[Dictionary] = []
	browser.launch_requested.connect(func(ready: Dictionary): offline_launches.append(ready))
	control("slow")
	browser.open()
	var play := _campaign_button(browser, first().id, "Play")
	expect(browser.busy and play != null and not play.disabled, "an installed campaign is playable while the repository is slow")
	play.pressed.emit()
	expect(offline_launches.size() == 1 and offline_launches[0].package == update, "Play launches the offline artifact during refresh")
	browser.back_button.pressed.emit()
	expect(not browser.visible and browser.busy, "Back leaves the browser while its refresh continues")
	await _wait_for_browser(browser)
	control("update", breaking_update)
	await library.refresh()
	await library.wait_for_entries()
	one = first()
	var broken_path: String = library.installed_entry(one).path
	var corrupt: PackedByteArray = update.duplicate()
	corrupt[0] ^= 255
	file = FileAccess.open(broken_path, FileAccess.WRITE)
	file.store_buffer(corrupt)
	file.close()
	browser.show()
	play = _campaign_button(browser, one.id, "Play")
	play.pressed.emit()
	expect(offline_launches.size() == 1, "same-length damaged bytes cannot launch")
	await library.wait_for_entries()
	var repair := _campaign_button(browser, one.id, "Download again")
	expect(repair != null and not repair.disabled, "checksum failure exposes a repair action for the installed version")
	repair.pressed.emit()
	await _wait_for_browser(browser)
	expect(library.read_launch(one).save_scope == updated_launch.save_scope, "redownloading the same revision keeps its newer save namespace")
	var pointer_path := broken_path.get_base_dir().get_base_dir().path_join("installed/entry-" + one.id.sha256_text() + ".json")
	var legacy_pointer: Dictionary = JSON.parse_string(FileAccess.get_file_as_string(pointer_path))
	legacy_pointer.erase("_save_identity")
	legacy_pointer.languages = ["de"]
	file = FileAccess.open(pointer_path, FileAccess.WRITE)
	file.store_string(JSON.stringify(legacy_pointer))
	file.close()
	expect(library.read_launch(one).get("languages") == updated_launch.languages, "previously installed packages report their actual languages even with stale listing metadata")
	expect(DirAccess.remove_absolute(broken_path) == OK, "fixture removes the installed artifact while retaining its legacy pointer")
	await browser.refresh_catalog()
	repair = _campaign_button(browser, one.id, "Download again")
	expect(repair != null and not repair.disabled, "a missing artifact also offers to download the installed version again")
	repair.pressed.emit()
	await _wait_for_browser(browser)
	var repaired: Dictionary = library.read_launch(one)
	expect(repaired.ok and repaired.package == update and repaired.save_scope == updated_launch.save_scope, "repair also preserves save namespaces recorded by older players")
	browser.queue_free()
	await _verify_shared_package_updates(compiler)
	print("CAMPAIGN_CATALOG_HTTP_PASS checks=%d real_http=true native_inspection=true offline=true atomic_update=true" % checks)
	compiler = null
	library.queue_free()
	await process_frame
	quit()

func _verify_shared_package_updates(compiler: Object) -> void:
	var compiled: Dictionary = compiler.compile_source_json(FileAccess.get_file_as_string("res://fixtures/multiple-campaigns.json"))
	expect(compiled.ok, "multi-campaign fixture compiles")
	var bytes: PackedByteArray = compiled.package
	var file := FileAccess.open(work.path_join("multiple.gpk"), FileAccess.WRITE)
	file.store_buffer(bytes)
	file.close()
	var metadata := {
		"sha": FileAccess.get_sha256(work.path_join("multiple.gpk")),
		"size": bytes.size(), "campaign": "demo_campaign", "playerMode": "one",
		"languages": ["en"], "title": "Demo Campaign", "version": "1.0.0",
	}
	control("same_package", metadata)
	expect((await library.refresh()).ok and (await library.install(first("shared-package"))).ok, "first campaign from shared package installs")
	var first_launch: Dictionary = library.read_launch(first("shared-package"))
	expect(first_launch.campaign == "demo_campaign", "first listing launches its campaign")
	metadata.merge({"version": "1.0.1", "title": "Demo Campaign Revised"}, true)
	control("same_package", metadata)
	expect((await library.refresh()).ok and first("shared-package").update_available, "a newer listing with identical bytes offers an update")
	var browser = load("res://scripts/campaign_browser.gd").new()
	browser.configure(library)
	root.add_child(browser)
	await library.wait_for_entries()
	expect(_campaign_button(browser, "shared-package", "Update") != null, "the browser offers the new version")
	expect(DirAccess.remove_absolute(library.installed_entry(first("shared-package")).path) == OK, "remove the shared package while keeping its catalogue entry")
	await browser.refresh_catalog()
	var repair := _campaign_button(browser, "shared-package", "Download again")
	expect(repair != null and _campaign_button(browser, "shared-package", "Update") == null, "one download action can repair the package and apply the listing update")
	repair.pressed.emit()
	await _wait_for_browser(browser)
	browser.queue_free()
	var renamed: Dictionary = library.read_launch(first("shared-package"))
	expect(renamed.title == metadata.title and renamed.save_scope == first_launch.save_scope, "metadata update keeps existing saves")
	expect(first("shared-package").installed_version == metadata.version and not first("shared-package").update_available, "metadata update advances installed version")
	metadata.merge({"version": "1.1.0", "title": "The Last Signal", "campaign": "last_signal", "playerMode": "choice"}, true)
	control("same_package", metadata)
	expect((await library.refresh()).ok and first("shared-package").update_available, "switching campaigns inside the same package offers an update")
	var pending: Dictionary = await library.install(first("shared-package"))
	expect(pending.get("error") == "save_incompatible" and library.read_launch(first("shared-package")).campaign == "demo_campaign", "different campaign requires confirmation and keeps old campaign playable")
	expect((await library.install(first("shared-package"), true)).ok, "accepting the shared-package update installs the new campaign")
	var switched: Dictionary = library.read_launch(first("shared-package"))
	expect(switched.campaign == "last_signal" and switched.playerMode == "choice" and switched.package == bytes and switched.save_scope != first_launch.save_scope, "the updated launch uses the new campaign, player modes and save scope")
