/**************************************************************************/
/*  yaml_editor_plugin.cpp                                                */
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

#include "yaml_editor_plugin.h"

#include "../resource_importer_yaml.h"
#include "../yaml_resource.h"

#include "core/config/project_settings.h"
#include "core/io/config_file.h"
#include "core/io/file_access.h"
#include "core/io/resource.h"
#include "core/io/resource_importer.h"
#include "core/io/resource_loader.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "editor/docks/editor_dock.h"
#include "editor/docks/editor_dock_manager.h"
#include "editor/editor_main_screen.h"
#include "editor/editor_node.h"
#include "editor/file_system/editor_file_system.h"
#include "editor/script/script_editor_plugin.h"
#include "editor/themes/editor_scale.h"
#include "scene/gui/label.h"
#include "scene/gui/tree.h"
#include "scene/resources/text_file.h"

/* EditorInspectorPluginYAML */

static const int YAML_TREE_MAX_ITEMS = 5000;

void EditorInspectorPluginYAML::_add_value(Tree *p_tree, TreeItem *p_parent, const String &p_key, const Variant &p_value, int p_depth) {
	if (item_budget <= 0) {
		return;
	}
	item_budget--;
	TreeItem *item = p_tree->create_item(p_parent);
	item->set_text(0, p_key);
	item->set_text(2, Variant::get_type_name(p_value.get_type()));
	if (item_budget == 0) {
		item->set_text(1, TTR("(too many values to show)"));
		return;
	}
	if (p_value.get_type() == Variant::DICTIONARY) {
		Dictionary d = p_value;
		item->set_text(1, vformat("{%d}", d.size()));
		if (p_depth < 64) {
			for (const KeyValue<Variant, Variant> &kv : d) {
				_add_value(p_tree, item, kv.key.get_type() == Variant::STRING ? String(kv.key) : kv.key.stringify(), kv.value, p_depth + 1);
			}
		}
		item->set_collapsed(p_depth > 1);
	} else if (p_value.get_type() == Variant::ARRAY) {
		Array a = p_value;
		item->set_text(1, vformat("[%d]", a.size()));
		if (p_depth < 64) {
			for (int i = 0; i < a.size(); i++) {
				_add_value(p_tree, item, itos(i), a[i], p_depth + 1);
			}
		}
		item->set_collapsed(p_depth > 1);
	} else if (p_value.get_type() == Variant::STRING) {
		item->set_text(1, String(p_value).replace("\n", "\\n"));
	} else {
		item->set_text(1, p_value.stringify());
	}
}

bool EditorInspectorPluginYAML::can_handle(Object *p_object) {
	return Object::cast_to<YAMLResource>(p_object) != nullptr;
}

void EditorInspectorPluginYAML::parse_begin(Object *p_object) {
	YAMLResource *res = Object::cast_to<YAMLResource>(p_object);
	ERR_FAIL_NULL(res);

	Label *info = memnew(Label);
	info->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	if (!res->get_last_error().is_empty()) {
		info->set_text(res->get_last_error());
	} else if (res->is_text_storage()) {
		info->set_text(TTR("Storage: YAML text (parsed when loaded)."));
	} else {
		info->set_text(TTR("Storage: baked binary values."));
	}
	add_custom_control(info);

	Tree *tree = memnew(Tree);
	tree->set_columns(3);
	tree->set_column_titles_visible(true);
	tree->set_column_title(0, TTR("Key"));
	tree->set_column_title(1, TTR("Value"));
	tree->set_column_title(2, TTR("Type"));
	tree->set_column_expand(0, true);
	tree->set_column_expand(1, true);
	tree->set_column_expand(2, false);
	tree->set_column_custom_minimum_width(2, 90 * EDSCALE);
	tree->set_hide_root(true);
	tree->set_select_mode(Tree::SELECT_ROW);
	tree->set_custom_minimum_size(Size2(0, 320 * EDSCALE));

	item_budget = YAML_TREE_MAX_ITEMS;
	TreeItem *root = tree->create_item();
	Array docs = res->get_documents();
	if (docs.size() > 1) {
		for (int i = 0; i < docs.size(); i++) {
			_add_value(tree, root, vformat(TTR("Document %d"), i + 1), docs[i], 0);
		}
	} else {
		_add_value(tree, root, TTR("data"), res->get_data(), 0);
	}
	add_custom_control(tree);
}

bool EditorInspectorPluginYAML::parse_property(Object *p_object, const Variant::Type p_type, const String &p_path, const PropertyHint p_hint, const String &p_hint_text, const BitField<PropertyUsageFlags> p_usage, const bool p_wide) {
	// The tree above shows these.
	return p_path == "data" || p_path == "documents";
}

/* YAMLEditorPlugin */

