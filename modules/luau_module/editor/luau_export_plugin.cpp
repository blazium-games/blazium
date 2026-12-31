/**************************************************************************/
/*  luau_export_plugin.cpp                                                */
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

#ifdef TOOLS_ENABLED

#include "modules/luau_module/editor/luau_export_plugin.h"

#include "luau.h"
#include "luau_bytecode_format.h"

#include "core/io/compression.h"
#include "core/io/file_access.h"

#include "modules/luau_module/editor/luau_formatter.h"

using namespace luau_module;

void EditorExportLuau::_get_export_options(const Ref<EditorExportPlatform> &p_export_platform, List<EditorExportPlatform::ExportOption> *r_options) const {
	ERR_FAIL_NULL(r_options);
	const bool is_web = p_export_platform.is_valid() && p_export_platform->get_os_name() == "Web";
	r_options->push_back(EditorExportPlatform::ExportOption(PropertyInfo(Variant::BOOL, "luau/compile_bytecode"), true));
	r_options->push_back(EditorExportPlatform::ExportOption(PropertyInfo(Variant::BOOL, "luau/strip_source"), is_web));
	r_options->push_back(EditorExportPlatform::ExportOption(PropertyInfo(Variant::BOOL, "luau/minify"), false));
	r_options->push_back(EditorExportPlatform::ExportOption(PropertyInfo(Variant::BOOL, "luau/tree_shake"), false));
	r_options->push_back(EditorExportPlatform::ExportOption(
			PropertyInfo(Variant::BOOL, "luau/encrypt", PROPERTY_HINT_NONE, "", is_web ? PROPERTY_USAGE_NONE : PROPERTY_USAGE_DEFAULT),
			false, true));
}

String EditorExportLuau::_get_export_option_warning(const Ref<EditorExportPlatform> &p_export_platform, const String &p_option_name) const {
	const Ref<EditorExportPreset> preset = get_export_preset();
	const bool is_web = p_export_platform.is_valid() && p_export_platform->get_os_name() == "Web";
	if (p_option_name == "luau/encrypt" && !is_web && preset.is_valid() && preset->has("luau/encrypt") && bool(preset->get("luau/encrypt"))) {
		return TTR("Luau encryption only makes the scripts harder to read. The key is stored in the same file, so do not put secrets into them.");
	}
	return String();
}

void EditorExportLuau::_export_begin(const HashSet<String> &p_features, bool p_debug, const String &p_path, int p_flags) {
	(void)p_features;
	(void)p_debug;
	(void)p_path;
	(void)p_flags;

	script_mode = DEFAULT_SCRIPT_MODE;
	compile_bytecode = bool(get_option("luau/compile_bytecode"));
	strip_source = bool(get_option("luau/strip_source"));
	minify_source = bool(get_option("luau/minify"));
	tree_shake_source = bool(get_option("luau/tree_shake"));
	encrypt_bytecode = bool(get_option("luau/encrypt"));

	const Ref<EditorExportPreset> &preset = get_export_preset();
	if (preset.is_valid()) {
		script_mode = preset->get_script_export_mode();
	}

	const Ref<EditorExportPlatform> platform = get_export_platform();
	const bool is_web = platform.is_valid() && platform->get_os_name() == "Web";
	if (is_web) {
		compile_bytecode = true;
		encrypt_bytecode = false;
		if (script_mode == EditorExportPreset::MODE_SCRIPT_TEXT) {
			WARN_PRINT("Luau web export requires compiled bytecode; forcing bytecode export.");
		}
	}

	if (script_mode == EditorExportPreset::MODE_SCRIPT_TEXT && !is_web) {
		compile_bytecode = false;
	}
}

void EditorExportLuau::_export_file(const String &p_path, const String &p_type, const HashSet<String> &p_features) {
	(void)p_type;
	(void)p_features;

	const String extension = p_path.get_extension();
	if (extension != "luau" && extension != "lua") {
		return;
	}

	const Vector<uint8_t> file = FileAccess::get_file_as_bytes(p_path);
	if (file.is_empty()) {
		return;
	}

	String source = String::utf8(reinterpret_cast<const char *>(file.ptr()), file.size());
	if (source.is_empty()) {
		return;
	}

	const String original_source = source;
	LuauCompileResult compiled = Luau::compile_with_diagnostics(original_source);
	ERR_FAIL_COND_MSG(!compiled.succeeded(), vformat("Cannot compile Luau script '%s' for the export, so it is exported as it is. Line %d: %s", p_path, compiled.error_line, compiled.error_message));
	if (tree_shake_source) {
		source = LuauFormatter::tree_shake_source(source);
	}
	if (minify_source) {
		source = LuauFormatter::minify_source(source);
	}
	if (minify_source || tree_shake_source) {
		const LuauCompileResult changed = Luau::compile_with_diagnostics(source);
		if (changed.succeeded()) {
			compiled = changed;
		} else {
			WARN_PRINT(vformat("The Luau script '%s' doesn't work any more after it was minified or tree-shaken. It is exported without that.", p_path));
			source = original_source;
		}
	}

	if (!compile_bytecode) {
		if (minify_source || tree_shake_source) {
			const Vector<uint8_t> transformed = source.to_utf8_buffer();
			add_file(p_path, transformed, false);
		}
		return;
	}

	const Ref<EditorExportPlatform> platform = get_export_platform();
	const bool is_web = platform.is_valid() && platform->get_os_name() == "Web";
	if (is_web && source.contains("--!native")) {
		WARN_PRINT_ONCE("Luau: --!native is ignored on web export (CodeGen/JIT unavailable on wasm).");
	}

	const PackedByteArray &bytecode = compiled.bytecode;

	Vector<uint8_t> export_data;
	const bool use_compression = script_mode == EditorExportPreset::MODE_SCRIPT_BINARY_TOKENS_COMPRESSED;
	luau_module::LuauBytecodeWriteOptions opts;
	opts.compress = use_compression;
	opts.encrypt = encrypt_bytecode;
	const PackedByteArray bytecode_with_settings = LuauBytecodeFormat::add_settings(bytecode, original_source);
	ERR_FAIL_COND_MSG(bytecode_with_settings.is_empty(), vformat("Cannot export Luau script '%s' as bytecode.", p_path));
	export_data = LuauBytecodeFormat::wrap_for_write(bytecode_with_settings, opts);

	if (export_data.is_empty()) {
		return;
	}

	add_file(p_path.get_basename() + ".luauc", export_data, true);

	if (strip_source) {
		skip();
	}
}

#endif
