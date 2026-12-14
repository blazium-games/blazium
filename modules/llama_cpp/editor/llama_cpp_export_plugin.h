/**************************************************************************/
/*  llama_cpp_export_plugin.h                                             */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             BLAZIUM ENGINE                             */
/*                          https://blazium.app                           */
/**************************************************************************/

#pragma once

#ifdef TOOLS_ENABLED

#include "editor/export/editor_export_plugin.h"

// Bundles the llama + ggml runtime next to exported builds. Validates every binary against the target platform
// (not the editor host), checks llama-cpp.sha256 when present, and reports problems through the export dialog.
class LlamaCppExportPlugin : public EditorExportPlugin {
	GDCLASS(LlamaCppExportPlugin, EditorExportPlugin);

private:
	String export_path;
	HashSet<String> export_features;

protected:
	void _export_begin(const HashSet<String> &p_features, bool p_debug, const String &p_path, int p_flags) override;
	void _export_end() override;

public:
	String get_name() const override { return "LlamaCpp"; }
};

#endif
