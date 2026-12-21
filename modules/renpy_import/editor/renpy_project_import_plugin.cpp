/**************************************************************************/
/*  renpy_project_import_plugin.cpp                                       */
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
/* Ren'Py is a registered trademark of its owner. Blazium is not          */
/* affiliated with, sponsored by, or endorsed by Ren'Py or its            */
/* developers.                                                            */
/**************************************************************************/

#include "renpy_project_import_plugin.h"

#include "renpy_convert.h"

#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/zip_io.h"

namespace {

bool _game_dir_has_script(const String &p_game_dir) {
	Ref<DirAccess> game = DirAccess::open(p_game_dir);
	if (game.is_null()) {
		return false;
	}
	game->list_dir_begin();
	for (String name = game->get_next(); !name.is_empty(); name = game->get_next()) {
		if (game->current_is_dir()) {
			continue;
		}
		String ext = name.get_extension().to_lower();
		if (ext == "rpy" || ext == "rpyc" || ext == "rpa") {
			game->list_dir_end();
			return true;
		}
	}
	game->list_dir_end();
	return false;
}

bool _is_renpy_root(const String &p_dir) {
	return DirAccess::dir_exists_absolute(p_dir.path_join("game")) && _game_dir_has_script(p_dir.path_join("game"));
}

// A folder that is not itself a project, but directly contains exactly one.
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
		if (_is_renpy_root(child)) {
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
		if (_is_renpy_root(current)) {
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

bool _zip_has_renpy(const String &p_zip) {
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
		if (!name.begins_with("__MACOSX")) {
			String lower = name.to_lower();
			String ext = lower.get_extension();
			if (ext == "rpy" || ext == "rpyc" || ext == "rpa") {
				String base = lower.get_base_dir();
				if (base == "game" || base.ends_with("/game") || lower.contains("/game/")) {
					found = true;
					break;
				}
			}
		}
		ret = unzGoToNextFile(pkg);
	}
	unzClose(pkg);
	return found;
}

String _quoted_string(const String &p_line) {
	int eq = p_line.find("=");
	if (eq < 0) {
		return String();
	}
	String rest = p_line.substr(eq + 1);
	int dq = rest.find("\"");
	int sq = rest.find("'");
	int start = -1;
	char32_t quote = 0;
	if (dq >= 0 && (sq < 0 || dq < sq)) {
		start = dq;
		quote = '"';
	} else if (sq >= 0) {
		start = sq;
		quote = '\'';
	}
	if (start < 0) {
		return String();
	}
	int end = rest.find_char(quote, start + 1);
	if (end < 0) {
		return String();
	}
	return rest.substr(start + 1, end - start - 1);
}

String _read_title(const String &p_path) {
	if (p_path.get_extension().to_lower() == "zip") {
		return p_path.get_file().get_basename();
	}
	String root = _find_root(p_path);
	if (root.is_empty()) {
		return p_path.get_file().get_basename();
	}
	String options = root.path_join("game/options.rpy");
	if (FileAccess::exists(options)) {
		Ref<FileAccess> file = FileAccess::open(options, FileAccess::READ);
		if (file.is_valid()) {
			while (!file->eof_reached()) {
				String line = file->get_line();
				if (!line.contains("config.name")) {
					continue;
				}
				String title = _quoted_string(line);
				if (!title.is_empty()) {
					return title;
				}
			}
		}
	}
	return root.get_file();
}

} // namespace

String RenpyProjectImportPlugin::get_id() const {
	return "renpy";
}

String RenpyProjectImportPlugin::get_file_filter() const {
	// *.zip is a packed project. *.rpy / *.rpyc select a project from a script inside it.
	// Project folders are opened by selects_directory(), not by this glob.
	return "*.zip, *.rpy, *.rpyc";
}

bool RenpyProjectImportPlugin::selects_directory(const String &p_path) const {
	if (!DirAccess::dir_exists_absolute(p_path)) {
		return false;
	}
	if (_is_renpy_root(p_path)) {
		return true;
	}
	return !_unique_child_root(p_path).is_empty();
}

String RenpyProjectImportPlugin::get_file_filter_description() const {
	return TTR("Ren'Py Project");
}

bool RenpyProjectImportPlugin::recognizes_path(const String &p_path) const {
	String path = p_path.strip_edges();
	if (path.is_empty()) {
		return false;
	}
	if (path.get_extension().to_lower() == "zip" && FileAccess::exists(path)) {
		return _zip_has_renpy(path);
	}
	return !_find_root(path).is_empty();
}

String RenpyProjectImportPlugin::get_suggested_directory_name(const String &p_path) const {
	String name;
	if (p_path.get_extension().to_lower() == "zip") {
		name = p_path.get_file().get_basename();
	} else {
		String root = _find_root(p_path);
		name = root.is_empty() ? p_path.get_file().get_basename() : root.get_file();
	}
	if (name.is_empty()) {
		name = "renpy_project";
	}
	return name + "_blazium";
}

String RenpyProjectImportPlugin::get_import_message(const String &p_path) const {
	return vformat(TTR("Ren'Py project \"%s\" will be converted into a Blazium project."), _read_title(p_path));
}

Error RenpyProjectImportPlugin::import_project(const String &p_source, const String &p_destination, String &r_error) {
	return convert_renpy_project(p_source, p_destination, r_error);
}
