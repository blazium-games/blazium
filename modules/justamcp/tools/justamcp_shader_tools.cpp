/**************************************************************************/
/*  justamcp_shader_tools.cpp                                             */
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

#include "justamcp_shader_tools.h"
#include "../justamcp_editor_filesystem.h"
#include "../justamcp_editor_scene_access.h"
#include "../justamcp_read_limits.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/resource_loader.h"
#include "core/io/resource_saver.h"
#include "core/math/expression.h"
#include "scene/3d/mesh_instance_3d.h"
#include "scene/main/canvas_item.h"
#include "scene/resources/material.h"
#include "scene/resources/shader.h"
#include "scene/resources/visual_shader.h"
#include "servers/rendering/shader_language.h"
#include "servers/rendering/shader_preprocessor.h"
#include "servers/rendering/shader_types.h"

#include "../justamcp_mcp_tool_macros.h"

static bool _justamcp_is_shader_path(const String &p_path) {
	return p_path.get_extension().to_lower() == "gdshader" || p_path.get_extension().to_lower() == "gdshaderinc";
}

JustAMCPShaderTools::JustAMCPShaderTools() {
}

JustAMCPShaderTools::~JustAMCPShaderTools() {
}

Node *JustAMCPShaderTools::_find_node_by_path(const String &p_path) {
	if (p_path == "." || p_path.is_empty()) {
		return JustAMCPEditorSceneAccess::get_edited_root();
	}
	Node *root = JustAMCPEditorSceneAccess::get_edited_root();
	if (!root) {
		return nullptr;
	}
	return root->get_node_or_null(NodePath(p_path));
}

Dictionary JustAMCPShaderTools::execute_tool(const String &p_tool_name, const Dictionary &p_args) {
	if (p_tool_name == "create_shader") {
		return create_shader(p_args);
	}
	if (p_tool_name == "read_shader") {
		return read_shader(p_args);
	}
	if (p_tool_name == "edit_shader") {
		return edit_shader(p_args);
	}
	if (p_tool_name == "assign_shader_material") {
		return assign_shader_material(p_args);
	}
	if (p_tool_name == "set_shader_param") {
		return set_shader_param(p_args);
	}
	if (p_tool_name == "get_shader_params") {
		return get_shader_params(p_args);
	}
	if (p_tool_name == "validate_shader") {
		return validate_shader(p_args);
	}
	if (p_tool_name == "visual_shader_edit") {
		return visual_shader_edit(p_args);
	}

	return Dictionary();
}

Dictionary JustAMCPShaderTools::create_shader(const Dictionary &p_params) {
	if (!p_params.has("path")) {
		return MCP_INVALID_PARAMS("Missing path");
	}
	String path = p_params["path"];
	if (!_justamcp_is_shader_path(path)) {
		return MCP_INVALID_PARAMS("Shader path must end with .gdshader or .gdshaderinc");
	}
	if (path.ends_with(".tscn") || path.ends_with(".tres") || path == "res://main.tscn") {
		return MCP_ERROR(-32000, "Refusing to overwrite non-shader path: " + path);
	}
	String content = p_params.has("content") ? String(p_params["content"]) : "";
	String shader_type = p_params.has("shader_type") ? String(p_params["shader_type"]) : "spatial";

	if (content.is_empty()) {
		if (shader_type == "spatial") {
			content = "shader_type spatial;\n\nvoid vertex() {\n\t// Called for every vertex\n}\n\nvoid fragment() {\n\t// Called for every pixel\n\tALBEDO = vec3(1.0);\n}\n";
		} else if (shader_type == "canvas_item") {
			content = "shader_type canvas_item;\n\nvoid vertex() {\n\t// Called for every vertex\n}\n\nvoid fragment() {\n\t// Called for every pixel\n\tCOLOR = vec4(1.0);\n}\n";
		} else if (shader_type == "particles") {
			content = "shader_type particles;\n\nvoid start() {\n\t// Called when particle spawns\n}\n\nvoid process() {\n\t// Called every frame per particle\n}\n";
		} else if (shader_type == "sky") {
			content = "shader_type sky;\n\nvoid sky() {\n\tCOLOR = vec3(0.3, 0.5, 0.8);\n}\n";
		}
	}

	if (!bool(p_params.get("skip_validation", false))) {
		String err_text;
		int err_line = -1;
		const bool is_inc = path.get_extension().to_lower() == "gdshaderinc";
		if (!validate_shader_code(content, is_inc, err_text, err_line)) {
			Dictionary err = MCP_ERROR(-32602, vformat("validation: Shader compilation failed at line %d: %s", err_line, err_text));
			err["error_line"] = err_line;
			err["compiler_error"] = err_text;
			err["written"] = false;
			return err;
		}
	}

	String dir_path = path.get_base_dir();
	Ref<DirAccess> da = DirAccess::create(DirAccess::ACCESS_RESOURCES);
	if (!da->dir_exists(dir_path)) {
		da->make_dir_recursive(dir_path);
	}

	Ref<FileAccess> file = FileAccess::open(path, FileAccess::WRITE);
	if (file.is_null()) {
		return MCP_ERROR(-32000, "Cannot create shader file: " + path);
	}

	file->store_string(content);
	file->close();

	JustAMCPEditorFilesystem::refresh_path(path);

	Dictionary res;
	res["path"] = path;
	res["shader_type"] = shader_type;
	res["created"] = true;
	res["validated"] = !bool(p_params.get("skip_validation", false));
	return MCP_SUCCESS(res);
}

