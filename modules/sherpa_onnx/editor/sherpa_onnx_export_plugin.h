/**************************************************************************/
/*  sherpa_onnx_export_plugin.h                                           */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             BLAZIUM ENGINE                             */
/*                          https://blazium.app                           */
/**************************************************************************/

#pragma once

#ifdef TOOLS_ENABLED

#include "editor/export/editor_export_plugin.h"

class SherpaOnnxExportPlugin : public EditorExportPlugin {
	GDCLASS(SherpaOnnxExportPlugin, EditorExportPlugin);

private:
	String export_path;
	HashSet<String> export_features;

protected:
	void _export_begin(const HashSet<String> &p_features, bool p_debug, const String &p_path, int p_flags) override;
	void _export_end() override;

public:
	String get_name() const override { return "SherpaOnnx"; }
};

#endif
