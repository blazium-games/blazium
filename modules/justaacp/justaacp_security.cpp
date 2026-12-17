/**************************************************************************/
/*  justaacp_security.cpp                                                 */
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

#include "justaacp_security.h"

#include "core/io/dir_access.h"
#include "core/io/file_access.h"

String JustAACPSecurity::normalize_path(const String &p_path) {
	String p = p_path.strip_edges().replace("\\", "/");
	p = p.simplify_path();
	while (p.ends_with("/") && p.length() > 1 && !(p.length() == 3 && p[1] == ':')) {
		p = p.substr(0, p.length() - 1);
	}
	return p;
}

static bool _path_within_root(const String &p_root, const String &p_candidate) {
#ifdef WINDOWS_ENABLED
	const String root_cmp = p_root.to_lower();
	const String cand_cmp = p_candidate.to_lower();
#else
	const String root_cmp = p_root;
	const String cand_cmp = p_candidate;
#endif
	if (cand_cmp == root_cmp) {
		return true;
	}
	const String prefix = root_cmp.ends_with("/") ? root_cmp : (root_cmp + "/");
	return cand_cmp.begins_with(prefix);
}

bool JustAACPSecurity::resolve_workspace_path(const String &p_workspace_root, const String &p_requested_path, String &r_resolved_abs, String &r_error) {
	r_resolved_abs = "";
	r_error = "";
	if (p_workspace_root.is_empty()) {
		r_error = "not_ready: workspace root is empty.";
		return false;
	}
	if (p_requested_path.is_empty()) {
		r_error = "validation: path is empty.";
		return false;
	}
	if (p_requested_path.contains("\0")) {
		r_error = "denied: path contains NUL byte.";
		return false;
	}

	const String norm_root = normalize_path(p_workspace_root);
	String req = p_requested_path.strip_edges().replace("\\", "/");
	if (req.begins_with("res://")) {
		req = norm_root.path_join(req.substr(6));
	} else if (!req.is_absolute_path()) {
		req = norm_root.path_join(req);
	}

	const String norm_target = normalize_path(req);
	if (!_path_within_root(norm_root, norm_target)) {
		r_error = "denied: path escapes workspace root: " + p_requested_path;
		return false;
	}

	// Verify existing ancestor directories do not symlink outside workspace root.
	Ref<DirAccess> da = DirAccess::create(DirAccess::ACCESS_FILESYSTEM);
	if (da.is_valid()) {
		String probe = norm_target;
		while (!probe.is_empty() && probe != norm_root) {
			if (da->is_link(probe)) {
				const String link_target = da->read_link(probe);
				String resolved_link = link_target.is_absolute_path() ? normalize_path(link_target) : normalize_path(probe.get_base_dir().path_join(link_target));
				if (!_path_within_root(norm_root, resolved_link)) {
					r_error = "denied: symlink escapes workspace root: " + p_requested_path;
					return false;
				}
			}
			const String parent = probe.get_base_dir();
			if (parent == probe) {
				break;
			}
			probe = parent;
		}
	}

	r_resolved_abs = norm_target;
	return true;
}

bool JustAACPSecurity::is_high_risk_write_path(const String &p_relative_path) {
	const String rel = p_relative_path.strip_edges().replace("\\", "/").to_lower();
	if (rel == ".git/config" || rel.begins_with(".git/hooks/") || rel.contains("/.git/hooks/") || rel.ends_with("/.git/config")) {
		return true;
	}
	if (rel == ".mcp.json" || rel.ends_with("/.mcp.json")) {
		return true;
	}
	if (rel.begins_with(".cursor/") || rel.begins_with(".claude/") || rel.begins_with(".vscode/") || rel.begins_with(".github/workflows/")) {
		return true;
	}
	if (rel == "project.godot" || rel == "project.blazium" || rel == "export_presets.cfg") {
		return true;
	}
	return false;
}

bool JustAACPSecurity::is_dangerous_env_var(const String &p_name) {
	const String upper = p_name.strip_edges().to_upper();
	if (upper.begins_with("DYLD_") || upper.begins_with("LD_")) {
		return true;
	}
	static const char *k_blocked[] = {
		"NODE_OPTIONS",
		"PYTHONPATH",
		"PYTHONSTARTUP",
		"PYTHONHOME",
		"RUBYOPT",
		"PERL5OPT",
		"BASH_ENV",
		"ENV",
		"PROMPT_COMMAND",
		"IFS",
		"GIT_SSH_COMMAND",
		"GIT_EDITOR",
		"GIT_EXEC_PATH",
		"CLASSPATH",
		nullptr,
	};
	for (int i = 0; k_blocked[i] != nullptr; i++) {
		if (upper == k_blocked[i]) {
			return true;
		}
	}
	return false;
}

Dictionary JustAACPSecurity::filter_env(const Dictionary &p_env) {
	Dictionary safe;
	Array keys = p_env.keys();
	for (int i = 0; i < keys.size(); i++) {
		const String key = String(keys[i]);
		if (!is_dangerous_env_var(key)) {
			safe[key] = String(p_env[keys[i]]);
		}
	}
	return safe;
}

#endif
