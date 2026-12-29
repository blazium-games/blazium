/**************************************************************************/
/*  project_import_plugin.cpp                                            */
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

#include "project_import_plugin.h"

#include "core/error/error_macros.h"
#include "core/io/config_file.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/zip_io.h"
#include "core/os/os.h"
#include "core/templates/list.h"
#include "editor/editor_paths.h"

Vector<ProjectImportPlugin *> ProjectImportPluginRegistry::plugins;

void ProjectImportPluginRegistry::add_plugin(ProjectImportPlugin *p_plugin) {
	ERR_FAIL_NULL(p_plugin);
	if (plugins.has(p_plugin)) {
		return;
	}
	plugins.push_back(p_plugin);
}

void ProjectImportPluginRegistry::remove_plugin(ProjectImportPlugin *p_plugin) {
	int index = plugins.find(p_plugin);
	if (index >= 0) {
		plugins.remove_at(index);
	}
}

const Vector<ProjectImportPlugin *> &ProjectImportPluginRegistry::get_plugins() {
	return plugins;
}

ProjectImportPlugin *ProjectImportPluginRegistry::get_by_id(const String &p_id) {
	for (ProjectImportPlugin *plugin : plugins) {
		if (plugin->get_id() == p_id) {
			return plugin;
		}
	}
	return nullptr;
}

ProjectImportPlugin *ProjectImportPluginRegistry::recognize(const String &p_path) {
	for (ProjectImportPlugin *plugin : plugins) {
		if (plugin->recognizes_path(p_path)) {
			return plugin;
		}
	}
	return nullptr;
}

// A project_import_plugins/*.cfg file. The project manager Import menu lists it
// next to the compiled modules. {source} and {dest} in arguments are replaced
// when the plugin runs.
class CommandProjectImportPlugin : public ProjectImportPlugin {
	String id;
	String menu_name;
	String filter;
	String marker_directory;
	String marker_file;
	Vector<String> extensions;
	String program;
	Vector<String> arguments;

	bool _has_extension(const String &p_dir) const {
		Ref<DirAccess> dir = DirAccess::open(p_dir);
		if (dir.is_null()) {
			return false;
		}
		dir->list_dir_begin();
		for (String name = dir->get_next(); !name.is_empty(); name = dir->get_next()) {
			if (dir->current_is_dir()) {
				continue;
			}
			if (extensions.has(name.get_extension().to_lower())) {
				dir->list_dir_end();
				return true;
			}
		}
		dir->list_dir_end();
		return false;
	}

	bool _matches_directory(const String &p_dir) const {
		if (marker_directory.is_empty() && marker_file.is_empty() && extensions.is_empty()) {
			return false;
		}
		if (!marker_directory.is_empty() && !DirAccess::dir_exists_absolute(p_dir.path_join(marker_directory))) {
			return false;
		}
		if (!marker_file.is_empty() && !FileAccess::exists(p_dir.path_join(marker_file))) {
			return false;
		}
		if (!extensions.is_empty()) {
			String scan = marker_directory.is_empty() ? p_dir : p_dir.path_join(marker_directory);
			if (!_has_extension(scan)) {
				return false;
			}
		}
		return true;
	}

