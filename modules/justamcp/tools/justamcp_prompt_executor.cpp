/**************************************************************************/
/*  justamcp_prompt_executor.cpp                                          */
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

#include "justamcp_prompt_executor.h"

#include "../justamcp_mcp_spec.h"
#include "../justamcp_pagination.h"
#include "core/config/project_settings.h"
#include "core/object/class_db.h"
#include "editor/editor_settings.h"
#include "justamcp_settings_resolver.h"
#include "modules/modules_enabled.gen.h"
#include "prompts/justamcp_prompt_asset_tagging_workflow.h"
#include "prompts/justamcp_prompt_autowork_failure_analyzer.h"
#include "prompts/justamcp_prompt_autowork_test_generator.h"
#include "prompts/justamcp_prompt_autowork_topics.h"
#include "prompts/justamcp_prompt_blazium_context.h"
#include "prompts/justamcp_prompt_blazium_gdscript_linter.h"
#include "prompts/justamcp_prompt_blazium_multiplayer_architect.h"
#include "prompts/justamcp_prompt_blazium_optimization.h"
#include "prompts/justamcp_prompt_blazium_scene_architect.h"
#include "prompts/justamcp_prompt_blazium_shader_expert.h"
#include "prompts/justamcp_prompt_blazium_ui_scaffolder.h"
#include "prompts/justamcp_prompt_blazium_workflows.h"
#include "prompts/justamcp_prompt_editor_state.h"
#include "prompts/justamcp_prompt_project_info.h"

void JustAMCPPromptExecutor::_bind_methods() {
	ClassDB::bind_method(D_METHOD("get_prompt", "name", "args"), &JustAMCPPromptExecutor::get_prompt);
	ClassDB::bind_method(D_METHOD("list_prompts", "cursor", "include_unlisted"), &JustAMCPPromptExecutor::list_prompts, DEFVAL(""), DEFVAL(false));
	ClassDB::bind_method(D_METHOD("complete_prompt", "ref", "argument", "context"), &JustAMCPPromptExecutor::complete_prompt, DEFVAL(Dictionary()));
	ClassDB::bind_method(D_METHOD("add_prompt", "prompt"), &JustAMCPPromptExecutor::add_prompt);
}

void JustAMCPPromptExecutor::register_settings() {
	GLOBAL_DEF_BASIC(PropertyInfo(Variant::BOOL, "blazium/justamcp/prompts"), true);
	if (EditorSettings::get_singleton()) {
		EDITOR_DEF_BASIC("blazium/justamcp/prompts", true);
	}

	JustAMCPPromptExecutor exec;
	Dictionary dict = exec.list_prompts("", true);
	if (dict.has("prompts")) {
		Array prompts = dict["prompts"];
		for (int i = 0; i < prompts.size(); i++) {
			Dictionary p = prompts[i];
			String name = p["name"];
			String desc = p["description"];
			String path = "blazium/justamcp/prompts/" + name;

			GLOBAL_DEF_BASIC(PropertyInfo(Variant::BOOL, path, PROPERTY_HINT_NONE, desc), true);
			if (EditorSettings::get_singleton()) {
				EDITOR_DEF_BASIC(path, true);
				EditorSettings::get_singleton()->add_property_hint(PropertyInfo(Variant::BOOL, path, PROPERTY_HINT_NONE, desc));
			}
		}
	}
}

