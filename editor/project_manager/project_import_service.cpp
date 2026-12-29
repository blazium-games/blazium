/**************************************************************************/
/*  project_import_service.cpp                                            */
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

#include "project_import_service.h"

#include "core/object/class_db.h"

void ProjectImportService::_bind_methods() {
	ClassDB::bind_method(D_METHOD("get_plugin_ids"), &ProjectImportService::get_plugin_ids);
	ClassDB::bind_method(D_METHOD("recognizes_path", "id", "path"), &ProjectImportService::recognizes_path);
	ClassDB::bind_method(D_METHOD("import_project", "id", "source", "destination"), &ProjectImportService::import_project);
}

PackedStringArray ProjectImportService::get_plugin_ids() const {
	PackedStringArray ids;
	for (ProjectImportPlugin *plugin : ProjectImportPluginRegistry::get_plugins()) {
		if (plugin) {
			ids.push_back(plugin->get_id());
		}
	}
	return ids;
}

bool ProjectImportService::recognizes_path(const String &p_id, const String &p_path) const {
	ProjectImportPlugin *plugin = ProjectImportPluginRegistry::get_by_id(p_id);
	if (!plugin) {
		return false;
	}
	return plugin->recognizes_path(p_path);
}

String ProjectImportService::import_project(const String &p_id, const String &p_source, const String &p_destination) {
	ProjectImportPlugin *plugin = ProjectImportPluginRegistry::get_by_id(p_id);
	if (!plugin) {
		return vformat("Unknown project import id: %s", p_id);
	}
	String error;
	Error code = plugin->import_project(p_source, p_destination, error);
	if (code != OK) {
		if (error.is_empty()) {
			return vformat("Import failed (%d).", (int)code);
		}
		return error;
	}
	return String();
}
