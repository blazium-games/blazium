/**************************************************************************/
/*  justamcp_prompt_blazium_workflows.cpp                                 */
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

#include "justamcp_prompt_blazium_workflows.h"

void JustAMCPPromptBlaziumWorkflow::_bind_methods() {
}

JustAMCPPromptBlaziumWorkflow::JustAMCPPromptBlaziumWorkflow(WorkflowKind p_kind) {
	kind = p_kind;
}

JustAMCPPromptBlaziumWorkflow::~JustAMCPPromptBlaziumWorkflow() {
}

String JustAMCPPromptBlaziumWorkflow::get_name() const {
	switch (kind) {
		case PROJECT_INTAKE:
			return "blazium_project_intake";

		case SCENE_BUILD:
			return "blazium_scene_build_workflow";

		case RUNTIME_TEST_LOOP:
			return "blazium_runtime_test_loop";

		case AUTOWORK_FIX_LOOP:
			return "blazium_autowork_fix_loop";

		case DIAGNOSTICS_TRIAGE:
			return "blazium_diagnostics_triage";

		case VISUAL_PROOF:
			return "blazium_visual_proof";

		case VERSION_MIGRATION:
			return "blazium_version_migration";

		case REPRODUCE_SLOW_BUILD:
			return "reproduce_slow_build";
	}

	return "blazium_project_intake";
}

String JustAMCPPromptBlaziumWorkflow::_get_title() const {
	switch (kind) {
		case PROJECT_INTAKE:
			return "Blazium Project Intake";

		case SCENE_BUILD:
			return "Blazium Scene Build Workflow";

		case RUNTIME_TEST_LOOP:
			return "Blazium Runtime Test Loop";

		case AUTOWORK_FIX_LOOP:
			return "Blazium Autowork Fix Loop";

		case DIAGNOSTICS_TRIAGE:
			return "Blazium Diagnostics Triage";

		case VISUAL_PROOF:
			return "Blazium Visual Proof";

		case VERSION_MIGRATION:
			return "Blazium Version Migration";

		case REPRODUCE_SLOW_BUILD:
			return "Reproduce Slow Build";
	}

	return "Blazium Project Intake";
}

String JustAMCPPromptBlaziumWorkflow::_get_description() const {
	switch (kind) {
		case PROJECT_INTAKE:
			return "Loads Blazium project, scene, selection, and JustAMCP guide context before starting substantial engine work. Template v1.";

		case SCENE_BUILD:
			return "Turns a gameplay feature request into a deterministic scene/script/signal/resource build workflow using JustAMCP tools. Template v1.";

		case RUNTIME_TEST_LOOP:
			return "Runs and inspects a Blazium scene through the editor/runtime bridge, including screenshots, logs, input, and clean shutdown. Template v1.";

		case AUTOWORK_FIX_LOOP:
			return "Runs Autowork tests, reads results, diagnoses failures, patches scripts when requested, validates, and reruns. Template v1.";

		case DIAGNOSTICS_TRIAGE:
			return "Aggregates Blazium logs, runtime status, scene validation, project state, and performance context into a structured diagnosis. Template v1.";

		case VISUAL_PROOF:
			return "Sets the editor camera, screenshots, applies a change, repeats the same camera, and compares the two shots with the existing compare tool.";

		case VERSION_MIGRATION:
			return "Moves a Godot 4.x project onto the Blazium 4.8 line. Keeps the current pin unless migration was requested. Template v1.";

		case REPRODUCE_SLOW_BUILD:
			return "Reads the worst-performing scenes from a build, reproduces them locally in the running game with runtime_perf_capture and profiler_capture, applies a targeted fix, and verifies improvement with runtime_perf_compare.";
	}

	return "";
}