Dictionary JustAMCPShaderTools::read_shader(const Dictionary &p_params) {
	if (!p_params.has("path")) {
		return MCP_INVALID_PARAMS("Missing path");
	}
	String path = p_params["path"];
	if (!_justamcp_is_shader_path(path)) {
		return MCP_INVALID_PARAMS("Shader path must end with .gdshader or .gdshaderinc");
	}

	if (!FileAccess::exists(path)) {
		return MCP_ERROR(-32000, "Shader not found: " + path);
	}

	String content;
	int64_t size = 0;
	Dictionary limit_err;
	if (!justamcp_read_utf8_within_limit(path, JUSTAMCP_MAX_SYNC_READ_BYTES, content, size, limit_err)) {
		if (limit_err.has("max_bytes")) {
			return MCP_ERROR(int(limit_err.get("error_code", -32602)), String(limit_err.get("error", "")));
		}
		return MCP_ERROR(-32000, "Cannot read shader: " + path);
	}

	Dictionary res;
	res["path"] = path;
	res["content"] = content;
	res["size"] = size;
	return MCP_SUCCESS(res);
}

Dictionary JustAMCPShaderTools::edit_shader(const Dictionary &p_params) {
	if (!p_params.has("path")) {
		return MCP_INVALID_PARAMS("Missing path");
	}
	String path = p_params["path"];
	if (!_justamcp_is_shader_path(path)) {
		return MCP_INVALID_PARAMS("Shader path must end with .gdshader or .gdshaderinc");
	}

	if (!FileAccess::exists(path)) {
		return MCP_ERROR(-32000, "Shader not found: " + path);
	}

	int changes_made = 0;
	const bool validate_before_write = !bool(p_params.get("skip_validation", false));
	const bool is_inc = path.get_extension().to_lower() == "gdshaderinc";

	if (p_params.has("content")) {
		const String content = p_params["content"];
		if (content.is_empty()) {
			return MCP_INVALID_PARAMS("content must be non-empty when replacing shader source");
		}
		if (validate_before_write) {
			String err_text;
			int err_line = -1;
			if (!validate_shader_code(content, is_inc, err_text, err_line)) {
				Dictionary err = MCP_ERROR(-32602, vformat("validation: Shader compilation failed at line %d: %s", err_line, err_text));
				err["error_line"] = err_line;
				err["compiler_error"] = err_text;
				err["written"] = false;
				return err;
			}
		}
		Ref<FileAccess> file = FileAccess::open(path, FileAccess::WRITE);
		if (file.is_null()) {
			return MCP_ERROR(-32000, "Cannot write shader: " + path);
		}
		file->store_string(content);
		file->close();
		changes_made = 1;
	} else if (p_params.has("replacements") && p_params["replacements"].get_type() == Variant::ARRAY) {
		String content;
		int64_t size = 0;
		Dictionary limit_err;
		if (!justamcp_read_utf8_within_limit(path, JUSTAMCP_MAX_SYNC_READ_BYTES, content, size, limit_err)) {
			if (limit_err.has("max_bytes")) {
				return MCP_ERROR(int(limit_err.get("error_code", -32602)), String(limit_err.get("error", "")));
			}
			return MCP_ERROR(-32000, "Cannot read shader: " + path);
		}

		Array replacements = p_params["replacements"];
		for (int i = 0; i < replacements.size(); i++) {
			if (replacements[i].get_type() == Variant::DICTIONARY) {
				Dictionary rep = replacements[i];
				String search = rep.get("search", "");
				String replace = rep.get("replace", "");
				if (!search.is_empty() && content.contains(search)) {
					content = content.replace(search, replace);
					changes_made++;
				}
			}
		}

		if (changes_made > 0 && validate_before_write) {
			String err_text;
			int err_line = -1;
			if (!validate_shader_code(content, is_inc, err_text, err_line)) {
				Dictionary err = MCP_ERROR(-32602, vformat("validation: Shader compilation failed at line %d: %s", err_line, err_text));
				err["error_line"] = err_line;
				err["compiler_error"] = err_text;
				err["written"] = false;
				return err;
			}
		}

		if (changes_made > 0) {
			Ref<FileAccess> file = FileAccess::open(path, FileAccess::WRITE);
			if (file.is_valid()) {
				file->store_string(content);
				file->close();
			}
		}
	}

	if (changes_made > 0) {
		JustAMCPEditorFilesystem::refresh_path(path);
		if (ResourceLoader::exists(path)) {
			Ref<Shader> shader = ResourceLoader::load(path);
			if (shader.is_valid()) {
				shader->reload_from_file();
			}
		}
	}

	Dictionary res;
	res["path"] = path;
	res["changes_made"] = changes_made;
	return MCP_SUCCESS(res);
}

