/**************************************************************************/
/*  luau_bytecode_format.cpp                                              */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             BLAZIUM ENGINE                             */
/*                          https://blazium.app                           */
/**************************************************************************/
/* Copyright (c) 2024-present Blazium Engine contributors.                */
/*                                                                        */
/* Permission is hereby granted, free of charge, to any person obtaining  */
/* a copy of this software and associated documentation files (the        */
/* "Software"), to deal in the Software without restriction, including    */
/* without limitation the rights to use, copy, modify, merge, publish,    */
/* distribute, sublicense, and/or sell copies of the Software, and to     */
/* permit persons to whom the Software is furnished to do so, subject to  */
/* the following conditions:                                              */
/*                                                                        */
/* The above copyright notice and this permission notice shall be         */
/* included in all copies or substantial portions of the Software.        */
/*                                                                        */
/* THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,        */
/* EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF     */
/* MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. */
/* IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY   */
/* CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT,   */
/* TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE      */
/* SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.                 */
/**************************************************************************/

#include "luau_bytecode_format.h"

#include "luau_class_info.h"

#include "core/crypto/crypto_core.h"
#include "core/io/compression.h"

using namespace luau_module;

namespace {
constexpr int MAX_LUAU_BYTECODE = 16 * 1024 * 1024;
constexpr int EXPORT_KEY_LEN = 16;
// A pack can come from somebody else, so the settings in front of the bytecode are limited.
constexpr int MAX_SETTINGS_LENGTH = 256 * 1024;
constexpr int MAX_SETTINGS_LINES = 4096;

bool fill_export_key(uint8_t *p_dst, int p_len) {
	CryptoCore::RandomGenerator rng;
	return rng.init() == OK && rng.get_random_bytes(p_dst, p_len) == OK;
}

void write_u32(uint8_t *p_dst, uint32_t p_value) {
	p_dst[0] = p_value & 0xff;
	p_dst[1] = (p_value >> 8) & 0xff;
	p_dst[2] = (p_value >> 16) & 0xff;
	p_dst[3] = (p_value >> 24) & 0xff;
}

uint32_t read_u32(const uint8_t *p_src) {
	return (uint32_t)p_src[0] | ((uint32_t)p_src[1] << 8) | ((uint32_t)p_src[2] << 16) | ((uint32_t)p_src[3] << 24);
}
} //namespace

Vector<uint8_t> LuauBytecodeFormat::decrypt_export_data(const Vector<uint8_t> &p_data) {
	if (p_data.size() < 4 || memcmp(p_data.ptr(), MAGIC_ENCRYPT, 4) != 0) {
		return p_data;
	}
	if (p_data.size() < 5) {
		return Vector<uint8_t>();
	}
	const int key_len = p_data[4];
	if (key_len < 8 || key_len > 64 || p_data.size() < 5 + key_len) {
		return Vector<uint8_t>();
	}
	const uint8_t *key = p_data.ptr() + 5;
	const int payload = p_data.size() - (5 + key_len);
	Vector<uint8_t> decrypted;
	decrypted.resize(payload);
	const uint8_t *src = p_data.ptr() + 5 + key_len;
	for (int i = 0; i < payload; i++) {
		decrypted.write[i] = src[i] ^ key[i % key_len];
	}
	return decrypted;
}

Vector<uint8_t> LuauBytecodeFormat::encrypt_data(const Vector<uint8_t> &p_data) {
	uint8_t key[EXPORT_KEY_LEN];
	if (!fill_export_key(key, EXPORT_KEY_LEN)) {
		return Vector<uint8_t>();
	}
	Vector<uint8_t> encrypted;
	encrypted.resize(5 + EXPORT_KEY_LEN + p_data.size());
	memcpy(encrypted.ptrw(), MAGIC_ENCRYPT, 4);
	encrypted.write[4] = (uint8_t)EXPORT_KEY_LEN;
	memcpy(encrypted.ptrw() + 5, key, EXPORT_KEY_LEN);
	if (p_data.size() > 0) {
		memcpy(encrypted.ptrw() + 5 + EXPORT_KEY_LEN, p_data.ptr(), p_data.size());
	}
	for (int i = 0; i < p_data.size(); i++) {
		encrypted.write[5 + EXPORT_KEY_LEN + i] ^= key[i % EXPORT_KEY_LEN];
	}
	return encrypted;
}

Vector<uint8_t> LuauBytecodeFormat::wrap_raw(const PackedByteArray &p_bytecode) {
	Vector<uint8_t> out;
	out.resize(4 + p_bytecode.size());
	memcpy(out.ptrw(), MAGIC_RAW, 4);
	memcpy(out.ptrw() + 4, p_bytecode.ptr(), p_bytecode.size());
	return out;
}

