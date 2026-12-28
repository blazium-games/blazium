extends Node
func _ready():
    var mode = OS.get_environment("MODE")
    var player = AudioStreamPlayer.new()
    add_child(player)
    player.stream = load("res://silence.ogg")
    if mode != "idle":
        player.play()
    await get_tree().create_timer(0.5).timeout
    print("MODE ", mode, " playing ", player.playing)
    if mode != "active" and mode != "idle":
        player.stop()
        if mode == "drain":
            await get_tree().create_timer(0.5).timeout
    get_tree().quit()
