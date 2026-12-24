/**************************************************************************/
/*  justamcp_batch_validator.cpp                                          */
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

#include "justamcp_batch_validator.h"

#include "justamcp_readonly_tools.h"

#include "core/io/file_access.h"
#include "core/templates/hash_map.h"
#include "core/templates/hash_set.h"
#include "scene/main/node.h"

static String _strip_prefix(const String &p_name) {
	if (p_name.begins_with("blazium_")) {
		return p_name.substr(8);
	}
	return p_name;
}

static String _normalize_node_path(const String &p_path, Node *p_root) {
	String path = p_path.strip_edges();
	if (path.is_empty() || path == "." || path == "/") {
		return ".";
	}
	if (path.begins_with("./")) {
		path = path.substr(2);
	}
	if (p_root) {
		const String root_name = String(p_root->get_name());
		if (path == root_name) {
			return ".";
		}
		if (path.begins_with(root_name + "/")) {
			path = path.substr(root_name.length() + 1);
		}
	}
	while (path.ends_with("/") && path.length() > 1) {
		path = path.substr(0, path.length() - 1);
	}
	return path.is_empty() ? String(".") : path;
}

static String _join_child_path(const String &p_parent, const String &p_child) {
	if (p_parent.is_empty() || p_parent == ".") {
		return p_child;
	}
	return p_parent + "/" + p_child;
}

JustAMCPBatchCapability JustAMCPBatchValidator::get_tool_capability(const String &p_tool_name) {
	const String name = _strip_prefix(p_tool_name);
	if (name.is_empty() ||
			name == "batch_execute" ||
			name == "execute_tool" ||
			name == "runtime_quit" ||
			name == "editor_quit" ||
			name == "editor_reload_project") {
		return JUSTAMCP_BATCH_CAP_DISALLOWED;
	}
	if (JustAMCPReadonlyTools::is_readonly_tool(name)) {
		return JUSTAMCP_BATCH_CAP_READ_ONLY;
	}
	if (name.begins_with("debug_") ||
			name.begins_with("editor_play") ||
			name.begins_with("editor_run") ||
			name.begins_with("editor_stop") ||
			name.begins_with("export_") ||
			name.begins_with("create_script") ||
			name.begins_with("edit_script") ||
			name.begins_with("delete_script") ||
			name.begins_with("create_shader") ||
			name.begins_with("edit_shader") ||
			name.begins_with("file_") ||
			name.begins_with("write_") ||
			name.begins_with("delete_file") ||
			name.begins_with("save_") ||
			name.begins_with("project_") ||
			name.begins_with("editor_set_settings")) {
		return JUSTAMCP_BATCH_CAP_NONE;
	}
	return JUSTAMCP_BATCH_CAP_UNDO;
}

String JustAMCPBatchValidator::capability_to_string(JustAMCPBatchCapability p_cap) {
	switch (p_cap) {
		case JUSTAMCP_BATCH_CAP_UNDO:
			return "undo";
		case JUSTAMCP_BATCH_CAP_READ_ONLY:
			return "read_only";
		case JUSTAMCP_BATCH_CAP_NONE:
			return "none";
		case JUSTAMCP_BATCH_CAP_DISALLOWED:
			return "disallowed";
	}
	return "none";
}

struct JustAMCPVirtualSceneModel {
	Node *scene_root = nullptr;
	HashSet<String> will_exist;
	HashSet<String> will_not_exist;
	HashMap<String, String> created_types;
	HashSet<String> script_changed;
	HashSet<String> opaque_subtrees;
	HashSet<String> created_files;
	HashSet<String> deleted_files;

	bool is_under_opaque(const String &p_norm_path) const {
		for (const String &opaque : opaque_subtrees) {
			if (p_norm_path == opaque || p_norm_path.begins_with(opaque + "/")) {
				return true;
			}
		}
		return false;
	}

	bool node_exists(const String &p_norm_path) const {
		if (p_norm_path == ".") {
			return scene_root != nullptr || will_exist.has(".");
		}
		if (will_not_exist.has(p_norm_path)) {
			return false;
		}
		if (will_exist.has(p_norm_path)) {
			return true;
		}
		if (is_under_opaque(p_norm_path)) {
			return true;
		}
		if (!scene_root) {
			return false;
		}
		return scene_root->get_node_or_null(NodePath(p_norm_path)) != nullptr;
	}

