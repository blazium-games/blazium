/**************************************************************************/
/*  ai_memory_store.cpp                                                   */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             BLAZIUM ENGINE                             */
/*                          https://blazium.app                           */
/**************************************************************************/

#include "ai_memory_store.h"

#include "core/config/project_settings.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/json.h"
#include "core/object/class_db.h"
#include "core/object/object.h"
#include "core/os/time.h"

#ifdef AI_CONTEXT_SQLITE3_ENABLED
#include "modules/sqlite3/thirdparty/sqlite/sqlite3.h"
#endif

#include <cmath>
#include <cstring>

static constexpr int AI_MEMORY_SCHEMA_VERSION = 1;
static const char *AI_MEMORY_FORMAT_ID = "blazium_ai_memory";
static const char *AI_FALLBACK_MODEL_ID = "hash_ngram_v1";
static const char *AI_DEFAULT_NAMESPACE = "default";
static constexpr float AI_BM25_K1 = 1.2f;
static constexpr float AI_BM25_B = 0.75f;

namespace {

struct Candidate {
	double priority = 0.0;
	int64_t id = 0;
	bool operator<(const Candidate &p_other) const {
		return priority < p_other.priority || (priority == p_other.priority && id < p_other.id);
	}
};

bool ns_matches(const String &p_entry_ns, const String &p_filter) {
	return p_filter.is_empty() || p_entry_ns == p_filter;
}

Error replace_file(const String &p_tmp, const String &p_dst) {
	if (FileAccess::exists(p_dst)) {
		(void)DirAccess::remove_absolute(p_dst);
	}
	return DirAccess::rename_absolute(p_tmp, p_dst);
}

PackedStringArray to_packed_tags(const Variant &p_value) {
	PackedStringArray out;
	if (p_value.get_type() == Variant::PACKED_STRING_ARRAY) {
		out = p_value;
	} else if (p_value.get_type() == Variant::ARRAY) {
		Array arr = p_value;
		for (int i = 0; i < arr.size(); i++) {
			out.push_back(String(arr[i]));
		}
	}
	return out;
}

Array packed_tags_to_array(const PackedStringArray &p_tags) {
	Array arr;
	for (const String &t : p_tags) {
		arr.push_back(t);
	}
	return arr;
}

#ifdef AI_CONTEXT_SQLITE3_ENABLED
bool sqlite_exec(sqlite3 *p_db, const char *p_sql, String &r_err) {
	char *msg = nullptr;
	int rc = sqlite3_exec(p_db, p_sql, nullptr, nullptr, &msg);
	if (rc != SQLITE_OK) {
		r_err = msg ? String::utf8(msg) : String("sqlite exec failed");
		sqlite3_free(msg);
		return false;
	}
	return true;
}

String column_text(sqlite3_stmt *p_stmt, int p_col) {
	if (sqlite3_column_type(p_stmt, p_col) == SQLITE_NULL) {
		return String();
	}
	const unsigned char *t = sqlite3_column_text(p_stmt, p_col);
	int n = sqlite3_column_bytes(p_stmt, p_col);
	return t ? String::utf8((const char *)t, n) : String();
}
#endif

} // namespace

int64_t AIMemoryStore::_now() {
	return (int64_t)Time::get_singleton()->get_unix_time_from_system();
}

