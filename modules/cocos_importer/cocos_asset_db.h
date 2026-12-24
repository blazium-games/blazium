/**************************************************************************/
/*  cocos_asset_db.h                                                      */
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

#pragma once

#include "core/object/ref_counted.h"
#include "core/os/mutex.h"
#include "core/templates/hash_map.h"
#include "core/variant/dictionary.h"

// Index of a Cocos Creator "assets" folder, built from its .meta files.
//
// Every Cocos asset has a "<file>.meta" JSON next to it that holds its UUID and
// the UUIDs of its sub-assets (an image has a texture and a sprite frame, a
// model has meshes, materials and a prefab, a .plist atlas has one sprite frame
// per frame). Scenes and prefabs only reference assets by UUID, so this index
// is how the importer finds the actual files.
//
// Both Creator 3.x metas ("subMetas" keyed by short id, data under "userData")
// and 2.x metas ("subMetas" keyed by name, data inline) are understood.
struct CocosAssetEntry {
	String uuid;
	String path; // res:// path of the asset file (the parent file for sub-assets).
	String importer; // "image", "sprite-frame", "texture", "gltf-mesh", "typescript", ...
	String name; // Sub-asset name ("Cube.mesh", frame name), or file name.
	String parent_uuid; // Empty for top-level assets.
	Dictionary data; // Importer user data (trim rect, borders, gltf index, ...).
};

class CocosAssetDB : public RefCounted {
	GDCLASS(CocosAssetDB, RefCounted);

	String root;
	String output_root; // Project conversion: where converted files go (empty: in place).
	HashMap<String, CocosAssetEntry> entries;
	int meta_count = 0;
	struct ScriptIndex {
		uint64_t token = 0; // Changes when any scene/prefab changes.
		HashMap<String, HashMap<String, String>> types; // script uuid -> property -> Godot type
	};
	static HashMap<String, ScriptIndex> script_indexes; // Per assets root; outlives the 5 s index cache.

	void _scan_dir(const String &p_dir, int p_depth);
	void _add_meta(const String &p_meta_path);

	static Mutex cache_mutex;
	static HashMap<String, Ref<CocosAssetDB>> cache;
	static HashMap<String, uint64_t> cache_time;
	static HashMap<String, uint64_t> cache_token;
	static void _meta_token(const String &p_dir, int p_depth, uint64_t &r_token);

public:
	void scan(const String &p_root);

	const String &get_root() const { return root; }
	int get_meta_count() const { return meta_count; }

	// Exact lookup ("<uuid>" or "<uuid>@<sub>").
	const CocosAssetEntry *get(const String &p_uuid) const;
	// Path of the file holding p_uuid; falls back to the parent asset for
	// unknown sub-asset ids. Empty if unknown.
	String get_path(const String &p_uuid) const;
	// Where the Blazium resource for a Cocos source file lives: the converted
	// .gd/.tscn/.tres for scripts, scenes and clips, and media under the output
	// root when converting a project.
	String resource_path(const String &p_source_path) const;
	void set_output_root(const String &p_output_root) { output_root = p_output_root; }

	// Godot types of the properties scenes store for the script p_uuid
	// (scanned from every .scene/.prefab on first use).
	const HashMap<String, String> *get_script_property_types(const String &p_uuid);

	// Returns a shared index for p_root, rescanning if the cached one is more
	// than a few seconds old (so a batch reimport scans once).
	static Ref<CocosAssetDB> get_for_root(const String &p_root);
	// Drops the shared indexes. Called when the module shuts down, so no Ref
	// outlives the engine in a static destructor.
	static void clear_cache();
	// Picks the Cocos "assets" folder that contains p_file (nearest ancestor
	// called "assets"), or res:// if there is none.
	static String find_assets_root(const String &p_file);
};