	void mark_created(const String &p_norm_path, const String &p_type, bool p_opaque) {
		will_not_exist.erase(p_norm_path);
		will_exist.insert(p_norm_path);
		if (!p_type.is_empty()) {
			created_types[p_norm_path] = p_type;
		}
		if (p_opaque) {
			opaque_subtrees.insert(p_norm_path);
		}
	}

	void mark_deleted(const String &p_norm_path) {
		will_exist.erase(p_norm_path);
		created_types.erase(p_norm_path);
		will_not_exist.insert(p_norm_path);
	}

	bool file_exists(const String &p_path) const {
		if (deleted_files.has(p_path)) {
			return false;
		}
		if (created_files.has(p_path)) {
			return true;
		}
		return FileAccess::exists(p_path);
	}
};

Dictionary JustAMCPBatchValidator::prevalidate_steps(const Array &p_steps, Node *p_scene_root, bool p_strict, bool p_rollback_on_failure) {
	JustAMCPVirtualSceneModel model;
	model.scene_root = p_scene_root;

	Array errors;
	Array warnings;
	Array capabilities;
	int undo_writes = 0;
	int non_undo_writes = 0;
	int read_ops = 0;

	for (int i = 0; i < p_steps.size(); i++) {
		if (p_steps[i].get_type() != Variant::DICTIONARY) {
			Dictionary e;
			e["step"] = i;
			e["error"] = "validation: Step is not a Dictionary.";
			errors.push_back(e);
			continue;
		}
		const Dictionary step = p_steps[i];
		const String raw_tool = String(step.get("tool_name", step.get("tool", "")));
		const String tool = _strip_prefix(raw_tool);
		const Dictionary args = step.get("arguments", step.get("args", Dictionary()));

		const JustAMCPBatchCapability cap = get_tool_capability(tool);
		Dictionary cap_info;
		cap_info["step"] = i;
		cap_info["tool"] = tool;
		cap_info["capability"] = capability_to_string(cap);
		capabilities.push_back(cap_info);

		if (cap == JUSTAMCP_BATCH_CAP_DISALLOWED) {
			Dictionary e;
			e["step"] = i;
			e["tool"] = tool;
			e["error"] = vformat("validation: Tool '%s' is disallowed inside batch_execute.", raw_tool);
			errors.push_back(e);
			continue;
		}
		if (cap == JUSTAMCP_BATCH_CAP_READ_ONLY) {
			read_ops++;
		} else if (cap == JUSTAMCP_BATCH_CAP_UNDO) {
			undo_writes++;
		} else {
			non_undo_writes++;
			if (p_rollback_on_failure) {
				Dictionary w;
				w["step"] = i;
				w["tool"] = tool;
				w["warning"] = vformat("Tool '%s' does not participate in scene UndoRedo; rollback_on_failure will only yield partial rollback.", tool);
				if (p_strict) {
					w["error"] = "validation: " + String(w["warning"]);
					errors.push_back(w);
				} else {
					warnings.push_back(w);
				}
			}
		}

		// Simulate scene graph and file mutations in the virtual model.
		if (tool == "add_node" || tool == "create_node") {
			const String parent = _normalize_node_path(String(args.get("parent_path", args.get("parent", "."))), p_scene_root);
			const String name = String(args.get("name", args.get("node_name", "")));
			const String type = String(args.get("type", args.get("node_type", "Node")));
			if (name.is_empty()) {
				Dictionary e;
				e["step"] = i;
				e["tool"] = tool;
				e["error"] = "validation: add_node requires a non-empty name.";
				errors.push_back(e);
				continue;
			}
			if (p_scene_root && !model.node_exists(parent)) {
				Dictionary e;
				e["step"] = i;
				e["tool"] = tool;
				e["error"] = vformat("validation: Parent node '%s' does not exist at step %d.", parent, i);
				errors.push_back(e);
				continue;
			}
			const String target = _join_child_path(parent, name);
			model.mark_created(target, type, false);
		} else if (tool == "instantiate_scene") {
			const String parent = _normalize_node_path(String(args.get("parent_path", args.get("parent", "."))), p_scene_root);
			const String name = String(args.get("name", args.get("node_name", "")));
			if (p_scene_root && !model.node_exists(parent)) {
				Dictionary e;
				e["step"] = i;
				e["tool"] = tool;
				e["error"] = vformat("validation: Parent node '%s' does not exist for instantiate_scene at step %d.", parent, i);
				errors.push_back(e);
				continue;
			}
			if (!name.is_empty()) {
				model.mark_created(_join_child_path(parent, name), "Node", true);
			}
		} else if (tool == "delete_node" || tool == "remove_node") {
			const String target = _normalize_node_path(String(args.get("node_path", args.get("path", ""))), p_scene_root);
			if (target == ".") {
				Dictionary e;
				e["step"] = i;
				e["tool"] = tool;
				e["error"] = "validation: Cannot delete the scene root node.";
				errors.push_back(e);
				continue;
			}
			if (p_scene_root && !model.node_exists(target)) {
				Dictionary e;
				e["step"] = i;
				e["tool"] = tool;
				e["error"] = vformat("validation: Node '%s' does not exist at step %d.", target, i);
				errors.push_back(e);
				continue;
			}
			model.mark_deleted(target);
		} else if (tool == "rename_node") {
			const String target = _normalize_node_path(String(args.get("node_path", args.get("path", ""))), p_scene_root);
			const String new_name = String(args.get("new_name", args.get("name", "")));
			if (p_scene_root && !model.node_exists(target)) {
				Dictionary e;
				e["step"] = i;
				e["tool"] = tool;
				e["error"] = vformat("validation: Node '%s' does not exist at step %d.", target, i);
				errors.push_back(e);
				continue;
			}
			if (!new_name.is_empty() && target != ".") {
				const int slash = target.rfind("/");
				const String parent = slash >= 0 ? target.substr(0, slash) : ".";
				model.mark_deleted(target);
				model.mark_created(_join_child_path(parent, new_name), "", false);
			}
		} else if (tool == "set_node_property" || tool == "attach_script") {
			const String target = _normalize_node_path(String(args.get("node_path", args.get("path", ""))), p_scene_root);
			if (p_scene_root && !target.is_empty() && !model.node_exists(target)) {
				Dictionary e;
				e["step"] = i;
				e["tool"] = tool;
				e["error"] = vformat("validation: Target node '%s' does not exist at step %d.", target, i);
				errors.push_back(e);
				continue;
			}
			if (tool == "attach_script") {
				model.script_changed.insert(target);
			}
		} else if (tool == "create_script" || tool == "create_shader" || tool == "file_send") {
			const String path = String(args.get("path", ""));
			if (!path.is_empty()) {
				model.deleted_files.erase(path);
				model.created_files.insert(path);
			}
		} else if (tool == "delete_file" || tool == "delete_script") {
			const String path = String(args.get("path", ""));
			if (!path.is_empty()) {
				if (p_strict && !model.file_exists(path)) {
					Dictionary e;
					e["step"] = i;
					e["tool"] = tool;
					e["error"] = vformat("validation: File '%s' does not exist to delete at step %d.", path, i);
					errors.push_back(e);
				} else {
					model.created_files.erase(path);
					model.deleted_files.insert(path);
				}
			}
		}
	}

	String expected_rollback = "none";
	if (p_rollback_on_failure) {
		if (undo_writes > 0 && non_undo_writes == 0) {
			expected_rollback = "full";
		} else if (undo_writes > 0 && non_undo_writes > 0) {
			expected_rollback = "partial";
		}
	}

	Dictionary report;
	report["ok"] = errors.is_empty();
	report["valid"] = errors.is_empty();
	report["steps_checked"] = p_steps.size();
	report["errors"] = errors;
	report["warnings"] = warnings;
	report["capabilities"] = capabilities;
	report["undo_writes"] = undo_writes;
	report["non_undo_writes"] = non_undo_writes;
	report["read_ops"] = read_ops;
	report["rollback_scope"] = expected_rollback;
	return report;
}

#endif
