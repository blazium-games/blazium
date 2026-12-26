/**************************************************************************/
/*  cocos_script.h                                                        */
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

#include "core/string/ustring.h"
#include "core/templates/hash_map.h"
#include "core/templates/vector.h"

// Best-effort TypeScript (Cocos Creator component) to GDScript translation.
//
// The output always compiles: a statement is translated only when every part
// of it is understood (known identifiers, supported syntax, known Cocos API);
// anything else is kept as a "# TODO(cocos):" comment holding the original
// line. Cocos API calls go through a small runtime helper (cc.gd) that converts
// between Cocos' Y-up coordinates and Blazium's.
namespace CocosScript {

struct Stats {
	int statements = 0;
	int translated = 0;
	bool missing_imports = false; // Checked before a file that it imports existed (an import cycle).
	bool unreadable = false; // The file's braces don't match.
	Vector<String> dependencies; // Other .ts files this one imports (res:// paths).
};

struct PropertyHint {
	String godot_type; // "float", "Node", "PackedScene", ... or empty.
};

// p_property_hints: per exported property, a type inferred from the values
// scenes actually store (used when the TypeScript type is missing/unknown).
// When converting a project, sources are read from a staging folder and the
// generated scripts live elsewhere: preloads of imported scripts use this.
void set_output_mapping(const String &p_source_root, const String &p_output_root);

String translate(const String &p_source, const String &p_source_path, const HashMap<String, PropertyHint> &p_property_hints, Stats &r_stats, String &r_class_name);

// Runtime helper used by the generated scripts.
String helper_source();

// Path the helper is written to.
const char *helper_path();

// The node script the importer adds to scenes that use render textures.
const char *event_binder_path(); // For EditBox event handlers.
String event_binder_source();
const char *render_texture_binder_path();
String render_texture_binder_source();

// Name a TypeScript member gets in GDScript (renamed if it clashes with a
// Node/Control/Node2D/Node3D member or a GDScript keyword).
String gd_member_name(const String &p_name);

} // namespace CocosScript
