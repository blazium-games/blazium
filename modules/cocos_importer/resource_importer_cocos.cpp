/**************************************************************************/
/*  resource_importer_cocos.cpp                                           */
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

#include "resource_importer_cocos.h"

#include "cocos_animation.h"
#include "cocos_asset_db.h"
#include "cocos_scene_builder.h"
#include "cocos_script.h"

#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/json.h"

#include "modules/modules_enabled.gen.h"
#ifdef MODULE_GDSCRIPT_ENABLED
#include "modules/gdscript/gdscript_analyzer.h"
#include "modules/gdscript/gdscript_parser.h"
#endif
#include "core/io/resource_format_binary.h"
#include "core/io/resource_loader.h"
#include "core/io/resource_saver.h"
#include "core/object/script_language.h"
#include "scene/resources/packed_scene.h"

String ResourceImporterCocosScene::get_importer_name() const {
	return "cocos_creator_scene";
}

String ResourceImporterCocosScene::get_visible_name() const {
	return "Cocos Creator Scene";
}

void ResourceImporterCocosScene::get_recognized_extensions(List<String> *p_extensions) const {
	p_extensions->push_back("scene"); // Creator 3.x scenes
	p_extensions->push_back("fire"); // Creator 2.x scenes
	p_extensions->push_back("prefab"); // Both (Unity also uses .prefab; pick the importer per file if both are installed)
}

String ResourceImporterCocosScene::get_save_extension() const {
	return "scn";
}

String ResourceImporterCocosScene::get_resource_type() const {
	return "PackedScene";
}

int ResourceImporterCocosScene::get_preset_count() const {
	return 1;
}

String ResourceImporterCocosScene::get_preset_name(int p_idx) const {
	return "Default";
}

void ResourceImporterCocosScene::get_import_options(const String &p_path, List<ImportOption> *r_options, int p_preset) const {
	r_options->push_back(ImportOption(PropertyInfo(Variant::STRING, "assets_root", PROPERTY_HINT_DIR), ""));
	r_options->push_back(ImportOption(PropertyInfo(Variant::BOOL, "nodes/hide_inactive_nodes"), true));
	r_options->push_back(ImportOption(PropertyInfo(Variant::BOOL, "nodes/keep_unmapped_components_as_metadata"), true));
	r_options->push_back(ImportOption(PropertyInfo(Variant::BOOL, "import/physics"), true));
	r_options->push_back(ImportOption(PropertyInfo(Variant::BOOL, "import/cameras"), true));
	r_options->push_back(ImportOption(PropertyInfo(Variant::BOOL, "import/lights"), true));
	r_options->push_back(ImportOption(PropertyInfo(Variant::BOOL, "import/audio"), true));
	r_options->push_back(ImportOption(PropertyInfo(Variant::BOOL, "import/ui_controls"), true));
	r_options->push_back(ImportOption(PropertyInfo(Variant::BOOL, "import/materials"), true));
	r_options->push_back(ImportOption(PropertyInfo(Variant::BOOL, "import/animations"), true));
	r_options->push_back(ImportOption(PropertyInfo(Variant::STRING, "post_processor", PROPERTY_HINT_FILE, "*.gd;GDScript"), ""));
}

bool ResourceImporterCocosScene::get_option_visibility(const String &p_path, const String &p_option, const HashMap<StringName, Variant> &p_options) const {
	return true;
}