bool YAMLEditorPlugin::handles(Object *p_object) const {
	YAMLResource *res = Object::cast_to<YAMLResource>(p_object);
	if (!res) {
		return false;
	}
	const String ext = res->get_path().get_extension().to_lower();
	return ext == "yaml" || ext == "yml";
}

void YAMLEditorPlugin::edit(Object *p_object) {
	YAMLResource *res = Object::cast_to<YAMLResource>(p_object);
	if (!res) {
		return;
	}
	const String path = res->get_path();
	const String ext = path.get_extension().to_lower();
	if (ext != "yaml" && ext != "yml") {
		return;
	}
	callable_mp(this, &YAMLEditorPlugin::_open_in_text_editor).call_deferred(path);
}

void YAMLEditorPlugin::_open_in_text_editor(const String &p_path) {
	ScriptEditor *script_editor = ScriptEditor::get_singleton();
	if (!script_editor) {
		return;
	}
	Ref<Resource> text = script_editor->open_file(p_path);
	if (text.is_null()) {
		return;
	}
	_reclaim_resource_cache();
	EditorDock *script_dock = EditorNode::get_editor_main_screen()->get_dock_by_name("Script");
	if (script_dock) {
		EditorDockManager::get_singleton()->force_focus_dock(script_dock);
	}
}

// The text editor's TextFile takes over the resource cache entry for the
// file's path, which would make load("res://x.yaml") return a TextFile while
// the file is open. Give the entry back to the YAMLResource, and keep the
// TextFile's own path (uncached) so saving from the text editor still works.
void YAMLEditorPlugin::_reclaim_resource_cache() {
	List<Ref<Resource>> cached;
	ResourceCache::get_cached_resources(&cached);
	for (const Ref<Resource> &res : cached) {
		if (!Object::cast_to<TextFile>(res.ptr())) {
			continue;
		}
		const String path = res->get_path();
		const String ext = path.get_extension().to_lower();
		if (ext != "yaml" && ext != "yml") {
			continue;
		}
		if (!watched_files.has(path)) {
			watched_files[path] = FileAccess::get_md5(path);
		}
		if (!ResourceLoader::exists(path, "YAMLResource")) {
			continue; // Not imported (yet).
		}
		Ref<Resource> yaml_res = ResourceLoader::load(path, "YAMLResource", ResourceFormatLoader::CACHE_MODE_IGNORE);
		if (yaml_res.is_null() || !Object::cast_to<YAMLResource>(yaml_res.ptr())) {
			continue;
		}
		yaml_res->set_path(String()); // Drops the TextFile's cache entry for this path.
		yaml_res->set_path(path, true);
		res->set_path_cache(path);
	}
}

void YAMLEditorPlugin::_collect_failed_imports(EditorFileSystemDirectory *p_dir, Vector<String> &r_files) {
	if (!p_dir) {
		return;
	}
	for (int i = 0; i < p_dir->get_file_count(); i++) {
		if (p_dir->get_file_import_is_valid(i)) {
			continue;
		}
		const String path = p_dir->get_file_path(i);
		const String ext = path.get_extension().to_lower();
		if (ext != "yaml" && ext != "yml") {
			continue;
		}
		// Only files whose last import actually failed (valid=false in the
		// .import file), not files that have not been imported yet.
		Ref<ConfigFile> cfg;
		cfg.instantiate();
		if (cfg->load(path + ".import") != OK || (bool)cfg->get_value("remap", "valid", true)) {
			continue;
		}
		const String md5 = FileAccess::get_md5(path);
		const String *tried = failed_import_md5.getptr(path);
		if (tried && *tried == md5) {
			continue;
		}
		failed_import_md5[path] = md5;
		// The editor records the MD5 of the contents it last imported, even
		// when that import failed. Skip files whose current contents are the
		// ones that failed: that error has already been reported.
		const String md5_file = ResourceFormatImporter::get_singleton()->get_import_base_path(path) + ".md5";
		const String recorded = FileAccess::get_file_as_string(md5_file);
		if (!recorded.is_empty() && recorded.contains("source_md5=\"" + md5 + "\"")) {
			continue;
		}
		r_files.push_back(path);
	}
	for (int i = 0; i < p_dir->get_subdir_count(); i++) {
		_collect_failed_imports(p_dir->get_subdir(i), r_files);
	}
}

void YAMLEditorPlugin::_filesystem_changed() {
	_reclaim_resource_cache();
	Vector<String> changed;
	EditorFileSystem *efs = EditorFileSystem::get_singleton();
	if (efs && !efs->is_scanning() && !efs->is_importing()) {
		_collect_failed_imports(efs->get_filesystem(), changed);
	}
	for (KeyValue<String, String> &E : watched_files) {
		if (!FileAccess::exists(E.key)) {
			continue;
		}
		const String md5 = FileAccess::get_md5(E.key);
		if (md5 != E.value) {
			E.value = md5;
			if (!changed.has(E.key)) {
				changed.push_back(E.key);
			}
		}
	}
	if (!changed.is_empty()) {
		callable_mp(this, &YAMLEditorPlugin::_reimport_saved_files).call_deferred(changed);
	}
}