Dictionary JustAMCPShaderTools::assign_shader_material(const Dictionary &p_params) {
	if (!p_params.has("node_path")) {
		return MCP_INVALID_PARAMS("Missing node_path");
	}
	if (!p_params.has("shader_path")) {
		return MCP_INVALID_PARAMS("Missing shader_path");
	}

	String node_path = p_params["node_path"];
	String shader_path = p_params["shader_path"];

	Node *node = _find_node_by_path(node_path);
	if (!node) {
		return MCP_ERROR(-32000, "Node not found");
	}

	if (!ResourceLoader::exists(shader_path)) {
		return MCP_ERROR(-32000, "Shader not found: " + shader_path);
	}
	Ref<Shader> shader = ResourceLoader::load(shader_path);
	if (shader.is_null()) {
		return MCP_ERROR(-32000, "Failed to load shader");
	}

	Ref<ShaderMaterial> material;
	material.instantiate();
	material->set_shader(shader);

	CanvasItem *ci = Object::cast_to<CanvasItem>(node);
	MeshInstance3D *mi = Object::cast_to<MeshInstance3D>(node);

	if (ci) {
		ci->set_material(material);
	} else if (mi) {
		mi->set_material_override(material);
	} else {
		bool valid = false;
		node->set("material", material, &valid);
		if (!valid) {
			return MCP_INVALID_PARAMS("Node does not support materials");
		}
	}

	Dictionary res;
	res["node_path"] = node_path;
	res["shader_path"] = shader_path;
	res["assigned"] = true;
	return MCP_SUCCESS(res);
}

Dictionary JustAMCPShaderTools::set_shader_param(const Dictionary &p_params) {
	if (!p_params.has("node_path")) {
		return MCP_INVALID_PARAMS("Missing node_path");
	}
	if (!p_params.has("param")) {
		return MCP_INVALID_PARAMS("Missing param");
	}

	String node_path = p_params["node_path"];
	String param_name = p_params["param"];

	Node *node = _find_node_by_path(node_path);
	if (!node) {
		return MCP_ERROR(-32000, "Node not found");
	}

	Ref<ShaderMaterial> material;
	CanvasItem *ci = Object::cast_to<CanvasItem>(node);
	MeshInstance3D *mi = Object::cast_to<MeshInstance3D>(node);

	if (ci) {
		material = ci->get_material();
	} else if (mi) {
		material = mi->get_material_override();
	}

	if (material.is_null()) {
		return MCP_ERROR(-32000, "Node has no ShaderMaterial");
	}

	Variant value = p_params.get("value", Variant());
	if (value.get_type() == Variant::STRING) {
		String s = value;
		Ref<Expression> expr;
		expr.instantiate();
		if (expr->parse(s) == OK) {
			Variant parsed = expr->execute(Array(), nullptr, false, true);
			if (parsed.get_type() != Variant::NIL && !expr->has_execute_failed()) {
				value = parsed;
			}
		}
	}

	material->set_shader_parameter(param_name, value);

	Dictionary res;
	res["node_path"] = node_path;
	res["param"] = param_name;
	res["value"] = String(value);
	return MCP_SUCCESS(res);
}

