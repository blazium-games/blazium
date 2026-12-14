/**************************************************************************/
/*  llama_cpp_model.cpp                                                   */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             BLAZIUM ENGINE                             */
/*                          https://blazium.app                           */
/**************************************************************************/

#include "llama_cpp_model.h"

#include "core/object/class_db.h"

namespace {

constexpr int32_t MAX_META_ENTRIES = 512;

String join_errors(const Array &p_errors) {
	String out;
	for (int i = 0; i < p_errors.size(); i++) {
		if (i > 0) {
			out += " ";
		}
		out += String(p_errors[i]);
	}
	return out;
}

} // namespace

LlamaCppModel::LlamaCppModel() {
}

LlamaCppModel::~LlamaCppModel() {
	if (model && attached_contexts.load() == 0) {
		unload();
	}
}

Error LlamaCppModel::load_from_file(const String &p_path, int p_n_gpu_layers, bool p_use_mmap, bool p_use_mlock, LlamaCpp::SplitMode p_split_mode) {
	last_error = String();
	LlamaCppAPILoader &loader = LlamaCppAPILoader::get();
	if (!loader.is_loaded()) {
		last_error = "llama runtime is not loaded. Call LlamaCpp.load_library() first.";
		return ERR_UNAVAILABLE;
	}
	if (attached_contexts.load() > 0) {
		last_error = "Cannot load a new model while sessions or embeddings are attached to this model.";
		return ERR_BUSY;
	}
	if (model) {
		Error unload_err = unload();
		if (unload_err != OK) {
			return unload_err;
		}
	}

	Dictionary validation = LlamaCppAPILoader::validate_gguf_file(p_path);
	if (!(bool)validation["ok"]) {
		last_error = join_errors(validation["errors"]);
		return ERR_FILE_CORRUPT;
	}

	String resolved = LlamaCppAPILoader::resolve_path(p_path);
	const LlamaCppFunctions &f = loader.api();

	llama_model_params params = f.llama_model_default_params();
	params.n_gpu_layers = p_n_gpu_layers;
	params.split_mode = (enum llama_split_mode)(int)p_split_mode;
	if (p_use_mmap && p_use_mlock) {
		params.load_mode = LLAMA_LOAD_MODE_MMAP_MLOCK;
	} else if (p_use_mmap) {
		params.load_mode = LLAMA_LOAD_MODE_MMAP;
	} else if (p_use_mlock) {
		params.load_mode = LLAMA_LOAD_MODE_MLOCK;
	} else {
		params.load_mode = LLAMA_LOAD_MODE_NONE;
	}

	CharString path_utf8 = resolved.utf8();
	model = f.llama_model_load_from_file(path_utf8.get_data(), params);
	if (!model) {
		last_error = vformat("llama failed to load '%s'. The file may be incompatible with this llama build or the device may be out of memory.", resolved.get_file());
		return ERR_CANT_OPEN;
	}

	model_path = resolved;
	loader.retain_instance();
	return OK;
}

Error LlamaCppModel::unload() {
	if (!model) {
		return OK;
	}
	if (attached_contexts.load() > 0) {
		last_error = "Cannot unload the model while sessions or embeddings are attached.";
		return ERR_BUSY;
	}
	LlamaCppAPILoader &loader = LlamaCppAPILoader::get();
	if (loader.is_loaded()) {
		loader.api().llama_model_free(model);
	}
	model = nullptr;
	model_path = String();
	loader.release_instance();
	return OK;
}

bool LlamaCppModel::is_loaded() const {
	return model != nullptr;
}

String LlamaCppModel::get_model_path() const {
	return model_path;
}

String LlamaCppModel::get_last_error() const {
	return last_error;
}

llama_model *LlamaCppModel::get_native() const {
	return model;
}

String LlamaCppModel::get_description() const {
	if (!model) {
		return String();
	}
	char buf[512];
	int32_t n = LlamaCppAPILoader::get().api().llama_model_desc(model, buf, sizeof(buf));
	if (n <= 0) {
		return String();
	}
	return String::utf8(buf, n < (int32_t)sizeof(buf) ? n : (int32_t)sizeof(buf) - 1);
}

