/**************************************************************************/
/*  dragonbones_resource.cpp                                              */
/**************************************************************************/
/*                         This file is part of:                          */
/*                            BLAZIUM ENGINE                              */
/*                        https://blazium.app                             */
/**************************************************************************/
/* Copyright (c) 2024-present Blazium Engine contributors.                */
/* Copyright (c) 2014-present Godot Engine contributors (see AUTHORS.md). */
/* Copyright (c) 2007-2014 Juan Linietsky, Ariel Manzur.                  */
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

#include "dragonbones_resource.h"

#include "dragonbones_adapter.h"
#include "dragonbones_data_check.h"

#include "core/io/file_access.h"
#include "core/io/json.h"
#include "core/io/marshalls.h"
#include "core/object/class_db.h"

#include <algorithm>
#include <iterator>

void DragonBonesResource::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_skeleton_file", "path"), &DragonBonesResource::set_skeleton_file);
	ClassDB::bind_method(D_METHOD("get_skeleton_file"), &DragonBonesResource::get_skeleton_file);
	ClassDB::bind_method(D_METHOD("set_skeleton_data", "data"), &DragonBonesResource::set_skeleton_data);
	ClassDB::bind_method(D_METHOD("get_skeleton_data"), &DragonBonesResource::get_skeleton_data);
	ClassDB::bind_method(D_METHOD("set_atlas_file", "path"), &DragonBonesResource::set_atlas_file);
	ClassDB::bind_method(D_METHOD("get_atlas_file"), &DragonBonesResource::get_atlas_file);
	ClassDB::bind_method(D_METHOD("set_atlas_data", "data"), &DragonBonesResource::set_atlas_data);
	ClassDB::bind_method(D_METHOD("get_atlas_data"), &DragonBonesResource::get_atlas_data);
	ClassDB::bind_method(D_METHOD("set_texture", "texture"), &DragonBonesResource::set_texture);
	ClassDB::bind_method(D_METHOD("get_texture"), &DragonBonesResource::get_texture);
	ClassDB::bind_method(D_METHOD("set_scale", "scale"), &DragonBonesResource::set_scale);
	ClassDB::bind_method(D_METHOD("get_scale"), &DragonBonesResource::get_scale);

	ClassDB::bind_method(D_METHOD("get_data_name"), &DragonBonesResource::get_data_name);
	ClassDB::bind_method(D_METHOD("get_armature_names"), &DragonBonesResource::get_armature_names);
	ClassDB::bind_method(D_METHOD("get_animation_names", "armature"), &DragonBonesResource::get_animation_names, DEFVAL(String()));
	ClassDB::bind_method(D_METHOD("get_default_armature"), &DragonBonesResource::get_default_armature);

	ADD_PROPERTY(PropertyInfo(Variant::STRING, "skeleton_file", PROPERTY_HINT_FILE, "*_ske.json,*.dbbin,*.json"), "set_skeleton_file", "get_skeleton_file");
	ADD_PROPERTY(PropertyInfo(Variant::PACKED_BYTE_ARRAY, "skeleton_data", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NO_EDITOR | PROPERTY_USAGE_STORAGE), "set_skeleton_data", "get_skeleton_data");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "atlas_file", PROPERTY_HINT_FILE, "*_tex.json,*.json"), "set_atlas_file", "get_atlas_file");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "atlas_data", PROPERTY_HINT_MULTILINE_TEXT, "", PROPERTY_USAGE_NO_EDITOR | PROPERTY_USAGE_STORAGE), "set_atlas_data", "get_atlas_data");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "texture", PROPERTY_HINT_RESOURCE_TYPE, "Texture2D"), "set_texture", "get_texture");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "scale", PROPERTY_HINT_RANGE, "0.01,10,0.01,or_greater"), "set_scale", "get_scale");
}

void DragonBonesResource::_reset() {
	if (loaded || load_failed) {
		if (!data_name.empty()) {
			if (dragonBones::BlzFactory *f = dragonBones::BlzFactory::get_singleton()) {
				f->queue_remove_data(data_name);
			}
		}
		data_name.clear();
		loaded = false;
		load_failed = false;
	}
	emit_changed();
}

void DragonBonesResource::set_skeleton_file(const String &p_path) {
	if (skeleton_file == p_path) {
		return;
	}
	skeleton_file = p_path;
	_reset();
}

