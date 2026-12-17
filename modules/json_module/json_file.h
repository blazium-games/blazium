/**************************************************************************/
/*  json_file.h                                                           */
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

#ifndef JSON_FILE_H
#define JSON_FILE_H

#include "core/io/json.h"
#include "core/io/resource_loader.h"
#include "core/io/resource_saver.h"
#include "core/object/ref_counted.h"

class JSONFile : public RefCounted {
	GDCLASS(JSONFile, RefCounted);

	Variant data;
	String raw_text;
	String last_error_message;
	int last_error_line = 0;

protected:
	static void _bind_methods();

public:
	static String strip_comments(const String &p_jsonc);
	static Dictionary validate_text(const String &p_text, bool p_allow_comments = false, bool p_is_jsonl = false);
	static String format_text(const String &p_text, const String &p_indent = "\t", bool p_sort_keys = false, bool p_allow_comments = false);
	static String minify_text(const String &p_text, bool p_allow_comments = false);

	Error parse_text(const String &p_text, bool p_allow_comments = false, bool p_is_jsonl = false);
	Error load_file(const String &p_path);
	Error save_file(const String &p_path, const String &p_indent = "\t", bool p_sort_keys = false) const;

	Variant get_data() const { return data; }
	void set_data(const Variant &p_data) { data = p_data; }
	String get_raw_text() const { return raw_text; }
	String get_error_message() const { return last_error_message; }
	int get_error_line() const { return last_error_line; }

	bool has_path(const String &p_dot_path) const;
	Variant get_value_at_path(const String &p_dot_path, const Variant &p_default = Variant()) const;
	bool set_value_at_path(const String &p_dot_path, const Variant &p_value);
};

class ResourceFormatLoaderJSONExtended : public ResourceFormatLoader {
public:
	virtual Ref<Resource> load(const String &p_path, const String &p_original_path = "", Error *r_error = nullptr, bool p_use_sub_threads = false, float *r_progress = nullptr, CacheMode p_cache_mode = CACHE_MODE_REUSE) override;
	virtual void get_recognized_extensions(List<String> *p_extensions) const override;
	virtual bool handles_type(const String &p_type) const override;
	virtual String get_resource_type(const String &p_path) const override;
};

class ResourceFormatSaverJSONExtended : public ResourceFormatSaver {
public:
	virtual Error save(const Ref<Resource> &p_resource, const String &p_path, uint32_t p_flags = 0) override;
	virtual void get_recognized_extensions(const Ref<Resource> &p_resource, List<String> *p_extensions) const override;
	virtual bool recognize(const Ref<Resource> &p_resource) const override;
};

#endif // JSON_FILE_H