int LlamaCppModel::get_embedding_size() const {
	return model ? LlamaCppAPILoader::get().api().llama_model_n_embd(model) : 0;
}

int LlamaCppModel::get_train_context_size() const {
	return model ? LlamaCppAPILoader::get().api().llama_model_n_ctx_train(model) : 0;
}

int LlamaCppModel::get_vocab_size() const {
	if (!model) {
		return 0;
	}
	const LlamaCppFunctions &f = LlamaCppAPILoader::get().api();
	return f.llama_vocab_n_tokens(f.llama_model_get_vocab(model));
}

int LlamaCppModel::get_layer_count() const {
	return model ? LlamaCppAPILoader::get().api().llama_model_n_layer(model) : 0;
}

String LlamaCppModel::get_chat_template(const String &p_name) const {
	if (!model) {
		return String();
	}
	CharString name_utf8 = p_name.utf8();
	const char *tmpl = LlamaCppAPILoader::get().api().llama_model_chat_template(model, p_name.is_empty() ? nullptr : name_utf8.get_data());
	return tmpl ? String::utf8(tmpl) : String();
}

Dictionary LlamaCppModel::get_model_info() const {
	Dictionary info;
	if (!model) {
		return info;
	}
	const LlamaCppFunctions &f = LlamaCppAPILoader::get().api();
	info["path"] = model_path;
	info["description"] = get_description();
	info["size_bytes"] = (int64_t)f.llama_model_size(model);
	info["n_params"] = (int64_t)f.llama_model_n_params(model);
	info["n_embd"] = (int64_t)f.llama_model_n_embd(model);
	info["n_ctx_train"] = (int64_t)f.llama_model_n_ctx_train(model);
	info["n_layer"] = (int64_t)f.llama_model_n_layer(model);
	info["n_head"] = (int64_t)f.llama_model_n_head(model);
	info["n_head_kv"] = (int64_t)f.llama_model_n_head_kv(model);
	info["vocab_size"] = (int64_t)f.llama_vocab_n_tokens(f.llama_model_get_vocab(model));
	info["has_encoder"] = f.llama_model_has_encoder(model);
	info["has_decoder"] = f.llama_model_has_decoder(model);
	info["chat_template"] = get_chat_template();

	Dictionary meta;
	int32_t count = f.llama_model_meta_count(model);
	if (count > MAX_META_ENTRIES) {
		count = MAX_META_ENTRIES;
	}
	char key_buf[256];
	char val_buf[4096];
	for (int32_t i = 0; i < count; i++) {
		int32_t kn = f.llama_model_meta_key_by_index(model, i, key_buf, sizeof(key_buf));
		if (kn < 0) {
			continue;
		}
		String key = String::utf8(key_buf, kn < (int32_t)sizeof(key_buf) ? kn : (int32_t)sizeof(key_buf) - 1);
		int32_t vn = f.llama_model_meta_val_str_by_index(model, i, val_buf, sizeof(val_buf));
		if (vn < 0) {
			continue;
		}
		meta[key] = String::utf8(val_buf, vn < (int32_t)sizeof(val_buf) ? vn : (int32_t)sizeof(val_buf) - 1);
	}
	info["metadata"] = meta;
	return info;
}

Error LlamaCppModel::tokenize_internal(const char *p_text, int32_t p_len, bool p_add_special, bool p_parse_special, Vector<int32_t> &r_tokens) const {
	r_tokens.clear();
	if (!model) {
		return ERR_UNAVAILABLE;
	}
	const LlamaCppFunctions &f = LlamaCppAPILoader::get().api();
	const llama_vocab *vocab = f.llama_model_get_vocab(model);

	int32_t cap = p_len + 16;
	r_tokens.resize(cap);
	int32_t n = f.llama_tokenize(vocab, p_text, p_len, r_tokens.ptrw(), cap, p_add_special, p_parse_special);
	if (n < 0 && n != INT32_MIN) {
		cap = -n;
		r_tokens.resize(cap);
		n = f.llama_tokenize(vocab, p_text, p_len, r_tokens.ptrw(), cap, p_add_special, p_parse_special);
	}
	if (n < 0) {
		r_tokens.clear();
		return ERR_CANT_RESOLVE;
	}
	r_tokens.resize(n);
	return OK;
}

