# SPDX-License-Identifier: MIT
extends SceneTree

const ProjectLibrary = preload("res://scripts/creator/project_library.gd")
const ProjectArchive = preload("res://scripts/creator/project_archive.gd")

class InterruptedWriteLibrary extends ProjectLibrary:
	func _write_bytes(path: String, bytes: PackedByteArray) -> bool:
		var file := FileAccess.open(path, FileAccess.WRITE)
		if file != null:
			file.store_buffer(bytes.slice(0, 8))
			file.close()
		return false

class InterruptedRotationLibrary extends ProjectLibrary:
	func _replace_source_file(_source: String, _destination: String) -> bool:
		return false

var failures := 0


func _init() -> void:
	var unique_root := "user://project-library-test/%s" % _new_test_id()
	var library = ProjectLibrary.new(unique_root)
	_expect("native compiler available", library.ready(), true)
	var template := FileAccess.get_file_as_string("res://content/templates/blank_project.json")
	var created: Dictionary = library.create_project("Signal & Stone", template)
	_expect("project created", created.ok, true)
	if created.ok:
		_expect("title-derived game id", _parse(created.source).gameId, "signal_stone")
		var loaded: Dictionary = library.load_source(created.id)
		_expect("project loads", loaded.ok, true)
		if loaded.ok:
			_expect("stored title", loaded.project.title, "Signal & Stone")

		var changed: Dictionary = loaded.project.duplicate(true)
		changed.title = "Signal Keep"
		var changed_source := JSON.stringify(changed, "  ", true) + "\n"
		_expect("valid edit saves", library.save_source(created.id, changed_source).ok, true)
		_expect("valid edit reopens", library.load_source(created.id).project.title, "Signal Keep")

		var refused: Dictionary = library.save_source(created.id, "{")
		_expect("invalid edit refused", refused.ok, false)
		_expect("invalid refusal code", refused.code, "source_invalid")
		_expect("refusal preserves stored source", library.load_source(created.id).project.title, "Signal Keep")
		var wrong_identity: Dictionary = changed.duplicate(true)
		wrong_identity.packageId = "00000000-0000-4000-8000-000000000001"
		var wrong_source := JSON.stringify(wrong_identity, "  ", true) + "\n"
		_expect(
			"identity change refused",
			library.save_source(created.id, wrong_source).code,
			"source_identity_mismatch"
		)

		var projects := library.list_projects()
		_expect("created project listed", projects.size(), 1)
		if projects.size() == 1:
			_expect("listed title", projects[0].title, "Signal Keep")

		var target: String = (
			library.root_path.path_join(str(created.id)).path_join("project.json")
		)
		var previous := target.get_base_dir().path_join("project.previous.json")
		var current_bytes := FileAccess.get_file_as_bytes(target)
		var previous_bytes := FileAccess.get_file_as_bytes(previous)
		var interrupted := InterruptedWriteLibrary.new(unique_root)
		var another_edit := changed.duplicate(true)
		another_edit.title = "Unwritten edit"
		var write_result := interrupted.save_source(created.id, JSON.stringify(another_edit))
		_expect("short write is reported before replacing the live source", write_result.code, "write_failed")
		_expect("short write preserves the current bytes", FileAccess.get_file_as_bytes(target), current_bytes)
		_expect("short write preserves the previous bytes", FileAccess.get_file_as_bytes(previous), previous_bytes)
		var interrupted_rotation := InterruptedRotationLibrary.new(unique_root)
		var refused_rotation := interrupted_rotation.save_source(created.id, JSON.stringify(another_edit))
		_expect("rotation failure is reported", refused_rotation.code, "replace_failed")
		_expect("rotation failure preserves the current bytes", FileAccess.get_file_as_bytes(target), current_bytes)
		_expect("rotation failure preserves the previous bytes", FileAccess.get_file_as_bytes(previous), previous_bytes)
		_expect("crash simulation removes current file", DirAccess.remove_absolute(target), OK)
		_expect("obstruction blocks install into a missing primary", DirAccess.make_dir_absolute(target), OK)
		var refused_install := library.save_source(created.id, JSON.stringify(another_edit))
		_expect("install failure is reported", refused_install.code, "replace_failed")
		_expect("install failure names the preserved copy", refused_install.recovery.preserved_file, "project.previous.json")
		_expect("install failure keeps the only good source", FileAccess.get_file_as_bytes(previous), previous_bytes)
		_expect("remove install obstruction", DirAccess.remove_absolute(target), OK)
		var inspected_previous := library.inspect_source(created.id)
		_expect("inspection reads the previous source", inspected_previous.ok, true)
		if inspected_previous.ok:
			_expect("inspection reports available recovery", inspected_previous.recovery.status, "available")
			_expect("inspection uses the preserved title", inspected_previous.project.title, "Signal & Stone")
		_expect("inspection never restores the primary file", FileAccess.file_exists(target), false)
		var refused_recovery := interrupted.load_source(created.id)
		_expect("interrupted recovery reports failure", refused_recovery.code, "recovery_failed")
		_expect("interrupted recovery never publishes a partial source", FileAccess.file_exists(target), false)
		_expect("interrupted recovery keeps the backup bytes", FileAccess.get_file_as_bytes(previous), previous_bytes)
		var recovered: Dictionary = library.load_source(created.id)
		_expect("previous source recovers", recovered.ok, true)
		if recovered.ok:
			_expect("recovered prior title", recovered.project.title, "Signal & Stone")
			_expect("recovery is reported", recovered.recovery.status, "restored_previous")
			_expect("recovery keeps its source copy", recovered.recovery.backup_available, true)
			_expect("recovery names a portable source", recovered.recovery.source_file, "project.previous.json")

		var renamed: Dictionary = library.rename_project(created.id, "Signal Beacon")
		_expect("project renames", renamed.ok, true)
		if renamed.ok:
			var renamed_project := _parse(renamed.source)
			_expect("rename changes title", renamed_project.title, "Signal Beacon")
			_expect("rename preserves package id", renamed_project.packageId, created.id)
			_expect("rename preserves game id", renamed_project.gameId, "signal_stone")
		_expect("empty rename refused", library.rename_project(created.id, "  ").code, "invalid_title")
		_expect(
			"refused rename preserves title",
			library.load_source(created.id).project.title,
			"Signal Beacon"
		)

		var duplicated: Dictionary = library.duplicate_project(created.id)
		_expect("project duplicates", duplicated.ok, true)
		if duplicated.ok:
			_expect("copy receives new project id", duplicated.id == created.id, false)
			var copied_project := _parse(duplicated.source)
			_expect("copy title is distinct", copied_project.title, "Copy of Signal Beacon")
			_expect("copy package id matches directory", copied_project.packageId, duplicated.id)
			_expect("copy receives title-derived game id", copied_project.gameId, "copy_of_signal_beacon")
			_expect("copy preserves project content", copied_project.maps, _parse(renamed.source).maps)
		var second_copy: Dictionary = library.duplicate_project(created.id)
		_expect("project duplicates repeatedly", second_copy.ok, true)
		if second_copy.ok:
			var second_project := _parse(second_copy.source)
			_expect("repeated copy title is distinct", second_project.title, "Copy of Signal Beacon (2)")
			_expect("repeated copy game id is distinct", second_project.gameId, "copy_of_signal_beacon_2")
		_expect("renamed project and copies are listed", library.list_projects().size(), 3)

		var project_directory: String = library.root_path.path_join(str(created.id))
		var asset_root := project_directory.path_join("assets")
		var archive := ProjectArchive.new()
		_expect("absent asset directory is optional", archive.collect_assets(asset_root).ok, true)
		_expect("asset root file fixture written", _write_file(asset_root, "do not omit"), true)
		_expect("editable export refuses an asset root file", library.export_project(created.id).get("code", ""), "asset_path_invalid")
		_expect("players refuse an asset root file", library.has_unsupported_player_assets(created.id), true)
		DirAccess.remove_absolute(asset_root)
		if OS.get_name() == "Linux":
			var parent := DirAccess.open(project_directory)
			var linked := project_directory.path_join("other_assets")
			DirAccess.make_dir_absolute(linked)
			_expect("asset root link fixture created", parent.create_link(linked, asset_root), OK)
			_expect("editable export refuses an asset root link", archive.collect_assets(asset_root).get("code", ""), "asset_path_invalid")
			_expect("players refuse an asset root link", library.has_unsupported_player_assets(created.id), true)
			DirAccess.remove_absolute(asset_root)
			DirAccess.remove_absolute(linked)
		var asset_path: String = project_directory.path_join("assets/portraits/rook.txt")
		_expect(
			"asset directory created",
			DirAccess.make_dir_recursive_absolute(asset_path.get_base_dir()),
			OK
		)
		_expect("asset fixture written", _write_file(asset_path, "portable portrait"), true)
		var asset_copy: Dictionary = library.duplicate_project(created.id)
		_expect("asset-bearing project duplicates", asset_copy.ok, true)
		if asset_copy.ok:
			var copied_asset: String = library.root_path.path_join(str(asset_copy.id)).path_join("assets/portraits/rook.txt")
			_expect("duplicate retains asset bytes", FileAccess.get_file_as_string(copied_asset), "portable portrait")
		if OS.get_name() == "Linux":
			var collision: String = asset_path.get_base_dir().path_join("ROOK.txt")
			_expect("case-collision fixture written", _write_file(collision, "other portrait"), true)
			if DirAccess.get_files_at(asset_path.get_base_dir()).size() == 2:
				_expect("writer rejects case-colliding assets", library.export_project(created.id).get("code", ""), "archive_duplicate_path")
			DirAccess.remove_absolute(collision)
			_expect("portable portrait fixture restored", _write_file(asset_path, "portable portrait"), true)
		_expect(
			"local fixture written",
			_write_file(project_directory.path_join("project.local.json"), "{\"private\":true}"),
			true
		)
		var archive_path: String = library.root_path.path_join("signal.grandleon.zip")
		_expect("archive target starts absent", FileAccess.file_exists(archive_path), false)
		var exported: Dictionary = library.export_project_to(created.id, archive_path)
		if not exported.ok:
			_fail("portable project exports: %s / %s" % [exported.get("code", "unknown"), exported.get("message", "")])
		if exported.ok:
			var reader := ZIPReader.new()
			_expect("exported ZIP opens", reader.open(archive_path), OK)
			var archive_files := reader.get_files()
			_expect("archive has format marker", archive_files.has("grandleon.json"), true)
			_expect("archive has canonical source", archive_files.has("project.json"), true)
			_expect("archive has project asset", archive_files.has("assets/portraits/rook.txt"), true)
			_expect("archive excludes recovery source", archive_files.has("project.previous.json"), false)
			_expect("archive excludes local settings", archive_files.has("project.local.json"), false)
			reader.close()
			_expect(
				"archive passes stored-entry preflight",
				ProjectArchive.new()._validate_stored_zip(archive_path).ok,
				true
			)

			var imported: Dictionary = library.import_project(archive_path)
			_expect("identity collision imports as copy", imported.ok, true)
			if imported.ok:
				_expect("collision replaces identity", imported.identity_replaced, true)
				_expect("collision receives new package id", imported.id == created.id, false)
				_expect("archive imports one asset", imported.assets, 1)
				_expect("imported source is readable", library.load_source(imported.id).ok, true)
				_expect(
					"imported asset survives",
					FileAccess.get_file_as_string(
						library.root_path.path_join(str(imported.id)).path_join("assets/portraits/rook.txt")
					),
					"portable portrait"
				)
				_expect(
					"local settings never import",
					FileAccess.file_exists(
						library.root_path.path_join(str(imported.id)).path_join("project.local.json")
					),
					false
				)

			var other_library = ProjectLibrary.new(
				"user://project-library-import-test/%s" % _new_test_id()
			)
			var preserved: Dictionary = other_library.import_project(archive_path)
			_expect("archive imports into another library", preserved.ok, true)
			if preserved.ok:
				_expect("new library preserves identity", preserved.id, created.id)
				_expect("new library preserves game id", preserved.project.gameId, "signal_stone")

			var import_directory := library.import_directory()
			var inbox_archive := import_directory.path_join("Signal.grandleon.zip")
			_expect(
				"portable archive copies into import inbox",
				DirAccess.copy_absolute(archive_path, inbox_archive),
				OK
			)
			_expect(
				"inbox unrelated fixture writes",
				_write_file(import_directory.path_join("notes.txt"), "not a project"),
				true
			)
			var inbox_archives: Array[Dictionary] = library.list_import_archives()
			_expect("import inbox lists only project archives", inbox_archives.size(), 1)
			if inbox_archives.size() == 1:
				_expect("import inbox exposes portable name", inbox_archives[0].name, "Signal.grandleon.zip")
				_expect("import inbox exposes archive size", int(inbox_archives[0].bytes) > 0, true)

		var guard = ProjectArchive.new()
		_expect("archive traversal path refused", guard._valid_archive_path("assets/../secret"), false)
		_expect("archive absolute path refused", guard._valid_archive_path("/project.json"), false)
		_expect("archive local settings refused", guard._valid_archive_path("assets/project.local.json"), false)
		_expect("archive Windows device name refused", guard._valid_archive_path("assets/CON.png"), false)
		_expect("archive Windows punctuation refused", guard._valid_archive_path("assets/rook?.png"), false)

		var legacy_path: String = library.root_path.path_join("legacy.grandleon.zip")
		var legacy_source := _to_legacy_source(renamed.source)
		var legacy_entries: Array[Dictionary] = [
			{"path": "project.json", "bytes": legacy_source.to_utf8_buffer()},
		]
		_expect(
			"legacy unmarked archive fixture writes",
			guard._write_stored_zip(legacy_path, legacy_entries).ok,
			true
		)
		var legacy_library = ProjectLibrary.new(
			"user://project-library-legacy-test/%s" % _new_test_id()
		)
		var legacy_import: Dictionary = legacy_library.import_project(legacy_path)
		_expect("legacy editor archive imports", legacy_import.ok, true)
		if legacy_import.ok:
			_expect("legacy archive preserves identity", legacy_import.id, created.id)
			_expect("legacy archive migration is reported", legacy_import.migration.status, "completed")
			_expect("legacy archive migration source", legacy_import.migration.from_schema, "1.3.0")
			_expect("legacy archive migration target", legacy_import.migration.to_schema, "1.5.0")
			var imported_backup := str(legacy_import.migration.backup.file)
			_expect("legacy archive backup is relative", imported_backup.begins_with("recovered/"), true)
			_expect("legacy archive backup uses portable separators", imported_backup.contains("\\"), false)
			_expect(
				"legacy archive backup preserves source",
				FileAccess.get_file_as_string(
					legacy_library.root_path.path_join(str(legacy_import.id)).path_join(imported_backup)
				),
				legacy_source
			)

		var traversal_path: String = library.root_path.path_join("traversal.grandleon.zip")
		var traversal_entries: Array[Dictionary] = [
			{"path": "project.json", "bytes": renamed.source.to_utf8_buffer()},
			{"path": "assets/../secret.txt", "bytes": "secret".to_utf8_buffer()},
		]
		_expect(
			"traversal archive fixture writes",
			guard._write_stored_zip(traversal_path, traversal_entries).ok,
			true
		)
		_expect(
			"traversal archive import refused",
			library.import_project(traversal_path).code,
			"archive_path_invalid"
		)
		var conflicts_path: String = library.root_path.path_join("conflicting-assets.grandleon.zip")
		for names in [["assets/Art/rook.txt", "assets/art/knight.txt"], ["assets/art", "assets/art/rook.txt"]]:
			var entries: Array[Dictionary] = [
				{"path": "project.json", "bytes": renamed.source.to_utf8_buffer()},
				{"path": names[0], "bytes": "first".to_utf8_buffer()},
				{"path": names[1], "bytes": "second".to_utf8_buffer()},
			]
			_expect("conflicting paths fixture writes", guard._write_stored_zip(conflicts_path, entries).ok, true)
			_expect("import refuses confusing path aliases", library.import_project(conflicts_path).code, "archive_duplicate_path")

		var game_collision_project: Dictionary = _parse(renamed.source).duplicate(true)
		game_collision_project.packageId = "00000000-0000-4000-8000-000000000011"
		var game_collision_entries: Array[Dictionary] = [
			{
				"path": "project.json",
				"bytes": (JSON.stringify(game_collision_project, "  ", true) + "\n").to_utf8_buffer(),
			},
		]
		var game_collision_path: String = library.root_path.path_join("game-collision.grandleon.zip")
		_expect(
			"game identity collision fixture writes",
			guard._write_stored_zip(game_collision_path, game_collision_entries).ok,
			true
		)
		var game_collision_import: Dictionary = library.import_project(game_collision_path)
		_expect("game identity collision imports", game_collision_import.ok, true)
		if game_collision_import.ok:
			_expect("game identity collision is replaced", game_collision_import.identity_replaced, true)
			_expect(
				"game identity collision receives unique game id",
				game_collision_import.project.gameId == "signal_stone",
				false
			)

		var compressed_path: String = library.root_path.path_join("compressed.grandleon.zip")
		var compressed := ZIPPacker.new()
		_expect("compressed archive fixture opens", compressed.open(compressed_path), OK)
		_expect(
			"compressed archive fixture starts file",
			compressed.start_file("project.json"),
			OK
		)
		_expect(
			"compressed archive fixture writes",
			compressed.write_file(renamed.source.to_utf8_buffer()),
			OK
		)
		_expect("compressed archive fixture closes file", compressed.close_file(), OK)
		_expect("compressed archive fixture closes", compressed.close(), OK)
		_expect(
			"compressed archive is refused before expansion",
			library.import_project(compressed_path).code,
			"archive_compression_unsupported"
		)

	_expect("path traversal refused", library.load_source("../outside").code, "invalid_project_id")
	_expect("path traversal rename refused", library.rename_project("../outside", "No").code, "invalid_project_id")
	_expect("path traversal copy refused", library.duplicate_project("../outside").code, "invalid_project_id")
	_expect("empty title refused", library.create_project("  ", template).code, "invalid_title")

	var migration_library = ProjectLibrary.new(
		"user://project-library-migration-test/%s" % _new_test_id()
	)
	var migration_created: Dictionary = migration_library.create_project("Migration Keep", template)
	_expect("migration fixture created", migration_created.ok, true)
	if migration_created.ok:
		var legacy_source := _to_legacy_source(str(migration_created.source))
		var migration_target: String = (
			migration_library.root_path.path_join(str(migration_created.id)).path_join("project.json")
		)
		_expect("legacy source fixture written", _write_file(migration_target, legacy_source), true)
		var migration_directory := migration_target.get_base_dir()
		var directories_before := DirAccess.get_directories_at(migration_directory)
		var inspected_legacy: Dictionary = migration_library.inspect_source(str(migration_created.id))
		_expect("legacy inspection succeeds", inspected_legacy.ok, true)
		if inspected_legacy.ok:
			_expect("legacy inspection reports pending migration", inspected_legacy.migration.status, "pending")
			_expect("legacy inspection keeps source schema", inspected_legacy.project.schemaVersion, "1.3.0")
		var migration_projects := migration_library.list_projects()
		_expect("legacy project lists without opening", migration_projects.size(), 1)
		if migration_projects.size() == 1:
			_expect("legacy project remains readable", migration_projects[0].readable, true)
			_expect("legacy card reports pending migration", migration_projects[0].migration.status, "pending")
			_expect(
				"legacy card explains update",
				str(migration_projects[0].notice).contains("1.3 → 1.5"),
				true
			)
			_expect(
				"legacy card explains recovery copy",
				str(migration_projects[0].notice).contains("RECOVERY COPY"),
				true
			)
		_expect(
			"listing leaves legacy bytes untouched",
			FileAccess.get_file_as_string(migration_target),
			legacy_source
		)
		_expect(
			"listing creates no migration directory",
			DirAccess.get_directories_at(migration_directory),
			directories_before
		)
		var migrated: Dictionary = migration_library.load_source(str(migration_created.id))
		_expect("stored legacy source migrates", migrated.ok, true)
		if migrated.ok:
			_expect("stored migration is explicit", migrated.migration.status, "completed")
			_expect("stored migration reports old schema", migrated.migration.from_schema, "1.3.0")
			_expect("stored migration reports new schema", migrated.migration.to_schema, "1.5.0")
			_expect("stored migration reaches new schema", str(migrated.project.schemaVersion), "1.5.0")
			var backup_file := str(migrated.migration.backup.file)
			_expect("stored migration backup is portable", backup_file.begins_with("recovered/"), true)
			_expect("stored migration backup is not absolute", backup_file.begins_with("/"), false)
			_expect("stored migration backup has no machine path", backup_file.contains(migration_library.root_path), false)
			_expect(
				"stored migration backup is the pre-migration source",
				FileAccess.get_file_as_string(
					migration_library.root_path.path_join(str(migration_created.id)).path_join(backup_file)
				),
				legacy_source
			)
			var migrated_projects := migration_library.list_projects()
			if migrated_projects.size() == 1:
				_expect(
					"completed migration remains visible on card",
					migrated_projects[0].migration.status,
					"previously_completed"
				)
				_expect(
					"completed migration card keeps recovery visible",
					str(migrated_projects[0].notice).contains("RECOVERY COPY AVAILABLE"),
					true
				)

	var unreadable_library = ProjectLibrary.new(
		"user://project-library-unreadable-test/%s" % _new_test_id()
	)
	var unreadable_created: Dictionary = unreadable_library.create_project("Broken Keep", template)
	_expect("unreadable fixture created", unreadable_created.ok, true)
	if unreadable_created.ok:
		var unreadable_target: String = (
			unreadable_library.root_path.path_join(str(unreadable_created.id)).path_join("project.json")
		)
		var unreadable_source := "{ this is not readable project JSON\n"
		_expect("unreadable source fixture written", _write_file(unreadable_target, unreadable_source), true)
		var unreadable_projects := unreadable_library.list_projects()
		_expect("unreadable project is still listed", unreadable_projects.size(), 1)
		if unreadable_projects.size() == 1:
			_expect("unreadable project card is disabled", unreadable_projects[0].readable, false)
			_expect(
				"unreadable project card explains preservation",
				str(unreadable_projects[0].reason).contains("left untouched"),
				true
			)
			_expect(
				"unreadable card reason omits machine path",
				str(unreadable_projects[0].reason).contains(unreadable_library.root_path),
				false
			)
		_expect(
			"unreadable listing preserves exact bytes",
			FileAccess.get_file_as_string(unreadable_target),
			unreadable_source
		)
		var unreadable_load: Dictionary = unreadable_library.load_source(str(unreadable_created.id))
		_expect("unreadable source is refused", unreadable_load.code, "project_unreadable")
		_expect("unreadable source is reported preserved", unreadable_load.recovery.status, "source_preserved")
		_expect("unreadable source names only its portable file", unreadable_load.recovery.preserved_file, "project.json")
		_expect("unreadable message omits machine path", str(unreadable_load.message).contains(unreadable_library.root_path), false)
		var refused_replacement: Dictionary = unreadable_library.save_source(
			str(unreadable_created.id), str(unreadable_created.source)
		)
		_expect("unreadable source is not replaced", refused_replacement.code, "stored_project_unreadable")
		_expect("replacement refusal reports preservation", refused_replacement.recovery.status, "source_preserved")
		_expect(
			"replacement refusal leaves unreadable bytes untouched",
			FileAccess.get_file_as_string(unreadable_target),
			unreadable_source
		)
		_expect("missing backup cannot recover", unreadable_library.recover_project_copy(str(unreadable_created.id)).code, "recovery_unavailable")
		var folder := unreadable_target.get_base_dir()
		var previous := folder.path_join(ProjectLibrary.PREVIOUS_FILE)
		var asset := folder.path_join("assets/portraits/hero.dat")
		DirAccess.make_dir_recursive_absolute(asset.get_base_dir())
		_expect("recovery asset fixture written", _write_file(asset, "portrait bytes"), true)
		var backup := str(unreadable_created.source)
		_expect("recovery backup fixture written", _write_file(previous, backup), true)
		var recovered: Dictionary = unreadable_library.recover_project_copy(str(unreadable_created.id))
		_expect("readable prior snapshot recovers as a copy", recovered.ok, true)
		if recovered.ok:
			var copy := _parse(str(recovered.source))
			_expect("recovered copy receives a new project identity", recovered.id != unreadable_created.id, true)
			_expect("recovered copy receives a new game identity", copy.gameId != _parse(backup).gameId, true)
			_expect("recovered copy is listed by name", copy.title, "Recovered copy of Broken Keep")
			var saved_asset: String = unreadable_library.root_path.path_join(str(recovered.id)).path_join("assets/portraits/hero.dat")
			_expect("recovered copy retains its asset bytes", FileAccess.get_file_as_string(saved_asset), "portrait bytes")
		_expect("recovery leaves damaged primary intact", FileAccess.get_file_as_string(unreadable_target), unreadable_source)
		_expect("recovery leaves previous source intact", FileAccess.get_file_as_string(previous), backup)

	var prior_library = ProjectLibrary.new(
		"user://project-library-prior-test/%s" % _new_test_id()
	)
	var prior_created: Dictionary = prior_library.create_project("Prior Keep", template)
	_expect("prior-copy fixture created", prior_created.ok, true)
	if prior_created.ok:
		var prior_changed := _parse(str(prior_created.source)).duplicate(true)
		prior_changed["title"] = "Prior Keep Revised"
		var prior_source := JSON.stringify(prior_changed, "  ", true) + "\n"
		_expect("prior-copy fixture saves once", prior_library.save_source(prior_created.id, prior_source).ok, true)
		var prior_directory: String = prior_library.root_path.path_join(str(prior_created.id))
		var prior_target := prior_directory.path_join("project.json")
		var prior_copy := prior_directory.path_join("project.previous.json")
		var unreadable_prior := "not a project\n"
		_expect("unreadable prior-copy fixture written", _write_file(prior_copy, unreadable_prior), true)
		var target_before := FileAccess.get_file_as_string(prior_target)
		var prior_refusal: Dictionary = prior_library.save_source(prior_created.id, target_before)
		_expect("unreadable prior copy blocks rotation", prior_refusal.code, "recovery_source_unreadable")
		_expect("unreadable prior copy is reported preserved", prior_refusal.recovery.preserved_file, "project.previous.json")
		_expect("blocked rotation preserves current source", FileAccess.get_file_as_string(prior_target), target_before)
		_expect("blocked rotation preserves prior bytes", FileAccess.get_file_as_string(prior_copy), unreadable_prior)
		_expect("missing primary leaves unreadable previous copy", DirAccess.remove_absolute(prior_target), OK)
		var failed_inspection := prior_library.inspect_source(prior_created.id)
		_expect("inspection refuses unreadable previous copy", failed_inspection.code, "project_unreadable")
		_expect("inspection identifies preserved copy", failed_inspection.recovery.preserved_file, "project.previous.json")
		_expect("inspection keeps unreadable previous bytes", FileAccess.get_file_as_string(prior_copy), unreadable_prior)

	_exercise_personal_schema_migration()

	if failures == 0:
		print("project library smoke passed")
	quit(1 if failures > 0 else 0)


