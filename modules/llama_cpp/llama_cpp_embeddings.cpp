/**************************************************************************/
/*  llama_cpp_embeddings.cpp                                              */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             BLAZIUM ENGINE                             */
/*                          https://blazium.app                           */
/**************************************************************************/

#include "llama_cpp_embeddings.h"

#include "core/object/class_db.h"

#include <cmath>
#include <thread>

LlamaCppEmbeddings::LlamaCppEmbeddings() {
}

LlamaCppEmbeddings::~LlamaCppEmbeddings() {
	detach_model();
}

Error LlamaCppEmbeddings::attach_model(const Ref<LlamaCppModel> &p_model, int p_context_size, int p_threads, LlamaCpp::PoolingType p_pooling_type) {
	detach_model();
	last_error = String();

	LlamaCppAPILoader &loader = LlamaCppAPILoader::get();
	if (!loader.is_loaded()) {
		last_error = "llama runtime is not loaded. Call LlamaCpp.load_library() first.";
		return ERR_UNAVAILABLE;
	}
	if (p_model.is_null() || !p_model->is_loaded()) {
		last_error = "The model is not loaded.";
		return ERR_INVALID_PARAMETER;
	}
	if (p_context_size < 8) {
		last_error = "Embedding context_size must be at least 8 tokens.";
		return ERR_INVALID_PARAMETER;
	}

	const LlamaCppFunctions &f = loader.api();
	int threads = p_threads > 0 ? p_threads : (int)std::thread::hardware_concurrency();
	if (threads <= 0) {
		threads = 4;
	}

	llama_context_params params = f.llama_context_default_params();
	params.n_ctx = (uint32_t)p_context_size;
	params.n_batch = (uint32_t)p_context_size;
	params.n_ubatch = (uint32_t)p_context_size;
	params.n_seq_max = 1;
	params.n_threads = threads;
	params.n_threads_batch = threads;
	params.embeddings = true;
	params.pooling_type = (enum llama_pooling_type)(int)p_pooling_type;

	ctx = f.llama_init_from_model(p_model->get_native(), params);
	if (!ctx) {
		last_error = "llama failed to create an embedding context (out of memory or unsupported model).";
		return ERR_CANT_CREATE;
	}

	model = p_model;
	model->retain_context();
	loader.retain_instance();
	pooling = p_pooling_type;
	context_size = (int32_t)f.llama_n_ctx(ctx);
	embedding_size = f.llama_model_n_embd(model->get_native());
	return OK;
}

void LlamaCppEmbeddings::detach_model() {
	if (ctx) {
		LlamaCppAPILoader &loader = LlamaCppAPILoader::get();
		if (loader.is_loaded()) {
			loader.api().llama_free(ctx);
		}
		ctx = nullptr;
		loader.release_instance();
	}
	if (model.is_valid()) {
		model->release_context();
		model.unref();
	}
	context_size = 0;
	embedding_size = 0;
}

bool LlamaCppEmbeddings::is_ready() const {
	return ctx != nullptr && model.is_valid() && model->is_loaded();
}

int LlamaCppEmbeddings::get_embedding_size() const {
	return embedding_size;
}

String LlamaCppEmbeddings::get_last_error() const {
	return last_error;
}

PackedFloat32Array LlamaCppEmbeddings::embed(const String &p_text, bool p_normalize) {
	PackedFloat32Array out;
	if (!is_ready()) {
		last_error = "Embeddings are not attached to a loaded model.";
		return out;
	}
	last_error = String();

	Vector<int32_t> tokens;
	CharString utf8 = p_text.utf8();
	if (model->tokenize_internal(utf8.get_data(), (int32_t)utf8.length(), true, true, tokens) != OK || tokens.is_empty()) {
		last_error = "Text produced no tokens.";
		return out;
	}
	if (tokens.size() > context_size) {
		last_error = vformat("Text has %d tokens, which exceeds the embedding context size of %d.", tokens.size(), context_size);
		return out;
	}

	const LlamaCppFunctions &f = LlamaCppAPILoader::get().api();
	f.llama_memory_clear(f.llama_get_memory(ctx), true);

	llama_batch batch = {};
	batch.n_tokens = (int32_t)tokens.size();
	batch.token = tokens.ptrw();
	int32_t ret = f.llama_decode(ctx, batch);
	if (ret != 0) {
		last_error = vformat("llama_decode failed for the embedding input (code %d).", ret);
		return out;
	}

	const float *src = nullptr;
	if (f.llama_pooling_type(ctx) == LLAMA_POOLING_TYPE_NONE) {
		src = f.llama_get_embeddings_ith(ctx, (int32_t)tokens.size() - 1);
	} else {
		src = f.llama_get_embeddings_seq(ctx, 0);
	}
	if (!src || embedding_size <= 0) {
		last_error = "The model did not return embeddings for the configured pooling type.";
		return out;
	}

	out.resize(embedding_size);
	float *dst = out.ptrw();
	double norm_sq = 0.0;
	for (int i = 0; i < embedding_size; i++) {
		dst[i] = src[i];
		norm_sq += (double)src[i] * (double)src[i];
	}
	if (p_normalize && norm_sq > 0.0) {
		float inv = (float)(1.0 / std::sqrt(norm_sq));
		for (int i = 0; i < embedding_size; i++) {
			dst[i] *= inv;
		}
	}
	return out;
}

Array LlamaCppEmbeddings::embed_batch(const PackedStringArray &p_texts, bool p_normalize) {
	Array out;
	for (int i = 0; i < p_texts.size(); i++) {
		out.push_back(embed(p_texts[i], p_normalize));
	}
	return out;
}

float LlamaCppEmbeddings::cosine_similarity(const PackedFloat32Array &p_a, const PackedFloat32Array &p_b) {
	if (p_a.size() != p_b.size() || p_a.is_empty()) {
		return 0.0f;
	}
	double dot = 0.0;
	double na = 0.0;
	double nb = 0.0;
	const float *a = p_a.ptr();
	const float *b = p_b.ptr();
	for (int i = 0; i < p_a.size(); i++) {
		dot += (double)a[i] * (double)b[i];
		na += (double)a[i] * (double)a[i];
		nb += (double)b[i] * (double)b[i];
	}
	if (na <= 0.0 || nb <= 0.0) {
		return 0.0f;
	}
	return (float)(dot / (std::sqrt(na) * std::sqrt(nb)));
}

void LlamaCppEmbeddings::_bind_methods() {
	ClassDB::bind_method(D_METHOD("attach_model", "model", "context_size", "threads", "pooling_type"), &LlamaCppEmbeddings::attach_model, DEFVAL(2048), DEFVAL(0), DEFVAL(LlamaCpp::POOLING_MEAN));
	ClassDB::bind_method(D_METHOD("detach_model"), &LlamaCppEmbeddings::detach_model);
	ClassDB::bind_method(D_METHOD("is_ready"), &LlamaCppEmbeddings::is_ready);
	ClassDB::bind_method(D_METHOD("get_embedding_size"), &LlamaCppEmbeddings::get_embedding_size);
	ClassDB::bind_method(D_METHOD("get_last_error"), &LlamaCppEmbeddings::get_last_error);
	ClassDB::bind_method(D_METHOD("embed", "text", "normalize"), &LlamaCppEmbeddings::embed, DEFVAL(true));
	ClassDB::bind_method(D_METHOD("embed_batch", "texts", "normalize"), &LlamaCppEmbeddings::embed_batch, DEFVAL(true));
	ClassDB::bind_static_method("LlamaCppEmbeddings", D_METHOD("cosine_similarity", "a", "b"), &LlamaCppEmbeddings::cosine_similarity);
}
