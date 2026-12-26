extends ColorRect
## Fills the screen with green and draws a red square where the player touches it.
## Counts the touches in a file, so the next start can tell if it is still there.

const SAVE_PATH := "user://saves/touches.cfg"

var touches := 0


func _ready() -> void:
	var save := ConfigFile.new()
	if save.load(SAVE_PATH) == OK:
		touches = save.get_value("game", "touches")
	print("MINI-GAME ready ", get_viewport_rect().size)
	print("MINI-GAME saved touches: ", touches)


func _input(event: InputEvent) -> void:
	if event is InputEventScreenTouch and event.pressed:
		var square := ColorRect.new()
		square.color = Color(1, 0, 0)
		square.size = Vector2(80, 80)
		square.position = event.position - square.size / 2
		add_child(square)
		print("MINI-GAME touch ", event.position)
		_save()


func _save() -> void:
	touches += 1
	DirAccess.make_dir_recursive_absolute(SAVE_PATH.get_base_dir())
	FileAccess.open("user://saves/empty.txt", FileAccess.WRITE).close()
	var save := ConfigFile.new()
	save.set_value("game", "touches", touches)
	save.save(SAVE_PATH)
