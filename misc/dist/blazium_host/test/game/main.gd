extends ColorRect
## Fills the screen with green and draws a red square where the player touches it.


func _ready() -> void:
	print("MINI-GAME ready ", get_viewport_rect().size)


func _input(event: InputEvent) -> void:
	if event is InputEventScreenTouch and event.pressed:
		var square := ColorRect.new()
		square.color = Color(1, 0, 0)
		square.size = Vector2(80, 80)
		square.position = event.position - square.size / 2
		add_child(square)
		print("MINI-GAME touch ", event.position)
