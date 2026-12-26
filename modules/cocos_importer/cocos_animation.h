/**************************************************************************/
/*  cocos_animation.h                                                     */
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

#include "core/templates/local_vector.h"
#include "core/variant/array.h"
#include "scene/resources/animation.h"

class Texture2D;

// Answers "what does this Cocos animation path point at in Blazium?".
//
// Cocos clips address nodes by hierarchy path ("icon", "a/b", "/" for the
// animated node itself) and properties by Cocos names. Whether "position" is a
// flipped 2D vector or a 3D one, and which child holds the sprite texture, only
// the imported scene knows, so the scene importer supplies a resolver backed by
// the real nodes. Standalone .anim files use a best-guess resolver.
class CocosAnimationResolver {
public:
	struct Target {
		bool found = false;
		bool is_2d = true;
		NodePath node; // The Cocos node, relative to the AnimationPlayer's root.
		NodePath visual; // Node with the sprite's texture/self_modulate (may be node).
		NodePath label; // Label child, if any.
		LocalVector<NodePath> controls; // Controls laid out from the content size.
		Vector2 anchor = Vector2(0.5, 0.5);
		bool control = false; // The node itself is a Control (top-left positioned).
		Vector2 position_offset; // Added to the Y-flipped Cocos position.
		Vector2 size; // Content size at import.
		Vector2 position; // Control: its top-left at import, in the parent.
		// What the node has at import, as Cocos stores it: tracks may leave out axes.
		Vector3 rest_position;
		Vector3 rest_euler;
		Vector3 rest_scale = Vector3(1, 1, 1);
	};

	virtual Target resolve(const String &p_cocos_path) = 0;
	virtual Ref<Texture2D> load_sprite_frame(const Variant &p_ref) = 0;
	virtual ~CocosAnimationResolver() {}
};

namespace CocosAnimation {

// Converts a parsed Cocos AnimationClip (the JSON array of a 3.x .anim, or the
// single object of a 2.x .anim) to a Blazium Animation. Unsupported tracks are
// skipped and described in r_warnings.
Ref<Animation> convert(const Array &p_objects, CocosAnimationResolver *p_resolver, PackedStringArray &r_warnings);

// Cocos' euler angles (degrees), which turn around Y, then Z, then X.
Quaternion euler_to_quaternion(const Vector3 &p_degrees);

// Parses an .anim file. Returns an empty array if it is not a Cocos clip.
Array load_clip_json(const String &p_path);

// True if the clip looks 2D (UI components, 2.x format) when nothing else says.
bool guess_is_2d(const Array &p_objects);

} // namespace CocosAnimation
