/**************************************************************************/
/*  yaml_resource.cpp                                                     */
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

#include "yaml_resource.h"

#include "yaml_emitter.h"
#include "yaml_parser.h"

#include "core/io/file_access.h"
#include "core/object/class_db.h"

/* YAMLResource */

void YAMLResource::_parse_source() {
	last_error = String();
	if (source_text.is_empty()) {
		return;
	}
	YAMLImpl::ParseOptions options;
	String option_error;
	if (!options.from_dictionary(parse_options, option_error)) {
		last_error = option_error;
		ERR_PRINT("YAML: " + option_error);
		return;
	}
	YAMLImpl::ParseOutput output;
	YAMLImpl::parse(source_text, options, output);
	if (!output.ok) {
		last_error = YAMLImpl::format_error(options.source_path, output.error_line, output.error_column, output.error_message);
		ERR_PRINT("YAML: " + last_error);
		data = Variant();
		documents.clear();
		return;
	}
	data = output.documents.is_empty() ? Variant() : output.documents[0];
	const bool keep_all = String(parse_options.get("multi_document", "first")) == "all";
	documents = keep_all ? output.documents : Array();
	emit_changed();
}

void YAMLResource::set_data(const Variant &p_data) {
	data = p_data;
	// Edited data no longer matches the source text.
	source_text = String();
	notify_property_list_changed();
	emit_changed();
}

void YAMLResource::set_documents(const Array &p_documents) {
	documents = p_documents;
	if (!documents.is_empty() && data.get_type() == Variant::NIL) {
		data = documents[0];
	}
	source_text = String();
	emit_changed();
}

void YAMLResource::set_source_text(const String &p_text) {
	source_text = p_text;
	_parse_source();
	notify_property_list_changed();
}

void YAMLResource::set_parse_options(const Dictionary &p_options) {
	parse_options = p_options.duplicate();
}

Error YAMLResource::parse_text(const String &p_text, const Dictionary &p_options) {
	parse_options = p_options.duplicate();
	source_text = p_text;
	_parse_source();
	notify_property_list_changed();
	return last_error.is_empty() ? OK : ERR_PARSE_ERROR;
}

void YAMLResource::set_imported(const Variant &p_data, const Array &p_documents, const String &p_source_text, const Dictionary &p_options) {
	data = p_data;
	documents = p_documents;
	source_text = p_source_text;
	parse_options = p_options.duplicate();
	last_error = String();
}

void YAMLResource::_validate_property(PropertyInfo &p_property) const {
	if (p_property.name == "data" || p_property.name == "documents") {
		if (!source_text.is_empty()) {
			// Text storage: the values are rebuilt from the text on load.
			p_property.usage &= ~PROPERTY_USAGE_STORAGE;
		}
		if (p_property.name == "documents" && documents.is_empty()) {
			p_property.usage &= ~PROPERTY_USAGE_EDITOR;
		}
	} else if (p_property.name == "parse_options" || p_property.name == "source_text") {
		if (source_text.is_empty()) {
			p_property.usage &= ~PROPERTY_USAGE_STORAGE;
		}
	}
}

void YAMLResource::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_data", "data"), &YAMLResource::set_data);
	ClassDB::bind_method(D_METHOD("get_data"), &YAMLResource::get_data);
	ClassDB::bind_method(D_METHOD("set_documents", "documents"), &YAMLResource::set_documents);
	ClassDB::bind_method(D_METHOD("get_documents"), &YAMLResource::get_documents);
	ClassDB::bind_method(D_METHOD("set_source_text", "text"), &YAMLResource::set_source_text);
	ClassDB::bind_method(D_METHOD("get_source_text"), &YAMLResource::get_source_text);
	ClassDB::bind_method(D_METHOD("set_parse_options", "options"), &YAMLResource::set_parse_options);
	ClassDB::bind_method(D_METHOD("get_parse_options"), &YAMLResource::get_parse_options);
	ClassDB::bind_method(D_METHOD("is_text_storage"), &YAMLResource::is_text_storage);
	ClassDB::bind_method(D_METHOD("get_last_error"), &YAMLResource::get_last_error);
	ClassDB::bind_method(D_METHOD("parse_text", "text", "options"), &YAMLResource::parse_text, DEFVAL(Dictionary()));

	// Order matters for text storage: options must be loaded before the text.
	ADD_PROPERTY(PropertyInfo(Variant::NIL, "data", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_DEFAULT | PROPERTY_USAGE_NIL_IS_VARIANT | PROPERTY_USAGE_READ_ONLY), "set_data", "get_data");
	ADD_PROPERTY(PropertyInfo(Variant::ARRAY, "documents", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_DEFAULT | PROPERTY_USAGE_READ_ONLY), "set_documents", "get_documents");
	ADD_PROPERTY(PropertyInfo(Variant::DICTIONARY, "parse_options", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_STORAGE), "set_parse_options", "get_parse_options");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "source_text", PROPERTY_HINT_MULTILINE_TEXT, "", PROPERTY_USAGE_STORAGE), "set_source_text", "get_source_text");
}

