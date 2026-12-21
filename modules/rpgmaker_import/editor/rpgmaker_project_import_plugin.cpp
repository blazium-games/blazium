/**************************************************************************/
/*  rpgmaker_project_import_plugin.cpp                                    */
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
/* RPG Maker, including RPG Maker MV and RPG Maker MZ, is a trademark     */
/* of Gotcha Gotcha Games Inc. Blazium is not affiliated with,            */
/* sponsored by, or endorsed by Gotcha Gotcha Games Inc. or KADOKAWA.     */
/**************************************************************************/

#include "rpgmaker_project_import_plugin.h"

#include "rpgmaker_convert.h"

#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/zip_io.h"

namespace {

enum Edition {
	EDITION_MV = 0,
	EDITION_MZ = 1,
};

int _edition_of(const String &p_dir) {
	if (!FileAccess::exists(p_dir.path_join("data/System.json"))) {
		return -1;
	}
	if (FileAccess::exists(p_dir.path_join("js/rmmz_core.js")) || FileAccess::exists(p_dir.path_join("js/rmmz_managers.js"))) {
		return EDITION_MZ;
	}
	if (FileAccess::exists(p_dir.path_join("js/rpg_core.js")) || FileAccess::exists(p_dir.path_join("Game.rpgproject"))) {
		return EDITION_MV;
	}
	return -1;
}

String _unique_child(const String &p_dir, int p_edition) {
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
		if (_edition_of(child) == p_edition) {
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

String _find_root(const String &p_path, int p_edition) {
	String start = p_path;
	if (FileAccess::exists(p_path) && !DirAccess::dir_exists_absolute(p_path)) {
		start = p_path.get_base_dir();
	}
	String current = start;
	for (int i = 0; i < 8; i++) {
		if (_edition_of(current) == p_edition) {
			return current;
		}
		String parent = current.get_base_dir();
		if (parent == current) {
			break;
		}
		current = parent;
	}
	if (DirAccess::dir_exists_absolute(start)) {
		return _unique_child(start, p_edition);
	}
	return String();
}

bool _zip_name_matches(const String &p_name, int p_edition, bool &r_other) {
	String name = p_name.replace("\\", "/");
	if (name.begins_with("__MACOSX")) {
		return false;
	}
	String file = name.get_file();
	bool mz = file == "rmmz_core.js" || file == "rmmz_managers.js";
	bool mv = file == "rpg_core.js" || file == "Game.rpgproject";
	if (mz && p_edition == EDITION_MV) {
		r_other = true;
	}
	if (p_edition == EDITION_MZ) {
		return mz;
	}
	return mv;
}

bool _zip_has_edition(const String &p_zip, int p_edition) {
	Ref<FileAccess> io_fa;
	zlib_filefunc_def io = zipio_create_io(&io_fa);
	unzFile pkg = unzOpen2(p_zip.utf8().get_data(), &io);
	if (!pkg) {
		return false;
	}
	bool found = false;
	bool other = false;
	int seen = 0;
	int ret = unzGoToFirstFile(pkg);
	while (ret == UNZ_OK && seen < 8192) {
		seen++;
		unz_file_info info;
		char fname[16384];
		ret = unzGetCurrentFileInfo(pkg, &info, fname, 16384, nullptr, 0, nullptr, 0);
		if (ret != UNZ_OK) {
			break;
		}
		if (_zip_name_matches(String::utf8(fname), p_edition, other)) {
			found = true;
			if (p_edition == EDITION_MZ) {
				break;
			}
		}
		ret = unzGoToNextFile(pkg);
	}
	unzClose(pkg);
	if (p_edition == EDITION_MV && other) {
		return false;
	}
	return found;
}

String _read_title(const String &p_path, int p_edition) {
	if (p_path.get_extension().to_lower() == "zip") {
		return p_path.get_file().get_basename();
	}
	String root = _find_root(p_path, p_edition);
	if (root.is_empty()) {
		return p_path.get_file().get_basename();
	}
	String system = root.path_join("data/System.json");
	String text = FileAccess::get_file_as_string(system);
	int key = text.find("\"gameTitle\"");
	if (key >= 0) {
		int colon = text.find(":", key);
		int open = text.find("\"", colon);
		int close = open >= 0 ? text.find("\"", open + 1) : -1;
		if (open >= 0 && close > open) {
			return text.substr(open + 1, close - open - 1);
		}
	}
	return root.get_file();
}

bool _recognizes(const String &p_path, int p_edition) {
	String path = p_path.strip_edges();
	if (path.is_empty()) {
		return false;
	}
	if (path.get_extension().to_lower() == "zip" && FileAccess::exists(path)) {
		return _zip_has_edition(path, p_edition);
	}
	return !_find_root(path, p_edition).is_empty();
}

bool _selects(const String &p_path, int p_edition) {
	if (!DirAccess::dir_exists_absolute(p_path)) {
		return false;
	}
	if (_edition_of(p_path) == p_edition) {
		return true;
	}
	return !_unique_child(p_path, p_edition).is_empty();
}

String _suggested(const String &p_path, int p_edition) {
	String name = _read_title(p_path, p_edition);
	if (name.is_empty()) {
		name = p_edition == EDITION_MZ ? "rpgmaker_mz" : "rpgmaker_mv";
	}
	return name + "_blazium";
}

Error _import_project(const String &p_source, const String &p_destination, String &r_error, int p_edition) {
	return convert_rpgmaker_project(p_source, p_destination, p_edition, r_error);
}

} // namespace

String RpgMakerMvProjectImportPlugin::get_id() const {
	return "rpgmaker_mv";
}

String RpgMakerMvProjectImportPlugin::get_file_filter() const {
	return "*.zip, *.rpgproject, System.json";
}

String RpgMakerMvProjectImportPlugin::get_file_filter_description() const {
	return TTR("RPG Maker MV");
}

bool RpgMakerMvProjectImportPlugin::recognizes_path(const String &p_path) const {
	return _recognizes(p_path, EDITION_MV);
}

bool RpgMakerMvProjectImportPlugin::selects_directory(const String &p_path) const {
	return _selects(p_path, EDITION_MV);
}

String RpgMakerMvProjectImportPlugin::get_suggested_directory_name(const String &p_path) const {
	return _suggested(p_path, EDITION_MV);
}

String RpgMakerMvProjectImportPlugin::get_import_message(const String &p_path) const {
	return vformat(TTR("RPG Maker MV project \"%s\" will be converted into a Blazium project."), _read_title(p_path, EDITION_MV));
}

Error RpgMakerMvProjectImportPlugin::import_project(const String &p_source, const String &p_destination, String &r_error) {
	return _import_project(p_source, p_destination, r_error, EDITION_MV);
}

String RpgMakerMzProjectImportPlugin::get_id() const {
	return "rpgmaker_mz";
}

String RpgMakerMzProjectImportPlugin::get_file_filter() const {
	return "*.zip, System.json";
}

String RpgMakerMzProjectImportPlugin::get_file_filter_description() const {
	return TTR("RPG Maker MZ");
}

bool RpgMakerMzProjectImportPlugin::recognizes_path(const String &p_path) const {
	return _recognizes(p_path, EDITION_MZ);
}

bool RpgMakerMzProjectImportPlugin::selects_directory(const String &p_path) const {
	return _selects(p_path, EDITION_MZ);
}

String RpgMakerMzProjectImportPlugin::get_suggested_directory_name(const String &p_path) const {
	return _suggested(p_path, EDITION_MZ);
}

String RpgMakerMzProjectImportPlugin::get_import_message(const String &p_path) const {
	return vformat(TTR("RPG Maker MZ project \"%s\" will be converted into a Blazium project."), _read_title(p_path, EDITION_MZ));
}

Error RpgMakerMzProjectImportPlugin::import_project(const String &p_source, const String &p_destination, String &r_error) {
	return _import_project(p_source, p_destination, r_error, EDITION_MZ);
}