Array JustAMCPPromptBlaziumWorkflow::_get_arguments() const {
	Array arguments;

	switch (kind) {
		case PROJECT_INTAKE:
			arguments.push_back(_make_prompt_argument("scope", "Context scope: all, project, scene, runtime, docs.", false));

			arguments.push_back(_make_prompt_argument("detail_level", "Output detail level: brief, normal, deep.", false));

			break;

		case SCENE_BUILD:
			arguments.push_back(_make_prompt_argument("feature", "Gameplay feature, mechanic, or scene system to build.", true));

			arguments.push_back(_make_prompt_argument("scene_path", "Optional res:// scene path to modify or create.", false));

			arguments.push_back(_make_prompt_argument("output_mode", "Workflow mode: plan, apply, or review.", false));

			break;

		case RUNTIME_TEST_LOOP:
			arguments.push_back(_make_prompt_argument("target", "Run target: current, main, or scene_path.", false));

			arguments.push_back(_make_prompt_argument("scene_path", "res:// scene path when target is scene_path.", false));

			arguments.push_back(_make_prompt_argument("input_sequence", "Optional natural-language input sequence to drive after launch.", false));

			arguments.push_back(_make_prompt_argument("stop_after", "Whether to stop the game after inspection: true or false.", false));

			arguments.push_back(_make_prompt_argument("seed", "Optional numeric seed passed to editor_play_scene.", false));

			arguments.push_back(_make_prompt_argument("frozen", "Start frozen, then step with runtime_step or runtime_step_until.", false));

			break;

		case VISUAL_PROOF:
			arguments.push_back(_make_prompt_argument("change", "What to change between the two screenshots.", true));

			arguments.push_back(_make_prompt_argument("camera", "Optional camera position, rotation, and fov to lock for both shots.", false));

			arguments.push_back(_make_prompt_argument("asset_path", "res:// path of the asset that must be loaded in the after shot.", false));

			break;

		case VERSION_MIGRATION:
			arguments.push_back(_make_prompt_argument("from_version", "Source engine line, for example Godot 4.3 or Godot 4.6.", false));

			break;

		case AUTOWORK_FIX_LOOP:
			arguments.push_back(_make_prompt_argument("test_scope", "Autowork scope: all, directory, script, or name.", false));

			arguments.push_back(_make_prompt_argument("target", "Directory, script path, or test name for focused Autowork execution.", false));

			arguments.push_back(_make_prompt_argument("patch_mode", "Patch behavior: suggest or apply.", false));

			break;

		case DIAGNOSTICS_TRIAGE:
			arguments.push_back(_make_prompt_argument("symptom", "Observed symptom, error, or behavior to diagnose.", false));

			arguments.push_back(_make_prompt_argument("scope", "Diagnosis scope: all, editor, runtime, scene, project, performance.", false));

			arguments.push_back(_make_prompt_argument("detail_level", "Output detail level: brief, normal, deep.", false));

			break;

		case REPRODUCE_SLOW_BUILD:
			arguments.push_back(_make_prompt_argument("game_id", "Optional Blazium Games game ID or slug to look up slow scenes on the platform.", false));

			arguments.push_back(_make_prompt_argument("build_id", "Optional build ID to pull player frame-time reports for.", false));

			arguments.push_back(_make_prompt_argument("scene_path", "Optional res:// scene path to reproduce locally.", false));

			arguments.push_back(_make_prompt_argument("inputs", "Optional short input sequence description to drive during capture.", false));

			arguments.push_back(_make_prompt_argument("duration_sec", "Capture window in seconds (default 5).", false));

			break;
	}

	return arguments;
}

Dictionary JustAMCPPromptBlaziumWorkflow::get_prompt() const {
	Dictionary result;

	result["name"] = get_name();

	result["title"] = _get_title();

	result["description"] = _get_description();

	result["arguments"] = _get_arguments();

	return result;
}

void JustAMCPPromptBlaziumWorkflow::_append_common_context(Array &r_messages) const {
	r_messages.push_back(_make_resource_message("blazium://project/info"));

	r_messages.push_back(_make_resource_message("blazium://scene/current"));

	r_messages.push_back(_make_resource_message("blazium://guide/tool-index"));
}

