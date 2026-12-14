/**************************************************************************/
/*  llama_cpp_api_loader.h                                                */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             BLAZIUM ENGINE                             */
/*                          https://blazium.app                           */
/**************************************************************************/

#pragma once

#include "core/string/ustring.h"
#include "core/templates/vector.h"
#include "core/variant/array.h"
#include "core/variant/dictionary.h"

#include <atomic>

// Upstream headers (thirdparty/llama-cpp/include). Only types and prototypes are used;
// no llama/ggml symbol is referenced at link time unless LLAMA_CPP_STATIC_LINK is defined.
#include "llama.h"
#include "ggml-backend.h"

// Every native entry point the module uses. X(group, name).
// Groups are used to report exactly which subsystem is missing from a mismatched runtime.
#define LLAMA_CPP_SYMBOL_TABLE(X)                                      \
	X(core, llama_backend_init)                                        \
	X(core, llama_backend_free)                                        \
	X(core, llama_model_default_params)                                \
	X(core, llama_context_default_params)                              \
	X(core, llama_sampler_chain_default_params)                        \
	X(core, llama_model_load_from_file)                                \
	X(core, llama_model_free)                                          \
	X(core, llama_init_from_model)                                     \
	X(core, llama_free)                                                \
	X(core, llama_max_devices)                                         \
	X(core, llama_supports_mmap)                                       \
	X(core, llama_supports_mlock)                                      \
	X(core, llama_supports_gpu_offload)                                \
	X(core, llama_n_ctx)                                               \
	X(core, llama_n_batch)                                             \
	X(core, llama_get_model)                                           \
	X(core, llama_get_memory)                                          \
	X(core, llama_model_get_vocab)                                     \
	X(core, llama_model_n_ctx_train)                                   \
	X(core, llama_model_n_embd)                                        \
	X(core, llama_model_n_layer)                                       \
	X(core, llama_model_n_head)                                        \
	X(core, llama_model_n_head_kv)                                     \
	X(core, llama_model_desc)                                          \
	X(core, llama_model_size)                                          \
	X(core, llama_model_n_params)                                      \
	X(core, llama_model_has_encoder)                                   \
	X(core, llama_model_has_decoder)                                   \
	X(core, llama_model_meta_count)                                    \
	X(core, llama_model_meta_key_by_index)                             \
	X(core, llama_model_meta_val_str_by_index)                         \
	X(core, llama_model_meta_val_str)                                  \
	X(core, llama_vocab_n_tokens)                                      \
	X(core, llama_vocab_is_eog)                                        \
	X(core, llama_vocab_bos)                                           \
	X(core, llama_vocab_eos)                                           \
	X(core, llama_vocab_get_add_bos)                                   \
	X(core, llama_tokenize)                                            \
	X(core, llama_token_to_piece)                                      \
	X(core, llama_detokenize)                                          \
	X(core, llama_log_set)                                             \
	X(core, llama_print_system_info)                                   \
	X(generation, llama_decode)                                        \
	X(generation, llama_set_n_threads)                                 \
	X(generation, llama_set_abort_callback)                            \
	X(generation, llama_sampler_chain_init)                            \
	X(generation, llama_sampler_chain_add)                             \
	X(generation, llama_sampler_init_greedy)                           \
	X(generation, llama_sampler_init_dist)                             \
	X(generation, llama_sampler_init_top_k)                            \
	X(generation, llama_sampler_init_top_p)                            \
	X(generation, llama_sampler_init_min_p)                            \
	X(generation, llama_sampler_init_temp)                             \
	X(generation, llama_sampler_init_penalties)                        \
	X(generation, llama_sampler_sample)                                \
	X(generation, llama_sampler_free)                                  \
	X(generation, llama_memory_clear)                                  \
	X(generation, llama_memory_seq_rm)                                 \
	X(generation, llama_memory_seq_add)                                \
	X(generation, llama_memory_seq_pos_max)                            \
	X(generation, llama_memory_can_shift)                              \
	X(generation, llama_get_logits_ith)                                \
	X(chat_template, llama_chat_apply_template)                        \
	X(chat_template, llama_model_chat_template)                        \
	X(embeddings, llama_set_embeddings)                                \
	X(embeddings, llama_pooling_type)                                  \
	X(embeddings, llama_get_embeddings_seq)                            \
	X(embeddings, llama_get_embeddings_ith)                            \
	X(grammar, llama_sampler_init_grammar)                             \
	X(lora, llama_adapter_lora_init)                                   \
	X(lora, llama_adapter_lora_free)                                   \
	X(lora, llama_set_adapters_lora)                                   \
	X(state, llama_state_save_file)                                    \
	X(state, llama_state_load_file)                                    \
	X(backends, ggml_backend_load_all_from_path)                       \
	X(backends, ggml_backend_dev_count)                                \
	X(backends, ggml_backend_dev_get)                                  \
	X(backends, ggml_backend_dev_name)                                 \
	X(backends, ggml_backend_dev_description)                          \
	X(backends, ggml_backend_dev_memory)                               \
	X(backends, ggml_backend_dev_type)