Error ResourceImporterCocosScene::import(ResourceUID::ID p_source_id, const String &p_source_file, const String &p_save_path, const HashMap<StringName, Variant> &p_options, List<String> *r_platform_variants, List<String> *r_gen_files, Variant *r_metadata) {
	String assets_root = p_options["assets_root"];
	if (assets_root.is_empty()) {
		assets_root = CocosAssetDB::find_assets_root(p_source_file);
	}

	CocosSceneBuilder::Options opts;
	opts.hide_inactive_nodes = p_options["nodes/hide_inactive_nodes"];
	opts.keep_unmapped_components = p_options["nodes/keep_unmapped_components_as_metadata"];
	opts.import_physics = p_options["import/physics"];
	opts.import_cameras = p_options["import/cameras"];
	opts.import_lights = p_options["import/lights"];
	opts.import_audio = p_options["import/audio"];
	opts.import_ui_controls = p_options["import/ui_controls"];
	opts.import_materials = p_options["import/materials"];
	opts.import_animations = p_options.has("import/animations") ? bool(p_options["import/animations"]) : true;

	CocosSceneBuilder builder;
	builder.set_options(opts);
	builder.set_asset_db(CocosAssetDB::get_for_root(assets_root));

	Error err = OK;
	Node *root = builder.build(p_source_file, &err);
	if (!root) {
		for (const String &w : builder.get_warnings()) {
			ERR_PRINT("Cocos import (" + p_source_file + "): " + w);
		}
		return err == OK ? FAILED : err;
	}
	for (const String &w : builder.get_warnings()) {
		WARN_PRINT("Cocos import (" + p_source_file + "): " + w);
	}

	const String post_processor_path = p_options["post_processor"];
	if (!post_processor_path.is_empty()) {
		Ref<Script> script = ResourceLoader::load(post_processor_path);
		if (script.is_valid()) {
			Ref<RefCounted> instance = memnew(RefCounted);
			instance->set_script(script);
			if (instance->has_method("_post_process")) {
				Variant arg = root;
				const Variant *argp[] = { &arg };
				Callable::CallError ce;
				Variant ret = instance->callp(StringName("_post_process"), argp, 1, ce);
				if (ce.error == Callable::CallError::CALL_OK && ret.get_type() == Variant::OBJECT) {
					Node *replaced = Object::cast_to<Node>(ret.operator Object *());
					if (replaced && replaced != root) {
						if (replaced->get_parent()) {
							replaced->get_parent()->remove_child(replaced);
						}
						memdelete(root);
						root = replaced;
						root->set_owner(nullptr);
						for (int i = 0; i < root->get_child_count(false); i++) {
							// Re-own the tree under the new root.
							List<Node *> stack;
							stack.push_back(root->get_child(i, false));
							while (!stack.is_empty()) {
								Node *n = stack.front()->get();
								stack.pop_front();
								n->set_owner(root);
								if (n->get_scene_file_path().is_empty()) {
									for (int j = 0; j < n->get_child_count(false); j++) {
										stack.push_back(n->get_child(j, false));
									}
								}
							}
						}
					}
				}
			}
		}
	}

	Ref<PackedScene> packed;
	packed.instantiate();
	err = packed->pack(root);
	if (err == OK) {
		err = ResourceSaver::save(packed, p_save_path + "." + get_save_extension());
	}
	memdelete(root);
	return err;
}

// ---------------------------------------------------------------------------

namespace {
// Best-guess resolver for clips imported on their own: the animated node is
// the player's root, its sprite is drawn by the node itself (a Sprite2D) and
// its label is a "Label" child, as the scene importer lays them out.
class StandaloneAnimationResolver : public CocosAnimationResolver {
public:
	bool is_2d = true;
	CocosSceneBuilder *builder = nullptr;

	virtual Target resolve(const String &p_cocos_path) override {
		Target t;
		t.found = true;
		t.is_2d = is_2d;
		String path = p_cocos_path.trim_prefix("/").trim_suffix("/");
		Vector<String> parts = path.split("/", false);
		String godot_path;
		for (const String &part : parts) {
			godot_path = godot_path.is_empty() ? part.validate_node_name() : godot_path.path_join(part.validate_node_name());
		}
		t.node = NodePath(godot_path.is_empty() ? String(".") : godot_path);
		t.visual = t.node;
		t.label = NodePath(godot_path.is_empty() ? String("Label") : godot_path.path_join("Label"));
		return t;
	}

	virtual Ref<Texture2D> load_sprite_frame(const Variant &p_ref) override {
		return builder->sprite_frame_texture(p_ref);
	}
};
} // namespace

