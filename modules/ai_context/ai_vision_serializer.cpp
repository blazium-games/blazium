/**************************************************************************/
/*  ai_vision_serializer.cpp                                              */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             BLAZIUM ENGINE                             */
/*                          https://blazium.app                           */
/**************************************************************************/

#include "ai_vision_serializer.h"

#include "core/config/project_settings.h"
#include "core/core_bind.h"
#include "core/io/json.h"
#include "core/math/math_funcs.h"
#include "core/object/class_db.h"
#include "core/object/object.h"
#include "scene/2d/node_2d.h"
#include "scene/3d/node_3d.h"
#include "scene/gui/control.h"
#include "scene/main/node.h"
#include "scene/main/viewport.h"
#include "scene/resources/texture.h"

static constexpr int AI_FRAME_COMPARE_SIZE = 64;
static const char32_t *AI_ASCII_RAMP = U" .:-=+*#%@";
static constexpr int AI_ASCII_RAMP_LEN = 10;

void AIVisionSerializer::_bind_methods() {
	ClassDB::bind_method(D_METHOD("capture_image", "src", "target_width", "target_height", "grayscale", "region"), &AIVisionSerializer::capture_image, DEFVAL(64), DEFVAL(64), DEFVAL(true), DEFVAL(Rect2i()));
	ClassDB::bind_method(D_METHOD("capture_viewport_grayscale", "viewport", "width", "height", "region"), &AIVisionSerializer::capture_viewport_grayscale, DEFVAL(0), DEFVAL(0), DEFVAL(Rect2i()));
	ClassDB::bind_method(D_METHOD("image_to_ascii", "image", "cols", "rows"), &AIVisionSerializer::image_to_ascii, DEFVAL(48), DEFVAL(24));
	ClassDB::bind_method(D_METHOD("image_to_base64_png", "image"), &AIVisionSerializer::image_to_base64_png);
	ClassDB::bind_method(D_METHOD("image_to_float_tensor", "image", "normalize_0_1"), &AIVisionSerializer::image_to_float_tensor, DEFVAL(true));

	ClassDB::bind_method(D_METHOD("compute_frame_delta", "prev", "curr"), &AIVisionSerializer::compute_frame_delta);
	ClassDB::bind_method(D_METHOD("should_update_frame", "frame", "delta_threshold"), &AIVisionSerializer::should_update_frame, DEFVAL(0.02f));
	ClassDB::bind_method(D_METHOD("reset_last_frame"), &AIVisionSerializer::reset_last_frame);

	ClassDB::bind_method(D_METHOD("register_adapter", "name", "serializer"), &AIVisionSerializer::register_adapter);
	ClassDB::bind_method(D_METHOD("unregister_adapter", "name"), &AIVisionSerializer::unregister_adapter);
	ClassDB::bind_method(D_METHOD("has_adapter", "name"), &AIVisionSerializer::has_adapter);
	ClassDB::bind_method(D_METHOD("get_adapter_names"), &AIVisionSerializer::get_adapter_names);
	ClassDB::bind_method(D_METHOD("clear_adapters"), &AIVisionSerializer::clear_adapters);

	ClassDB::bind_method(D_METHOD("serialize_node_state", "node", "max_depth", "property_whitelist"), &AIVisionSerializer::serialize_node_state, DEFVAL(3), DEFVAL(PackedStringArray()));
	ClassDB::bind_method(D_METHOD("diff_state", "prev", "curr"), &AIVisionSerializer::diff_state);
	ClassDB::bind_method(D_METHOD("serialize_dict_to_markdown", "state", "title"), &AIVisionSerializer::serialize_dict_to_markdown, DEFVAL(String()));
	ClassDB::bind_method(D_METHOD("build_state_context", "base_state"), &AIVisionSerializer::build_state_context, DEFVAL(Dictionary()));
}

