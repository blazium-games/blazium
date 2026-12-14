/**************************************************************************/
/*  justamcp_sherpa_onnx_tools.cpp                                        */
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

#include "justamcp_sherpa_onnx_tools.h"

#include "justamcp_tool_schema_builder.h"

#include "core/object/class_db.h"

#include "modules/modules_enabled.gen.h"

#ifdef MODULE_SHERPA_ONNX_ENABLED
#include "modules/sherpa_onnx/sherpa_onnx.h"
#endif

void JustAMCPSherpaOnnxTools::_bind_methods() {
	ClassDB::bind_method(D_METHOD("provide_tool_schemas", "register_only", "ignore_settings", "include_disabled_tools"), &JustAMCPSherpaOnnxTools::provide_tool_schemas, DEFVAL(false), DEFVAL(false), DEFVAL(false));
	ClassDB::bind_method(D_METHOD("execute_tool", "tool_name", "arguments"), &JustAMCPSherpaOnnxTools::execute_tool);
}

Dictionary JustAMCPSherpaOnnxTools::_make_error(const String &p_message) const {
	Dictionary result;
	result["ok"] = false;
	result["error"] = p_message;
	return result;
}

String JustAMCPSherpaOnnxTools::_normalize_tool_name(const String &p_tool_name) const {
	if (p_tool_name.begins_with("blazium_")) {
		return p_tool_name.substr(8);
	}
	return p_tool_name;
}

Array JustAMCPSherpaOnnxTools::provide_tool_schemas(bool p_register_only, bool p_ignore_settings, bool p_include_disabled_tools) {
	return get_tool_schemas(p_register_only, p_ignore_settings, p_include_disabled_tools);
}

Array JustAMCPSherpaOnnxTools::get_tool_schemas(bool p_register_only, bool p_ignore_settings, bool p_include_disabled_tools) {
	Array tools;
#ifndef MODULE_SHERPA_ONNX_ENABLED
	(void)p_register_only;
	(void)p_ignore_settings;
	(void)p_include_disabled_tools;
	return tools;
#else
	const String current_category = "sherpa_onnx_tools";
	const bool is_core = false;

	auto add_schema = [&](const String &p_name, const String &p_desc, const Vector<String> &p_props, const Vector<String> &p_req) {
		const String full_name = "blazium_" + p_name;
		if (p_register_only) {
			JustAMCPToolSchemaBuilder::register_tool_settings(current_category, full_name, is_core);
			return;
		}
		bool cat_enabled = true;
		bool tool_enabled = true;
		if (!JustAMCPToolSchemaBuilder::resolve_tool_enabled(current_category, full_name, p_ignore_settings, p_include_disabled_tools, cat_enabled, tool_enabled)) {
			return;
		}
		tools.push_back(JustAMCPToolSchemaBuilder::build_tool_schema(full_name, p_desc, current_category, cat_enabled && tool_enabled, p_props, p_req));
	};

	add_schema("sherpa_onnx_status", "Returns SherpaOnnx runtime load state, version, loaded path, and last error.",
			Vector<String>{}, Vector<String>{});
	add_schema("sherpa_onnx_load_runtime", "Loads the SherpaOnnx native runtime from an optional path or directory.",
			Vector<String>{ "path", "string" }, Vector<String>{});
	add_schema("sherpa_onnx_unload_runtime", "Unloads the SherpaOnnx native runtime.",
			Vector<String>{}, Vector<String>{});
	add_schema("sherpa_onnx_validate_runtime", "Validates a SherpaOnnx runtime directory without loading it.",
			Vector<String>{ "dir", "string" }, Vector<String>{});
	add_schema("sherpa_onnx_validate_model", "Validates SherpaOnnx model files for a given model_type enum integer (0-12).",
			Vector<String>{ "model_type", "integer", "paths", "object" }, Vector<String>{ "model_type", "paths" });

	return tools;
#endif
}

Dictionary JustAMCPSherpaOnnxTools::execute_tool(const String &p_tool_name, const Dictionary &p_args) {
#ifndef MODULE_SHERPA_ONNX_ENABLED
	(void)p_tool_name;
	(void)p_args;
	return _make_error("sherpa_onnx module is not enabled in this build.");
#else
	SherpaOnnx *sherpa = SherpaOnnx::get_singleton();
	if (!sherpa) {
		return _make_error("SherpaOnnx singleton is unavailable.");
	}
	const String name = _normalize_tool_name(p_tool_name);

	if (name == "sherpa_onnx_status") {
		Dictionary result;
		result["ok"] = true;
		result["loaded"] = sherpa->is_library_loaded();
		result["version"] = sherpa->get_version();
		result["library_path"] = sherpa->get_loaded_library_path();
		result["last_error"] = sherpa->get_last_error();
		return result;
	}

	if (name == "sherpa_onnx_load_runtime") {
		Error err = sherpa->load_library(p_args.get("path", ""));
		Dictionary result;
		result["ok"] = err == OK;
		result["loaded"] = sherpa->is_library_loaded();
		result["library_path"] = sherpa->get_loaded_library_path();
		if (err != OK) {
			result["error"] = sherpa->get_last_error();
		}
		return result;
	}

	if (name == "sherpa_onnx_unload_runtime") {
		Error err = sherpa->unload_library();
		Dictionary result;
		result["ok"] = err == OK;
		result["loaded"] = sherpa->is_library_loaded();
		if (err != OK) {
			result["error"] = sherpa->get_last_error();
		}
		return result;
	}

	if (name == "sherpa_onnx_validate_runtime") {
		return sherpa->validate_runtime(p_args.get("dir", ""));
	}

	if (name == "sherpa_onnx_validate_model") {
		const int mt = int(p_args.get("model_type", -1));
		if (mt < 0 || mt > (int)SherpaOnnx::MODEL_VAD_TEN) {
			return _make_error(vformat("Invalid model_type %d (expected 0..%d).", mt, (int)SherpaOnnx::MODEL_VAD_TEN));
		}
		return sherpa->validate_model_files((SherpaOnnx::ModelType)mt, p_args.get("paths", Dictionary()));
	}

	return _make_error("Unknown SherpaOnnx tool: " + p_tool_name);
#endif
}

JustAMCPSherpaOnnxTools::JustAMCPSherpaOnnxTools() {
}

JustAMCPSherpaOnnxTools::~JustAMCPSherpaOnnxTools() {
}

#endif
