/**************************************************************************/
/*  yaml_parser.h                                                         */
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
#include "core/templates/hash_map.h"
#include "core/templates/local_vector.h"
#include "core/variant/array.h"
#include "core/variant/dictionary.h"
#include "core/variant/variant.h"

// Self-contained YAML 1.2 parser. No exceptions, no recursion without a depth
// limit, and every failure is reported with a 1-based line and column.
//
// Pipeline: YAMLScanner (characters -> tokens), YAMLParser (tokens -> node
// tree, one per document), then construction (node tree -> Variant), which
// resolves tags, the selected schema, anchors/aliases and merge keys.

namespace YAMLImpl {

enum Schema {
	SCHEMA_CORE,
	SCHEMA_JSON,
	SCHEMA_FAILSAFE,
};

enum UnknownTags {
	UNKNOWN_TAGS_WRAP,
	UNKNOWN_TAGS_IGNORE,
	UNKNOWN_TAGS_ERROR,
};

struct ParseOptions {
	Schema schema = SCHEMA_CORE;
	// Defaults are standard YAML 1.2. The "game profile" turns on merge_keys and
	// godot_tags and turns off allow_duplicate_keys.
	bool allow_duplicate_keys = true;
	bool merge_keys = false;
	bool godot_tags = false;
	UnknownTags unknown_tags = UNKNOWN_TAGS_IGNORE;
	int max_depth = 512;
	int64_t max_alias_expansion = 100000;
	String source_path;

	// Returns false and sets r_error when an option has an invalid value.
	bool from_dictionary(const Dictionary &p_options, String &r_error);
	Dictionary to_dictionary() const;
};

struct ParseOutput {
	bool ok = true;
	Array documents;
	String error_message;
	int error_line = 0; // 1-based, 0 when unknown.
	int error_column = 0; // 1-based, 0 when unknown.
};

// Parses every document in p_text.
void parse(const String &p_text, const ParseOptions &p_options, ParseOutput &r_output);

// Formats "path:line:column: message" (path and position omitted when unknown).
String format_error(const String &p_source_path, int p_line, int p_column, const String &p_message);

} // namespace YAMLImpl