Dictionary JustAMCPShaderTools::get_shader_params(const Dictionary &p_params) {
	if (!p_params.has("node_path")) {
		return MCP_INVALID_PARAMS("Missing node_path");
	}
	String node_path = p_params["node_path"];

	Node *node = _find_node_by_path(node_path);
	if (!node) {
		return MCP_ERROR(-32000, "Node not found");
	}

	Ref<ShaderMaterial> material;
	CanvasItem *ci = Object::cast_to<CanvasItem>(node);
	MeshInstance3D *mi = Object::cast_to<MeshInstance3D>(node);

	if (ci) {
		material = ci->get_material();
	} else if (mi) {
		material = mi->get_material_override();
	}

	if (material.is_null()) {
		return MCP_ERROR(-32000, "Node has no ShaderMaterial");
	}

	Dictionary shader_params;
	List<PropertyInfo> plist;
	material->get_property_list(&plist);
	for (const PropertyInfo &prop : plist) {
		if (prop.name.begins_with("shader_parameter/")) {
			String key = prop.name.substr(17);
			shader_params[key] = material->get(prop.name);
		}
	}

	Dictionary res;
	res["node_path"] = node_path;
	res["params"] = shader_params;
	return MCP_SUCCESS(res);
}

static RenderingServer::ShaderMode _shader_mode_from_string(const String &p_type) {
	const String t = p_type.to_lower().strip_edges();
	if (t == "canvas_item") {
		return RenderingServer::SHADER_CANVAS_ITEM;
	}
	if (t == "particles") {
		return RenderingServer::SHADER_PARTICLES;
	}
	if (t == "sky") {
		return RenderingServer::SHADER_SKY;
	}
	if (t == "fog") {
		return RenderingServer::SHADER_FOG;
	}
	return RenderingServer::SHADER_SPATIAL;
}

static VisualShader::Type _visual_shader_type_from_string(const String &p_type) {
	const String t = p_type.to_lower().strip_edges();
	if (t == "vertex") {
		return VisualShader::TYPE_VERTEX;
	}
	if (t == "light") {
		return VisualShader::TYPE_LIGHT;
	}
	if (t == "start") {
		return VisualShader::TYPE_START;
	}
	if (t == "process") {
		return VisualShader::TYPE_PROCESS;
	}
	if (t == "collide") {
		return VisualShader::TYPE_COLLIDE;
	}
	if (t == "start_custom") {
		return VisualShader::TYPE_START_CUSTOM;
	}
	if (t == "process_custom") {
		return VisualShader::TYPE_PROCESS_CUSTOM;
	}
	if (t == "sky") {
		return VisualShader::TYPE_SKY;
	}
	if (t == "fog") {
		return VisualShader::TYPE_FOG;
	}
	return VisualShader::TYPE_FRAGMENT;
}

bool JustAMCPShaderTools::validate_shader_code(const String &p_code, bool p_is_include, String &r_error_text, int &r_error_line) {
	r_error_text = "";
	r_error_line = -1;
	if (p_code.strip_edges().is_empty()) {
		r_error_text = "Shader code is empty.";
		r_error_line = 1;
		return false;
	}
	if (!ShaderTypes::get_singleton() || !RenderingServer::get_singleton()) {
		// In minimal headless unit tests where RenderingServer/ShaderTypes is not initialized,
		// perform basic structural validation on shader_type declaration and brace balance.
		if (!p_is_include && ShaderLanguage::get_shader_type(p_code).is_empty()) {
			r_error_text = "Missing or invalid shader_type declaration.";
			r_error_line = 1;
			return false;
		}
		int depth = 0;
		for (int i = 0; i < p_code.length(); i++) {
			if (p_code[i] == '{') {
				depth++;
			} else if (p_code[i] == '}') {
				depth--;
				if (depth < 0) {
					r_error_text = "Unmatched closing brace '}'.";
					r_error_line = 1;
					return false;
				}
			}
		}
		if (depth != 0) {
			r_error_text = "Unclosed brace '{'.";
			r_error_line = 1;
			return false;
		}
		return true;
	}

	String preprocessed = p_code;
	ShaderPreprocessor preprocessor;
	String pp_error;
	List<ShaderPreprocessor::FilePosition> pp_positions;
	Error pp_err = preprocessor.preprocess(p_code, "", preprocessed, &pp_error, &pp_positions);
	if (pp_err != OK) {
		r_error_text = pp_error.is_empty() ? "Shader preprocessor error." : pp_error;
		r_error_line = pp_positions.is_empty() ? 1 : pp_positions.back()->get().line;
		return false;
	}

	const String shader_type = ShaderLanguage::get_shader_type(preprocessed);
	if (!p_is_include && shader_type.is_empty()) {
		r_error_text = "Missing or invalid shader_type declaration.";
		r_error_line = 1;
		return false;
	}
	const RenderingServer::ShaderMode mode = _shader_mode_from_string(shader_type);

	ShaderLanguage parser;
	ShaderLanguage::ShaderCompileInfo info;
	info.functions = ShaderTypes::get_singleton()->get_functions(mode);
	info.render_modes = ShaderTypes::get_singleton()->get_modes(mode);
	info.shader_types = ShaderTypes::get_singleton()->get_types();
	info.is_include = p_is_include;

	Error err = parser.compile(preprocessed, info);
	if (err != OK) {
		r_error_text = parser.get_error_text();
		r_error_line = parser.get_error_line();
		return false;
	}
	return true;
}

