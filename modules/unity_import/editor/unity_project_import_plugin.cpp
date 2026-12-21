/**************************************************************************/
/*  unity_project_import_plugin.cpp                                       */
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
/* Unity and the Unity logo are registered trademarks of Unity            */
/* Technologies or its subsidiaries. Blazium is not affiliated with,      */
/* sponsored by, or endorsed by Unity Technologies or its affiliates.     */
/**************************************************************************/

#include "unity_project_import_plugin.h"

#include "unity_convert.h"

#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/zip_io.h"

namespace {

bool _is_unity_root(const String &p_dir) {
	if (!DirAccess::dir_exists_absolute(p_dir.path_join("Assets"))) {
		return false;
	}
	if (!DirAccess::dir_exists_absolute(p_dir.path_join("ProjectSettings"))) {
		return false;
	}
	return FileAccess::exists(p_dir.path_join("ProjectSettings/ProjectVersion.txt")) ||
			FileAccess::exists(p_dir.path_join("ProjectSettings/ProjectSettings.asset"));
}

String _unique_child_root(const String &p_dir) {
	Ref<DirAccess> dir = DirAccess::open(p_dir);
	if (dir.is_null()) {
		return String();
	}
	String found;
	dir->list_dir_begin();
	for (String name = dir->get_next(); !name.is_empty(); name = dir->get_next()) {
		if (name.begins_with(".") || !dir->current_is_dir()) {
			continue;
		}
		String child = p_dir.path_join(name);
		if (_is_unity_root(child)) {
			if (!found.is_empty()) {
				dir->list_dir_end();
				return String();
			}
			found = child;
		}
	}
	dir->list_dir_end();
	return found;
}

String _find_root(const String &p_path) {
	String start = p_path;
	if (FileAccess::exists(p_path) && !DirAccess::dir_exists_absolute(p_path)) {
		start = p_path.get_base_dir();
	}
	String current = start;
	for (int i = 0; i < 8; i++) {
		if (_is_unity_root(current)) {
			return current;
		}
		String parent = current.get_base_dir();
		if (parent == current) {
			break;
		}
		current = parent;
	}
	if (DirAccess::dir_exists_absolute(start)) {
		return _unique_child_root(start);
	}
	return String();
}

bool _zip_has_unity(const String &p_zip) {
	Ref<FileAccess> io_fa;
	zlib_filefunc_def io = zipio_create_io(&io_fa);
	unzFile pkg = unzOpen2(p_zip.utf8().get_data(), &io);
	if (!pkg) {
		return false;
	}
	bool has_settings = false;
	bool has_assets = false;
	int ret = unzGoToFirstFile(pkg);
	while (ret == UNZ_OK && !(has_settings && has_assets)) {
		unz_file_info info;
		char fname[16384];
		ret = unzGetCurrentFileInfo(pkg, &info, fname, 16384, nullptr, 0, nullptr, 0);
		if (ret != UNZ_OK) {
			break;
		}
		String name = String::utf8(fname).replace("\\", "/");
		if (!name.begins_with("__MACOSX")) {
			String lower = name.to_lower();
			if (lower.ends_with("projectsettings/projectversion.txt") || lower.ends_with("projectsettings/projectsettings.asset")) {
				has_settings = true;
			}
			if (lower == "assets" || lower == "assets/" || lower.begins_with("assets/") || lower.contains("/assets/")) {
				has_assets = true;
			}
		}
		ret = unzGoToNextFile(pkg);
	}
	unzClose(pkg);
	return has_settings && has_assets;
}

String _setting_line(const String &p_path, const String &p_key) {
	if (!FileAccess::exists(p_path)) {
		return String();
	}
	Ref<FileAccess> file = FileAccess::open(p_path, FileAccess::READ);
	if (file.is_null()) {
		return String();
	}
	while (!file->eof_reached()) {
		String line = file->get_line();
		int idx = line.find(p_key);
		if (idx < 0) {
			continue;
		}
		String value = line.substr(idx + p_key.length()).strip_edges();
		if (value.begins_with("\"") && value.ends_with("\"") && value.length() >= 2) {
			value = value.substr(1, value.length() - 2);
		}
		if (!value.is_empty()) {
			return value;
		}
	}
	return String();
}

String _read_title(const String &p_path) {
	if (p_path.get_extension().to_lower() == "zip") {
		return p_path.get_file().get_basename();
	}
	String root = _find_root(p_path);
	if (root.is_empty()) {
		return p_path.get_file().get_basename();
	}
	String product = _setting_line(root.path_join("ProjectSettings/ProjectSettings.asset"), "productName:");
	if (!product.is_empty()) {
		return product;
	}
	return root.get_file();
}

String _read_version(const String &p_path) {
	if (p_path.get_extension().to_lower() == "zip") {
		return String();
	}
	String root = _find_root(p_path);
	if (root.is_empty()) {
		return String();
	}
	return _setting_line(root.path_join("ProjectSettings/ProjectVersion.txt"), "m_EditorVersion:");
}

} // namespace

String UnityProjectImportPlugin::get_id() const {
	return "unity";
}

String UnityProjectImportPlugin::get_file_filter() const {
	// Project folders are opened by selects_directory(). These globs cover a zip,
	// a scene, and the two project files Unity writes at the project root.
	return "*.zip, *.unity, ProjectVersion.txt, ProjectSettings.asset";
}

String UnityProjectImportPlugin::get_file_filter_description() const {
	return TTR("Unity Project");
}

bool UnityProjectImportPlugin::recognizes_path(const String &p_path) const {
	String path = p_path.strip_edges();
	if (path.is_empty()) {
		return false;
	}
	if (path.get_extension().to_lower() == "zip" && FileAccess::exists(path)) {
		return _zip_has_unity(path);
	}
	return !_find_root(path).is_empty();
}

bool UnityProjectImportPlugin::selects_directory(const String &p_path) const {
	if (!DirAccess::dir_exists_absolute(p_path)) {
		return false;
	}
	if (_is_unity_root(p_path)) {
		return true;
	}
	return !_unique_child_root(p_path).is_empty();
}

String UnityProjectImportPlugin::get_suggested_directory_name(const String &p_path) const {
	String name;
	if (p_path.get_extension().to_lower() == "zip") {
		name = p_path.get_file().get_basename();
	} else {
		String root = _find_root(p_path);
		name = root.is_empty() ? p_path.get_file().get_basename() : _read_title(root);
	}
	if (name.is_empty()) {
		name = "unity_project";
	}
	return name + "_blazium";
}

String UnityProjectImportPlugin::get_import_message(const String &p_path) const {
	String version = _read_version(p_path);
	if (version.is_empty()) {
		return vformat(TTR("Unity project \"%s\" will be converted into a Blazium project."), _read_title(p_path));
	}
	return vformat(TTR("Unity %s project \"%s\" will be converted into a Blazium project."), version, _read_title(p_path));
}

Error UnityProjectImportPlugin::import_project(const String &p_source, const String &p_destination, String &r_error) {
	return convert_unity_project(p_source, p_destination, r_error);
}
