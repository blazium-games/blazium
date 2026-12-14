/**************************************************************************/
/*  llama_cpp.cpp                                                         */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             BLAZIUM ENGINE                             */
/*                          https://blazium.app                           */
/**************************************************************************/

#include "llama_cpp.h"

#include "llama_cpp_api_loader.h"

#include "core/config/project_settings.h"
#include "core/object/class_db.h"

LlamaCpp *LlamaCpp::singleton = nullptr;

LlamaCpp *LlamaCpp::get_singleton() {
	return singleton;
}

LlamaCpp::LlamaCpp() {
	singleton = this;
}

LlamaCpp::~LlamaCpp() {
	if (singleton == this) {
		singleton = nullptr;
	}
}

Error LlamaCpp::load_library(const String &p_path) {
	return LlamaCppAPILoader::get().load(p_path);
}

Error LlamaCpp::unload_library() {
	return LlamaCppAPILoader::get().unload();
}

bool LlamaCpp::is_library_loaded() const {
	return LlamaCppAPILoader::get().is_loaded();
}

String LlamaCpp::get_loaded_library_path() const {
	return LlamaCppAPILoader::get().get_loaded_path();
}

String LlamaCpp::get_last_error() const {
	return LlamaCppAPILoader::get().get_last_error();
}

PackedStringArray LlamaCpp::get_last_warnings() const {
	PackedStringArray out;
	Vector<String> warnings = LlamaCppAPILoader::get().get_last_warnings();
	for (int i = 0; i < warnings.size(); i++) {
		out.push_back(warnings[i]);
	}
	return out;
}

String LlamaCpp::get_system_info() const {
	const LlamaCppFunctions &f = LlamaCppAPILoader::get().api();
	if (!LlamaCppAPILoader::get().is_loaded()) {
		return "llama runtime is not loaded.";
	}
	return String::utf8(f.llama_print_system_info());
}

bool LlamaCpp::supports_gpu_offload() const {
	if (!LlamaCppAPILoader::get().is_loaded()) {
		return false;
	}
	return LlamaCppAPILoader::get().api().llama_supports_gpu_offload();
}

bool LlamaCpp::supports_mmap() const {
	if (!LlamaCppAPILoader::get().is_loaded()) {
		return false;
	}
	return LlamaCppAPILoader::get().api().llama_supports_mmap();
}

bool LlamaCpp::supports_mlock() const {
	if (!LlamaCppAPILoader::get().is_loaded()) {
		return false;
	}
	return LlamaCppAPILoader::get().api().llama_supports_mlock();
}

int LlamaCpp::get_max_devices() const {
	if (!LlamaCppAPILoader::get().is_loaded()) {
		return 0;
	}
	return (int)LlamaCppAPILoader::get().api().llama_max_devices();
}

void LlamaCpp::set_verbose_logging(bool p_enabled) {
	LlamaCppAPILoader::get().set_verbose_logging(p_enabled);
}

bool LlamaCpp::is_verbose_logging() const {
	return LlamaCppAPILoader::get().is_verbose_logging();
}

Array LlamaCpp::get_available_devices() const {
	Array out;
	if (!LlamaCppAPILoader::get().is_loaded()) {
		return out;
	}
	const LlamaCppFunctions &f = LlamaCppAPILoader::get().api();
	size_t count = f.ggml_backend_dev_count();
	for (size_t i = 0; i < count; i++) {
		ggml_backend_dev_t dev = f.ggml_backend_dev_get(i);
		if (!dev) {
			continue;
		}
		String type_name;
		switch (f.ggml_backend_dev_type(dev)) {
			case GGML_BACKEND_DEVICE_TYPE_CPU:
				type_name = "cpu";
				break;
			case GGML_BACKEND_DEVICE_TYPE_GPU:
				type_name = "gpu";
				break;
			case GGML_BACKEND_DEVICE_TYPE_IGPU:
				type_name = "igpu";
				break;
			case GGML_BACKEND_DEVICE_TYPE_ACCEL:
				type_name = "accel";
				break;
			case GGML_BACKEND_DEVICE_TYPE_META:
				type_name = "meta";
				break;
			default:
				type_name = "unknown";
				break;
		}
		size_t free_mem = 0;
		size_t total_mem = 0;
		f.ggml_backend_dev_memory(dev, &free_mem, &total_mem);

		Dictionary d;
		d["name"] = String::utf8(f.ggml_backend_dev_name(dev));
		d["description"] = String::utf8(f.ggml_backend_dev_description(dev));
		d["type"] = type_name;
		d["free_memory"] = (int64_t)free_mem;
		d["total_memory"] = (int64_t)total_mem;
		out.push_back(d);
	}
	return out;
}

