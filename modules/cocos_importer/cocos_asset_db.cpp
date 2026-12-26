/**************************************************************************/
/*  cocos_asset_db.cpp                                                    */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             BLAZIUM ENGINE                             */
/*                          https://blazium.app                           */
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

#include "cocos_asset_db.h"

#include "cocos_uuid.h"

#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/json.h"
#include "core/os/os.h"

Mutex CocosAssetDB::cache_mutex;
HashMap<String, Ref<CocosAssetDB>> CocosAssetDB::cache;
HashMap<String, uint64_t> CocosAssetDB::cache_time;
HashMap<String, uint64_t> CocosAssetDB::cache_token;
HashMap<String, CocosAssetDB::ScriptIndex> CocosAssetDB::script_indexes;

static const uint64_t CACHE_LIFETIME_MSEC = 5000;

void CocosAssetDB::scan(const String &p_root) {
	root = p_root;
	entries.clear();
	meta_count = 0;
	_scan_dir(p_root, 0);
}

void CocosAssetDB::_scan_dir(const String &p_dir, int p_depth) {
	if (p_depth > 64) {
		return;
	}
	Ref<DirAccess> da = DirAccess::open(p_dir);
	if (da.is_null()) {
		return;
	}
	da->set_include_hidden(false);
	// In a fixed order, which decides between files with the same UUID.
	Vector<String> folders;
	Vector<String> metas;
	da->list_dir_begin();
	for (String name = da->get_next(); !name.is_empty(); name = da->get_next()) {
		if (name == "." || name == "..") {
			continue;
		}
		const String full = p_dir.path_join(name);
		if (da->current_is_dir()) {
			// Skip Blazium's own cache folder if the assets root is res://.
			if (name == ".godot" || name == ".blazium" || name == "node_modules") {
				continue;
			}
			folders.push_back(full);
		} else if (name.ends_with(".meta")) {
			metas.push_back(full);
		}
	}
	da->list_dir_end();
	folders.sort();
	metas.sort();
	for (const String &meta : metas) {
		_add_meta(meta);
	}
	for (const String &folder : folders) {
		_scan_dir(folder, p_depth + 1);
	}
}

void CocosAssetDB::_add_meta(const String &p_meta_path) {
	const String text = FileAccess::get_file_as_string(p_meta_path);
	if (text.is_empty()) {
		return;
	}
	Variant parsed = JSON::parse_string(text);
	if (parsed.get_type() != Variant::DICTIONARY) {
		return; // Not a Cocos meta (Unity metas are YAML, for example).
	}
	Dictionary meta = parsed;
	const String uuid = meta.get("uuid", String());
	if (uuid.is_empty()) {
		return;
	}
	meta_count++;

	const String asset_path = p_meta_path.trim_suffix(".meta");

	CocosAssetEntry main;
	main.uuid = uuid;
	main.path = asset_path;
	main.importer = meta.get("importer", meta.get("type", String()));
	main.name = asset_path.get_file();
	main.data = meta.get("userData", Dictionary());
	entries[uuid] = main;

	Dictionary subs = meta.get("subMetas", Dictionary());
	for (const Variant *key = subs.next(); key; key = subs.next(key)) {
		if (subs[*key].get_type() != Variant::DICTIONARY) {
			continue;
		}
		Dictionary sub = subs[*key];
		String sub_uuid = sub.get("uuid", String());
		if (sub_uuid.is_empty()) {
			// 3.x sub ids without an explicit uuid still resolve as "<uuid>@<id>".
			sub_uuid = uuid + "@" + String(*key);
		}

		CocosAssetEntry e;
		e.uuid = sub_uuid;
		e.path = asset_path;
		e.parent_uuid = uuid;
		e.importer = sub.get("importer", String());
		e.name = sub.get("name", String(*key));
		if (sub.has("userData") && sub["userData"].get_type() == Variant::DICTIONARY) {
			e.data = sub["userData"]; // 3.x
		} else {
			e.data = sub; // 2.x keeps the fields on the sub-meta itself.
			if (e.importer.is_empty() && sub.has("rawTextureUuid")) {
				e.importer = "sprite-frame";
			}
		}
		entries[sub_uuid] = e;
	}
}

