/**************************************************************************/
/*  register_types.cpp                                                    */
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

#include "register_types.h"

#include "resource_importer_yaml.h"
#include "yaml.h"
#include "yaml_resource.h"

#include "core/config/project_settings.h"
#include "core/io/resource_loader.h"
#include "core/io/resource_saver.h"
#include "core/object/class_db.h"

#ifdef TOOLS_ENABLED
#include "core/io/resource_importer.h"
#include "editor/editor_node.h"
#include "editor/yaml_editor_plugin.h"
#endif

static Ref<ResourceFormatLoaderYAML> resource_loader_yaml;
static Ref<ResourceFormatSaverYAML> resource_saver_yaml;

#ifdef TOOLS_ENABLED
static void _yaml_editor_init() {
	Ref<ResourceImporterYAML> yaml_importer;
	yaml_importer.instantiate();
	ResourceFormatImporter::get_singleton()->add_importer(yaml_importer);
}
#endif

void initialize_yaml_module(ModuleInitializationLevel p_level) {
	if (p_level == MODULE_INITIALIZATION_LEVEL_SCENE) {
		GDREGISTER_CLASS(YAML);
		GDREGISTER_CLASS(YAMLParseResult);
		GDREGISTER_CLASS(YAMLResource);

		// yaml/import/*: binary storage and the "game profile" for imported files.
		ResourceImporterYAML::register_project_settings();

		resource_loader_yaml.instantiate();
		ResourceLoader::add_resource_format_loader(resource_loader_yaml);
		resource_saver_yaml.instantiate();
		ResourceSaver::add_resource_format_saver(resource_saver_yaml);
	}

#ifdef TOOLS_ENABLED
	if (p_level == MODULE_INITIALIZATION_LEVEL_EDITOR) {
		GDREGISTER_CLASS(ResourceImporterYAML);
		GDREGISTER_INTERNAL_CLASS(EditorInspectorPluginYAML);
		GDREGISTER_INTERNAL_CLASS(YAMLEditorPlugin);

		EditorNode::add_init_callback(_yaml_editor_init);
		EditorPlugins::add_by_type<YAMLEditorPlugin>();
	}
#endif
}

void uninitialize_yaml_module(ModuleInitializationLevel p_level) {
	if (p_level == MODULE_INITIALIZATION_LEVEL_SCENE) {
		if (resource_loader_yaml.is_valid()) {
			ResourceLoader::remove_resource_format_loader(resource_loader_yaml);
			resource_loader_yaml.unref();
		}
		if (resource_saver_yaml.is_valid()) {
			ResourceSaver::remove_resource_format_saver(resource_saver_yaml);
			resource_saver_yaml.unref();
		}
	}
}