	bool _matches_zip(const String &p_zip) const {
		if (marker_directory.is_empty() && marker_file.is_empty() && extensions.is_empty()) {
			return false;
		}
		Ref<FileAccess> io_fa;
		zlib_filefunc_def io = zipio_create_io(&io_fa);
		unzFile pkg = unzOpen2(p_zip.utf8().get_data(), &io);
		if (!pkg) {
			return false;
		}

		bool want_dir = !marker_directory.is_empty();
		bool want_file = !marker_file.is_empty();
		bool want_ext = !extensions.is_empty();
		bool got_dir = !want_dir;
		bool got_file = !want_file;
		bool got_ext = !want_ext;

		int seen = 0;
		int ret = unzGoToFirstFile(pkg);
		while (ret == UNZ_OK && seen < 8192 && !(got_dir && got_file && got_ext)) {
			unz_file_info info;
			char fname[16384];
			ret = unzGetCurrentFileInfo(pkg, &info, fname, 16384, nullptr, 0, nullptr, 0);
			if (ret != UNZ_OK) {
				break;
			}
			String name = String::utf8(fname).replace("\\", "/");
			if (!name.begins_with("__MACOSX")) {
				if (want_file && (name == marker_file || name.ends_with("/" + marker_file))) {
					got_file = true;
				}
				if (want_dir && (name == marker_directory || name.begins_with(marker_directory + "/"))) {
					got_dir = true;
				}
				if (want_ext && extensions.has(name.get_extension().to_lower())) {
					if (marker_directory.is_empty() || name.begins_with(marker_directory + "/")) {
						got_ext = true;
					}
				}
			}
			seen++;
			ret = unzGoToNextFile(pkg);
		}
		unzClose(pkg);
		return got_dir && got_file && got_ext;
	}

public:
	CommandProjectImportPlugin(const String &p_id, const String &p_name, const String &p_filter, const String &p_directory, const String &p_file, const Vector<String> &p_extensions, const String &p_program, const Vector<String> &p_arguments) {
		id = p_id;
		menu_name = p_name;
		filter = p_filter;
		marker_directory = p_directory;
		marker_file = p_file;
		extensions = p_extensions;
		program = p_program;
		arguments = p_arguments;
	}

	String get_id() const override { return id; }
	String get_file_filter() const override { return filter; }
	String get_file_filter_description() const override { return menu_name; }

	bool recognizes_path(const String &p_path) const override {
		String path = p_path.strip_edges();
		if (path.is_empty()) {
			return false;
		}
		if (path.get_extension().to_lower() == "zip" && FileAccess::exists(path)) {
			return _matches_zip(path);
		}
		if (DirAccess::dir_exists_absolute(path)) {
			return _matches_directory(path);
		}
		if (FileAccess::exists(path)) {
			return _matches_directory(path.get_base_dir());
		}
		return false;
	}

	bool selects_directory(const String &p_path) const override {
		return DirAccess::dir_exists_absolute(p_path) && _matches_directory(p_path);
	}

	String get_suggested_directory_name(const String &p_path) const override {
		String base = p_path.get_file().get_basename();
		if (base.is_empty()) {
			base = id;
		}
		return base + "_blazium";
	}

	String get_import_message(const String &p_path) const override {
		return vformat(TTR("%s \"%s\" will be converted into a Blazium project."), menu_name, p_path.get_file());
	}

	Error import_project(const String &p_source, const String &p_destination, String &r_error) override {
		if (program.is_empty() || arguments.is_empty()) {
			r_error = vformat(TTR("%s has no import command."), menu_name);
			return ERR_UNCONFIGURED;
		}

		String source = p_source;
		if (source.get_extension().to_lower() != "zip" && FileAccess::exists(source) && !DirAccess::dir_exists_absolute(source)) {
			String parent = source.get_base_dir();
			if (_matches_directory(parent)) {
				source = parent;
			}
		}

		List<String> args;
		for (const String &raw : arguments) {
			args.push_back(raw.replace("{source}", source).replace("{dest}", p_destination));
		}

		String output;
		int exit_code = -1;
		Error err = OS::get_singleton()->execute(program, args, &output, &exit_code, true);
		if (err != OK) {
			r_error = vformat(TTR("Could not run %s (%s)."), menu_name, program);
			return err;
		}
		if (exit_code != 0) {
			String detail = output.strip_edges();
			if (detail.length() > 1200) {
				detail = detail.substr(detail.length() - 1200);
			}
			r_error = detail.is_empty() ? vformat(TTR("%s import failed."), menu_name) : detail;
			return FAILED;
		}
		if (!FileAccess::exists(p_destination.path_join("project.godot")) && !FileAccess::exists(p_destination.path_join("project.blazium"))) {
			r_error = vformat(TTR("%s import finished without writing a project file."), menu_name);
			return FAILED;
		}
		return OK;
	}
};

