static const char *DIALOGUE_RUNNER = R"RENPYTMP(extends Control
## Dialogue runner for Ren'Py projects imported into Blazium.
## Loads res://data/dialogue.json and advances on click / space.

@onready var background: TextureRect = %Background
@onready var sprite: TextureRect = %Sprite
@onready var name_label: Label = %NameLabel
@onready var body_label: RichTextLabel = %BodyLabel
@onready var choices: VBoxContainer = %Choices

var data: Dictionary = {}
var frames: Array = []
var vars: Dictionary = {}
var waiting_choice: bool = false
var music_player: AudioStreamPlayer

func _ready() -> void:
	var f := FileAccess.open("res://data/dialogue.json", FileAccess.READ)
	if f == null:
		body_label.text = "Missing data/dialogue.json"
		return
	data = JSON.parse_string(f.get_as_text())
	var initial: Variant = data.get("variables", {})
	if typeof(initial) == TYPE_DICTIONARY:
		for key in initial.keys():
			vars[str(key)] = initial[key]
	_clear_choices()
	var start_name := str(data.get("start_label", "start"))
	if not _push_label(start_name):
		body_label.text = "End of script (unknown label: %s)" % start_name
		return
	_advance()

func _unhandled_input(event: InputEvent) -> void:
	if waiting_choice:
		return
	if event is InputEventKey and event.pressed and not event.echo:
		if event.keycode == KEY_SPACE or event.keycode == KEY_ENTER or event.keycode == KEY_E:
			_advance()
			return
	if event.is_action_pressed("ui_accept"):
		_advance()
		return
	if event is InputEventMouseButton and event.pressed and event.button_index == MOUSE_BUTTON_LEFT:
		_advance()

func _push_label(name: String) -> bool:
	var labels: Dictionary = data.get("labels", {})
	if not labels.has(name):
		return false
	frames.append({"kind": "label", "lines": labels[name], "index": 0})
	return true

func _pop_return() -> void:
	while frames.size() > 0 and str(frames.back().get("kind", "")) == "inline":
		frames.pop_back()
	if frames.size() > 0:
		frames.pop_back()

func _choose_branch(branches: Array) -> Array:
	var fallback: Array = []
	for branch in branches:
		if typeof(branch) != TYPE_DICTIONARY:
			continue
		var test: Dictionary = branch.get("test", {})
		if str(test.get("op", "")) == "else":
			fallback = branch.get("lines", [])
			continue
		if _test_true(test):
			return branch.get("lines", [])
	return fallback

func _test_true(test: Dictionary) -> bool:
	var op := str(test.get("op", "unknown"))
	if op == "true":
		return true
	if op == "false" or op == "unknown" or op == "else":
		return false
	var name := str(test.get("name", ""))
	var value: Variant = vars.get(name, false)
	if op == "var":
		return bool(value)
	if op == "not":
		return not bool(value)
	if op != "cmp":
		return false
	var rhs: Variant = test.get("value", null)
	var left := float(value) if typeof(value) != TYPE_STRING else value
	var right := float(rhs) if typeof(rhs) != TYPE_STRING else rhs
	match str(test.get("cmp", "==")):
		"==":
			return value == rhs
		"!=":
			return value != rhs
		"<":
			return left < right
		">":
			return left > right
		"<=":
			return left <= right
		">=":
			return left >= right
	return false

func _advance() -> void:
	if waiting_choice:
		return
	var guard := 0
	while guard < 80:
		guard += 1
		if frames.is_empty():
			body_label.text = "— End —"
			name_label.text = ""
			return
		var frame: Dictionary = frames.back()
		var lines: Array = frame.get("lines", [])
		var index := int(frame.get("index", 0))
		if index >= lines.size():
			frames.pop_back()
			continue
		var line: Dictionary = lines[index]
		frame["index"] = index + 1
		var t := str(line.get("type", ""))
		match t:
			"label":
				continue
			"scene":
				_set_bg(str(line.get("image", "")))
				continue
			"show":
				_set_sprite(str(line.get("image", "")))
				continue
			"hide":
				sprite.texture = null
				continue
			"play":
				_play(str(line.get("text", "")))
				continue
			"call":
				_push_label(str(line.get("target", "")))
				continue
			"return":
				_pop_return()
				continue
			"jump":
				var target := str(line.get("target", ""))
				var labels: Dictionary = data.get("labels", {})
				if labels.has(target):
					frames.clear()
					_push_label(target)
				continue
			"if":
				frames.append({"kind": "inline", "lines": _choose_branch(line.get("branches", [])), "index": 0})
				continue
			"menu":
				_show_menu(line)
				return
			"say":
				name_label.text = _character_name(str(line.get("speaker", "")))
				body_label.text = str(line.get("text", ""))
				return
			"narration":
				name_label.text = ""
				body_label.text = str(line.get("text", ""))
				return
			_:
				continue
	body_label.text = "— End —"
	name_label.text = ""

