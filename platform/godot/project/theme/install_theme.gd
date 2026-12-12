# SPDX-License-Identifier: MIT
extends Node


func _enter_tree() -> void:
	# The fonts must be imported before loading the theme on a fresh checkout.
	get_tree().root.theme = load("res://theme/grandleon_theme.tres")