void YAMLEditorPlugin::_reimport_saved_files(const Vector<String> &p_files) {
	EditorFileSystem *efs = EditorFileSystem::get_singleton();
	if (!efs) {
		return;
	}
	if (efs->is_scanning() || efs->is_importing()) {
		callable_mp(this, &YAMLEditorPlugin::_reimport_saved_files).call_deferred(p_files);
		return;
	}
	print_verbose(vformat("YAML: re-importing %s", String(", ").join(p_files)));
	efs->reimport_files(p_files);
}

// Files whose import options leave at least one of p_options at "project_default".
void YAMLEditorPlugin::_collect_yaml_files(EditorFileSystemDirectory *p_dir, const Vector<String> &p_options, Vector<String> &r_files) {
	if (!p_dir) {
		return;
	}
	for (int i = 0; i < p_dir->get_file_count(); i++) {
		const String path = p_dir->get_file_path(i);
		const String ext = path.get_extension().to_lower();
		if (ext != "yaml" && ext != "yml") {
			continue;
		}
		Ref<ConfigFile> cfg;
		cfg.instantiate();
		if (cfg->load(path + ".import") != OK) {
			r_files.push_back(path);
			continue;
		}
		if (String(cfg->get_value("remap", "importer", "yaml")) != "yaml") {
			continue;
		}
		for (const String &option : p_options) {
			if (String(cfg->get_value("params", option, "project_default")) == "project_default") {
				r_files.push_back(path);
				break;
			}
		}
	}
	for (int i = 0; i < p_dir->get_subdir_count(); i++) {
		_collect_yaml_files(p_dir->get_subdir(i), p_options, r_files);
	}
}

void YAMLEditorPlugin::_reimport_files_following_setting() {
	EditorFileSystem *efs = EditorFileSystem::get_singleton();
	if (!efs) {
		reimport_queued = false;
		return;
	}
	if (efs->is_scanning() || efs->is_importing()) {
		// Try again next frame.
		callable_mp(this, &YAMLEditorPlugin::_reimport_files_following_setting).call_deferred();
		return;
	}
	reimport_queued = false;
	Vector<String> files;
	_collect_yaml_files(efs->get_filesystem(), pending_changed_options, files);
	pending_changed_options.clear();
	if (!files.is_empty()) {
		print_line(vformat("YAML: yaml/import/* settings changed, re-importing %d file(s).", files.size()));
		efs->reimport_files(files);
	}
}

Dictionary YAMLEditorPlugin::_current_settings() {
	Dictionary d;
	for (int i = 0; i < ResourceImporterYAML::PROJECT_SETTING_COUNT; i++) {
		d[ResourceImporterYAML::PROJECT_SETTINGS[i].option] = ResourceImporterYAML::get_project_setting(ResourceImporterYAML::PROJECT_SETTINGS[i].setting);
	}
	return d;
}

void YAMLEditorPlugin::_project_settings_changed() {
	const Dictionary current = _current_settings();
	for (const KeyValue<Variant, Variant> &kv : current) {
		if (last_settings.get(kv.key, Variant()) != kv.value && !pending_changed_options.has(kv.key)) {
			pending_changed_options.push_back(kv.key);
		}
	}
	last_settings = current;
	if (!pending_changed_options.is_empty() && !reimport_queued) {
		reimport_queued = true;
		callable_mp(this, &YAMLEditorPlugin::_reimport_files_following_setting).call_deferred();
	}
}

void YAMLEditorPlugin::_notification(int p_what) {
	if (p_what == NOTIFICATION_READY) {
		// Tabs restored from the last session may already hold YAML files.
		callable_mp(this, &YAMLEditorPlugin::_reclaim_resource_cache).call_deferred();
		if (ScriptEditor::get_singleton()) {
			ScriptEditor::get_singleton()->connect("editor_script_changed", callable_mp(this, &YAMLEditorPlugin::_reclaim_resource_cache).unbind(1));
		}
	}
}

YAMLEditorPlugin::YAMLEditorPlugin() {
	last_settings = _current_settings();
	ProjectSettings::get_singleton()->connect("settings_changed", callable_mp(this, &YAMLEditorPlugin::_project_settings_changed));

	if (EditorFileSystem::get_singleton()) {
		EditorFileSystem::get_singleton()->connect("filesystem_changed", callable_mp(this, &YAMLEditorPlugin::_filesystem_changed));
	}

	Ref<EditorInspectorPluginYAML> inspector_plugin;
	inspector_plugin.instantiate();
	add_inspector_plugin(inspector_plugin);
}
