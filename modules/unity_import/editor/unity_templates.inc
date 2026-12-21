static const char *UNITY_PLATFORMER = R"UPLAT(extends Sprite2D
## Left and right move. Space or Enter jumps. Solids come from imported colliders.
## If the start pose is already inside a solid, collision is turned off so the sprite still moves.

const SPEED := 280.0
const GRAVITY := 1400.0
const JUMP := -560.0
var velocity := Vector2.ZERO
var floor_y := 0.0
var collision_ready := false
var use_collision := false

func _ready() -> void:
	floor_y = position.y
	call_deferred("_arm_collision")

func _arm_collision() -> void:
	await get_tree().physics_frame
	var solids := get_tree().get_nodes_in_group("e2b_solid")
	use_collision = solids.size() > 0 and not _blocked(Vector2.ZERO)
	collision_ready = true

func _physics_process(delta: float) -> void:
	if not collision_ready:
		return
	var axis := Input.get_axis("ui_left", "ui_right")
	if not use_collision:
		position.x += axis * SPEED * delta
		if position.y >= floor_y - 1.0 and Input.is_action_just_pressed("ui_accept"):
			velocity.y = JUMP
		velocity.y += GRAVITY * delta
		position.y += velocity.y * delta
		if position.y >= floor_y:
			position.y = floor_y
			velocity.y = 0.0
		return
	velocity.x = axis * SPEED
	if not _blocked(Vector2(0, 4)) and Input.is_action_just_pressed("ui_accept"):
		velocity.y = JUMP
	velocity.y += GRAVITY * delta
	var step := velocity * delta
	if step.x != 0.0 and not _blocked(Vector2(step.x, 0)):
		position.x += step.x
	if step.y != 0.0:
		if _blocked(Vector2(0, step.y)):
			velocity.y = 0.0
		else:
			position.y += step.y

func _player_size() -> Vector2:
	var shown := Vector2(32, 32)
	if texture:
		shown = texture.get_size()
		if region_enabled:
			shown = region_rect.size
		shown *= Vector2(absf(scale.x), absf(scale.y))
	return Vector2(maxf(shown.x * 0.6, 8.0), maxf(shown.y * 0.85, 8.0))

func _blocked(delta_pos: Vector2) -> bool:
	var world := get_world_2d()
	if world == null:
		return false
	var shape := RectangleShape2D.new()
	shape.size = _player_size()
	var params := PhysicsShapeQueryParameters2D.new()
	params.shape = shape
	params.transform = Transform2D(0, global_position + delta_pos)
	params.collide_with_areas = false
	params.collide_with_bodies = true
	return world.direct_space_state.intersect_shape(params, 1).size() > 0
)UPLAT";
static const char *UNITY_MOVE = R"UMOVE(extends Node2D
## Arrow keys move the first sprite that is not a tile. A marker is used when the scene is only tiles.

var actor: Node2D

func _ready() -> void:
	actor = _first_sprite(self)
	if actor == null:
		var token := Polygon2D.new()
		token.polygon = PackedVector2Array([-16, -16, 16, -16, 16, 16, -16, 16])
		token.color = Color(0.25, 0.55, 0.95)
		token.position = Vector2(180, 180)
		add_child(token)
		actor = token

func _process(delta: float) -> void:
	if actor == null:
		return
	actor.position += Input.get_vector("ui_left", "ui_right", "ui_up", "ui_down") * 240.0 * delta

func _first_sprite(node: Node) -> Sprite2D:
	if str(node.name) == "Tiles" or node.is_in_group("e2b_tile"):
		return null
	if node is Sprite2D:
		return node
	for child in node.get_children():
		var nested := _first_sprite(child)
		if nested:
			return nested
	return null
)UMOVE";
static const char *UNITY_TETRIS = R"UTET(extends Node2D
## Basic falling-block play. Unity C# rules are not converted; this is a playable stand-in
## for a Tetris project whose blocks are created in code.

const CELL := 32
const ORIGIN := Vector2(360, 48)
var px := 3
var py := 0
var shape := [Vector2i(0, 0), Vector2i(1, 0), Vector2i(0, 1), Vector2i(1, 1)]
var blocks: Array[ColorRect] = []
var fall := 0.0
var move_wait := 0.0

func _ready() -> void:
	for _i in shape.size():
		var block := ColorRect.new()
		block.size = Vector2(CELL - 2, CELL - 2)
		block.color = Color(0.25, 0.72, 0.95)
		add_child(block)
		blocks.append(block)
	_place()

func _process(delta: float) -> void:
	move_wait -= delta
	if move_wait <= 0.0:
		if Input.is_action_pressed("ui_left"):
			px = maxi(px - 1, 0)
			move_wait = 0.12
		elif Input.is_action_pressed("ui_right"):
			px = mini(px + 1, 8)
			move_wait = 0.12
		elif Input.is_action_pressed("ui_down"):
			py += 1
			move_wait = 0.12
	fall += delta
	if fall > 0.45:
		fall = 0.0
		py += 1
		if py > 18:
			py = 0
			px = 3
	_place()

func _place() -> void:
	for i in shape.size():
		blocks[i].position = ORIGIN + Vector2((px + shape[i].x) * CELL, (py + shape[i].y) * CELL)
)UTET";
static const char *UNITY_TETRIS_SCENE = R"UTSCN([gd_scene load_steps=2 format=3]

[ext_resource type="Script" path="res://scripts/TetrisPlay.gd" id="play_script"]

[node name="Play" type="Node2D"]
script = ExtResource("play_script")

[node name="Well" type="ColorRect" parent="."]
offset_left = 348.0
offset_top = 40.0
offset_right = 676.0
offset_bottom = 700.0
color = Color(0.08, 0.09, 0.12, 1)

[node name="Hint" type="Label" parent="."]
offset_left = 40.0
offset_top = 24.0
offset_right = 320.0
offset_bottom = 80.0
text = "Arrows move the block"
)UTSCN";
static const char *UNITY_ICON = R"UICON(<svg xmlns="http://www.w3.org/2000/svg" width="128" height="128" viewBox="0 0 128 128">
  <rect width="128" height="128" rx="24" fill="#1a1a2e"/>
  <circle cx="64" cy="64" r="36" fill="#2563eb"/>
  <text x="64" y="74" text-anchor="middle" font-size="28" fill="white" font-family="sans-serif">U</text>
</svg>
)UICON";
