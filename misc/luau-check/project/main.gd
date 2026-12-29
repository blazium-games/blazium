extends Node

var errors := 0
var checks := 0
var screen := Label.new()

func check(label: String, value: Variant, expected: Variant) -> void:
	checks += 1
	var passed: bool = typeof(value) == typeof(expected) and value == expected
	if not passed:
		errors += 1
	var line := "%s  %s    %s" % ["PASS" if passed else "FAIL", label, str(value)]
	print(line)
	screen.text += line + "\n"

func _ready() -> void:
	screen.position = Vector2(28, 22)
	screen.add_theme_font_size_override("font_size", 19)
	screen.text = "Luau parent methods   /   " + OS.get_name() + "\n\n"
	add_child(screen)
	var enabled: bool = ProjectSettings.get_setting("luau_module/classes/inherit_parent_methods", false) == true
	for level in ["middle", "leaf"]:
		var script: Script = load("res://" + level + ".luau")
		var node := Node.new()
		node.set_script(script)
		add_child(node)
		check(level + " GD property", int(node.get("speed")), 7)
		check(level + " Luau property", int(node.call(level + "_speed")), 7)
		var found := node.has_method("hello")
		check(level + " has_method", found, enabled)
		if enabled:
			check(level + " GD call", node.call("hello", "world") if found else null, "hello world")
			check(level + " Luau call", node.call("from_" + level) if found else null, "hello " + level)
			check(level + " inherited ready", int(node.call("count_visits")) if node.has_method("count_visits") else -1, 1)
		if enabled and found:
			check(level + " override", node.call("who"), "base middle" if level == "middle" else "base middle leaf")
		node.free()
	var calls := Node.new()
	calls.set_script(load("res://calls.luau"))
	add_child(calls)
	check("colon call", calls.call("check_call", self), "strict" if enabled else "continued")
	check("valid dot call", get_meta("step", 0), 7)
	calls.free()
	var expected := 16 if enabled else 8
	check("check count", checks, expected)
	var result := "RESULT %s %d/%d enabled=%s" % ["PASS" if errors == 0 else "FAIL", checks - errors, checks, str(enabled)]
	screen.text += "\n" + result
	print(result)
	if DisplayServer.get_name() == "headless":
		get_tree().quit(0 if errors == 0 else 1)
