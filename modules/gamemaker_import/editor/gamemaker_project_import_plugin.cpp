/**************************************************************************/
/*  gamemaker_project_import_plugin.cpp                                   */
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
/* GameMaker is the intellectual property of YoYo Games Ltd.              */
/* Blazium is not affiliated with, sponsored by, or endorsed by           */
/* YoYo Games Ltd.                                                        */
/**************************************************************************/

#include "gamemaker_project_import_plugin.h"

#include "gamemaker_convert.h"

#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/zip_io.h"

namespace {

bool _is_project_file(const String &p_name) {
	String lower = p_name.to_lower();
	if (lower.ends_with(".yyp")) {
		return true;
	}
	if (!lower.ends_with(".gmx")) {
		return false;
	}
	// Resource files sit beside the project and must not count as a project root.
	static const char *resources[] = {
		".sprite.gmx",
		".object.gmx",
		".room.gmx",
		".sound.gmx",
		".background.gmx",
		".path.gmx",
		".font.gmx",
		".timeline.gmx",
		".shader.gmx",
		".extension.gmx",
		".particle.gmx",
	};
	for (const char *suffix : resources) {
		if (lower.ends_with(suffix)) {
			return false;
		}
	}
	return true;
}

String _project_file(const String &p_dir) {
	Ref<DirAccess> dir = DirAccess::open(p_dir);
	if (dir.is_null()) {
		return String();
	}
	dir->list_dir_begin();
	for (String name = dir->get_next(); !name.is_empty(); name = dir->get_next()) {
		if (!dir->current_is_dir() && _is_project_file(name)) {
			dir->list_dir_end();
			return p_dir.path_join(name);
		}
	}
	dir->list_dir_end();
	return String();
}

bool _is_gamemaker_root(const String &p_dir) {
	return !_project_file(p_dir).is_empty();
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
		if (_is_gamemaker_root(child)) {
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
		if (_is_gamemaker_root(current)) {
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

bool _zip_has_gamemaker(const String &p_zip) {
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
		if (!name.begins_with("__MACOSX") && _is_project_file(name.get_file())) {
			found = true;
			break;
		}
		ret = unzGoToNextFile(pkg);
	}
	unzClose(pkg);
	return found;
}

String _read_title(const String &p_path) {
	if (p_path.get_extension().to_lower() == "zip") {
		return p_path.get_file().get_basename();
	}
	String root = _find_root(p_path);
	if (root.is_empty()) {
		return p_path.get_file().get_basename();
	}
	String project = _project_file(root);
	if (project.is_empty()) {
		return root.get_file();
	}
	String base = project.get_file().get_basename();
	if (base.to_lower().ends_with(".project")) {
		base = base.substr(0, base.length() - String(".project").length());
	}
	return base;
}

} // namespace

String GameMakerProjectImportPlugin::get_id() const {
	return "gamemaker";
}

String GameMakerProjectImportPlugin::get_file_filter() const {
	return "*.zip, *.yyp, *.gmx";
}

String GameMakerProjectImportPlugin::get_file_filter_description() const {
	return TTR("GameMaker Project");
}

bool GameMakerProjectImportPlugin::recognizes_path(const String &p_path) const {
	String path = p_path.strip_edges();
	if (path.is_empty()) {
		return false;
	}
	if (path.get_extension().to_lower() == "zip" && FileAccess::exists(path)) {
		return _zip_has_gamemaker(path);
	}
	return !_find_root(path).is_empty();
}

bool GameMakerProjectImportPlugin::selects_directory(const String &p_path) const {
	if (!DirAccess::dir_exists_absolute(p_path)) {
		return false;
	}
	if (_is_gamemaker_root(p_path)) {
		return true;
	}
	return !_unique_child_root(p_path).is_empty();
}

String GameMakerProjectImportPlugin::get_suggested_directory_name(const String &p_path) const {
	String name = _read_title(p_path);
	if (name.is_empty()) {
		name = "gamemaker_project";
	}
	return name + "_blazium";
}

String GameMakerProjectImportPlugin::get_import_message(const String &p_path) const {
	return vformat(TTR("GameMaker project \"%s\" will be converted into a Blazium project."), _read_title(p_path));
}

Error GameMakerProjectImportPlugin::import_project(const String &p_source, const String &p_destination, String &r_error) {
	return convert_gamemaker_project(p_source, p_destination, r_error);
}
