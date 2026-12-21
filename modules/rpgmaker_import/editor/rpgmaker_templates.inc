static const char *RPG_MAP_TSCN = R"RMAP([gd_scene load_steps=2 format=3]

[ext_resource type="Script" path="res://scripts/MapPlay.gd" id="play"]

[node name="Map" type="Node2D"]
script = ExtResource("play")

[node name="Tiles" type="Node2D" parent="."]

[node name="Events" type="Node2D" parent="."]
z_index = 8

[node name="Player" type="Sprite2D" parent="."]
z_index = 10

[node name="Camera2D" type="Camera2D" parent="Player"]

[node name="Token" type="Polygon2D" parent="."]
z_index = 9
color = Color(0.15, 0.45, 0.95, 1)
polygon = PackedVector2Array(-14, -18, 14, -18, 14, 18, -14, 18)

[node name="Hud" type="CanvasLayer" parent="."]

[node name="Title" type="Label" parent="Hud"]
offset_left = 8.0
offset_top = 8.0
offset_right = 640.0
offset_bottom = 36.0

[node name="Dialogue" type="Label" parent="Hud"]
visible = false
offset_left = 16.0
offset_top = 560.0
offset_right = 900.0
offset_bottom = 700.0
autowrap_mode = 3

[node name="Choices" type="VBoxContainer" parent="Hud"]
offset_left = 16.0
offset_top = 420.0
offset_right = 480.0
offset_bottom = 560.0
)RMAP";
static const char *RPG_MAP_PLAY = R"RPLAY(extends Node2D
## Walk an RPG Maker map. Arrow keys move. Space or Enter talks and advances text.

var tile := 48
var map_w := 1
var map_h := 1
var grid := Vector2i.ZERO
var wait := 0.0
var player: Sprite2D
var token: Polygon2D
var pattern := Vector2i.ZERO
var single_sheet := false
var character_index := 0
var facing := 0
var step_frame := 1
var moving := false
var data: Dictionary = {}
var map_id := 1
var characters: Dictionary = {}
var switches := {}
var variables := {}
var self_switches := {}
var block: Array = []
var events: Array = []
var busy := false
var lines: Array = []
var ip := 0
var text_queue: Array = []
var active_event := 0
var accept_wait := 0.0
var autorun_guard := 0

func _ready() -> void:
	player = get_node_or_null("Player")
	token = get_node_or_null("Token")
	var file := FileAccess.open("res://data/map.json", FileAccess.READ)
	if file == null:
		return
	var parsed: Variant = JSON.parse_string(file.get_as_text())
	if typeof(parsed) != TYPE_DICTIONARY:
		return
	data = parsed
	tile = maxi(int(data.get("tileSize", 48)), 1)
	characters = data.get("characters", {})
	var leader: Dictionary = data.get("leader", {})
	character_index = int(leader.get("index", 0))
	var start: Array = data.get("start", [0, 0])
	grid = Vector2i(int(start[0]), int(start[1]))
	map_id = int(data.get("startMap", 1))
	var title := get_node_or_null("Hud/Title")
	if title is Label:
		title.text = str(data.get("title", ""))
	_apply_character(player, str(leader.get("path", "")), character_index)
	_load_map(map_id, false)
	_place()
	_autorun()

func _process(delta: float) -> void:
	accept_wait -= delta
	if busy:
		if text_queue.size() > 0 and accept_wait <= 0.0 and Input.is_action_just_pressed("ui_accept"):
			_advance_text()
		return
	if Input.is_action_just_pressed("ui_accept"):
		_try_talk()
		return
	wait -= delta
	if wait > 0.0:
		moving = false
		_face_player()
		return
	var step := Vector2i.ZERO
	if Input.is_action_pressed("ui_right"):
		step = Vector2i.RIGHT
		facing = 2
	elif Input.is_action_pressed("ui_left"):
		step = Vector2i.LEFT
		facing = 1
	elif Input.is_action_pressed("ui_down"):
		step = Vector2i.DOWN
		facing = 0
	elif Input.is_action_pressed("ui_up"):
		step = Vector2i.UP
		facing = 3
	else:
		moving = false
		_face_player()
		return
	if not _can_step(grid, step, facing):
		moving = false
		_face_player()
		return
	grid += step
	moving = true
	step_frame = (step_frame + 1) % 3
	wait = 0.14
	_place()
	_touch()

