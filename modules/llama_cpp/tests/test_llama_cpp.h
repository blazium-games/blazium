/**************************************************************************/
/*  test_llama_cpp.h                                                      */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             BLAZIUM ENGINE                             */
/*                          https://blazium.app                           */
/**************************************************************************/

#pragma once

#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/math/math_funcs.h"
#include "core/os/os.h"
#include "core/string/ustring.h"
#include "tests/test_macros.h"

#include "modules/llama_cpp/llama_cpp_api_loader.h"
#include "modules/llama_cpp/llama_cpp_embeddings.h"
#include "modules/llama_cpp/llama_cpp_model.h"
#include "modules/llama_cpp/llama_cpp_session.h"
#include "modules/llama_cpp/llama_cpp_text_utils.h"

#include <cstring>

namespace LlamaCppTestSupport {

inline String test_dir() {
	String dir = OS::get_singleton()->get_user_data_dir().path_join("llama_cpp_tests");
	DirAccess::make_dir_recursive_absolute(dir);
	return dir;
}

inline bool write_bytes(const String &p_path, const PackedByteArray &p_bytes) {
	Ref<FileAccess> f = FileAccess::open(p_path, FileAccess::WRITE);
	if (f.is_null()) {
		return false;
	}
	f->store_buffer(p_bytes.ptr(), p_bytes.size());
	return true;
}

// Minimal GGUF header: magic, version, tensor count, metadata key/value count (all little-endian).
inline PackedByteArray gguf_header(uint32_t p_version, uint64_t p_tensors, uint64_t p_kvs) {
	PackedByteArray bytes;
	bytes.resize(24);
	uint8_t *w = bytes.ptrw();
	w[0] = 'G';
	w[1] = 'G';
	w[2] = 'U';
	w[3] = 'F';
	for (int i = 0; i < 4; i++) {
		w[4 + i] = (uint8_t)((p_version >> (8 * i)) & 0xFF);
	}
	for (int i = 0; i < 8; i++) {
		w[8 + i] = (uint8_t)((p_tensors >> (8 * i)) & 0xFF);
		w[16 + i] = (uint8_t)((p_kvs >> (8 * i)) & 0xFF);
	}
	return bytes;
}

inline bool dict_ok(const Dictionary &p_dict) {
	return p_dict.has("ok") && bool(p_dict["ok"]);
}

} // namespace LlamaCppTestSupport

TEST_CASE("[Modules][LlamaCpp] UTF-8 complete length holds back partial sequences") {
	CHECK(LlamaCppText::utf8_complete_length("abc") == 3);
	CHECK(LlamaCppText::utf8_complete_length("a\xC3\xA9") == 3); // complete two-byte character
	CHECK(LlamaCppText::utf8_complete_length("ab\xE2\x82") == 2); // three-byte lead with one continuation
	CHECK(LlamaCppText::utf8_complete_length("ab\xE2") == 2); // lead byte alone
	CHECK(LlamaCppText::utf8_complete_length("") == 0);
}

TEST_CASE("[Modules][LlamaCpp] UTF-8 boundary never splits a code point") {
	const std::string text = "a\xC3\xA9z"; // 'a', 'é' (2 bytes), 'z'
	CHECK(LlamaCppText::utf8_boundary_at_or_before(text, 0) == 0);
	CHECK(LlamaCppText::utf8_boundary_at_or_before(text, 2) == 1); // index 2 is a continuation byte
	CHECK(LlamaCppText::utf8_boundary_at_or_before(text, 3) == 3);
	CHECK(LlamaCppText::utf8_boundary_at_or_before(text, 99) == text.size());
}

TEST_CASE("[Modules][LlamaCpp] stop sequences: longest length and earliest match") {
	const std::vector<std::string> stops = { "</s>", "\n\nUser:" };
	CHECK(LlamaCppText::max_stop_length(stops) == 7);
	CHECK(LlamaCppText::max_stop_length({}) == 0);

	size_t len = 0;
	CHECK(LlamaCppText::find_first_stop("hello</s>world", { "</s>" }, 0, len) == 5);
	CHECK(len == 4);
	CHECK(LlamaCppText::find_first_stop("abcabc", { "abc" }, 1, len) == 3);
	CHECK(LlamaCppText::find_first_stop("abcabc", { "xyz" }, 0, len) == std::string::npos);
	CHECK(len == 0);
	CHECK(LlamaCppText::find_first_stop("abc", { "" }, 0, len) == std::string::npos); // empty stops are ignored
}

TEST_CASE("[Modules][LlamaCpp] trim_at_stop removes the stop and everything after it") {
	CHECK(LlamaCppText::trim_at_stop("answer\n\nUser: next", { "\n\nUser:" }) == "answer");
	CHECK(LlamaCppText::trim_at_stop("no stop here", { "</s>" }) == "no stop here");
	CHECK(LlamaCppText::trim_at_stop("first</s>second</s>", { "</s>" }) == "first");
}