/* ResourceFormatLoaderYAML */

Ref<Resource> ResourceFormatLoaderYAML::load(const String &p_path, const String &p_original_path, Error *r_error, bool p_use_sub_threads, float *r_progress, CacheMode p_cache_mode) {
	Error err = OK;
	String text = FileAccess::get_file_as_string(p_path, &err);
	if (err != OK) {
		if (r_error) {
			*r_error = err;
		}
		return Ref<Resource>();
	}
	Ref<YAMLResource> res;
	res.instantiate();
	Dictionary options;
	options["source_path"] = p_original_path.is_empty() ? p_path : p_original_path;
	options["multi_document"] = "all";
	if (res->parse_text(text, options) != OK) {
		if (r_error) {
			*r_error = ERR_PARSE_ERROR;
		}
		return Ref<Resource>();
	}
	if (r_error) {
		*r_error = OK;
	}
	return res;
}

void ResourceFormatLoaderYAML::get_recognized_extensions(List<String> *p_extensions) const {
	p_extensions->push_back("yaml");
	p_extensions->push_back("yml");
}

bool ResourceFormatLoaderYAML::recognize_path(const String &p_path, const String &p_for_type) const {
	const String ext = p_path.get_extension().to_lower();
	if (ext != "yaml" && ext != "yml") {
		return false;
	}
	// Imported files always go through the importer.
	return !FileAccess::exists(p_path + ".import");
}

bool ResourceFormatLoaderYAML::handles_type(const String &p_type) const {
	return p_type == "YAMLResource";
}

String ResourceFormatLoaderYAML::get_resource_type(const String &p_path) const {
	const String ext = p_path.get_extension().to_lower();
	if (ext == "yaml" || ext == "yml") {
		return "YAMLResource";
	}
	return String();
}

/* ResourceFormatSaverYAML */

Error ResourceFormatSaverYAML::save(const Ref<Resource> &p_resource, const String &p_path, uint32_t p_flags) {
	Ref<YAMLResource> res = p_resource;
	ERR_FAIL_COND_V(res.is_null(), ERR_INVALID_PARAMETER);

	String text = res->get_source_text();
	if (text.is_empty()) {
		YAMLImpl::EmitOptions options;
		String error;
		bool ok;
		if (res->get_documents().size() > 1) {
			ok = YAMLImpl::emit_documents(res->get_documents(), options, text, error);
		} else {
			ok = YAMLImpl::emit(res->get_data(), options, text, error);
		}
		ERR_FAIL_COND_V_MSG(!ok, ERR_INVALID_DATA, vformat("Cannot write YAML file '%s': %s", p_path, error));
	}

	Error err = OK;
	Ref<FileAccess> file = FileAccess::open(p_path, FileAccess::WRITE, &err);
	ERR_FAIL_COND_V_MSG(err != OK || file.is_null(), err != OK ? err : ERR_CANT_CREATE, vformat("Cannot save YAML file '%s'.", p_path));
	file->store_string(text);
	return OK;
}

void ResourceFormatSaverYAML::get_recognized_extensions(const Ref<Resource> &p_resource, List<String> *p_extensions) const {
	if (Object::cast_to<YAMLResource>(p_resource.ptr())) {
		p_extensions->push_back("yaml");
		p_extensions->push_back("yml");
	}
}

bool ResourceFormatSaverYAML::recognize(const Ref<Resource> &p_resource) const {
	return Object::cast_to<YAMLResource>(p_resource.ptr()) != nullptr;
}