Dictionary LlamaCpp::validate_runtime(const String &p_dir) const {
	String dir = p_dir;
	if (dir.is_empty()) {
		if (LlamaCppAPILoader::get().is_loaded()) {
			dir = LlamaCppAPILoader::get().get_loaded_dir();
		} else {
			Vector<String> dirs = LlamaCppAPILoader::get_default_search_dirs();
			for (int i = 0; i < dirs.size(); i++) {
				if (!LlamaCppAPILoader::find_library_in_dir(dirs[i], LlamaCppAPILoader::primary_lib_stem()).is_empty()) {
					dir = dirs[i];
					break;
				}
			}
		}
	}
	bool sha = false;
	if (ProjectSettings::get_singleton() && ProjectSettings::get_singleton()->has_setting("llama_cpp/runtime/verify_sha256")) {
		sha = ProjectSettings::get_singleton()->get("llama_cpp/runtime/verify_sha256");
	}
	Dictionary result = LlamaCppAPILoader::validate_runtime_dir(dir, sha, true);
	result["loaded"] = LlamaCppAPILoader::get().is_loaded();
	if (dir.is_empty()) {
		Array errs = result["errors"];
		errs.push_back("No llama runtime directory was provided and none was found in the default search paths.");
		result["errors"] = errs;
		result["ok"] = false;
	}
	return result;
}

Dictionary LlamaCpp::validate_model_file(const String &p_path) const {
	return LlamaCppAPILoader::validate_gguf_file(p_path);
}

void LlamaCpp::_bind_methods() {
	ClassDB::bind_method(D_METHOD("load_library", "path"), &LlamaCpp::load_library, DEFVAL(String()));
	ClassDB::bind_method(D_METHOD("unload_library"), &LlamaCpp::unload_library);
	ClassDB::bind_method(D_METHOD("is_library_loaded"), &LlamaCpp::is_library_loaded);
	ClassDB::bind_method(D_METHOD("get_loaded_library_path"), &LlamaCpp::get_loaded_library_path);
	ClassDB::bind_method(D_METHOD("get_last_error"), &LlamaCpp::get_last_error);
	ClassDB::bind_method(D_METHOD("get_last_warnings"), &LlamaCpp::get_last_warnings);
	ClassDB::bind_method(D_METHOD("get_system_info"), &LlamaCpp::get_system_info);
	ClassDB::bind_method(D_METHOD("supports_gpu_offload"), &LlamaCpp::supports_gpu_offload);
	ClassDB::bind_method(D_METHOD("supports_mmap"), &LlamaCpp::supports_mmap);
	ClassDB::bind_method(D_METHOD("supports_mlock"), &LlamaCpp::supports_mlock);
	ClassDB::bind_method(D_METHOD("get_max_devices"), &LlamaCpp::get_max_devices);
	ClassDB::bind_method(D_METHOD("set_verbose_logging", "enabled"), &LlamaCpp::set_verbose_logging);
	ClassDB::bind_method(D_METHOD("is_verbose_logging"), &LlamaCpp::is_verbose_logging);
	ClassDB::bind_method(D_METHOD("get_available_devices"), &LlamaCpp::get_available_devices);
	ClassDB::bind_method(D_METHOD("validate_runtime", "dir"), &LlamaCpp::validate_runtime, DEFVAL(String()));
	ClassDB::bind_method(D_METHOD("validate_model_file", "path"), &LlamaCpp::validate_model_file);

	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "verbose_logging"), "set_verbose_logging", "is_verbose_logging");

	BIND_ENUM_CONSTANT(POOLING_UNSPECIFIED);
	BIND_ENUM_CONSTANT(POOLING_NONE);
	BIND_ENUM_CONSTANT(POOLING_MEAN);
	BIND_ENUM_CONSTANT(POOLING_CLS);
	BIND_ENUM_CONSTANT(POOLING_LAST);
	BIND_ENUM_CONSTANT(POOLING_RANK);

	BIND_ENUM_CONSTANT(SPLIT_NONE);
	BIND_ENUM_CONSTANT(SPLIT_LAYER);
	BIND_ENUM_CONSTANT(SPLIT_ROW);
}
