/**************************************************************************/
/*  yaml_editor_plugin.h                                                  */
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

#pragma once

#include "core/templates/hash_map.h"
#include "editor/inspector/editor_inspector.h"
#include "editor/plugins/editor_plugin.h"

class EditorFileSystemDirectory;
class Tree;
class TreeItem;

// Shows YAMLResource.data as a read-only tree in the inspector.
class EditorInspectorPluginYAML : public EditorInspectorPlugin {
	GDCLASS(EditorInspectorPluginYAML, EditorInspectorPlugin);

	int item_budget = 0;
	void _add_value(Tree *p_tree, TreeItem *p_parent, const String &p_key, const Variant &p_value, int p_depth);

public:
	virtual bool can_handle(Object *p_object) override;
	virtual void parse_begin(Object *p_object) override;
	virtual bool parse_property(Object *p_object, const Variant::Type p_type, const String &p_path, const PropertyHint p_hint, const String &p_hint_text, const BitField<PropertyUsageFlags> p_usage, const bool p_wide = false) override;
};

class YAMLEditorPlugin : public EditorPlugin {
	GDCLASS(YAMLEditorPlugin, EditorPlugin);

	Dictionary last_settings; // yaml/import/* values, to detect changes.
	bool reimport_queued = false;

	// YAML files open in the text editor, with the MD5 of their last known
	// contents, so saving them re-imports them right away (and shows any error).
	HashMap<String, String> watched_files;
	void _filesystem_changed();
	void _reimport_saved_files(const Vector<String> &p_files);
	void _reclaim_resource_cache();

	// Godot never re-imports a file whose import failed until "Reimport" is
	// pressed. YAML files are fixed by hand, so retry once per new content.
	HashMap<String, String> failed_import_md5;
	void _collect_failed_imports(EditorFileSystemDirectory *p_dir, Vector<String> &r_files);

	void _project_settings_changed();
	void _reimport_files_following_setting();
	Vector<String> pending_changed_options;
	static Dictionary _current_settings();
	void _collect_yaml_files(EditorFileSystemDirectory *p_dir, const Vector<String> &p_options, Vector<String> &r_files);
	void _open_in_text_editor(const String &p_path);

public:
	virtual String get_plugin_name() const override { return "YAML"; }
	virtual bool handles(Object *p_object) const override;
	virtual void edit(Object *p_object) override;

	YAMLEditorPlugin();

protected:
	void _notification(int p_what);
};
