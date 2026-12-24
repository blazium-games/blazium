/**************************************************************************/
/*  dragonbones_refs.h                                                    */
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

// Script handles onto live DragonBones runtime objects. They mirror the
// DragonBones runtime API (armature.animation.fadeIn(...), slot.displayIndex,
// bone.offset.x, ...) in snake_case, with the original camelCase names bound
// as aliases so code ported from other DragonBones runtimes keeps working.
//
// A handle never owns the object it points at. Every access checks that the
// object still belongs to a live armature, so a handle kept past the end of
// an animation state or armature reads as empty instead of crashing.

#include "core/object/ref_counted.h"
#include "core/templates/local_vector.h"
#include "core/variant/callable.h"
#include "scene/main/node.h"

namespace dragonBones {
class Armature;
class Animation;
class AnimationState;
class Slot;
class Bone;
class TransformObject;
class EventObject;
class BlzArmatureProxy;
} // namespace dragonBones

class DragonBonesAnimationRef;
class DragonBonesAnimationStateRef;
class DragonBonesEvent;

// Calls event listeners with the event. Listeners ported from other runtimes
// may declare more parameters than the event; those get nulls.
void dragonbones_call_listeners(const LocalVector<Callable> &p_listeners, const Ref<DragonBonesEvent> &p_event);
// Plays an animation (the last or default one if p_name is empty); null, with an
// error, if there is none of that name.
dragonBones::AnimationState *dragonbones_play(dragonBones::Animation *p_animation, const String &p_name, int p_play_times);
class DragonBonesSlotRef;
class DragonBonesBoneRef;

class DragonBonesArmatureRef : public RefCounted {
	GDCLASS(DragonBonesArmatureRef, RefCounted);
	friend class dragonBones::BlzArmatureProxy;
	friend class DragonBonesArmature;

	dragonBones::Armature *armature = nullptr;

protected:
	static void _bind_methods();

public:
	static Ref<DragonBonesArmatureRef> from(dragonBones::Armature *p_armature);

	dragonBones::Armature *get_armature() const { return armature; }
	dragonBones::BlzArmatureProxy *get_proxy() const;
	bool is_valid() const { return armature != nullptr; }

	String get_name() const;
	Ref<DragonBonesAnimationRef> get_animation();
	Ref<DragonBonesSlotRef> get_slot(const String &p_name);
	Ref<DragonBonesBoneRef> get_bone(const String &p_name);
	Array get_slots();
	Array get_bones();
	Ref<DragonBonesSlotRef> get_parent();
	Ref<DragonBonesSlotRef> contains_point(float p_x, float p_y);
	void invalidate_update(const String &p_bone_name = String(), bool p_update_slot = false);
	void set_flip_x(bool p_flip);
	bool get_flip_x() const;
	void set_flip_y(bool p_flip);
	bool get_flip_y() const;
	Node *get_display() const;
	void advance_time(float p_time);
	void dispose_armature();

	void add_event_listener(const String &p_type, const Callable &p_listener, const Variant &p_target = Variant());
	void remove_event_listener(const String &p_type, const Callable &p_listener = Callable(), const Variant &p_target = Variant());
	bool has_event_listener(const String &p_type) const;

	~DragonBonesArmatureRef();
};

class DragonBonesAnimationRef : public RefCounted {
	GDCLASS(DragonBonesAnimationRef, RefCounted);

	Ref<DragonBonesArmatureRef> owner;

	dragonBones::Animation *_resolve() const;
	dragonBones::Animation *_resolve_for(const String &p_name) const;
	Ref<DragonBonesAnimationStateRef> _state(dragonBones::AnimationState *p_state) const;

protected:
	static void _bind_methods();

public:
	void setup(const Ref<DragonBonesArmatureRef> &p_owner) { owner = p_owner; }

	Ref<DragonBonesAnimationStateRef> play(const String &p_name = String(), int p_play_times = -1);
	Ref<DragonBonesAnimationStateRef> fade_in(const String &p_name, float p_fade_in_time = -1, int p_play_times = -1, int p_layer = 0, const String &p_group = String(), int p_fade_out_mode = 3);
	Ref<DragonBonesAnimationStateRef> goto_and_play_by_time(const String &p_name, float p_time = 0, int p_play_times = -1);
	Ref<DragonBonesAnimationStateRef> goto_and_play_by_frame(const String &p_name, int p_frame = 0, int p_play_times = -1);
	Ref<DragonBonesAnimationStateRef> goto_and_play_by_progress(const String &p_name, float p_progress = 0, int p_play_times = -1);
	Ref<DragonBonesAnimationStateRef> goto_and_stop_by_time(const String &p_name, float p_time = 0);
	Ref<DragonBonesAnimationStateRef> goto_and_stop_by_frame(const String &p_name, int p_frame = 0);
	Ref<DragonBonesAnimationStateRef> goto_and_stop_by_progress(const String &p_name, float p_progress = 0);
	Ref<DragonBonesAnimationStateRef> get_state(const String &p_name) const;
	Ref<DragonBonesAnimationStateRef> get_last_animation_state() const;
	void stop(const String &p_name = String());
	void reset();
	bool has_animation(const String &p_name) const;
	bool is_playing() const;
	bool is_completed() const;
	String get_last_animation_name() const;
	PackedStringArray get_animation_names() const;
	void set_time_scale(float p_scale);
	float get_time_scale() const;
};