const CocosAssetEntry *CocosAssetDB::get(const String &p_uuid) const {
	return entries.getptr(p_uuid);
}

String CocosAssetDB::get_path(const String &p_uuid) const {
	const CocosAssetEntry *e = entries.getptr(p_uuid);
	if (e) {
		return e->path;
	}
	e = entries.getptr(CocosUUID::base(p_uuid));
	return e ? e->path : String();
}

String CocosAssetDB::resource_path(const String &p_source_path) const {
	String p = p_source_path;
	const String ext = p.get_extension().to_lower();
	if (ext == "ts") {
		p = p.get_basename() + ".gd";
	} else if (!output_root.is_empty() && ext == "prefab" && (FileAccess::exists(p.get_basename() + ".scene") || FileAccess::exists(p.get_basename() + ".fire"))) {
		p = p.get_basename() + ".prefab.tscn"; // A scene of the same name gets the plain name.
	} else if (!output_root.is_empty() && (ext == "scene" || ext == "prefab" || ext == "fire")) {
		p = p.get_basename() + ".tscn";
	} else if (!output_root.is_empty() && ext == "rt") {
		p = p.get_basename() + ".rendertexture.tres"; // See CocosProjectConverter.
	} else if (!output_root.is_empty() && ext == "anim") {
		p = p.get_basename() + ".tres";
	}
	const String base = root.trim_suffix("/") + "/";
	if (!output_root.is_empty() && p.begins_with(base)) {
		p = output_root.path_join(p.substr(base.length()));
	}
	return p;
}

// Cheap fingerprint of every .meta (paths + modification times), so the index
// is only re-parsed when an asset was added, removed or re-imported in Cocos.
void CocosAssetDB::_meta_token(const String &p_dir, int p_depth, uint64_t &r_token) {
	if (p_depth > 64) {
		return;
	}
	Ref<DirAccess> da = DirAccess::open(p_dir);
	if (da.is_null()) {
		return;
	}
	da->list_dir_begin();
	for (String name = da->get_next(); !name.is_empty(); name = da->get_next()) {
		if (name == "." || name == ".." || name == ".godot" || name == ".blazium" || name == "node_modules") {
			continue;
		}
		const String full = p_dir.path_join(name);
		if (da->current_is_dir()) {
			_meta_token(full, p_depth + 1, r_token);
		} else if (name.ends_with(".meta")) {
			r_token = (r_token ^ (uint64_t(full.hash()) + FileAccess::get_modified_time(full))) * 1099511628211ULL;
		}
	}
	da->list_dir_end();
}

Ref<CocosAssetDB> CocosAssetDB::get_for_root(const String &p_root) {
	MutexLock lock(cache_mutex);
	const uint64_t now = OS::get_singleton()->get_ticks_msec();
	if (cache.has(p_root) && now - cache_time[p_root] < CACHE_LIFETIME_MSEC) {
		return cache[p_root];
	}
	uint64_t token = 1469598103934665603ULL;
	_meta_token(p_root, 0, token);
	if (cache.has(p_root) && cache_token[p_root] == token) {
		cache_time[p_root] = OS::get_singleton()->get_ticks_msec();
		return cache[p_root];
	}
	Ref<CocosAssetDB> db;
	db.instantiate();
	db->scan(p_root);
	cache[p_root] = db;
	cache_token[p_root] = token;
	cache_time[p_root] = OS::get_singleton()->get_ticks_msec();
	return db;
}

void CocosAssetDB::clear_cache() {
	MutexLock lock(cache_mutex);
	cache.clear();
	cache_time.clear();
	cache_token.clear();
	script_indexes.clear();
}