func _load_map(id: int, keep_player: bool) -> void:
	var maps: Dictionary = data.get("maps", {})
	var key := str(id)
	if not maps.has(key):
		return
	var map: Dictionary = maps[key]
	map_id = id
	map_w = maxi(int(map.get("width", 1)), 1)
	map_h = maxi(int(map.get("height", 1)), 1)
	block = map.get("block", [])
	events = map.get("events", [])
	if not keep_player:
		grid.x = clampi(grid.x, 0, map_w - 1)
		grid.y = clampi(grid.y, 0, map_h - 1)
	var title := get_node_or_null("Hud/Title")
	if title is Label:
		title.text = "%s — %s" % [str(data.get("title", "")), str(map.get("name", ""))]
	_build_tiles(map)
	_refresh_events()
	autorun_guard = 0

func _build_tiles(map: Dictionary) -> void:
	var half := maxi(int(tile / 2.0), 1)
	var tile_set := TileSet.new()
	tile_set.tile_size = Vector2i(half, half)
	var source_ids: Array[int] = []
	for sheet in map.get("sheets", []):
		var image_path := str(sheet.get("path", ""))
		if image_path == "" or not ResourceLoader.exists(image_path):
			source_ids.append(-1)
			continue
		var atlas := TileSetAtlasSource.new()
		atlas.texture = load(image_path)
		atlas.texture_region_size = Vector2i(half, half)
		source_ids.append(tile_set.add_source(atlas))
	var root := get_node("Tiles")
	for child in root.get_children():
		child.free()
	var created := {}
	var layer_index := 0
	for layer in map.get("layers", []):
		var map_layer := TileMapLayer.new()
		map_layer.name = "Layer%d" % layer_index
		map_layer.tile_set = tile_set
		map_layer.z_index = layer_index
		root.add_child(map_layer)
		for cell in layer:
			var sheet_i := int(cell[2])
			if sheet_i < 0 or sheet_i >= source_ids.size():
				continue
			var source_id := source_ids[sheet_i]
			if source_id < 0:
				continue
			var span := int(cell[5]) if cell.size() > 5 else 1
			var coords := Vector2i(int(cell[3]), int(cell[4]))
			var key := "%d:%d:%d:%d" % [source_id, coords.x, coords.y, span]
			if not created.has(key):
				var atlas := tile_set.get_source(source_id) as TileSetAtlasSource
				if atlas != null and not atlas.has_tile(coords):
					atlas.create_tile(coords, Vector2i(span, span))
				created[key] = true
			map_layer.set_cell(Vector2i(int(cell[0]), int(cell[1])), source_id, coords)
		layer_index += 1

func _can_step(from: Vector2i, step: Vector2i, face: int) -> bool:
	var dest := from + step
	if dest.x < 0 or dest.y < 0 or dest.x >= map_w or dest.y >= map_h:
		return false
	var bit := _dir_bit(face)
	var back := _dir_bit(3 - face)
	if (_mask_at(from) & bit) != 0:
		return false
	if (_mask_at(dest) & back) != 0:
		return false
	return not _event_blocks(dest)

func _mask_at(at: Vector2i) -> int:
	var index := at.y * map_w + at.x
	if index < 0 or index >= block.size():
		return 0
	return int(block[index])

func _dir_bit(face: int) -> int:
	if face == 1:
		return 2
	if face == 2:
		return 4
	if face == 3:
		return 8
	return 1

func _event_blocks(at: Vector2i) -> bool:
	for event in events:
		if int(event.get("x", -1)) != at.x or int(event.get("y", -1)) != at.y:
			continue
		var page: Variant = _page(event)
		if page == null:
			continue
		if int(page.get("priority", 0)) == 1 and not bool(page.get("through", false)):
			return true
	return false

