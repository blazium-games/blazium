/**************************************************************************/
/*  justamcp_image_registry.cpp                                           */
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

#include "justamcp_image_registry.h"

#include "core/variant/variant.h"

#include "core/os/mutex.h"
#include "core/templates/hash_map.h"
#include "core/templates/vector.h"

struct JustAMCPStoredImage {
	int64_t id = 0;
	String base64;
	String mime_type;
	int width = 0;
	int height = 0;
	int64_t byte_length = 0;
};

static Mutex g_image_registry_mutex;
static int64_t g_next_image_id = 1;
static HashMap<int64_t, JustAMCPStoredImage> g_images;
static Vector<int64_t> g_image_order;

static int64_t _estimate_base64_bytes(const String &p_b64) {
	const int64_t len = p_b64.length();
	if (len <= 0) {
		return 0;
	}
	int64_t pad = 0;
	if (len >= 1 && p_b64[len - 1] == '=') {
		pad++;
	}
	if (len >= 2 && p_b64[len - 2] == '=') {
		pad++;
	}
	return MAX((int64_t)0, (len * 3) / 4 - pad);
}

static bool _is_image_payload_key(const String &p_key) {
	return p_key == "image_data" || p_key == "image_base64" || p_key == "png_base64" || p_key == "base64" || p_key == "png" || p_key == "image";
}

Dictionary JustAMCPImageRegistry::register_image(const String &p_base64, const String &p_mime_type, int p_width, int p_height) {
	String mime = p_mime_type.is_empty() ? String("image/png") : p_mime_type;
	String data = p_base64;
	if (data.begins_with("data:")) {
		const int comma = data.find(",");
		if (comma > 5) {
			const String header = data.substr(5, comma - 5);
			const int semi = header.find(";");
			if (semi > 0) {
				mime = header.substr(0, semi);
			}
			data = data.substr(comma + 1);
		}
	}

	JustAMCPStoredImage stored;
	stored.base64 = data;
	stored.mime_type = mime;
	stored.width = p_width;
	stored.height = p_height;
	stored.byte_length = _estimate_base64_bytes(data);

	{
		MutexLock lock(g_image_registry_mutex);
		stored.id = g_next_image_id++;
		g_images.insert(stored.id, stored);
		g_image_order.push_back(stored.id);
		while (g_image_order.size() > MAX_STORED_IMAGES) {
			const int64_t old_id = g_image_order[0];
			g_image_order.remove_at(0);
			g_images.erase(old_id);
		}
	}

	Dictionary handle;
	handle["__blazium_image_id"] = stored.id;
	handle["mime_type"] = stored.mime_type;
	handle["width"] = stored.width;
	handle["height"] = stored.height;
	handle["byte_length"] = stored.byte_length;
	return handle;
}

bool JustAMCPImageRegistry::resolve_image_content(int64_t p_id, Dictionary &r_content) {
	MutexLock lock(g_image_registry_mutex);
	if (!g_images.has(p_id)) {
		return false;
	}
	const JustAMCPStoredImage &img = g_images[p_id];
	r_content = Dictionary();
	r_content["type"] = "image";
	r_content["data"] = img.base64;
	r_content["mimeType"] = img.mime_type;
	return true;
}

bool JustAMCPImageRegistry::is_image_handle(const Dictionary &p_dict) {
	return p_dict.has("__blazium_image_id");
}

String JustAMCPImageRegistry::format_handle_placeholder(const Dictionary &p_handle) {
	const int64_t id = int64_t(p_handle.get("__blazium_image_id", 0));
	const String mime = String(p_handle.get("mime_type", "image/png"));
	const int w = int(p_handle.get("width", 0));
	const int h = int(p_handle.get("height", 0));
	if (w > 0 && h > 0) {
		return vformat("[image #%d: %s, %dx%d]", id, mime, w, h);
	}
	const int64_t bytes = int64_t(p_handle.get("byte_length", 0));
	return vformat("[image #%d: %s, %d bytes]", id, mime, bytes);
}

static Variant _redact_variant(const Variant &p_val, Array &r_image_contents, int p_depth);

static Dictionary _redact_dict(const Dictionary &p_dict, Array &r_image_contents, int p_depth) {
	if (p_depth > 16) {
		return p_dict;
	}
	if (JustAMCPImageRegistry::is_image_handle(p_dict)) {
		if (r_image_contents.size() < JustAMCPImageRegistry::MAX_IMAGES_PER_CALL) {
			Dictionary content;
			if (JustAMCPImageRegistry::resolve_image_content(int64_t(p_dict.get("__blazium_image_id", 0)), content)) {
				r_image_contents.push_back(content);
			}
		}
		return p_dict;
	}

	Dictionary out;
	const int width = int(p_dict.get("width", 0));
	const int height = int(p_dict.get("height", 0));
	const String mime = String(p_dict.get("mime_type", p_dict.get("mimeType", "image/png")));

	Array keys = p_dict.keys();
	for (int i = 0; i < keys.size(); i++) {
		const Variant &k = keys[i];
		const String ks = String(k);
		const Variant &v = p_dict[k];
		if (_is_image_payload_key(ks) && v.get_type() == Variant::STRING) {
			const String s = String(v);
			// Only redact substantial base64 payloads (>= 64 chars) so paths like "res://icon.png" remain untouched.
			if (s.length() >= 64 && !s.begins_with("res://") && !s.begins_with("user://") && !s.contains("/") && !s.contains("\\")) {
				Dictionary handle = JustAMCPImageRegistry::register_image(s, mime, width, height);
				out[k] = handle;
				if (r_image_contents.size() < JustAMCPImageRegistry::MAX_IMAGES_PER_CALL) {
					Dictionary content;
					if (JustAMCPImageRegistry::resolve_image_content(int64_t(handle["__blazium_image_id"]), content)) {
						r_image_contents.push_back(content);
					}
				}
				continue;
			}
			if (s.begins_with("data:image/") && s.contains(";base64,")) {
				Dictionary handle = JustAMCPImageRegistry::register_image(s, mime, width, height);
				out[k] = handle;
				if (r_image_contents.size() < JustAMCPImageRegistry::MAX_IMAGES_PER_CALL) {
					Dictionary content;
					if (JustAMCPImageRegistry::resolve_image_content(int64_t(handle["__blazium_image_id"]), content)) {
						r_image_contents.push_back(content);
					}
				}
				continue;
			}
		}
		out[k] = _redact_variant(v, r_image_contents, p_depth + 1);
	}
	return out;
}

static Variant _redact_variant(const Variant &p_val, Array &r_image_contents, int p_depth) {
	if (p_depth > 16) {
		return p_val;
	}
	if (p_val.get_type() == Variant::DICTIONARY) {
		return _redact_dict(Dictionary(p_val), r_image_contents, p_depth);
	}
	if (p_val.get_type() == Variant::ARRAY) {
		Array src = p_val;
		Array dst;
		dst.resize(src.size());
		for (int i = 0; i < src.size(); i++) {
			dst[i] = _redact_variant(src[i], r_image_contents, p_depth + 1);
		}
		return dst;
	}
	return p_val;
}

Dictionary JustAMCPImageRegistry::redact_result(const Dictionary &p_result, Array &r_image_contents) {
	r_image_contents.clear();
	return _redact_dict(p_result, r_image_contents, 0);
}

void JustAMCPImageRegistry::clear() {
	MutexLock lock(g_image_registry_mutex);
	g_images.clear();
	g_image_order.clear();
	g_next_image_id = 1;
}
