/**************************************************************************/
/*  resource_importer_cocos.h                                             */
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

#include "cocos_asset_db.h"
#include "cocos_script.h"

#include "core/io/resource_importer.h"

// Imports Cocos Creator scenes (.scene, 2.x .fire) and prefabs (.prefab) as
// Blazium PackedScenes.
//
// Copy the Cocos project's "assets" folder (with its .meta files) into the
// Blazium project. Images, fonts, audio and models are imported by Blazium's
// own importers; this importer rebuilds the scene graph on top of them, using
// the .meta files to resolve the UUIDs that Cocos scenes reference assets by.
class ResourceImporterCocosScene : public ResourceImporter {
	GDCLASS(ResourceImporterCocosScene, ResourceImporter);

public:
	virtual String get_importer_name() const override;
	virtual String get_visible_name() const override;
	virtual void get_recognized_extensions(List<String> *p_extensions) const override;
	virtual String get_save_extension() const override;
	virtual String get_resource_type() const override;
	// After textures, fonts, audio and models (IMPORT_ORDER_SCENE), since
	// scenes load those.
	virtual int get_import_order() const override { return IMPORT_ORDER_SCENE + 10; }

	virtual int get_preset_count() const override;
	virtual String get_preset_name(int p_idx) const override;

	virtual void get_import_options(const String &p_path, List<ImportOption> *r_options, int p_preset = 0) const override;
	virtual bool get_option_visibility(const String &p_path, const String &p_option, const HashMap<StringName, Variant> &p_options) const override;

	virtual Error import(ResourceUID::ID p_source_id, const String &p_source_file, const String &p_save_path, const HashMap<StringName, Variant> &p_options, List<String> *r_platform_variants, List<String> *r_gen_files, Variant *r_metadata = nullptr) override;
};

// Imports Cocos Creator animation clips (.anim) as Blazium Animations.
//
// Blazium itself can save Animations in its binary format with the .anim
// extension, so files that are not Cocos JSON are passed through unchanged.
// Clips used by a scene's cc.Animation component are also converted inside
// that scene, against the real nodes; this standalone import has to guess
// whether the clip is 2D or 3D (see the "dimension" option).
class ResourceImporterCocosAnimation : public ResourceImporter {
	GDCLASS(ResourceImporterCocosAnimation, ResourceImporter);

public:
	virtual String get_importer_name() const override;
	virtual String get_visible_name() const override;
	virtual void get_recognized_extensions(List<String> *p_extensions) const override;
	virtual String get_save_extension() const override;
	virtual String get_resource_type() const override;
	virtual int get_import_order() const override { return IMPORT_ORDER_DEFAULT + 1; } // After textures.

	virtual int get_preset_count() const override;
	virtual String get_preset_name(int p_idx) const override;

	virtual void get_import_options(const String &p_path, List<ImportOption> *r_options, int p_preset = 0) const override;
	virtual bool get_option_visibility(const String &p_path, const String &p_option, const HashMap<StringName, Variant> &p_options) const override;

	virtual Error import(ResourceUID::ID p_source_id, const String &p_source_file, const String &p_save_path, const HashMap<StringName, Variant> &p_options, List<String> *r_platform_variants, List<String> *r_gen_files, Variant *r_metadata = nullptr) override;
};

// Generates a GDScript (<name>.gd, next to the source) from each Cocos Creator
// TypeScript component, and the cc.gd runtime helper. A generated file is only
// rewritten while it is unchanged; once edited, it is left alone.
class ResourceImporterCocosScript : public ResourceImporter {
	GDCLASS(ResourceImporterCocosScript, ResourceImporter);

public:
	// Translates a .ts to its .gd (imported .ts files first), checks that it
	// compiles and writes it to p_db->resource_path(source).
	static void generate_gdscript(const String &p_source_file, const Ref<CocosAssetDB> &p_db, CocosScript::Stats &r_stats, int &r_repaired, String &r_gd_path);

	virtual String get_importer_name() const override { return "cocos_creator_script"; }
	virtual String get_visible_name() const override { return "Cocos Creator Script (to GDScript)"; }
	virtual void get_recognized_extensions(List<String> *p_extensions) const override { p_extensions->push_back("ts"); }
	virtual String get_save_extension() const override { return "res"; }
	virtual String get_resource_type() const override { return "Resource"; }
	virtual int get_preset_count() const override { return 1; }
	virtual String get_preset_name(int p_idx) const override { return "Default"; }
	virtual void get_import_options(const String &p_path, List<ImportOption> *r_options, int p_preset = 0) const override;
	virtual bool get_option_visibility(const String &p_path, const String &p_option, const HashMap<StringName, Variant> &p_options) const override { return true; }
	virtual Error import(ResourceUID::ID p_source_id, const String &p_source_file, const String &p_save_path, const HashMap<StringName, Variant> &p_options, List<String> *r_platform_variants, List<String> *r_gen_files, Variant *r_metadata = nullptr) override;
};