Ref<Image> AIVisionSerializer::capture_image(const Ref<Image> &p_src, int p_target_width, int p_target_height, bool p_grayscale, Rect2i p_region) const {
	ERR_FAIL_COND_V(p_src.is_null() || p_src->is_empty(), Ref<Image>());

	const Rect2i full(Point2i(), p_src->get_size());
	Rect2i region = full;
	if (p_region.has_area()) {
		region = p_region.intersection(full);
		if (!region.has_area()) {
			region = full;
		}
	}

	// get_region() returns a new image, so the source is never mutated.
	Ref<Image> img = p_src->get_region(region);
	ERR_FAIL_COND_V(img.is_null() || img->is_empty(), Ref<Image>());

	if (p_grayscale) {
		img->convert(Image::FORMAT_L8);
	}
	if (p_target_width > 0 && p_target_height > 0 && (img->get_width() != p_target_width || img->get_height() != p_target_height)) {
		img->resize(p_target_width, p_target_height, Image::INTERPOLATE_BILINEAR);
	}
	return img;
}

Ref<Image> AIVisionSerializer::capture_viewport_grayscale(Viewport *p_viewport, int p_width, int p_height, Rect2i p_region) const {
	ERR_FAIL_NULL_V(p_viewport, Ref<Image>());
	Ref<ViewportTexture> tex = p_viewport->get_texture();
	ERR_FAIL_COND_V(tex.is_null(), Ref<Image>());
	Ref<Image> frame = tex->get_image();
	if (frame.is_null()) {
		return Ref<Image>();
	}
	// 0 means "use ai_context/vision/default_width|height" from the project settings.
	const int width = p_width > 0 ? p_width : (int)(double)GLOBAL_GET("ai_context/vision/default_width");
	const int height = p_height > 0 ? p_height : (int)(double)GLOBAL_GET("ai_context/vision/default_height");
	return capture_image(frame, width, height, true, p_region);
}

String AIVisionSerializer::image_to_ascii(const Ref<Image> &p_image, int p_cols, int p_rows) const {
	ERR_FAIL_COND_V(p_cols <= 0 || p_rows <= 0, String());
	Ref<Image> small = capture_image(p_image, p_cols, p_rows, true);
	if (small.is_null()) {
		return String();
	}

	String out;
	for (int y = 0; y < p_rows; y++) {
		for (int x = 0; x < p_cols; x++) {
			float luma = small->get_pixel(x, y).r;
			int idx = CLAMP((int)Math::round(luma * (AI_ASCII_RAMP_LEN - 1)), 0, AI_ASCII_RAMP_LEN - 1);
			out += String::chr(AI_ASCII_RAMP[idx]);
		}
		if (y + 1 < p_rows) {
			out += "\n";
		}
	}
	return out;
}

String AIVisionSerializer::image_to_base64_png(const Ref<Image> &p_image) const {
	ERR_FAIL_COND_V(p_image.is_null() || p_image->is_empty(), String());
	Vector<uint8_t> png = p_image->save_png_to_buffer();
	ERR_FAIL_COND_V(png.is_empty(), String());
	return CoreBind::Marshalls::get_singleton()->raw_to_base64(png);
}

PackedFloat32Array AIVisionSerializer::image_to_float_tensor(const Ref<Image> &p_image, bool p_normalize_0_1) const {
	PackedFloat32Array out;
	Ref<Image> gray = capture_image(p_image, 0, 0, true);
	if (gray.is_null()) {
		return out;
	}
	PackedByteArray data = gray->get_data();
	const int count = data.size();
	out.resize(count);
	float *w = out.ptrw();
	const uint8_t *r = data.ptr();
	const float scale = p_normalize_0_1 ? (1.0f / 255.0f) : 1.0f;
	for (int i = 0; i < count; i++) {
		w[i] = (float)r[i] * scale;
	}
	return out;
}