Dictionary JustAMCPPromptBlaziumWorkflow::_get_project_intake_messages(const Dictionary &p_args) {
	String scope = p_args.has("scope") ? String(p_args["scope"]) : "all";

	String detail_level = p_args.has("detail_level") ? String(p_args["detail_level"]) : "normal";

	Array messages;

	String text = "You are preparing to work inside a Blazium Engine project through JustAMCP.\n\n";

	text += "Goal: perform a project intake before any substantial editing or runtime operation.\n";

	text += "Requested scope: " + scope + "\n";

	text += "Detail level: " + detail_level + "\n\n";

	text += "Process:\n";

	text += "1. Read the embedded project, scene, selection, tool-index, and troubleshooting resources.\n";

	text += "2. Summarize project readiness, active scene state, current selection, and the safest JustAMCP tool families for the next action.\n";

	text += "3. If context is missing, call targeted tools such as `blazium_scene_tree_dump`, `blazium_get_project_info`, `blazium_get_guide`, or `blazium_search_tools`.\n";

	text += "4. Return a concise intake report with: current state, likely next tools, risks, and what information is still needed.\n";

	text += "Do not mutate the project during intake.";

	messages.push_back(_make_text_message(text));

	_append_common_context(messages);

	messages.push_back(_make_resource_message("blazium://selection/current"));

	messages.push_back(_make_resource_message("blazium://guide/troubleshooting"));

	Dictionary result;

	result["description"] = "Blazium Project Intake";

	result["messages"] = messages;

	result["ok"] = true;

	return result;
}

Dictionary JustAMCPPromptBlaziumWorkflow::_get_scene_build_messages(const Dictionary &p_args) {
	Dictionary validation = _validate_required_arguments(p_args, Vector<String>{ "feature" });

	if (!validation.get("ok", false)) {
		return validation;
	}

	String feature = String(p_args["feature"]);

	String scene_path = p_args.has("scene_path") ? String(p_args["scene_path"]) : "";

	String output_mode = p_args.has("output_mode") ? String(p_args["output_mode"]) : "plan";

	Array messages;

	String text = "You are a senior Blazium game developer building a scene workflow through JustAMCP.\n\n";

	text += "Feature to build: " + feature + "\n";

	text += "Scene path: " + (scene_path.is_empty() ? "[current or new scene]" : scene_path) + "\n";

	text += "Output mode: " + output_mode + "\n\n";

	text += "Workflow:\n";

	text += "1. Inspect embedded project and scene context before choosing tools.\n";

	text += "2. Use `blazium_docs_search` or `blazium_classdb_query` before relying on an unfamiliar class, node, method, signal, or property.\n";

	text += "3. For planning, produce a scene tree, script list, signal map, resources, and exact JustAMCP tool sequence.\n";

	text += "4. For apply mode, use deterministic tools in order: scene creation/opening, node creation, script creation/patching, resource assignment, signal connection, validation, and save.\n";

	text += "5. Validate with `blazium_scene_validate`, `blazium_validate_script`, `blazium_list_connections`, and `blazium_scene_tree_dump` before reporting completion.\n\n";

	text += "Rules:\n";

	text += "- Prefer composition, PackedScene boundaries, call-down/signal-up communication, typed GDScript, and explicit exported references.\n";

	text += "- Avoid hardcoded fragile node paths unless the scene owns that internal structure.\n";

	text += "- If output_mode is review, do not mutate files; return a critique and proposed tool sequence.";

	messages.push_back(_make_text_message(text));

	_append_common_context(messages);

	messages.push_back(_make_resource_message("blazium://scene/hierarchy"));

	messages.push_back(_make_resource_message("blazium://guide/scene-editing"));

	Dictionary result;

	result["description"] = "Blazium Scene Build Workflow";

	result["messages"] = messages;

	result["ok"] = true;

	return result;
}