void DragonBonesResource::set_skeleton_data(const PackedByteArray &p_data) {
	skeleton_data = p_data;
	_reset();
}

void DragonBonesResource::set_atlas_file(const String &p_path) {
	if (atlas_file == p_path) {
		return;
	}
	atlas_file = p_path;
	_reset();
}

void DragonBonesResource::set_atlas_data(const String &p_data) {
	atlas_data = p_data;
	_reset();
}

void DragonBonesResource::set_texture(const Ref<Texture2D> &p_texture) {
	if (texture == p_texture) {
		return;
	}
	texture = p_texture;
	_reset();
}

void DragonBonesResource::set_scale(float p_scale) {
	if (scale == p_scale) {
		return;
	}
	scale = p_scale;
	_reset();
}

static String _sibling_atlas(const String &p_skeleton) {
	const String dir = p_skeleton.get_base_dir();
	String stem = p_skeleton.get_file().get_basename();
	if (stem.ends_with("_ske")) {
		stem = stem.substr(0, stem.length() - 4);
	}
	const String candidates[] = { stem + "_tex.json", stem + "_texture.json", "texture.json" };
	for (const String &c : candidates) {
		const String path = dir.path_join(c);
		if (FileAccess::exists(path)) {
			return path;
		}
	}
	return String();
}

static String _atlas_image_path(const String &p_atlas_path, const String &p_atlas_json) {
	Ref<JSON> json;
	json.instantiate();
	if (json->parse(p_atlas_json) == OK && json->get_data().get_type() == Variant::DICTIONARY) {
		const String image = Dictionary(json->get_data()).get("imagePath", String());
		if (!image.is_empty()) {
			const String path = p_atlas_path.get_base_dir().path_join(image);
			if (FileAccess::exists(path) || FileAccess::exists(path + ".import")) {
				return path;
			}
		}
	}
	const String png = p_atlas_path.get_basename() + ".png";
	if (FileAccess::exists(png) || FileAccess::exists(png + ".import")) {
		return png;
	}
	return String();
}

void DragonBonesResource::find_siblings() {
	if (atlas_file.is_empty() && !skeleton_file.is_empty()) {
		atlas_file = _sibling_atlas(skeleton_file);
	}
	if (texture.is_null() && !atlas_file.is_empty()) {
		const String image = _atlas_image_path(atlas_file, FileAccess::get_file_as_string(atlas_file));
		if (!image.is_empty()) {
			texture = ResourceLoader::load(image, "Texture2D");
		}
	}
}

// The DragonBones parsers expect well-formed input: they don't check for
// syntax errors, and read binary files without knowing their size. These check
// the structure of the file before handing it over.

static String _json_string(const rapidjson::Value &p_object, const char *p_key) {
	if (!p_object.HasMember(p_key)) {
		return String();
	}
	const rapidjson::Value &value = p_object[p_key];
	return String::utf8(value.IsNumber() ? dragonBones::to_string(value.GetDouble()).c_str() : value.GetString()); // As the runtime does.
}

static bool _check_mesh_json(const rapidjson::Value &p_mesh, uint32_t p_bone_count, String &r_error) {
	const uint32_t vertex_count = p_mesh["vertices"].Size() / 2;
	const rapidjson::Value &triangles = p_mesh["triangles"];
	if (vertex_count > INT16_MAX || triangles.Size() / 3 > INT16_MAX) {
		r_error = "a mesh is too large";
		return false;
	}
	if (p_mesh["uvs"].Size() < vertex_count * 2) {
		r_error = "a mesh has fewer UVs than vertices";
		return false;
	}
	for (uint32_t i = 0; i < triangles.Size(); i++) {
		if (triangles[i].GetUint() >= vertex_count) {
			r_error = "a mesh has a triangle with an unknown vertex";
			return false;
		}
	}
	if (!p_mesh.HasMember("weights")) {
		return true;
	}

	HashSet<uint32_t> bones;
	const rapidjson::Value &bone_pose = p_mesh["bonePose"];
	for (uint32_t i = 0; i + 6 < bone_pose.Size(); i += 7) {
		bones.insert(bone_pose[i].GetUint());
	}
	for (uint32_t bone : bones) {
		if (bone >= p_bone_count) {
			r_error = "a mesh is bound to an unknown bone";
			return false;
		}
	}
	const rapidjson::Value &weights = p_mesh["weights"]; // Per vertex: bone count, then bone and weight of each.
	uint64_t offset = 0;
	for (uint32_t i = 0; i < vertex_count; i++) {
		const uint64_t end = offset + 1 + uint64_t(weights[offset].GetUint()) * 2;
		if (end > weights.Size()) {
			r_error = "a mesh has too few weights";
			return false;
		}
		for (uint64_t j = offset + 1; j < end; j += 2) {
			if (!bones.has(weights[j].GetUint())) {
				r_error = "a mesh has a weight for a bone it isn't bound to";
				return false;
			}
		}
		offset = end;
	}
	if (offset != weights.Size()) {
		r_error = "a mesh has more weights than vertices";
		return false;
	}
	return true;
}