#define LLAMA_CPP_DECLARE_FN(p_group, p_name) decltype(&p_name) p_name = nullptr;

#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wdeprecated-declarations"
#elif defined(_MSC_VER)
#pragma warning(push)
#pragma warning(disable : 4996)
#endif

// Table of resolved native function pointers. Each member has the exact type of the upstream prototype.
struct LlamaCppFunctions {
	LLAMA_CPP_SYMBOL_TABLE(LLAMA_CPP_DECLARE_FN)
};

#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic pop
#elif defined(_MSC_VER)
#pragma warning(pop)
#endif

class LlamaCppAPILoader {
public:
	static LlamaCppAPILoader &get();

	// Loads llama + ggml companions from the first valid directory (see get_default_search_dirs()).
	// An explicit p_path may be a runtime directory or a path to the llama library itself.
	Error load(const String &p_path = String());
	// Fails with ERR_BUSY while any LlamaCppModel / LlamaCppSession / LlamaCppEmbeddings holds native handles.
	Error unload();

	bool is_loaded() const;
	String get_loaded_path() const;
	String get_loaded_dir() const;
	String get_last_error() const;
	Vector<String> get_last_warnings() const;
	const LlamaCppFunctions &api() const;

	void retain_instance();
	void release_instance();
	int32_t get_active_instance_count() const;

	void set_verbose_logging(bool p_enabled);
	bool is_verbose_logging() const;

	// Static helpers, usable without a loaded runtime.
	static String host_platform_id();
	static String resolve_path(const String &p_path);
	static Vector<String> get_default_search_dirs();
	static String find_library_in_dir(const String &p_dir, const String &p_stem);
	static Vector<String> find_backend_libs_in_dir(const String &p_dir);
	static bool validate_binary_header_for_platform(const String &p_file_path, const String &p_platform, String &r_error, bool p_check_host_arch = false);
	static Dictionary validate_runtime_dir(const String &p_dir, bool p_check_sha256, bool p_probe_symbols = true);
	static Dictionary validate_gguf_file(const String &p_path);
	static String primary_lib_stem();
	static String ggml_stem();
	static String ggml_base_stem();

private:
	LlamaCppAPILoader() = default;

	bool _open_library(const String &p_path, void *&r_handle, String &r_error);
	void *_lookup_symbol(const char *p_name) const;
	void _close_all_handles();
	void _reset_functions();

	LlamaCppFunctions fn;
	void *llama_handle = nullptr;
	void *ggml_handle = nullptr;
	void *ggml_base_handle = nullptr;

	bool loaded = false;
	String loaded_path;
	String loaded_dir;
	String last_error;
	Vector<String> last_warnings;
	bool verbose = false;
	std::atomic<int32_t> active_instances{ 0 };
};
