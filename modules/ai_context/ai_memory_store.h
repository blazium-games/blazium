/**************************************************************************/
/*  ai_memory_store.h                                                     */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             BLAZIUM ENGINE                             */
/*                          https://blazium.app                           */
/**************************************************************************/

#pragma once

#include "core/object/object_id.h"
#include "core/object/ref_counted.h"
#include "core/os/mutex.h"
#include "core/templates/hash_map.h"
#include "core/variant/callable.h"
#include "core/variant/type_info.h"

// Namespaced long-term memory for NPCs and saves: facts (upsert by key), episodes (summaries of past turns) and
// working notes. Retrieval blends cosine similarity over embeddings with BM25 lexical scoring, plus recency and
// importance. Embeddings come from an attached provider (for example LlamaCppEmbeddings) or a callable, and fall
// back to a deterministic hashed n-gram embedder so retrieval works with no model loaded.
class AIMemoryStore : public RefCounted {
	GDCLASS(AIMemoryStore, RefCounted);

public:
	enum MemoryKind {
		MEMORY_KIND_ANY = -1,
		MEMORY_KIND_FACT = 0,
		MEMORY_KIND_EPISODE = 1,
		MEMORY_KIND_WORKING = 2,
	};

	enum StorageBackend {
		STORAGE_BACKEND_FILE = 0,
		STORAGE_BACKEND_SQLITE3 = 1,
	};

private:
	struct Entry {
		int64_t id = 0;
		String namespace_id;
		String fact_key;
		int kind = MEMORY_KIND_EPISODE;
		String text;
		PackedStringArray tags;
		float importance = 0.5f;
		bool pinned = false;
		int64_t created_at = 0;
		int64_t accessed_at = 0;
		int32_t access_count = 0;
		PackedFloat32Array embedding;
	};

	struct Hit {
		float score = 0.0f;
		float lexical = 0.0f;
		float vector_score = 0.0f;
		int64_t id = 0;
		bool operator<(const Hit &p_other) const { return score > p_other.score; }
	};

	mutable Mutex mutex;
	HashMap<int64_t, Entry> entries;
	int64_t next_id = 1;
	int max_entries = 10000;
	float dedup_threshold = 0.0f;
	int fallback_dim = 128;
	StorageBackend backend = STORAGE_BACKEND_FILE;
	String db_path;
	String last_error;

	ObjectID provider_id;
	Callable embed_callable;
	String embedding_model_id;

	static int64_t _now();
	static Vector<String> _tokenize(const String &p_text);
	static float _cosine(const PackedFloat32Array &p_a, const PackedFloat32Array &p_b);
	static PackedFloat32Array _hash_embed(const String &p_text, int p_dim);
	static void _normalize(PackedFloat32Array &r_vec);
	static Dictionary _entry_to_dict(const Entry &p_entry);
	static bool _entry_from_dict(const Dictionary &p_dict, Entry &r_entry);
	static String _escape_fts_token(const String &p_token);

	PackedFloat32Array _embed_locked(const String &p_text) const;
	PackedFloat32Array _embed_fallback_locked(const String &p_text) const;
	int64_t _add_locked(const String &p_text, int p_kind, const PackedStringArray &p_tags, float p_importance, const String &p_namespace_id, bool p_pinned, PackedFloat32Array p_embedding, const String &p_fact_key = String());
	int64_t _upsert_locked(const String &p_fact_key, const String &p_text, const PackedStringArray &p_tags, float p_importance, const String &p_namespace_id, bool p_pinned);
	int _evict_locked(int p_max_entries, const String &p_namespace_id);
	Error _save_file_locked(const String &p_path);
	Error _load_file_locked(const String &p_path);
	Error _save_sqlite_locked(const String &p_path);
	Error _load_sqlite_locked(const String &p_path);
	Array _search_fts_locked(const String &p_query, int p_top_k, const String &p_namespace_id);

protected:
	static void _bind_methods();

public:
	static bool is_sqlite3_available();

	// Embedding provider.
	void set_embedding_provider(Object *p_provider, const String &p_model_id = "");
	void set_embedding_callable(const Callable &p_fn, const String &p_model_id = "");
	void clear_embedding_provider();
	bool has_embedding_provider() const;
	String get_embedding_model_id() const;
	int get_embedding_dimension() const;
	bool has_dimension_mismatch() const;
	int reindex_embeddings();

	// Write API.
	int64_t add_memory(const String &p_text, int p_kind = MEMORY_KIND_EPISODE, const PackedStringArray &p_tags = PackedStringArray(), float p_importance = 0.5f, const String &p_namespace_id = "default", bool p_pinned = false, const PackedFloat32Array &p_embedding = PackedFloat32Array());
	PackedInt64Array add_memories_batch(const Array &p_entries);
	int64_t upsert_fact(const String &p_fact_key, const String &p_text, const PackedStringArray &p_tags = PackedStringArray(), float p_importance = 0.8f, const String &p_namespace_id = "default", bool p_pinned = false);
	void set_dedup_threshold(float p_cosine_threshold = 0.0f);
	float get_dedup_threshold() const;
	int64_t summarize_episodes(int p_max_episodes, const Callable &p_summarizer, const String &p_namespace_id = "default");
	int evict_to_limit(int p_max_entries, const String &p_namespace_id = "");
	bool remove_memory(int64_t p_id);
	int clear(const String &p_namespace_id = "");
	void set_max_entries(int p_max_entries);
	int get_max_entries() const;

	// Read API. An empty namespace_id searches every namespace.
	Array query(const String &p_query_text, int p_top_k = 5, int p_kind_filter = MEMORY_KIND_ANY, const PackedStringArray &p_required_tags = PackedStringArray(), const String &p_namespace_id = "default", float p_vector_weight = 0.7f, float p_recency_weight = 0.15f, float p_importance_weight = 0.15f);
	Array get_pinned(const String &p_namespace_id = "default") const;
	Dictionary get_entry(int64_t p_id) const;
	int get_count(const String &p_namespace_id = "") const;

	// Persistence.
	Error set_storage_backend(StorageBackend p_backend);
	StorageBackend get_storage_backend() const;
	Error save(const String &p_path);
	Error load(const String &p_path);
	Array search_text_fts(const String &p_query, int p_top_k = 5, const String &p_namespace_id = "");
	String export_json(const String &p_namespace_id = "") const;
	int import_json(const String &p_json_text);
	String get_last_error() const;

	AIMemoryStore();
	~AIMemoryStore();
};

VARIANT_ENUM_CAST(AIMemoryStore::MemoryKind);
VARIANT_ENUM_CAST(AIMemoryStore::StorageBackend);
