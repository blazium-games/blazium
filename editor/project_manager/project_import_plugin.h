/**************************************************************************/
/*  project_import_plugin.h                                              */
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

#include "core/string/ustring.h"
#include "core/templates/vector.h"

// Editor modules register one of these during MODULE_INITIALIZATION_LEVEL_EDITOR.
// The project manager import dialog asks the registry for file-dialog filters and
// for projects that are not already Blazium/Godot projects.

class ProjectImportPlugin {
public:
	virtual ~ProjectImportPlugin() = default;

	virtual String get_id() const = 0;

	// Comma-separated globs for EditorFileDialog, e.g. "*.rpy, *.rpyc".
	virtual String get_file_filter() const = 0;
	virtual String get_file_filter_description() const = 0;

	// True for a directory, a file inside a project, or a zip this plugin can import.
	virtual bool recognizes_path(const String &p_path) const = 0;

	// When true, the import file dialog opens this directory instead of entering it.
	virtual bool selects_directory(const String &p_path) const { return false; }

	// Folder name used when "Create Folder" is on. Empty keeps the dialog default.
	virtual String get_suggested_directory_name(const String &p_path) const = 0;

	// Status line shown when this path is selected.
	virtual String get_import_message(const String &p_path) const = 0;

	// Write a Blazium project (with project.godot) into p_destination.
	virtual Error import_project(const String &p_source, const String &p_destination, String &r_error) = 0;
};

class ProjectImportPluginRegistry {
	static Vector<ProjectImportPlugin *> plugins;

public:
	static void add_plugin(ProjectImportPlugin *p_plugin);
	static void remove_plugin(ProjectImportPlugin *p_plugin);
	static const Vector<ProjectImportPlugin *> &get_plugins();
	static ProjectImportPlugin *get_by_id(const String &p_id);
	static ProjectImportPlugin *recognize(const String &p_path);

	// Reads project_import_plugins/*.cfg and */plugin.cfg. Searches
	// $E2B_IMPORT_PLUGINS, the editor executable directory, and the editor
	// config directory. An id that a compiled module already registered is skipped.
	static void load_external_plugins();
};
