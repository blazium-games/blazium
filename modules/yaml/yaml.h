/**************************************************************************/
/*  yaml.h                                                                */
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

#include "core/object/ref_counted.h"
#include "core/string/ustring.h"
#include "core/variant/array.h"
#include "core/variant/dictionary.h"
#include "core/variant/variant.h"

class YAMLParseResult : public RefCounted {
	GDCLASS(YAMLParseResult, RefCounted);

	bool ok = true;
	Variant data;
	Array documents;
	String error_message;
	int error_line = 0;
	int error_column = 0;
	String source_path;

protected:
	static void _bind_methods();

public:
	bool is_ok() const { return ok; }
	Variant get_data() const { return data; }
	Array get_documents() const { return documents; }
	String get_error_message() const { return error_message; }
	int get_error_line() const { return error_line; }
	int get_error_column() const { return error_column; }
	String get_source_path() const { return source_path; }
	String get_error_string() const;

	void set_result(bool p_ok, const Array &p_documents, const String &p_error_message, int p_error_line, int p_error_column, const String &p_source_path);
};

class YAML : public RefCounted {
	GDCLASS(YAML, RefCounted);

protected:
	static void _bind_methods();

public:
	static Variant parse(const String &p_text, const Dictionary &p_options = Dictionary());
	static Ref<YAMLParseResult> parse_detailed(const String &p_text, const Dictionary &p_options = Dictionary());
	static Array parse_all(const String &p_text, const Dictionary &p_options = Dictionary());
	static Variant load_file(const String &p_path, const Dictionary &p_options = Dictionary());
	static Ref<YAMLParseResult> load_file_detailed(const String &p_path, const Dictionary &p_options = Dictionary());
	static String stringify(const Variant &p_value, const Dictionary &p_options = Dictionary());
	static String stringify_all(const Array &p_documents, const Dictionary &p_options = Dictionary());
	static String get_last_error();
};