float AIVisionSerializer::compute_frame_delta(const Ref<Image> &p_prev, const Ref<Image> &p_curr) const {
	if (p_prev.is_null() || p_prev->is_empty() || p_curr.is_null() || p_curr->is_empty()) {
		return 1.0f;
	}
	Ref<Image> a = capture_image(p_prev, AI_FRAME_COMPARE_SIZE, AI_FRAME_COMPARE_SIZE, true);
	Ref<Image> b = capture_image(p_curr, AI_FRAME_COMPARE_SIZE, AI_FRAME_COMPARE_SIZE, true);
	if (a.is_null() || b.is_null()) {
		return 1.0f;
	}
	PackedByteArray da = a->get_data();
	PackedByteArray db = b->get_data();
	const int n = MIN(da.size(), db.size());
	if (n == 0) {
		return 1.0f;
	}
	const uint8_t *pa = da.ptr();
	const uint8_t *pb = db.ptr();
	uint64_t sum = 0;
	for (int i = 0; i < n; i++) {
		const int diff = (int)pa[i] - (int)pb[i];
		sum += (uint64_t)(diff < 0 ? -diff : diff);
	}
	return (float)((double)sum / ((double)n * 255.0));
}

bool AIVisionSerializer::should_update_frame(const Ref<Image> &p_frame, float p_delta_threshold) {
	if (p_frame.is_null() || p_frame->is_empty()) {
		return false;
	}
	if (last_frame.is_null()) {
		last_frame = capture_image(p_frame, AI_FRAME_COMPARE_SIZE, AI_FRAME_COMPARE_SIZE, true);
		return true;
	}
	if (compute_frame_delta(last_frame, p_frame) >= p_delta_threshold) {
		last_frame = capture_image(p_frame, AI_FRAME_COMPARE_SIZE, AI_FRAME_COMPARE_SIZE, true);
		return true;
	}
	return false;
}

void AIVisionSerializer::reset_last_frame() {
	last_frame.unref();
}

void AIVisionSerializer::register_adapter(const String &p_name, const Callable &p_serializer) {
	ERR_FAIL_COND_MSG(p_name.is_empty(), "Adapter name must not be empty.");
	ERR_FAIL_COND_MSG(!p_serializer.is_valid(), "Adapter callable is not valid.");
	adapters[p_name] = p_serializer;
}

void AIVisionSerializer::unregister_adapter(const String &p_name) {
	adapters.erase(p_name);
}

bool AIVisionSerializer::has_adapter(const String &p_name) const {
	return adapters.has(p_name);
}

PackedStringArray AIVisionSerializer::get_adapter_names() const {
	PackedStringArray names;
	for (const KeyValue<String, Callable> &E : adapters) {
		names.push_back(E.key);
	}
	names.sort();
	return names;
}

void AIVisionSerializer::clear_adapters() {
	adapters.clear();
}

Dictionary AIVisionSerializer::serialize_node_state(Node *p_node, int p_max_depth, PackedStringArray p_property_whitelist) const {
	Dictionary d;
	ERR_FAIL_NULL_V(p_node, d);

	d["name"] = String(p_node->get_name());
	d["class"] = p_node->get_class();

	// Skip engine-internal groups (prefixed with "_") so the snapshot only shows game-defined groups.
	List<Node::GroupInfo> group_list;
	p_node->get_groups(&group_list);
	Array group_names;
	for (const Node::GroupInfo &gi : group_list) {
		const String name = String(gi.name);
		if (!name.begins_with("_")) {
			group_names.push_back(name);
		}
	}
	if (!group_names.is_empty()) {
		d["groups"] = group_names;
	}

	if (Node2D *n2 = Object::cast_to<Node2D>(p_node)) {
		d["position"] = n2->get_position();
	} else if (Node3D *n3 = Object::cast_to<Node3D>(p_node)) {
		d["position"] = n3->get_position();
	} else if (Control *ctrl = Object::cast_to<Control>(p_node)) {
		d["position"] = ctrl->get_position();
	}

	Variant text = p_node->get("text");
	if (text.get_type() == Variant::STRING) {
		d["text"] = text;
	}

	if (!p_property_whitelist.is_empty()) {
		Dictionary props;
		for (const String &prop : p_property_whitelist) {
			Variant v = p_node->get(prop);
			if (v.get_type() != Variant::NIL) {
				props[prop] = v;
			}
		}
		if (!props.is_empty()) {
			d["properties"] = props;
		}
	}

	if (p_max_depth > 0) {
		TypedArray<Node> kids = p_node->get_children(false);
		if (!kids.is_empty()) {
			Array children;
			for (int i = 0; i < kids.size(); i++) {
				Node *child = Object::cast_to<Node>(kids[i]);
				if (child) {
					children.push_back(serialize_node_state(child, p_max_depth - 1, p_property_whitelist));
				}
			}
			d["children"] = children;
		}
	}
	return d;
}