func _page(event: Dictionary) -> Variant:
	var found: Variant = null
	for page in event.get("pages", []):
		if _page_ok(event, page):
			found = page
	return found

func _page_ok(event: Dictionary, page: Dictionary) -> bool:
	var cond: Dictionary = page.get("conditions", {})
	if bool(cond.get("blocked", false)):
		return false
	var switch1 := int(cond.get("switch1", 0))
	if switch1 > 0 and not bool(switches.get(str(switch1), false)):
		return false
	var switch2 := int(cond.get("switch2", 0))
	if switch2 > 0 and not bool(switches.get(str(switch2), false)):
		return false
	var variable_id := int(cond.get("variableId", 0))
	if variable_id > 0 and int(variables.get(str(variable_id), 0)) < int(cond.get("variableValue", 0)):
		return false
	var self_switch := str(cond.get("selfSwitch", ""))
	if self_switch != "" and not bool(self_switches.get("%s:%s" % [str(event.get("id", 0)), self_switch], false)):
		return false
	return true

func _refresh_events() -> void:
	var root := get_node("Events")
	for child in root.get_children():
		child.free()
	for event in events:
		var page: Variant = _page(event)
		if page == null:
			continue
		var name := str(page.get("character", ""))
		if name == "":
			continue
		var sprite := Sprite2D.new()
		sprite.name = "EV%d" % int(event.get("id", 0))
		sprite.z_index = 12 if int(page.get("priority", 0)) >= 2 else 8
		var image := str(characters.get(name, ""))
		_apply_character(sprite, image, int(page.get("characterIndex", 0)))
		var face := _rm_facing(int(page.get("direction", 2)))
		_set_frame(sprite, int(page.get("pattern", 1)), face)
		sprite.position = Vector2(int(event.get("x", 0)) * tile + tile * 0.5, int(event.get("y", 0)) * tile + tile * 0.5)
		root.add_child(sprite)

func _try_talk() -> void:
	var front := grid + _facing_step(facing)
	for event in events:
		var at := Vector2i(int(event.get("x", -1)), int(event.get("y", -1)))
		if at != front and at != grid:
			continue
		var page: Variant = _page(event)
		if page == null:
			continue
		var trigger := int(page.get("trigger", 0))
		if trigger == 0 or trigger == 1:
			_run_event(event)
			return

func _touch() -> void:
	for event in events:
		if int(event.get("x", -1)) != grid.x or int(event.get("y", -1)) != grid.y:
			continue
		var page: Variant = _page(event)
		if page != null and int(page.get("trigger", 0)) == 1:
			_run_event(event)
			return

func _autorun() -> void:
	if busy or autorun_guard > 4:
		return
	for event in events:
		var page: Variant = _page(event)
		if page != null and int(page.get("trigger", 0)) == 3:
			autorun_guard += 1
			_run_event(event)
			return

func _run_event(event: Dictionary) -> void:
	var page: Variant = _page(event)
	if page == null:
		return
	active_event = int(event.get("id", 0))
	lines = page.get("list", [])
	ip = 0
	busy = true
	_step_commands()

func _step_commands() -> void:
	while ip < lines.size():
		var cmd: Dictionary = lines[ip]
		var code := int(cmd.get("code", 0))
		var indent := int(cmd.get("indent", 0))
		var params: Array = cmd.get("parameters", [])
		if code == 101:
			text_queue = _collect_text()
			_show_text()
			return
		if code == 401:
			ip += 1
			continue
		if code == 102:
			_show_choices(params, indent)
			return
		if code == 402:
			while ip < lines.size():
				var end_cmd: Dictionary = lines[ip]
				if int(end_cmd.get("code", 0)) == 404 and int(end_cmd.get("indent", 0)) == indent:
					ip += 1
					break
				ip += 1
			continue
		if code == 404:
			ip += 1
			continue
		if code == 111:
			if _eval_if(params):
				ip += 1
			else:
				_skip_branch(indent, true)
			continue
		if code == 411:
			_skip_branch(indent, false)
			continue
		if code == 412:
			ip += 1
			continue
		if code == 121:
			_set_switches(params)
			_refresh_events()
		elif code == 122:
			_set_variables(params)
		elif code == 123:
			_set_self(params)
			_refresh_events()
		elif code == 201 and params.size() >= 4 and int(params[0]) == 0:
			ip += 1
			busy = false
			_hide_text()
			grid = Vector2i(int(params[2]), int(params[3]))
			if params.size() > 4:
				facing = _rm_facing(int(params[4]))
			_load_map(int(params[1]), true)
			_place()
			_autorun()
			return
		ip += 1
	busy = false
	_hide_text()
	_refresh_events()