static Vector<CommandProjectImportPlugin *> external_plugins;

static void _load_plugin_config(const String &p_path) {
	Ref<ConfigFile> config;
	config.instantiate();
	if (config->load(p_path) != OK) {
		ERR_PRINT("Could not read import plugin config: " + p_path);
		return;
	}

	String id = String(config->get_value("plugin", "id", "")).strip_edges();
	if (id.is_empty()) {
		ERR_PRINT("Import plugin config is missing plugin/id: " + p_path);
		return;
	}
	if (ProjectImportPluginRegistry::get_by_id(id)) {
		return;
	}

	String name = String(config->get_value("plugin", "name", id)).strip_edges();
	String filter = String(config->get_value("plugin", "filter", ""));
	String directory = String(config->get_value("plugin", "directory", "")).strip_edges();
	String file = String(config->get_value("plugin", "file", "")).strip_edges();
	String program = String(config->get_value("plugin", "program", "")).strip_edges();

	Vector<String> extensions;
	String extension_list = String(config->get_value("plugin", "extensions", ""));
	for (const String &part : extension_list.split(",", false)) {
		String ext = part.strip_edges().to_lower().trim_prefix(".");
		if (!ext.is_empty() && !extensions.has(ext)) {
			extensions.push_back(ext);
		}
	}

	Vector<String> arguments;
	Variant args_value = config->get_value("plugin", "arguments", PackedStringArray());
	if (args_value.get_type() == Variant::PACKED_STRING_ARRAY) {
		PackedStringArray packed = args_value;
		for (int i = 0; i < packed.size(); i++) {
			arguments.push_back(packed[i]);
		}
	} else if (args_value.get_type() == Variant::ARRAY) {
		Array array = args_value;
		for (int i = 0; i < array.size(); i++) {
			arguments.push_back(String(array[i]));
		}
	} else if (args_value.get_type() != Variant::NIL && args_value.get_type() != Variant::STRING) {
		ERR_PRINT("Import plugin arguments must be a string array: " + p_path);
		return;
	} else if (args_value.get_type() == Variant::STRING && !String(args_value).is_empty()) {
		ERR_PRINT("Import plugin arguments must be a string array: " + p_path);
		return;
	}

	if (name.is_empty()) {
		name = id;
	}

	CommandProjectImportPlugin *plugin = memnew(CommandProjectImportPlugin(id, name, filter, directory, file, extensions, program, arguments));
	external_plugins.push_back(plugin);
	ProjectImportPluginRegistry::add_plugin(plugin);
}

static void _load_plugin_directory(const String &p_dir) {
	if (p_dir.is_empty() || !DirAccess::dir_exists_absolute(p_dir)) {
		return;
	}
	Ref<DirAccess> dir = DirAccess::open(p_dir);
	if (dir.is_null()) {
		return;
	}
	dir->list_dir_begin();
	for (String name = dir->get_next(); !name.is_empty(); name = dir->get_next()) {
		if (name.begins_with(".")) {
			continue;
		}
		String path = p_dir.path_join(name);
		if (dir->current_is_dir()) {
			String nested = path.path_join("plugin.cfg");
			if (FileAccess::exists(nested)) {
				_load_plugin_config(nested);
			}
		} else if (name.get_extension().to_lower() == "cfg") {
			_load_plugin_config(path);
		}
	}
	dir->list_dir_end();
}

void ProjectImportPluginRegistry::load_external_plugins() {
	static bool loaded = false;
	if (loaded) {
		return;
	}
	loaded = true;

	_load_plugin_directory(OS::get_singleton()->get_environment("E2B_IMPORT_PLUGINS"));
	_load_plugin_directory(OS::get_singleton()->get_executable_path().get_base_dir().path_join("project_import_plugins"));
	if (EditorPaths::get_singleton()) {
		_load_plugin_directory(EditorPaths::get_singleton()->get_config_dir().path_join("project_import_plugins"));
	}
}