String ResourceImporterCocosAnimation::get_importer_name() const {
	return "cocos_creator_animation";
}

String ResourceImporterCocosAnimation::get_visible_name() const {
	return "Cocos Creator Animation";
}

void ResourceImporterCocosAnimation::get_recognized_extensions(List<String> *p_extensions) const {
	p_extensions->push_back("anim");
}

String ResourceImporterCocosAnimation::get_save_extension() const {
	return "res";
}

String ResourceImporterCocosAnimation::get_resource_type() const {
	return "Animation";
}

int ResourceImporterCocosAnimation::get_preset_count() const {
	return 1;
}

String ResourceImporterCocosAnimation::get_preset_name(int p_idx) const {
	return "Default";
}

void ResourceImporterCocosAnimation::get_import_options(const String &p_path, List<ImportOption> *r_options, int p_preset) const {
	r_options->push_back(ImportOption(PropertyInfo(Variant::INT, "dimension", PROPERTY_HINT_ENUM, "Auto,2D,3D"), 0));
	r_options->push_back(ImportOption(PropertyInfo(Variant::STRING, "assets_root", PROPERTY_HINT_DIR), ""));
}

bool ResourceImporterCocosAnimation::get_option_visibility(const String &p_path, const String &p_option, const HashMap<StringName, Variant> &p_options) const {
	return true;
}

Error ResourceImporterCocosAnimation::import(ResourceUID::ID p_source_id, const String &p_source_file, const String &p_save_path, const HashMap<StringName, Variant> &p_options, List<String> *r_platform_variants, List<String> *r_gen_files, Variant *r_metadata) {
	const String save_path = p_save_path + "." + get_save_extension();

	// Blazium's own binary .anim files: pass through.
	{
		Ref<FileAccess> f = FileAccess::open(p_source_file, FileAccess::READ);
		ERR_FAIL_COND_V(f.is_null(), ERR_FILE_CANT_OPEN);
		uint8_t magic[4] = {};
		f->get_buffer(magic, 4);
		if ((magic[0] == 'R' && magic[1] == 'S' && magic[2] == 'R' && magic[3] == 'C') || (magic[0] == 'R' && magic[1] == 'S' && magic[2] == 'C' && magic[3] == 'C')) {
			f.unref();
			Ref<ResourceFormatLoaderBinary> loader;
			loader.instantiate();
			Error err = OK;
			Ref<Resource> res = loader->load(p_source_file, p_source_file, &err);
			ERR_FAIL_COND_V_MSG(res.is_null(), err == OK ? FAILED : err, "Could not load binary resource '" + p_source_file + "'.");
			return ResourceSaver::save(res, save_path);
		}
	}

	const Array objects = CocosAnimation::load_clip_json(p_source_file);
	ERR_FAIL_COND_V_MSG(objects.is_empty(), ERR_PARSE_ERROR, "'" + p_source_file + "' is neither a Cocos Creator animation clip nor a Blazium binary resource.");

	String assets_root = p_options["assets_root"];
	if (assets_root.is_empty()) {
		assets_root = CocosAssetDB::find_assets_root(p_source_file);
	}
	CocosSceneBuilder builder;
	builder.set_asset_db(CocosAssetDB::get_for_root(assets_root));

	StandaloneAnimationResolver resolver;
	resolver.builder = &builder;
	const int dimension = p_options["dimension"];
	resolver.is_2d = dimension == 0 ? CocosAnimation::guess_is_2d(objects) : dimension == 1;

	PackedStringArray warnings;
	Ref<Animation> anim = CocosAnimation::convert(objects, &resolver, warnings);
	ERR_FAIL_COND_V(anim.is_null(), FAILED);
	for (const String &w : warnings) {
		print_verbose("Cocos animation (" + p_source_file + "): " + w);
	}
	return ResourceSaver::save(anim, save_path);
}

// ---------------------------------------------------------------------------

static const char *GENERATED_MARKER = "# cocos-generated-md5: ";