Vector<String> AIMemoryStore::_tokenize(const String &p_text) {
	Vector<String> out;
	const String lower = p_text.to_lower();
	String current;
	for (int i = 0; i < lower.length(); i++) {
		const char32_t c = lower[i];
		const bool word_char = (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || c >= 128;
		if (word_char) {
			current += String::chr(c);
		} else if (!current.is_empty()) {
			out.push_back(current);
			current = String();
		}
	}
	if (!current.is_empty()) {
		out.push_back(current);
	}
	return out;
}

static uint32_t fnv1a(const CharString &p_bytes) {
	uint32_t h = 2166136261u;
	const char *d = p_bytes.get_data();
	for (int i = 0; i < p_bytes.length(); i++) {
		h ^= (uint8_t)d[i];
		h *= 16777619u;
	}
	return h;
}

void AIMemoryStore::_normalize(PackedFloat32Array &r_vec) {
	double sum = 0.0;
	const int n = r_vec.size();
	float *w = r_vec.ptrw();
	for (int i = 0; i < n; i++) {
		sum += (double)w[i] * (double)w[i];
	}
	if (sum <= 0.0) {
		return;
	}
	const double inv = 1.0 / std::sqrt(sum);
	for (int i = 0; i < n; i++) {
		w[i] = (float)(w[i] * inv);
	}
}

PackedFloat32Array AIMemoryStore::_hash_embed(const String &p_text, int p_dim) {
	PackedFloat32Array v;
	v.resize(p_dim);
	v.fill(0.0f);
	if (p_dim <= 0) {
		return v;
	}
	float *w = v.ptrw();
	const Vector<String> toks = _tokenize(p_text);
	for (int i = 0; i < toks.size(); i++) {
		const uint32_t h = fnv1a(toks[i].utf8());
		w[h % (uint32_t)p_dim] += (h & 0x80000000u) ? -1.0f : 1.0f;
		if (i + 1 < toks.size()) {
			const uint32_t hb = fnv1a((toks[i] + " " + toks[i + 1]).utf8());
			w[hb % (uint32_t)p_dim] += ((hb & 0x80000000u) ? -0.5f : 0.5f);
		}
	}
	_normalize(v);
	return v;
}

float AIMemoryStore::_cosine(const PackedFloat32Array &p_a, const PackedFloat32Array &p_b) {
	if (p_a.is_empty() || p_a.size() != p_b.size()) {
		return 0.0f;
	}
	const float *a = p_a.ptr();
	const float *b = p_b.ptr();
	double dot = 0.0, na = 0.0, nb = 0.0;
	for (int i = 0; i < p_a.size(); i++) {
		dot += (double)a[i] * b[i];
		na += (double)a[i] * a[i];
		nb += (double)b[i] * b[i];
	}
	if (na <= 0.0 || nb <= 0.0) {
		return 0.0f;
	}
	return (float)(dot / (std::sqrt(na) * std::sqrt(nb)));
}

Dictionary AIMemoryStore::_entry_to_dict(const Entry &p_entry) {
	Dictionary d;
	d["id"] = p_entry.id;
	d["namespace_id"] = p_entry.namespace_id;
	d["fact_key"] = p_entry.fact_key;
	d["kind"] = p_entry.kind;
	d["text"] = p_entry.text;
	d["tags"] = p_entry.tags;
	d["importance"] = p_entry.importance;
	d["pinned"] = p_entry.pinned;
	d["created_at"] = p_entry.created_at;
	d["accessed_at"] = p_entry.accessed_at;
	d["access_count"] = p_entry.access_count;
	return d;
}

bool AIMemoryStore::_entry_from_dict(const Dictionary &p_dict, Entry &r_entry) {
	if (!p_dict.has("text")) {
		return false;
	}
	r_entry.id = (int64_t)(double)p_dict.get("id", 0);
	r_entry.namespace_id = String(p_dict.get("namespace_id", AI_DEFAULT_NAMESPACE));
	if (r_entry.namespace_id.is_empty()) {
		r_entry.namespace_id = AI_DEFAULT_NAMESPACE;
	}
	r_entry.fact_key = String(p_dict.get("fact_key", ""));
	r_entry.kind = (int)(double)p_dict.get("kind", MEMORY_KIND_EPISODE);
	r_entry.text = String(p_dict.get("text", ""));
	r_entry.tags = to_packed_tags(p_dict.get("tags", Array()));
	r_entry.importance = (float)(double)p_dict.get("importance", 0.5);
	r_entry.pinned = (bool)p_dict.get("pinned", false);
	r_entry.created_at = (int64_t)(double)p_dict.get("created_at", 0);
	r_entry.accessed_at = (int64_t)(double)p_dict.get("accessed_at", 0);
	r_entry.access_count = (int32_t)(double)p_dict.get("access_count", 0);
	return true;
}

String AIMemoryStore::_escape_fts_token(const String &p_token) {
	return "\"" + p_token.replace("\"", "\"\"") + "\"";
}

bool AIMemoryStore::is_sqlite3_available() {
#ifdef AI_CONTEXT_SQLITE3_ENABLED
	return true;
#else
	return false;
#endif
}

PackedFloat32Array AIMemoryStore::_embed_fallback_locked(const String &p_text) const {
	return _hash_embed(p_text, fallback_dim);
}

PackedFloat32Array AIMemoryStore::_embed_locked(const String &p_text) const {
	if (provider_id.is_valid()) {
		Object *obj = ObjectDB::get_instance(provider_id);
		if (obj && obj->has_method("embed")) {
			Variant r = obj->call("embed", p_text, true);
			if (r.get_type() == Variant::PACKED_FLOAT32_ARRAY) {
				return r;
			}
		}
	}
	if (embed_callable.is_valid()) {
		Variant r = embed_callable.call(p_text);
		if (r.get_type() == Variant::PACKED_FLOAT32_ARRAY) {
			return r;
		}
	}
	return _embed_fallback_locked(p_text);
}

void AIMemoryStore::set_embedding_provider(Object *p_provider, const String &p_model_id) {
	MutexLock lock(mutex);
	provider_id = p_provider ? p_provider->get_instance_id() : ObjectID();
	embed_callable = Callable();
	embedding_model_id = p_model_id;
}

void AIMemoryStore::set_embedding_callable(const Callable &p_fn, const String &p_model_id) {
	MutexLock lock(mutex);
	provider_id = ObjectID();
	embed_callable = p_fn;
	embedding_model_id = p_model_id;
}

void AIMemoryStore::clear_embedding_provider() {
	MutexLock lock(mutex);
	provider_id = ObjectID();
	embed_callable = Callable();
	embedding_model_id = String();
}

bool AIMemoryStore::has_embedding_provider() const {
	MutexLock lock(mutex);
	return provider_id.is_valid() || embed_callable.is_valid();
}

String AIMemoryStore::get_embedding_model_id() const {
	MutexLock lock(mutex);
	if (!embedding_model_id.is_empty()) {
		return embedding_model_id;
	}
	return AI_FALLBACK_MODEL_ID;
}

int AIMemoryStore::get_embedding_dimension() const {
	MutexLock lock(mutex);
	return _embed_locked("dimension probe").size();
}

bool AIMemoryStore::has_dimension_mismatch() const {
	MutexLock lock(mutex);
	const int dim = _embed_locked("dimension probe").size();
	for (const KeyValue<int64_t, Entry> &E : entries) {
		if (E.value.embedding.size() != dim) {
			return true;
		}
	}
	return false;
}

int AIMemoryStore::reindex_embeddings() {
	MutexLock lock(mutex);
	int count = 0;
	for (KeyValue<int64_t, Entry> &E : entries) {
		E.value.embedding = _embed_locked(E.value.text);
		count++;
	}
	return count;
}

int64_t AIMemoryStore::_add_locked(const String &p_text, int p_kind, const PackedStringArray &p_tags, float p_importance, const String &p_namespace_id, bool p_pinned, PackedFloat32Array p_embedding, const String &p_fact_key) {
	if (p_text.strip_edges().is_empty()) {
		last_error = "Memory text must not be empty.";
		return -1;
	}
	const String ns = p_namespace_id.is_empty() ? String(AI_DEFAULT_NAMESPACE) : p_namespace_id;
	const float importance = CLAMP(p_importance, 0.0f, 1.0f);
	PackedFloat32Array emb = p_embedding.is_empty() ? _embed_locked(p_text) : p_embedding;
	const int64_t now = _now();

	if (dedup_threshold > 0.0f && p_fact_key.is_empty() && !emb.is_empty()) {
		for (KeyValue<int64_t, Entry> &E : entries) {
			Entry &e = E.value;
			if (e.namespace_id != ns || e.kind != p_kind || e.embedding.size() != emb.size()) {
				continue;
			}
			if (_cosine(e.embedding, emb) >= dedup_threshold) {
				e.importance = MAX(e.importance, importance);
				e.accessed_at = now;
				e.access_count++;
				return e.id;
			}
		}
	}

	Entry e;
	e.id = next_id++;
	e.namespace_id = ns;
	e.fact_key = p_fact_key;
	e.kind = p_kind;
	e.text = p_text;
	e.tags = p_tags;
	e.importance = importance;
	e.pinned = p_pinned;
	e.created_at = now;
	e.accessed_at = now;
	e.access_count = 0;
	e.embedding = emb;
	entries[e.id] = e;

	if (max_entries > 0 && (int)entries.size() > max_entries) {
		_evict_locked(max_entries, String());
	}
	return e.id;
}

int64_t AIMemoryStore::_upsert_locked(const String &p_fact_key, const String &p_text, const PackedStringArray &p_tags, float p_importance, const String &p_namespace_id, bool p_pinned) {
	if (p_fact_key.is_empty()) {
		last_error = "fact_key must not be empty.";
		return -1;
	}
	const String ns = p_namespace_id.is_empty() ? String(AI_DEFAULT_NAMESPACE) : p_namespace_id;
	for (KeyValue<int64_t, Entry> &E : entries) {
		Entry &e = E.value;
		if (e.namespace_id == ns && e.kind == MEMORY_KIND_FACT && e.fact_key == p_fact_key) {
			e.text = p_text;
			e.tags = p_tags;
			e.importance = CLAMP(p_importance, 0.0f, 1.0f);
			e.pinned = p_pinned;
			e.accessed_at = _now();
			e.embedding = _embed_locked(p_text);
			return e.id;
		}
	}
	return _add_locked(p_text, MEMORY_KIND_FACT, p_tags, p_importance, ns, p_pinned, PackedFloat32Array(), p_fact_key);
}

int AIMemoryStore::_evict_locked(int p_max_entries, const String &p_namespace_id) {
	if (p_max_entries < 0) {
		return 0;
	}
	int total = 0;
	Vector<Candidate> candidates;
	const int64_t now = _now();
	for (const KeyValue<int64_t, Entry> &E : entries) {
		const Entry &e = E.value;
		if (!ns_matches(e.namespace_id, p_namespace_id)) {
			continue;
		}
		total++;
		if (e.pinned) {
			continue;
		}
		const double age_days = MAX(0.0, (double)(now - e.accessed_at) / 86400.0);
		Candidate c;
		c.priority = (double)e.importance + 0.5 / (1.0 + age_days) + MIN(e.access_count, 20) * 0.01;
		c.id = e.id;
		candidates.push_back(c);
	}
	if (total <= p_max_entries) {
		return 0;
	}
	candidates.sort();
	const int to_remove = MIN(total - p_max_entries, candidates.size());
	for (int i = 0; i < to_remove; i++) {
		entries.erase(candidates[i].id);
	}
	return to_remove;
}

int64_t AIMemoryStore::add_memory(const String &p_text, int p_kind, const PackedStringArray &p_tags, float p_importance, const String &p_namespace_id, bool p_pinned, const PackedFloat32Array &p_embedding) {
	MutexLock lock(mutex);
	return _add_locked(p_text, p_kind, p_tags, p_importance, p_namespace_id, p_pinned, p_embedding);
}

PackedInt64Array AIMemoryStore::add_memories_batch(const Array &p_entries) {
	MutexLock lock(mutex);
	PackedInt64Array ids;

	// Use the provider's batch call when available so GPU/CPU embedders process all texts in one go.
	Array texts;
	Vector<Dictionary> dicts;
	for (int i = 0; i < p_entries.size(); i++) {
		Dictionary d = p_entries[i];
		dicts.push_back(d);
		texts.push_back(String(d.get("text", "")));
	}

	Array batch_vectors;
	bool have_batch = false;
	if (provider_id.is_valid() && !texts.is_empty()) {
		Object *obj = ObjectDB::get_instance(provider_id);
		if (obj && obj->has_method("embed_batch")) {
			Variant r = obj->call("embed_batch", texts, true);
			if (r.get_type() == Variant::ARRAY) {
				batch_vectors = r;
				have_batch = batch_vectors.size() == texts.size();
			}
		}
	}

	for (int i = 0; i < dicts.size(); i++) {
		const Dictionary &d = dicts[i];
		PackedFloat32Array emb;
		if (have_batch && batch_vectors[i].get_type() == Variant::PACKED_FLOAT32_ARRAY) {
			emb = batch_vectors[i];
		}
		const int kind = (int)(double)d.get("kind", MEMORY_KIND_EPISODE);
		ids.push_back(_add_locked(String(d.get("text", "")), kind, to_packed_tags(d.get("tags", Array())), (float)(double)d.get("importance", 0.5), String(d.get("namespace_id", AI_DEFAULT_NAMESPACE)), (bool)d.get("pinned", false), emb));
	}
	return ids;
}

int64_t AIMemoryStore::upsert_fact(const String &p_fact_key, const String &p_text, const PackedStringArray &p_tags, float p_importance, const String &p_namespace_id, bool p_pinned) {
	MutexLock lock(mutex);
	return _upsert_locked(p_fact_key, p_text, p_tags, p_importance, p_namespace_id, p_pinned);
}

void AIMemoryStore::set_dedup_threshold(float p_cosine_threshold) {
	MutexLock lock(mutex);
	dedup_threshold = CLAMP(p_cosine_threshold, 0.0f, 1.0f);
}

float AIMemoryStore::get_dedup_threshold() const {
	MutexLock lock(mutex);
	return dedup_threshold;
}

int64_t AIMemoryStore::summarize_episodes(int p_max_episodes, const Callable &p_summarizer, const String &p_namespace_id) {
	ERR_FAIL_COND_V_MSG(p_max_episodes < 1, -1, "max_episodes must be at least 1.");
	ERR_FAIL_COND_V_MSG(!p_summarizer.is_valid(), -1, "Summarizer callable is not valid.");
	const String ns = p_namespace_id.is_empty() ? String(AI_DEFAULT_NAMESPACE) : p_namespace_id;

	Vector<int64_t> ids;
	String joined;
	{
		MutexLock lock(mutex);
		Vector<Candidate> candidates;
		for (const KeyValue<int64_t, Entry> &E : entries) {
			const Entry &e = E.value;
			if (e.namespace_id != ns || e.kind != MEMORY_KIND_EPISODE || e.pinned) {
				continue;
			}
			Candidate c;
			c.priority = (double)e.created_at;
			c.id = e.id;
			candidates.push_back(c);
		}
		if (candidates.size() < 2) {
			return -1;
		}
		candidates.sort();
		const int take = MIN(p_max_episodes, candidates.size());
		for (int i = 0; i < take; i++) {
			ids.push_back(candidates[i].id);
			joined += "- " + entries[candidates[i].id].text + "\n";
		}
	}

	// Call the summarizer without holding the lock, so it can safely call back into this store.
	Variant summary_v = p_summarizer.call(joined.strip_edges());
	if (summary_v.get_type() != Variant::STRING || String(summary_v).strip_edges().is_empty()) {
		return -1;
	}

	MutexLock lock(mutex);
	for (int i = 0; i < ids.size(); i++) {
		auto it = entries.find(ids[i]);
		if (it != entries.end() && !it->value.pinned) {
			entries.erase(ids[i]);
		}
	}
	return _add_locked(String(summary_v), MEMORY_KIND_EPISODE, PackedStringArray({ "summary" }), 0.6f, ns, false, PackedFloat32Array());
}

int AIMemoryStore::evict_to_limit(int p_max_entries, const String &p_namespace_id) {
	MutexLock lock(mutex);
	return _evict_locked(p_max_entries, p_namespace_id);
}

bool AIMemoryStore::remove_memory(int64_t p_id) {
	MutexLock lock(mutex);
	return entries.erase(p_id);
}

int AIMemoryStore::clear(const String &p_namespace_id) {
	MutexLock lock(mutex);
	Vector<int64_t> ids;
	for (const KeyValue<int64_t, Entry> &E : entries) {
		if (ns_matches(E.value.namespace_id, p_namespace_id)) {
			ids.push_back(E.key);
		}
	}
	for (int i = 0; i < ids.size(); i++) {
		entries.erase(ids[i]);
	}
	return ids.size();
}

void AIMemoryStore::set_max_entries(int p_max_entries) {
	MutexLock lock(mutex);
	max_entries = MAX(0, p_max_entries);
}

int AIMemoryStore::get_max_entries() const {
	MutexLock lock(mutex);
	return max_entries;
}

Array AIMemoryStore::query(const String &p_query_text, int p_top_k, int p_kind_filter, const PackedStringArray &p_required_tags, const String &p_namespace_id, float p_vector_weight, float p_recency_weight, float p_importance_weight) {
	Array results;
	if (p_top_k <= 0) {
		return results;
	}

	MutexLock lock(mutex);
	const float vw = CLAMP(p_vector_weight, 0.0f, 1.0f);
	const PackedFloat32Array qv = _embed_locked(p_query_text);
	const Vector<String> qterms_all = _tokenize(p_query_text);
	Vector<String> qterms;
	for (const String &t : qterms_all) {
		if (!qterms.has(t)) {
			qterms.push_back(t);
		}
	}

	// Gather candidates and their tokens.
	Vector<int64_t> ids;
	Vector<Vector<String>> doc_tokens;
	double total_len = 0.0;
	for (const KeyValue<int64_t, Entry> &E : entries) {
		const Entry &e = E.value;
		if (!ns_matches(e.namespace_id, p_namespace_id)) {
			continue;
		}
		if (p_kind_filter != MEMORY_KIND_ANY && e.kind != p_kind_filter) {
			continue;
		}
		bool tags_ok = true;
		for (const String &req : p_required_tags) {
			if (!e.tags.has(req)) {
				tags_ok = false;
				break;
			}
		}
		if (!tags_ok) {
			continue;
		}
		ids.push_back(E.key);
		doc_tokens.push_back(_tokenize(e.text));
		total_len += doc_tokens[doc_tokens.size() - 1].size();
	}
	const int n_docs = ids.size();
	if (n_docs == 0) {
		return results;
	}

	// BM25 over the candidate set: document frequency per query term first.
	const double avgdl = MAX(1.0, total_len / n_docs);
	Vector<int> df;
	df.resize(qterms.size());
	df.fill(0);
	Vector<Vector<int>> tf_per_doc;
	tf_per_doc.resize(n_docs);
	for (int d = 0; d < n_docs; d++) {
		Vector<int> &tfs = tf_per_doc.ptrw()[d];
		tfs.resize(qterms.size());
		tfs.fill(0);
		const Vector<String> &toks = doc_tokens[d];
		for (int t = 0; t < toks.size(); t++) {
			int qi = qterms.find(toks[t]);
			if (qi >= 0) {
				tfs.ptrw()[qi]++;
			}
		}
		for (int q = 0; q < qterms.size(); q++) {
			if (tfs[q] > 0) {
				df.ptrw()[q]++;
			}
		}
	}

	Vector<float> lexical_raw;
	lexical_raw.resize(n_docs);
	float max_lex = 0.0f;
	for (int d = 0; d < n_docs; d++) {
		double score = 0.0;
		const double dl = doc_tokens[d].size();
		for (int q = 0; q < qterms.size(); q++) {
			const int tf = tf_per_doc[d][q];
			if (tf == 0) {
				continue;
			}
			const double idf = std::log(1.0 + (n_docs - df[q] + 0.5) / (df[q] + 0.5));
			score += idf * (tf * (AI_BM25_K1 + 1.0)) / (tf + AI_BM25_K1 * (1.0 - AI_BM25_B + AI_BM25_B * dl / avgdl));
		}
		lexical_raw.ptrw()[d] = (float)score;
		max_lex = MAX(max_lex, (float)score);
	}

	const int64_t now = _now();
	Vector<Hit> hits;
	for (int d = 0; d < n_docs; d++) {
		const Entry &e = entries[ids[d]];
		const float lexical = max_lex > 0.0f ? lexical_raw[d] / max_lex : 0.0f;

		const float cos = _cosine(e.embedding, qv);
		const bool vector_available = !qv.is_empty() && e.embedding.size() == qv.size();
		const float vscore = vector_available ? (cos + 1.0f) * 0.5f : 0.0f;

		if (lexical <= 0.0f && !(vector_available && cos > 0.0f)) {
			continue;
		}

		const float hybrid = vector_available ? (vw * vscore + (1.0f - vw) * lexical) : lexical;
		const double age_days = MAX(0.0, (double)(now - e.accessed_at) / 86400.0);
		const float recency = (float)(1.0 / (1.0 + age_days));

		Hit h;
		h.id = ids[d];
		h.lexical = lexical;
		h.vector_score = vscore;
		h.score = hybrid + p_recency_weight * recency + p_importance_weight * e.importance;
		hits.push_back(h);
	}

	hits.sort();
	const int take = MIN(p_top_k, hits.size());
	for (int i = 0; i < take; i++) {
		Entry &e = entries[hits[i].id];
		e.accessed_at = now;
		e.access_count++;

		Dictionary d = _entry_to_dict(e);
		d["score"] = hits[i].score;
		d["lexical_score"] = hits[i].lexical;
		d["vector_score"] = hits[i].vector_score;
		results.push_back(d);
	}
	return results;
}

Array AIMemoryStore::get_pinned(const String &p_namespace_id) const {
	MutexLock lock(mutex);
	Vector<int64_t> ids;
	for (const KeyValue<int64_t, Entry> &E : entries) {
		if (E.value.pinned && ns_matches(E.value.namespace_id, p_namespace_id)) {
			ids.push_back(E.key);
		}
	}
	ids.sort();
	Array out;
	for (int i = 0; i < ids.size(); i++) {
		out.push_back(_entry_to_dict(entries[ids[i]]));
	}
	return out;
}

Dictionary AIMemoryStore::get_entry(int64_t p_id) const {
	MutexLock lock(mutex);
	auto it = entries.find(p_id);
	if (it == entries.end()) {
		return Dictionary();
	}
	return _entry_to_dict(it->value);
}

int AIMemoryStore::get_count(const String &p_namespace_id) const {
	MutexLock lock(mutex);
	if (p_namespace_id.is_empty()) {
		return entries.size();
	}
	int count = 0;
	for (const KeyValue<int64_t, Entry> &E : entries) {
		if (E.value.namespace_id == p_namespace_id) {
			count++;
		}
	}
	return count;
}

Error AIMemoryStore::set_storage_backend(StorageBackend p_backend) {
	MutexLock lock(mutex);
	if (p_backend == STORAGE_BACKEND_SQLITE3 && !is_sqlite3_available()) {
		last_error = "SQLite3 backend is not compiled in (module_sqlite3_enabled=no).";
		return ERR_UNAVAILABLE;
	}
	backend = p_backend;
	return OK;
}

AIMemoryStore::StorageBackend AIMemoryStore::get_storage_backend() const {
	MutexLock lock(mutex);
	return backend;
}

Error AIMemoryStore::save(const String &p_path) {
	MutexLock lock(mutex);
	ERR_FAIL_COND_V_MSG(p_path.is_empty(), ERR_INVALID_PARAMETER, "Path must not be empty.");
	DirAccess::make_dir_recursive_absolute(p_path.get_base_dir());
	Error err = backend == STORAGE_BACKEND_SQLITE3 ? _save_sqlite_locked(p_path) : _save_file_locked(p_path);
	if (err == OK) {
		db_path = p_path;
	}
	return err;
}

Error AIMemoryStore::load(const String &p_path) {
	MutexLock lock(mutex);
	ERR_FAIL_COND_V_MSG(p_path.is_empty(), ERR_INVALID_PARAMETER, "Path must not be empty.");
	Error err = backend == STORAGE_BACKEND_SQLITE3 ? _load_sqlite_locked(p_path) : _load_file_locked(p_path);
	if (err == OK) {
		db_path = p_path;
		next_id = 1;
		for (const KeyValue<int64_t, Entry> &E : entries) {
			next_id = MAX(next_id, E.key + 1);
		}
	}
	return err;
}

Error AIMemoryStore::_save_file_locked(const String &p_path) {
	const String jsonl = p_path + ".jsonl";
	const String vec = p_path + ".vec";
	const String jsonl_tmp = jsonl + ".tmp";
	const String vec_tmp = vec + ".tmp";

	Ref<FileAccess> f = FileAccess::open(jsonl_tmp, FileAccess::WRITE);
	ERR_FAIL_COND_V_MSG(f.is_null(), ERR_FILE_CANT_WRITE, "Cannot open " + jsonl_tmp);
	Ref<FileAccess> v = FileAccess::open(vec_tmp, FileAccess::WRITE);
	ERR_FAIL_COND_V_MSG(v.is_null(), ERR_FILE_CANT_WRITE, "Cannot open " + vec_tmp);

	Vector<int64_t> ids;
	for (const KeyValue<int64_t, Entry> &E : entries) {
		ids.push_back(E.key);
	}
	ids.sort();

	const int dim = _embed_locked("dimension probe").size();
	Dictionary header;
	header["format"] = AI_MEMORY_FORMAT_ID;
	header["schema_version"] = AI_MEMORY_SCHEMA_VERSION;
	header["embedding_model_id"] = embedding_model_id.is_empty() ? String(AI_FALLBACK_MODEL_ID) : embedding_model_id;
	header["embedding_dim"] = dim;
	header["entry_count"] = ids.size();
	f->store_line(JSON::stringify(header));

	for (int i = 0; i < ids.size(); i++) {
		const Entry &e = entries[ids[i]];
		Dictionary d = _entry_to_dict(e);
		d["tags"] = packed_tags_to_array(e.tags);
		d["embedding_dim"] = e.embedding.size();
		f->store_line(JSON::stringify(d));
		if (!e.embedding.is_empty()) {
			v->store_buffer((const uint8_t *)e.embedding.ptr(), e.embedding.size() * (int64_t)sizeof(float));
		}
	}
	f.unref();
	v.unref();

	Error err = replace_file(vec_tmp, vec);
	if (err == OK) {
		err = replace_file(jsonl_tmp, jsonl);
	}
	return err;
}

Error AIMemoryStore::_load_file_locked(const String &p_path) {
	const String jsonl = p_path + ".jsonl";
	const String vec = p_path + ".vec";

	Ref<FileAccess> f = FileAccess::open(jsonl, FileAccess::READ);
	ERR_FAIL_COND_V_MSG(f.is_null(), ERR_FILE_NOT_FOUND, "Cannot open " + jsonl);
	Ref<FileAccess> v = FileAccess::open(vec, FileAccess::READ);
	ERR_FAIL_COND_V_MSG(v.is_null(), ERR_FILE_NOT_FOUND, "Cannot open " + vec);

	Variant header = JSON::parse_string(f->get_line());
	if (header.get_type() != Variant::DICTIONARY || String(((Dictionary)header).get("format", "")) != AI_MEMORY_FORMAT_ID) {
		last_error = "Not an AI memory file: " + jsonl;
		return ERR_FILE_CORRUPT;
	}
	if ((int)(double)((Dictionary)header).get("schema_version", 0) != AI_MEMORY_SCHEMA_VERSION) {
		last_error = "Unsupported AI memory schema version.";
		return ERR_FILE_UNRECOGNIZED;
	}
	if (embedding_model_id.is_empty()) {
		embedding_model_id = String(((Dictionary)header).get("embedding_model_id", ""));
	}

	HashMap<int64_t, Entry> loaded;
	while (!f->eof_reached()) {
		const String line = f->get_line();
		if (line.strip_edges().is_empty()) {
			continue;
		}
		Variant rec = JSON::parse_string(line);
		if (rec.get_type() != Variant::DICTIONARY) {
			last_error = "Corrupt memory record in " + jsonl;
			return ERR_FILE_CORRUPT;
		}
		Dictionary d = rec;
		Entry e;
		if (!_entry_from_dict(d, e)) {
			last_error = "Memory record is missing text.";
			return ERR_FILE_CORRUPT;
		}
		const int dim = (int)(double)d.get("embedding_dim", 0);
		if (dim > 0) {
			PackedByteArray raw = v->get_buffer((int64_t)dim * (int64_t)sizeof(float));
			if (raw.size() != dim * (int)sizeof(float)) {
				last_error = "Embedding vector file is truncated: " + vec;
				return ERR_FILE_CORRUPT;
			}
			e.embedding.resize(dim);
			memcpy(e.embedding.ptrw(), raw.ptr(), (size_t)dim * sizeof(float));
		}
		loaded[e.id] = e;
	}

	entries.clear();
	for (const KeyValue<int64_t, Entry> &E : loaded) {
		entries[E.key] = E.value;
	}
	return OK;
}

Error AIMemoryStore::_save_sqlite_locked(const String &p_path) {
#ifdef AI_CONTEXT_SQLITE3_ENABLED
	CharString path_utf8 = p_path.utf8();
	sqlite3 *db = nullptr;
	int rc = sqlite3_open_v2(path_utf8.get_data(), &db, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE, nullptr);
	if (rc != SQLITE_OK) {
		last_error = db ? String::utf8(sqlite3_errmsg(db)) : String("Cannot open database.");
		if (db) {
			sqlite3_close(db);
		}
		return ERR_CANT_OPEN;
	}

	String err;
	auto fail = [&](const String &p_msg) -> Error {
		last_error = p_msg.is_empty() ? String("SQLite error") : p_msg;
		sqlite_exec(db, "ROLLBACK;", err);
		sqlite3_close(db);
		return ERR_DATABASE_CANT_WRITE;
	};

	if (!sqlite_exec(db, "PRAGMA journal_mode=WAL;", err)) {
		return fail(err);
	}
	if (!sqlite_exec(db, "BEGIN IMMEDIATE;", err)) {
		return fail(err);
	}
	const char *schema[] = {
		"DROP TABLE IF EXISTS memories_fts;",
		"DROP TABLE IF EXISTS memories;",
		"DROP TABLE IF EXISTS store_meta;",
		"CREATE TABLE store_meta(key TEXT PRIMARY KEY, value TEXT NOT NULL);",
		"CREATE TABLE memories(id INTEGER PRIMARY KEY, namespace_id TEXT NOT NULL, fact_key TEXT, kind INTEGER NOT NULL, text TEXT NOT NULL, tags TEXT NOT NULL, importance REAL NOT NULL, pinned INTEGER NOT NULL, created_at INTEGER NOT NULL, accessed_at INTEGER NOT NULL, access_count INTEGER NOT NULL, embedding BLOB);",
		"CREATE INDEX memories_namespace ON memories(namespace_id);",
		"CREATE VIRTUAL TABLE memories_fts USING fts5(text);",
	};
	for (const char *sql : schema) {
		if (!sqlite_exec(db, sql, err)) {
			return fail(err);
		}
	}

	sqlite3_stmt *meta = nullptr;
	sqlite3_prepare_v2(db, "INSERT INTO store_meta(key, value) VALUES(?, ?);", -1, &meta, nullptr);
	const String meta_pairs[][2] = {
		{ "format", AI_MEMORY_FORMAT_ID },
		{ "schema_version", String::num_int64(AI_MEMORY_SCHEMA_VERSION) },
		{ "embedding_model_id", embedding_model_id.is_empty() ? String(AI_FALLBACK_MODEL_ID) : embedding_model_id },
		{ "embedding_dim", String::num_int64(_embed_locked("dimension probe").size()) },
	};
	for (const auto &pair : meta_pairs) {
		CharString k = pair[0].utf8();
		CharString val = pair[1].utf8();
		sqlite3_bind_text(meta, 1, k.get_data(), k.length(), SQLITE_TRANSIENT);
		sqlite3_bind_text(meta, 2, val.get_data(), val.length(), SQLITE_TRANSIENT);
		sqlite3_step(meta);
		sqlite3_reset(meta);
	}
	sqlite3_finalize(meta);

	Vector<int64_t> ids;
	for (const KeyValue<int64_t, Entry> &E : entries) {
		ids.push_back(E.key);
	}
	ids.sort();

	sqlite3_stmt *ins = nullptr;
	sqlite3_stmt *fts = nullptr;
	if (sqlite3_prepare_v2(db, "INSERT INTO memories(id, namespace_id, fact_key, kind, text, tags, importance, pinned, created_at, accessed_at, access_count, embedding) VALUES(?,?,?,?,?,?,?,?,?,?,?,?);", -1, &ins, nullptr) != SQLITE_OK ||
			sqlite3_prepare_v2(db, "INSERT INTO memories_fts(rowid, text) VALUES(?, ?);", -1, &fts, nullptr) != SQLITE_OK) {
		sqlite3_finalize(ins);
		sqlite3_finalize(fts);
		return fail("Failed to prepare insert statements.");
	}

	for (int i = 0; i < ids.size(); i++) {
		const Entry &e = entries[ids[i]];
		CharString ns = e.namespace_id.utf8();
		CharString fk = e.fact_key.utf8();
		CharString text = e.text.utf8();
		CharString tags = JSON::stringify(packed_tags_to_array(e.tags)).utf8();

		sqlite3_bind_int64(ins, 1, e.id);
		sqlite3_bind_text(ins, 2, ns.get_data(), ns.length(), SQLITE_TRANSIENT);
		if (e.fact_key.is_empty()) {
			sqlite3_bind_null(ins, 3);
		} else {
			sqlite3_bind_text(ins, 3, fk.get_data(), fk.length(), SQLITE_TRANSIENT);
		}
		sqlite3_bind_int(ins, 4, e.kind);
		sqlite3_bind_text(ins, 5, text.get_data(), text.length(), SQLITE_TRANSIENT);
		sqlite3_bind_text(ins, 6, tags.get_data(), tags.length(), SQLITE_TRANSIENT);
		sqlite3_bind_double(ins, 7, e.importance);
		sqlite3_bind_int(ins, 8, e.pinned ? 1 : 0);
		sqlite3_bind_int64(ins, 9, e.created_at);
		sqlite3_bind_int64(ins, 10, e.accessed_at);
		sqlite3_bind_int(ins, 11, e.access_count);
		if (e.embedding.is_empty()) {
			sqlite3_bind_null(ins, 12);
		} else {
			sqlite3_bind_blob(ins, 12, e.embedding.ptr(), e.embedding.size() * (int)sizeof(float), SQLITE_TRANSIENT);
		}
		if (sqlite3_step(ins) != SQLITE_DONE) {
			sqlite3_finalize(ins);
			sqlite3_finalize(fts);
			return fail(String::utf8(sqlite3_errmsg(db)));
		}
		sqlite3_reset(ins);

		sqlite3_bind_int64(fts, 1, e.id);
		sqlite3_bind_text(fts, 2, text.get_data(), text.length(), SQLITE_TRANSIENT);
		sqlite3_step(fts);
		sqlite3_reset(fts);
	}
	sqlite3_finalize(ins);
	sqlite3_finalize(fts);

	if (!sqlite_exec(db, "COMMIT;", err)) {
		return fail(err);
	}
	sqlite3_close(db);
	return OK;
#else
	last_error = "SQLite3 backend is not compiled in.";
	return ERR_UNAVAILABLE;
#endif
}

Error AIMemoryStore::_load_sqlite_locked(const String &p_path) {
#ifdef AI_CONTEXT_SQLITE3_ENABLED
	if (!FileAccess::exists(p_path)) {
		last_error = "Database not found: " + p_path;
		return ERR_FILE_NOT_FOUND;
	}
	CharString path_utf8 = p_path.utf8();
	sqlite3 *db = nullptr;
	if (sqlite3_open_v2(path_utf8.get_data(), &db, SQLITE_OPEN_READWRITE, nullptr) != SQLITE_OK) {
		last_error = db ? String::utf8(sqlite3_errmsg(db)) : String("Cannot open database.");
		if (db) {
			sqlite3_close(db);
		}
		return ERR_CANT_OPEN;
	}

	sqlite3_stmt *stmt = nullptr;
	const char *sql = "SELECT id, namespace_id, fact_key, kind, text, tags, importance, pinned, created_at, accessed_at, access_count, embedding FROM memories;";
	if (sqlite3_prepare_v2(db, sql, -1, &stmt, nullptr) != SQLITE_OK) {
		last_error = String::utf8(sqlite3_errmsg(db));
		sqlite3_close(db);
		return ERR_FILE_CORRUPT;
	}

	HashMap<int64_t, Entry> loaded;
	while (sqlite3_step(stmt) == SQLITE_ROW) {
		Entry e;
		e.id = sqlite3_column_int64(stmt, 0);
		e.namespace_id = column_text(stmt, 1);
		e.fact_key = column_text(stmt, 2);
		e.kind = sqlite3_column_int(stmt, 3);
		e.text = column_text(stmt, 4);
		String tags_json = column_text(stmt, 5);
		e.tags = to_packed_tags(JSON::parse_string(tags_json));
		e.importance = (float)sqlite3_column_double(stmt, 6);
		e.pinned = sqlite3_column_int(stmt, 7) != 0;
		e.created_at = sqlite3_column_int64(stmt, 8);
		e.accessed_at = sqlite3_column_int64(stmt, 9);
		e.access_count = sqlite3_column_int(stmt, 10);
		const int blob_bytes = sqlite3_column_bytes(stmt, 11);
		const void *blob = sqlite3_column_blob(stmt, 11);
		if (blob && blob_bytes >= (int)sizeof(float)) {
			e.embedding.resize(blob_bytes / (int)sizeof(float));
			memcpy(e.embedding.ptrw(), blob, (size_t)e.embedding.size() * sizeof(float));
		}
		if (e.namespace_id.is_empty()) {
			e.namespace_id = AI_DEFAULT_NAMESPACE;
		}
		loaded[e.id] = e;
	}
	sqlite3_finalize(stmt);

	// Pull the model id from store_meta when the caller has not configured one.
	sqlite3_stmt *meta = nullptr;
	if (sqlite3_prepare_v2(db, "SELECT value FROM store_meta WHERE key = 'embedding_model_id';", -1, &meta, nullptr) == SQLITE_OK) {
		if (sqlite3_step(meta) == SQLITE_ROW && embedding_model_id.is_empty()) {
			embedding_model_id = column_text(meta, 0);
		}
	}
	sqlite3_finalize(meta);
	sqlite3_close(db);

	entries.clear();
	for (const KeyValue<int64_t, Entry> &E : loaded) {
		entries[E.key] = E.value;
	}
	return OK;
#else
	last_error = "SQLite3 backend is not compiled in.";
	return ERR_UNAVAILABLE;
#endif
}

Array AIMemoryStore::_search_fts_locked(const String &p_query, int p_top_k, const String &p_namespace_id) {
	Array out;
#ifdef AI_CONTEXT_SQLITE3_ENABLED
	if (backend != STORAGE_BACKEND_SQLITE3 || db_path.is_empty() || !FileAccess::exists(db_path)) {
		last_error = "FTS search requires the SQLite3 backend with a saved or loaded database.";
		return out;
	}
	const Vector<String> toks = _tokenize(p_query);
	if (toks.is_empty() || p_top_k <= 0) {
		return out;
	}
	String match;
	for (int i = 0; i < toks.size(); i++) {
		if (i > 0) {
			match += " OR ";
		}
		match += _escape_fts_token(toks[i]);
	}

	CharString path_utf8 = db_path.utf8();
	sqlite3 *db = nullptr;
	if (sqlite3_open_v2(path_utf8.get_data(), &db, SQLITE_OPEN_READWRITE, nullptr) != SQLITE_OK) {
		last_error = db ? String::utf8(sqlite3_errmsg(db)) : String("Cannot open database.");
		if (db) {
			sqlite3_close(db);
		}
		return out;
	}

	sqlite3_stmt *stmt = nullptr;
	const char *sql = "SELECT rowid, bm25(memories_fts) FROM memories_fts WHERE memories_fts MATCH ? ORDER BY bm25(memories_fts) LIMIT ?;";
	CharString match_utf8 = match.utf8();
	if (sqlite3_prepare_v2(db, sql, -1, &stmt, nullptr) != SQLITE_OK) {
		last_error = String::utf8(sqlite3_errmsg(db));
		sqlite3_close(db);
		return out;
	}
	sqlite3_bind_text(stmt, 1, match_utf8.get_data(), match_utf8.length(), SQLITE_TRANSIENT);
	sqlite3_bind_int(stmt, 2, p_top_k * 4);

	while (sqlite3_step(stmt) == SQLITE_ROW && out.size() < p_top_k) {
		const int64_t id = sqlite3_column_int64(stmt, 0);
		const double rank = sqlite3_column_double(stmt, 1);
		auto it = entries.find(id);
		if (it == entries.end() || !ns_matches(it->value.namespace_id, p_namespace_id)) {
			continue;
		}
		Dictionary d = _entry_to_dict(it->value);
		d["score"] = -rank;
		out.push_back(d);
	}
	sqlite3_finalize(stmt);
	sqlite3_close(db);
#else
	(void)p_query;
	(void)p_top_k;
	(void)p_namespace_id;
	last_error = "SQLite3 backend is not compiled in.";
#endif
	return out;
}

Array AIMemoryStore::search_text_fts(const String &p_query, int p_top_k, const String &p_namespace_id) {
	MutexLock lock(mutex);
	return _search_fts_locked(p_query, p_top_k, p_namespace_id);
}

String AIMemoryStore::export_json(const String &p_namespace_id) const {
	MutexLock lock(mutex);
	Vector<int64_t> ids;
	for (const KeyValue<int64_t, Entry> &E : entries) {
		if (ns_matches(E.value.namespace_id, p_namespace_id)) {
			ids.push_back(E.key);
		}
	}
	ids.sort();
	Array out;
	for (int i = 0; i < ids.size(); i++) {
		const Entry &e = entries[ids[i]];
		Dictionary d = _entry_to_dict(e);
		d["tags"] = packed_tags_to_array(e.tags);
		out.push_back(d);
	}
	return JSON::stringify(out, "", true);
}

int AIMemoryStore::import_json(const String &p_json_text) {
	Variant parsed = JSON::parse_string(p_json_text);
	if (parsed.get_type() != Variant::ARRAY) {
		last_error = "import_json expects a JSON array of memory records.";
		return 0;
	}
	MutexLock lock(mutex);
	Array arr = parsed;
	int imported = 0;
	for (int i = 0; i < arr.size(); i++) {
		Dictionary d = arr[i];
		const String text = String(d.get("text", ""));
		const String ns = String(d.get("namespace_id", AI_DEFAULT_NAMESPACE));
		const String fk = String(d.get("fact_key", ""));
		const PackedStringArray tags = to_packed_tags(d.get("tags", Array()));
		const float importance = (float)(double)d.get("importance", 0.5);
		const bool pinned = (bool)d.get("pinned", false);
		const int kind = (int)(double)d.get("kind", MEMORY_KIND_EPISODE);
		int64_t id = -1;
		if (kind == MEMORY_KIND_FACT && !fk.is_empty()) {
			id = _upsert_locked(fk, text, tags, importance, ns, pinned);
		} else {
			id = _add_locked(text, kind, tags, importance, ns, pinned, PackedFloat32Array());
		}
		if (id >= 0) {
			imported++;
		}
	}
	return imported;
}

String AIMemoryStore::get_last_error() const {
	MutexLock lock(mutex);
	return last_error;
}

void AIMemoryStore::_bind_methods() {
	BIND_ENUM_CONSTANT(MEMORY_KIND_ANY);
	BIND_ENUM_CONSTANT(MEMORY_KIND_FACT);
	BIND_ENUM_CONSTANT(MEMORY_KIND_EPISODE);
	BIND_ENUM_CONSTANT(MEMORY_KIND_WORKING);
	BIND_ENUM_CONSTANT(STORAGE_BACKEND_FILE);
	BIND_ENUM_CONSTANT(STORAGE_BACKEND_SQLITE3);

	ClassDB::bind_static_method("AIMemoryStore", D_METHOD("is_sqlite3_available"), &AIMemoryStore::is_sqlite3_available);

	ClassDB::bind_method(D_METHOD("set_embedding_provider", "provider", "model_id"), &AIMemoryStore::set_embedding_provider, DEFVAL(String()));
	ClassDB::bind_method(D_METHOD("set_embedding_callable", "fn", "model_id"), &AIMemoryStore::set_embedding_callable, DEFVAL(String()));
	ClassDB::bind_method(D_METHOD("clear_embedding_provider"), &AIMemoryStore::clear_embedding_provider);
	ClassDB::bind_method(D_METHOD("has_embedding_provider"), &AIMemoryStore::has_embedding_provider);
	ClassDB::bind_method(D_METHOD("get_embedding_model_id"), &AIMemoryStore::get_embedding_model_id);
	ClassDB::bind_method(D_METHOD("get_embedding_dimension"), &AIMemoryStore::get_embedding_dimension);
	ClassDB::bind_method(D_METHOD("has_dimension_mismatch"), &AIMemoryStore::has_dimension_mismatch);
	ClassDB::bind_method(D_METHOD("reindex_embeddings"), &AIMemoryStore::reindex_embeddings);

	ClassDB::bind_method(D_METHOD("add_memory", "text", "kind", "tags", "importance", "namespace_id", "pinned", "embedding"), &AIMemoryStore::add_memory, DEFVAL(MEMORY_KIND_EPISODE), DEFVAL(PackedStringArray()), DEFVAL(0.5f), DEFVAL("default"), DEFVAL(false), DEFVAL(PackedFloat32Array()));
	ClassDB::bind_method(D_METHOD("add_memories_batch", "entries"), &AIMemoryStore::add_memories_batch);
	ClassDB::bind_method(D_METHOD("upsert_fact", "fact_key", "text", "tags", "importance", "namespace_id", "pinned"), &AIMemoryStore::upsert_fact, DEFVAL(PackedStringArray()), DEFVAL(0.8f), DEFVAL("default"), DEFVAL(false));
	ClassDB::bind_method(D_METHOD("set_dedup_threshold", "cosine_threshold"), &AIMemoryStore::set_dedup_threshold, DEFVAL(0.0f));
	ClassDB::bind_method(D_METHOD("get_dedup_threshold"), &AIMemoryStore::get_dedup_threshold);
	ClassDB::bind_method(D_METHOD("summarize_episodes", "max_episodes", "summarizer", "namespace_id"), &AIMemoryStore::summarize_episodes, DEFVAL("default"));
	ClassDB::bind_method(D_METHOD("evict_to_limit", "max_entries", "namespace_id"), &AIMemoryStore::evict_to_limit, DEFVAL(""));
	ClassDB::bind_method(D_METHOD("remove_memory", "id"), &AIMemoryStore::remove_memory);
	ClassDB::bind_method(D_METHOD("clear", "namespace_id"), &AIMemoryStore::clear, DEFVAL(""));
	ClassDB::bind_method(D_METHOD("set_max_entries", "max_entries"), &AIMemoryStore::set_max_entries);
	ClassDB::bind_method(D_METHOD("get_max_entries"), &AIMemoryStore::get_max_entries);

	ClassDB::bind_method(D_METHOD("query", "query_text", "top_k", "kind_filter", "required_tags", "namespace_id", "vector_weight", "recency_weight", "importance_weight"), &AIMemoryStore::query, DEFVAL(5), DEFVAL(MEMORY_KIND_ANY), DEFVAL(PackedStringArray()), DEFVAL("default"), DEFVAL(0.7f), DEFVAL(0.15f), DEFVAL(0.15f));
	ClassDB::bind_method(D_METHOD("get_pinned", "namespace_id"), &AIMemoryStore::get_pinned, DEFVAL("default"));
	ClassDB::bind_method(D_METHOD("get_entry", "id"), &AIMemoryStore::get_entry);
	ClassDB::bind_method(D_METHOD("get_count", "namespace_id"), &AIMemoryStore::get_count, DEFVAL(""));

	ClassDB::bind_method(D_METHOD("set_storage_backend", "backend"), &AIMemoryStore::set_storage_backend);
	ClassDB::bind_method(D_METHOD("get_storage_backend"), &AIMemoryStore::get_storage_backend);
	ClassDB::bind_method(D_METHOD("save", "path"), &AIMemoryStore::save);
	ClassDB::bind_method(D_METHOD("load", "path"), &AIMemoryStore::load);
	ClassDB::bind_method(D_METHOD("search_text_fts", "query", "top_k", "namespace_id"), &AIMemoryStore::search_text_fts, DEFVAL(5), DEFVAL(""));
	ClassDB::bind_method(D_METHOD("export_json", "namespace_id"), &AIMemoryStore::export_json, DEFVAL(""));
	ClassDB::bind_method(D_METHOD("import_json", "json_text"), &AIMemoryStore::import_json);
	ClassDB::bind_method(D_METHOD("get_last_error"), &AIMemoryStore::get_last_error);
}

AIMemoryStore::AIMemoryStore() {
	if (ProjectSettings::get_singleton()) {
		max_entries = (int)(double)GLOBAL_GET("ai_context/memory/max_entries");
		const int backend_setting = (int)(double)GLOBAL_GET("ai_context/memory/default_backend");
		if (backend_setting == STORAGE_BACKEND_SQLITE3 && is_sqlite3_available()) {
			backend = STORAGE_BACKEND_SQLITE3;
		}
	}
}

AIMemoryStore::~AIMemoryStore() {
}
