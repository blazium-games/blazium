extends Node

var worker := Thread.new()


func _ready() -> void:
	var args := OS.get_cmdline_user_args()
	if OS.has_feature("editor") or args.size() != 1 or args[0] not in ["main", "worker", "abort"]:
		get_tree().quit(2)
		return
	if not Engine.has_singleton("CrashReporter"):
		printerr("Missing CrashReporter singleton.")
		get_tree().quit(2)
		return
	var reporter := Engine.get_singleton("CrashReporter")
	if not reporter or not reporter.is_breakpad_enabled() or not reporter.is_enabled():
		printerr("This fixture requires a template built with crash_reporter=yes.")
		get_tree().quit(2)
		return
	var root := OS.get_environment("CAPTURE_FIXTURE_ROOT").replace("\\", "/")
	if root.is_empty() or not reporter.get_crash_directory().replace("\\", "/").begins_with(root + "/"):
		printerr("Refusing to write outside the temporary test directory.")
		get_tree().quit(2)
		return
	if reporter.get_upload_mode() != 0 or not reporter.is_crashes_allowed():
		printerr("Expected local capture with uploads disabled.")
		get_tree().quit(2)
		return
	var marker := FileAccess.open("user://started", FileAccess.WRITE)
	if not marker:
		get_tree().quit(2)
		return
	marker.store_string(args[0])
	marker.close()
	if args[0] == "abort":
		# The runner signals this process after checking the marker.
		OS.delay_msec(15000)
	elif args[0] == "worker":
		if worker.start(reporter.induce_crash) == OK:
			worker.wait_to_finish()
	else:
		reporter.induce_crash()
	get_tree().quit(3)