func _collect_text() -> Array:
	var out: Array = []
	ip += 1
	while ip < lines.size() and int(lines[ip].get("code", 0)) == 401:
		var params: Array = lines[ip].get("parameters", [])
		if params.size():
			out.append(str(params[0]))
		ip += 1
	if out.is_empty():
		out.append("...")
	return out

func _show_text() -> void:
	var label := get_node_or_null("Hud/Dialogue")
	if label is Label and text_queue.size():
		label.visible = true
		label.text = str(text_queue[0])
	accept_wait = 0.2

func _advance_text() -> void:
	if text_queue.size() > 1:
		text_queue.pop_front()
		_show_text()
		return
	text_queue = []
	_hide_text()
	_step_commands()

func _hide_text() -> void:
	var label := get_node_or_null("Hud/Dialogue")
	if label is Label:
		label.visible = false
		label.text = ""

func _show_choices(params: Array, indent: int) -> void:
	var labels: Array = params[0] if params.size() > 0 and params[0] is Array else []
	var box := get_node_or_null("Hud/Choices")
	if box == null or labels.is_empty():
		ip += 1
		_step_commands()
		return
	for child in box.get_children():
		child.queue_free()
	for i in labels.size():
		var button := Button.new()
		button.text = str(labels[i])
		var index := int(i)
		button.pressed.connect(func () -> void:
			_clear_choices()
			_jump_choice(indent, index)
		)
		box.add_child(button)
	accept_wait = 0.2

func _clear_choices() -> void:
	var box := get_node_or_null("Hud/Choices")
	if box == null:
		return
	for child in box.get_children():
		child.queue_free()

func _jump_choice(indent: int, index: int) -> void:
	var cursor := ip + 1
	while cursor < lines.size():
		var cmd: Dictionary = lines[cursor]
		var code := int(cmd.get("code", 0))
		if code == 404 and int(cmd.get("indent", 0)) == indent:
			ip = cursor + 1
			_step_commands()
			return
		if code == 402 and int(cmd.get("indent", 0)) == indent:
			var params: Array = cmd.get("parameters", [])
			if params.size() and int(params[0]) == index:
				ip = cursor + 1
				_step_commands()
				return
		cursor += 1
	ip = lines.size()
	_step_commands()

func _skip_branch(indent: int, honor_else: bool) -> void:
	ip += 1
	while ip < lines.size():
		var cmd: Dictionary = lines[ip]
		if int(cmd.get("indent", 0)) != indent:
			ip += 1
			continue
		var code := int(cmd.get("code", 0))
		if honor_else and code == 411:
			ip += 1
			return
		if code == 412:
			ip += 1
			return
		ip += 1

func _eval_if(params: Array) -> bool:
	if params.is_empty():
		return false
	var kind := int(params[0])
	if kind == 0 and params.size() >= 3:
		var on := bool(switches.get(str(int(params[1])), false))
		return on == (int(params[2]) == 0)
	if kind == 1 and params.size() >= 5 and int(params[2]) == 0:
		var value := int(variables.get(str(int(params[1])), 0))
		var operand := int(params[3])
		var op := int(params[4])
		if op == 0:
			return value == operand
		if op == 1:
			return value >= operand
		if op == 2:
			return value <= operand
		if op == 3:
			return value > operand
		if op == 4:
			return value < operand
		if op == 5:
			return value != operand
	return false