// Writes p_text to p_path unless the file exists and was edited by hand.
static Error _write_generated(const String &p_path, const String &p_text, bool &r_kept_user_edits) {
	r_kept_user_edits = false;
	if (FileAccess::exists(p_path)) {
		const String existing = FileAccess::get_file_as_string(p_path);
		const int nl = existing.find_char('\n');
		const String first = nl < 0 ? existing : existing.substr(0, nl);
		const String rest = nl < 0 ? String() : existing.substr(nl + 1);
		if (!first.begins_with(GENERATED_MARKER) || first.trim_prefix(GENERATED_MARKER).strip_edges() != rest.md5_text()) {
			r_kept_user_edits = true;
			return OK;
		}
		if (rest == p_text) {
			return OK; // Up to date.
		}
	}
	if (!DirAccess::exists(p_path.get_base_dir())) {
		DirAccess::make_dir_recursive_absolute(p_path.get_base_dir());
	}
	Ref<FileAccess> f = FileAccess::open(p_path, FileAccess::WRITE);
	ERR_FAIL_COND_V(f.is_null(), ERR_FILE_CANT_WRITE);
	f->store_string(String(GENERATED_MARKER) + p_text.md5_text() + "\n" + p_text);
	return OK;
}

// The translator only emits what it understands, but GDScript's static checks
// can still reject a line (a type mismatch the TypeScript never had). Compile
// the result with Blazium's own GDScript parser/analyzer and turn every line it
// rejects (with its block, for block headers) into a TODO, until it compiles.
static String _repair_until_compiles(const String &p_text, const String &p_path, int &r_repaired) {
	r_repaired = 0;
#ifdef MODULE_GDSCRIPT_ENABLED
	Vector<String> lines = p_text.split("\n");
	for (int iter = 0; iter < 64; iter++) {
		const String source = String("\n").join(lines);
		GDScriptParser parser;
		Error err = parser.parse(source, p_path, false);
		if (err == OK) {
			GDScriptAnalyzer analyzer(&parser);
			err = analyzer.analyze();
		}
		if (err == OK && parser.get_errors().is_empty()) {
			return source;
		}
		if (parser.get_errors().is_empty()) {
			return source;
		}
		// Disable every line the parser/analyzer rejected in this pass.
		HashSet<int> bad_lines;
		for (const GDScriptParser::ParserError &pe : parser.get_errors()) {
			bad_lines.insert(pe.start_line - 1);
		}
		bool changed = false;
		for (int l = 0; l < lines.size(); l++) {
			if (!bad_lines.has(l)) {
				continue;
			}
			const String orig = lines[l];
			const String stripped = orig.strip_edges();
			if (stripped.is_empty() || stripped.begins_with("#") || stripped.begins_with("pass # TODO")) {
				continue;
			}
			int ind = 0;
			while (ind < orig.length() && orig[ind] == '\t') {
				ind++;
			}
			const String indent = orig.substr(0, ind);
			const String note = "# TODO(cocos): (did not compile) " + stripped;
			lines.write[l] = ind == 0 ? note : indent + "pass " + note;
			r_repaired++;
			changed = true;
			if (stripped.ends_with(":")) {
				// A block header: its body goes with it.
				for (int k = l + 1; k < lines.size(); k++) {
					const String &body = lines[k];
					int bi = 0;
					while (bi < body.length() && body[bi] == '\t') {
						bi++;
					}
					if (!body.strip_edges().is_empty() && bi <= ind) {
						break;
					}
					if (!body.strip_edges().is_empty() && !body.strip_edges().begins_with("#")) {
						lines.write[k] = indent + "# TODO(cocos): " + body.strip_edges();
					}
				}
			}
		}
		if (!changed) {
			return source; // Errors on lines that cannot be disabled further.
		}
	}
	return String("\n").join(lines);
#else
	return p_text;
#endif
}

