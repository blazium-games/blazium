static const char *GM_MOVE_SCRIPT = R"GMMOVE(extends Node2D
## Arrow keys move the first sprite. Basic play for an imported GameMaker room.

var actor: Sprite2D

func _ready() -> void:
	actor = _first_sprite(self)

func _process(delta: float) -> void:
	if actor == null:
		return
	var motion := Input.get_vector("ui_left", "ui_right", "ui_up", "ui_down")
	actor.position += motion * 240.0 * delta

func _first_sprite(node: Node) -> Sprite2D:
	for child in node.get_children():
		if child is Sprite2D:
			return child
		var nested := _first_sprite(child)
		if nested:
			return nested
	return null
)GMMOVE";
static const char *GM_TILES_SCRIPT = R"GMTILES(extends Node2D
## Places GameMaker tile layers. The room node name selects the entry in data/gm_tiles.json.

func _ready() -> void:
	var file := FileAccess.open("res://data/gm_tiles.json", FileAccess.READ)
	if file == null:
		return
	var data: Variant = JSON.parse_string(file.get_as_text())
	if typeof(data) != TYPE_DICTIONARY:
		return
	var room_name := str(get_parent().name)
	if not data.has(room_name):
		return
	for layer in data[room_name]:
		var tile_size: Array = layer.get("tile", [16, 16])
		var tile_w := maxi(int(tile_size[0]), 1)
		var tile_h := maxi(int(tile_size[1]), 1)
		var image_path := str(layer.get("path", ""))
		if image_path == "" or not ResourceLoader.exists(image_path):
			continue
		var tile_set := TileSet.new()
		tile_set.tile_size = Vector2i(tile_w, tile_h)
		var atlas := TileSetAtlasSource.new()
		atlas.texture = load(image_path)
		atlas.texture_region_size = Vector2i(tile_w, tile_h)
		var source := tile_set.add_source(atlas)
		var map := TileMapLayer.new()
		map.name = str(layer.get("name", "Tiles"))
		map.tile_set = tile_set
		var origin: Array = layer.get("origin", [0, 0])
		map.position = Vector2(float(origin[0]), float(origin[1]))
		var grid: Array = layer.get("grid", [tile_w, tile_h])
		var gx := float(grid[0])
		var gy := float(grid[1])
		if gx > 0.0 and gy > 0.0 and (absf(gx - tile_w) > 0.1 or absf(gy - tile_h) > 0.1):
			map.scale = Vector2(gx / float(tile_w), gy / float(tile_h))
		add_child(map)
		var columns := maxi(int(layer.get("columns", 1)), 1)
		var created := {}
		for cell in layer.get("cells", []):
			var index := int(cell[2])
			if index <= 0:
				continue
			var tile_index := index - 1
			var coords := Vector2i(posmod(tile_index, columns), int(tile_index / float(columns)))
			var mirror: bool = cell.size() > 3 and int(cell[3]) == 1
			var flip: bool = cell.size() > 4 and int(cell[4]) == 1
			var alt := (1 if mirror else 0) + (2 if flip else 0)
			var key := "%d:%d:%d" % [coords.x, coords.y, alt]
			if not created.has(key):
				if not atlas.has_tile(coords):
					atlas.create_tile(coords)
				if alt != 0:
					atlas.create_alternative_tile(coords, alt)
					var tile_data := atlas.get_tile_data(coords, alt)
					if tile_data != null:
						tile_data.flip_h = mirror
						tile_data.flip_v = flip
				created[key] = true
			map.set_cell(Vector2i(int(cell[0]), int(cell[1])), source, coords, alt)
)GMTILES";
