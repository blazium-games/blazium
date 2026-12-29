extends Node3D
## Draws 50 boxes and 20 labels, and stands still for ten long frames after a yes.


func _ready() -> void:
	var camera := Camera3D.new()
	camera.position.z = 15
	add_child(camera)
	for i in 50:
		var box := MeshInstance3D.new()
		box.mesh = BoxMesh.new()
		box.material_override = StandardMaterial3D.new()
		@warning_ignore("integer_division")
		box.position = Vector3(i % 10 - 4.5, i / 10 - 2.0, 0) * 1.3
		add_child(box)
	for i in 20:
		var label := Label.new()
		label.text = str(i)
		label.position = Vector2(i * 30, 0)
		add_child(label)

	print("WEB-TEST started")
	# Something that is sent too early would arrive after 10 seconds.
	await get_tree().create_timer(15.0).timeout
	_choose(true)
	print("WEB-TEST agreed")
	for i in 10:
		await get_tree().create_timer(0.5).timeout
		OS.delay_msec(300)
	# The shortest window is 10 seconds.
	await get_tree().create_timer(25.0).timeout
	print("WEB-TEST drawn ", JSON.stringify({
		"draw_calls": Performance.get_monitor(Performance.RENDER_TOTAL_DRAW_CALLS_IN_FRAME),
		"objects_drawn": Performance.get_monitor(Performance.RENDER_TOTAL_OBJECTS_IN_FRAME),
		"primitives": Performance.get_monitor(Performance.RENDER_TOTAL_PRIMITIVES_IN_FRAME),
	}))
	_choose(false)
	print("WEB-TEST declined")
	# Longer than the two minutes between two requests.
	await get_tree().create_timer(130.0).timeout
	print("WEB-TEST end")


func _input(event: InputEvent) -> void:
	if event is InputEventKey:
		print("WEB-TEST key ", event.keycode == KEY_BACK and event.physical_keycode == KEY_BACK, " ", event.pressed)


func _choose(yes: bool) -> void:
	Analytics.set_telemetry_consent({ "crashes": false, "errors": false, "performance": yes, "usage": yes })
