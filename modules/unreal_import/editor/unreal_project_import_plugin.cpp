/**************************************************************************/
/*  unreal_project_import_plugin.cpp                                      */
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
/* Unreal and Unreal Engine are trademarks or registered trademarks       */
/* of Epic Games, Inc. Blazium is not affiliated with, sponsored by,      */
/* or endorsed by Epic Games, Inc.                                        */
/**************************************************************************/

#include "unreal_project_import_plugin.h"

#include "unreal_convert.h"

#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/zip_io.h"

namespace {

String _uproject_file(const String &p_dir) {
	Ref<DirAccess> dir = DirAccess::open(p_dir);
	if (dir.is_null()) {
		return String();
	}
	dir->list_dir_begin();
	for (String name = dir->get_next(); !name.is_empty(); name = dir->get_next()) {
		if (!dir->current_is_dir() && name.get_extension().to_lower() == "uproject") {
			dir->list_dir_end();
			return p_dir.path_join(name);
		}
	}
	dir->list_dir_end();
	return String();
}

bool _is_unreal_root(const String &p_dir) {
	return !_uproject_file(p_dir).is_empty();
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
		if (_is_unreal_root(child)) {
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
		if (_is_unreal_root(current)) {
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

bool _zip_has_unreal(const String &p_zip) {
	Ref<FileAccess> io_fa;
	zlib_filefunc_def io = zipio_create_io(&io_fa);
	unzFile pkg = unzOpen2(p_zip.utf8().get_data(), &io);
	if (!pkg) {
		return false;
	}
	bool found = false;
	int ret = unzGoToFirstFile(pkg);
	while (ret == UNZ_OK) {
		unz_file_info info;
		char fname[16384];
		ret = unzGetCurrentFileInfo(pkg, &info, fname, 16384, nullptr, 0, nullptr, 0);
		if (ret != UNZ_OK) {
			break;
		}
		String name = String::utf8(fname).replace("\\", "/");
		if (!name.begins_with("__MACOSX") && name.get_file().get_extension().to_lower() == "uproject") {
			found = true;
			break;
		}
		ret = unzGoToNextFile(pkg);
	}
	unzClose(pkg);
	return found;
}

String _quoted_after(const String &p_text, const String &p_key) {
	int idx = p_text.find(p_key);
	if (idx < 0) {
		return String();
	}
	int quote = p_text.find("\"", idx + p_key.length());
	if (quote < 0) {
		return String();
	}
	int end = p_text.find("\"", quote + 1);
	if (end < 0) {
		return String();
	}
	return p_text.substr(quote + 1, end - quote - 1);
}

String _read_title(const String &p_path) {
	if (p_path.get_extension().to_lower() == "zip") {
		return p_path.get_file().get_basename();
	}
	String root = _find_root(p_path);
	if (root.is_empty()) {
		return p_path.get_file().get_basename();
	}
	String project = _uproject_file(root);
	if (project.is_empty()) {
		return root.get_file();
	}
	return project.get_file().get_basename();
}

String _read_engine(const String &p_path) {
	if (p_path.get_extension().to_lower() == "zip") {
		return String();
	}
	String root = _find_root(p_path);
	if (root.is_empty()) {
		return String();
	}
	String project = _uproject_file(root);
	if (project.is_empty() || !FileAccess::exists(project)) {
		return String();
	}
	return _quoted_after(FileAccess::get_file_as_string(project), "EngineAssociation");
}

} // namespace

String UnrealProjectImportPlugin::get_id() const {
	return "unreal";
}

String UnrealProjectImportPlugin::get_file_filter() const {
	return "*.zip, *.uproject";
}

String UnrealProjectImportPlugin::get_file_filter_description() const {
	return TTR("Unreal Project");
}

bool UnrealProjectImportPlugin::recognizes_path(const String &p_path) const {
	String path = p_path.strip_edges();
	if (path.is_empty()) {
		return false;
	}
	if (path.get_extension().to_lower() == "zip" && FileAccess::exists(path)) {
		return _zip_has_unreal(path);
	}
	return !_find_root(path).is_empty();
}

bool UnrealProjectImportPlugin::selects_directory(const String &p_path) const {
	if (!DirAccess::dir_exists_absolute(p_path)) {
		return false;
	}
	if (_is_unreal_root(p_path)) {
		return true;
	}
	return !_unique_child_root(p_path).is_empty();
}

String UnrealProjectImportPlugin::get_suggested_directory_name(const String &p_path) const {
	String name = _read_title(p_path);
	if (name.is_empty()) {
		name = "unreal_project";
	}
	return name + "_blazium";
}

String UnrealProjectImportPlugin::get_import_message(const String &p_path) const {
	String engine = _read_engine(p_path);
	if (engine.is_empty()) {
		return vformat(TTR("Unreal project \"%s\" will be converted into a Blazium project."), _read_title(p_path));
	}
	return vformat(TTR("Unreal Engine %s project \"%s\" will be converted into a Blazium project."), engine, _read_title(p_path));
}

Error UnrealProjectImportPlugin::import_project(const String &p_source, const String &p_destination, String &r_error) {
	return convert_unreal_project(p_source, p_destination, r_error);
}
