/**************************************************************************/
/*  cocos_generate.h                                                      */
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

#include "scene/resources/animation.h"

// Files made from single Cocos sources while a project is converted.
namespace CocosGenerate {

// Translates a .ts to its .gd (imported .ts files first), checks that it
// compiles and writes it to p_db->resource_path(source). A generated file is
// only rewritten while it is unchanged; once edited, it is left alone.
void generate_gdscript(const String &p_source_file, const Ref<CocosAssetDB> &p_db, CocosScript::Stats &r_stats, int &r_repaired, String &r_gd_path);

// A Cocos .anim clip as a resource of its own, for scripts and for components
// that refer to it. Scenes get their own copy, made for their real nodes; this
// one has to guess whether it is 2D or 3D. Null if it isn't a Cocos clip.
Ref<Animation> standalone_clip(const String &p_source_file, const Ref<CocosAssetDB> &p_db, PackedStringArray &r_warnings);

} // namespace CocosGenerate