TEST_CASE("[Modules][LlamaCpp] cosine similarity") {
	PackedFloat32Array a;
	a.push_back(1.0f);
	a.push_back(0.0f);
	PackedFloat32Array b;
	b.push_back(0.0f);
	b.push_back(1.0f);

	CHECK(Math::abs(LlamaCppEmbeddings::cosine_similarity(a, a) - 1.0f) < 1e-5f);
	CHECK(Math::abs(LlamaCppEmbeddings::cosine_similarity(a, b)) < 1e-5f);

	PackedFloat32Array opposite;
	opposite.push_back(-1.0f);
	opposite.push_back(0.0f);
	CHECK(Math::abs(LlamaCppEmbeddings::cosine_similarity(a, opposite) + 1.0f) < 1e-5f);

	PackedFloat32Array shorter;
	shorter.push_back(1.0f);
	CHECK(LlamaCppEmbeddings::cosine_similarity(a, shorter) == 0.0f);

	PackedFloat32Array zero;
	zero.push_back(0.0f);
	zero.push_back(0.0f);
	CHECK(LlamaCppEmbeddings::cosine_similarity(zero, zero) == 0.0f);
}

TEST_CASE("[Modules][LlamaCpp] runtime validation reports a missing directory") {
	Dictionary result = LlamaCppAPILoader::validate_runtime_dir("this/directory/does/not/exist_llama_cpp", false, false);
	CHECK_FALSE(LlamaCppTestSupport::dict_ok(result));
	CHECK(Array(result["errors"]).size() > 0);
}

TEST_CASE("[Modules][LlamaCpp] runtime validation reports missing libraries in an empty directory") {
	const String dir = LlamaCppTestSupport::test_dir().path_join("empty_runtime");
	DirAccess::make_dir_recursive_absolute(dir);

	Dictionary result = LlamaCppAPILoader::validate_runtime_dir(dir, false, false);
	CHECK_FALSE(LlamaCppTestSupport::dict_ok(result));
	CHECK(Array(result["missing_files"]).size() >= 3); // llama, ggml, ggml-base
	CHECK(String(result["primary_lib"]).is_empty());
}

TEST_CASE("[Modules][LlamaCpp] library lookup returns nothing for a missing directory") {
	CHECK(LlamaCppAPILoader::find_library_in_dir("this/directory/does/not/exist_llama_cpp", "llama").is_empty());
	CHECK(LlamaCppAPILoader::find_backend_libs_in_dir("this/directory/does/not/exist_llama_cpp").is_empty());
}

TEST_CASE("[Modules][LlamaCpp] binary header rejects a text file on every platform") {
	const String dir = LlamaCppTestSupport::test_dir();
	const String path = dir.path_join("not_a_binary.dll");
	PackedByteArray text;
	const char *payload = "this is plain text, not a shared library";
	text.resize((int)strlen(payload));
	memcpy(text.ptrw(), payload, strlen(payload));
	CHECK(LlamaCppTestSupport::write_bytes(path, text));

	String error;
	CHECK_FALSE(LlamaCppAPILoader::validate_binary_header_for_platform(path, "windows", error));
	CHECK_FALSE(error.is_empty());
	CHECK_FALSE(LlamaCppAPILoader::validate_binary_header_for_platform(path, "linuxbsd", error));
}

TEST_CASE("[Modules][LlamaCpp] GGUF validation accepts a well-formed header") {
	const String path = LlamaCppTestSupport::test_dir().path_join("valid_tiny.gguf");
	CHECK(LlamaCppTestSupport::write_bytes(path, LlamaCppTestSupport::gguf_header(3, 1, 0)));

	Dictionary result = LlamaCppAPILoader::validate_gguf_file(path);
	CHECK(LlamaCppTestSupport::dict_ok(result));
	CHECK(int64_t(result["gguf_version"]) == 3);
	CHECK(int64_t(result["tensor_count"]) == 1);
	CHECK(int64_t(result["metadata_kv_count"]) == 0);
	CHECK(Array(result["warnings"]).size() == 1); // zero metadata pairs is a warning, not an error
}

TEST_CASE("[Modules][LlamaCpp] GGUF validation rejects bad magic, versions and empty tensor lists") {
	const String dir = LlamaCppTestSupport::test_dir();

	PackedByteArray bad_magic = LlamaCppTestSupport::gguf_header(3, 1, 1);
	bad_magic.ptrw()[0] = 'X';
	const String magic_path = dir.path_join("bad_magic.gguf");
	CHECK(LlamaCppTestSupport::write_bytes(magic_path, bad_magic));
	CHECK_FALSE(LlamaCppTestSupport::dict_ok(LlamaCppAPILoader::validate_gguf_file(magic_path)));

	const String version_path = dir.path_join("old_version.gguf");
	CHECK(LlamaCppTestSupport::write_bytes(version_path, LlamaCppTestSupport::gguf_header(1, 1, 1)));
	CHECK_FALSE(LlamaCppTestSupport::dict_ok(LlamaCppAPILoader::validate_gguf_file(version_path)));

	const String empty_path = dir.path_join("no_tensors.gguf");
	CHECK(LlamaCppTestSupport::write_bytes(empty_path, LlamaCppTestSupport::gguf_header(3, 0, 1)));
	CHECK_FALSE(LlamaCppTestSupport::dict_ok(LlamaCppAPILoader::validate_gguf_file(empty_path)));
}

