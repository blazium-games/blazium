/**************************************************************************/
/*  register_types.cpp                                                    */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             BLAZIUM ENGINE                             */
/*                          https://blazium.app                           */
/**************************************************************************/

#include "register_types.h"

#include "sherpa_onnx.h"
#include "sherpa_onnx_asr.h"
#include "sherpa_onnx_tts.h"
#include "sherpa_onnx_vad.h"

#include "core/config/engine.h"
#include "core/config/project_settings.h"
#include "core/object/class_db.h"

#ifdef TOOLS_ENABLED
#include "editor/export/editor_export.h"
#include "editor/sherpa_onnx_export_plugin.h"
#endif

static SherpaOnnx *sherpa_onnx_singleton = nullptr;
#ifdef TOOLS_ENABLED
static Ref<SherpaOnnxExportPlugin> sherpa_onnx_export_plugin;
#endif

static void sherpa_onnx_register_project_settings() {
	GLOBAL_DEF("sherpa_onnx/runtime/bin_dir", "");
	GLOBAL_DEF("sherpa_onnx/runtime/auto_load", true);
	GLOBAL_DEF("sherpa_onnx/runtime/verify_sha256", false);
	GLOBAL_DEF("sherpa_onnx/export/bin_dir", "res://sherpa_onnx/bin");
	GLOBAL_DEF("sherpa_onnx/export/require_runtime", false);
}

void initialize_sherpa_onnx_module(ModuleInitializationLevel p_level) {
	if (p_level == MODULE_INITIALIZATION_LEVEL_SCENE) {
		sherpa_onnx_register_project_settings();
		GDREGISTER_CLASS(SherpaOnnx);
		GDREGISTER_CLASS(SherpaOnnxTTS);
		GDREGISTER_CLASS(SherpaOnnxASR);
		GDREGISTER_CLASS(SherpaOnnxVAD);

		sherpa_onnx_singleton = memnew(SherpaOnnx);
		Engine::get_singleton()->add_singleton(Engine::Singleton("SherpaOnnx", SherpaOnnx::get_singleton()));
	}

#ifdef TOOLS_ENABLED
	if (p_level == MODULE_INITIALIZATION_LEVEL_EDITOR) {
		GDREGISTER_CLASS(SherpaOnnxExportPlugin);
		if (EditorExport::get_singleton()) {
			sherpa_onnx_export_plugin.instantiate();
			EditorExport::get_singleton()->add_export_plugin(sherpa_onnx_export_plugin);
		}
	}
#endif
}

void uninitialize_sherpa_onnx_module(ModuleInitializationLevel p_level) {
#ifdef TOOLS_ENABLED
	if (p_level == MODULE_INITIALIZATION_LEVEL_EDITOR) {
		if (sherpa_onnx_export_plugin.is_valid() && EditorExport::get_singleton()) {
			EditorExport::get_singleton()->remove_export_plugin(sherpa_onnx_export_plugin);
		}
		sherpa_onnx_export_plugin.unref();
		return;
	}
#endif
	if (p_level == MODULE_INITIALIZATION_LEVEL_SCENE) {
		if (sherpa_onnx_singleton) {
			Engine::get_singleton()->remove_singleton("SherpaOnnx");
			memdelete(sherpa_onnx_singleton);
			sherpa_onnx_singleton = nullptr;
		}
	}
}
