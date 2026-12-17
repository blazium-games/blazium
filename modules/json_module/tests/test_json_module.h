/**************************************************************************/
/*  test_json_module.h                                                    */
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

#ifndef TEST_JSON_MODULE_H
#define TEST_JSON_MODULE_H

#include "modules/json_module/json_file.h"
#include "tests/test_macros.h"

#ifdef TOOLS_ENABLED
#include "editor/plugins/script_editor_plugin.h"
#endif

namespace TestJSONModule {

TEST_CASE("[JSONModule] JSONC comment stripping and parsing") {
	const String src = "{\n// line comment\n\"name\": \"http://example.com\", /* block\ncomment */\n\"count\": 42\n}";
	Ref<JSONFile> jf;
	jf.instantiate();
	CHECK(jf->parse_text(src, true, false) == OK);
	CHECK(jf->has_path("name"));
	CHECK(jf->get_value_at_path("name") == String("http://example.com"));
	CHECK(int(jf->get_value_at_path("count")) == 42);
	CHECK(jf->set_value_at_path("nested.flag", true));
	CHECK(bool(jf->get_value_at_path("nested.flag")) == true);
}

TEST_CASE("[JSONModule] JSONL parsing and validation") {
	const String src = "{\"id\": 1}\n{\"id\": 2}\n";
	Ref<JSONFile> jf;
	jf.instantiate();
	CHECK(jf->parse_text(src, false, true) == OK);
	Array arr = jf->get_data();
	CHECK(arr.size() == 2);
	CHECK(int(jf->get_value_at_path("1.id")) == 2);

	Dictionary bad = JSONFile::validate_text("{\"id\": 1}\n{bad}\n", false, true);
	CHECK(bool(bad["valid"]) == false);
	CHECK(int(bad["error_line"]) == 2);
}

TEST_CASE("[JSONModule] Format, minify, and extended loader extensions") {
	const String formatted = JSONFile::format_text("{\"b\":2,\"a\":1}", "  ", true, false);
	CHECK(formatted.contains("\"a\": 1"));
	const String mini = JSONFile::minify_text("{\n  \"a\": 1\n}", false);
	CHECK(mini == "{\"a\":1}");

	Ref<ResourceFormatLoaderJSONExtended> loader;
	loader.instantiate();
	List<String> exts;
	loader->get_recognized_extensions(&exts);
	CHECK(exts.find("jsonc") != nullptr);
	CHECK(exts.find("jsonl") != nullptr);
	CHECK(loader->get_resource_type("res://config.jsonc") == "JSON");
	CHECK(loader->get_resource_type("res://events.jsonl") == "JSON");
}

#ifdef TOOLS_ENABLED
TEST_CASE("[EditorSyntaxHighlighters] Supported language extensions for structured filetypes") {
	Ref<EditorJSONSyntaxHighlighter> json_hl;
	json_hl.instantiate();
	CHECK(json_hl->_get_supported_languages().has("json"));
	CHECK(json_hl->_get_supported_languages().has("jsonc"));
	CHECK(json_hl->_get_supported_languages().has("jsonl"));

	Ref<EditorYAMLSyntaxHighlighter> yaml_hl;
	yaml_hl.instantiate();
	CHECK(yaml_hl->_get_supported_languages().has("yml"));
	CHECK(yaml_hl->_get_supported_languages().has("yaml"));

	Ref<EditorConfigSyntaxHighlighter> cfg_hl;
	cfg_hl.instantiate();
	CHECK(cfg_hl->_get_supported_languages().has("toml"));
	CHECK(cfg_hl->_get_supported_languages().has("ini"));
	CHECK(cfg_hl->_get_supported_languages().has("cfg"));
	CHECK(cfg_hl->_get_supported_languages().has("blazium"));
	CHECK(cfg_hl->_get_supported_languages().has("godot"));

	Ref<EditorXMLSyntaxHighlighter> xml_hl;
	xml_hl.instantiate();
	CHECK(xml_hl->_get_supported_languages().has("xml"));
	CHECK(xml_hl->_get_supported_languages().has("tmx"));

	Ref<EditorEnvSyntaxHighlighter> env_hl;
	env_hl.instantiate();
	CHECK(env_hl->_get_supported_languages().has("env"));

	Ref<EditorFGDSyntaxHighlighter> fgd_hl;
	fgd_hl.instantiate();
	CHECK(fgd_hl->_get_supported_languages().has("fgd"));

	Ref<EditorDelimitedTextSyntaxHighlighter> delim_hl;
	delim_hl.instantiate();
	CHECK(delim_hl->_get_supported_languages().has("csv"));
	CHECK(delim_hl->_get_supported_languages().has("tsv"));
	CHECK(delim_hl->_get_supported_languages().has("psv"));

	Ref<EditorMarkdownSyntaxHighlighter> md_hl;
	md_hl.instantiate();
	CHECK(md_hl->_get_supported_languages().has("md"));
}
#endif

} // namespace TestJSONModule

#endif // TEST_JSON_MODULE_H
