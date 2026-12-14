/**************************************************************************/
/*  llama_cpp_embeddings.h                                                */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             BLAZIUM ENGINE                             */
/*                          https://blazium.app                           */
/**************************************************************************/

#pragma once

#include "llama_cpp.h"
#include "llama_cpp_model.h"

#include "core/object/ref_counted.h"
#include "core/variant/array.h"
#include "core/variant/variant.h"

// Dedicated embedding context for semantic search, RAG retrieval, and NPC memory lookups.
// Calls are synchronous and must not be used from multiple threads at once.
class LlamaCppEmbeddings : public RefCounted {
	GDCLASS(LlamaCppEmbeddings, RefCounted);

	Ref<LlamaCppModel> model;
	llama_context *ctx = nullptr;
	int32_t context_size = 0;
	int32_t embedding_size = 0;
	LlamaCpp::PoolingType pooling = LlamaCpp::POOLING_MEAN;
	mutable String last_error;

protected:
	static void _bind_methods();

public:
	Error attach_model(const Ref<LlamaCppModel> &p_model, int p_context_size = 2048, int p_threads = 0, LlamaCpp::PoolingType p_pooling_type = LlamaCpp::POOLING_MEAN);
	void detach_model();
	bool is_ready() const;
	int get_embedding_size() const;
	String get_last_error() const;

	PackedFloat32Array embed(const String &p_text, bool p_normalize = true);
	Array embed_batch(const PackedStringArray &p_texts, bool p_normalize = true);

	static float cosine_similarity(const PackedFloat32Array &p_a, const PackedFloat32Array &p_b);

	LlamaCppEmbeddings();
	~LlamaCppEmbeddings();
};
