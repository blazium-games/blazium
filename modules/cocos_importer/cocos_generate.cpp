/**************************************************************************/
/*  cocos_generate.cpp                                                    */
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

#include "cocos_generate.h"

#include "cocos_animation.h"
#include "cocos_asset_db.h"
#include "cocos_scene_builder.h"
#include "cocos_script.h"

#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/json.h"
#include "core/os/os.h"

#include "modules/modules_enabled.gen.h"
#ifdef MODULE_GDSCRIPT_ENABLED
#include "modules/gdscript/gdscript_analyzer.h"
#include "modules/gdscript/gdscript_parser.h"
#endif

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

Ref<Animation> CocosGenerate::standalone_clip(const String &p_source_file, const Ref<CocosAssetDB> &p_db, PackedStringArray &r_warnings) {
	const Array objects = CocosAnimation::load_clip_json(p_source_file);
	if (objects.is_empty()) {
		return Ref<Animation>();
	}
	CocosSceneBuilder builder;
	builder.set_asset_db(p_db);
	StandaloneAnimationResolver resolver;
	resolver.builder = &builder;
	resolver.is_2d = CocosAnimation::guess_is_2d(objects);
	return CocosAnimation::convert(objects, &resolver, r_warnings);
}

// ---------------------------------------------------------------------------

static const char *GENERATED_MARKER = "# cocos-generated-md5: ";

// Whether a generated file is still as it was generated.
static bool _is_ours(const String &p_path) {
	const String existing = FileAccess::get_file_as_string(p_path);
	const int nl = existing.find_char('\n');
	return nl > 0 && existing.begins_with(GENERATED_MARKER) && existing.substr(0, nl).trim_prefix(GENERATED_MARKER).strip_edges() == existing.substr(nl + 1).md5_text();
}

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

#ifdef MODULE_GDSCRIPT_ENABLED
// A line that was taken out of a while loop may be the one that ends it. Takes
// the loop out as well, rather than let the game hang.
static void _drop_endless_loop(Vector<String> &r_lines, int p_line, int p_indent) {
	int indent = p_indent;
	for (int l = p_line - 1; l >= 0 && indent > 0; l--) {
		const String text = r_lines[l];
		int ind = 0;
		while (ind < text.length() && text[ind] == '\t') {
			ind++;
		}
		const String code = text.strip_edges();
		if (code.is_empty() || code.begins_with("#") || ind >= indent) {
			continue;
		}
		indent = ind;
		if (!code.begins_with("while ")) {
			continue;
		}
		const String margin = text.substr(0, ind);
		r_lines.write[l] = margin + "pass # TODO(cocos): (a line of this loop did not compile) " + code;
		for (int k = l + 1; k < r_lines.size(); k++) {
			const String body = r_lines[k];
			int bi = 0;
			while (bi < body.length() && body[bi] == '\t') {
				bi++;
			}
			const String inside = body.strip_edges();
			if (inside.is_empty()) {
				continue;
			}
			if (bi <= ind) {
				break;
			}
			r_lines.write[k] = margin + "# TODO(cocos): " + inside.trim_prefix("pass # TODO(cocos): ").trim_prefix("# TODO(cocos): ");
		}
		return;
	}
}
#endif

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
		{
			// Inner classes, and scripts that this one imports and that import it,
			// are looked up in the file.
			Ref<FileAccess> f = FileAccess::open(p_path, FileAccess::WRITE);
			if (f.is_valid()) {
				f->store_string(source);
			}
		}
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
			if (OS::get_singleton()->has_environment("COCOS_TS_DEBUG")) {
				print_line(vformat("%s:%d: %s", p_path, pe.start_line, pe.message));
			}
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
			_drop_endless_loop(lines, l, ind);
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
void CocosGenerate::generate_gdscript(const String &p_source_file, const Ref<CocosAssetDB> &p_db, CocosScript::Stats &r_stats, int &r_repaired, String &r_gd_path) {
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
		if (FileAccess::exists(gd_path) && !_is_ours(gd_path)) {
			print_line("Cocos script: kept your edited '" + gd_path + "' (delete its first line or the file to regenerate it).");
			r_gd_path = gd_path;
			in_progress.erase(p_source_file);
			return;
		}
		if (FileAccess::exists(gd_path)) {
			DirAccess::remove_absolute(gd_path);
		}
		_write_generated(CocosScript::helper_path(), CocosScript::helper_source(), kept);
		for (const String &dep : r_stats.dependencies) {
			if (!FileAccess::exists(p_db->resource_path(dep))) {
				CocosScript::Stats dep_stats;
				int dep_repaired = 0;
				String dep_gd;
				generate_gdscript(dep, p_db, dep_stats, dep_repaired, dep_gd);
				r_stats.missing_imports = r_stats.missing_imports || !FileAccess::exists(p_db->resource_path(dep));
			}
		}
		if (!DirAccess::exists(gd_path.get_base_dir())) {
			DirAccess::make_dir_recursive_absolute(gd_path.get_base_dir());
		}
		gd = _repair_until_compiles(gd, gd_path, r_repaired);
		if (FileAccess::exists(gd_path)) {
			DirAccess::remove_absolute(gd_path); // Written for the check.
		}
		r_stats.translated = MAX(0, r_stats.translated - r_repaired);
		Error err = _write_generated(gd_path, gd, kept);
		if (err != OK) {
			ERR_PRINT("Could not write '" + gd_path + "'.");
		}
		r_gd_path = gd_path;
	}
	in_progress.erase(p_source_file);
}