// The runtime follows these references without checking them.
static bool _check_armature_json(const rapidjson::Value &p_armature, bool p_binary, HashSet<String> &r_nested, String &r_error) {
	HashMap<String, String> bones; // And their parents.
	if (p_armature.HasMember("bone")) {
		const rapidjson::Value &list = p_armature["bone"];
		for (uint32_t i = 0; i < list.Size(); i++) {
			bones[_json_string(list[i], "name")] = _json_string(list[i], "parent");
		}
	}
	for (const KeyValue<String, String> &kv : bones) {
		String parent = kv.value;
		for (uint32_t i = 0; !parent.is_empty(); i++) {
			if (i > bones.size()) {
				r_error = vformat("bone '%s' is its own ancestor", kv.key);
				return false;
			}
			const String *next = bones.getptr(parent);
			parent = next ? *next : String();
		}
	}
	if (p_armature.HasMember("slot")) {
		const rapidjson::Value &list = p_armature["slot"];
		for (uint32_t i = 0; i < list.Size(); i++) {
			const String parent = _json_string(list[i], "parent");
			if (!bones.has(parent)) {
				r_error = vformat("slot '%s' is on an unknown bone '%s'", _json_string(list[i], "name"), parent);
				return false;
			}
		}
	}
	if (p_armature.HasMember("animation")) {
		// The runtime keeps the index of the keyframe of every frame.
		const double max_duration = 1000000;
		const rapidjson::Value &list = p_armature["animation"];
		for (uint32_t i = 0; i < list.Size(); i++) {
			if (list[i].HasMember("duration") && !(list[i]["duration"].GetDouble() <= max_duration)) {
				r_error = vformat("animation '%s' is too long", _json_string(list[i], "name"));
				return false;
			}
		}
	}
	if (!p_armature.HasMember("skin")) {
		return true;
	}
	const rapidjson::Value &skins = p_armature["skin"];
	for (uint32_t i = 0; i < skins.Size(); i++) {
		if (!skins[i].HasMember("slot")) {
			continue;
		}
		const rapidjson::Value &slots = skins[i]["slot"];
		for (uint32_t j = 0; j < slots.Size(); j++) {
			if (!slots[j].HasMember("display")) {
				continue;
			}
			const rapidjson::Value &displays = slots[j]["display"];
			for (uint32_t k = 0; k < displays.Size(); k++) {
				const rapidjson::Value &display = displays[k];
				if (!display.HasMember("type")) {
					continue;
				}
				// A name, or its number in old data.
				const String type = _json_string(display, "type").to_lower();
				const int type_number = display["type"].GetInt();
				if (type == "armature" || type_number == (int)dragonBones::DisplayType::Armature) {
					const String path = _json_string(display, "path");
					r_nested.insert(path.is_empty() ? _json_string(display, "name") : path);
				} else if ((type == "mesh" || type_number == (int)dragonBones::DisplayType::Mesh) && !display.HasMember("share") && !p_binary) {
					// Binary files keep the mesh in their data.
					if (!_check_mesh_json(display, p_armature["bone"].Size(), r_error)) {
						r_error = vformat("slot '%s': %s", _json_string(slots[j], "name"), r_error);
						return false;
					}
				}
			}
		}
	}
	return true;
}

