/**************************************************************************/
/*  cocos_project_converter.cpp                                           */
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

#include "cocos_project_converter.h"

#include "scene/resources/placeholder_textures.h"

#ifdef TOOLS_ENABLED

#include "cocos_asset_db.h"
#include "cocos_scene_builder.h"
#include "cocos_script.h"
#include "resource_importer_cocos.h"

#include "core/config/project_settings.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/json.h"
#include "core/io/resource_loader.h"
#include "core/io/resource_saver.h"
#include "core/object/class_db.h"
#include "core/os/os.h"
#include "editor/editor_node.h"
#include "editor/file_system/editor_file_system.h"
#include "scene/gui/control.h"
#include "scene/main/scene_tree.h"
#include "scene/resources/packed_scene.h"

namespace {

const int MAX_WINDOW_SIZE = 16384;

// A file that crashes the conversion would do so each time that the project is
// opened. Notes down what is being converted, to leave out what stopped it twice.
class CrashGuard {
	String current_path;
	String stopped_path;
	PackedStringArray stopped;

public:
	void start(const String &p_staging) {
		current_path = p_staging.path_join("current.txt");
		stopped_path = p_staging.path_join("stopped.txt");
		if (FileAccess::exists(stopped_path)) {
			stopped = FileAccess::get_file_as_string(stopped_path).split("\n", false);
		}
		const String last = FileAccess::exists(current_path) ? FileAccess::get_file_as_string(current_path) : String();
		if (!last.is_empty()) {
			stopped.push_back(last);
			Ref<FileAccess> f = FileAccess::open(stopped_path, FileAccess::WRITE);
			if (f.is_valid()) {
				f->store_string(String("\n").join(stopped));
			}
		}
	}
	bool skips(const String &p_path) const { return stopped.count(p_path) >= 2; }
	void enter(const String &p_path) const {
		Ref<FileAccess> f = FileAccess::open(current_path, FileAccess::WRITE);
		if (f.is_valid()) {
			f->store_string(p_path);
		}
	}
};

// Files Blazium imports by itself: copied into the new project as they are.
bool _is_media(const String &p_ext) {
	static const char *exts[] = { "png", "jpg", "jpeg", "webp", "bmp", "tga", "svg", "hdr", "exr", "ktx", "ktx2", "dds",
		"mp3", "ogg", "wav", "ttf", "otf", "woff", "woff2", "fnt", "glb", "gltf", "bin", "fbx", "obj", "json", "txt", "csv", "ogv", "dbbin", nullptr };
	for (int i = 0; exts[i]; i++) {
		if (p_ext == exts[i]) {
			return true;
		}
	}
	return false;
}

// Cocos sources the conversion pass reads (kept only while converting).
bool _is_source(const String &p_file, const String &p_ext) {
	if (p_file.ends_with(".d.ts")) {
		return false;
	}
	static const char *exts[] = { "meta", "scene", "fire", "prefab", "ts", "anim", "mtl", "plist", "pmtl", "json", "labelatlas", "pac", "rt", nullptr };
	for (int i = 0; exts[i]; i++) {
		if (p_ext == exts[i]) {
			return true;
		}
	}
	return false;
}

Error _copy_file(const String &p_from, const String &p_to) {
	Ref<DirAccess> da = DirAccess::create(DirAccess::ACCESS_FILESYSTEM);
	da->make_dir_recursive(p_to.get_base_dir());
	return da->copy(p_from, p_to);
}

struct CopyStats {
	int media = 0;
	int sources = 0;
	int js = 0;
};

void _copy_tree(const String &p_from, const String &p_rel, const String &p_dest, const String &p_staging, CopyStats &r_stats) {
	Ref<DirAccess> da = DirAccess::open(p_from.path_join(p_rel));
	if (da.is_null()) {
		return;
	}
	for (const String &sub : da->get_directories()) {
		if (!sub.begins_with(".")) {
			_copy_tree(p_from, p_rel.path_join(sub), p_dest, p_staging, r_stats);
		}
	}
	for (const String &f : da->get_files()) {
		const String rel = p_rel.path_join(f);
		const String ext = f.get_extension().to_lower();
		const String from = p_from.path_join(rel);
		if (_is_media(ext) && _copy_file(from, p_dest.path_join(rel)) == OK) {
			r_stats.media++;
		}
		if (_is_source(f, ext) && _copy_file(from, p_staging.path_join(rel)) == OK) {
			r_stats.sources++;
		}
		if (ext == "js") {
			r_stats.js++;
		}
	}
}

Dictionary _read_json(const String &p_path) {
	const Variant v = JSON::parse_string(FileAccess::get_file_as_string(p_path));
	return v.get_type() == Variant::DICTIONARY ? Dictionary(v) : Dictionary();
}

void _collect(const String &p_dir, LocalVector<String> &r_files) {
	Ref<DirAccess> da = DirAccess::open(p_dir);
	if (da.is_null()) {
		return;
	}
	for (const String &sub : da->get_directories()) {
		_collect(p_dir.path_join(sub), r_files);
	}
	for (const String &f : da->get_files()) {
		r_files.push_back(p_dir.path_join(f));
	}
}

struct JobState {
	Ref<CocosAssetDB> db;
	HashSet<String> built;
	HashSet<String> building;
	int scenes_ok = 0;
	int scenes_failed = 0;
	PackedStringArray warnings;
	PackedStringArray failures;
	CrashGuard guard;
};

// Builds one scene or prefab (prefabs it instances first) into its .tscn.
void _build_document(JobState &r_job, const String &p_path) {
	if (r_job.built.has(p_path) || r_job.building.has(p_path)) {
		return;
	}
	r_job.building.insert(p_path);
	// Nested prefabs must exist as .tscn before they are instanced.
	const String text = FileAccess::get_file_as_string(p_path);
	int at = 0;
	while ((at = text.find("\"__uuid__\"", at)) >= 0) {
		const int q1 = text.find_char('"', text.find_char(':', at) + 1);
		const int q2 = q1 >= 0 ? text.find_char('"', q1 + 1) : -1;
		at = q2 > 0 ? q2 : at + 10;
		if (q1 < 0 || q2 < 0) {
			continue;
		}
		const String dep = r_job.db->get_path(text.substr(q1 + 1, q2 - q1 - 1));
		if (dep.get_extension().to_lower() == "prefab" && dep != p_path) {
			_build_document(r_job, dep);
		}
	}

	const String rel = p_path.trim_prefix(r_job.db->get_root().trim_suffix("/") + "/");
	if (r_job.guard.skips(p_path)) {
		r_job.scenes_failed++;
		r_job.failures.push_back(rel + " (the conversion stopped at it twice)");
		r_job.building.erase(p_path);
		r_job.built.insert(p_path);
		return;
	}
	r_job.guard.enter(p_path);

	CocosSceneBuilder builder;
	builder.set_asset_db(r_job.db);
	Error err = OK;
	Node *root = builder.build(p_path, &err);
	for (const String &w : builder.get_warnings()) {
		r_job.warnings.push_back(rel + ": " + w);
	}
	if (root) {
		Ref<PackedScene> packed;
		packed.instantiate();
		err = packed->pack(root);
		if (err == OK) {
			const String out = r_job.db->resource_path(p_path);
			DirAccess::make_dir_recursive_absolute(ProjectSettings::get_singleton()->globalize_path(out.get_base_dir()));
			err = ResourceSaver::save(packed, out);
		}
		memdelete(root);
	}
	if (root && err == OK) {
		r_job.scenes_ok++;
	} else {
		r_job.scenes_failed++;
		r_job.failures.push_back(rel);
	}
	r_job.building.erase(p_path);
	r_job.built.insert(p_path);
}

// The scene a player starts in: a name that says so, else the first scene.
String _pick_main_scene(const LocalVector<String> &p_scenes) {
	static const char *names[] = { "main", "start", "launch", "boot", "loading", "login", "menu", "home", "game", "index", nullptr };
	for (int i = 0; names[i]; i++) {
		for (const String &s : p_scenes) {
			if (s.get_file().get_basename().to_lower() == names[i]) {
				return s;
			}
		}
	}
	return p_scenes.is_empty() ? String() : p_scenes[0];
}

} // namespace