static String _value_type(const Array &p_objects, const Variant &p_v) {
	switch (p_v.get_type()) {
		case Variant::BOOL:
			return "bool";
		case Variant::INT:
		case Variant::FLOAT:
			return "float";
		case Variant::STRING:
			return "String";
		case Variant::ARRAY:
			return "Array";
		case Variant::DICTIONARY: {
			Dictionary d = p_v;
			if (d.has("__uuid__")) {
				const String t = d.get("__expectedType__", String());
				if (t == "cc.Prefab") {
					return "PackedScene";
				}
				if (t == "cc.SpriteFrame" || t == "cc.Texture2D" || t == "cc.ImageAsset") {
					return "Texture2D";
				}
				if (t == "cc.AudioClip") {
					return "AudioStream";
				}
				if (t == "cc.Material") {
					return "Material";
				}
				if (t == "cc.Mesh") {
					return "Mesh";
				}
				if (t == "cc.AnimationClip") {
					return "Animation";
				}
				return "Resource";
			}
			if (d.has("__id__")) {
				return "Node"; // A node, or a component (which becomes a node).
			}
			const String t = d.get("__type__", String());
			if (t == "cc.Vec2" || t == "cc.Size") {
				return "Vector2";
			}
			if (t == "cc.Vec3") {
				return "Vector3";
			}
			if (t == "cc.Color") {
				return "Color";
			}
			if (t == "cc.Quat") {
				return "Quaternion";
			}
			return String();
		}
		default:
			return String();
	}
}

const HashMap<String, String> *CocosAssetDB::get_script_property_types(const String &p_uuid) {
	// Scanning every scene is expensive, and hundreds of scripts import one
	// after another: rebuild only when a scene or prefab actually changed.
	LocalVector<String> scene_files;
	uint64_t token = 1469598103934665603ULL;
	for (const KeyValue<String, CocosAssetEntry> &kv : entries) {
		const String ext = kv.value.path.get_extension().to_lower();
		if (!kv.value.parent_uuid.is_empty() || (ext != "scene" && ext != "prefab" && ext != "fire")) {
			continue;
		}
		scene_files.push_back(kv.value.path);
		token = (token ^ (FileAccess::get_modified_time(kv.value.path) + kv.value.path.hash())) * 1099511628211ULL;
	}
	MutexLock lock(cache_mutex);
	ScriptIndex &index = script_indexes[root];
	if (index.token != token) {
		index.token = token;
		index.types.clear();
		for (const String &path : scene_files) {
			Variant parsed = JSON::parse_string(FileAccess::get_file_as_string(path));
			if (parsed.get_type() != Variant::ARRAY) {
				continue;
			}
			Array objects = parsed;
			for (int i = 0; i < objects.size(); i++) {
				if (objects[i].get_type() != Variant::DICTIONARY) {
					continue;
				}
				Dictionary o = objects[i];
				const String type = o.get("__type__", String());
				if (type.begins_with("cc.") || !CocosUUID::is_compressed(type) || !o.has("node")) {
					continue;
				}
				HashMap<String, String> &props = index.types[CocosUUID::decompress(type)];
				for (const Variant *k = o.next(); k; k = o.next(k)) {
					const String key = *k;
					if (key.begins_with("_") || key == "node") {
						continue;
					}
					const String vt = _value_type(objects, o[*k]);
					if (!vt.is_empty() && !props.has(key)) {
						props[key] = vt;
					}
				}
			}
		}
	}
	return index.types.getptr(p_uuid);
}

String CocosAssetDB::find_assets_root(const String &p_file) {
	String dir = p_file.get_base_dir();
	while (!dir.is_empty() && dir != "res://" && dir != "res:") {
		if (dir.get_file() == "assets") {
			return dir;
		}
		const String parent = dir.get_base_dir();
		if (parent == dir) {
			break;
		}
		dir = parent;
	}
	return "res://";
}