Dictionary JustAMCPPromptBlaziumWorkflow::_get_runtime_test_loop_messages(const Dictionary &p_args) {
	String target = p_args.has("target") ? String(p_args["target"]) : "current";

	String scene_path = p_args.has("scene_path") ? String(p_args["scene_path"]) : "";

	String input_sequence = p_args.has("input_sequence") ? String(p_args["input_sequence"]) : "";

	String stop_after = p_args.has("stop_after") ? String(p_args["stop_after"]) : "true";

	Array messages;

	String text = "You are running a repeatable Blazium runtime test loop through JustAMCP.\n\n";

	text += "Run target: " + target + "\n";

	text += "Scene path: " + (scene_path.is_empty() ? "[not provided]" : scene_path) + "\n";

	text += "Input sequence: " + (input_sequence.is_empty() ? "[none]" : input_sequence) + "\n";

	text += "Stop after inspection: " + stop_after + "\n\n";

	text += "Workflow:\n";

	text += "1. Start the game with `blazium_editor_play_main`, `blazium_editor_play_scene`, or `blazium_project_run`. Pass `seed`, `fixed_fps`, and `frozen` on `blazium_editor_play_scene` when the run must be repeatable or start paused.\n";

	text += "2. Call `blazium_wait`, then inspect readiness with `blazium_editor_is_playing`, `blazium_get_runtime_status`, `blazium_runtime_info`, `blazium_runtime_get_errors`, and `blazium://play/clock`.\n";

	text += "3. While frozen, advance with `blazium_runtime_step` (`duration_ms` or `frames`) or `blazium_runtime_step_until` (a GDScript predicate, capped by `max_frames`). Put `inputs` on the step so `inject_action`, `inject_key`, and `inject_mouse_click` run inside the unpaused window. Set speed with `blazium_runtime_set_time_scale`.\n";

	text += "4. If an input sequence is provided outside a frozen step, drive it with `blazium_simulate_action`, `blazium_simulate_key`, `blazium_simulate_mouse_click`, or runtime UI tools.\n";

	text += "5. Capture evidence with `blazium_take_game_screenshot`, `blazium_editor_get_errors`, `blazium_runtime_get_tree`, and `blazium_runtime_batch_get_properties` when useful.\n";

	text += "6. If stop_after is true, stop with `blazium_editor_stop_play` before editing scripts.\n";

	text += "7. Return observed behavior, errors, screenshots or resource references, and next fixes.\n";

	messages.push_back(_make_text_message(text));

	_append_common_context(messages);

	messages.push_back(_make_resource_message("blazium://guide/testing-loop"));

	messages.push_back(_make_resource_message("blazium://logs/recent"));

	messages.push_back(_make_resource_message("blazium://performance"));

	messages.push_back(_make_resource_message("blazium://play/clock"));

	Dictionary result;

	result["description"] = "Blazium Runtime Test Loop";

	result["messages"] = messages;

	result["ok"] = true;

	return result;
}