bool CocosProjectConverter::is_source_project(const String &p_dir) const {
	if (!DirAccess::exists(p_dir.path_join("assets")) || FileAccess::exists(p_dir.path_join("project.godot")) || FileAccess::exists(p_dir.path_join("project.blazium"))) {
		return false;
	}
	if (DirAccess::exists(p_dir.path_join("settings")) || FileAccess::exists(p_dir.path_join("project.json"))) {
		return true; // Cocos Creator 3.x / 2.x.
	}
	const String package = FileAccess::get_file_as_string(p_dir.path_join("package.json"));
	return package.contains("\"creator\"") || (package.contains("\"uuid\"") && package.contains("\"version\""));
}

String CocosProjectConverter::get_project_name(const String &p_source_dir) const {
	const Dictionary package = _read_json(p_source_dir.path_join("package.json"));
	const String name = package.get("name", String());
	return name.is_empty() ? ProjectConverter::get_project_name(p_source_dir) : name;
}

Vector<String> CocosProjectConverter::get_editor_pass_args() const {
	Vector<String> args;
	args.push_back("--cocos-convert");
	return args;
}

Error CocosProjectConverter::prepare(const String &p_source_dir, const String &p_dest_dir, String &r_error) {
	const String assets = p_source_dir.path_join("assets");
	if (!DirAccess::exists(assets)) {
		r_error = "The project has no 'assets' folder.";
		return ERR_FILE_NOT_FOUND;
	}
	if ((p_dest_dir.simplify_path() + "/").begins_with(p_source_dir.simplify_path().trim_suffix("/") + "/")) {
		r_error = "The new project can't be inside of the Cocos project.";
		return ERR_INVALID_PARAMETER;
	}
	const String staging = p_dest_dir.path_join(String(STAGING_DIR).trim_prefix("res://"));

	// Design resolution (3.x settings, 2.x project.json); the conversion pass
	// falls back to the main scene's canvas.
	Vector2i design;
	{
		const Dictionary general = Dictionary(_read_json(p_source_dir.path_join("settings/v2/packages/project.json")).get("general", Dictionary()));
		const Dictionary res = general.get("designResolution", Dictionary());
		design = Vector2i(int(res.get("width", 0)), int(res.get("height", 0)));
		if (design.x <= 0 || design.y <= 0) {
			const Dictionary legacy = _read_json(p_source_dir.path_join("settings/project.json"));
			design = Vector2i(int(legacy.get("design-resolution-width", 0)), int(legacy.get("design-resolution-height", 0)));
		}
	}

	HashMap<String, Variant> settings;
	PackedStringArray features = ProjectSettings::get_required_features();
	features.push_back("Forward Plus");
	features.sort();
	settings["application/config/name"] = get_project_name(p_source_dir);
	settings["application/config/description"] = "Converted from Cocos Creator.";
	settings["application/config/features"] = features;
	settings["display/window/stretch/mode"] = "canvas_items";
	settings["display/window/stretch/aspect"] = "expand";
	if (design.x > 0 && design.y > 0 && design.x <= MAX_WINDOW_SIZE && design.y <= MAX_WINDOW_SIZE) {
		settings["display/window/size/viewport_width"] = design.x;
		settings["display/window/size/viewport_height"] = design.y;
	}
	Error err = ProjectSettings::get_singleton()->save_custom(p_dest_dir.path_join(ProjectSettings::PROJECT_FILE_BLAZIUM), settings, Vector<String>(), false);
	if (err != OK) {
		r_error = "Could not write the project file.";
		return err;
	}

	CopyStats stats;
	_copy_tree(assets, String(), p_dest_dir, staging.path_join("assets"), stats);

	Dictionary job;
	job["source"] = p_source_dir;
	job["design_width"] = design.x;
	job["design_height"] = design.y;
	job["media"] = stats.media;
	job["javascript"] = stats.js;
	DirAccess::make_dir_recursive_absolute(staging.path_join("assets")); // There may be no sources.
	Ref<FileAccess> f = FileAccess::open(staging.path_join("job.json"), FileAccess::WRITE);
	if (f.is_null()) {
		r_error = "Could not write to the new project's folder.";
		return ERR_FILE_CANT_WRITE;
	}
	f->store_string(JSON::stringify(job, "\t"));
	return OK;
}