class DragonBonesAnimationStateRef : public RefCounted {
	GDCLASS(DragonBonesAnimationStateRef, RefCounted);

	Ref<DragonBonesArmatureRef> owner;
	dragonBones::AnimationState *state = nullptr;
	// States are pooled: this tells the state from a later one at its address.
	unsigned generation = 0;
	// The last events of a state are sent after it ended: theirs stays readable
	// until the state is recycled.
	bool of_event = false;

	dragonBones::AnimationState *_resolve() const;

protected:
	static void _bind_methods();

public:
	void setup(const Ref<DragonBonesArmatureRef> &p_owner, dragonBones::AnimationState *p_state, bool p_of_event = false);
	bool is_valid() const { return _resolve() != nullptr; }

	String get_name() const;
	String get_group() const;
	int get_layer() const;
	void set_time_scale(float p_value);
	float get_time_scale() const;
	void set_weight(float p_value);
	float get_weight() const;
	void set_reset_to_pose(bool p_value);
	bool get_reset_to_pose() const;
	void set_auto_fade_out_time(float p_value);
	float get_auto_fade_out_time() const;
	float get_fade_total_time() const;
	void set_current_time(float p_value);
	float get_current_time() const;
	float get_total_time() const;
	void set_play_times(int p_value);
	int get_play_times() const;
	int get_current_play_times() const;
	void set_additive_blending(bool p_value);
	bool get_additive_blending() const;
	void set_display_control(bool p_value);
	bool get_display_control() const;
	void set_action_enabled(bool p_value);
	bool get_action_enabled() const;
	bool is_playing() const;
	bool is_completed() const;
	bool is_fade_in() const;
	bool is_fade_out() const;
	bool is_fade_complete() const;

	void play();
	void stop();
	void fade_out(float p_time, bool p_pause_playhead = true);
	void add_bone_mask(const String &p_bone, bool p_recursive = true);
	void remove_bone_mask(const String &p_bone, bool p_recursive = true);
	void remove_all_bone_mask();
	bool contains_bone_mask(const String &p_bone) const;
};

// A view of a Transform of a bone or slot (offset, global, origin).
class DragonBonesTransformRef : public RefCounted {
	GDCLASS(DragonBonesTransformRef, RefCounted);

public:
	enum Kind {
		OFFSET,
		GLOBAL,
		ORIGIN,
		ANIMATION_POSE,
	};

private:
	Ref<DragonBonesArmatureRef> owner;
	dragonBones::TransformObject *object = nullptr;
	bool is_bone = true;
	Kind kind = OFFSET;

	void *_transform() const;
	void _changed() const;

protected:
	static void _bind_methods();

public:
	void setup(const Ref<DragonBonesArmatureRef> &p_owner, dragonBones::TransformObject *p_object, bool p_is_bone, Kind p_kind);

	void set_x(float p_value);
	float get_x() const;
	void set_y(float p_value);
	float get_y() const;
	void set_rotation(float p_value);
	float get_rotation() const;
	void set_skew(float p_value);
	float get_skew() const;
	void set_scale_x(float p_value);
	float get_scale_x() const;
	void set_scale_y(float p_value);
	float get_scale_y() const;
};

class DragonBonesBoneRef : public RefCounted {
	GDCLASS(DragonBonesBoneRef, RefCounted);

	Ref<DragonBonesArmatureRef> owner;
	dragonBones::Bone *bone = nullptr;

protected:
	static void _bind_methods();

public:
	void setup(const Ref<DragonBonesArmatureRef> &p_owner, dragonBones::Bone *p_bone) {
		owner = p_owner;
		bone = p_bone;
	}
	dragonBones::Bone *get_bone() const;

	String get_name() const;
	Ref<DragonBonesBoneRef> get_parent() const;
	void set_visible(bool p_visible);
	bool is_visible() const;
	Ref<DragonBonesTransformRef> get_offset() const;
	Ref<DragonBonesTransformRef> get_global() const;
	Ref<DragonBonesTransformRef> get_origin() const;
	Ref<DragonBonesTransformRef> get_animation_pose() const;
	Transform2D get_global_transform() const;
	float get_length() const;
	bool contains(const Ref<DragonBonesBoneRef> &p_bone) const;
	void invalidate_update();
};