func _set_switches(params: Array) -> void:
	if params.size() < 3:
		return
	var value := int(params[2]) == 0
	for id in range(int(params[0]), int(params[1]) + 1):
		switches[str(id)] = value

func _set_variables(params: Array) -> void:
	if params.size() < 5 or int(params[3]) != 0:
		return
	var op := int(params[2])
	var operand := int(params[4])
	for id in range(int(params[0]), int(params[1]) + 1):
		var key := str(id)
		var value := int(variables.get(key, 0))
		if op == 0:
			value = operand
		elif op == 1:
			value += operand
		elif op == 2:
			value -= operand
		elif op == 3:
			value *= operand
		elif op == 4 and operand != 0:
			value = int(value / float(operand))
		elif op == 5 and operand != 0:
			value = value % operand
		variables[key] = value

func _set_self(params: Array) -> void:
	if params.size() < 2:
		return
	self_switches["%s:%s" % [str(active_event), str(params[0])]] = int(params[1]) == 0

func _apply_character(sprite: Sprite2D, image_path: String, index: int) -> void:
	if sprite == null:
		return
	if image_path == "" or not ResourceLoader.exists(image_path):
		if sprite == player and token != null:
			token.visible = true
		return
	var tex: Texture2D = load(image_path)
	sprite.texture = tex
	var file_name := image_path.get_file()
	var one := file_name.begins_with("$") or file_name.begins_with("!$") or file_name.begins_with("$!")
	var cols := 3 if one else 12
	var rows := 4 if one else 8
	sprite.set_meta("pattern", Vector2i(maxi(tex.get_width() / cols, 1), maxi(tex.get_height() / rows, 1)))
	sprite.set_meta("single", one)
	sprite.set_meta("index", index)
	sprite.region_enabled = true
	if sprite == player:
		pattern = sprite.get_meta("pattern")
		single_sheet = one
		character_index = index
		if token != null:
			token.visible = false

func _place() -> void:
	var at := Vector2(grid.x * tile + tile * 0.5, grid.y * tile + tile * 0.5)
	if player != null:
		player.position = at
	if token != null:
		token.position = at
	_face_player()

func _face_player() -> void:
	var frame := step_frame if moving else 1
	_set_frame(player, frame, facing)

func _set_frame(sprite: Sprite2D, frame: int, face: int) -> void:
	if sprite == null or sprite.texture == null or not sprite.has_meta("pattern"):
		return
	var size: Vector2i = sprite.get_meta("pattern")
	if size.x <= 0:
		return
	var cx := 0
	var cy := 0
	if not bool(sprite.get_meta("single")):
		var index := int(sprite.get_meta("index"))
		cx = posmod(index, 4)
		cy = int(index / 4.0)
	sprite.region_rect = Rect2((cx * 3 + frame) * size.x, (cy * 4 + face) * size.y, size.x, size.y)

func _rm_facing(direction: int) -> int:
	if direction == 4:
		return 1
	if direction == 6:
		return 2
	if direction == 8:
		return 3
	if direction == 2:
		return 0
	return facing