bool CocosProjectConverter::has_pending_job() {
	return FileAccess::exists(String(STAGING_DIR).path_join("job.json"));
}

String CocosProjectConverter::run_pending_job() {
	const String staging = STAGING_DIR;
	const String src_root = staging.path_join("assets");
	const Dictionary job = _read_json(staging.path_join("job.json"));

	JobState state;
	state.guard.start(staging);
	CocosAssetDB::clear_cache();
	state.db = CocosAssetDB::get_for_root(src_root);
	state.db->set_output_root("res://");
	CocosScript::set_output_mapping(src_root, "res://");

	LocalVector<String> files;
	_collect(src_root, files);
	LocalVector<String> scripts, prefabs, scenes;
	bool render_textures = false;
	for (const String &path : files) {
		const String ext = path.get_extension().to_lower();
		if (ext == "rt") {
			// A render texture: a placeholder of its size that the runtime helper
			// swaps for a live viewport texture (cocos_runtime/cc_render_textures.gd).
			const Dictionary rt = _read_json(path);
			const Dictionary content = rt.get("content", Dictionary());
			Ref<PlaceholderTexture2D> tex;
			tex.instantiate();
			tex->set_size(Size2(MAX(1, int(content.get("w", 512))), MAX(1, int(content.get("h", 512)))));
			tex->set_meta("cc_render_texture", true);
			const String out = state.db->resource_path(path);
			DirAccess::make_dir_recursive_absolute(ProjectSettings::get_singleton()->globalize_path(out.get_base_dir()));
			ResourceSaver::save(tex, out);
			render_textures = true;
			continue;
		}
		if (ext == "ts" && !path.ends_with(".d.ts")) {
			scripts.push_back(path);
		} else if (ext == "prefab") {
			prefabs.push_back(path);
		} else if (ext == "scene" || ext == "fire") {
			scenes.push_back(path);
		}
	}
	scripts.sort();
	prefabs.sort();
	scenes.sort();

	// Scripts first: scenes attach them.
	// Cocos' own automated-test harness (assets/auto-test-case) imports
	// automation-framework, which isn't part of the project: it is converted
	// but kept out of the translated percentage.
	int scripts_ok = 0;
	int statements = 0;
	int translated = 0;
	int harness_scripts = 0;
	int harness_framework = 0;
	int harness_statements = 0;
	int harness_translated = 0;
	for (const String &ts : scripts) {
		CocosScript::Stats st;
		int repaired = 0;
		String gd;
		if (state.guard.skips(ts)) {
			state.failures.push_back(ts.trim_prefix(src_root + "/") + " (the conversion stopped at it twice)");
			continue;
		}
		state.guard.enter(ts);
		ResourceImporterCocosScript::generate_gdscript(ts, state.db, st, repaired, gd);
		const bool harness = ts.trim_prefix(src_root).trim_prefix("/").begins_with("auto-test-case/");
		if (harness) {
			harness_scripts++;
			if (FileAccess::get_file_as_string(ts).contains("automation-framework")) {
				harness_framework++;
			}
		}
		if (!gd.is_empty()) {
			scripts_ok++;
			if (!harness) {
				statements += st.statements;
				translated += st.translated;
			} else {
				harness_statements += st.statements;
				harness_translated += st.translated;
			}
		}
	}
	// The generated files are final here: drop the regeneration marker line.
	for (const String &ts : scripts) {
		const String gd = state.db->resource_path(ts);
		String text = FileAccess::exists(gd) ? FileAccess::get_file_as_string(gd) : String();
		if (text.begins_with("# cocos-generated-md5: ")) {
			text = text.substr(text.find_char('\n') + 1);
			Ref<FileAccess> wf = FileAccess::open(gd, FileAccess::WRITE);
			if (wf.is_valid()) {
				wf->store_string(text);
			}
		}
	}
	{
		const String helper = CocosScript::helper_path();
		const String text = FileAccess::exists(helper) ? FileAccess::get_file_as_string(helper) : String();
		if (text.begins_with("# cocos-generated-md5: ")) {
			Ref<FileAccess> wf = FileAccess::open(helper, FileAccess::WRITE);
			if (wf.is_valid()) {
				wf->store_string(text.substr(text.find_char('\n') + 1));
			}
		}
	}
	if (render_textures) {
		Ref<FileAccess> f = FileAccess::open(CocosScript::render_texture_binder_path(), FileAccess::WRITE);
		if (f.is_valid()) {
			f->store_string(CocosScript::render_texture_binder_source());
		}
	}
	for (const String &p : prefabs) {
		_build_document(state, p);
	}
	for (const String &s : scenes) {
		_build_document(state, s);
	}

	// Main scene and window size.
	LocalVector<String> scene_outputs;
	for (const String &s : scenes) {
		if (FileAccess::exists(state.db->resource_path(s))) {
			scene_outputs.push_back(state.db->resource_path(s));
		}
	}
	const String main_scene = _pick_main_scene(scene_outputs);
	ProjectSettings *ps = ProjectSettings::get_singleton();
	if (!main_scene.is_empty()) {
		ps->set_setting("application/run/main_scene", main_scene);
		if (int(job.get("design_width", 0)) <= 0) {
			// The main scene's Canvas size is the design resolution.
			String source_scene;
			for (const String &s : scenes) {
				if (state.db->resource_path(s) == main_scene) {
					source_scene = s;
				}
			}
			const Variant parsed = JSON::parse_string(FileAccess::get_file_as_string(source_scene));
			const Array objects = parsed.get_type() == Variant::ARRAY ? Array(parsed) : Array();
			int canvas_node = -1;
			for (int i = 0; i < objects.size() && canvas_node < 0; i++) {
				const Dictionary o = objects[i].get_type() == Variant::DICTIONARY ? Dictionary(objects[i]) : Dictionary();
				if (String(o.get("__type__", "")) == "cc.Canvas" && o.get("node", Variant()).get_type() == Variant::DICTIONARY) {
					canvas_node = Dictionary(o["node"]).get("__id__", -1);
				}
			}
			for (int i = 0; i < objects.size() && canvas_node >= 0; i++) {
				const Dictionary o = objects[i].get_type() == Variant::DICTIONARY ? Dictionary(objects[i]) : Dictionary();
				const Variant node = o.get("node", Variant());
				if (String(o.get("__type__", "")) == "cc.UITransform" && node.get_type() == Variant::DICTIONARY && int(Dictionary(node).get("__id__", -2)) == canvas_node) {
					const Dictionary size = o.get("_contentSize", Dictionary());
					const int w = size.get("width", 0);
					const int h = size.get("height", 0);
					if (w > 0 && h > 0 && w <= MAX_WINDOW_SIZE && h <= MAX_WINDOW_SIZE) {
						ps->set_setting("display/window/size/viewport_width", w);
						ps->set_setting("display/window/size/viewport_height", h);
					}
					break;
				}
			}
		}
	}
	ps->save();

	// Report.
	const int pct = statements > 0 ? int(100.0 * translated / statements) : 100;
	String summary = vformat("Converted %d scenes and prefabs, %d scripts (%d%% of statements translated, the rest kept as \"# TODO(cocos):\" comments) and copied %d asset files.",
			state.scenes_ok, scripts_ok, pct, int(job.get("media", 0)));
	if (!main_scene.is_empty()) {
		summary += "\nMain scene: " + main_scene.trim_prefix("res://");
	}
	if (state.scenes_failed > 0) {
		summary += vformat("\n%d scenes could not be converted (see cocos_conversion_report.txt).", state.scenes_failed);
	}
	if (harness_scripts > 0) {
		summary += vformat("\nTest harness, not applicable: %d scripts in assets/auto-test-case are Cocos' automated tests (%d import automation-framework, which isn't part of the project). They are converted but not counted in the percentage.", harness_scripts, harness_framework);
	}
	if (int(job.get("javascript", 0)) > 0) {
		summary += vformat("\n%d JavaScript files were not converted (only TypeScript is).", int(job.get("javascript", 0)));
	}
	String report = "Cocos Creator conversion report\n\nSource: " + String(job.get("source", "")) + "\n\n" + summary + "\n";
	report += vformat("\nStatements translated: %d of %d", translated, statements);
	if (harness_scripts > 0) {
		report += vformat(" (test harness, not counted: %d of %d)", harness_translated, harness_statements);
	}
	report += "\n";
	if (!state.failures.is_empty()) {
		report += "\nNot converted:\n  " + String("\n  ").join(state.failures) + "\n";
	}
	if (!state.warnings.is_empty()) {
		report += "\nNotes (" + itos(state.warnings.size()) + "):\n  " + String("\n  ").join(state.warnings) + "\n";
	}
	Ref<FileAccess> rf = FileAccess::open("res://cocos_conversion_report.txt", FileAccess::WRITE);
	if (rf.is_valid()) {
		rf->store_string(report);
	}
	summary += "\nDetails: cocos_conversion_report.txt";

	// Nothing from Cocos stays behind.
	CocosScript::set_output_mapping(String(), String());
	state.db->set_output_root(String());
	state.db.unref();
	CocosAssetDB::clear_cache();
	{
		const String abs = ProjectSettings::get_singleton()->globalize_path(staging);
		Ref<DirAccess> da = DirAccess::open(abs);
		if (da.is_valid()) {
			da->erase_contents_recursive();
		}
		DirAccess::remove_absolute(abs);
	}
	Ref<FileAccess> res = FileAccess::open(ProjectConverter::result_file(ProjectSettings::get_singleton()->get_resource_path()), FileAccess::WRITE);
	if (res.is_valid()) {
		res->store_string(summary);
	}
	return summary;
}

