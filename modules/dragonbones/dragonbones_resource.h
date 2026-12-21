/**************************************************************************/
/*  dragonbones_resource.h                                                */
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

#pragma once

#include "core/io/resource.h"
#include "core/io/resource_loader.h"
#include "scene/resources/texture.h"

#include <string>

// One DragonBones export: skeleton data (_ske.json or binary .dbbin), its
// texture atlas description (_tex.json) and the atlas image (_tex.png).
//
// The skeleton and atlas are read from files (skeleton_file, atlas_file) or
// from data embedded in the resource (skeleton_data, atlas_data). Opening a
// _ske.json or .dbbin file directly gives one of these with the sibling
// _tex.json and _tex.png filled in.
class DragonBonesResource : public Resource {
	GDCLASS(DragonBonesResource, Resource);

	String skeleton_file;
	PackedByteArray skeleton_data;
	String atlas_file;
	String atlas_data;
	Ref<Texture2D> texture;
	float scale = 1.0;

	// Runtime state: the name the data is registered under in the factory.
	std::string data_name;
	bool loaded = false;
	bool load_failed = false;
	uint32_t load_count = 0;

	void _reset();

protected:
	static void _bind_methods();

public:
	void set_skeleton_file(const String &p_path);
	String get_skeleton_file() const { return skeleton_file; }
	void set_skeleton_data(const PackedByteArray &p_data);
	PackedByteArray get_skeleton_data() const { return skeleton_data; }
	void set_atlas_file(const String &p_path);
	String get_atlas_file() const { return atlas_file; }
	void set_atlas_data(const String &p_data);
	String get_atlas_data() const { return atlas_data; }
	void set_texture(const Ref<Texture2D> &p_texture);
	Ref<Texture2D> get_texture() const { return texture; }
	void set_scale(float p_scale);
	float get_scale() const { return scale; }

	// Parses the data into the shared factory if not done yet.
	bool ensure_loaded();
	bool is_loaded() const { return loaded; }
	const std::string &get_data_name_std() const { return data_name; }
	String get_data_name();

	PackedStringArray get_armature_names();
	PackedStringArray get_animation_names(const String &p_armature = String());
	String get_default_armature();

	// Fills atlas_file and texture from the files next to a skeleton file.
	void find_siblings();
	static bool is_skeleton_file(const String &p_path);

	~DragonBonesResource();
};

class ResourceFormatLoaderDragonBones : public ResourceFormatLoader {
	GDSOFTCLASS(ResourceFormatLoaderDragonBones, ResourceFormatLoader);

public:
	Ref<Resource> load(const String &p_path, const String &p_original_path = "", Error *r_error = nullptr, bool p_use_sub_threads = false, float *r_progress = nullptr, CacheMode p_cache_mode = CACHE_MODE_REUSE) override;
	void get_recognized_extensions(List<String> *p_extensions) const override;
	bool recognize_path(const String &p_path, const String &p_for_type = String()) const override;
	bool handles_type(const String &p_type) const override;
	String get_resource_type(const String &p_path) const override;
	void get_dependencies(const String &p_path, List<String> *p_dependencies, bool p_add_types = false) override;
};