// Translates one .ts to its .gd (after the .ts files it imports, so their
// scripts exist when this one is compile-checked), repairs and writes it.
void ResourceImporterCocosScript::generate_gdscript(const String &p_source_file, const Ref<CocosAssetDB> &p_db, CocosScript::Stats &r_stats, int &r_repaired, String &r_gd_path) {
	static thread_local HashSet<String> in_progress;
	r_repaired = 0;
	r_gd_path = String();
	if (in_progress.has(p_source_file)) {
		return; // Import cycle: the other side compiles against what exists.
	}
	in_progress.insert(p_source_file);

	// The script's UUID (from its .meta) keys the property types scenes store.
	HashMap<String, CocosScript::PropertyHint> hints;
	Variant meta = JSON::parse_string(FileAccess::get_file_as_string(p_source_file + ".meta"));
	if (meta.get_type() == Variant::DICTIONARY) {
		const String uuid = Dictionary(meta).get("uuid", String());
		if (const HashMap<String, String> *types = p_db->get_script_property_types(uuid)) {
			for (const KeyValue<String, String> &kv : *types) {
				CocosScript::PropertyHint h;
				h.godot_type = kv.value;
				hints[kv.key] = h;
			}
		}
	}

	const String source = FileAccess::get_file_as_string(p_source_file);
	String class_name;
	String gd = CocosScript::translate(source, p_source_file, hints, r_stats, class_name);
	if (!gd.is_empty()) {
		const String gd_path = p_db->resource_path(p_source_file);
		// The helper and the imported modules must exist before the check.
		bool kept = false;
		_write_generated(CocosScript::helper_path(), CocosScript::helper_source(), kept);
		for (const String &dep : r_stats.dependencies) {
			if (!FileAccess::exists(p_db->resource_path(dep))) {
				CocosScript::Stats dep_stats;
				int dep_repaired = 0;
				String dep_gd;
				generate_gdscript(dep, p_db, dep_stats, dep_repaired, dep_gd);
			}
		}
		gd = _repair_until_compiles(gd, gd_path, r_repaired);
		r_stats.translated = MAX(0, r_stats.translated - r_repaired);
		Error err = _write_generated(gd_path, gd, kept);
		if (err != OK) {
			ERR_PRINT("Could not write '" + gd_path + "'.");
		} else if (kept) {
			print_line("Cocos script: kept your edited '" + gd_path + "' (delete its first line or the file to regenerate it).");
		}
		r_gd_path = gd_path;
	}
	in_progress.erase(p_source_file);
}

void ResourceImporterCocosScript::get_import_options(const String &p_path, List<ImportOption> *r_options, int p_preset) const {
	r_options->push_back(ImportOption(PropertyInfo(Variant::BOOL, "generate_gdscript"), true));
	r_options->push_back(ImportOption(PropertyInfo(Variant::STRING, "assets_root", PROPERTY_HINT_DIR), ""));
}

Error ResourceImporterCocosScript::import(ResourceUID::ID p_source_id, const String &p_source_file, const String &p_save_path, const HashMap<StringName, Variant> &p_options, List<String> *r_platform_variants, List<String> *r_gen_files, Variant *r_metadata) {
	Ref<Resource> marker;
	marker.instantiate();
	const String save_path = p_save_path + "." + get_save_extension();
	if (!bool(p_options["generate_gdscript"])) {
		return ResourceSaver::save(marker, save_path);
	}

	String assets_root = p_options["assets_root"];
	if (assets_root.is_empty()) {
		assets_root = CocosAssetDB::find_assets_root(p_source_file);
	}
	Ref<CocosAssetDB> db = CocosAssetDB::get_for_root(assets_root);

	CocosScript::Stats stats;
	int repaired = 0;
	String gd_path;
	generate_gdscript(p_source_file, db, stats, repaired, gd_path);
	if (!gd_path.is_empty()) {
		marker->set_meta("repaired", repaired);
		marker->set_meta("statements", stats.statements);
		marker->set_meta("translated", stats.translated);
		marker->set_meta("gdscript", gd_path);
	}
	return ResourceSaver::save(marker, save_path);
}