String CocosConversionPlugin::prepare_project(const String &p_source_dir, const String &p_dest_dir) {
	CocosProjectConverter conv;
	if (!conv.is_source_project(p_source_dir)) {
		return "Not a Cocos Creator project: " + p_source_dir;
	}
	DirAccess::make_dir_recursive_absolute(p_dest_dir);
	String error;
	conv.prepare(p_source_dir, p_dest_dir, error);
	return error;
}

void CocosConversionPlugin::_bind_methods() {
	ClassDB::bind_static_method("CocosConversionPlugin", D_METHOD("prepare_project", "source_dir", "dest_dir"), &CocosConversionPlugin::prepare_project);
}

void CocosConversionPlugin::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_READY: {
			set_process(!done && CocosProjectConverter::has_pending_job());
		} break;
		case NOTIFICATION_PROCESS: {
			// Wait for Blazium to import the copied media first.
			EditorFileSystem *efs = EditorFileSystem::get_singleton();
			if (!efs || efs->doing_first_scan() || efs->is_scanning() || efs->is_importing()) {
				idle_frames = 0;
				return;
			}
			if (++idle_frames < 10) {
				return;
			}
			set_process(false);
			done = true;
			const String summary = CocosProjectConverter::run_pending_job();
			bool quit = false;
			for (const String &arg : OS::get_singleton()->get_cmdline_user_args()) {
				quit = quit || arg == "--cocos-convert";
			}
			if (quit) {
				SceneTree::get_singleton()->quit();
			} else {
				efs->scan();
				EditorNode::get_singleton()->show_warning(summary, "Cocos Creator Project Converted");
			}
		} break;
	}
}

#endif // TOOLS_ENABLED
