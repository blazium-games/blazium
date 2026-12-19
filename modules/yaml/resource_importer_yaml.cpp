/**************************************************************************/
/*  resource_importer_yaml.cpp                                            */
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

#include "resource_importer_yaml.h"

#include "yaml_parser.h"
#include "yaml_resource.h"

#include "core/config/project_settings.h"
#include "core/io/file_access.h"
#include "core/io/resource_saver.h"
#include "core/string/string_name.h"

const ResourceImporterYAML::ProjectSetting ResourceImporterYAML::PROJECT_SETTINGS[] = {
	{ "use_binary_resources", "storage" },
	{ "merge_keys", "merge_keys" },
	{ "godot_tags", "godot_tags" },
	{ "allow_duplicate_keys", "allow_duplicate_keys" },
	{ "unknown_tags", "unknown_tags" },
};
const int ResourceImporterYAML::PROJECT_SETTING_COUNT = sizeof(ResourceImporterYAML::PROJECT_SETTINGS) / sizeof(ResourceImporterYAML::PROJECT_SETTINGS[0]);

void ResourceImporterYAML::register_project_settings() {
	// Opt-in: bake imported YAML files into binary resources.
	GLOBAL_DEF_BASIC(PropertyInfo(Variant::BOOL, "yaml/import/use_binary_resources"), false);
	// The "game profile" for imported files. YAML.parse() stays standard YAML.
	GLOBAL_DEF_BASIC(PropertyInfo(Variant::BOOL, "yaml/import/merge_keys"), false);
	GLOBAL_DEF_BASIC(PropertyInfo(Variant::BOOL, "yaml/import/godot_tags"), false);
	GLOBAL_DEF_BASIC(PropertyInfo(Variant::BOOL, "yaml/import/allow_duplicate_keys"), true);
	GLOBAL_DEF_BASIC(PropertyInfo(Variant::STRING, "yaml/import/unknown_tags", PROPERTY_HINT_ENUM, "ignore,wrap,error"), "ignore");
}

Variant ResourceImporterYAML::get_project_setting(const String &p_name) {
	return GLOBAL_GET("yaml/import/" + p_name);
}

bool ResourceImporterYAML::project_uses_binary() {
	return get_project_setting("use_binary_resources");
}

bool ResourceImporterYAML::resolve_binary_storage(const String &p_storage) {
	if (p_storage == "binary") {
		return true;
	}
	if (p_storage == "text") {
		return false;
	}
	return project_uses_binary();
}

String ResourceImporterYAML::get_importer_name() const {
	return "yaml";
}

String ResourceImporterYAML::get_visible_name() const {
	return "YAML";
}

void ResourceImporterYAML::get_recognized_extensions(List<String> *p_extensions) const {
	p_extensions->push_back("yaml");
	p_extensions->push_back("yml");
}

String ResourceImporterYAML::get_save_extension() const {
	return "res";
}

String ResourceImporterYAML::get_resource_type() const {
	return "YAMLResource";
}

int ResourceImporterYAML::get_import_order() const {
	// After textures and other resources, so `!Res "res://..."` tags can load them.
	return IMPORT_ORDER_SCENE;
}

int ResourceImporterYAML::get_format_version() const {
	return 2;
}

int ResourceImporterYAML::get_preset_count() const {
	return 0;
}

String ResourceImporterYAML::get_preset_name(int p_idx) const {
	return String();
}

void ResourceImporterYAML::get_import_options(const String &p_path, List<ImportOption> *r_options, int p_preset) const {
	// "project_default" follows the yaml/import/* Project Settings.
	r_options->push_back(ImportOption(PropertyInfo(Variant::STRING, "storage", PROPERTY_HINT_ENUM, "project_default,binary,text"), "project_default"));
	r_options->push_back(ImportOption(PropertyInfo(Variant::STRING, "schema", PROPERTY_HINT_ENUM, "core,json,failsafe"), "core"));
	r_options->push_back(ImportOption(PropertyInfo(Variant::STRING, "merge_keys", PROPERTY_HINT_ENUM, "project_default,on,off"), "project_default"));
	r_options->push_back(ImportOption(PropertyInfo(Variant::STRING, "godot_tags", PROPERTY_HINT_ENUM, "project_default,on,off"), "project_default"));
	r_options->push_back(ImportOption(PropertyInfo(Variant::STRING, "allow_duplicate_keys", PROPERTY_HINT_ENUM, "project_default,on,off"), "project_default"));
	r_options->push_back(ImportOption(PropertyInfo(Variant::STRING, "unknown_tags", PROPERTY_HINT_ENUM, "project_default,ignore,wrap,error"), "project_default"));
	r_options->push_back(ImportOption(PropertyInfo(Variant::STRING, "multi_document", PROPERTY_HINT_ENUM, "first,all"), "first"));
}