Dictionary JustAMCPShaderTools::validate_shader(const Dictionary &p_params) {
	String code = String(p_params.get("code", ""));
	bool is_include = bool(p_params.get("is_include", false));
	const String path = String(p_params.get("path", ""));
	if (code.is_empty() && !path.is_empty()) {
		if (!FileAccess::exists(path)) {
			return MCP_ERROR(-32000, "validation: Shader file not found: " + path);
		}
		int64_t size = 0;
		Dictionary limit_err;
		if (!justamcp_read_utf8_within_limit(path, JUSTAMCP_MAX_SYNC_READ_BYTES, code, size, limit_err)) {
			return MCP_ERROR(-32000, "Cannot read shader file: " + path);
		}
		if (path.get_extension().to_lower() == "gdshaderinc") {
			is_include = true;
		}
	}
	if (code.is_empty()) {
		return MCP_INVALID_PARAMS("validation: Either 'code' or 'path' is required.");
	}
	String err_text;
	int err_line = -1;
	const bool ok = validate_shader_code(code, is_include, err_text, err_line);
	Dictionary res;
	res["ok"] = ok;
	res["valid"] = ok;
	res["shader_type"] = ShaderLanguage::get_shader_type(code);
	if (!path.is_empty()) {
		res["path"] = path;
	}
	if (!ok) {
		res["error"] = vformat("validation: Shader compilation failed at line %d: %s", err_line, err_text);
		res["error_line"] = err_line;
		res["compiler_error"] = err_text;
	}
	return res;
}