Dictionary JustAMCPPromptBlaziumWorkflow::_get_autowork_fix_loop_messages(const Dictionary &p_args) {
	String test_scope = p_args.has("test_scope") ? String(p_args["test_scope"]) : "all";

	String target = p_args.has("target") ? String(p_args["target"]) : "";

	String patch_mode = p_args.has("patch_mode") ? String(p_args["patch_mode"]) : "suggest";

	Array messages;

	String text = "You are running a Blazium Autowork test-fix loop through JustAMCP.\n\n";

	text += "Test scope: " + test_scope + "\n";

	text += "Target: " + (target.is_empty() ? "[not provided]" : target) + "\n";

	text += "Patch mode: " + patch_mode + "\n\n";

	text += "Workflow:\n";

	text += "1. Run tests with `blazium_autowork_run_all_tests`, `blazium_autowork_run_tests_in_directory`, `blazium_autowork_run_test_script`, or `blazium_autowork_run_test_by_name` based on scope.\n";

	text += "2. Read structured results from the embedded `blazium://test/results` resource and recent logs.\n";

	text += "3. Diagnose failures by category: missing scene-tree setup, assertion type mismatch, signal await hang, orphaned nodes, float precision, syntax/type errors, or changed production behavior.\n";

	text += "4. If patch_mode is suggest, return exact drop-in patches without editing. If patch_mode is apply, patch with `blazium_patch_script` or `blazium_edit_script` and then validate with `blazium_validate_script`.\n";

	text += "5. Rerun the smallest relevant test scope after each patch and stop when tests pass or a blocker requires user input.\n";

	text += "6. Return failure summary, root cause, files touched or proposed, final test state, and residual risks.\n";

	messages.push_back(_make_text_message(text));

	_append_common_context(messages);

	messages.push_back(_make_resource_message("blazium://test/results"));

	messages.push_back(_make_resource_message("blazium://logs/recent"));

	messages.push_back(_make_resource_message("blazium://guide/troubleshooting"));

	Dictionary result;

	result["description"] = "Blazium Autowork Fix Loop";

	result["messages"] = messages;

	result["ok"] = true;

	return result;
}

Dictionary JustAMCPPromptBlaziumWorkflow::_get_diagnostics_triage_messages(const Dictionary &p_args) {
	String symptom = p_args.has("symptom") ? String(p_args["symptom"]) : "";

	String scope = p_args.has("scope") ? String(p_args["scope"]) : "all";

	String detail_level = p_args.has("detail_level") ? String(p_args["detail_level"]) : "normal";

	Array messages;

	String text = "You are triaging a Blazium Engine issue through JustAMCP.\n\n";

	text += "Symptom: " + (symptom.is_empty() ? "[not provided]" : symptom) + "\n";

	text += "Scope: " + scope + "\n";

	text += "Detail level: " + detail_level + "\n\n";

	text += "Workflow:\n";

	text += "1. Read embedded project, scene, logs, performance, and troubleshooting resources.\n";

	text += "2. Gather deterministic evidence with `blazium_runtime_diagnose`, `blazium_scene_validate`, `blazium_project_state`, `blazium_profiling_detect_bottlenecks`, and `blazium_editor_get_errors` as relevant.\n";

	text += "3. Correlate symptoms with recent logs, runtime state, scene structure, project settings, missing resources, and performance counters.\n";

	text += "4. Produce a ranked diagnosis: likely cause, evidence, recommended fix, exact tools to run, and confidence.\n";

	text += "5. Do not mutate the project unless the user explicitly asks to apply a fix after triage.\n";

	messages.push_back(_make_text_message(text));

	_append_common_context(messages);

	messages.push_back(_make_resource_message("blazium://scene/hierarchy"));

	messages.push_back(_make_resource_message("blazium://logs/recent"));

	messages.push_back(_make_resource_message("blazium://performance"));

	messages.push_back(_make_resource_message("blazium://guide/troubleshooting"));

	Dictionary result;

	result["description"] = "Blazium Diagnostics Triage";

	result["messages"] = messages;

	result["ok"] = true;

	return result;
}