Vector<uint8_t> LuauBytecodeFormat::wrap_compressed(const PackedByteArray &p_bytecode) {
	const int max_compressed = Compression::get_max_compressed_buffer_size(p_bytecode.size(), Compression::MODE_ZSTD);
	Vector<uint8_t> compressed;
	compressed.resize(max_compressed);
	const int compressed_size = Compression::compress(compressed.ptrw(), p_bytecode.ptr(), p_bytecode.size(), Compression::MODE_ZSTD);
	if (compressed_size <= 0) {
		return wrap_raw(p_bytecode);
	}
	compressed.resize(compressed_size);
	if (p_bytecode.size() <= 0 || p_bytecode.size() > MAX_LUAU_BYTECODE) {
		return wrap_raw(p_bytecode);
	}

	Vector<uint8_t> out;
	out.resize(8 + compressed_size);
	memcpy(out.ptrw(), MAGIC_ZSTD, 4);
	write_u32(out.ptrw() + 4, (uint32_t)p_bytecode.size());
	memcpy(out.ptrw() + 8, compressed.ptr(), compressed_size);
	return out;
}

Vector<uint8_t> LuauBytecodeFormat::wrap_for_write(const PackedByteArray &p_bytecode, const LuauBytecodeWriteOptions &p_opts) {
	Vector<uint8_t> wrapped = p_opts.compress ? wrap_compressed(p_bytecode) : wrap_raw(p_bytecode);
	if (p_opts.encrypt) {
		wrapped = encrypt_data(wrapped);
	}
	return wrapped;
}

PackedByteArray LuauBytecodeFormat::add_settings(const PackedByteArray &p_bytecode, const String &p_source) {
	String settings;
	for (const String &source_line : p_source.split("\n")) {
		const String line = source_line.strip_edges();
		if (line.begins_with("--!") || (line.begins_with("---") && line.substr(3).strip_edges().begins_with("@"))) {
			settings += line + "\n";
		}
	}
	// The parent class has to be known before the script runs.
	LuauClassInfo info;
	LuauClassInfo::parse_global_class_metadata_from_source(p_source, &info);
	settings += vformat("extends = \"%s\"\n", info.extends);

	const CharString text = settings.utf8();
	ERR_FAIL_COND_V_MSG(text.length() > MAX_SETTINGS_LENGTH || settings.count("\n") > MAX_SETTINGS_LINES, PackedByteArray(), "The Luau script has too many settings in comments.");

	PackedByteArray out;
	out.resize(8 + text.length() + p_bytecode.size());
	memcpy(out.ptrw(), MAGIC_SETTINGS, 4);
	write_u32(out.ptrw() + 4, (uint32_t)text.length());
	memcpy(out.ptrw() + 8, text.get_data(), text.length());
	memcpy(out.ptrw() + 8 + text.length(), p_bytecode.ptr(), p_bytecode.size());
	return out;
}

String LuauBytecodeFormat::take_settings(PackedByteArray &r_bytecode) {
	if (r_bytecode.size() < 4 || memcmp(r_bytecode.ptr(), MAGIC_SETTINGS, 4) != 0) {
		return String();
	}
	const uint32_t length = r_bytecode.size() < 8 ? UINT32_MAX : read_u32(r_bytecode.ptr() + 4);
	if (length > (uint32_t)MAX_SETTINGS_LENGTH || length > (uint32_t)r_bytecode.size() - 8) {
		r_bytecode.clear();
		return String();
	}
	const String settings = String::utf8(reinterpret_cast<const char *>(r_bytecode.ptr() + 8), length);
	if (settings.count("\n") > MAX_SETTINGS_LINES) {
		r_bytecode.clear();
		return String();
	}
	r_bytecode = r_bytecode.slice(8 + length);
	return settings;
}

PackedByteArray LuauBytecodeFormat::unwrap(const Vector<uint8_t> &p_file_data, bool *r_was_compressed) {
	PackedByteArray result;
	if (p_file_data.size() < 4) {
		result.resize(p_file_data.size());
		memcpy(result.ptrw(), p_file_data.ptr(), p_file_data.size());
		return result;
	}

	const char *magic = reinterpret_cast<const char *>(p_file_data.ptr());
	const int payload_size = p_file_data.size() - 4;
	const uint8_t *payload = p_file_data.ptr() + 4;

	if (memcmp(magic, MAGIC_RAW, 4) == 0) {
		if (r_was_compressed) {
			*r_was_compressed = false;
		}
		result.resize(payload_size);
		memcpy(result.ptrw(), payload, payload_size);
		return result;
	}

	if (memcmp(magic, MAGIC_ZSTD, 4) == 0) {
		if (r_was_compressed) {
			*r_was_compressed = true;
		}
		if (payload_size < 4) {
			result.clear();
			return result;
		}
		const uint32_t raw_size = read_u32(payload);
		if (raw_size == 0 || raw_size > (uint32_t)MAX_LUAU_BYTECODE) {
			result.clear();
			return result;
		}
		result.resize((int)raw_size);
		const int decompressed_size = Compression::decompress(result.ptrw(), (int)raw_size, payload + 4, payload_size - 4, Compression::MODE_ZSTD);
		if (decompressed_size != (int)raw_size) {
			result.clear();
		}
		return result;
	}

	if (r_was_compressed) {
		*r_was_compressed = false;
	}
	result.resize(p_file_data.size());
	memcpy(result.ptrw(), p_file_data.ptr(), p_file_data.size());
	return result;
}