Dictionary JustAMCPShaderTools::visual_shader_edit(const Dictionary &p_params) {
	const String path = String(p_params.get("path", ""));
	if (path.is_empty() || (!path.ends_with(".tres") && !path.ends_with(".res"))) {
		return MCP_INVALID_PARAMS("validation: VisualShader path must end with .tres or .res.");
	}
	Array ops = p_params.get("operations", Array());
	if (ops.is_empty()) {
		return MCP_INVALID_PARAMS("validation: operations array must be non-empty.");
	}

	Ref<VisualShader> working;
	if (ResourceLoader::exists(path)) {
		Ref<Resource> loaded = ResourceLoader::load(path, "VisualShader", ResourceFormatLoader::CACHE_MODE_IGNORE);
		Ref<VisualShader> existing = loaded;
		if (existing.is_null()) {
			return MCP_ERROR(-32000, "validation: Resource at path is not a VisualShader: " + path);
		}
		working = existing->duplicate(true);
	} else if (bool(p_params.get("create_if_missing", true))) {
		working.instantiate();
		if (p_params.has("mode")) {
			working->set_mode(Shader::Mode(_shader_mode_from_string(String(p_params["mode"]))));
		}
	} else {
		return MCP_ERROR(-32000, "validation: VisualShader not found: " + path);
	}

	int applied = 0;
	for (int i = 0; i < ops.size(); i++) {
		if (ops[i].get_type() != Variant::DICTIONARY) {
			return MCP_INVALID_PARAMS(vformat("validation: operation %d is not a Dictionary.", i));
		}
		const Dictionary op = ops[i];
		const String kind = String(op.get("op", op.get("type", ""))).to_lower();
		const VisualShader::Type graph_type = _visual_shader_type_from_string(String(op.get("shader_func", op.get("graph", "fragment"))));

		if (kind == "set_mode") {
			working->set_mode(Shader::Mode(_shader_mode_from_string(String(op.get("mode", "spatial")))));
			applied++;
		} else if (kind == "add_node") {
			const String cls = String(op.get("class", op.get("node_class", "")));
			if (cls.is_empty() || !ClassDB::is_parent_class(cls, "VisualShaderNode")) {
				return MCP_INVALID_PARAMS(vformat("validation: Invalid VisualShaderNode class '%s' at op %d.", cls, i));
			}
			Object *obj = ClassDB::instantiate(cls);
			Ref<VisualShaderNode> vs_node = Object::cast_to<VisualShaderNode>(obj);
			if (vs_node.is_null()) {
				return MCP_ERROR(-32000, vformat("validation: Failed to instantiate VisualShaderNode '%s'.", cls));
			}
			const int id = op.has("id") ? int(op["id"]) : working->get_valid_node_id(graph_type);
			const Vector2 pos(float(op.get("x", 0.0)), float(op.get("y", 0.0)));
			if (op.has("properties") && op["properties"].get_type() == Variant::DICTIONARY) {
				const Dictionary props = op["properties"];
				Array keys = props.keys();
				for (int k = 0; k < keys.size(); k++) {
					vs_node->set(StringName(keys[k]), props[keys[k]]);
				}
			}
			working->add_node(graph_type, vs_node, pos, id);
			applied++;
		} else if (kind == "remove_node") {
			const int id = int(op.get("id", -1));
			if (working->get_node(graph_type, id).is_null()) {
				return MCP_INVALID_PARAMS(vformat("validation: VisualShader node id %d not found at op %d.", id, i));
			}
			working->remove_node(graph_type, id);
			applied++;
		} else if (kind == "connect") {
			const int from_node = int(op.get("from_node", -1));
			const int from_port = int(op.get("from_port", 0));
			const int to_node = int(op.get("to_node", VisualShader::NODE_ID_OUTPUT));
			const int to_port = int(op.get("to_port", 0));
			Error cerr = working->connect_nodes(graph_type, from_node, from_port, to_node, to_port);
			if (cerr != OK) {
				return MCP_ERROR(-32602, vformat("validation: Failed to connect %d:%d -> %d:%d at op %d (err %d).", from_node, from_port, to_node, to_port, i, int(cerr)));
			}
			applied++;
		} else if (kind == "disconnect") {
			const int from_node = int(op.get("from_node", -1));
			const int from_port = int(op.get("from_port", 0));
			const int to_node = int(op.get("to_node", VisualShader::NODE_ID_OUTPUT));
			const int to_port = int(op.get("to_port", 0));
			working->disconnect_nodes(graph_type, from_node, from_port, to_node, to_port);
			applied++;
		} else if (kind == "set_node_property") {
			const int id = int(op.get("id", -1));
			Ref<VisualShaderNode> vs_node = working->get_node(graph_type, id);
			if (vs_node.is_null()) {
				return MCP_INVALID_PARAMS(vformat("validation: VisualShader node id %d not found at op %d.", id, i));
			}
			vs_node->set(StringName(op.get("property", "")), op.get("value", Variant()));
			applied++;
		} else {
			return MCP_INVALID_PARAMS(vformat("validation: Unsupported VisualShader operation '%s' at op %d.", kind, i));
		}
	}

	const String generated_code = working->get_code();
	String err_text;
	int err_line = -1;
	if (!validate_shader_code(generated_code, false, err_text, err_line)) {
		Dictionary err = MCP_ERROR(-32602, vformat("validation: Generated VisualShader failed compilation at line %d: %s", err_line, err_text));
		err["error_line"] = err_line;
		err["compiler_error"] = err_text;
		err["written"] = false;
		return err;
	}

	String dir_path = path.get_base_dir();
	Ref<DirAccess> da = DirAccess::create(DirAccess::ACCESS_RESOURCES);
	if (da.is_valid() && !da->dir_exists(dir_path)) {
		da->make_dir_recursive(dir_path);
	}
	Error save_err = ResourceSaver::save(working, path);
	if (save_err != OK) {
		return MCP_ERROR(-32000, vformat("Failed to save VisualShader to %s (err %d).", path, int(save_err)));
	}
	JustAMCPEditorFilesystem::refresh_path(path);

	Dictionary res;
	res["path"] = path;
	res["applied_operations"] = applied;
	res["validated"] = true;
	res["written"] = true;
	return MCP_SUCCESS(res);
}

#endif
