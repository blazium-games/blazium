/**************************************************************************/
/*  analytics_editor_export_plugin.h                                      */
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

#ifdef TOOLS_ENABLED

#include "analytics_debugger_plugin.h"

#include "core/templates/hash_set.h"
#include "editor/export/editor_export_plugin.h"
#include "editor/plugins/editor_plugin.h"

class ConfirmationDialog;
class HTTPRequest;
class Label;
class OptionButton;

namespace AnalyticsBuild {
struct ManifestInfo {
	bool generated = false;
	String external_id;
	String export_sha256;
};

// The modules that an export template was built with.
struct TemplateModules {
	uint64_t modified = 0;
	bool read = false; // False: the template could not be read to its end, so a missing module proves nothing.
	bool crashes = false;
	bool analytics = false;
};

bool valid_app(const String &p_app);
bool valid_field(const String &p_value, int p_limit);
bool valid_sha256(const String &p_sha);
bool version_at_least(const String &p_version, int p_major, int p_minor, int p_patch);
String parse_sha256_sidecar(const String &p_text);
String reporter_dest_filename(const String &p_os);
bool verify_crash_reporter_binary(const String &p_path, const String &p_os, const String &p_arch, const String &p_expected_sha256 = String(), String *r_error = nullptr, String *r_sha256 = nullptr);
String manifest(const String &p_title, const String &p_version, const String &p_build, const String &p_os, const String &p_arch, const String &p_channel, const String &p_export_sha256 = String());
ManifestInfo inspect_manifest_text(const String &p_text);
String endpoint_warning();
TemplateModules read_template(const String &p_path, const String &p_os, const String &p_type);
bool same_version_different_build(const ManifestInfo &p_prev, const String &p_external_id, const String &p_export_sha256);
} // namespace AnalyticsBuild

class AnalyticsEditorExportPlugin : public EditorExportPlugin {
	GDCLASS(AnalyticsEditorExportPlugin, EditorExportPlugin);

	mutable HashMap<String, AnalyticsBuild::TemplateModules> cache;
	AnalyticsBuild::TemplateModules _get_template_modules(const String &p_path, const String &p_os, const String &p_type) const;
	bool _find_crash_reporter(const Ref<EditorExportPreset> &p_preset, const String &p_os, const String &p_arch, String *r_path, String *r_error, String *r_sha256) const;

	uint64_t export_start_msec = 0;
	int export_start_message_count = 0;
	bool export_debug = false;
	String export_platform;
	String export_file;

	bool manifest_enabled = false;
	String manifest_title;
	String manifest_version;
	String manifest_build;
	String manifest_os;
	String manifest_arch;
	String manifest_channel;

	String bundled_reporter_src;
	String bundled_reporter_staged;
	String bundled_reporter_dest_name;
	String bundled_reporter_sha256;
	String bundled_reporter_os;

protected:
	virtual void _export_begin(const HashSet<String> &p_features, bool p_debug, const String &p_path, int p_flags) override;
	virtual void _export_end() override;
	virtual void _get_export_options(const Ref<EditorExportPlatform> &p_platform, List<EditorExportPlatform::ExportOption> *r_options) const override;
	virtual String _get_export_option_warning(const Ref<EditorExportPlatform> &p_platform, const String &p_option_name) const override;

public:
	static bool evaluate_export_success(const Ref<EditorExportPlatform> &p_platform, int p_start_message_count, const String &p_export_platform, const String &p_export_file, bool p_embed_pck, int &r_error_count, String &r_status);
	virtual String get_name() const override { return "Analytics"; }
	virtual bool supports_platform(const Ref<EditorExportPlatform> &p_platform) const override;
};

class AnalyticsToolsPlugin : public EditorPlugin {
	GDCLASS(AnalyticsToolsPlugin, EditorPlugin);

	Ref<AnalyticsEditorExportPlugin> exporter;
	Ref<AnalyticsEditorDebuggerPlugin> debugger_plugin;
	ConfirmationDialog *dialog = nullptr;
	OptionButton *presets = nullptr;
	Label *preview = nullptr;
	Label *status = nullptr;
	HTTPRequest *request = nullptr;
	String app;
	String build;
	String body;

	void _open();
	void _select(int p_index);
	void _send();
	void _finish(int p_result, int p_code, const PackedStringArray &p_headers, const PackedByteArray &p_body);
	void _cancel();

protected:
	void _notification(int p_what);
};

#endif