JustAMCPPromptExecutor::JustAMCPPromptExecutor() {
	add_prompt(memnew(JustAMCPPromptBlaziumContext));
	add_prompt(memnew(JustAMCPPromptBlaziumWorkflow(JustAMCPPromptBlaziumWorkflow::PROJECT_INTAKE)));
	add_prompt(memnew(JustAMCPPromptBlaziumWorkflow(JustAMCPPromptBlaziumWorkflow::SCENE_BUILD)));
	add_prompt(memnew(JustAMCPPromptBlaziumWorkflow(JustAMCPPromptBlaziumWorkflow::RUNTIME_TEST_LOOP)));
	add_prompt(memnew(JustAMCPPromptBlaziumWorkflow(JustAMCPPromptBlaziumWorkflow::AUTOWORK_FIX_LOOP)));
	add_prompt(memnew(JustAMCPPromptBlaziumWorkflow(JustAMCPPromptBlaziumWorkflow::DIAGNOSTICS_TRIAGE)));
	add_prompt(memnew(JustAMCPPromptBlaziumWorkflow(JustAMCPPromptBlaziumWorkflow::VISUAL_PROOF)));
	add_prompt(memnew(JustAMCPPromptBlaziumWorkflow(JustAMCPPromptBlaziumWorkflow::VERSION_MIGRATION)));
	add_prompt(memnew(JustAMCPPromptBlaziumWorkflow(JustAMCPPromptBlaziumWorkflow::REPRODUCE_SLOW_BUILD)));
	add_prompt(memnew(JustAMCPPromptProjectInfo));
	add_prompt(memnew(JustAMCPPromptEditorState));
	add_prompt(memnew(JustAMCPPromptAutoworkTestGenerator));
	add_prompt(memnew(JustAMCPPromptAutoworkTopic("blazium_autowork_runner", "Autowork runner",
			"AutoworkTest is the unit runner base class. Discover test_* methods. The tool family blazium/justamcp/tools/autowork_tools is off by default. --aw-e2e does not start a unit run. Results go to user://autowork_results.json. Exit 0 means no failed test. Exit 1 means a test failed.")));
	add_prompt(memnew(JustAMCPPromptAutoworkTopic("blazium_autowork_doubles", "Autowork doubles",
			"create_double returns a double. An unstubbed method returns null. to_call_super runs the original method. to_do_nothing returns null and does not run the original. when_passed applies to the stub that was just declared. A spy records the call and then runs the original method unless a stub replaces it. INCLUDE_NATIVE wraps native methods the script does not already override. Typed calls can still hit the original method.")));
	add_prompt(memnew(JustAMCPPromptAutoworkTopic("blazium_autowork_e2e", "Autowork automation server",
			"The automation server is AutoworkE2EServer. It is not the unit runner. --aw-e2e does not run test_* methods. Use the unit flags --aw-dir, --aw-file, and --aw-test for AutoworkTest scripts.")));
	add_prompt(memnew(JustAMCPPromptAutoworkFailureAnalyzer));
	add_prompt(memnew(JustAMCPPromptBlaziumOptimization));
	add_prompt(memnew(JustAMCPPromptBlaziumSceneArchitect));
	add_prompt(memnew(JustAMCPPromptBlaziumGDScriptLinter));
	add_prompt(memnew(JustAMCPPromptBlaziumMultiplayerArchitect));
	add_prompt(memnew(JustAMCPPromptBlaziumUIScaffolder));
	add_prompt(memnew(JustAMCPPromptBlaziumShaderExpert));
#ifdef MODULE_ASSETTAGS_ENABLED
	add_prompt(memnew(JustAMCPPromptAssetTaggingWorkflow));
#endif
}

JustAMCPPromptExecutor::~JustAMCPPromptExecutor() {}

void JustAMCPPromptExecutor::add_prompt(const Ref<JustAMCPPrompt> &p_prompt) {
	if (p_prompt.is_valid()) {
		registered_prompts.push_back(p_prompt);
	}
}

Dictionary JustAMCPPromptExecutor::list_prompts(const String &cursor, bool p_include_unlisted) {
	Array prompts;
	for (int i = 0; i < registered_prompts.size(); i++) {
		if (registered_prompts[i].is_valid()) {
			const String name = registered_prompts[i]->get_name();
			if (!p_include_unlisted && !JustAMCPSettingsResolver::is_prompt_listed(name)) {
				continue;
			}
			Dictionary prompt = registered_prompts[i]->get_prompt();
			justamcp_attach_icons(prompt);
			prompts.push_back(prompt);
		}
	}
	return justamcp_pagination_slice_array(prompts, cursor, "prompts");
}

Dictionary JustAMCPPromptExecutor::get_prompt(const String &p_name, const Dictionary &p_args) {
	for (int i = 0; i < registered_prompts.size(); i++) {
		if (registered_prompts[i].is_valid() && registered_prompts[i]->get_name() == p_name) {
			Dictionary schema = registered_prompts[i]->get_prompt();
			Array arguments = schema.get("arguments", Array());
			for (int j = 0; j < arguments.size(); j++) {
				Dictionary argument = arguments[j];
				bool required = argument.get("required", false);
				String arg_name = argument.get("name", "");
				if (!required || arg_name.is_empty()) {
					continue;
				}
				if (!p_args.has(arg_name) || p_args[arg_name].get_type() == Variant::NIL || (p_args[arg_name].get_type() == Variant::STRING && String(p_args[arg_name]).strip_edges().is_empty())) {
					Dictionary result;
					result["ok"] = false;
					result["error_code"] = -32602;
					result["error"] = "Missing required prompt argument: " + arg_name;
					return result;
				}
			}
			return registered_prompts[i]->get_messages(p_args);
		}
	}

	Dictionary result;
	result["ok"] = false;
	result["error_code"] = -32602;
	result["error"] = "Unknown prompt: " + p_name;
	return result;
}

Dictionary JustAMCPPromptExecutor::complete_prompt(const Dictionary &p_ref, const Dictionary &p_argument, const Dictionary &p_context) {
	String ref_name = p_ref.has("name") ? String(Variant(p_ref["name"])) : "";
	Dictionary argument = p_argument.duplicate();
	if (!p_context.is_empty()) {
		argument["context"] = p_context;
	}

	for (int i = 0; i < registered_prompts.size(); i++) {
		if (registered_prompts[i].is_valid() && registered_prompts[i]->get_name() == ref_name) {
			Dictionary result;
			result["completion"] = registered_prompts[i]->complete(argument);
			return result;
		}
	}

	Dictionary result;
	Dictionary completion;
	completion["values"] = Array();
	completion["total"] = 0;
	completion["hasMore"] = false;
	result["completion"] = completion;
	return result;
}

#endif
