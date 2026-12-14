/**************************************************************************/
/*  llama_cpp.h                                                           */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             BLAZIUM ENGINE                             */
/*                          https://blazium.app                           */
/**************************************************************************/

#pragma once

#include "core/object/object.h"
#include "core/variant/array.h"
#include "core/variant/dictionary.h"
#include "core/variant/type_info.h"
#include "core/variant/variant.h"

// Runtime singleton for the llama.cpp module. Loads the native runtime, reports capabilities,
// and validates runtime directories and GGUF model files before any model is loaded.
class LlamaCpp : public Object {
	GDCLASS(LlamaCpp, Object);

public:
	enum PoolingType {
		POOLING_UNSPECIFIED = -1,
		POOLING_NONE = 0,
		POOLING_MEAN = 1,
		POOLING_CLS = 2,
		POOLING_LAST = 3,
		POOLING_RANK = 4,
	};

	enum SplitMode {
		SPLIT_NONE = 0,
		SPLIT_LAYER = 1,
		SPLIT_ROW = 2,
	};

private:
	static LlamaCpp *singleton;

protected:
	static void _bind_methods();

public:
	static LlamaCpp *get_singleton();

	Error load_library(const String &p_path = String());
	Error unload_library();
	bool is_library_loaded() const;
	String get_loaded_library_path() const;
	String get_last_error() const;
	PackedStringArray get_last_warnings() const;
	String get_system_info() const;

	bool supports_gpu_offload() const;
	bool supports_mmap() const;
	bool supports_mlock() const;
	int get_max_devices() const;

	void set_verbose_logging(bool p_enabled);
	bool is_verbose_logging() const;

	Array get_available_devices() const;

	Dictionary validate_runtime(const String &p_dir = String()) const;
	Dictionary validate_model_file(const String &p_path) const;

	LlamaCpp();
	~LlamaCpp();
};

VARIANT_ENUM_CAST(LlamaCpp::PoolingType);
VARIANT_ENUM_CAST(LlamaCpp::SplitMode);