func _show_menu(line: Dictionary) -> void:
	waiting_choice = true
	_clear_choices()
	var speaker := str(line.get("speaker", ""))
	var prompt := str(line.get("text", ""))
	name_label.text = _character_name(speaker) if speaker != "" else ""
	body_label.text = prompt if prompt != "" else "What will you do?"
	for c in line.get("choices", []):
		var btn := Button.new()
		btn.text = str(c.get("text", "…"))
		var jump_to := str(c.get("jump", ""))
		btn.pressed.connect(func ():
			waiting_choice = false
			_clear_choices()
			if jump_to != "":
				frames.clear()
				_push_label(jump_to)
			_advance()
		)
		choices.add_child(btn)

func _clear_choices() -> void:
	for child in choices.get_children():
		child.queue_free()

func _character_name(id: String) -> String:
	for ch in data.get("characters", []):
		if str(ch.get("id", "")) == id:
			return str(ch.get("name", id))
	return id

func _set_bg(token: String) -> void:
	var tex := _load_image_token(token)
	if tex:
		background.texture = tex

func _set_sprite(token: String) -> void:
	var tex := _load_image_token(token)
	sprite.texture = tex

func _load_image_token(token: String) -> Texture2D:
	var map: Dictionary = data.get("image_map", {})
	var key := token.strip_edges()
	for candidate in [key, key.to_lower()]:
		if map.has(candidate):
			var mapped := str(map[candidate])
			if ResourceLoader.exists(mapped):
				return load(mapped)
	var cleaned := key.to_lower()
	if cleaned.begins_with("bg "):
		var name := cleaned.substr(3).strip_edges()
		var path_jpg := "res://assets/images/bg %s.jpg" % name
		var path_png := "res://assets/images/bg %s.png" % name
		if ResourceLoader.exists(path_jpg):
			return load(path_jpg)
		if ResourceLoader.exists(path_png):
			return load(path_png)
	var sprite_path := "res://assets/images/%s.png" % cleaned
	if ResourceLoader.exists(sprite_path):
		return load(sprite_path)
	return null

func _play(text: String) -> void:
	var file := ""
	var quoted := RegEx.new()
	if quoted.compile("\"([^\"]+)\"") == OK:
		var found := quoted.search(text)
		if found:
			file = found.get_string(1)
	if file == "":
		var parts := text.split(" ", false)
		if parts.size() >= 2:
			file = parts[parts.size() - 1]
	file = file.get_file()
	if file == "":
		return
	var path := "res://assets/audio/" + file
	if not ResourceLoader.exists(path):
		return
	if music_player == null:
		music_player = AudioStreamPlayer.new()
		add_child(music_player)
	music_player.stream = load(path)
	music_player.play()
)RENPYTMP";

static const char *MAIN_TSCN = R"RENPYTMP([gd_scene load_steps=2 format=3]

[ext_resource type="Script" path="res://scripts/DialogueRunner.gd" id="1_runner"]

[node name="Main" type="Control"]
layout_mode = 3
anchors_preset = 15
anchor_right = 1.0
anchor_bottom = 1.0
grow_horizontal = 2
grow_vertical = 2
script = ExtResource("1_runner")

[node name="Background" type="TextureRect" parent="."]
unique_name_in_owner = true
layout_mode = 1
anchors_preset = 15
anchor_right = 1.0
anchor_bottom = 1.0
grow_horizontal = 2
grow_vertical = 2
expand_mode = 1
stretch_mode = 6

[node name="Sprite" type="TextureRect" parent="."]
unique_name_in_owner = true
layout_mode = 1
anchors_preset = 7
anchor_left = 0.5
anchor_top = 1.0
anchor_right = 0.5
anchor_bottom = 1.0
offset_left = -200.0
offset_top = -600.0
offset_right = 200.0
offset_bottom = -120.0
grow_horizontal = 2
grow_vertical = 0
expand_mode = 1
stretch_mode = 5

[node name="Panel" type="PanelContainer" parent="."]
layout_mode = 1
anchors_preset = 12
anchor_top = 1.0
anchor_right = 1.0
anchor_bottom = 1.0
offset_left = 40.0
offset_top = -220.0
offset_right = -40.0
offset_bottom = -24.0
grow_horizontal = 2
grow_vertical = 0

[node name="VBox" type="VBoxContainer" parent="Panel"]
layout_mode = 2
theme_override_constants/separation = 8

[node name="NameLabel" type="Label" parent="Panel/VBox"]
unique_name_in_owner = true
layout_mode = 2
theme_override_font_sizes/font_size = 22
text = ""

[node name="BodyLabel" type="RichTextLabel" parent="Panel/VBox"]
unique_name_in_owner = true
custom_minimum_size = Vector2(0, 90)
layout_mode = 2
bbcode_enabled = true
fit_content = true
scroll_active = false
text = "Click / Space to advance"

[node name="Choices" type="VBoxContainer" parent="Panel/VBox"]
unique_name_in_owner = true
layout_mode = 2
theme_override_constants/separation = 6
)RENPYTMP";

static const char *ICON_SVG = R"RENPYTMP(<svg xmlns="http://www.w3.org/2000/svg" width="128" height="128" viewBox="0 0 128 128">
  <rect width="128" height="128" rx="24" fill="#1a1a2e"/>
  <circle cx="64" cy="64" r="36" fill="#7c3aed"/>
  <text x="64" y="74" text-anchor="middle" font-size="36" fill="white" font-family="sans-serif">B</text>
</svg>
)RENPYTMP";