PackedInt32Array LlamaCppModel::tokenize(const String &p_text, bool p_add_special, bool p_parse_special) const {
	PackedInt32Array out;
	if (!model) {
		last_error = "Model is not loaded.";
		return out;
	}
	CharString utf8 = p_text.utf8();
	Vector<int32_t> tokens;
	if (tokenize_internal(utf8.get_data(), (int32_t)utf8.length(), p_add_special, p_parse_special, tokens) != OK) {
		last_error = "Tokenization failed.";
		return out;
	}
	return tokens;
}

String LlamaCppModel::detokenize(const PackedInt32Array &p_tokens, bool p_remove_special, bool p_unparse_special) const {
	if (!model) {
		last_error = "Model is not loaded.";
		return String();
	}
	const LlamaCppFunctions &f = LlamaCppAPILoader::get().api();
	const llama_vocab *vocab = f.llama_model_get_vocab(model);
	int32_t count = (int32_t)p_tokens.size();
	int32_t cap = count * 8 + 64;
	Vector<char> buf;
	buf.resize(cap);
	int32_t n = f.llama_detokenize(vocab, p_tokens.ptr(), count, buf.ptrw(), cap, p_remove_special, p_unparse_special);
	if (n < 0) {
		cap = -n;
		buf.resize(cap);
		n = f.llama_detokenize(vocab, p_tokens.ptr(), count, buf.ptrw(), cap, p_remove_special, p_unparse_special);
	}
	if (n < 0) {
		last_error = "Detokenization failed.";
		return String();
	}
	return String::utf8(buf.ptr(), n);
}

String LlamaCppModel::token_to_text(int32_t p_token, bool p_special) const {
	if (!model) {
		return String();
	}
	const LlamaCppFunctions &f = LlamaCppAPILoader::get().api();
	const llama_vocab *vocab = f.llama_model_get_vocab(model);
	char buf[256];
	int32_t n = f.llama_token_to_piece(vocab, p_token, buf, sizeof(buf), 0, p_special);
	if (n < 0) {
		return String();
	}
	return String::utf8(buf, n < (int32_t)sizeof(buf) ? n : (int32_t)sizeof(buf) - 1);
}

bool LlamaCppModel::vocab_adds_bos() const {
	if (!model) {
		return false;
	}
	const LlamaCppFunctions &f = LlamaCppAPILoader::get().api();
	return f.llama_vocab_get_add_bos(f.llama_model_get_vocab(model));
}

Error LlamaCppModel::apply_chat_template_internal(const Vector<String> &p_roles, const Vector<String> &p_contents, bool p_add_generation_prompt, const String &p_custom_template, String &r_output) const {
	r_output = String();
	if (!model) {
		last_error = "Model is not loaded.";
		return ERR_UNAVAILABLE;
	}
	if (p_roles.size() != p_contents.size()) {
		last_error = "Chat messages must have matching role and content entries.";
		return ERR_INVALID_PARAMETER;
	}
	String tmpl_source = p_custom_template.is_empty() ? get_chat_template() : p_custom_template;
	if (tmpl_source.is_empty()) {
		last_error = "The model has no chat template. Pass custom_template to apply_chat_template().";
		return ERR_UNAVAILABLE;
	}

	const LlamaCppFunctions &f = LlamaCppAPILoader::get().api();
	CharString tmpl_utf8 = tmpl_source.utf8();

	Vector<CharString> role_store;
	Vector<CharString> content_store;
	int64_t total_chars = 0;
	for (int i = 0; i < p_roles.size(); i++) {
		role_store.push_back(p_roles[i].utf8());
		content_store.push_back(p_contents[i].utf8());
		total_chars += content_store[i].length() + role_store[i].length();
	}

	Vector<llama_chat_message> messages;
	messages.resize(p_roles.size());
	for (int i = 0; i < p_roles.size(); i++) {
		messages.ptrw()[i].role = role_store[i].get_data();
		messages.ptrw()[i].content = content_store[i].get_data();
	}

	int64_t cap = total_chars * 2 + 1024;
	Vector<char> buf;
	buf.resize(cap);
	int32_t n = f.llama_chat_apply_template(tmpl_utf8.get_data(), messages.ptr(), (size_t)messages.size(), p_add_generation_prompt, buf.ptrw(), (int32_t)cap);
	if (n < 0) {
		last_error = "The chat template could not be applied. The template may be unsupported by this llama build; pass a supported custom_template.";
		return ERR_INVALID_DATA;
	}
	if (n > cap) {
		buf.resize(n + 1);
		n = f.llama_chat_apply_template(tmpl_utf8.get_data(), messages.ptr(), (size_t)messages.size(), p_add_generation_prompt, buf.ptrw(), (int32_t)buf.size());
		if (n < 0) {
			last_error = "The chat template could not be applied on the second pass.";
			return ERR_INVALID_DATA;
		}
	}
	r_output = String::utf8(buf.ptr(), n);
	return OK;
}

