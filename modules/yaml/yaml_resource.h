/**************************************************************************/
/*  yaml_resource.h                                                       */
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

#include "core/io/resource.h"
#include "core/io/resource_loader.h"
#include "core/io/resource_saver.h"
#include "core/string/ustring.h"
#include "core/variant/array.h"
#include "core/variant/dictionary.h"
#include "core/variant/variant.h"

// Parsed YAML data. Imported .yaml/.yml files load as this resource.
//
// Two storage modes:
// - Baked (binary): `data` and `documents` are stored; no YAML text is kept.
// - Text: `source_text` and `parse_options` are stored; the text is parsed
//   again when the resource is loaded, so `data` is identical for game code.
class YAMLResource : public Resource {
	GDCLASS(YAMLResource, Resource);

	Variant data;
	Array documents;
	String source_text;
	Dictionary parse_options;

	String last_error;

	void _parse_source();

protected:
	static void _bind_methods();
	void _validate_property(PropertyInfo &p_property) const;

public:
	void set_data(const Variant &p_data);
	Variant get_data() const { return data; }

	void set_documents(const Array &p_documents);
	Array get_documents() const { return documents; }

	void set_source_text(const String &p_text);
	String get_source_text() const { return source_text; }

	void set_parse_options(const Dictionary &p_options);
	Dictionary get_parse_options() const { return parse_options; }

	bool is_text_storage() const { return !source_text.is_empty(); }
	String get_last_error() const { return last_error; }

	Error parse_text(const String &p_text, const Dictionary &p_options = Dictionary());

	// Used by the importer: store already-parsed values (and the text, in text mode).
	void set_imported(const Variant &p_data, const Array &p_documents, const String &p_source_text, const Dictionary &p_options);
};

class ResourceFormatLoaderYAML : public ResourceFormatLoader {
	GDSOFTCLASS(ResourceFormatLoaderYAML, ResourceFormatLoader);

public:
	virtual Ref<Resource> load(const String &p_path, const String &p_original_path = "", Error *r_error = nullptr, bool p_use_sub_threads = false, float *r_progress = nullptr, CacheMode p_cache_mode = CACHE_MODE_REUSE) override;
	virtual void get_recognized_extensions(List<String> *p_extensions) const override;
	virtual bool recognize_path(const String &p_path, const String &p_for_type = String()) const override;
	virtual bool handles_type(const String &p_type) const override;
	virtual String get_resource_type(const String &p_path) const override;
};

class ResourceFormatSaverYAML : public ResourceFormatSaver {
	GDSOFTCLASS(ResourceFormatSaverYAML, ResourceFormatSaver);

public:
	virtual Error save(const Ref<Resource> &p_resource, const String &p_path, uint32_t p_flags = 0) override;
	virtual void get_recognized_extensions(const Ref<Resource> &p_resource, List<String> *p_extensions) const override;
	virtual bool recognize(const Ref<Resource> &p_resource) const override;
};