static bool _check_skeleton_json(const rapidjson::Document &p_document, bool p_binary, String &r_error) {
	if (p_document.HasParseError()) {
		r_error = vformat("JSON syntax error at offset %d", (int64_t)p_document.GetErrorOffset());
		return false;
	}
	if (!p_document.IsObject() || !p_document.HasMember("armature") || !p_document["armature"].IsArray()) {
		r_error = "not a DragonBones skeleton";
		return false;
	}

	const rapidjson::Value &armatures = p_document["armature"];
	HashMap<String, HashSet<String>> nested; // The armatures shown in the slots of each armature.
	for (uint32_t i = 0; i < armatures.Size(); i++) {
		const String name = _json_string(armatures[i], "name");
		if (!_check_armature_json(armatures[i], p_binary, nested[name], r_error)) {
			r_error = vformat("armature '%s': %s", name, r_error);
			return false;
		}
	}
	// Armatures that contain each other would be built forever.
	for (const KeyValue<String, HashSet<String>> &kv : nested) {
		HashSet<String> visited;
		LocalVector<String> to_visit;
		to_visit.push_back(kv.key);
		while (!to_visit.is_empty()) {
			const String name = to_visit[to_visit.size() - 1];
			to_visit.remove_at(to_visit.size() - 1);
			const HashSet<String> *children = nested.getptr(name);
			if (!children) {
				continue;
			}
			for (const String &child : *children) {
				if (child == kv.key) {
					r_error = vformat("armature '%s' contains itself", child);
					return false;
				}
				if (!visited.has(child)) {
					visited.insert(child);
					to_visit.push_back(child);
				}
			}
		}
	}
	return true;
}

static bool _check_atlas_json(const char *p_json, String &r_error) {
	rapidjson::Document document;
	document.Parse(p_json);
	if (document.HasParseError()) {
		r_error = vformat("JSON syntax error at offset %d", (int64_t)document.GetErrorOffset());
		return false;
	}
	if (!document.IsObject() || (document.HasMember("SubTexture") && !document["SubTexture"].IsArray())) {
		r_error = "not a DragonBones texture atlas";
		return false;
	}
	return true;
}

// Layout: "DBDT", 4 bytes of version, header length, JSON header, data. The
// header's "offset" holds the offset and length of each section of the data.
static bool _check_skeleton_binary(const PackedByteArray &p_data, String &r_error) {
	const uint64_t size = p_data.size();
	const uint64_t prefix = 12;
	if (size < prefix) {
		r_error = "the file is truncated";
		return false;
	}
	const uint64_t header_length = decode_uint32(p_data.ptr() + 8);
	if (header_length > size - prefix) {
		r_error = "the file is truncated";
		return false;
	}
	rapidjson::Document document;
	document.Parse((const char *)p_data.ptr() + prefix, header_length);
	if (!_check_skeleton_json(document, true, r_error)) {
		return false;
	}

	const uint64_t data_size = size - prefix - header_length;
	static const uint32_t element_sizes[] = { 2, 4, 2, 4, 2, 2 }; // int, float, frame int, frame float, frame, timeline.
	if (!document.HasMember("offset") || !document["offset"].IsArray() || document["offset"].Size() < std::size(element_sizes) * 2) {
		r_error = "the header has no section offsets";
		return false;
	}
	const rapidjson::Value &offsets = document["offset"];
	for (uint32_t i = 0; i < std::size(element_sizes); i++) {
		const rapidjson::Value &offset = offsets[i * 2];
		const rapidjson::Value &length = offsets[i * 2 + 1];
		if (!offset.IsUint() || !length.IsUint() || (uint64_t)offset.GetUint() + length.GetUint() > data_size) {
			r_error = "a data section is outside the file";
			return false;
		}
	}
	return true;
}

