extends ColorRect
## Fills the screen with green and draws a red square where the player touches it.
## Counts the touches in a file, so the next start can tell if it is still there.

const SAVE_PATH := "user://saves/touches.cfg"

var touches := 0
var field := LineEdit.new()


func _ready() -> void:
	var save := ConfigFile.new()
	if save.load(SAVE_PATH) == OK:
		touches = save.get_value("game", "touches")
	print("MINI-GAME ready ", get_viewport_rect().size)
	print("MINI-GAME saved touches: ", touches)
	field.position = Vector2(800, 40)
	field.size = Vector2(400, 80)
	field.text_submitted.connect(func(text: String) -> void: print("MINI-GAME text ", text, " ", field.caret_column))
	add_child(field)
	_ask_server()
	_talk_to_server()


func _input(event: InputEvent) -> void:
	if event is InputEventScreenTouch and event.pressed and not field.get_rect().has_point(event.position):
		var square := ColorRect.new()
		square.color = Color(1, 0, 0)
		square.size = Vector2(80, 80)
		square.position = event.position - square.size / 2
		add_child(square)
		print("MINI-GAME touch ", event.position)
		_save()
		_play(AudioServer.PLAYBACK_TYPE_STREAM)
		_play(AudioServer.PLAYBACK_TYPE_SAMPLE)


func _ask_server() -> void:
	var request := HTTPRequest.new()
	add_child(request)
	request.request("https://mini.example/echo", ["X-Game: mini"], HTTPClient.METHOD_POST, "höher")
	var answer: Array = await request.request_completed
	print("MINI-GAME request ", answer[0], " ", answer[1], " ", answer[3].get_string_from_utf8())


func _talk_to_server() -> void:
	var socket := WebSocketPeer.new()
	socket.connect_to_url("wss://mini.example/talk")
	var sent := false
	while socket.get_ready_state() != WebSocketPeer.STATE_CLOSED:
		socket.poll()
		if socket.get_ready_state() == WebSocketPeer.STATE_OPEN and not sent:
			sent = true
			socket.send_text("höher")
			socket.send(PackedByteArray([0, 255, 7]))
		while socket.get_available_packet_count() > 0:
			var packet := socket.get_packet()
			if socket.was_string_packet():
				print("MINI-GAME socket text ", packet.get_string_from_utf8())
			else:
				print("MINI-GAME socket bytes ", packet)
				socket.close(1000, "done")
		await get_tree().process_frame
	print("MINI-GAME socket closed ", socket.get_close_code())


## Plays a tone, mixed by the engine or by the platform.
func _play(type: AudioServer.PlaybackType) -> void:
	var tone := PackedByteArray()
	tone.resize(22050 * 2)
	for i in 22050:
		tone.encode_s16(i * 2, int(sin(i * TAU * 440.0 / 22050.0) * 16000.0))
	var stream := AudioStreamWAV.new()
	stream.format = AudioStreamWAV.FORMAT_16_BITS
	stream.mix_rate = 22050
	stream.data = tone
	stream.loop_mode = AudioStreamWAV.LOOP_FORWARD
	stream.loop_end = 22050
	var player := AudioStreamPlayer.new()
	player.stream = stream
	player.playback_type = type
	add_child(player)
	player.play()


func _save() -> void:
	touches += 1
	DirAccess.make_dir_recursive_absolute(SAVE_PATH.get_base_dir())
	FileAccess.open("user://saves/empty.txt", FileAccess.WRITE).close()
	var save := ConfigFile.new()
	save.set_value("game", "touches", touches)
	save.save(SAVE_PATH)