TEST_CASE("[Modules][LlamaCpp] GGUF validation reports a missing file") {
	Dictionary result = LlamaCppAPILoader::validate_gguf_file(LlamaCppTestSupport::test_dir().path_join("missing_model.gguf"));
	CHECK_FALSE(LlamaCppTestSupport::dict_ok(result));
	CHECK(Array(result["errors"]).size() > 0);
}

TEST_CASE("[Modules][LlamaCpp] split GGUF requires every shard") {
	const String dir = LlamaCppTestSupport::test_dir().path_join("split_model");
	DirAccess::make_dir_recursive_absolute(dir);

	// The second shard is removed before and after the test so that a leftover
	// file from a previous run cannot turn the incomplete set into a complete one.
	const String first = dir.path_join("tiny-00001-of-00002.gguf");
	const String second = dir.path_join("tiny-00002-of-00002.gguf");
	if (FileAccess::exists(second)) {
		(void)DirAccess::remove_absolute(second);
	}
	CHECK(LlamaCppTestSupport::write_bytes(first, LlamaCppTestSupport::gguf_header(3, 1, 1)));

	Dictionary incomplete = LlamaCppAPILoader::validate_gguf_file(first);
	CHECK_FALSE(LlamaCppTestSupport::dict_ok(incomplete));
	CHECK_FALSE(bool(incomplete["split_shards_ok"]));
	CHECK(int64_t(incomplete["split_count"]) == 2);

	CHECK(LlamaCppTestSupport::write_bytes(second, LlamaCppTestSupport::gguf_header(3, 1, 1)));

	Dictionary complete = LlamaCppAPILoader::validate_gguf_file(first);
	CHECK(LlamaCppTestSupport::dict_ok(complete));
	CHECK(bool(complete["split_shards_ok"]));

	(void)DirAccess::remove_absolute(second);
}

TEST_CASE("[Modules][LlamaCpp] unloaded model refuses to load and reports defaults") {
	Ref<LlamaCppModel> model;
	model.instantiate();
	CHECK_FALSE(model->is_loaded());
	CHECK(model->get_embedding_size() == 0);
	CHECK(model->get_vocab_size() == 0);
	CHECK(model->tokenize("hello", true, true).is_empty());
	CHECK(model->detokenize(PackedInt32Array()).is_empty());

	Error err = model->load_from_file("this_model_does_not_exist.gguf");
	CHECK(err != OK);
	CHECK_FALSE(model->get_last_error().is_empty());
}

TEST_CASE("[Modules][LlamaCpp] unattached session refuses work and keeps defaults") {
	LlamaCppSession *session = memnew(LlamaCppSession);

	CHECK_FALSE(session->is_ready());
	CHECK_FALSE(session->is_generating());
	CHECK(session->get_model().is_null());
	CHECK(session->generate("hello").is_empty());
	CHECK(session->chat(Array()).is_empty());
	CHECK(session->generate_async("hello") == -1);
	CHECK(session->chat_async(Array()) == -1);
	CHECK_FALSE(session->get_last_error().is_empty());
	CHECK(session->attach_model(Ref<LlamaCppModel>(), 4096) != OK);

	CHECK(session->get_max_tokens() == 512);
	CHECK(Math::abs(session->get_temperature() - 0.7f) < 1e-5f);
	CHECK(session->get_top_k() == 40);
	CHECK(session->get_seed() == -1);
	CHECK(session->get_grammar_root() == "root");
	CHECK(session->get_context_shift() == false);
	CHECK(session->get_context_used() == 0);

	session->set_top_p(3.0f);
	CHECK(session->get_top_p() == 1.0f); // clamped
	session->set_max_tokens(0);
	CHECK(session->get_max_tokens() == 1); // at least one token

	memdelete(session);
}

TEST_CASE("[Modules][LlamaCpp] unattached embeddings refuse work") {
	Ref<LlamaCppEmbeddings> embeddings;
	embeddings.instantiate();
	CHECK_FALSE(embeddings->is_ready());
	CHECK(embeddings->get_embedding_size() == 0);
	CHECK(embeddings->embed("hello").is_empty());
	CHECK(embeddings->embed_batch(PackedStringArray()).is_empty());
	CHECK_FALSE(embeddings->get_last_error().is_empty());
}