bool DragonBonesResource::ensure_loaded() {
	if (loaded) {
		return true;
	}
	if (load_failed) {
		return false;
	}
	dragonBones::BlzFactory *factory = dragonBones::BlzFactory::get_singleton();
	ERR_FAIL_NULL_V(factory, false);
	load_failed = true;

	// Skeleton: a binary .dbbin keeps its buffer alive in the parsed data,
	// which frees it with delete[], so it gets a heap copy of its own.
	PackedByteArray raw = skeleton_data;
	if (raw.is_empty() && !skeleton_file.is_empty()) {
		raw = FileAccess::get_file_as_bytes(skeleton_file);
	}
	const int64_t raw_size = raw.size();
	ERR_FAIL_COND_V_MSG(raw_size < 4, false, vformat("DragonBones: no skeleton data in '%s'.", skeleton_file.is_empty() ? get_path() : skeleton_file));

	String atlas_json = atlas_data;
	if (atlas_json.is_empty() && !atlas_file.is_empty()) {
		atlas_json = FileAccess::get_file_as_string(atlas_file);
	}
	ERR_FAIL_COND_V_MSG(atlas_json.is_empty(), false, vformat("DragonBones: no texture atlas data for '%s'.", skeleton_file.is_empty() ? get_path() : skeleton_file));
	Ref<Texture2D> tex = texture;
	if (tex.is_null() && !atlas_file.is_empty()) {
		const String image = _atlas_image_path(atlas_file, atlas_json);
		if (!image.is_empty()) {
			tex = ResourceLoader::load(image, "Texture2D");
		}
	}
	ERR_FAIL_COND_V_MSG(tex.is_null(), false, vformat("DragonBones: no atlas texture for '%s'.", atlas_file));

	data_name = (String("db_") + itos(get_instance_id()) + "_" + itos(++load_count)).utf8().get_data();

	const bool binary = raw[0] == 'D' && raw[1] == 'B' && raw[2] == 'D' && raw[3] == 'T';
	String error;
	if (binary) {
		_check_skeleton_binary(raw, error);
	} else {
		if (raw[0] == 0xEF && raw[1] == 0xBB && raw[2] == 0xBF) {
			raw = raw.slice(3); // The byte order mark that some editors add.
		}
		raw.push_back(0);
		rapidjson::Document document;
		document.Parse((const char *)raw.ptr());
		_check_skeleton_json(document, false, error);
	}
	ERR_FAIL_COND_V_MSG(!error.is_empty(), false, vformat("DragonBones: could not parse skeleton '%s': %s.", skeleton_file, error));
	const CharString atlas_utf8 = atlas_json.utf8();
	ERR_FAIL_COND_V_MSG(!_check_atlas_json(atlas_utf8.get_data(), error), false, vformat("DragonBones: could not parse texture atlas '%s': %s.", atlas_file, error));

	dragonBones::DragonBonesData *data = nullptr;
	if (binary) {
		char *buffer = new char[raw_size];
		memcpy(buffer, raw.ptr(), raw_size);
		data = factory->parse_skeleton(buffer, data_name, scale);
		if (!data) {
			delete[] buffer;
		}
	} else {
		data = factory->parse_skeleton((const char *)raw.ptr(), data_name, scale);
	}
	ERR_FAIL_NULL_V_MSG(data, false, vformat("DragonBones: could not parse skeleton '%s': unsupported version.", skeleton_file));
	if (!dragonbones_check_data(data, error)) {
		factory->queue_remove_data(data_name);
		ERR_FAIL_V_MSG(false, vformat("DragonBones: could not parse skeleton '%s': %s.", skeleton_file, error));
	}

	dragonBones::TextureAtlasData *atlas = factory->parse_atlas(atlas_utf8.get_data(), tex.ptr(), data_name, 1.0f);
	if (!atlas) {
		factory->queue_remove_data(data_name);
		ERR_FAIL_V_MSG(false, vformat("DragonBones: could not parse texture atlas '%s'.", atlas_file));
	}

	loaded = true;
	load_failed = false;
	return true;
}

String DragonBonesResource::get_data_name() {
	ensure_loaded();
	return String::utf8(data_name.c_str());
}

PackedStringArray DragonBonesResource::get_armature_names() {
	PackedStringArray names;
	if (!ensure_loaded()) {
		return names;
	}
	if (dragonBones::DragonBonesData *data = dragonBones::BlzFactory::get_singleton()->getDragonBonesData(data_name)) {
		for (const std::string &n : data->armatureNames) {
			names.push_back(String::utf8(n.c_str()));
		}
	}
	return names;
}

PackedStringArray DragonBonesResource::get_animation_names(const String &p_armature) {
	PackedStringArray names;
	if (!ensure_loaded()) {
		return names;
	}
	const String armature = p_armature.is_empty() ? get_default_armature() : p_armature;
	dragonBones::ArmatureData *ad = dragonBones::BlzFactory::get_singleton()->getArmatureData(armature.utf8().get_data(), data_name);
	if (ad) {
		for (const std::string &n : ad->animationNames) {
			names.push_back(String::utf8(n.c_str()));
		}
	}
	return names;
}

