/**************************************************************************/
/*  justamcp_category_schemas.cpp                                         */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             BLAZIUM ENGINE                             */
/*                          https://blazium.app                           */
/**************************************************************************/
/* Copyright (c) 2024-present Blazium Engine contributors.                */
/*                                                                        */
/* Permission is hereby granted, free of charge, to any person obtaining  */
/* a copy of this software and associated documentation files (the        */
/* "Software"), to deal in the Software without restriction, including    */
/* without limitation the rights to use, copy, modify, merge, publish,    */
/* distribute, sublicense, and/or sell copies of the Software, and to     */
/* permit persons to whom the Software is furnished to do so, subject to  */
/* the following conditions:                                              */
/*                                                                        */
/* The above copyright notice and this permission notice shall be         */
/* included in all copies or substantial portions of the Software.        */
/*                                                                        */
/* THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,        */
/* EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF     */
/* MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. */
/* IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY   */
/* CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT,   */
/* TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE      */
/* SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.                 */
/**************************************************************************/

#ifdef TOOLS_ENABLED

#include "justamcp_category_schemas.h"

#include "justamcp_tool_schema_builder.h"

void JustAMCPCategorySchemas::register_category_schemas(const JustAMCPCategorySchemaContext &p_ctx) {
	auto add_schema = [&](const String &p_name, const String &p_desc, const Vector<String> &p_props, const Vector<String> &p_req, const String &p_task_support = "forbidden", const String &p_thread_affinity = "") {
		p_ctx.add_schema(p_name, p_desc, p_props, p_req, p_task_support, p_thread_affinity);
	};
	String &current_category = *p_ctx.current_category;
	bool &is_core = *p_ctx.is_core;

	current_category = "editor_tools";
	is_core = false;
	add_schema("editor_play_scene", "Runs the currently active or specified scene. Optional seed, fixed_fps (1-240), and frozen are passed into the play process. With duration_ms, plays, delivers timed inputs (kind/type action|key|mouse|target|motion, at_ms, hold_ms), captures a screenshot, and stops.",
			Vector<String>{ "scene_path", "string", "duration_ms", "number", "inputs", "array", "prompt", "string", "seed", "number", "fixed_fps", "number", "frozen", "boolean" }, Vector<String>{}, "optional");
	add_schema("editor_run_scene", "Alias of editor_play_scene for timed playtest runs with duration_ms, inputs, seed, fixed_fps, frozen, screenshot, and delivery report.",
			Vector<String>{ "scene_path", "string", "duration_ms", "number", "inputs", "array", "prompt", "string", "seed", "number", "fixed_fps", "number", "frozen", "boolean" }, Vector<String>{}, "optional");
	add_schema("editor_play_main", "Runs the project's main scene.",
			Vector<String>{}, Vector<String>{});
	add_schema("editor_stop_play", "Terminates an active play session.",
			Vector<String>{}, Vector<String>{});
	add_schema("editor_is_playing", "Checks if a play session is currently active natively.",
			Vector<String>{}, Vector<String>{});
	add_schema("editor_select_node", "Changes the user's active selection in the Scene Tree dock.",
			Vector<String>{ "node_paths", "array" }, Vector<String>{ "node_paths" });
	add_schema("editor_get_selected", "Retrieves the currently selected nodes.",
			Vector<String>{}, Vector<String>{});
	add_schema("editor_undo", "Triggers Editor global undo action.",
			Vector<String>{}, Vector<String>{});
	add_schema("editor_redo", "Triggers Editor global redo action.",
			Vector<String>{}, Vector<String>{});
	add_schema("editor_take_screenshot", "Captures the editor or runtime viewport. Optional view (2D, 3D, Script) and scale.",
			Vector<String>{ "view", "string", "scale", "number", "prompt", "string", "path", "string" }, Vector<String>{});
	add_schema("editor_set_main_screen", "Switches between 2D, 3D, Script, and AssetLib views.",
			Vector<String>{ "screen_name", "string" }, Vector<String>{ "screen_name" });
	add_schema("editor_open_scene", "Invokes the editor natively to swap active tabs opening a given `.tscn` file onto the viewport. Wait until blazium_editor_scene_is_loaded reports loaded before node, animation, tilemap, theme, shader, or spatial tools.",
			Vector<String>{ "path", "string" }, Vector<String>{ "path" });
	add_schema("editor_scene_is_loaded", "Reports whether a scene transition has finished. After blazium_editor_open_scene, wait until loaded is true before node, animation, tilemap, theme, shader, or spatial tools. Optional path checks that the edited scene is that file.",
			Vector<String>{ "path", "string" }, Vector<String>{});
	add_schema("editor_get_settings", "Inspects current user-level settings configurations applied in EditorSettings directly.",
			Vector<String>{ "setting", "string" }, Vector<String>{ "setting" });
	add_schema("editor_set_settings", "Manipulates current user-level Editor configurations dynamically applying layout changes instantly.",
			Vector<String>{ "setting", "string", "value", "any" }, Vector<String>{ "setting", "value" });
	add_schema("editor_clear_output", "Clears the editor output panel through the native command palette.",
			Vector<String>{}, Vector<String>{});
	add_schema("editor_screenshot_game", "Captures the visible game display to a PNG file.",
			Vector<String>{}, Vector<String>{});
	add_schema("editor_get_output_log", "Returns recent output lines captured by the JustAMCP engine log hook. Supports pagination cursor, since_index, and format ('lines' or 'ndjson').",
			Vector<String>{ "limit", "number", "cursor", "string", "since_index", "number", "format", "string" }, Vector<String>{}, "forbidden", "worker");
	add_schema("editor_state", "Returns a live editor snapshot: open scene, playing state, game_status, open dialogs, and new_errors_since_last_request.",
			Vector<String>{}, Vector<String>{});
	add_schema("editor_dialog_close", "Closes a visible editor dialog by title or the topmost open dialog. Optional action: ok, cancel, reload, keep.",
			Vector<String>{ "title", "string", "action", "string" }, Vector<String>{});
	add_schema("editor_get_errors", "Returns recent error and warning lines captured by the JustAMCP engine log hook.",
			Vector<String>{ "limit", "number" }, Vector<String>{}, "forbidden", "worker");
	add_schema("logs_read", "Reads recent JustAMCP/editor log lines with optional filtering and MCP notification replay.",
			Vector<String>{ "limit", "number", "since_index", "number", "source", "string", "cursor", "string" }, Vector<String>{}, "forbidden", "worker");
	add_schema("editor_reload_project", "Requests an editor restart to reload the project.",
			Vector<String>{ "save", "boolean" }, Vector<String>{}, "optional");
	add_schema("editor_save_all_scenes", "Saves all open editor scenes.",
			Vector<String>{}, Vector<String>{});
	add_schema("editor_save_all", "Saves all open editor scenes and scripts.",
			Vector<String>{}, Vector<String>{});
	add_schema("editor_get_camera", "Reads the 3D editor viewport camera position, rotation, and fov.",
			Vector<String>{ "index", "number" }, Vector<String>{});
	add_schema("editor_set_camera", "Sets the 3D editor viewport camera position, rotation in degrees, and fov.",
			Vector<String>{ "index", "number", "position", "any", "rotation", "any", "fov", "number" }, Vector<String>{});
	add_schema("editor_list_dialogs", "Lists visible editor dialogs by title.",
			Vector<String>{}, Vector<String>{});
	add_schema("editor_dismiss_dialog", "Hides one visible editor dialog whose title matches.",
			Vector<String>{ "title", "string" }, Vector<String>{ "title" });
	add_schema("editor_list_actions", "Lists editor command palette actions.",
			Vector<String>{ "limit", "number" }, Vector<String>{});
	add_schema("editor_invoke_action", "Runs one editor command palette action by name.",
			Vector<String>{ "name", "string", "action", "string" }, Vector<String>{});
	add_schema("editor_unsaved_state", "Lists unsaved scenes and scripts.",
			Vector<String>{}, Vector<String>{});
	add_schema("editor_get_signals", "Lists signals for a class or node in the edited scene.",
			Vector<String>{ "class_name", "string", "node_path", "string" }, Vector<String>{});
	add_schema("qa_start", "Starts a play session then pauses the SceneTree through JustAMCPRuntime. Fails if the runtime singleton is not live.",
			Vector<String>{ "scene", "string", "scene_path", "string", "boot_ms", "number" }, Vector<String>{});
	add_schema("qa_act", "Unpauses, delivers inputs, advances frames or until a probe is true, then pauses again. Requires a live JustAMCPRuntime.",
			Vector<String>{ "inputs", "array", "probes", "array", "advance_frames", "number", "until", "string" }, Vector<String>{});
	add_schema("qa_observe", "Evaluates probe expressions on the running tree while paused. Requires a live JustAMCPRuntime.",
			Vector<String>{ "probes", "array" }, Vector<String>{});
	add_schema("qa_watch", "Connects signal taps through JustAMCPRuntime. Later qa replies can include those events.",
			Vector<String>{ "signals", "array" }, Vector<String>{ "signals" });
	add_schema("qa_drive", "Evaluates a short sandboxed Expression against the running game through JustAMCPRuntime.",
			Vector<String>{ "expr", "string", "code", "string" }, Vector<String>{});
	add_schema("qa_stop", "Unpauses and stops the QA play session.",
			Vector<String>{}, Vector<String>{});
	add_schema("open_in_blazium", "Opens a script or scene path in the Blazium editor.",
			Vector<String>{ "path", "string", "line", "number" }, Vector<String>{ "path" });
	add_schema("rescan_filesystem", "Triggers the editor filesystem to rescan project files.",
			Vector<String>{}, Vector<String>{}, "required");
	add_schema("scene_tree_dump", "Dumps the edited or file-based scene tree with optional filters, pagination, and XML format.",
			Vector<String>{ "max_nodes", "number", "file_path", "string", "scene_path", "string", "root_node_path", "string", "max_depth", "number", "offset", "number", "limit", "number", "mode", "string", "format", "string", "type_filter", "string", "type_filter_inherit", "boolean", "name_filter", "string", "group_filter", "string", "group_filter_mode", "string", "script_filter", "string" }, Vector<String>{});

	current_category = "documentation_tools";
	is_core = true;
	add_schema("docs_list_classes", "Lists internally registered Blazium class documentation summaries from the editor documentation database.",
			Vector<String>{ "query", "string", "limit", "number" }, Vector<String>{}, "forbidden", "worker");
	add_schema("docs_search", "Searches internal Blazium documentation across classes, methods, properties, signals, and constants.",
			Vector<String>{ "query", "string", "member_type", "string", "include_members", "boolean", "limit", "number" }, Vector<String>{ "query" }, "forbidden", "worker");
	add_schema("docs_get_class", "Reads full internal documentation for a Blazium class, optionally including all members.",
			Vector<String>{ "class_name", "string", "include_members", "boolean" }, Vector<String>{ "class_name" }, "forbidden", "worker");
	add_schema("docs_get_member", "Reads internal documentation for a specific class member such as a method, property, signal, constant, enum, or annotation.",
			Vector<String>{ "class_name", "string", "member_type", "string", "member_name", "string" }, Vector<String>{ "class_name", "member_type", "member_name" }, "forbidden", "worker");
	add_schema("classdb_query", "Queries ClassDB for properties, methods, signals, constants, and inheritance for a class.",
			Vector<String>{ "class_name", "string", "query", "string", "include_virtual", "boolean" }, Vector<String>{ "class_name" }, "forbidden", "worker");

	current_category = "networking_tools";
	is_core = false;
	add_schema("networking_create_http_request", "Spawns and configures an HTTPRequest node.",
			Vector<String>{ "parent_path", "string", "name", "string", "timeout", "number" }, Vector<String>{ "parent_path" });
	add_schema("networking_setup_websocket", "Configures WebSocket connection boilerplate.",
			Vector<String>{ "parent_path", "string", "mode", "string", "name", "string" }, Vector<String>{ "parent_path" });
	add_schema("networking_setup_multiplayer", "Instantiates a MultiplayerManager structure.",
			Vector<String>{ "parent_path", "string", "transport", "string", "mode", "string", "address", "string", "port", "number", "max_clients", "number" }, Vector<String>{ "parent_path" });
	add_schema("networking_setup_rpc", "Configures RPC (Remote Procedure Call) capabilities onto nodes appending execution mappings natively.",
			Vector<String>{ "node_path", "string", "method_name", "string", "rpc_mode", "string", "transfer_mode", "string", "call_local", "boolean", "channel", "number" }, Vector<String>{ "node_path", "method_name" });
	add_schema("networking_setup_sync", "Instantiates a MultiplayerSynchronizer evaluating a properties array to replicate values efficiently.",
			Vector<String>{ "parent_path", "string", "name", "string", "properties", "array" }, Vector<String>{ "parent_path", "properties" });
	add_schema("networking_get_info", "Returns current multiplayer peer and connection information.",
			Vector<String>{}, Vector<String>{});

#ifdef MODULE_MULTIUSER_EDITOR_ENABLED

	current_category = "multiuser_tools";
	is_core = false;
	add_schema("multiuser_get_status", "Returns the active collaborative session status, including the local peer ID and connection state natively out of the Multiplayer network node.",
			Vector<String>{}, Vector<String>{});
	add_schema("multiuser_send_chat", "Dispatches a global text string natively to all uniquely connected remote peer instances across the Editor environment.",
			Vector<String>{ "message", "string" }, Vector<String>{ "message" });
	add_schema("multiuser_kick_peer", "Removes a target user peer explicitly from the host environment by ID (Action is silently ignored if the AI host agent lacks active networking privileges).",
			Vector<String>{ "peer_id", "string" }, Vector<String>{ "peer_id" });
	add_schema("multiuser_trigger_autowork", "Asks connected peers to run Autowork. This is a request, not a separate test runner.",
			Vector<String>{}, Vector<String>{});
#endif

	current_category = "spatial_tools";
	is_core = false;
	add_schema("spatial_analyze_layout", "Analyzes node density and spacing in a target area.",
			Vector<String>{ "node_path", "string", "include_2d", "boolean", "include_3d", "boolean" }, Vector<String>{});
	add_schema("spatial_suggest_placement", "Calculates empty coordinates suitable for placing nodes.",
			Vector<String>{ "node_type", "string", "context", "string", "parent_path", "string" }, Vector<String>{ "parent_path" });
	add_schema("spatial_detect_overlaps", "Identifies intersecting 3d nodes based on a distance threshold.",
			Vector<String>{ "node_path", "string", "threshold", "number" }, Vector<String>{});
	add_schema("spatial_measure_distance", "Calculates precise pathing distances between nodes.",
			Vector<String>{ "from_path", "string", "to_path", "string" }, Vector<String>{ "from_path", "to_path" });
	add_schema("spatial_bake_navigation", "Asynchronously forces an Editor NavRegion to bake its internal navigation polygons or meshes.",
			Vector<String>{ "node_path", "string", "on_thread", "boolean" }, Vector<String>{ "node_path" });
	add_schema("navigation_set_layers", "Reconfigures navigational layers routing specific bitmask mapping directly over active NavRegions accurately.",
			Vector<String>{ "node_path", "string", "layers", "number" }, Vector<String>{ "node_path", "layers" });
	add_schema("navigation_get_info", "Lists navigation regions and agents below a scene node.",
			Vector<String>{ "node_path", "string" }, Vector<String>{});
	add_schema("spatial_snap_to_surface", "Moves a Node3D onto the top of the nearest visual bounds below it, or onto an explicit target node.",
			Vector<String>{ "node_path", "string", "target_path", "string", "max_distance", "number", "offset", "number" }, Vector<String>{ "node_path" });
	add_schema("spatial_repeat_along", "Duplicates a node along a segment. count is the number of copies and is capped at 32.",
			Vector<String>{ "node_path", "string", "from", "any", "to", "any", "count", "number" }, Vector<String>{ "node_path", "count" });

	current_category = "runtime_tools";
	is_core = false;
	add_schema("execute_gdscript_snippet", "Evaluates a short in-editor Expression. This is Expression-only and not a headless subprocess runner.",
			Vector<String>{ "code", "string", "target_node", "string" }, Vector<String>{ "code" });
	add_schema("signal_emit", "Fires Godot Event bindings internally passing variable parameter objects mapping signal arguments natively across local instances.",
			Vector<String>{ "node_path", "string", "signal_name", "string", "args", "array" }, Vector<String>{ "node_path", "signal_name" });
	add_schema("runtime_capture_output", "Returns recent native output lines captured during active execution.",
			Vector<String>{ "lines", "number", "clear", "boolean" }, Vector<String>{});
	add_schema("runtime_compare_screenshots", "Compares two sandboxed PNG paths and reports pixel differences.",
			Vector<String>{ "image_a", "string", "image_b", "string", "threshold", "number" }, Vector<String>{ "image_a", "image_b" });
	add_schema("runtime_record_video", "Records PNG frame sequences to res://.video_recordings/. action is start or stop.",
			Vector<String>{ "action", "string" }, Vector<String>{ "action" });
	add_schema("take_game_screenshot", "Captures the running game's viewport as a PNG base64 blob natively from the active viewport.",
			Vector<String>{}, Vector<String>{});
	add_schema("runtime_info", "Snapshots active engine state including FPS, current scene, and frame counters.",
			Vector<String>{}, Vector<String>{});
	add_schema("runtime_get_errors", "Polls the engine's internal error and warning logs incrementally.",
			Vector<String>{ "since_index", "number" }, Vector<String>{});
	add_schema("runtime_capabilities", "Lists all blazium_ commands currently exposed by this MCP session.",
			Vector<String>{}, Vector<String>{});
	add_schema("eval_expression", "Evaluates a sandboxed GDScript expression for rapid diagnostic querying.",
			Vector<String>{ "expr", "string" }, Vector<String>{ "expr" });
	add_schema("runtime_quit", "Forcibly terminates the running game process synchronously.",
			Vector<String>{}, Vector<String>{});
	add_schema("get_network_info", "Retrieves multiplayer state including peer IDs and server status natively.",
			Vector<String>{}, Vector<String>{});
	add_schema("get_audio_info", "Snapshots the current AudioServer bus layout including volumes and mute states.",
			Vector<String>{}, Vector<String>{});
	add_schema("run_custom_command", "Invokes a user-registered custom command on the JustAMCPRuntime singleton.",
			Vector<String>{ "name", "string", "args", "array" }, Vector<String>{ "name" });
	add_schema("runtime_get_tree", "Returns a serialized runtime scene tree from the JustAMCP runtime singleton.",
			Vector<String>{ "root", "string", "max_depth", "number", "include_properties", "boolean" }, Vector<String>{});
	add_schema("runtime_inspect_node", "Returns runtime node metadata and properties for a specific node path.",
			Vector<String>{ "node", "string", "include_properties", "boolean" }, Vector<String>{ "node" });
	add_schema("runtime_run_autowork_tests", "Runs Autowork tests in-process. path may be a res:// or uid:// test script or directory; filter matches method names; timeout is seconds (default 30). Optional include_subdirs, prefix, suffix, select, and sandboxed user:// junit_xml.",
			Vector<String>{ "path", "string", "filter", "string", "timeout", "number", "test_script", "string", "directory_path", "string", "test_name", "string", "include_subdirs", "boolean", "prefix", "string", "suffix", "string", "select", "string", "junit_xml", "string" }, Vector<String>{});
	add_schema("runtime_get_test_results", "Returns the latest Autowork test result snapshot from user://autowork_results.json.",
			Vector<String>{}, Vector<String>{});
	add_schema("wait", "Sleeps server-side for a bounded interval to let runtime/editor state settle.",
			Vector<String>{ "ms", "number", "seconds", "number" }, Vector<String>{});
	add_schema("get_runtime_status", "Returns editor play state and runtime bridge availability.",
			Vector<String>{}, Vector<String>{});
	add_schema("get_runtime_log", "Returns recent JustAMCP runtime/editor log lines.",
			Vector<String>{ "limit", "number" }, Vector<String>{});
	add_schema("query_runtime_node", "Reads a live runtime node through JustAMCPRuntime when the bridge is active.",
			Vector<String>{ "node_path", "string", "properties", "array", "include_children", "boolean" }, Vector<String>{ "node_path" });
	add_schema("runtime_get_autoload", "Reads runtime autoload configuration and loaded singleton node state.",
			Vector<String>{ "name", "string" }, Vector<String>{ "name" });
	add_schema("runtime_find_nodes_by_script", "Finds live runtime nodes whose script path or global class matches.",
			Vector<String>{ "script_path", "string", "class_name", "string", "limit", "number" }, Vector<String>{});
	add_schema("runtime_batch_get_properties", "Reads multiple properties from multiple live runtime nodes.",
			Vector<String>{ "node_paths", "array", "properties", "array" }, Vector<String>{ "node_paths", "properties" });
	add_schema("runtime_find_ui_elements", "Finds visible Control nodes by text and/or class.",
			Vector<String>{ "text", "string", "ui_type", "string", "visible_only", "boolean", "limit", "number" }, Vector<String>{});
	add_schema("runtime_click_button_by_text", "Triggers a live BaseButton whose text matches the query.",
			Vector<String>{ "text", "string" }, Vector<String>{ "text" });
	add_schema("runtime_move_node", "Sets a live runtime node's position-like property.",
			Vector<String>{ "node", "string", "position", "object", "property", "string" }, Vector<String>{ "node", "position" });
	add_schema("runtime_monitor_properties", "Snapshots selected live runtime node properties.",
			Vector<String>{ "node", "string", "properties", "array" }, Vector<String>{ "node", "properties" });
	add_schema("runtime_freeze", "Pauses or resumes the live SceneTree and records the play clock frozen flag. paused defaults to true.",
			Vector<String>{ "paused", "boolean" }, Vector<String>{});
	add_schema("runtime_step", "Unpauses, delivers optional inputs with the existing inject commands, advances duration_ms or frames, then pauses again if the clock was frozen. Provide duration_ms or frames, not both.",
			Vector<String>{ "duration_ms", "number", "frames", "number", "inputs", "array" }, Vector<String>{});
	add_schema("runtime_step_until", "Steps one frame at a time until a GDScript expression is true, or max_frames is reached.",
			Vector<String>{ "expr", "string", "expression", "string", "max_frames", "number", "inputs", "array" }, Vector<String>{});
	add_schema("runtime_set_time_scale", "Sets Engine.time_scale on the live runtime. Range 0 to 16.",
			Vector<String>{ "time_scale", "number", "scale", "number" }, Vector<String>{});
	add_schema("runtime_click_world", "Projects a 3D pick from screen coordinates or a node, raycasts, and clicks that screen point with the existing mouse inject.",
			Vector<String>{ "x", "number", "y", "number", "node", "string", "node_path", "string", "length", "number", "button", "number" }, Vector<String>{});

	current_category = "scene_tools";
	is_core = true;
	add_schema("create_scene", "Creates a new hierarchy branch root instantiating complex node definitions mapped onto empty templates efficiently initializing standard root dependencies safely.",
			Vector<String>{ "projectPath", "string", "scenePath", "string", "rootNodeType", "string", "properties", "object" }, Vector<String>{ "scenePath" });
	add_schema("scene_create_inherited", "Constructs an explicitly derived scene cloning base structural settings automatically generating inheritance graphs locally bypassing standard empty node creations.",
			Vector<String>{ "projectPath", "string", "baseScenePath", "string", "newScenePath", "string" }, Vector<String>{ "baseScenePath", "newScenePath" });
	add_schema("list_scene_nodes", "Lists the hierarchical node structure of a given scene.",
			Vector<String>{ "scene_path", "string", "depth", "number" }, Vector<String>{ "scene_path" });
	add_schema("get_node_warnings", "Returns configuration warnings for nodes in the open editor scene, or a PackedScene oracle via file_path.",
			Vector<String>{ "file_path", "string", "scene_path", "string" }, Vector<String>{});
	add_schema("get_scene_file_content", "Reads the raw scene file text for inspection.",
			Vector<String>{ "scenePath", "string", "path", "string" }, Vector<String>{});
	add_schema("delete_scene", "Deletes a scene file from the project.",
			Vector<String>{ "scenePath", "string", "path", "string" }, Vector<String>{});
	add_schema("get_scene_exports", "Lists exported/editor-visible properties on nodes in a scene.",
			Vector<String>{ "scenePath", "string", "path", "string" }, Vector<String>{});
	add_schema("scene_get_current", "Returns the currently edited scene root and path.",
			Vector<String>{}, Vector<String>{});
	add_schema("scene_list_open", "Lists open editor scene tabs and the active scene.",
			Vector<String>{}, Vector<String>{});
	add_schema("scene_set_current", "Switches the active editor scene tab by opening a scene path.",
			Vector<String>{ "path", "string", "scenePath", "string" }, Vector<String>{});
	add_schema("scene_duplicate_file", "Copies a scene file to a new project path.",
			Vector<String>{ "source_path", "string", "dest_path", "string" }, Vector<String>{ "source_path", "dest_path" });
	add_schema("scene_close", "Closes the current edited scene tab, or a specified open scene by path.",
			Vector<String>{ "path", "string", "scenePath", "string", "save", "boolean" }, Vector<String>{});
	add_schema("add_node", "Adds a new node to a scene tree structure.",
			Vector<String>{ "scene_path", "string", "parent_path", "string", "node_type", "string", "node_name", "string", "properties", "object" },
			Vector<String>{ "scene_path", "parent_path", "node_type" });
	add_schema("find_nodes", "Deep searches the scene tree by name, type, and/or group simultaneously.",
			Vector<String>{ "name", "string", "type", "string", "group", "string", "limit", "number" }, Vector<String>{});
	add_schema("get_node_property", "Reads a targeted property from a specific node.",
			Vector<String>{ "node", "string", "property", "string" }, Vector<String>{ "node", "property" });
	add_schema("call_node_method", "Safely invokes a method on a node with arguments.",
			Vector<String>{ "node", "string", "method", "string", "args", "array" }, Vector<String>{ "node", "method" });
	add_schema("wait_for_property", "Polls until a node property matches an expected value or confirms the current state.",
			Vector<String>{ "node", "string", "property", "string", "value", "any" }, Vector<String>{ "node", "property", "value" });
	add_schema("press_button", "Finds a BaseButton-derived node by name and forcibly triggers its pressed signal.",
			Vector<String>{ "name", "string" }, Vector<String>{ "name" });
	add_schema("delete_node", "Removes a specific node from a scene hierarchy.",
			Vector<String>{ "scene_path", "string", "node_path", "string" }, Vector<String>{ "scene_path", "node_path" });
	add_schema("duplicate_node", "Duplicates an existing node within a scene.",
			Vector<String>{ "scene_path", "string", "node_path", "string", "new_name", "string" }, Vector<String>{ "scene_path", "node_path" });
	add_schema("reparent_node", "Changes the parent of a specific node within a scene.",
			Vector<String>{ "scene_path", "string", "node_path", "string", "new_parent_path", "string" }, Vector<String>{ "scene_path", "node_path", "new_parent_path" });
	add_schema("set_node_properties", "Modifies the internal properties of a specified node.",
			Vector<String>{ "scene_path", "string", "node_path", "string", "properties", "object" }, Vector<String>{ "scene_path", "node_path", "properties" });
	add_schema("modify_node_property", "Compatibility wrapper for setting one property on a scene node.",
			Vector<String>{ "scene_path", "string", "node_path", "string", "property", "string", "value", "any" }, Vector<String>{ "node_path", "property", "value" });
	add_schema("get_node_properties", "Reads local serialized properties excluding Godot defaults directly resolving node attributes.",
			Vector<String>{ "node_path", "string", "include_defaults", "boolean" }, Vector<String>{ "node_path" });
	add_schema("create_area_2d", "Creates an Area2D wrapper explicitly configured with standard scene routing.",
			Vector<String>{ "node_name", "string", "parent_node_path", "string", "properties", "object" }, Vector<String>{ "node_name" });
	add_schema("create_line_2d", "Instantiates a Line2D vector series translating simple JS coordinate arrays smoothly.",
			Vector<String>{ "node_name", "string", "parent_node_path", "string", "points", "array", "properties", "object" }, Vector<String>{ "node_name" });
	add_schema("create_polygon_2d", "Shapes a geometric Polygon2D boundary instantiating properly across the parent region context.",
			Vector<String>{ "node_name", "string", "parent_node_path", "string", "points", "array", "properties", "object" }, Vector<String>{ "node_name" });
	add_schema("create_csg_shape", "Generates CSG primitives (CSGBox3D, CSGSphere3D) translating explicit dimensional inputs into 3D vectors intelligently.",
			Vector<String>{ "node_name", "string", "parent_node_path", "string", "shape_type", "string", "width", "number", "height", "number", "depth", "number", "radius", "number", "properties", "object" }, Vector<String>{ "node_name" });
	add_schema("instance_scene", "Spawns an active nested Hierarchy loading an external `.tscn` packed resource.",
			Vector<String>{ "projectPath", "string", "scenePath", "string", "instanceScenePath", "string", "parentNodePath", "string", "nodeName", "string", "properties", "object" }, Vector<String>{ "instanceScenePath" });
	add_schema("setup_camera_2d", "Generates Camera2D structure setting zoom ratios or smoothing filters directly.",
			Vector<String>{ "projectPath", "string", "scenePath", "string", "parentNodePath", "string", "nodeName", "string", "zoom", "number", "smoothing", "boolean", "properties", "object" }, Vector<String>{});
	add_schema("setup_parallax_2d", "Initializes empty ParallaxBackground arrays managing nested tracking.",
			Vector<String>{ "projectPath", "string", "scenePath", "string", "parentNodePath", "string", "nodeName", "string", "properties", "object" }, Vector<String>{});
	add_schema("create_multimesh", "Binds a MultiMeshInstance3D array enabling batch optimizations natively.",
			Vector<String>{ "projectPath", "string", "scenePath", "string", "parentNodePath", "string", "nodeName", "string", "properties", "object" }, Vector<String>{});
	add_schema("setup_skeleton", "Rigs a unified Skeleton3D core attaching animated skeletal bones systematically.",
			Vector<String>{ "projectPath", "string", "scenePath", "string", "parentNodePath", "string", "nodeName", "string", "properties", "object" }, Vector<String>{});
	add_schema("setup_occlusion", "Builds OccluderInstance3D buffers mitigating excess renders strictly mapping defined properties.",
			Vector<String>{ "projectPath", "string", "scenePath", "string", "parentNodePath", "string", "nodeName", "string", "properties", "object" }, Vector<String>{});
	add_schema("load_sprite", "Loads and sets a texture onto a Sprite node.",
			Vector<String>{ "scene_path", "string", "node_path", "string", "texture_path", "string" }, Vector<String>{ "scene_path", "node_path", "texture_path" });
	add_schema("save_scene", "Saves the current state of a scene to disk.",
			Vector<String>{ "scene_path", "string" }, Vector<String>{ "scene_path" });
	add_schema("connect_signal", "Connects a Godot signal dynamically.",
			Vector<String>{ "scene_path", "string", "node_path", "string", "signal_name", "string", "target_path", "string", "method_name", "string" },
			Vector<String>{ "scene_path", "node_path", "signal_name", "target_path", "method_name" });
	add_schema("disconnect_signal", "Disconnects an existing signal binding.",
			Vector<String>{ "scene_path", "string", "node_path", "string", "signal_name", "string", "target_path", "string", "method_name", "string" },
			Vector<String>{ "scene_path", "node_path", "signal_name", "target_path", "method_name" });
	add_schema("list_connections", "Lists active connections of a specified node.",
			Vector<String>{ "scene_path", "string", "node_path", "string" }, Vector<String>{ "scene_path", "node_path" });
	add_schema("list_node_signals", "Lists signals declared on a node in a scene.",
			Vector<String>{ "scenePath", "string", "nodePath", "string" }, Vector<String>{ "scenePath" });
	add_schema("has_signal_connection", "Checks if a specific signal connection exists in a scene.",
			Vector<String>{ "scenePath", "string", "sourceNodePath", "string", "signalName", "string", "targetNodePath", "string", "methodName", "string" }, Vector<String>{ "scenePath", "sourceNodePath", "signalName", "targetNodePath", "methodName" });
	add_schema("set_mesh", "Loads a Mesh resource and assigns it to a node mesh property.",
			Vector<String>{ "node_path", "string", "mesh_path", "string", "property", "string" }, Vector<String>{ "node_path", "mesh_path" });
	add_schema("set_material", "Loads a Material resource and assigns it to a node material property.",
			Vector<String>{ "node_path", "string", "material_path", "string", "property", "string" }, Vector<String>{ "node_path", "material_path" });
	add_schema("set_sprite_texture", "Loads a Texture2D resource and assigns it to a sprite/control texture property.",
			Vector<String>{ "node_path", "string", "texture_path", "string", "property", "string" }, Vector<String>{ "node_path", "texture_path" });
	add_schema("set_collision_shape", "Loads a Shape resource and assigns it to a CollisionShape node shape property.",
			Vector<String>{ "node_path", "string", "shape_path", "string", "property", "string" }, Vector<String>{ "node_path", "shape_path" });
	add_schema("set_resource_property", "Sets a resource or raw value on a node property.",
			Vector<String>{ "node_path", "string", "property", "string", "resource_path", "string", "value", "any" }, Vector<String>{ "node_path", "property" });
	add_schema("save_resource_to_file", "Saves a node resource property to a .tres/.res file.",
			Vector<String>{ "node_path", "string", "property", "string", "save_path", "string" }, Vector<String>{ "node_path", "property", "save_path" });

	current_category = "resource_tools";
	is_core = false;
	add_schema("create_resource", "Creates a generic Godot resource.",
			Vector<String>{ "resource_path", "string", "resource_type", "string" }, Vector<String>{ "resource_path", "resource_type" });
	add_schema("modify_resource", "Modifies an existing resource.",
			Vector<String>{ "resource_path", "string", "properties", "object" }, Vector<String>{ "resource_path", "properties" });
	add_schema("read_resource_file", "Reads a resource file as text or returns basic resource metadata.",
			Vector<String>{ "path", "string", "resource_path", "string" }, Vector<String>{});
	add_schema("edit_resource_file", "Edits a resource file by replacing text content or setting resource properties.",
			Vector<String>{ "path", "string", "resource_path", "string", "content", "string", "properties", "object" }, Vector<String>{});
	add_schema("get_resource_preview", "Returns lightweight preview metadata for a resource.",
			Vector<String>{ "path", "string", "resource_path", "string" }, Vector<String>{});
	add_schema("list_resource_files", "Recursively lists resource files with optional class filtering.",
			Vector<String>{ "path", "string", "type_filter", "string" }, Vector<String>{});
	add_schema("save_resource_as", "Saves an existing resource to a new project path.",
			Vector<String>{ "resource_path", "string", "source_path", "string", "dest_path", "string", "save_path", "string" }, Vector<String>{});
	add_schema("get_resource_dependencies", "Lists ResourceLoader dependencies for a resource path.",
			Vector<String>{ "path", "string" }, Vector<String>{ "path" });
	add_schema("import_asset_copy", "Copies an external asset into the project and refreshes the filesystem.",
			Vector<String>{ "source_path", "string", "dest_path", "string" }, Vector<String>{ "source_path", "dest_path" });
	add_schema("manage_resource_autoloads", "Lists, adds, or removes project autoload entries through resource-style arguments.",
			Vector<String>{ "action", "string", "operation", "string", "name", "string", "path", "string" }, Vector<String>{});
	add_schema("create_material", "Creates a material resource natively.",
			Vector<String>{ "resource_path", "string", "material_type", "string", "properties", "object" }, Vector<String>{ "resource_path", "material_type" });
	add_schema("create_shader_template", "Creates a shader file from code or one of the resource shader templates.",
			Vector<String>{ "shaderPath", "string", "shaderType", "string", "code", "string", "template", "string" }, Vector<String>{ "shaderPath" });
	add_schema("create_tileset", "Creates a standard tileset natively.",
			Vector<String>{ "resource_path", "string" }, Vector<String>{ "resource_path" });
	add_schema("set_tilemap_cells", "Modifies bulk tilemap data.",
			Vector<String>{ "scene_path", "string", "node_path", "string", "cells", "array" }, Vector<String>{ "scene_path", "node_path", "cells" });
	add_schema("set_theme_resource_color", "Configures theme colors natively.",
			Vector<String>{ "resource_path", "string", "theme_type", "string", "color_name", "string", "color", "object" }, Vector<String>{ "resource_path", "color_name" });
	add_schema("set_theme_resource_font_size", "Configures theme font sizes natively.",
			Vector<String>{ "resource_path", "string", "theme_type", "string", "font_size_name", "string", "size", "number" }, Vector<String>{ "resource_path", "font_size_name" });
	add_schema("apply_theme_shader", "Applies shaders to UI theme elements natively.",
			Vector<String>{ "resource_path", "string", "shader_path", "string" }, Vector<String>{ "resource_path", "shader_path" });
	add_schema("resource_import_asset", "Triggers the EditorFileSystem to reimport a resource asynchronously.",
			Vector<String>{ "path", "string" }, Vector<String>{ "path" });
	add_schema("get_resource_info", "Returns basic information about a resource class or resource file.",
			Vector<String>{ "type", "string", "path", "string", "resource_path", "string" }, Vector<String>{});

	current_category = "animation_tools";
	is_core = false;
	add_schema("create_animation", "Creates an animation data resource natively.",
			Vector<String>{ "resource_path", "string", "animation_name", "string", "length", "number" }, Vector<String>{ "resource_path", "animation_name" });
	add_schema("set_animation_keyframe", "Sets or creates a value-track keyframe on an AnimationPlayer animation.",
			Vector<String>{ "scenePath", "string", "playerNodePath", "string", "animationName", "string", "nodePath", "string", "property", "string", "time", "number", "value", "any" }, Vector<String>{ "scenePath", "animationName", "nodePath", "property" });
	add_schema("get_animation_info", "Lists AnimationPlayer animations and track metadata.",
			Vector<String>{ "scenePath", "string", "playerNodePath", "string", "animationName", "string" }, Vector<String>{ "scenePath" });
	add_schema("remove_animation", "Removes an animation from an AnimationPlayer's default library.",
			Vector<String>{ "scenePath", "string", "playerNodePath", "string", "animationName", "string" }, Vector<String>{ "scenePath", "animationName" });
	add_schema("list_animations", "Lists animation names and metadata from an AnimationPlayer.",
			Vector<String>{ "scenePath", "string", "playerNodePath", "string" }, Vector<String>{ "scenePath" });
	add_schema("add_animation_track", "Injects animation tracks into an existing track layout.",
			Vector<String>{ "resource_path", "string", "animation_name", "string", "track_type", "string", "node_path", "string" }, Vector<String>{ "resource_path", "animation_name", "track_type", "node_path" });
	add_schema("create_animation_tree", "Creates an animation tree container.",
			Vector<String>{ "scene_path", "string", "parent_path", "string", "tree_name", "string" }, Vector<String>{ "scene_path", "parent_path" });
	add_schema("get_animation_tree_structure", "Reads an AnimationTree state machine or blend tree structure.",
			Vector<String>{ "scenePath", "string", "animTreePath", "string" }, Vector<String>{ "scenePath", "animTreePath" });
	add_schema("add_animation_state", "Injects structural states to node graphs natively.",
			Vector<String>{ "resource_path", "string", "state_name", "string", "animation_name", "string" }, Vector<String>{ "resource_path", "state_name" });
	add_schema("remove_animation_state", "Removes a state from an AnimationTree state machine.",
			Vector<String>{ "scenePath", "string", "animTreePath", "string", "stateName", "string", "stateMachinePath", "string" }, Vector<String>{ "scenePath", "animTreePath", "stateName" });
	add_schema("connect_animation_states", "Binds state machine states together via transitions.",
			Vector<String>{ "resource_path", "string", "from_state", "string", "to_state", "string" }, Vector<String>{ "resource_path", "from_state", "to_state" });
	add_schema("remove_animation_transition", "Removes an AnimationTree state machine transition by index or endpoint states.",
			Vector<String>{ "scenePath", "string", "animTreePath", "string", "fromState", "string", "toState", "string", "transitionIndex", "number" }, Vector<String>{ "scenePath", "animTreePath" });
	add_schema("set_animation_tree_parameter", "Sets an AnimationTree runtime parameter value in a scene resource.",
			Vector<String>{ "scenePath", "string", "animTreePath", "string", "parameter", "string", "value", "any" }, Vector<String>{ "scenePath", "animTreePath", "parameter" });
	add_schema("set_blend_tree_node", "Adds or replaces an AnimationNodeAnimation inside an AnimationNodeBlendTree.",
			Vector<String>{ "scenePath", "string", "animTreePath", "string", "blendTreePath", "string", "nodeName", "string", "animationName", "string", "position", "object" }, Vector<String>{ "scenePath", "animTreePath", "nodeName" });
	add_schema("create_navigation_region", "Injects a navigation region structurally natively.",
			Vector<String>{ "scene_path", "string", "parent_path", "string", "region_name", "string" }, Vector<String>{ "scene_path", "parent_path" });
	add_schema("create_navigation_agent", "Injects a navigation agent node natively.",
			Vector<String>{ "scene_path", "string", "parent_path", "string", "agent_name", "string" }, Vector<String>{ "scene_path", "parent_path" });
	add_schema("configure_sprite_frames", "Creates or replaces SpriteFrames on an AnimatedSprite2D in a scene file. Each animations[] item needs mode frames or generated_atlas.",
			Vector<String>{ "file_path", "string", "node_path", "string", "animations", "array" }, Vector<String>{ "file_path", "node_path", "animations" });

	current_category = "project_tools";
	is_core = true;
	add_schema("get_project_info", "Returns metadata about the project, renderer, viewport, and autoloads.", Vector<String>{}, Vector<String>{});
	add_schema("get_filesystem_tree", "Returns a recursive file tree with an option to filter by extension.",
			Vector<String>{ "path", "string", "filter", "string", "max_depth", "number" }, Vector<String>{}, "forbidden", "worker");
	add_schema("search_files", "Searches the file system with a glob or fuzzy query.",
			Vector<String>{ "query", "string", "path", "string", "file_type", "string", "max_results", "number" }, Vector<String>{ "query" }, "forbidden", "worker");
	add_schema("search_in_files", "Searches file contents using string matching or regex.",
			Vector<String>{ "query", "string", "path", "string", "max_results", "number", "regex", "boolean", "file_type", "string" }, Vector<String>{ "query" }, "forbidden", "worker");
	add_schema("set_project_setting", "Sets a specific global setting in the project settings file (project.blazium or project.godot).",
			Vector<String>{ "key", "string", "value", "string" }, Vector<String>{ "key", "value" });
	add_schema("uid_to_project_path", "Resolves a resource UID (uid://) to a sandboxed res:// or user:// path.",
			Vector<String>{ "uid", "string" }, Vector<String>{ "uid" }, "forbidden", "worker");
	add_schema("project_path_to_uid", "Resolves a sandboxed res:// or user:// asset path to its resource UID.",
			Vector<String>{ "path", "string" }, Vector<String>{ "path" }, "forbidden", "worker");
	add_schema("asset_assign_uid", "Binds a sandboxed asset file to a new or provided resource UID and persists the UID cache.",
			Vector<String>{ "path", "string", "uid", "string", "overwrite", "boolean" }, Vector<String>{ "path" });
	add_schema("asset_update_uid", "Repoints an existing resource UID to a new sandboxed asset path and persists the UID cache.",
			Vector<String>{ "uid", "string", "path", "string" }, Vector<String>{ "uid", "path" });
	add_schema("asset_remove_uid", "Removes a resource UID mapping without deleting the asset file.",
			Vector<String>{ "uid", "string", "path", "string" }, Vector<String>{});
	add_schema("add_autoload", "Injects a singleton scene or script as an autoload in project scope.",
			Vector<String>{ "name", "string", "path", "string" }, Vector<String>{ "name", "path" });
	add_schema("remove_autoload", "Detaches a singleton autoload from project scope.",
			Vector<String>{ "name", "string" }, Vector<String>{ "name" });
	add_schema("project_get_input_actions", "Retrieves the engine InputMap event bindings natively.",
			Vector<String>{}, Vector<String>{});
	add_schema("project_set_input_action", "Binds a custom InputMap action to an event mapping. events: array of InputEvent dictionaries (type, button_index, keycode, ...) or JSON string fallback.",
			Vector<String>{ "action", "string", "events", "array", "deadzone", "number", "replace_events", "boolean" }, Vector<String>{ "action", "events" });
	add_schema("project_remove_input_action", "Erases an InputMap action definition from project map.",
			Vector<String>{ "action", "string" }, Vector<String>{ "action" });
	add_schema("project_run", "Runs the project or a scene with optional save-all before launch.",
			Vector<String>{ "scene_path", "string", "main", "boolean", "autosave", "boolean" }, Vector<String>{});
	add_schema("inject_drag", "Executes a rapid mouse drag-and-drop event from start to end coordinates.",
			Vector<String>{ "from", "array", "to", "array" }, Vector<String>{ "from", "to" });
	add_schema("inject_scroll", "Triggers a viewport scroll event at specified coordinates with a given delta.",
			Vector<String>{ "x", "number", "y", "number", "delta", "number" }, Vector<String>{ "x", "y" });
	add_schema("inject_gesture", "Injects high-level touch gestures like pinch or swipe into the engine.",
			Vector<String>{ "type", "string", "params", "object" }, Vector<String>{ "type" });
	add_schema("inject_gamepad", "Simulates joypad events including button presses and axis motions.",
			Vector<String>{ "device", "number", "type", "string", "index", "number", "value", "number", "pressed", "boolean" }, Vector<String>{ "type" });

	current_category = "profiling_tools";
	is_core = false;
	add_schema("get_performance_monitors", "Retrieves performance monitors (FPS, frame time, memory, rendering, physics, navigation). Accepts target ('game' or 'editor'; defaults to 'game' while a game runs) and always reports measured_process.",
			Vector<String>{ "category", "string", "target", "string" }, Vector<String>{});
	add_schema("get_editor_performance", "Retrieves a compact performance overview. Defaults target to 'editor' (accepts 'game' or 'editor') and reports measured_process.",
			Vector<String>{ "target", "string" }, Vector<String>{});
	add_schema("profiling_detect_bottlenecks", "Analyzes performance counters for common bottlenecks. Accepts target ('game' or 'editor'; defaults to 'game' while a game runs) and reports measured_process.",
			Vector<String>{ "target", "string" }, Vector<String>{});
	add_schema("profiling_monitor", "Compares performance counters against caller-provided thresholds. Accepts target ('game' or 'editor'; defaults to 'game' while a game runs) and reports measured_process.",
			Vector<String>{ "fps_min", "number", "frame_time_max_ms", "number", "memory_max_mb", "number", "draw_calls_max", "number", "target", "string" }, Vector<String>{});
	add_schema("crash_list_local", "Lists waiting local crash reports on disk (id, kind, build, scene, date, state). source must be 'project' (default, user://crashes) or 'editor' (editor crash dir) with strict separation.",
			Vector<String>{ "source", "string" }, Vector<String>{});
	add_schema("crash_read_local", "Reads a local crash report's redacted metadata and redacted log tail using crash_reporter's redactor. Never returns minidump bytes and never auto-uploads.",
			Vector<String>{ "id", "string", "source", "string", "log_tail_kb", "number" }, Vector<String>{ "id" });
	add_schema("telemetry_status", "Reports crash_reporter and analytics built-in flags, consent state, upload mode, queue size, pending local crashes, last service response, and missing settings.",
			Vector<String>{}, Vector<String>{});
	add_schema("runtime_perf_capture", "Records every frame inside the running game process for duration_sec/duration_ms (with optional timed inputs). Returns p50/p95/p99/max frame time, hitches with timestamp/scene/script functions/nearby errors, and a #210/#211-compatible 402-bucket histogram. Refuses to fall back to the editor when no game runs.",
			Vector<String>{ "duration_sec", "number", "duration_ms", "number", "seconds", "number", "inputs", "array", "hitch_threshold_ms", "number", "budget_ms", "number", "profile_scripts", "boolean", "top_functions", "number", "label", "string", "target", "string" }, Vector<String>{}, "optional");
	add_schema("runtime_perf_compare", "Compares two runtime_perf_capture results side by side (by capture_id strings or capture objects) with p50/p95/p99/max/hitch deltas and a verdict.",
			Vector<String>{ "before", "any", "after", "any", "before_id", "string", "after_id", "string", "baseline", "any", "candidate", "any" }, Vector<String>{});
	add_schema("profiler_capture", "Profiles GDScript/script functions in the running game process and returns top functions plus slowest frames with per-frame script timings. Requires a running game.",
			Vector<String>{ "duration_sec", "number", "duration_ms", "number", "seconds", "number", "top_n", "number", "hitch_threshold_ms", "number", "inputs", "array", "label", "string", "target", "string" }, Vector<String>{}, "optional");

	current_category = "export_tools";
	is_core = false;
	add_schema("list_export_presets", "Reads and returns all export presets from export_presets.cfg.",
			Vector<String>{}, Vector<String>{});
	add_schema("export_project", "Runs a headless export and returns the process exit status and export path.",
			Vector<String>{ "preset_index", "number", "preset_name", "string", "debug", "boolean" }, Vector<String>{}, "required");
	add_schema("export_smoke", "Launches an exported binary for a bounded interval and returns exit status, timeout, and the output tail.",
			Vector<String>{ "path", "string", "timeout_ms", "number" }, Vector<String>{ "path" }, "required");
	add_schema("export_release", "Exports the project using the release preset.",
			Vector<String>{ "preset_name", "string", "preset_index", "number" }, Vector<String>{}, "required");
	add_schema("export_debug", "Exports the project using the debug preset.",
			Vector<String>{ "preset_name", "string", "preset_index", "number" }, Vector<String>{}, "required");
	add_schema("export_custom", "Exports the project with explicit debug/release selection.",
			Vector<String>{ "preset_name", "string", "preset_index", "number", "debug", "boolean" }, Vector<String>{}, "required");
	add_schema("get_export_info", "Returns metadata regarding absolute template directions and binary configurations.",
			Vector<String>{}, Vector<String>{});
	add_schema("list_android_devices", "Lists Android devices visible to adb.",
			Vector<String>{}, Vector<String>{}, "required");
	add_schema("get_android_preset_info", "Reads Android export preset metadata.",
			Vector<String>{ "preset_name", "string", "preset_index", "number" }, Vector<String>{});
	add_schema("deploy_to_android", "Exports, installs, and optionally launches an Android build through adb.",
			Vector<String>{ "preset_name", "string", "preset_index", "number", "device_serial", "string", "debug", "boolean", "skip_export", "boolean", "launch", "boolean" }, Vector<String>{}, "required");
	add_schema("export_patch_pck", "Packs project files newer than a base pack, or an explicit file list, into a patch PCK.",
			Vector<String>{ "output", "string", "base_pack", "string", "files", "array" }, Vector<String>{ "output" });

	current_category = "batch_tools";
	is_core = false;
	add_schema("find_nodes_by_type", "Recursively scans a scene hierarchy looking for class type matches.",
			Vector<String>{ "type", "string", "recursive", "boolean" }, Vector<String>{ "type" });
	add_schema("find_signal_connections", "Collects connections and signal maps spanning a particular node criteria.",
			Vector<String>{ "signal_name", "string", "node_path", "string" }, Vector<String>{});
	add_schema("batch_set_property", "Finds nodes of a class and assigns a batch property mutation dynamically.",
			Vector<String>{ "type", "string", "property", "string", "value", "any" }, Vector<String>{ "type", "property", "value" });
	add_schema("batch_add_nodes", "Adds multiple nodes to the currently edited scene in one call.",
			Vector<String>{ "nodes", "array" }, Vector<String>{ "nodes" });
	add_schema("batch_execute", "Executes multiple JustAMCP tools sequentially with virtual scene pre-validation, dry_run, strict mode, and structured rollback_scope/left_state reporting.",
			Vector<String>{ "steps", "array", "stop_on_error", "boolean", "stop_on_failure", "boolean", "undo_on_error", "boolean", "rollback_on_failure", "boolean", "dry_run", "boolean", "strict", "boolean", "transaction", "boolean" }, Vector<String>{ "steps" }, "optional");
	add_schema("find_node_references", "Searches file system recursively for reference nodes by string pattern.",
			Vector<String>{ "pattern", "string" }, Vector<String>{ "pattern" });
	add_schema("cross_scene_set_property", "Modifies properties identically across scene files matching parameters saving changes into file system.",
			Vector<String>{ "type", "string", "property", "string", "value", "any", "path_filter", "string", "exclude_addons", "boolean", "max_results", "number" }, Vector<String>{ "type", "property", "value" });
	add_schema("get_scene_dependencies", "Interrogates internal Godot dependencies structure string paths via ResourceLoader.",
			Vector<String>{ "path", "string" }, Vector<String>{ "path" });

	current_category = "script_tools";
	is_core = false;
	add_schema("list_scripts", "Locates .gd, .cs, .gdshader scripts within the project hierarchy.",
			Vector<String>{ "path", "string", "recursive", "boolean", "max_results", "number" }, Vector<String>{});
	add_schema("read_script", "Fetches source text directly from a godot script file.",
			Vector<String>{ "path", "string" }, Vector<String>{ "path" });
	add_schema("create_script", "Writes a script file providing a default extending template out of the box. .gd content is refused unless it compiles. validate defaults to true. .cs is written as given.",
			Vector<String>{ "path", "string", "content", "string", "extends", "string", "class_name", "string", "validate", "boolean" }, Vector<String>{ "path" });
	add_schema("edit_script", "Modifies an existing script intelligently mapping regex replacements or direct injection. .gd writes are refused unless the result compiles. validate defaults to true.",
			Vector<String>{ "path", "string", "content", "string", "insert_at_line", "number", "text", "string", "replacements", "array", "validate", "boolean" }, Vector<String>{ "path" });
	add_schema("attach_script", "Binds a target Godot Resource Script onto a Scene Node dynamically.",
			Vector<String>{ "node_path", "string", "script_path", "string" }, Vector<String>{ "node_path", "script_path" });
	add_schema("delete_script", "Deletes a script file from the project.",
			Vector<String>{ "path", "string" }, Vector<String>{ "path" });
	add_schema("detach_script", "Removes a script from a node in the currently edited scene.",
			Vector<String>{ "node_path", "string" }, Vector<String>{ "node_path" });
	add_schema("get_open_scripts", "Maps what files are actively opened within Godot's script editor GUI.",
			Vector<String>{}, Vector<String>{});
	add_schema("open_script_in_editor", "Opens a script in the editor script workspace.",
			Vector<String>{ "path", "string", "line", "number" }, Vector<String>{ "path" });
	add_schema("get_script_errors", "Returns lightweight script validation error information.",
			Vector<String>{ "path", "string" }, Vector<String>{ "path" });
	add_schema("search_in_scripts", "Searches project script files for a literal string.",
			Vector<String>{ "path", "string", "pattern", "string" }, Vector<String>{ "pattern" });
	add_schema("find_script_symbols", "Extracts classes, functions, variables, signals, constants, and enum symbols from scripts.",
			Vector<String>{ "path", "string" }, Vector<String>{});
	add_schema("patch_script", "Patches a script by replacing or inserting around an anchor. .gd writes are refused unless the result compiles. validate defaults to true.",
			Vector<String>{ "path", "string", "anchor", "string", "search", "string", "replacement", "string", "replace", "string", "insert_before", "string", "insert_after", "string", "validate", "boolean" }, Vector<String>{ "path" });
	add_schema("validate_script", "Compiles a GDScript implicitly returning if valid or syntax errors mapped out.",
			Vector<String>{ "path", "string" }, Vector<String>{ "path" });

	current_category = "node_tools";
	is_core = false;
	add_schema("node_add", "Spawns a godot node natively onto a target structural anchor.",
			Vector<String>{ "type", "string", "parent_path", "string", "name", "string", "properties", "object" }, Vector<String>{ "type" });
	add_schema("node_delete", "Removes a godot node structural anchor.",
			Vector<String>{ "node_path", "string" }, Vector<String>{ "node_path" });
	add_schema("node_duplicate", "Clones a node struct into the scene graph dynamically.",
			Vector<String>{ "node_path", "string", "name", "string" }, Vector<String>{ "node_path" });
	add_schema("node_move", "Alters structural ownership hierarchy within the Scene Tree.",
			Vector<String>{ "node_path", "string", "new_parent_path", "string" }, Vector<String>{ "node_path", "new_parent_path" });
	add_schema("node_update_property", "Explicitly manages individual Variant properties assigned onto a node.",
			Vector<String>{ "node_path", "string", "property", "string", "value", "any" }, Vector<String>{ "node_path", "property", "value" });
	add_schema("node_get_properties", "Interrogates internal parameters within Node bindings structurally.",
			Vector<String>{ "node_path", "string", "category", "string" }, Vector<String>{ "node_path" });
	add_schema("node_add_resource", "Assigns a Resource onto a live node or a scene file node. resource_type may be a class name or load:res://path.",
			Vector<String>{ "node_path", "string", "property", "string", "property_path", "string", "resource_type", "string", "resource_properties", "object", "properties", "object", "file_path", "string" }, Vector<String>{ "node_path", "property", "resource_type" });
	add_schema("node_set_anchor_preset", "Enables UI layout modifications bound towards native godot PRESET flags.",
			Vector<String>{ "node_path", "string", "preset", "string", "keep_offsets", "boolean" }, Vector<String>{ "node_path", "preset" });
	add_schema("node_rename", "Edits node semantic names directly within godot structures.",
			Vector<String>{ "node_path", "string", "new_name", "string" }, Vector<String>{ "node_path", "new_name" });
	add_schema("node_connect_signal", "Binds callable events between source nodes bounding into target instances natively.",
			Vector<String>{ "source_path", "string", "signal_name", "string", "target_path", "string", "method_name", "string" }, Vector<String>{ "source_path", "signal_name", "target_path", "method_name" });
	add_schema("node_disconnect_signal", "Snaps off existing bounding callable events recursively mapped over nodes.",
			Vector<String>{ "source_path", "string", "signal_name", "string", "target_path", "string", "method_name", "string" }, Vector<String>{ "source_path", "signal_name", "target_path", "method_name" });
	add_schema("node_get_groups", "Aggregates internal Godot Groups strings assigned over standard instances.",
			Vector<String>{ "node_path", "string" }, Vector<String>{ "node_path" });
	add_schema("node_set_groups", "Mutates overlapping assignment instances mapped per godot string node groups.",
			Vector<String>{ "node_path", "string", "groups", "array" }, Vector<String>{ "node_path", "groups" });
	add_schema("node_find_in_group", "Provides lookup access globally towards Godot instance sets natively spanning specific groups.",
			Vector<String>{ "group", "string" }, Vector<String>{ "group" });

	current_category = "audio_tools";
	is_core = false;
	add_schema("get_audio_bus_layout", "Returns native godot AudioServer state containing all available buses and their effects.",
			Vector<String>{}, Vector<String>{});
	add_schema("add_audio_bus", "Binds a new structural audio bus dynamically into the godot runtime.",
			Vector<String>{ "name", "string", "at_position", "number", "volume_db", "number", "send", "string", "solo", "boolean", "mute", "boolean" }, Vector<String>{ "name" });
	add_schema("set_audio_bus", "Modifies specific index Godot audio buses layout.",
			Vector<String>{ "name", "string", "volume_db", "number", "solo", "boolean", "mute", "boolean", "bypass_effects", "boolean", "send", "string", "rename", "string" }, Vector<String>{ "name" });
	add_schema("add_audio_bus_effect", "Maps Godot AudioEffects via reflection bridging directly onto buses.",
			Vector<String>{ "bus", "string", "effect_type", "string", "params", "object", "at_position", "number" }, Vector<String>{ "bus", "effect_type" });
	add_schema("add_audio_player", "Injects structural AudioStreamPlayer instances directly mapped inside Godot trees.",
			Vector<String>{ "node_path", "string", "name", "string", "type", "string", "stream", "string", "volume_db", "number", "bus", "string", "autoplay", "boolean", "max_distance", "number", "attenuation", "number", "attenuation_model", "number", "unit_size", "number" }, Vector<String>{ "node_path", "name" });
	add_schema("audio_get_players_info", "Returns hierarchical node maps wrapping natively instantiated stream wrappers.",
			Vector<String>{ "node_path", "string" }, Vector<String>{ "node_path" });

	current_category = "input_tools";
	is_core = false;
	add_schema("simulate_key", "Injects an InputEventKey into the running game.",
			Vector<String>{ "keycode", "string", "pressed", "boolean", "shift", "boolean", "ctrl", "boolean", "alt", "boolean" }, Vector<String>{ "keycode" });
	add_schema("simulate_mouse_click", "Mocks native godot InputEventMouseButton bounding structurally across OS IPC streams.",
			Vector<String>{ "button", "number", "pressed", "boolean", "double_click", "boolean", "auto_release", "boolean", "x", "number", "y", "number" }, Vector<String>{});
	add_schema("simulate_mouse_move", "Mocks native godot InputEventMouseMotion translating structural frames over OS IPC streams.",
			Vector<String>{ "x", "number", "y", "number", "relative_x", "number", "relative_y", "number", "button_mask", "number", "unhandled", "boolean" }, Vector<String>{});
	add_schema("simulate_action", "Triggers artificial input action payloads universally mimicking defined map shortcuts across states natively.",
			Vector<String>{ "action", "string", "pressed", "boolean", "strength", "number" }, Vector<String>{ "action" });
	add_schema("simulate_touch", "Mocks screen touch interactions passing accurate index, position, and tap evaluation vectors cleanly bypassing OS screens.",
			Vector<String>{ "action", "string", "position", "object", "x", "number", "y", "number", "pressed", "boolean", "double_tap", "boolean", "index", "number" }, Vector<String>{});
	add_schema("simulate_gamepad", "Fakes joypad signals pushing button index/pressure or axis overrides for active game controller states.",
			Vector<String>{ "device", "number", "button_index", "number", "button", "number", "axis", "number", "axis_value", "number", "pressed", "boolean", "pressure", "number" }, Vector<String>{});
	add_schema("wait_for_signal", "Arms a signal watch and flushes the message queue until the signal arrives or the frame budget ends. This does not start a nested frame.",
			Vector<String>{ "node_path", "string", "signal", "string", "frames", "number" }, Vector<String>{ "node_path", "signal" });
	add_schema("simulate_sequence", "Injects an array of input events into the running game.",
			Vector<String>{ "events", "array", "frame_delay", "number" }, Vector<String>{ "events" });
	add_schema("input_record", "Start listening over input sequence frame loops saving complex vectors natively capturing user simulations optimally.",
			Vector<String>{ "state", "boolean" }, Vector<String>{ "state" });
	add_schema("input_replay", "Streams input buffer traces driving Godot inputs mapped deterministically accurately replaying test routines safely.",
			Vector<String>{ "sequence_buffer_id", "string" }, Vector<String>{ "sequence_buffer_id" });

	current_category = "particle_tools";
	is_core = false;
	add_schema("create_particles", "Instantiates a new particle emitter structure onto a godot node.",
			Vector<String>{ "parent_path", "string", "name", "string", "is_3d", "boolean", "amount", "number", "lifetime", "number", "one_shot", "boolean", "explosiveness", "number", "randomness", "number", "emitting", "boolean" }, Vector<String>{ "parent_path" });
	add_schema("set_particle_material", "Modifies inner Godot struct material values bounding Godot Variant types for particles.",
			Vector<String>{ "node_path", "string", "direction", "any", "spread", "number", "initial_velocity_min", "number", "initial_velocity_max", "number", "gravity", "any", "scale_min", "number", "scale_max", "number", "color", "string", "emission_shape", "string", "emission_sphere_radius", "number", "emission_box_extents", "any", "emission_ring_radius", "number", "emission_ring_inner_radius", "number", "emission_ring_height", "number" }, Vector<String>{ "node_path" });
	add_schema("set_particle_color_gradient", "Maps linear stop structs against color configurations into a proper GradientTexture1D resource natively.",
			Vector<String>{ "node_path", "string", "stops", "array" }, Vector<String>{ "node_path", "stops" });
	add_schema("apply_particle_preset", "Wraps multiple set calls interpolating variables representing default high quality VFX presets.",
			Vector<String>{ "node_path", "string", "preset", "string" }, Vector<String>{ "node_path", "preset" });
	add_schema("get_particle_info", "Interrogates godot nodes returning hierarchical configuration state back to the MCP stream.",
			Vector<String>{ "node_path", "string" }, Vector<String>{ "node_path" });

	current_category = "physics_tools";
	is_core = false;
	add_schema("setup_collision", "Spawns and attaches native 2D/3D collision boundaries onto physical rigid bodies dynamically.",
			Vector<String>{ "node_path", "string", "shape", "string", "dimension", "string", "width", "number", "height", "number", "depth", "number", "radius", "number", "disabled", "boolean", "one_way_collision", "boolean" }, Vector<String>{ "node_path", "shape" });
	add_schema("set_physics_layers", "Controls implicit bitmask configurations assigning node interaction overlap flags natively.",
			Vector<String>{ "node_path", "string", "layer", "number", "mask", "number" }, Vector<String>{ "node_path" });
	add_schema("get_physics_layers", "Reads intrinsic properties parsing bitmask configurations exposing layers visually.",
			Vector<String>{ "node_path", "string" }, Vector<String>{ "node_path" });
	add_schema("add_raycast", "Instantiates native Godot RayCast queries pointing into logical coordinate targets asynchronously bounds.",
			Vector<String>{ "parent_path", "string", "name", "string", "dimension", "string", "target_position", "object", "enabled", "boolean", "collision_mask", "number" }, Vector<String>{ "parent_path" });
	add_schema("setup_physics_body", "Allocates pure native Object implementations defining Physics bodies bounds (Area, Character, Rigid).",
			Vector<String>{ "parent_path", "string", "body_type", "string", "name", "string", "dimension", "string", "collision_layer", "number", "collision_mask", "number" }, Vector<String>{ "parent_path", "body_type" });
	add_schema("get_collision_info", "Walks a sub-hierarchy scraping Godot shape configurations for runtime representations.",
			Vector<String>{ "node_path", "string" }, Vector<String>{ "node_path" });
	add_schema("validate_physics_setup", "Validates character and platform collision masks, shapes, and TileSet physics layers in a scene file.",
			Vector<String>{ "file_path", "string", "character_nodes", "array", "platform_nodes", "array" }, Vector<String>{ "file_path" });

	current_category = "scene3d_tools";
	is_core = false;
	add_schema("add_mesh_instance", "Mints and injects a MeshInstance3D primitive directly into Godot Scene tree natively.",
			Vector<String>{ "parent_path", "string", "name", "string", "mesh_type", "string", "mesh_file", "string", "mesh_properties", "object", "position", "any", "rotation", "any", "scale", "any" }, Vector<String>{ "parent_path" });
	add_schema("setup_lighting", "Configures high performance Godot lights (SpotLight3D, OmniLight3D, DirectionalLight3D) dynamically into the tree.",
			Vector<String>{ "parent_path", "string", "name", "string", "light_type", "string", "preset", "string", "color", "any", "energy", "number", "shadows", "boolean", "range", "number", "attenuation", "number", "spot_angle", "number", "spot_angle_attenuation", "number", "position", "any", "rotation", "any" }, Vector<String>{ "parent_path" });
	add_schema("set_material_3d", "Assigns and computes real-time StandardMaterial3D configurations over Godot primitive and loaded meshes.",
			Vector<String>{ "node_path", "string", "surface_index", "number", "albedo_color", "any", "albedo_texture", "string", "metallic", "number", "roughness", "number", "metallic_texture", "string", "roughness_texture", "string", "normal_texture", "string", "emission", "any", "emission_color", "any", "emission_energy", "number", "emission_texture", "string", "transparency", "any", "cull_mode", "any" }, Vector<String>{ "node_path" });
	add_schema("setup_environment", "Allocates rendering environments over Godot bindings (SSAO, SSR, SDFGI, Glow, Fog).",
			Vector<String>{ "parent_path", "string", "name", "string", "node_path", "string", "background_mode", "string", "background_color", "any", "sky", "object", "ambient_light_color", "any", "ambient_light_energy", "number", "ambient_light_source", "any", "tonemap_mode", "any", "tonemap_exposure", "number", "tonemap_white", "number", "fog_enabled", "boolean", "fog_light_color", "any", "fog_density", "number", "fog_light_energy", "number", "glow_enabled", "boolean", "glow_intensity", "number", "glow_strength", "number", "glow_bloom", "number", "ssao_enabled", "boolean", "ssao_radius", "number", "ssao_intensity", "number", "ssr_enabled", "boolean", "ssr_max_steps", "number", "ssr_fade_in", "number", "ssr_fade_out", "number", "sdfgi_enabled", "boolean" }, Vector<String>{ "parent_path" });
	add_schema("setup_camera_3d", "Allocates viewport Camera3D projection mapping native structural properties inside godot runtime.",
			Vector<String>{ "parent_path", "string", "name", "string", "node_path", "string", "projection", "string", "fov", "number", "size", "number", "near", "number", "far", "number", "cull_mask", "number", "current", "boolean", "position", "any", "rotation", "any", "look_at", "any", "environment_path", "string" }, Vector<String>{ "parent_path" });
	add_schema("add_gridmap", "Mints and instantiates Godot high performance GridMap bounding memory grids locally.",
			Vector<String>{ "parent_path", "string", "name", "string", "node_path", "string", "mesh_library_path", "string", "cell_size", "any", "position", "any", "cells", "array" }, Vector<String>{ "parent_path" });
	add_schema("scene3d_render_probe", "Reports whether Node3D instances are visible, inside the editor camera frustum, on the camera cull mask, and how their material cull mode is set.",
			Vector<String>{ "node_path", "string", "limit", "number" }, Vector<String>{});
	add_schema("scene3d_set_debug_draw", "Sets the 3D editor viewport debug draw mode.",
			Vector<String>{ "mode", "string", "index", "number" }, Vector<String>{ "mode" });

	current_category = "shader_tools";
	is_core = false;
	add_schema("create_shader", "Mints blank Godot Shader files injecting standard structure for canvas_item, script, and spatial types.",
			Vector<String>{ "path", "string", "content", "string", "shader_type", "string" }, Vector<String>{ "path" });
	add_schema("read_shader", "Loads string source buffers straight out from .gdshader files dynamically mapped in file system.",
			Vector<String>{ "path", "string" }, Vector<String>{ "path" });
	add_schema("edit_shader", "Provides file patching replacing code strings directly inside the Shader Resource loading path.",
			Vector<String>{ "path", "string", "content", "string", "replacements", "array" }, Vector<String>{ "path" });
	add_schema("assign_shader_material", "Mints native generic ShaderMaterial instances binding active .gdshader onto target nodes.",
			Vector<String>{ "node_path", "string", "shader_path", "string" }, Vector<String>{ "node_path", "shader_path" });
	add_schema("set_shader_param", "Reflective native evaluation bounding GDScript variable evaluation parsing shader uniforms natively.",
			Vector<String>{ "node_path", "string", "param", "string", "value", "any" }, Vector<String>{ "node_path", "param" });
	add_schema("get_shader_params", "Extracts Blazium shader variables directly from Inspector metadata representations natively.",
			Vector<String>{ "node_path", "string" }, Vector<String>{ "node_path" });
	add_schema("validate_shader", "Compiles shader source code or a .gdshader file in memory without writing to disk, returning any syntax or type error with line number.",
			Vector<String>{ "path", "string", "code", "string", "is_include", "boolean" }, Vector<String>{});
	add_schema("visual_shader_edit", "Applies atomic graph edits (add_node, remove_node, connect, disconnect, set_node_property, set_mode) to a VisualShader in memory, validates generated shader code, and only saves if compilation succeeds.",
			Vector<String>{ "path", "string", "operations", "array", "create_if_missing", "boolean", "mode", "string" }, Vector<String>{ "path", "operations" });

	current_category = "theme_tools";
	is_core = false;
	add_schema("create_theme", "Generates a new Theme resource struct caching visual configuration layouts natively.",
			Vector<String>{ "path", "string", "default_font_size", "number" }, Vector<String>{ "path" });
	add_schema("set_control_theme_color", "Injects property mappings explicitly setting color maps inside control nodes.",
			Vector<String>{ "node_path", "string", "name", "string", "color", "string", "theme_type", "string" }, Vector<String>{ "node_path", "name", "color" });
	add_schema("set_theme_constant", "Maps godot uniform parameter spacings assigning values inside active nodes.",
			Vector<String>{ "node_path", "string", "name", "string", "value", "number" }, Vector<String>{ "node_path", "name" });
	add_schema("set_control_theme_font_size", "Overrides localized godot font sizes overriding global default assignments.",
			Vector<String>{ "node_path", "string", "name", "string", "size", "number" }, Vector<String>{ "node_path", "name" });
	add_schema("set_theme_stylebox", "Constructs standard StyleBoxFlat representations drawing boundaries over Control structures natively.",
			Vector<String>{ "node_path", "string", "name", "string", "bg_color", "string", "border_color", "string", "border_width", "number", "corner_radius", "number", "padding", "number" }, Vector<String>{ "node_path", "name" });
	add_schema("setup_control", "Automates standard Godot UI control flag assignments applying layout layouts.",
			Vector<String>{ "node_path", "string", "anchor_preset", "string", "min_size", "string", "size_flags_h", "string", "size_flags_v", "string", "margins", "object", "separation", "number", "grow_h", "string", "grow_v", "string" }, Vector<String>{ "node_path" });
	add_schema("get_theme_info", "Interrogates godot Inspector bindings wrapping metadata and dynamic lists natively.",
			Vector<String>{ "node_path", "string" }, Vector<String>{ "node_path" });

	current_category = "tilemap_tools";
	is_core = false;
	add_schema("tilemap_set_cell", "Sets a cell on a live or file-based TileMap or TileMapLayer.",
			Vector<String>{ "node_path", "string", "file_path", "string", "layer", "number", "x", "number", "y", "number", "source_id", "number", "atlas_x", "number", "atlas_y", "number", "alternative", "number" }, Vector<String>{ "node_path" });
	add_schema("tilemap_fill_rect", "Fills a rectangle on a TileMap or TileMapLayer. Accepts x/y/width/height or x1/y1/x2/y2.",
			Vector<String>{ "node_path", "string", "file_path", "string", "layer", "number", "x", "number", "y", "number", "width", "number", "height", "number", "x1", "number", "y1", "number", "x2", "number", "y2", "number", "source_id", "number", "atlas_x", "number", "atlas_y", "number", "alternative", "number" }, Vector<String>{ "node_path" });
	add_schema("tilemap_get_cell", "Reads one cell from a live or file-based TileMap or TileMapLayer.",
			Vector<String>{ "node_path", "string", "file_path", "string", "layer", "number", "x", "number", "y", "number" }, Vector<String>{ "node_path" });
	add_schema("tilemap_clear", "Clears cells on a live or file-based TileMap layer or TileMapLayer.",
			Vector<String>{ "node_path", "string", "file_path", "string", "layer", "number" }, Vector<String>{ "node_path" });
	add_schema("tilemap_get_info", "Reads TileSet sources, used_rect, pixel_bounds, physics layers, and optional cells/ASCII from a TileMap or TileMapLayer.",
			Vector<String>{ "node_path", "string", "tilemap_node", "string", "file_path", "string", "layer", "number", "include_cells", "boolean", "ascii", "boolean", "region", "object", "tileset_only", "boolean" }, Vector<String>{ "node_path" });
	add_schema("tilemap_get_used_cells", "Lists used cells from a live or file-based TileMap or TileMapLayer.",
			Vector<String>{ "node_path", "string", "file_path", "string", "layer", "number", "max_count", "number" }, Vector<String>{ "node_path" });
	add_schema("tilemap_draw_h_line", "Draws a horizontal tile line on a TileMap or TileMapLayer.",
			Vector<String>{ "node_path", "string", "file_path", "string", "layer", "number", "x", "number", "y", "number", "length", "number", "source_id", "number", "atlas_x", "number", "atlas_y", "number", "alternative", "number" }, Vector<String>{ "node_path", "length" });
	add_schema("tilemap_draw_v_line", "Draws a vertical tile line on a TileMap or TileMapLayer.",
			Vector<String>{ "node_path", "string", "file_path", "string", "layer", "number", "x", "number", "y", "number", "length", "number", "source_id", "number", "atlas_x", "number", "atlas_y", "number", "alternative", "number" }, Vector<String>{ "node_path", "length" });
	add_schema("tilemap_draw_stairs", "Draws a stair-step tile path on a TileMap or TileMapLayer. direction is up or down.",
			Vector<String>{ "node_path", "string", "file_path", "string", "layer", "number", "x", "number", "y", "number", "length", "number", "direction", "string", "source_id", "number", "atlas_x", "number", "atlas_y", "number", "alternative", "number" }, Vector<String>{ "node_path", "length" });
	add_schema("tilemap_erase_rect", "Erases a rectangle of tiles on a TileMap or TileMapLayer.",
			Vector<String>{ "node_path", "string", "file_path", "string", "layer", "number", "x", "number", "y", "number", "width", "number", "height", "number", "x1", "number", "y1", "number", "x2", "number", "y2", "number" }, Vector<String>{ "node_path" });
	add_schema("tilemap_configure_atlas", "Creates or updates a TileSetAtlasSource on a TileMap or TileMapLayer and creates every atlas cell.",
			Vector<String>{ "node_path", "string", "file_path", "string", "texture_path", "string", "tile_size_x", "number", "tile_size_y", "number", "separation_x", "number", "separation_y", "number", "source_id", "number", "physics_collision_layer", "number", "physics_collision_mask", "number", "add_collision_shapes", "boolean" }, Vector<String>{ "node_path", "texture_path" });
	add_schema("validate_tilemap_structure", "Validates TileMap or TileMapLayer cell counts, continuity, and bounds.",
			Vector<String>{ "node_path", "string", "file_path", "string", "layer", "number", "checks", "object", "tile_count", "number" }, Vector<String>{ "node_path" });

	current_category = "project_tools";
	is_core = false;
	add_schema("project_map_project", "Crawls the physical file system mapping GdScript inheritance, signal connectors, and resource preloads structural graphs natively.",
			Vector<String>{ "root", "string", "include_addons", "boolean", "lod", "number", "max_results", "number" }, Vector<String>{});
	add_schema("project_map_scenes", "Parses .tscn scene tree representations identifying node types and resource dependencies across scene graphs natively.",
			Vector<String>{ "root", "string", "include_addons", "boolean", "max_results", "number" }, Vector<String>{});
	add_schema("project_list_settings", "Queries active Godot ProjectSettings dumping categorized key-value pairs with serialization logic.",
			Vector<String>{ "category", "string", "max_results", "number", "cursor", "string" }, Vector<String>{});
	add_schema("project_update_settings", "Persists localized Godot ProjectSettings mapping dynamic dictionaries onto global configuration buffers recursively.",
			Vector<String>{ "settings", "object" }, Vector<String>{ "settings" });
	add_schema("project_manage_autoloads", "Automates Godot Autoload registrations minting or deleting global project singletons dynamically.",
			Vector<String>{ "operation", "string", "name", "string", "path", "string" }, Vector<String>{ "operation" });
	add_schema("project_get_collision_layers", "Dumps named Godot physics layers extracting user-defined metadata from ProjectSettings configuration natively.",
			Vector<String>{}, Vector<String>{});
	add_schema("read_file", "Reads a res:// or user:// text file with numbered lines. Directories are listed the same way as read_directory.",
			Vector<String>{ "file_path", "string", "path", "string", "start_line", "number", "max_lines", "number", "offset", "number", "limit", "number" }, Vector<String>{ "file_path" }, "forbidden", "worker");
	add_schema("read_directory", "Lists a sandboxed res:// or user:// directory with offset/limit pagination.",
			Vector<String>{ "file_path", "string", "path", "string", "offset", "number", "limit", "number" }, Vector<String>{ "file_path" }, "forbidden", "worker");
	add_schema("create_file", "Creates a sandboxed res:// or user:// file.",
			Vector<String>{ "file_path", "string", "path", "string", "content", "string", "overwrite", "boolean" }, Vector<String>{ "file_path", "content" });
	add_schema("edit_file", "Replaces a unique search_text occurrence in a sandboxed project file.",
			Vector<String>{ "file_path", "string", "path", "string", "search_text", "string", "replace_text", "string", "search", "string", "replace", "string" }, Vector<String>{ "file_path", "search_text" });
	add_schema("move_file", "Moves a sandboxed res:// or user:// file.",
			Vector<String>{ "from", "string", "to", "string", "file_path", "string", "destination", "string" }, Vector<String>{ "from", "to" });
	add_schema("copy_file", "Copies a sandboxed res:// or user:// file. Refuses overwrite unless overwrite=true.",
			Vector<String>{ "from", "string", "to", "string", "file_path", "string", "destination", "string", "overwrite", "boolean" }, Vector<String>{ "from", "to" });
	add_schema("delete_file", "Deletes a sandboxed res:// or user:// file.",
			Vector<String>{ "file_path", "string", "path", "string" }, Vector<String>{ "file_path" });

	current_category = "asset_tools";
	is_core = false;
	add_schema("asset_generate_2d_asset", "Renders raw SVG code directly into Godot Image instances saving PNG assets to disk and scanning filesystem repositories natively.",
			Vector<String>{ "svg_code", "string", "filename", "string", "save_path", "string", "scale", "number" }, Vector<String>{ "svg_code", "filename" });
	add_schema("save_pixel_art", "Writes a sandboxed PNG (path or base64) to res://assets/generated/ plus optional metadata JSON. Does not call hosted image generation.",
			Vector<String>{ "path", "string", "source_path", "string", "filename", "string", "png_base64", "string", "metadata", "object" }, Vector<String>{});
	add_schema("asset_lib_search", "Searches the Asset Library repository configured in Editor Settings.",
			Vector<String>{ "query", "string", "filter", "string", "max_results", "number" }, Vector<String>{});
	add_schema("asset_lib_info", "Reads one Asset Library entry by id from the configured repository.",
			Vector<String>{ "asset_id", "number", "id", "number" }, Vector<String>{});
	add_schema("asset_lib_install", "Downloads an Asset Library entry and extracts it inside the open project.",
			Vector<String>{ "asset_id", "number", "id", "number", "destination", "string" }, Vector<String>{});
	add_schema("extract_zip", "Extracts a sandboxed res:// or user:// zip into a sandboxed destination. Does not download and does not spawn a process.",
			Vector<String>{ "zip_path", "string", "destination", "string" }, Vector<String>{ "zip_path", "destination" });

	current_category = "blueprint_tools";
	is_core = false;
	add_schema("blueprint_create_particle_preset", "Applies high-level ParticleProcessMaterial blueprints (fire, smoke, explosion, etc.) including automated Gradient and QuadMesh setup.",
			Vector<String>{ "path", "string", "preset", "string", "is_3d", "boolean" }, Vector<String>{ "path", "preset" });
	add_schema("blueprint_create_material_preset", "Applies curated StandardMaterial3D blueprints (metal, glass, emissive, etc.) to target MeshInstance or Material nodes.",
			Vector<String>{ "path", "string", "preset", "string" }, Vector<String>{ "path", "preset" });
	add_schema("blueprint_setup_camera_preset", "Configures Camera2D or Camera3D nodes for specific gameplay paradigms (top-down, platformer, cinematic, action).",
			Vector<String>{ "path", "string", "preset", "string" }, Vector<String>{ "path", "preset" });

	current_category = "draw_tools";
	is_core = false;
	add_schema("control_draw_recipe", "Stores and executes ordered CanvasItem draw operations on target Control nodes utilizing an embedded dynamic script natively.",
			Vector<String>{ "path", "string", "ops", "array", "clear_existing", "boolean" }, Vector<String>{ "path", "ops" });

	current_category = "environment_tools";
	is_core = false;
	add_schema("environment_create", "Creates a complex Environment (+ optional Sky + ProceduralSkyMaterial) chain and assigns it to a WorldEnvironment node via presets.",
			Vector<String>{ "path", "string", "preset", "string", "sky", "boolean" }, Vector<String>{ "path" });

	current_category = "analysis_tools";
	is_core = false;
	add_schema("find_unused_resources", "Traverses physical file system mapping orphaned godot assets unused by .tscn scenes automatically.",
			Vector<String>{ "path", "string", "include_addons", "boolean" }, Vector<String>{});
	add_schema("analyze_signal_flow", "Dumps all complex recursive callable/signal graphs connecting dynamically natively.",
			Vector<String>{ "max_nodes", "number" }, Vector<String>{});
	add_schema("analyze_scene_complexity", "Counts bounds estimating tree node/logic allocation and depths.",
			Vector<String>{ "path", "string", "max_nodes", "number" }, Vector<String>{});
	add_schema("find_script_references", "Executes strict text boundary parses across source representations verifying usage paths.",
			Vector<String>{ "query", "string", "path", "string", "include_addons", "boolean" }, Vector<String>{ "query" });
	add_schema("detect_circular_dependencies", "Detects DFS recursion cycles detecting deep graph violations dynamically.",
			Vector<String>{ "path", "string", "include_addons", "boolean" }, Vector<String>{});
	add_schema("get_project_statistics", "Calculates physical byte limits checking file distribution and global dependencies.",
			Vector<String>{ "path", "string", "include_addons", "boolean", "max_files", "number" }, Vector<String>{});
	add_schema("project_state", "Aggregates project settings, filesystem statistics, and current scene status.",
			Vector<String>{ "path", "string", "include_addons", "boolean" }, Vector<String>{});
	add_schema("project_advise", "Returns lightweight native project guidance based on current settings and scene state.",
			Vector<String>{}, Vector<String>{});
	add_schema("runtime_diagnose", "Aggregates runtime status, recent errors, and performance logs for diagnosis.",
			Vector<String>{ "limit", "number" }, Vector<String>{});
	add_schema("scene_validate", "Validates the current scene for common missing scripts, owners, and empty root issues.",
			Vector<String>{}, Vector<String>{});
	add_schema("scene_analyze", "Aggregates scene complexity and scene tree dump information.",
			Vector<String>{}, Vector<String>{});
	add_schema("script_analyze", "Searches scripts and returns script-level diagnostics for a query.",
			Vector<String>{ "query", "string", "path", "string", "include_addons", "boolean" }, Vector<String>{});
	add_schema("project_symbol_search", "Searches project scripts for classes, functions, variables, and signal symbols.",
			Vector<String>{ "query", "string", "path", "string", "include_addons", "boolean" }, Vector<String>{ "query" });
	add_schema("project_index", "Builds a lightweight native project index from mapped scripts, scenes, and statistics.",
			Vector<String>{ "path", "string", "include_addons", "boolean", "lod", "number" }, Vector<String>{});
	add_schema("scene_dependency_graph", "Returns scene dependency information using the existing batch scene dependency analyzer.",
			Vector<String>{ "scene_path", "string", "path", "string" }, Vector<String>{});

	current_category = "agent_gap_tools";
	is_core = true;
	add_schema("session_set_access", "Sets a connected agent session to read or write.",
			Vector<String>{ "session_id", "string", "mode", "string" }, Vector<String>{});
	add_schema("session_capabilities", "Returns the current agent session access, revision, and profile.",
			Vector<String>{ "session_id", "string" }, Vector<String>{});
	add_schema("session_open", "Opens a named agent session. Fresh sessions start read-only.",
			Vector<String>{ "name", "string", "session_id", "string" }, Vector<String>{});
	add_schema("session_close", "Closes an agent session and drops its scene claims.",
			Vector<String>{ "session_id", "string" }, Vector<String>{});
	add_schema("claim_scene", "Leases a scene path so other agents queue writes instead of overlapping.",
			Vector<String>{ "path", "string" }, Vector<String>{});
	add_schema("claim_subtree", "Leases a scene path and its nested paths.",
			Vector<String>{ "path", "string" }, Vector<String>{});
	add_schema("list_claims", "Lists scene and subtree claims held by connected agents.",
			Vector<String>{}, Vector<String>{});
	add_schema("release_claim", "Releases a claim and applies queued writes for that path.",
			Vector<String>{ "path", "string" }, Vector<String>{});
	add_schema("checkpoint", "Snapshots allow-listed project files so they can be diffed and restored.",
			Vector<String>{ "path", "string", "paths", "array" }, Vector<String>{});
	add_schema("list_checkpoints", "Lists checkpoint ids created in this editor process.",
			Vector<String>{}, Vector<String>{});
	add_schema("diff_checkpoint", "Compares current files with a checkpoint snapshot.",
			Vector<String>{ "checkpoint_id", "string" }, Vector<String>{});
	add_schema("restore_checkpoint", "Copies a checkpoint snapshot back onto the project files.",
			Vector<String>{ "checkpoint_id", "string" }, Vector<String>{});
	add_schema("apply_change_plan", "Applies a dry-run change plan.",
			Vector<String>{ "plan_id", "string" }, Vector<String>{});
	add_schema("revert_change_plan", "Reverts a change plan when the revision still matches.",
			Vector<String>{ "plan_id", "string" }, Vector<String>{});
	add_schema("what_changed_since", "Returns the agent audit log.",
			Vector<String>{}, Vector<String>{});
	add_schema("changes_since_disconnect", "Returns actions recorded since the last session change.",
			Vector<String>{}, Vector<String>{});
	add_schema("scene_diff", "Captures or compares scene nodes, including parent changes.",
			Vector<String>{ "capture", "boolean" }, Vector<String>{});
	add_schema("project_map", "Lists the edited scene, autoloads, input map, main scene, and recent errors.",
			Vector<String>{ "budget", "number" }, Vector<String>{});
	add_schema("spatial_scene_relations", "Reports rests-on, near, attached-to-bone, and shared-script relations.",
			Vector<String>{}, Vector<String>{});
	add_schema("validate_scene_grounding", "Flags floating nodes and bodies missing collision shapes.",
			Vector<String>{}, Vector<String>{});
	add_schema("validate_conventions", "Checks bone names, empty translation keys, and allocations inside _process.",
			Vector<String>{ "bone", "string", "script", "string", "path", "string" }, Vector<String>{});
	add_schema("validate_import", "Checks that an import file and its .import sidecar match project conventions.",
			Vector<String>{ "path", "string" }, Vector<String>{});
	add_schema("run_simulation", "Returns one deterministic simulation row per run without starting Play Mode.",
			Vector<String>{ "steps", "number", "seed", "number", "runs", "number" }, Vector<String>{});
	add_schema("runtime_feel_metrics", "Returns frame, physics, and measured input-to-frame latency metrics (input_latency_available becomes true once input events are observed). Accepts target ('game' or 'editor'; defaults to 'game' while a game runs) and reports measured_process.",
			Vector<String>{ "target", "string" }, Vector<String>{});
	add_schema("runtime_integration_report", "Returns a short runtime integration report.",
			Vector<String>{}, Vector<String>{});
	add_schema("ui_resolution_sweep", "Checks phone, tablet, and desktop tap targets and safe areas.",
			Vector<String>{}, Vector<String>{});
	add_schema("wait_until_ready", "Reports whether the editor scene is ready for the next check.",
			Vector<String>{}, Vector<String>{});
	add_schema("verify_change", "Compares expected and actual values.",
			Vector<String>{ "expected", "any", "actual", "any" }, Vector<String>{});
	add_schema("verify_game_change", "Runs the edited scene through the editor play path and reports whether play started without new editor errors.",
			Vector<String>{ "scene_path", "string", "scene", "string", "duration_ms", "number", "expected", "any", "actual", "any" }, Vector<String>{});
	add_schema("runtime_commit_knobs", "Applies runtime knobs, including Engine time scale, and can write them to a project JSON file.",
			Vector<String>{ "knobs", "object", "path", "string", "time_scale", "number" }, Vector<String>{});
	add_schema("xr_set_head_pose", "Sets an XR head pose when an interface is active.",
			Vector<String>{ "position", "object" }, Vector<String>{});
	add_schema("xr_set_controller", "Sets an XR controller pose when an interface is active.",
			Vector<String>{ "position", "object" }, Vector<String>{});
	add_schema("xr_capture", "Captures an XR view when an interface is active.",
			Vector<String>{}, Vector<String>{});
	add_schema("recipe_add_player_controller", "Small-model recipe that describes, and optionally adds, a player controller.",
			Vector<String>{ "apply", "boolean" }, Vector<String>{});
	add_schema("client_config", "Returns a private editor config for a profile from blazium://mcp/clients. Codex and Grok use BLAZIUM_MCP_TOKEN.",
			Vector<String>{ "client", "string" }, Vector<String>{});
	add_schema("write_client_config", "Merges the blazium entry into the client config under res:// or user:// and pings initialize in-process. Never commit this file.",
			Vector<String>{ "client", "string", "path", "string" }, Vector<String>{});
	add_schema("agent_probe_increment", "Test probe that increments a process counter and records an undo snapshot.",
			Vector<String>{ "path", "string", "idempotency_key", "string", "expected_revision", "number", "dry_run", "boolean" }, Vector<String>{});
	add_schema("agent_probe_reset", "Resets the agent probe counter and undo snapshots.",
			Vector<String>{}, Vector<String>{});
	add_schema("agent_probe_value", "Reads the agent probe counter.",
			Vector<String>{}, Vector<String>{});
	add_schema("export_audit_log", "Returns the in-memory agent action audit.",
			Vector<String>{}, Vector<String>{});
	add_schema("playtest_handoff", "Returns the current scene, what to try, and the latest editor error count.",
			Vector<String>{}, Vector<String>{});

	current_category = "scene_tools";
	is_core = true;
	add_schema("save_branch_as_scene", "Packs a node and its children into a new scene file.",
			Vector<String>{ "node_path", "string", "dest_path", "string", "path", "string" }, Vector<String>{});
	add_schema("replace_node_type", "Replaces a node's type and keeps its name, transform, and children.",
			Vector<String>{ "node_path", "string", "node_type", "string" }, Vector<String>{});
	add_schema("set_unique_name", "Sets or clears a node's unique name in its owner.",
			Vector<String>{ "node_path", "string", "unique", "boolean" }, Vector<String>{});
	add_schema("add_timer", "Adds a Timer with a wait time and autostart flag.",
			Vector<String>{ "parent_path", "string", "node_name", "string", "wait_time", "number", "autostart", "boolean" }, Vector<String>{});
	add_schema("align_nodes", "Aligns listed Node2D or Control nodes on the x or y axis.",
			Vector<String>{ "node_paths", "array", "axis", "string" }, Vector<String>{});
	add_schema("distribute_nodes", "Spaces listed Node2D or Control nodes evenly along an axis.",
			Vector<String>{ "node_paths", "array", "axis", "string" }, Vector<String>{});
	add_schema("set_node_transform_2d", "Sets a Node2D or Control position, rotation, and scale.",
			Vector<String>{ "node_path", "string", "x", "number", "y", "number", "rotation", "number", "scale", "number" }, Vector<String>{});
	add_schema("set_node_transform_3d", "Sets a Node3D position and rotation.",
			Vector<String>{ "node_path", "string", "x", "number", "y", "number", "z", "number", "rotation_x", "number", "rotation_y", "number", "rotation_z", "number" }, Vector<String>{});
	add_schema("look_at_node", "Points a Node3D at another Node3D.",
			Vector<String>{ "node_path", "string", "target_path", "string" }, Vector<String>{});
	add_schema("batch_get_properties", "Reads one or more properties from several nodes.",
			Vector<String>{ "node_paths", "array", "properties", "array", "property", "string" }, Vector<String>{});
	add_schema("set_property_across_scenes", "Sets one property on a node path inside several scene files.",
			Vector<String>{ "scene_paths", "array", "node_path", "string", "property", "string", "value", "any" }, Vector<String>{});
	add_schema("add_sprite", "Adds a Sprite2D to the edited scene.",
			Vector<String>{ "parent_path", "string", "node_name", "string" }, Vector<String>{});
	add_schema("add_animated_sprite", "Adds an AnimatedSprite2D to the edited scene.",
			Vector<String>{ "parent_path", "string", "node_name", "string" }, Vector<String>{});
	add_schema("add_canvas_modulate", "Adds a CanvasModulate to the edited scene.",
			Vector<String>{ "parent_path", "string", "node_name", "string" }, Vector<String>{});
	add_schema("add_light_2d", "Adds a PointLight2D to the edited scene.",
			Vector<String>{ "parent_path", "string", "node_name", "string" }, Vector<String>{});
	add_schema("add_light_occluder_2d", "Adds a LightOccluder2D to the edited scene.",
			Vector<String>{ "parent_path", "string", "node_name", "string" }, Vector<String>{});
	add_schema("create_placeholder_texture", "Writes a small solid PNG texture.",
			Vector<String>{ "path", "string" }, Vector<String>{});
	add_schema("set_camera_limits", "Sets the left, top, right, and bottom limits of a Camera2D.",
			Vector<String>{ "node_path", "string", "left", "number", "top", "number", "right", "number", "bottom", "number" }, Vector<String>{});
	add_schema("add_ui_control", "Adds a Control, defaulting to a Label.",
			Vector<String>{ "parent_path", "string", "node_name", "string", "node_type", "string" }, Vector<String>{});
	add_schema("add_ui_container", "Adds a UI container, defaulting to a VBoxContainer.",
			Vector<String>{ "parent_path", "string", "node_name", "string", "node_type", "string" }, Vector<String>{});
	add_schema("add_progress_bar", "Adds a ProgressBar to the edited scene.",
			Vector<String>{ "parent_path", "string", "node_name", "string" }, Vector<String>{});
	add_schema("add_ui_dialog", "Adds an AcceptDialog to the edited scene.",
			Vector<String>{ "parent_path", "string", "node_name", "string" }, Vector<String>{});
	add_schema("configure_popup_menu", "Adds or fills a PopupMenu.",
			Vector<String>{ "node_path", "string", "parent_path", "string", "items", "array" }, Vector<String>{});
	add_schema("configure_menu_bar", "Adds a MenuBar to the edited scene.",
			Vector<String>{ "parent_path", "string", "node_name", "string" }, Vector<String>{});
	add_schema("set_item_list_items", "Replaces the items of an ItemList or PopupMenu.",
			Vector<String>{ "node_path", "string", "items", "array" }, Vector<String>{});
	add_schema("set_option_button_items", "Replaces the items of an OptionButton.",
			Vector<String>{ "node_path", "string", "items", "array" }, Vector<String>{});
	add_schema("set_texture_rect", "Adds a TextureRect and optionally assigns a texture.",
			Vector<String>{ "parent_path", "string", "node_name", "string", "texture_path", "string" }, Vector<String>{});
	add_schema("set_control_icon", "Sets a Button icon from a texture path.",
			Vector<String>{ "node_path", "string", "texture_path", "string" }, Vector<String>{});
	add_schema("load_font", "Assigns a font file, or a system font, to a Control.",
			Vector<String>{ "node_path", "string", "font_path", "string" }, Vector<String>{});
	add_schema("set_control_style", "Sets a Control modulate color or a flat style override.",
			Vector<String>{ "node_path", "string", "color", "string" }, Vector<String>{});
	add_schema("wire_button", "Connects a Button pressed signal to a method on another node.",
			Vector<String>{ "node_path", "string", "target_path", "string", "method", "string" }, Vector<String>{});
	add_schema("add_marker", "Adds a Marker2D, or a Marker3D when is_3d is true.",
			Vector<String>{ "parent_path", "string", "node_name", "string", "is_3d", "boolean" }, Vector<String>{});
	add_schema("add_remote_transform", "Adds a RemoteTransform2D, or a RemoteTransform3D when is_3d is true.",
			Vector<String>{ "parent_path", "string", "node_name", "string", "is_3d", "boolean" }, Vector<String>{});
	add_schema("add_path", "Adds a Path2D, or a Path3D when is_3d is true.",
			Vector<String>{ "parent_path", "string", "node_name", "string", "is_3d", "boolean" }, Vector<String>{});
	add_schema("add_path_follow", "Adds a PathFollow2D, or a PathFollow3D when is_3d is true.",
			Vector<String>{ "parent_path", "string", "node_name", "string", "is_3d", "boolean" }, Vector<String>{});
	add_schema("add_visibility_notifier", "Adds a VisibleOnScreenNotifier2D, or the 3D notifier when is_3d is true.",
			Vector<String>{ "parent_path", "string", "node_name", "string", "is_3d", "boolean" }, Vector<String>{});

	current_category = "scene3d_tools";
	is_core = false;
	add_schema("add_decal", "Adds a Decal to the edited scene.",
			Vector<String>{ "parent_path", "string", "node_name", "string" }, Vector<String>{});
	add_schema("add_reflection_probe", "Adds a ReflectionProbe to the edited scene.",
			Vector<String>{ "parent_path", "string", "node_name", "string" }, Vector<String>{});
	add_schema("add_subviewport", "Adds a SubViewport to the edited scene.",
			Vector<String>{ "parent_path", "string", "node_name", "string" }, Vector<String>{});
	add_schema("add_bone_attachment_3d", "Adds a BoneAttachment3D to the edited scene.",
			Vector<String>{ "parent_path", "string", "node_name", "string" }, Vector<String>{});
	add_schema("add_text_mesh", "Adds a TextMesh to the edited scene.",
			Vector<String>{ "parent_path", "string", "node_name", "string" }, Vector<String>{});
	add_schema("add_spring_arm", "Adds a SpringArm3D to the edited scene.",
			Vector<String>{ "parent_path", "string", "node_name", "string" }, Vector<String>{});
	add_schema("add_global_illumination", "Adds a VoxelGI node to the edited scene.",
			Vector<String>{ "parent_path", "string", "node_name", "string" }, Vector<String>{});
	add_schema("create_material_preset", "Creates a metal, glass, or wood StandardMaterial3D and can assign it to a mesh.",
			Vector<String>{ "preset", "string", "path", "string", "node_path", "string" }, Vector<String>{});
	add_schema("set_material_property", "Sets a property on a mesh material override, creating a StandardMaterial3D when needed.",
			Vector<String>{ "node_path", "string", "property", "string", "value", "any" }, Vector<String>{});
	add_schema("set_csg_operation", "Sets a CSG shape operation to union, intersection, or subtraction.",
			Vector<String>{ "node_path", "string", "operation", "string" }, Vector<String>{});
	add_schema("gridmap_set_cell", "Sets one GridMap cell item.",
			Vector<String>{ "node_path", "string", "x", "number", "y", "number", "z", "number", "item", "number" }, Vector<String>{});
	add_schema("paint_gridmap_region", "Paints a GridMap region, capped at 256 cells.",
			Vector<String>{ "node_path", "string", "x0", "number", "y0", "number", "z0", "number", "x1", "number", "y1", "number", "z1", "number", "item", "number" }, Vector<String>{});
	add_schema("create_terrain", "Adds a subdivided PlaneMesh terrain, capped at 16 subdivisions.",
			Vector<String>{ "parent_path", "string", "node_name", "string", "size", "number", "subdivide", "number" }, Vector<String>{});
	add_schema("scatter_multimesh", "Scatters a MultiMesh, capped at 32 instances.",
			Vector<String>{ "parent_path", "string", "node_name", "string", "count", "number" }, Vector<String>{});

	current_category = "tilemap_tools";
	is_core = false;
	add_schema("configure_tileset_layers", "Adds a physics layer to the edited tile set.",
			Vector<String>{ "node_path", "string", "tileset_path", "string" }, Vector<String>{});
	add_schema("configure_tileset_terrains", "Adds a terrain set and one named terrain.",
			Vector<String>{ "node_path", "string", "tileset_path", "string", "terrain_name", "string" }, Vector<String>{});
	add_schema("set_tileset_tile_data", "Creates an atlas tile at the given coordinates.",
			Vector<String>{ "node_path", "string", "tileset_path", "string", "x", "number", "y", "number" }, Vector<String>{});
	add_schema("tilemap_paint_terrain", "Paints connected terrain cells on a TileMapLayer.",
			Vector<String>{ "node_path", "string", "cells", "array", "terrain_set", "number", "terrain", "number" }, Vector<String>{});
	add_schema("tilemap_set_cells", "Sets several TileMapLayer cells in one call.",
			Vector<String>{ "node_path", "string", "cells", "array", "source_id", "number" }, Vector<String>{});

	current_category = "theme_tools";
	is_core = false;
	add_schema("assign_theme", "Assigns a Theme resource to a Control.",
			Vector<String>{ "node_path", "string", "theme_path", "string" }, Vector<String>{});
	add_schema("merge_theme", "Merges a Theme into a duplicate assigned to a Control.",
			Vector<String>{ "node_path", "string", "other_path", "string" }, Vector<String>{});
	add_schema("configure_theme", "Creates a Theme, sets a color and constant, and assigns it to a Control.",
			Vector<String>{ "node_path", "string", "theme_type", "string", "path", "string" }, Vector<String>{});

	current_category = "shader_tools";
	is_core = false;
	add_schema("add_shader_preset", "Writes a named spatial, canvas, or outline shader preset.",
			Vector<String>{ "path", "string", "preset", "string" }, Vector<String>{});
	add_schema("create_visual_shader", "Creates a VisualShader resource.",
			Vector<String>{ "path", "string", "mode", "string" }, Vector<String>{});
	add_schema("add_visual_shader_node", "Adds a float constant node to a visual shader graph.",
			Vector<String>{ "path", "string", "shader_type", "string", "value", "number", "x", "number", "y", "number" }, Vector<String>{});
	add_schema("connect_visual_shader_nodes", "Connects two nodes in a visual shader graph.",
			Vector<String>{ "path", "string", "shader_type", "string", "from_node", "number", "from_port", "number", "to_node", "number", "to_port", "number" }, Vector<String>{});
	add_schema("disconnect_visual_shader_nodes", "Disconnects two nodes in a visual shader graph.",
			Vector<String>{ "path", "string", "shader_type", "string", "from_node", "number", "from_port", "number", "to_node", "number", "to_port", "number" }, Vector<String>{});
	add_schema("remove_visual_shader_node", "Removes a node from a visual shader graph.",
			Vector<String>{ "path", "string", "shader_type", "string", "node_id", "number" }, Vector<String>{});
	add_schema("set_visual_shader_node_property", "Sets a property on a visual shader node.",
			Vector<String>{ "path", "string", "shader_type", "string", "node_id", "number", "property", "string", "value", "any" }, Vector<String>{});
	add_schema("get_visual_shader_info", "Reads the node count and mode of a visual shader.",
			Vector<String>{ "path", "string", "shader_type", "string" }, Vector<String>{});

	current_category = "animation_tools";
	is_core = false;
	add_schema("add_bone", "Adds a bone to a Skeleton3D.",
			Vector<String>{ "node_path", "string", "bone_name", "string" }, Vector<String>{});
	add_schema("set_bone_rest", "Sets a Skeleton3D bone rest origin.",
			Vector<String>{ "node_path", "string", "bone", "number", "x", "number", "y", "number", "z", "number" }, Vector<String>{});
	add_schema("set_bone_pose", "Sets a Skeleton3D bone pose position.",
			Vector<String>{ "node_path", "string", "bone", "number", "x", "number", "y", "number", "z", "number" }, Vector<String>{});
	add_schema("reset_bone_poses", "Resets a Skeleton3D to its rest poses.",
			Vector<String>{ "node_path", "string" }, Vector<String>{});
	add_schema("get_skeleton_info", "Lists bones on a Skeleton3D.",
			Vector<String>{ "node_path", "string" }, Vector<String>{});
	add_schema("set_blend_shape", "Sets a mesh blend shape, creating a placeholder mesh when the shape is missing.",
			Vector<String>{ "node_path", "string", "shape", "string", "value", "number" }, Vector<String>{});
	add_schema("get_mesh_info", "Reads surface and blend-shape counts from a MeshInstance3D.",
			Vector<String>{ "node_path", "string" }, Vector<String>{});
	add_schema("list_model_animations", "Lists animations on an AnimationPlayer in a packed scene.",
			Vector<String>{ "path", "string" }, Vector<String>{});
	add_schema("create_skeleton_2d", "Adds a Skeleton2D to the edited scene.",
			Vector<String>{ "parent_path", "string", "node_name", "string" }, Vector<String>{});
	add_schema("create_bone_map", "Saves an empty BoneMap resource.",
			Vector<String>{ "path", "string" }, Vector<String>{});
	add_schema("auto_bone_map", "Saves a BoneMap resource for later profile assignment.",
			Vector<String>{ "path", "string" }, Vector<String>{});
	add_schema("add_ik_chain", "Adds a SkeletonIK3D node.",
			Vector<String>{ "parent_path", "string", "node_name", "string" }, Vector<String>{});
	add_schema("add_look_at_modifier", "Adds a LookAtModifier3D node.",
			Vector<String>{ "parent_path", "string", "node_name", "string" }, Vector<String>{});
	add_schema("rename_animation", "Renames an animation inside the player's default library.",
			Vector<String>{ "node_path", "string", "from", "string", "to", "string" }, Vector<String>{});
	add_schema("list_animation_tracks", "Lists tracks on an animation.",
			Vector<String>{ "node_path", "string", "animation", "string" }, Vector<String>{});
	add_schema("configure_animation_track", "Adds a value track and one keyframe.",
			Vector<String>{ "node_path", "string", "animation", "string", "track_path", "string" }, Vector<String>{});
	add_schema("remove_animation_track", "Removes one animation track.",
			Vector<String>{ "node_path", "string", "animation", "string", "track", "number" }, Vector<String>{});
	add_schema("set_animation_keyframes", "Inserts one or more keyframes on an animation track.",
			Vector<String>{ "node_path", "string", "animation", "string", "track", "number", "keys", "array", "time", "number", "value", "any" }, Vector<String>{});
	add_schema("remove_animation_keyframe", "Removes one keyframe from an animation track.",
			Vector<String>{ "node_path", "string", "animation", "string", "track", "number", "key", "number" }, Vector<String>{});
	add_schema("connect_animation_blend_nodes", "Adds an animation node to a blend tree and connects it to the output.",
			Vector<String>{ "node_path", "string", "node_name", "string", "animation", "string", "input", "number" }, Vector<String>{});
	add_schema("remove_animation_blend_node", "Removes a node from an animation blend tree.",
			Vector<String>{ "node_path", "string", "node_name", "string" }, Vector<String>{});

	current_category = "physics_tools";
	is_core = false;
	add_schema("add_collision_polygon", "Adds a CollisionPolygon2D, or CollisionPolygon3D when is_3d is true.",
			Vector<String>{ "parent_path", "string", "node_name", "string", "is_3d", "boolean" }, Vector<String>{});
	add_schema("add_mesh_collision", "Adds a CollisionShape3D with a box shape.",
			Vector<String>{ "parent_path", "string", "node_name", "string" }, Vector<String>{});
	add_schema("add_shape_cast", "Adds a ShapeCast2D, or ShapeCast3D when is_3d is true.",
			Vector<String>{ "parent_path", "string", "node_name", "string", "is_3d", "boolean" }, Vector<String>{});
	add_schema("set_physics_material", "Assigns a physics material override with friction and bounce.",
			Vector<String>{ "node_path", "string", "friction", "number", "bounce", "number" }, Vector<String>{});
	add_schema("set_collision_layers_by_name", "Sets collision layer and mask from a named project layer.",
			Vector<String>{ "node_path", "string", "layer_name", "string", "is_3d", "boolean" }, Vector<String>{});

	current_category = "particle_tools";
	is_core = false;
	add_schema("add_particle_collision", "Adds a GPUParticlesCollisionBox3D node.",
			Vector<String>{ "parent_path", "string", "node_name", "string" }, Vector<String>{});
	add_schema("set_particle_process", "Edits or creates a particle process material gravity.",
			Vector<String>{ "node_path", "string", "gravity_y", "number" }, Vector<String>{});

	current_category = "audio_tools";
	is_core = false;
	add_schema("create_audio_randomizer", "Adds an AudioStreamPlayer with an AudioStreamRandomizer.",
			Vector<String>{ "parent_path", "string", "node_name", "string" }, Vector<String>{});
	add_schema("save_bus_layout", "Saves the current AudioServer bus layout.",
			Vector<String>{ "path", "string" }, Vector<String>{});

	current_category = "spatial_tools";
	is_core = false;
	add_schema("add_navigation_obstacle", "Adds a NavigationObstacle2D, or NavigationObstacle3D when is_3d is true.",
			Vector<String>{ "parent_path", "string", "node_name", "string", "is_3d", "boolean" }, Vector<String>{});
	add_schema("add_navigation_link", "Adds a NavigationLink2D, or NavigationLink3D when is_3d is true.",
			Vector<String>{ "parent_path", "string", "node_name", "string", "is_3d", "boolean" }, Vector<String>{});

	current_category = "project_tools";
	is_core = true;
	add_schema("list_plugins", "Lists editor plugins enabled in project settings.",
			Vector<String>{}, Vector<String>{});
	add_schema("enable_plugin", "Enables or disables an editor plugin by path.",
			Vector<String>{ "plugin", "string", "enabled", "boolean" }, Vector<String>{});
	add_schema("add_translation", "Writes a CSV translation entry and can register a res:// path.",
			Vector<String>{ "path", "string", "key", "string", "value", "string" }, Vector<String>{});
	add_schema("set_locale", "Sets the project locale. Saves project settings only when persist is true.",
			Vector<String>{ "locale", "string", "persist", "boolean" }, Vector<String>{});

	current_category = "resource_tools";
	is_core = false;
	add_schema("set_import_options", "Writes keys into an asset .import sidecar.",
			Vector<String>{ "path", "string", "options", "object" }, Vector<String>{});
	add_schema("get_image_info", "Reads an image width, height, and format.",
			Vector<String>{ "path", "string" }, Vector<String>{});
	add_schema("diff_images", "Samples two images and reports how many sampled pixels differ.",
			Vector<String>{ "left", "string", "right", "string" }, Vector<String>{});

	current_category = "analysis_tools";
	is_core = false;
	add_schema("check_all_scripts", "Reloads up to 32 GDScript files at the project root and reports failures.",
			Vector<String>{}, Vector<String>{});
	add_schema("project_health_report", "Summarizes script reload results and the open scene node count.",
			Vector<String>{}, Vector<String>{});
	add_schema("describe_scene_visual", "Counts nodes, cameras, and lights in the open scene and reports 2D bounds.",
			Vector<String>{}, Vector<String>{});

	current_category = "export_tools";
	is_core = false;
	add_schema("create_export_preset", "Appends an export preset to export_presets.cfg.",
			Vector<String>{ "path", "string", "name", "string", "platform", "string" }, Vector<String>{});

	current_category = "debugger_tools";
	is_core = false;
	add_schema("debug_run", "Launches the main or specified scene under the interactive Blazium debugger. Optional scene_path and wait_ms.",
			Vector<String>{ "scene_path", "string", "wait_ms", "number" }, Vector<String>{});
	add_schema("debug_stop", "Stops the running debugged game session.",
			Vector<String>{}, Vector<String>{});
	add_schema("debug_status", "Returns live debugger status (stopped, launching, live, at-break), active session id, break state, and breakpoint count.",
			Vector<String>{}, Vector<String>{});
	add_schema("debug_session_list", "Lists all active and available debugger sessions in EditorDebuggerNode.",
			Vector<String>{}, Vector<String>{});
	add_schema("debug_session_current", "Returns the currently selected debugger session.",
			Vector<String>{}, Vector<String>{});
	add_schema("debug_session_select", "Selects the active debugger session by session_id.",
			Vector<String>{ "session_id", "number" }, Vector<String>{ "session_id" });
	add_schema("debug_breakpoint_list", "Lists all registered script breakpoints.",
			Vector<String>{}, Vector<String>{});
	add_schema("debug_breakpoint_set", "Sets a script breakpoint at path (res://...) and 1-based line.",
			Vector<String>{ "path", "string", "line", "number" }, Vector<String>{ "path", "line" });
	add_schema("debug_breakpoint_clear", "Clears one breakpoint (path + line) or all breakpoints (all=true).",
			Vector<String>{ "path", "string", "line", "number", "all", "boolean" }, Vector<String>{});
	add_schema("debug_pause", "Requests a debugger break/pause on the active session.",
			Vector<String>{ "session_id", "number" }, Vector<String>{});
	add_schema("debug_resume", "Resumes execution of a paused debugger session.",
			Vector<String>{ "session_id", "number" }, Vector<String>{});
	add_schema("debug_step", "Steps over the current line in a paused debugger session.",
			Vector<String>{ "session_id", "number" }, Vector<String>{});
	add_schema("debug_step_into", "Steps into the current call in a paused debugger session.",
			Vector<String>{ "session_id", "number" }, Vector<String>{});
	add_schema("debug_step_out", "Steps out of the current frame in a paused debugger session.",
			Vector<String>{ "session_id", "number" }, Vector<String>{});
	add_schema("debug_stack", "Returns the current call stack frames for the paused debugger session.",
			Vector<String>{ "session_id", "number" }, Vector<String>{});
	add_schema("debug_frame_vars", "Returns local, member, and global variables for stack frame_index.",
			Vector<String>{ "session_id", "number", "frame_index", "number" }, Vector<String>{});
	add_schema("debug_eval", "Evaluates a GDScript expression in the active debugger frame (gated by allow_eval).",
			Vector<String>{ "expression", "string", "session_id", "number", "frame_index", "number" }, Vector<String>{ "expression" });
	add_schema("debug_errors", "Returns recent debugger and runtime errors/warnings (optional limit, since_index).",
			Vector<String>{ "limit", "number", "since_index", "number" }, Vector<String>{});

	current_category = "spriteframes_tools";
	is_core = false;
	add_schema("spriteframes_create", "Creates and saves a new SpriteFrames .tres/.res resource.",
			Vector<String>{ "path", "string", "keep_default", "boolean" }, Vector<String>{ "path" });
	add_schema("spriteframes_info", "Inspects animations, frame counts, fps, and loop settings of a SpriteFrames resource or AnimatedSprite node.",
			Vector<String>{ "path", "string", "node_path", "string" }, Vector<String>{});
	add_schema("spriteframes_list_animations", "Lists animation names and metadata in a SpriteFrames resource or AnimatedSprite node.",
			Vector<String>{ "path", "string", "node_path", "string" }, Vector<String>{});
	add_schema("spriteframes_add_animation", "Adds an animation to a SpriteFrames resource with optional fps and loop.",
			Vector<String>{ "path", "string", "node_path", "string", "animation", "string", "fps", "number", "loop", "boolean" }, Vector<String>{ "animation" });
	add_schema("spriteframes_remove_animation", "Removes an animation from a SpriteFrames resource.",
			Vector<String>{ "path", "string", "node_path", "string", "animation", "string" }, Vector<String>{ "animation" });
	add_schema("spriteframes_rename_animation", "Renames an animation in a SpriteFrames resource.",
			Vector<String>{ "path", "string", "node_path", "string", "animation", "string", "new_name", "string" }, Vector<String>{ "animation", "new_name" });
	add_schema("spriteframes_clear_animation", "Clears all frames from an animation.",
			Vector<String>{ "path", "string", "node_path", "string", "animation", "string" }, Vector<String>{ "animation" });
	add_schema("spriteframes_set_animation_speed", "Sets playback FPS of a SpriteFrames animation.",
			Vector<String>{ "path", "string", "node_path", "string", "animation", "string", "fps", "number" }, Vector<String>{ "animation", "fps" });
	add_schema("spriteframes_set_animation_loop", "Sets whether a SpriteFrames animation loops.",
			Vector<String>{ "path", "string", "node_path", "string", "animation", "string", "loop", "boolean" }, Vector<String>{ "animation", "loop" });
	add_schema("spriteframes_list_frames", "Lists frames (index, duration, texture, atlas region) in an animation.",
			Vector<String>{ "path", "string", "node_path", "string", "animation", "string" }, Vector<String>{ "animation" });
	add_schema("spriteframes_add_frame", "Adds a Texture2D or AtlasTexture region frame to an animation.",
			Vector<String>{ "path", "string", "node_path", "string", "animation", "string", "texture_path", "string", "duration", "number", "index", "number", "region", "object" }, Vector<String>{ "animation", "texture_path" });
	add_schema("spriteframes_remove_frame", "Removes a frame at index from an animation.",
			Vector<String>{ "path", "string", "node_path", "string", "animation", "string", "index", "number" }, Vector<String>{ "animation", "index" });
	add_schema("spriteframes_set_frame", "Replaces the texture and optional duration of an existing frame.",
			Vector<String>{ "path", "string", "node_path", "string", "animation", "string", "index", "number", "texture_path", "string", "duration", "number" }, Vector<String>{ "animation", "index", "texture_path" });
	add_schema("spriteframes_set_frame_duration", "Sets the relative duration multiplier of a frame.",
			Vector<String>{ "path", "string", "node_path", "string", "animation", "string", "index", "number", "duration", "number" }, Vector<String>{ "animation", "index", "duration" });
	add_schema("spriteframes_move_frame", "Moves a frame from from_index to to_index.",
			Vector<String>{ "path", "string", "node_path", "string", "animation", "string", "from_index", "number", "to_index", "number" }, Vector<String>{ "animation", "from_index", "to_index" });
	add_schema("spriteframes_duplicate_frame", "Duplicates the frame at index.",
			Vector<String>{ "path", "string", "node_path", "string", "animation", "string", "index", "number" }, Vector<String>{ "animation", "index" });
	add_schema("spriteframes_slice_spritesheet", "Slices a grid spritesheet into AtlasTexture frames for an animation.",
			Vector<String>{ "path", "string", "node_path", "string", "animation", "string", "texture_path", "string", "columns", "number", "rows", "number", "start_frame", "number", "frame_count", "number", "margin_x", "number", "margin_y", "number", "separation_x", "number", "separation_y", "number", "duration", "number", "fps", "number", "loop", "boolean", "clear_existing", "boolean" }, Vector<String>{ "animation", "texture_path", "columns", "rows" });
	add_schema("spriteframes_import_folder", "Imports sorted image files from a res:// directory into an animation.",
			Vector<String>{ "path", "string", "node_path", "string", "animation", "string", "folder_path", "string", "duration", "number" }, Vector<String>{ "animation", "folder_path" });
	add_schema("spriteframes_copy_animation", "Copies an animation to a new name, optionally reversing frame order.",
			Vector<String>{ "path", "string", "node_path", "string", "source", "string", "target", "string", "reverse", "boolean" }, Vector<String>{ "source", "target" });
	add_schema("spriteframes_reverse_animation", "Reverses the frame order of an animation in place.",
			Vector<String>{ "path", "string", "node_path", "string", "animation", "string" }, Vector<String>{ "animation" });
	add_schema("animated_sprite_create", "Creates an AnimatedSprite2D or AnimatedSprite3D node in the edited scene.",
			Vector<String>{ "parent_path", "string", "name", "string", "is_3d", "boolean", "spriteframes_path", "string" }, Vector<String>{});
	add_schema("animated_sprite_set_frames", "Assigns a SpriteFrames resource to an AnimatedSprite2D or AnimatedSprite3D node.",
			Vector<String>{ "node_path", "string", "spriteframes_path", "string" }, Vector<String>{ "node_path", "spriteframes_path" });
	add_schema("animated_sprite_info", "Inspects an AnimatedSprite2D/3D node's animation, frame, playback, and SpriteFrames summary.",
			Vector<String>{ "node_path", "string" }, Vector<String>{ "node_path" });
	add_schema("animated_sprite_set_animation", "Sets active animation, frame, and/or autoplay on an AnimatedSprite2D/3D.",
			Vector<String>{ "node_path", "string", "animation", "string", "frame", "number", "autoplay", "string" }, Vector<String>{ "node_path" });
	add_schema("animated_sprite_play", "Starts animation preview playback on an AnimatedSprite2D/3D.",
			Vector<String>{ "node_path", "string", "animation", "string", "custom_speed", "number", "from_end", "boolean" }, Vector<String>{ "node_path" });
	add_schema("animated_sprite_stop", "Stops or pauses animation preview playback on an AnimatedSprite2D/3D.",
			Vector<String>{ "node_path", "string", "pause", "boolean" }, Vector<String>{ "node_path" });
	add_schema("animated_sprite_set_options", "Configures speed_scale, centered, flip_h, flip_v, and offset on an AnimatedSprite2D/3D.",
			Vector<String>{ "node_path", "string", "speed_scale", "number", "centered", "boolean", "flip_h", "boolean", "flip_v", "boolean", "offset_x", "number", "offset_y", "number" }, Vector<String>{ "node_path" });

	current_category = "tilemap_tools";
	is_core = false;
	add_schema("tileset_info", "Inspects a TileSet resource or TileMap/TileMapLayer's TileSet (sources, layers, terrains, patterns).",
			Vector<String>{ "tileset_path", "string", "node_path", "string" }, Vector<String>{});
	add_schema("tileset_create", "Creates and saves a new TileSet .tres resource with tile_width, tile_height, tile_shape, and physics_layers.",
			Vector<String>{ "path", "string", "tile_width", "number", "tile_height", "number", "tile_shape", "string", "physics_layers", "number" }, Vector<String>{ "path" });
	add_schema("tileset_add_atlas_source", "Adds a TileSetAtlasSource with texture and optional auto-created tiles to a TileSet.",
			Vector<String>{ "tileset_path", "string", "node_path", "string", "texture_path", "string", "region_width", "number", "region_height", "number", "margins_x", "number", "margins_y", "number", "separation_x", "number", "separation_y", "number", "source_id", "number", "auto_create_tiles", "boolean" }, Vector<String>{ "texture_path" });
	add_schema("tileset_add_scene_source", "Adds a TileSetScenesCollectionSource and registers PackedScene tiles.",
			Vector<String>{ "tileset_path", "string", "node_path", "string", "scenes", "array", "source_id", "number" }, Vector<String>{});
	add_schema("tileset_remove_source", "Removes a source by source_id from a TileSet.",
			Vector<String>{ "tileset_path", "string", "node_path", "string", "source_id", "number" }, Vector<String>{ "source_id" });
	add_schema("tileset_create_tile", "Creates a tile at atlas coordinates in a TileSetAtlasSource.",
			Vector<String>{ "tileset_path", "string", "node_path", "string", "source_id", "number", "atlas_x", "number", "atlas_y", "number", "size_x", "number", "size_y", "number" }, Vector<String>{ "atlas_x", "atlas_y" });
	add_schema("tileset_remove_tile", "Removes a tile at atlas coordinates from a TileSetAtlasSource.",
			Vector<String>{ "tileset_path", "string", "node_path", "string", "source_id", "number", "atlas_x", "number", "atlas_y", "number" }, Vector<String>{ "atlas_x", "atlas_y" });
	add_schema("tileset_set_tile_data", "Configures TileData (z_index, probability, terrain_set, terrain, collision_box, custom_data).",
			Vector<String>{ "tileset_path", "string", "node_path", "string", "source_id", "number", "atlas_x", "number", "atlas_y", "number", "alternative", "number", "z_index", "number", "probability", "number", "terrain_set", "number", "terrain", "number", "collision_box", "boolean", "physics_layer", "number", "custom_data_layer", "string", "custom_data_value", "any" }, Vector<String>{ "atlas_x", "atlas_y" });
	add_schema("tileset_add_terrain_set", "Adds a terrain set (corners_and_sides, corners, sides) to a TileSet.",
			Vector<String>{ "tileset_path", "string", "node_path", "string", "mode", "string" }, Vector<String>{});
	add_schema("tileset_add_terrain", "Adds a named terrain with optional color to a TileSet terrain set.",
			Vector<String>{ "tileset_path", "string", "node_path", "string", "terrain_set", "number", "name", "string", "color", "string" }, Vector<String>{ "terrain_set" });
	add_schema("tileset_add_pattern", "Adds a reusable TileMapPattern from a list of cell descriptors to a TileSet.",
			Vector<String>{ "tileset_path", "string", "node_path", "string", "cells", "array" }, Vector<String>{ "cells" });
	add_schema("tileset_list_patterns", "Lists stored TileMapPatterns in a TileSet.",
			Vector<String>{ "tileset_path", "string", "node_path", "string" }, Vector<String>{});
	add_schema("tilemap_set_cells_terrain", "Paints cells with terrain autotiling (set_cells_terrain_connect or path_mode).",
			Vector<String>{ "node_path", "string", "layer", "number", "cells", "array", "terrain_set", "number", "terrain", "number", "ignore_empty_terrains", "boolean", "path_mode", "boolean" }, Vector<String>{ "node_path", "cells" });
	add_schema("tilemap_set_pattern", "Stamps a TileSet pattern onto a TileMap or TileMapLayer at (x, y).",
			Vector<String>{ "node_path", "string", "layer", "number", "pattern_index", "number", "x", "number", "y", "number" }, Vector<String>{ "node_path", "pattern_index" });
	add_schema("tilemap_draw_line", "Draws a Bresenham line of tiles from (x1, y1) to (x2, y2).",
			Vector<String>{ "node_path", "string", "layer", "number", "x1", "number", "y1", "number", "x2", "number", "y2", "number", "source_id", "number", "atlas_x", "number", "atlas_y", "number" }, Vector<String>{ "node_path", "x1", "y1", "x2", "y2" });
	add_schema("tilemap_draw_rect_outline", "Draws a rectangular border of tiles at (x, y, width, height).",
			Vector<String>{ "node_path", "string", "layer", "number", "x", "number", "y", "number", "width", "number", "height", "number", "source_id", "number", "atlas_x", "number", "atlas_y", "number" }, Vector<String>{ "node_path", "x", "y", "width", "height" });
	add_schema("tilemap_flood_fill", "Flood-fills contiguous matching cells starting at (x, y) up to max_cells.",
			Vector<String>{ "node_path", "string", "layer", "number", "x", "number", "y", "number", "source_id", "number", "atlas_x", "number", "atlas_y", "number", "max_cells", "number" }, Vector<String>{ "node_path", "x", "y" });
	add_schema("tilemap_convert_legacy", "Converts a legacy TileMap node's layers into modern TileMapLayer sibling nodes.",
			Vector<String>{ "node_path", "string", "remove_legacy", "boolean" }, Vector<String>{ "node_path" });

	current_category = "ergonomics_tools";
	is_core = false;
	add_schema("node_find", "Finds nodes in the open scene filtered by class/type, name pattern, group, script, or property.",
			Vector<String>{ "root_path", "string", "class", "string", "type", "string", "name", "string", "group", "string", "script", "string", "property", "string", "property_value", "any", "limit", "number" }, Vector<String>{});
	add_schema("node_fit_shape", "Fits a CollisionShape2D or CollisionShape3D to a sibling/source Sprite2D or MeshInstance3D AABB.",
			Vector<String>{ "shape_path", "string", "node_path", "string", "source_path", "string", "margin", "number" }, Vector<String>{});
	add_schema("node_generate_collision", "Generates a StaticBody2D/3D and CollisionShape2D/3D (box, convex, or trimesh) for a Sprite2D or MeshInstance3D.",
			Vector<String>{ "node_path", "string", "mode", "string" }, Vector<String>{ "node_path" });
	add_schema("project_shader_global_list", "Lists all global shader parameters configured in ProjectSettings.",
			Vector<String>{}, Vector<String>{});
	add_schema("project_shader_global_get", "Gets a global shader parameter definition by name.",
			Vector<String>{ "name", "string" }, Vector<String>{ "name" });
	add_schema("project_shader_global_set", "Creates or updates a global shader parameter in ProjectSettings.",
			Vector<String>{ "name", "string", "type", "string", "value", "any", "save", "boolean" }, Vector<String>{ "name", "type" });
	add_schema("project_shader_global_remove", "Removes a global shader parameter from ProjectSettings.",
			Vector<String>{ "name", "string", "save", "boolean" }, Vector<String>{ "name" });
	add_schema("project_shader_global_clear", "Clears all global shader parameters from ProjectSettings.",
			Vector<String>{ "save", "boolean" }, Vector<String>{});
	add_schema("resource_inspect", "Inspects a resource and its sub-resource graph with deduplicated @ref object IDs.",
			Vector<String>{ "path", "string", "max_depth", "number" }, Vector<String>{ "path" });
	add_schema("script_outline", "Extracts class_name, extends, signals, enums, constants, @export vars, inner classes, and functions from a GDScript file or source string.",
			Vector<String>{ "path", "string", "code", "string" }, Vector<String>{});
	add_schema("scene_reload", "Reloads a scene by res:// path, the edited scene (skipping unsaved scenes unless force=true), or a specific script when script is provided.",
			Vector<String>{ "path", "string", "scenePath", "string", "script", "string", "force", "boolean" }, Vector<String>{});
	add_schema("scene_extract", "Extracts a scene node subtree into a standalone PackedScene .tscn/.scn file.",
			Vector<String>{ "node_path", "string", "target_path", "string" }, Vector<String>{ "node_path", "target_path" });
	add_schema("ui_build", "Builds a nested Control UI hierarchy from a declarative JSON tree specification.",
			Vector<String>{ "parent_path", "string", "tree", "object" }, Vector<String>{ "tree" });
	add_schema("animation_preset", "Creates a named preset animation (fade_in, fade_out, pulse, bounce, shake) on an AnimationPlayer.",
			Vector<String>{ "player_path", "string", "node_path", "string", "target_path", "string", "preset", "string", "animation", "string", "duration", "number", "amplitude", "number" }, Vector<String>{ "preset" });
	add_schema("animation_tween", "Adds a keyframe tween track from 'from' to 'to' on an AnimationPlayer.",
			Vector<String>{ "player_path", "string", "node_path", "string", "target_path", "string", "animation", "string", "property", "string", "from", "any", "to", "any", "start_time", "number", "duration", "number", "ease", "number" }, Vector<String>{ "property" });
	add_schema("file_send", "Writes an inline base64-encoded file (up to 32 MiB) inside the project res:// sandbox.",
			Vector<String>{ "path", "string", "base64", "string" }, Vector<String>{ "path", "base64" });
	add_schema("file_get", "Reads a file (up to 32 MiB) from the project res:// sandbox and returns its base64-encoded bytes.",
			Vector<String>{ "path", "string" }, Vector<String>{ "path" });

	current_category = "analytics_tools";
	is_core = false;
	add_schema("analytics_status", "Reports local analytics setup: Analytics module and games_plugin presence, configured IDs, consent and performance settings, whether the export template of each preset has analytics (analytics_supported is null when that cannot be told, and the warning says why), and the size of the game's queue file. Not covered: the consent choice inside the running game. Never sends project code or events over the network.",
			Vector<String>{ "queue_dir", "string" }, Vector<String>{});
	add_schema("analytics_configure", "Updates local analytics project settings (enabled, app_id, build_id, app_version, build_channel, endpoint, require_user_consent, school_project, anonymous, install_health, record_crash_events, timeout_sec, verify_tls, test_mode, test_mode_in_editor, script_errors, performance_*, game_uid) with UndoRedo support. Turning off require_user_consent, school_project, anonymous or verify_tls, changing endpoint, or turning on script_errors or a performance_* measurement, needs confirm=true after the user agreed; otherwise nothing is changed. Never sends project data over the network.",
			Vector<String>{ "enabled", "boolean", "app_id", "string", "build_id", "string", "app_version", "string", "build_channel", "string", "endpoint", "string", "require_user_consent", "boolean", "school_project", "boolean", "anonymous", "boolean", "install_health", "boolean", "record_crash_events", "boolean", "timeout_sec", "number", "verify_tls", "boolean", "test_mode", "boolean", "test_mode_in_editor", "boolean", "script_errors", "boolean", "performance_cpu_gpu", "boolean", "performance_frame", "boolean", "performance_rendering", "boolean", "performance_memory", "boolean", "performance_network", "boolean", "performance_loading", "boolean", "performance_custom", "boolean", "performance_gpu_driver", "boolean", "performance_frame_window_sec", "number", "performance_level_window_sec", "number", "game_uid", "string", "settings", "object", "save", "boolean", "confirm", "boolean" }, Vector<String>{});
	add_schema("analytics_find_events", "Scans local project scripts (.gd, .cs, .cpp, .h, .ts, .js, .luau, .lua) for analytics event calls with file and line numbers, comparing against built-in events and local/registered definitions. Hidden folders, node_modules, linked folders, folders with .gdignore and the blazium_games plugin are skipped and listed in skipped_dirs; truncated is true when a limit was reached. Never sends project code or events over the network.",
			Vector<String>{ "dir", "string", "schemas_path", "string", "registered_events", "array", "include_builtins", "boolean", "max_files", "number", "max_results", "number" }, Vector<String>{});
	add_schema("analytics_watch", "Reads the analytics events that the game stored in its queue file and has not sent yet. To continue, pass next_index as since_index and next_event_id as since_event_id; reset is true when the queue was sent in between and events may be missed. Not covered: events sent between two calls, signed-in events that the blazium_games plugin holds in memory, and events queued by the native BlaziumGames library. Never sends project code or events over the network.",
			Vector<String>{ "since_index", "number", "since_event_id", "string", "limit", "number", "event_filter", "string", "queue_dir", "string" }, Vector<String>{});
}

#endif