class DragonBonesSlotRef : public RefCounted {
	GDCLASS(DragonBonesSlotRef, RefCounted);

	Ref<DragonBonesArmatureRef> owner;
	dragonBones::Slot *slot = nullptr;

protected:
	static void _bind_methods();

public:
	void setup(const Ref<DragonBonesArmatureRef> &p_owner, dragonBones::Slot *p_slot) {
		owner = p_owner;
		slot = p_slot;
	}
	dragonBones::Slot *get_slot() const;

	String get_name() const;
	Ref<DragonBonesBoneRef> get_parent() const;
	void set_visible(bool p_visible);
	bool is_visible() const;
	void set_display_index(int p_index);
	int get_display_index() const;
	void set_child_armature(const Ref<DragonBonesArmatureRef> &p_armature);
	Ref<DragonBonesArmatureRef> get_child_armature() const;
	Ref<DragonBonesTransformRef> get_offset() const;
	Ref<DragonBonesTransformRef> get_global() const;
	Ref<DragonBonesTransformRef> get_origin() const;
	Transform2D get_global_transform() const;
	bool contains_point(float p_x, float p_y);
	void invalidate_update();
};

// The object handed to event listeners and carried by the node's signals.
class DragonBonesEvent : public RefCounted {
	GDCLASS(DragonBonesEvent, RefCounted);

protected:
	static void _bind_methods();

public:
	String type;
	String name;
	float time = 0;
	Ref<DragonBonesArmatureRef> armature;
	Ref<DragonBonesBoneRef> bone;
	Ref<DragonBonesSlotRef> slot;
	Ref<DragonBonesAnimationStateRef> animation_state;
	int int_data = 0;
	float float_data = 0;
	String string_data;

	static Ref<DragonBonesEvent> from(dragonBones::EventObject *p_event);

	String get_event_type() const { return type; }
	String get_name() const { return name; }
	float get_time() const { return time; }
	Ref<DragonBonesArmatureRef> get_armature() const { return armature; }
	Ref<DragonBonesBoneRef> get_bone() const { return bone; }
	Ref<DragonBonesSlotRef> get_slot() const { return slot; }
	Ref<DragonBonesAnimationStateRef> get_animation_state() const { return animation_state; }
	int get_int_data() const { return int_data; }
	float get_float_data() const { return float_data; }
	String get_string_data() const { return string_data; }
};

// Data of a skin, resolved by name when used.
class DragonBonesSkinRef : public RefCounted {
	GDCLASS(DragonBonesSkinRef, RefCounted);

protected:
	static void _bind_methods();

public:
	String dragon_bones_name;
	String armature_name;
	String skin_name;

	String get_name() const { return skin_name; }
};

class DragonBonesArmatureDataRef : public RefCounted {
	GDCLASS(DragonBonesArmatureDataRef, RefCounted);

protected:
	static void _bind_methods();

public:
	String dragon_bones_name;
	String armature_name;

	String get_name() const { return armature_name; }
	PackedStringArray get_animation_names() const;
	Ref<DragonBonesSkinRef> get_default_skin() const;
	Ref<DragonBonesSkinRef> get_skin(const String &p_name) const;
};

// The process-wide factory holding every parsed DragonBones data set.
// Registered as the DragonBonesFactory singleton.
class DragonBonesFactory : public Object {
	GDCLASS(DragonBonesFactory, Object);

	static DragonBonesFactory *singleton;

protected:
	static void _bind_methods();

public:
	static DragonBonesFactory *get_singleton() { return singleton; }

	// Returned as Object: in C#, a singleton's class name is a static class.
	Object *get_instance() { return this; }
	Ref<DragonBonesArmatureRef> build_armature(const String &p_armature_name, const String &p_dragon_bones_name = String(), const String &p_skin_name = String(), const String &p_atlas_name = String());
	Ref<DragonBonesArmatureDataRef> get_armature_data(const String &p_armature_name, const String &p_dragon_bones_name = String()) const;
	bool replace_slot_display(const String &p_dragon_bones_name, const String &p_armature_name, const String &p_slot_name, const String &p_display_name, const Ref<DragonBonesSlotRef> &p_slot, int p_display_index = -1);
	bool replace_skin(const Ref<DragonBonesArmatureRef> &p_armature, const Ref<DragonBonesSkinRef> &p_skin, bool p_is_override = false, const PackedStringArray &p_exclude = PackedStringArray());
	bool replace_animation(const Ref<DragonBonesArmatureRef> &p_armature, const Ref<DragonBonesArmatureDataRef> &p_data, bool p_is_replace_all = true);
	PackedStringArray get_dragon_bones_data_names() const;

	DragonBonesFactory();
	~DragonBonesFactory();
};