String LlamaCppModel::apply_chat_template(const Array &p_messages, bool p_add_generation_prompt, const String &p_custom_template) const {
	Vector<String> roles;
	Vector<String> contents;
	for (int i = 0; i < p_messages.size(); i++) {
		Dictionary msg = p_messages[i];
		roles.push_back(String(msg.get("role", "user")));
		contents.push_back(String(msg.get("content", "")));
	}
	String out;
	apply_chat_template_internal(roles, contents, p_add_generation_prompt, p_custom_template, out);
	return out;
}

void LlamaCppModel::retain_context() {
	attached_contexts.fetch_add(1);
}

void LlamaCppModel::release_context() {
	attached_contexts.fetch_sub(1);
}

int32_t LlamaCppModel::get_attached_context_count() const {
	return attached_contexts.load();
}

void LlamaCppModel::_bind_methods() {
	ClassDB::bind_method(D_METHOD("load_from_file", "path", "n_gpu_layers", "use_mmap", "use_mlock", "split_mode"), &LlamaCppModel::load_from_file, DEFVAL(-1), DEFVAL(true), DEFVAL(false), DEFVAL(LlamaCpp::SPLIT_LAYER));
	ClassDB::bind_method(D_METHOD("unload"), &LlamaCppModel::unload);
	ClassDB::bind_method(D_METHOD("is_loaded"), &LlamaCppModel::is_loaded);
	ClassDB::bind_method(D_METHOD("get_model_path"), &LlamaCppModel::get_model_path);
	ClassDB::bind_method(D_METHOD("get_last_error"), &LlamaCppModel::get_last_error);
	ClassDB::bind_method(D_METHOD("get_description"), &LlamaCppModel::get_description);
	ClassDB::bind_method(D_METHOD("get_embedding_size"), &LlamaCppModel::get_embedding_size);
	ClassDB::bind_method(D_METHOD("get_train_context_size"), &LlamaCppModel::get_train_context_size);
	ClassDB::bind_method(D_METHOD("get_vocab_size"), &LlamaCppModel::get_vocab_size);
	ClassDB::bind_method(D_METHOD("get_layer_count"), &LlamaCppModel::get_layer_count);
	ClassDB::bind_method(D_METHOD("get_model_info"), &LlamaCppModel::get_model_info);
	ClassDB::bind_method(D_METHOD("get_chat_template", "name"), &LlamaCppModel::get_chat_template, DEFVAL(String()));
	ClassDB::bind_method(D_METHOD("tokenize", "text", "add_special", "parse_special"), &LlamaCppModel::tokenize, DEFVAL(true), DEFVAL(true));
	ClassDB::bind_method(D_METHOD("detokenize", "tokens", "remove_special", "unparse_special"), &LlamaCppModel::detokenize, DEFVAL(false), DEFVAL(true));
	ClassDB::bind_method(D_METHOD("apply_chat_template", "messages", "add_generation_prompt", "custom_template"), &LlamaCppModel::apply_chat_template, DEFVAL(true), DEFVAL(String()));
}