// Flattens nested dictionaries into "a/b/c" paths so the diff stays small and easy to read in prompts.
static void _diff_recursive(const Dictionary &p_prev, const Dictionary &p_curr, const String &p_prefix, Dictionary &r_added, Dictionary &r_changed, Array &r_removed) {
	Array curr_keys = p_curr.keys();
	for (int i = 0; i < curr_keys.size(); i++) {
		const Variant key = curr_keys[i];
		const String path = p_prefix.is_empty() ? String(key) : p_prefix + "/" + String(key);
		const Variant cv = p_curr[key];

		if (!p_prev.has(key)) {
			r_added[path] = cv;
			continue;
		}
		const Variant pv = p_prev[key];
		if (pv.get_type() == Variant::DICTIONARY && cv.get_type() == Variant::DICTIONARY) {
			_diff_recursive(pv, cv, path, r_added, r_changed, r_removed);
		} else if (pv != cv) {
			r_changed[path] = cv;
		}
	}

	Array prev_keys = p_prev.keys();
	for (int i = 0; i < prev_keys.size(); i++) {
		const Variant key = prev_keys[i];
		if (!p_curr.has(key)) {
			r_removed.push_back(p_prefix.is_empty() ? String(key) : p_prefix + "/" + String(key));
		}
	}
}

Dictionary AIVisionSerializer::diff_state(const Dictionary &p_prev, const Dictionary &p_curr) const {
	Dictionary added;
	Dictionary changed;
	Array removed;
	_diff_recursive(p_prev, p_curr, "", added, changed, removed);

	Dictionary out;
	out["added"] = added;
	out["changed"] = changed;
	out["removed"] = removed;
	return out;
}

static void _markdown_recursive(const Dictionary &p_dict, int p_indent, String &r_out) {
	Array keys = p_dict.keys();
	keys.sort();
	const String pad = String(" ").repeat(p_indent * 2);
	for (int i = 0; i < keys.size(); i++) {
		const Variant key = keys[i];
		const Variant value = p_dict[key];
		const String line = pad + "- **" + String(key) + "**";

		if (value.get_type() == Variant::DICTIONARY) {
			r_out += line + ":\n";
			_markdown_recursive(value, p_indent + 1, r_out);
		} else if (value.get_type() == Variant::ARRAY) {
			r_out += line + ":\n";
			Array items = value;
			for (int j = 0; j < items.size(); j++) {
				const Variant item = items[j];
				const String item_pad = String(" ").repeat((p_indent + 1) * 2);
				if (item.get_type() == Variant::DICTIONARY) {
					r_out += item_pad + "-\n";
					_markdown_recursive(item, p_indent + 2, r_out);
				} else {
					r_out += item_pad + "- " + String(item) + "\n";
				}
			}
		} else {
			r_out += line + ": " + String(value) + "\n";
		}
	}
}

String AIVisionSerializer::serialize_dict_to_markdown(const Dictionary &p_state, const String &p_title) const {
	String out;
	if (!p_title.is_empty()) {
		out += "## " + p_title + "\n";
	}
	_markdown_recursive(p_state, 0, out);
	return out;
}

String AIVisionSerializer::build_state_context(const Dictionary &p_base_state) const {
	Dictionary merged = p_base_state.duplicate();
	for (const String &name : get_adapter_names()) {
		const Callable *cb = adapters.getptr(name);
		if (!cb || !cb->is_valid()) {
			continue;
		}
		Variant result = cb->call();
		if (result.get_type() == Variant::DICTIONARY || result.get_type() == Variant::STRING) {
			merged[name] = result;
		}
	}
	return serialize_dict_to_markdown(merged, "Game State");
}

AIVisionSerializer::AIVisionSerializer() {
}

AIVisionSerializer::~AIVisionSerializer() {
}
