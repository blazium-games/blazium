/**************************************************************************/
/*  register_types.cpp                                                    */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             BLAZIUM ENGINE                             */
/*                          https://blazium.app                           */
/**************************************************************************/

#include "register_types.h"

#include "llama_cpp.h"
#include "llama_cpp_api_loader.h"
#include "llama_cpp_embeddings.h"
#include "llama_cpp_model.h"
#include "llama_cpp_session.h"

#include "core/config/engine.h"
#include "core/config/project_settings.h"
#include "core/object/class_db.h"

#ifdef TOOLS_ENABLED
#include "editor/export/editor_export.h"
#include "editor/llama_cpp_export_plugin.h"
#endif

static LlamaCpp *llama_cpp_singleton = nullptr;
#ifdef TOOLS_ENABLED
static Ref<LlamaCppExportPlugin> llama_cpp_export_plugin;
#endif

static void llama_cpp_register_project_settings() {
	GLOBAL_DEF("llama_cpp/runtime/bin_dir", "");
	GLOBAL_DEF("llama_cpp/runtime/auto_load", true);
	GLOBAL_DEF("llama_cpp/runtime/verify_sha256", false);
	GLOBAL_DEF("llama_cpp/runtime/verbose_logging", false);
	GLOBAL_DEF("llama_cpp/export/bin_dir", "res://llama_cpp/bin");
	GLOBAL_DEF("llama_cpp/export/require_runtime", false);
}

void initialize_llama_cpp_module(ModuleInitializationLevel p_level) {
	if (p_level == MODULE_INITIALIZATION_LEVEL_SCENE) {
		llama_cpp_register_project_settings();

		GDREGISTER_CLASS(LlamaCpp);
		GDREGISTER_CLASS(LlamaCppModel);
		GDREGISTER_CLASS(LlamaCppSession);
		GDREGISTER_CLASS(LlamaCppEmbeddings);

		llama_cpp_singleton = memnew(LlamaCpp);
		Engine::get_singleton()->add_singleton(Engine::Singleton("LlamaCpp", llama_cpp_singleton));

		LlamaCppAPILoader::get().set_verbose_logging(GLOBAL_GET("llama_cpp/runtime/verbose_logging"));
		if (GLOBAL_GET("llama_cpp/runtime/auto_load")) {
			// A missing runtime is not an error for projects that do not use llama.cpp; the reason stays available
			// through LlamaCpp.get_last_error() and the scripts can call LlamaCpp.load_library() themselves.
			Error err = LlamaCppAPILoader::get().load();
			if (err != OK) {
				print_verbose("llama.cpp runtime not auto-loaded: " + LlamaCppAPILoader::get().get_last_error());
			}
		}
	}

#ifdef TOOLS_ENABLED
	if (p_level == MODULE_INITIALIZATION_LEVEL_EDITOR) {
		GDREGISTER_CLASS(LlamaCppExportPlugin);
		if (EditorExport::get_singleton()) {
			llama_cpp_export_plugin.instantiate();
			EditorExport::get_singleton()->add_export_plugin(llama_cpp_export_plugin);
		}
	}
#endif
}

void uninitialize_llama_cpp_module(ModuleInitializationLevel p_level) {
#ifdef TOOLS_ENABLED
	if (p_level == MODULE_INITIALIZATION_LEVEL_EDITOR) {
		if (llama_cpp_export_plugin.is_valid() && EditorExport::get_singleton()) {
			EditorExport::get_singleton()->remove_export_plugin(llama_cpp_export_plugin);
		}
		llama_cpp_export_plugin.unref();
		return;
	}
#endif
	if (p_level == MODULE_INITIALIZATION_LEVEL_SCENE) {
		// Refuses with ERR_BUSY while models, sessions or embedding contexts still hold native handles.
		if (LlamaCppAPILoader::get().is_loaded()) {
			Error err = LlamaCppAPILoader::get().unload();
			if (err != OK) {
				WARN_PRINT("llama.cpp runtime was not unloaded: " + LlamaCppAPILoader::get().get_last_error());
			}
		}
		if (llama_cpp_singleton) {
			Engine::get_singleton()->remove_singleton("LlamaCpp");
			memdelete(llama_cpp_singleton);
			llama_cpp_singleton = nullptr;
		}
	}
}