bool ResourceImporterYAML::get_option_visibility(const String &p_path, const String &p_option, const HashMap<StringName, Variant> &p_options) const {
	return true;
}

static Variant _option(const HashMap<StringName, Variant> &p_options, const char *p_name, const Variant &p_default) {
	const Variant *v = p_options.getptr(StringName(p_name));
	return v ? *v : p_default;
}

// An import option's value, or the Project Setting when it is "project_default".
// Records the settings that were followed in r_followed.
static Variant _effective_option(const HashMap<StringName, Variant> &p_options, const String &p_option, const String &p_setting, Dictionary &r_followed) {
	const String value = _option(p_options, p_option.utf8().get_data(), "project_default");
	if (value != "project_default") {
		if (value == "on") {
			return true;
		}
		if (value == "off") {
			return false;
		}
		return value;
	}
	Variant v = ResourceImporterYAML::get_project_setting(p_setting);
	r_followed[p_setting] = v;
	return v;
}

Error ResourceImporterYAML::import(ResourceUID::ID p_source_id, const String &p_source_file, const String &p_save_path, const HashMap<StringName, Variant> &p_options, List<String> *r_platform_variants, List<String> *r_gen_files, Variant *r_metadata) {
	Dictionary followed; // Project Settings this import depends on, with the values used.

	const String storage = _option(p_options, "storage", "project_default");
	const bool binary = resolve_binary_storage(storage);
	if (storage != "binary" && storage != "text") {
		followed["use_binary_resources"] = binary;
	}

	Dictionary parse_options;
	parse_options["schema"] = _option(p_options, "schema", "core");
	parse_options["merge_keys"] = _effective_option(p_options, "merge_keys", "merge_keys", followed);
	parse_options["godot_tags"] = _effective_option(p_options, "godot_tags", "godot_tags", followed);
	parse_options["allow_duplicate_keys"] = _effective_option(p_options, "allow_duplicate_keys", "allow_duplicate_keys", followed);
	parse_options["unknown_tags"] = _effective_option(p_options, "unknown_tags", "unknown_tags", followed);
	parse_options["multi_document"] = _option(p_options, "multi_document", "first");
	parse_options["source_path"] = p_source_file;

	Error err = OK;
	String text = FileAccess::get_file_as_string(p_source_file, &err);
	if (err != OK) {
		ERR_PRINT(vformat("%s: can't read the YAML file (%s).", p_source_file, error_names[err]));
		return err;
	}

	// Always parse here, so a broken file fails the import in the editor
	// (with file:line:column) instead of failing at runtime.
	YAMLImpl::ParseOptions options;
	String option_error;
	if (!options.from_dictionary(parse_options, option_error)) {
		ERR_PRINT(vformat("%s: %s", p_source_file, option_error));
		return ERR_INVALID_PARAMETER;
	}
	YAMLImpl::ParseOutput output;
	YAMLImpl::parse(text, options, output);
	if (!output.ok) {
		ERR_PRINT("YAML import failed: " + YAMLImpl::format_error(p_source_file, output.error_line, output.error_column, output.error_message));
		return ERR_PARSE_ERROR;
	}

	const bool keep_all = String(parse_options["multi_document"]) == "all";
	Variant first = output.documents.is_empty() ? Variant() : output.documents[0];
	Array documents = keep_all ? output.documents : Array();

	Ref<YAMLResource> res;
	res.instantiate();
	if (binary) {
		// Baked: only the parsed values are saved; no YAML text ships.
		res->set_imported(first, documents, String(), Dictionary());
	} else {
		// Text: keep the source; it is parsed again when the resource loads.
		res->set_imported(first, documents, text, parse_options);
	}

	const String save_path = p_save_path + "." + get_save_extension();
	err = ResourceSaver::save(res, save_path);
	if (err != OK) {
		ERR_PRINT(vformat("%s: failed to save the imported YAML resource to '%s'.", p_source_file, save_path));
		return err;
	}
	if (r_metadata) {
		Dictionary meta;
		meta["binary"] = binary;
		meta["project_settings"] = followed;
		*r_metadata = meta;
	}
	return OK;
}

bool ResourceImporterYAML::are_import_settings_valid(const String &p_path, const Dictionary &p_meta) const {
	if (!p_meta.has("project_settings")) {
		return false; // Imported by an older version of the importer.
	}
	const Dictionary followed = p_meta["project_settings"];
	for (const KeyValue<Variant, Variant> &kv : followed) {
		if (get_project_setting(kv.key) != kv.value) {
			return false; // A Project Setting this file follows has changed.
		}
	}
	return true;
}

String ResourceImporterYAML::get_import_settings_string() const {
	String s;
	for (int i = 0; i < PROJECT_SETTING_COUNT; i++) {
		s += String(PROJECT_SETTINGS[i].setting) + "=" + get_project_setting(PROJECT_SETTINGS[i].setting).stringify() + ";";
	}
	return s;
}
