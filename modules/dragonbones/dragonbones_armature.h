/**************************************************************************/
/*  dragonbones_armature.h                                                */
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

#include "dragonbones_refs.h"
#include "dragonbones_resource.h"

#include "core/templates/hash_map.h"
#include "scene/2d/node_2d.h"

namespace dragonBones {
class Armature;
class WorldClock;
class BlzArmatureProxy;
} // namespace dragonBones

// Plays one armature of a DragonBones export.
class DragonBonesArmature : public Node2D {
	GDCLASS(DragonBonesArmature, Node2D);

public:
	enum ProcessCallback {
		PROCESS_PHYSICS,
		PROCESS_IDLE,
		PROCESS_MANUAL,
	};

private:
	Ref<DragonBonesResource> resource;
	String armature_name;
	String animation;
	String skin_name;
	bool playing = true;
	int play_times = -1;
	float time_scale = 1.0;
	bool flip_x = false;
	bool flip_y = false;
	bool debug_bones = false;
	ProcessCallback process_callback = PROCESS_IDLE;

	dragonBones::Armature *armature = nullptr;
	dragonBones::WorldClock *clock = nullptr;
	bool dirty = true;
	RID debug_canvas_item;
	HashMap<String, LocalVector<Callable>> listeners;

	void _resource_changed();
	void _queue_rebuild();
	void _build_if_dirty();
	void _build();
	void _free_armature();
	void _update_process();
	void _draw_debug();
	void _apply_animation();
	void _pose_changed();

protected:
	void _notification(int p_what);
	void _physics_interpolated_changed() override;
	void _update_self_texture_filter(RSE::CanvasItemTextureFilter p_texture_filter) override;
	void _update_self_texture_repeat(RSE::CanvasItemTextureRepeat p_texture_repeat) override;
	void _validate_property(PropertyInfo &p_property) const;
	static void _bind_methods();

public:
	void set_resource(const Ref<DragonBonesResource> &p_resource);
	Ref<DragonBonesResource> get_resource() const { return resource; }
	void set_armature_name(const String &p_name);
	String get_armature_name() const { return armature_name; }
	void set_animation(const String &p_name);
	String get_animation() const { return animation; }
	void set_skin_name(const String &p_name);
	String get_skin_name() const { return skin_name; }
	void set_playing(bool p_playing);
	bool is_playing() const;
	void set_play_times(int p_times);
	int get_play_times() const { return play_times; }
	void set_time_scale(float p_scale);
	float get_time_scale() const { return time_scale; }
	void set_flip_x(bool p_flip);
	bool get_flip_x() const { return flip_x; }
	void set_flip_y(bool p_flip);
	bool get_flip_y() const { return flip_y; }
	void set_debug_bones(bool p_debug);
	bool get_debug_bones() const { return debug_bones; }
	void set_process_callback(ProcessCallback p_callback);
	ProcessCallback get_process_callback() const { return process_callback; }

	// Returns the runtime armature, building it if needed.
	dragonBones::Armature *get_runtime_armature();

	Ref<DragonBonesAnimationStateRef> play(const String &p_name = String(), int p_play_times = -1);
	Ref<DragonBonesAnimationStateRef> fade_in(const String &p_name, float p_fade_in_time = 0.3, int p_play_times = -1, int p_layer = 0, const String &p_group = String(), int p_fade_out_mode = 3);
	void stop(const String &p_name = String());
	void advance(float p_delta);
	Ref<DragonBonesArmatureRef> get_armature();
	PackedStringArray get_armature_names() const;
	PackedStringArray get_animation_names(const String &p_armature = String()) const;
	bool has_animation(const String &p_name) const;
	String get_current_animation() const;
	DragonBonesArmature *build_armature(const String &p_armature_name) const;
	String get_armature_key() const;
	Ref<DragonBonesSlotRef> get_slot(const String &p_name);
	Ref<DragonBonesBoneRef> get_bone(const String &p_name);
	void set_slot_display_index(const String &p_slot, int p_index);
	Transform2D get_bone_transform(const String &p_bone);

	void add_event_listener(const String &p_type, const Callable &p_listener, const Variant &p_target = Variant());
	void remove_event_listener(const String &p_type, const Callable &p_listener = Callable(), const Variant &p_target = Variant());
	bool has_event_listener(const String &p_type);
	void set_animation_cache_mode(int p_mode) {}

	void _dispatch_event(const String &p_type, const Ref<DragonBonesEvent> &p_event);

#ifdef DEBUG_ENABLED
	Rect2 _edit_get_rect() const override;
	bool _edit_use_rect() const override;
#endif
	Rect2 get_bounds();

	DragonBonesArmature();
	~DragonBonesArmature();
};

VARIANT_ENUM_CAST(DragonBonesArmature::ProcessCallback);