Dictionary JustAMCPPromptBlaziumWorkflow::_get_visual_proof_messages(const Dictionary &p_args) {
	const String change = p_args.has("change") ? String(p_args["change"]) : "[change]";
	const String camera = p_args.has("camera") ? String(p_args["camera"]) : "";
	const String asset_path = p_args.has("asset_path") ? String(p_args["asset_path"]) : "";
	String text = "You are proving a visual change in the Blazium editor.\n\n";
	text += "Change: " + change + "\n";
	text += "Camera: " + (camera.is_empty() ? "[use the current 3D editor camera]" : camera) + "\n";
	text += "Asset: " + (asset_path.is_empty() ? "[name the res:// path that must be loaded]" : asset_path) + "\n\n";
	text += "Workflow:\n";
	text += "1. Read `blazium_editor_get_camera`. If a camera was provided, apply it with `blazium_editor_set_camera` (position, rotation, fov).\n";
	text += "2. Capture the before shot with `blazium_editor_take_screenshot`.\n";
	text += "3. Make the requested change with the existing scene, shader, or particle tools.\n";
	text += "4. Set the same camera again with `blazium_editor_set_camera`.\n";
	text += "5. Capture the after shot with `blazium_editor_take_screenshot`.\n";
	text += "6. Compare the two PNG paths with `blazium_runtime_compare_screenshots`.\n";
	text += "7. Report the camera pose, both paths, the loaded res:// asset path, and whether the compare tool found a difference. A shot of a placeholder does not pass when an asset path was named.\n";
	Array messages;
	messages.push_back(_make_text_message(text));
	_append_common_context(messages);
	messages.push_back(_make_resource_message("blazium://editor/state"));
	Dictionary result;
	result["description"] = "Blazium Visual Proof";
	result["messages"] = messages;
	result["ok"] = true;
	return result;
}

Dictionary JustAMCPPromptBlaziumWorkflow::_get_version_migration_messages(const Dictionary &p_args) {
	const String from_version = p_args.has("from_version") ? String(p_args["from_version"]) : "[current project pin]";
	String text = "You are moving a project onto the Blazium 4.8 line.\n\n";
	text += "From: " + from_version + "\n\n";
	text += "Keep the project's current pin unless the user asked to migrate.\n";
	text += "Load the blazium-version-migration skill for the 4.x hop (HDR, AreaLight3D, virtual joystick, tween await).\n";
	text += "Godot 3 names (yield, export var, instance, KinematicBody, Spatial, File.new, Pool arrays, three-argument connect) are listed on blazium_gdscript_linter. Do not paste a second rename table here.\n";
	text += "After a class_name add, rename, or delete, finish the editor class scan or run `blazium --headless --import` before another script uses that name.\n";
	Array messages;
	messages.push_back(_make_text_message(text));
	_append_common_context(messages);
	Dictionary result;
	result["description"] = "Blazium Version Migration";
	result["messages"] = messages;
	result["ok"] = true;
	return result;
}

Dictionary JustAMCPPromptBlaziumWorkflow::_get_reproduce_slow_build_messages(const Dictionary &p_args) {
	const String game_id = p_args.has("game_id") ? String(p_args["game_id"]) : "";
	const String build_id = p_args.has("build_id") ? String(p_args["build_id"]) : "";
	const String scene_path = p_args.has("scene_path") ? String(p_args["scene_path"]) : "";
	const String inputs = p_args.has("inputs") ? String(p_args["inputs"]) : "";
	const String duration_sec = p_args.has("duration_sec") ? String(p_args["duration_sec"]) : "5";

	String text = "You are reproducing and fixing a slow build locally using Blazium JustAMCP.\n\n";
	text += "Game ID: " + (game_id.is_empty() ? "[read from platform tools or current project]" : game_id) + "\n";
	text += "Build ID: " + (build_id.is_empty() ? "[latest slow build or local]" : build_id) + "\n";
	text += "Scene path: " + (scene_path.is_empty() ? "[pick worst scene from player metrics or main scene]" : scene_path) + "\n";
	text += "Inputs: " + (inputs.is_empty() ? "[none]" : inputs) + "\n";
	text += "Capture duration (sec): " + duration_sec + "\n\n";
	text += "Workflow:\n";
	text += "1. Inspect telemetry and local crashes first: call `blazium_telemetry_status` and `blazium_crash_list_local` (`source: \"project\"`). If Blazium Games platform MCP tools are connected, read the worst scenes and frame_time distribution for the target build.\n";
	text += "2. Launch the target scene in Play Mode with `blazium_editor_play_scene` (or `blazium_debug_run`) and confirm a live game session with `blazium_debug_status`. Never rely on editor frame times.\n";
	text += "3. Capture a baseline in the running game process using `blazium_runtime_perf_capture` (`duration_sec: " + duration_sec + "`, plus any timed `inputs`) and save its `capture_id`. Confirm `measured_process` is `\"game\"`, inspect `p50_ms`, `p95_ms`, `p99_ms`, `max_ms`, `hitches` (timestamp, scene, script_functions, nearby_errors), and the `#210/#211` `histogram` buckets.\n";
	text += "4. Run `blazium_profiler_capture` while reproducing the hitch to pinpoint the top script functions on the slowest frames.\n";
	text += "5. Stop the game (`blazium_editor_stop_play`), inspect the offending script/scene, apply a minimal targeted fix, and validate with `blazium_validate_script` / `blazium_scene_validate`.\n";
	text += "6. Re-launch the same scene with the same inputs, run a second `blazium_runtime_perf_capture`, and compare the two runs with `blazium_runtime_perf_compare` (`before`, `after`).\n";
	text += "7. Report the root cause, the before/after p50/p95/p99/max/hitch deltas from `runtime_perf_compare`, the `measured_process`, and any remaining bottlenecks.\n";

	Array messages;
	messages.push_back(_make_text_message(text));
	_append_common_context(messages);
	messages.push_back(_make_resource_message("blazium://performance"));
	messages.push_back(_make_resource_message("blazium://logs/recent"));

	Dictionary result;
	result["description"] = "Reproduce Slow Build";
	result["messages"] = messages;
	result["ok"] = true;
	return result;
}

