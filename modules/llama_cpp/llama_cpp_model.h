/**************************************************************************/
/*  llama_cpp_model.h                                                     */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             BLAZIUM ENGINE                             */
/*                          https://blazium.app                           */
/**************************************************************************/

#pragma once

#include "core/object/ref_counted.h"
#include "core/variant/array.h"
#include "core/variant/dictionary.h"
#include "core/variant/variant.h"

#include "llama_cpp.h"
#include "llama_cpp_api_loader.h"

#include <atomic>

// Shared, read-mostly GGUF weight holder. One model can back many sessions and embedding contexts.
class LlamaCppModel : public RefCounted {
	GDCLASS(LlamaCppModel, RefCounted);

	friend class LlamaCppSession;
	friend class LlamaCppEmbeddings;

	llama_model *model = nullptr;
	String model_path;
	mutable String last_error;
	std::atomic<int32_t> attached_contexts{ 0 };

protected:
	static void _bind_methods();

public:
	Error load_from_file(const String &p_path, int p_n_gpu_layers = -1, bool p_use_mmap = true, bool p_use_mlock = false, LlamaCpp::SplitMode p_split_mode = LlamaCpp::SPLIT_LAYER);
	Error unload();
	bool is_loaded() const;
	String get_model_path() const;
	String get_last_error() const;

	String get_description() const;
	int get_embedding_size() const;
	int get_train_context_size() const;
	int get_vocab_size() const;
	int get_layer_count() const;
	Dictionary get_model_info() const;
	String get_chat_template(const String &p_name = String()) const;

	PackedInt32Array tokenize(const String &p_text, bool p_add_special = true, bool p_parse_special = true) const;
	String detokenize(const PackedInt32Array &p_tokens, bool p_remove_special = false, bool p_unparse_special = true) const;
	String apply_chat_template(const Array &p_messages, bool p_add_generation_prompt = true, const String &p_custom_template = String()) const;

	// Internal helpers used by LlamaCppSession and LlamaCppEmbeddings (not exposed to scripts).
	llama_model *get_native() const;
	Error tokenize_internal(const char *p_text, int32_t p_len, bool p_add_special, bool p_parse_special, Vector<int32_t> &r_tokens) const;
	Error apply_chat_template_internal(const Vector<String> &p_roles, const Vector<String> &p_contents, bool p_add_generation_prompt, const String &p_custom_template, String &r_output) const;
	String token_to_text(int32_t p_token, bool p_special) const;
	bool vocab_adds_bos() const;
	void retain_context();
	void release_context();
	int32_t get_attached_context_count() const;

	LlamaCppModel();
	~LlamaCppModel();
};