String DragonBonesResource::get_default_armature() {
	if (!ensure_loaded()) {
		return String();
	}
	dragonBones::DragonBonesData *data = dragonBones::BlzFactory::get_singleton()->getDragonBonesData(data_name);
	if (!data || data->armatureNames.empty()) {
		return String();
	}
	// Exports often hold helper armatures (weapons, effects) next to the
	// main one, which is usually named after the export or its file.
	String stem = skeleton_file.get_file().get_basename();
	if (stem.ends_with("_ske")) {
		stem = stem.substr(0, stem.length() - 4);
	}
	const String preferred[] = { String::utf8(data->name.c_str()), stem };
	for (const String &p : preferred) {
		for (const std::string &n : data->armatureNames) {
			if (!p.is_empty() && String::utf8(n.c_str()).nocasecmp_to(p) == 0) {
				return p.is_empty() ? String() : String::utf8(n.c_str());
			}
		}
	}
	return String::utf8(data->armatureNames[0].c_str());
}

static bool _contains(const PackedByteArray &p_bytes, const char *p_text) {
	const uint8_t *end = p_bytes.ptr() + p_bytes.size();
	return std::search(p_bytes.ptr(), end, p_text, p_text + strlen(p_text)) != end;
}

bool DragonBonesResource::is_skeleton_file(const String &p_path) {
	const String ext = p_path.get_extension().to_lower();
	if (ext == "dbbin") {
		return true;
	}
	if (ext != "json") {
		return false;
	}
	const String file = p_path.get_file().to_lower();
	if (file.ends_with("_ske.json")) {
		return true;
	}
	if (file.ends_with("_tex.json")) {
		return false;
	}
	// Other names: look for the keys of a DragonBones skeleton. One of them is
	// near the start.
	Ref<FileAccess> f = FileAccess::open(p_path, FileAccess::READ);
	if (f.is_null()) {
		return false;
	}
	const uint64_t head_length = MIN(f->get_length(), (uint64_t)1024);
	PackedByteArray bytes = f->get_buffer(head_length);
	const bool has_armature = _contains(bytes, "\"armature\"");
	const bool has_frame_rate = _contains(bytes, "\"frameRate\"");
	if (has_armature == has_frame_rate) {
		return has_armature;
	}
	bytes.append_array(f->get_buffer(f->get_length() - head_length));
	return _contains(bytes, has_armature ? "\"frameRate\"" : "\"armature\"");
}

DragonBonesResource::~DragonBonesResource() {
	if (!data_name.empty()) {
		if (dragonBones::BlzFactory *f = dragonBones::BlzFactory::get_singleton()) {
			f->queue_remove_data(data_name);
		}
	}
}

// Loader

Ref<Resource> ResourceFormatLoaderDragonBones::load(const String &p_path, const String &p_original_path, Error *r_error, bool p_use_sub_threads, float *r_progress, CacheMode p_cache_mode) {
	if (r_error) {
		*r_error = ERR_FILE_CANT_OPEN;
	}
	if (!FileAccess::exists(p_path)) {
		return Ref<Resource>();
	}
	Ref<DragonBonesResource> res;
	res.instantiate();
	res->set_skeleton_file(p_path);
	res->find_siblings();
	if (r_error) {
		*r_error = OK;
	}
	return res;
}

void ResourceFormatLoaderDragonBones::get_recognized_extensions(List<String> *p_extensions) const {
	p_extensions->push_back("dbbin");
}

bool ResourceFormatLoaderDragonBones::recognize_path(const String &p_path, const String &p_for_type) const {
	if (!p_for_type.is_empty() && p_for_type != "DragonBonesResource" && p_for_type != "Resource") {
		return false;
	}
	return DragonBonesResource::is_skeleton_file(p_path);
}

bool ResourceFormatLoaderDragonBones::handles_type(const String &p_type) const {
	return p_type == "DragonBonesResource";
}

String ResourceFormatLoaderDragonBones::get_resource_type(const String &p_path) const {
	return DragonBonesResource::is_skeleton_file(p_path) ? "DragonBonesResource" : "";
}

void ResourceFormatLoaderDragonBones::get_dependencies(const String &p_path, List<String> *p_dependencies, bool p_add_types) {
	const String atlas = _sibling_atlas(p_path);
	if (atlas.is_empty()) {
		return;
	}
	p_dependencies->push_back(p_add_types ? atlas + "::JSON" : atlas);
	const String image = _atlas_image_path(atlas, FileAccess::get_file_as_string(atlas));
	if (!image.is_empty()) {
		p_dependencies->push_back(p_add_types ? image + "::Texture2D" : image);
	}
}