func _exercise_personal_schema_migration() -> void:
	var starter := FileAccess.get_file_as_string("res://content/templates/starter_campaign.json")
	for explicit_choices: bool in [false, true]:
		var library := ProjectLibrary.new("user://schema-personal-test/%s" % _new_test_id())
		var created: Dictionary = library.create_project("Personal Choices", starter)
		_expect("personal migration fixture creates", created.ok, true)
		if not created.ok: continue
		var current := _parse(str(created.source))
		current.sourceLanguage = "pt-BR"
		if explicit_choices:
			current.unitTypes[0].characterArchetypeId = "mage"
			var members: Array = current.campaigns[0].roster
			members[0].weaponAffinityTypeIds = [str(current.weaponTypes[0].id)]
			members[0].startingWeaponIds = []
			members[0].defeatPolicy = "withdraw"
			members[1].weaponAffinityTypeIds = []
			members[1].startingWeaponIds = []
			members[1].defeatPolicy = "loseBattle"
		var compiler = ClassDB.instantiate("GrandleonProjectCompiler")
		var authored: Dictionary = compiler.compile_source_json(JSON.stringify(library._integer_numbers(current)))
		_expect("personal choices compile before migration fixture", authored.ok, true)
		var historical := current.duplicate(true)
		historical.schemaVersion = "1.4.0"
		var original := JSON.stringify(library._integer_numbers(historical), "  ", true) + "\n"
		var directory: String = library.root_path.path_join(str(created.id))
		var file := directory.path_join("project.json")
		_expect("1.4 fixture writes", _write_file(file, original), true)
		var inspected: Dictionary = library.inspect_source(str(created.id))
		_expect("1.4 inspection offers migration", inspected.migration.status, "pending")
		_expect("1.4 inspection offers one release step", inspected.migration.steps.size(), 1)
		_expect("1.4 step starts at actual version", inspected.migration.steps[0].from, "1.4.0")
		_expect("release step targets the current schema", inspected.migration.steps[0].to, "1.5.0")
		_expect("1.4 inspection leaves original bytes", FileAccess.get_file_as_string(file), original)
		_expect("1.4 inspection creates no backup", DirAccess.dir_exists_absolute(directory.path_join("recovered")), false)
		var migrated: Dictionary = library.load_source(str(created.id))
		_expect("1.4 source upgrades", migrated.ok, true)
		if not migrated.ok: continue
		_expect("upgrade changes only schema version", migrated.project, current)
		_expect("non-English source language retained", migrated.project.sourceLanguage, "pt-BR")
		_expect("recovery copy keeps every original byte", FileAccess.get_file_as_string(directory.path_join(str(migrated.migration.backup.file))), original)
		var compiled: Dictionary = compiler.compile_source_json(str(migrated.source))
		_expect("migrated source compiles", compiled.ok, true)
		_expect("migration leaves compiled package identical", compiled.package, authored.package)
		var reopened: Dictionary = library.load_source(str(created.id))
		_expect("reopen preserves source exactly", reopened.source, migrated.source)
		_expect("reopen does not migrate twice", reopened.migrated, false)
		_expect("1.4 recovery copy stays discoverable", library.inspect_source(str(created.id)).migration.from_schema, "1.4.0")


func _parse(source: String) -> Dictionary:
	var parsed := JSON.new()
	if parsed.parse(source) != OK or not parsed.data is Dictionary:
		_fail("source was not readable JSON")
		return {}
	return parsed.data


func _to_legacy_source(source: String) -> String:
	var legacy := _parse(source).duplicate(true)
	legacy["schemaVersion"] = "1.3.0"
	legacy.erase("sourceLanguage")
	return JSON.stringify(legacy, "  ", true) + "\n"


func _write_file(path: String, value: String) -> bool:
	var file := FileAccess.open(path, FileAccess.WRITE)
	if file == null:
		return false
	file.store_string(value)
	file.close()
	return true


func _new_test_id() -> String:
	return "%d-%d" % [OS.get_process_id(), Time.get_ticks_usec()]


func _expect(label: String, actual: Variant, expected: Variant) -> void:
	if actual != expected:
		_fail("%s: expected %s, got %s" % [label, expected, actual])


func _fail(message: String) -> void:
	failures += 1
	push_error(message)