Dictionary JustAMCPPromptBlaziumWorkflow::get_messages(const Dictionary &p_args) {
	switch (kind) {
		case PROJECT_INTAKE:
			return _get_project_intake_messages(p_args);

		case SCENE_BUILD:
			return _get_scene_build_messages(p_args);

		case RUNTIME_TEST_LOOP:
			return _get_runtime_test_loop_messages(p_args);

		case AUTOWORK_FIX_LOOP:
			return _get_autowork_fix_loop_messages(p_args);

		case DIAGNOSTICS_TRIAGE:
			return _get_diagnostics_triage_messages(p_args);

		case VISUAL_PROOF:
			return _get_visual_proof_messages(p_args);

		case VERSION_MIGRATION:
			return _get_version_migration_messages(p_args);

		case REPRODUCE_SLOW_BUILD:
			return _get_reproduce_slow_build_messages(p_args);
	}

	return _make_error_result("Unknown Blazium workflow prompt.");
}

Dictionary JustAMCPPromptBlaziumWorkflow::complete(const Dictionary &p_argument) {
	String arg_name = p_argument.has("name") ? String(Variant(p_argument["name"])) : "";

	String arg_value = p_argument.has("value") ? String(Variant(p_argument["value"])) : "";

	if (arg_name == "scope") {
		return _make_completion(Vector<String>{ "all", "project", "scene", "runtime", "docs", "editor", "performance" }, arg_value);
	}

	if (arg_name == "detail_level") {
		return _make_completion(Vector<String>{ "brief", "normal", "deep" }, arg_value);
	}

	if (arg_name == "output_mode") {
		return _make_completion(Vector<String>{ "plan", "apply", "review" }, arg_value);
	}

	if (arg_name == "target") {
		return _make_completion(Vector<String>{ "current", "main", "scene_path" }, arg_value);
	}

	if (arg_name == "stop_after") {
		return _make_completion(Vector<String>{ "true", "false" }, arg_value);
	}

	if (arg_name == "test_scope") {
		return _make_completion(Vector<String>{ "all", "directory", "script", "name" }, arg_value);
	}

	if (arg_name == "patch_mode") {
		return _make_completion(Vector<String>{ "suggest", "apply" }, arg_value);
	}

	return _make_empty_completion();
}

#endif