func _facing_step(face: int) -> Vector2i:
	if face == 1:
		return Vector2i.LEFT
	if face == 2:
		return Vector2i.RIGHT
	if face == 3:
		return Vector2i.UP
	return Vector2i.DOWN
)RPLAY";
static const char *RPG_AUTOTILES = R"RAUTO({"floor": [[[2, 4], [1, 4], [2, 3], [1, 3]], [[2, 0], [1, 4], [2, 3], [1, 3]], [[2, 4], [3, 0], [2, 3], [1, 3]], [[2, 0], [3, 0], [2, 3], [1, 3]], [[2, 4], [1, 4], [2, 3], [3, 1]], [[2, 0], [1, 4], [2, 3], [3, 1]], [[2, 4], [3, 0], [2, 3], [3, 1]], [[2, 0], [3, 0], [2, 3], [3, 1]], [[2, 4], [1, 4], [2, 1], [1, 3]], [[2, 0], [1, 4], [2, 1], [1, 3]], [[2, 4], [3, 0], [2, 1], [1, 3]], [[2, 0], [3, 0], [2, 1], [1, 3]], [[2, 4], [1, 4], [2, 1], [3, 1]], [[2, 0], [1, 4], [2, 1], [3, 1]], [[2, 4], [3, 0], [2, 1], [3, 1]], [[2, 0], [3, 0], [2, 1], [3, 1]], [[0, 4], [1, 4], [0, 3], [1, 3]], [[0, 4], [3, 0], [0, 3], [1, 3]], [[0, 4], [1, 4], [0, 3], [3, 1]], [[0, 4], [3, 0], [0, 3], [3, 1]], [[2, 2], [1, 2], [2, 3], [1, 3]], [[2, 2], [1, 2], [2, 3], [3, 1]], [[2, 2], [1, 2], [2, 1], [1, 3]], [[2, 2], [1, 2], [2, 1], [3, 1]], [[2, 4], [3, 4], [2, 3], [3, 3]], [[2, 4], [3, 4], [2, 1], [3, 3]], [[2, 0], [3, 4], [2, 3], [3, 3]], [[2, 0], [3, 4], [2, 1], [3, 3]], [[2, 4], [1, 4], [2, 5], [1, 5]], [[2, 0], [1, 4], [2, 5], [1, 5]], [[2, 4], [3, 0], [2, 5], [1, 5]], [[2, 0], [3, 0], [2, 5], [1, 5]], [[0, 4], [3, 4], [0, 3], [3, 3]], [[2, 2], [1, 2], [2, 5], [1, 5]], [[0, 2], [1, 2], [0, 3], [1, 3]], [[0, 2], [1, 2], [0, 3], [3, 1]], [[2, 2], [3, 2], [2, 3], [3, 3]], [[2, 2], [3, 2], [2, 1], [3, 3]], [[2, 4], [3, 4], [2, 5], [3, 5]], [[2, 0], [3, 4], [2, 5], [3, 5]], [[0, 4], [1, 4], [0, 5], [1, 5]], [[0, 4], [3, 0], [0, 5], [1, 5]], [[0, 2], [3, 2], [0, 3], [3, 3]], [[0, 2], [1, 2], [0, 5], [1, 5]], [[0, 4], [3, 4], [0, 5], [3, 5]], [[2, 2], [3, 2], [2, 5], [3, 5]], [[0, 2], [3, 2], [0, 5], [3, 5]], [[0, 0], [1, 0], [0, 1], [1, 1]]], "wall": [[[2, 2], [1, 2], [2, 1], [1, 1]], [[0, 2], [1, 2], [0, 1], [1, 1]], [[2, 0], [1, 0], [2, 1], [1, 1]], [[0, 0], [1, 0], [0, 1], [1, 1]], [[2, 2], [3, 2], [2, 1], [3, 1]], [[0, 2], [3, 2], [0, 1], [3, 1]], [[2, 0], [3, 0], [2, 1], [3, 1]], [[0, 0], [3, 0], [0, 1], [3, 1]], [[2, 2], [1, 2], [2, 3], [1, 3]], [[0, 2], [1, 2], [0, 3], [1, 3]], [[2, 0], [1, 0], [2, 3], [1, 3]], [[0, 0], [1, 0], [0, 3], [1, 3]], [[2, 2], [3, 2], [2, 3], [3, 3]], [[0, 2], [3, 2], [0, 3], [3, 3]], [[2, 0], [3, 0], [2, 3], [3, 3]], [[0, 0], [3, 0], [0, 3], [3, 3]]], "waterfall": [[[2, 0], [1, 0], [2, 1], [1, 1]], [[0, 0], [1, 0], [0, 1], [1, 1]], [[2, 0], [3, 0], [2, 1], [3, 1]], [[0, 0], [3, 0], [0, 1], [3, 1]]]})RAUTO";
