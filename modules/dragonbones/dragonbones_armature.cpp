/**************************************************************************/
/*  dragonbones_armature.cpp                                              */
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

#include "dragonbones_armature.h"

#include "dragonbones_adapter.h"

#include "core/config/engine.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "servers/rendering/rendering_server.h"

using namespace dragonBones;

static BlzArmatureProxy *_proxy(Armature *p_armature) {
	return p_armature ? static_cast<BlzArmatureProxy *>(static_cast<BlzNode *>(p_armature->getDisplay())) : nullptr;
}

static std::string _std(const String &p_string) {
	return std::string(p_string.utf8().get_data());
}

void DragonBonesArmature::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_resource", "resource"), &DragonBonesArmature::set_resource);
	ClassDB::bind_method(D_METHOD("get_resource"), &DragonBonesArmature::get_resource);
	ClassDB::bind_method(D_METHOD("set_armature_name", "name"), &DragonBonesArmature::set_armature_name);
	ClassDB::bind_method(D_METHOD("get_armature_name"), &DragonBonesArmature::get_armature_name);
	ClassDB::bind_method(D_METHOD("set_animation", "name"), &DragonBonesArmature::set_animation);
	ClassDB::bind_method(D_METHOD("get_animation"), &DragonBonesArmature::get_animation);
	ClassDB::bind_method(D_METHOD("set_skin_name", "name"), &DragonBonesArmature::set_skin_name);
	ClassDB::bind_method(D_METHOD("get_skin_name"), &DragonBonesArmature::get_skin_name);
	ClassDB::bind_method(D_METHOD("set_playing", "playing"), &DragonBonesArmature::set_playing);
	ClassDB::bind_method(D_METHOD("is_playing"), &DragonBonesArmature::is_playing);
	ClassDB::bind_method(D_METHOD("set_play_times", "times"), &DragonBonesArmature::set_play_times);
	ClassDB::bind_method(D_METHOD("get_play_times"), &DragonBonesArmature::get_play_times);
	ClassDB::bind_method(D_METHOD("set_time_scale", "scale"), &DragonBonesArmature::set_time_scale);
	ClassDB::bind_method(D_METHOD("get_time_scale"), &DragonBonesArmature::get_time_scale);
	ClassDB::bind_method(D_METHOD("set_flip_x", "flip"), &DragonBonesArmature::set_flip_x);
	ClassDB::bind_method(D_METHOD("get_flip_x"), &DragonBonesArmature::get_flip_x);
	ClassDB::bind_method(D_METHOD("set_flip_y", "flip"), &DragonBonesArmature::set_flip_y);
	ClassDB::bind_method(D_METHOD("get_flip_y"), &DragonBonesArmature::get_flip_y);
	ClassDB::bind_method(D_METHOD("set_debug_bones", "enabled"), &DragonBonesArmature::set_debug_bones);
	ClassDB::bind_method(D_METHOD("get_debug_bones"), &DragonBonesArmature::get_debug_bones);
	ClassDB::bind_method(D_METHOD("set_process_callback", "callback"), &DragonBonesArmature::set_process_callback);
	ClassDB::bind_method(D_METHOD("get_process_callback"), &DragonBonesArmature::get_process_callback);

	ClassDB::bind_method(D_METHOD("play", "name", "play_times"), &DragonBonesArmature::play, DEFVAL(String()), DEFVAL(-1));
	ClassDB::bind_method(D_METHOD("fade_in", "name", "fade_in_time", "play_times", "layer", "group", "fade_out_mode"), &DragonBonesArmature::fade_in, DEFVAL(0.3), DEFVAL(-1), DEFVAL(0), DEFVAL(String()), DEFVAL(3));
	ClassDB::bind_method(D_METHOD("stop", "name"), &DragonBonesArmature::stop, DEFVAL(String()));
	ClassDB::bind_method(D_METHOD("advance", "delta"), &DragonBonesArmature::advance);
	ClassDB::bind_method(D_METHOD("get_armature"), &DragonBonesArmature::get_armature);
	ClassDB::bind_method(D_METHOD("get_armature_names"), &DragonBonesArmature::get_armature_names);
	ClassDB::bind_method(D_METHOD("get_animation_names", "armature"), &DragonBonesArmature::get_animation_names, DEFVAL(String()));
	ClassDB::bind_method(D_METHOD("has_animation", "name"), &DragonBonesArmature::has_animation);
	ClassDB::bind_method(D_METHOD("get_current_animation"), &DragonBonesArmature::get_current_animation);
	ClassDB::bind_method(D_METHOD("build_armature", "armature_name"), &DragonBonesArmature::build_armature);
	ClassDB::bind_method(D_METHOD("get_armature_key"), &DragonBonesArmature::get_armature_key);
	ClassDB::bind_method(D_METHOD("get_slot", "name"), &DragonBonesArmature::get_slot);
	ClassDB::bind_method(D_METHOD("get_bone", "name"), &DragonBonesArmature::get_bone);
	ClassDB::bind_method(D_METHOD("set_slot_display_index", "slot", "index"), &DragonBonesArmature::set_slot_display_index);
	ClassDB::bind_method(D_METHOD("get_bone_transform", "bone"), &DragonBonesArmature::get_bone_transform);
	ClassDB::bind_method(D_METHOD("get_bounds"), &DragonBonesArmature::get_bounds);
	ClassDB::bind_method(D_METHOD("add_event_listener", "type", "listener", "target"), &DragonBonesArmature::add_event_listener, DEFVAL(Variant()));
	ClassDB::bind_method(D_METHOD("remove_event_listener", "type", "listener", "target"), &DragonBonesArmature::remove_event_listener, DEFVAL(Callable()), DEFVAL(Variant()));
	ClassDB::bind_method(D_METHOD("has_event_listener", "type"), &DragonBonesArmature::has_event_listener);

	// The API of the Cocos Creator ArmatureDisplay component, for ported code.
	ClassDB::bind_method(D_METHOD("playAnimation", "name", "play_times"), &DragonBonesArmature::play, DEFVAL(String()), DEFVAL(-1));
	ClassDB::bind_method(D_METHOD("armature"), &DragonBonesArmature::get_armature);
	ClassDB::bind_method(D_METHOD("addEventListener", "type", "listener", "target"), &DragonBonesArmature::add_event_listener, DEFVAL(Variant()));
	ClassDB::bind_method(D_METHOD("removeEventListener", "type", "listener", "target"), &DragonBonesArmature::remove_event_listener, DEFVAL(Callable()), DEFVAL(Variant()));
	ClassDB::bind_method(D_METHOD("hasEventListener", "type"), &DragonBonesArmature::has_event_listener);
	ClassDB::bind_method(D_METHOD("buildArmature", "armature_name"), &DragonBonesArmature::build_armature);
	ClassDB::bind_method(D_METHOD("getArmatureKey"), &DragonBonesArmature::get_armature_key);
	ClassDB::bind_method(D_METHOD("getArmatureNames"), &DragonBonesArmature::get_armature_names);
	ClassDB::bind_method(D_METHOD("getAnimationNames", "armature"), &DragonBonesArmature::get_animation_names, DEFVAL(String()));
	ClassDB::bind_method(D_METHOD("setAnimationCacheMode", "mode"), &DragonBonesArmature::set_animation_cache_mode);

	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "resource", PROPERTY_HINT_RESOURCE_TYPE, "DragonBonesResource"), "set_resource", "get_resource");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "armature_name", PROPERTY_HINT_ENUM_SUGGESTION), "set_armature_name", "get_armature_name");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "animation", PROPERTY_HINT_ENUM_SUGGESTION), "set_animation", "get_animation");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "skin_name"), "set_skin_name", "get_skin_name");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "playing"), "set_playing", "is_playing");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "play_times", PROPERTY_HINT_RANGE, "-1,100,1,or_greater"), "set_play_times", "get_play_times");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "time_scale", PROPERTY_HINT_RANGE, "-4,4,0.01,or_less,or_greater"), "set_time_scale", "get_time_scale");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "flip_x"), "set_flip_x", "get_flip_x");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "flip_y"), "set_flip_y", "get_flip_y");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "debug_bones"), "set_debug_bones", "get_debug_bones");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "process_callback", PROPERTY_HINT_ENUM, "Physics,Idle,Manual"), "set_process_callback", "get_process_callback");

	// Cocos Creator property names, not stored.
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "armatureName", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "set_armature_name", "get_armature_name");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "animationName", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "set_animation", "get_animation");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "playTimes", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "set_play_times", "get_play_times");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "timeScale", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "set_time_scale", "get_time_scale");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "debugBones", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "set_debug_bones", "get_debug_bones");

	const PropertyInfo event_arg(Variant::OBJECT, "event", PROPERTY_HINT_RESOURCE_TYPE, "DragonBonesEvent");
	ADD_SIGNAL(MethodInfo("animation_started", event_arg));
	ADD_SIGNAL(MethodInfo("animation_looped", event_arg));
	ADD_SIGNAL(MethodInfo("animation_finished", event_arg));
	ADD_SIGNAL(MethodInfo("fade_in_started", event_arg));
	ADD_SIGNAL(MethodInfo("fade_in_finished", event_arg));
	ADD_SIGNAL(MethodInfo("fade_out_started", event_arg));
	ADD_SIGNAL(MethodInfo("fade_out_finished", event_arg));
	ADD_SIGNAL(MethodInfo("frame_event", event_arg));
	ADD_SIGNAL(MethodInfo("sound_event", event_arg));

	BIND_ENUM_CONSTANT(PROCESS_PHYSICS);
	BIND_ENUM_CONSTANT(PROCESS_IDLE);
	BIND_ENUM_CONSTANT(PROCESS_MANUAL);
}

void DragonBonesArmature::_validate_property(PropertyInfo &p_property) const {
	if (resource.is_null()) {
		return;
	}
	if (p_property.name == "armature_name") {
		p_property.hint_string = String(",").join(resource->get_armature_names());
	} else if (p_property.name == "animation") {
		p_property.hint_string = String(",").join(resource->get_animation_names(armature_name));
	}
}

// Properties

void DragonBonesArmature::set_resource(const Ref<DragonBonesResource> &p_resource) {
	if (resource == p_resource) {
		return;
	}
	if (resource.is_valid()) {
		resource->disconnect_changed(callable_mp(this, &DragonBonesArmature::_resource_changed));
	}
	_free_armature();
	resource = p_resource;
	if (resource.is_valid()) {
		resource->connect_changed(callable_mp(this, &DragonBonesArmature::_resource_changed));
	}
	_queue_rebuild();
	notify_property_list_changed();
}

void DragonBonesArmature::_resource_changed() {
	// The resource drops its parsed data when edited: let go of it first.
	_free_armature();
	_queue_rebuild();
	notify_property_list_changed();
}

void DragonBonesArmature::set_armature_name(const String &p_name) {
	if (armature_name == p_name) {
		return;
	}
	armature_name = p_name;
	_free_armature();
	_queue_rebuild();
	notify_property_list_changed();
}

void DragonBonesArmature::set_animation(const String &p_name) {
	animation = p_name;
	if (armature && !dirty) {
		_apply_animation();
	}
}

void DragonBonesArmature::set_skin_name(const String &p_name) {
	if (skin_name == p_name) {
		return;
	}
	skin_name = p_name;
	_free_armature();
	_queue_rebuild();
}

void DragonBonesArmature::set_playing(bool p_playing) {
	playing = p_playing;
	_update_process();
}

bool DragonBonesArmature::is_playing() const {
	return playing;
}

void DragonBonesArmature::set_play_times(int p_times) {
	play_times = p_times;
}

void DragonBonesArmature::set_time_scale(float p_scale) {
	ERR_FAIL_COND(!Math::is_finite(p_scale));
	time_scale = p_scale;
	if (armature) {
		armature->getAnimation()->timeScale = time_scale;
	}
}

void DragonBonesArmature::set_flip_x(bool p_flip) {
	flip_x = p_flip;
	if (armature) {
		armature->setFlipX(flip_x);
		_pose_changed();
	}
}

void DragonBonesArmature::set_flip_y(bool p_flip) {
	flip_y = p_flip;
	if (armature) {
		armature->setFlipY(flip_y);
		_pose_changed();
	}
}

void DragonBonesArmature::set_debug_bones(bool p_debug) {
	debug_bones = p_debug;
	_draw_debug();
}

void DragonBonesArmature::set_process_callback(ProcessCallback p_callback) {
	process_callback = p_callback;
	_update_process();
}

// Lifecycle

void DragonBonesArmature::_queue_rebuild() {
	if (dirty && armature == nullptr) {
		return;
	}
	dirty = true;
	if (is_inside_tree()) {
		callable_mp(this, &DragonBonesArmature::_build_if_dirty).call_deferred();
	}
}

void DragonBonesArmature::_build_if_dirty() {
	if (dirty) {
		_build();
	}
}

dragonBones::Armature *DragonBonesArmature::get_runtime_armature() {
	if (dirty) {
		_build();
	}
	return armature;
}

void DragonBonesArmature::_build() {
	dirty = false;
	_free_armature();
	BlzFactory *factory = BlzFactory::get_singleton();
	if (resource.is_null() || !factory || !resource->ensure_loaded()) {
		_update_process();
		_draw_debug();
		return;
	}
	const std::string data_name = resource->get_data_name_std();
	const String name = armature_name.is_empty() ? resource->get_default_armature() : armature_name;
	if (factory->getArmatureData(_std(name), data_name)) {
		armature = factory->buildArmature(_std(name), data_name, _std(skin_name), data_name);
	}
	if (!armature) {
		ERR_PRINT(vformat("DragonBones: no armature named '%s' in '%s'.", name, resource->get_skeleton_file()));
		_update_process();
		return;
	}
	BlzArmatureProxy *proxy = _proxy(armature);
	proxy->node_id = get_instance_id();
	proxy->set_parent(get_canvas_item());
	// Below the children of the node, whose draw indices start at 0.
	proxy->set_draw_index(-1);
	proxy->texture_filter = RSE::CanvasItemTextureFilter(get_texture_filter_in_tree());
	proxy->texture_repeat = RSE::CanvasItemTextureRepeat(get_texture_repeat_in_tree());
	proxy->interpolated = is_physics_interpolated();
	proxy->apply_canvas_settings();

	clock = new WorldClock();
	armature->setClock(clock);
	armature->setFlipX(flip_x);
	armature->setFlipY(flip_y);
	armature->getAnimation()->timeScale = time_scale;
	_apply_animation();
	armature->advanceTime(0);
	factory->queue_flush();

	_update_process();
	_draw_debug();
	update_configuration_warnings();
}

void DragonBonesArmature::_apply_animation() {
	if (!armature) {
		return;
	}
	Animation *anim = armature->getAnimation();
	if (!animation.is_empty() && anim->hasAnimation(_std(animation))) {
		anim->play(_std(animation), play_times);
	} else if (animation.is_empty()) {
		anim->stop("");
	}
	_pose_changed();
}

void DragonBonesArmature::_pose_changed() {
	armature->advanceTime(0);
	BlzFactory::get_singleton()->queue_flush(); // It may have sent events.
	if (debug_bones) {
		_draw_debug();
	}
}

void DragonBonesArmature::_free_armature() {
	if (!armature) {
		return;
	}
	BlzArmatureProxy *proxy = _proxy(armature);
	proxy->node_id = ObjectID();
	proxy->set_parent(RID());
	armature->setClock(nullptr);
	proxy->dispose_armature();
	armature = nullptr;
	delete clock;
	clock = nullptr;
	_draw_debug();
}

void DragonBonesArmature::_update_process() {
	const bool run = armature != nullptr && playing && process_callback != PROCESS_MANUAL;
	set_process_internal(run && process_callback == PROCESS_IDLE);
	set_physics_process_internal(run && process_callback == PROCESS_PHYSICS);
}

void DragonBonesArmature::advance(float p_delta) {
	ERR_FAIL_COND_MSG(!Math::is_finite(p_delta), "DragonBones: the time must be a finite number.");
	get_runtime_armature();
	if (!armature || !clock) {
		return;
	}
	clock->advanceTime(p_delta);
	if (BlzFactory *factory = BlzFactory::get_singleton()) {
		factory->queue_flush();
	}
	if (debug_bones) {
		_draw_debug();
	}
}

void DragonBonesArmature::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_ENTER_TREE: {
			get_runtime_armature();
		} break;
		case NOTIFICATION_INTERNAL_PROCESS: {
			advance(get_process_delta_time());
		} break;
		case NOTIFICATION_INTERNAL_PHYSICS_PROCESS: {
			advance(get_physics_process_delta_time());
		} break;
	}
}

void DragonBonesArmature::_draw_debug() {
	RenderingServer *rs = RS::get_singleton();
	if (!debug_bones || !armature) {
		if (debug_canvas_item.is_valid()) {
			rs->canvas_item_clear(debug_canvas_item);
		}
		return;
	}
	if (!debug_canvas_item.is_valid()) {
		debug_canvas_item = rs->canvas_item_create();
		rs->canvas_item_set_parent(debug_canvas_item, get_canvas_item());
		rs->canvas_item_set_draw_index(debug_canvas_item, 1 << 20);
	}
	rs->canvas_item_clear(debug_canvas_item);
	for (Bone *bone : armature->getBones()) {
		const Matrix &m = bone->globalTransformMatrix;
		const float length = bone->getBoneData()->length;
		const Vector2 from(m.tx, m.ty);
		Vector2 dir(m.a, m.b);
		if (dir.length_squared() > 0) {
			dir = dir.normalized();
		}
		const Vector2 to = from + dir * MAX(length, 4.0f);
		rs->canvas_item_add_line(debug_canvas_item, from, to, Color(0.0, 1.0, 1.0, 0.8), 2.0);
		rs->canvas_item_add_circle(debug_canvas_item, from, 3.0, Color(1.0, 0.6, 0.0, 0.9));
	}
}

// The slots draw on canvas items of their own, which don't inherit these.

void DragonBonesArmature::_update_self_texture_filter(RSE::CanvasItemTextureFilter p_texture_filter) {
	Node2D::_update_self_texture_filter(p_texture_filter);
	if (BlzArmatureProxy *proxy = _proxy(armature)) {
		proxy->texture_filter = p_texture_filter;
		proxy->apply_canvas_settings();
	}
}

void DragonBonesArmature::_update_self_texture_repeat(RSE::CanvasItemTextureRepeat p_texture_repeat) {
	Node2D::_update_self_texture_repeat(p_texture_repeat);
	if (BlzArmatureProxy *proxy = _proxy(armature)) {
		proxy->texture_repeat = p_texture_repeat;
		proxy->apply_canvas_settings();
	}
}

void DragonBonesArmature::_physics_interpolated_changed() {
	Node2D::_physics_interpolated_changed();
	if (BlzArmatureProxy *proxy = _proxy(armature)) {
		proxy->interpolated = is_physics_interpolated();
		proxy->apply_canvas_settings();
	}
}

// Animation control

Ref<DragonBonesAnimationStateRef> DragonBonesArmature::play(const String &p_name, int p_play_times) {
	if (!get_runtime_armature()) {
		return Ref<DragonBonesAnimationStateRef>();
	}
	AnimationState *state = dragonbones_play(armature->getAnimation(), p_name.is_empty() ? animation : p_name, p_play_times);
	if (!state) {
		return Ref<DragonBonesAnimationStateRef>();
	}
	if (!p_name.is_empty()) {
		animation = p_name;
	}
	play_times = p_play_times;
	_pose_changed();
	Ref<DragonBonesAnimationStateRef> ref;
	ref.instantiate();
	ref->setup(get_armature(), state);
	return ref;
}

Ref<DragonBonesAnimationStateRef> DragonBonesArmature::fade_in(const String &p_name, float p_fade_in_time, int p_play_times, int p_layer, const String &p_group, int p_fade_out_mode) {
	Ref<DragonBonesArmatureRef> arm = get_armature();
	if (arm.is_null()) {
		return Ref<DragonBonesAnimationStateRef>();
	}
	Ref<DragonBonesAnimationStateRef> state = arm->get_animation()->fade_in(p_name, p_fade_in_time, p_play_times, p_layer, p_group, p_fade_out_mode);
	if (state.is_valid()) {
		animation = p_name;
	}
	return state;
}

void DragonBonesArmature::stop(const String &p_name) {
	if (get_runtime_armature()) {
		armature->getAnimation()->stop(_std(p_name));
	}
}

Ref<DragonBonesArmatureRef> DragonBonesArmature::get_armature() {
	if (!get_runtime_armature()) {
		return Ref<DragonBonesArmatureRef>();
	}
	return Ref<DragonBonesArmatureRef>(_proxy(armature)->get_ref());
}

PackedStringArray DragonBonesArmature::get_armature_names() const {
	return resource.is_valid() ? resource->get_armature_names() : PackedStringArray();
}

PackedStringArray DragonBonesArmature::get_animation_names(const String &p_armature) const {
	if (resource.is_null()) {
		return PackedStringArray();
	}
	return resource->get_animation_names(p_armature.is_empty() ? armature_name : p_armature);
}

bool DragonBonesArmature::has_animation(const String &p_name) const {
	return get_animation_names().has(p_name);
}

String DragonBonesArmature::get_current_animation() const {
	if (!armature) {
		return String();
	}
	return String::utf8(armature->getAnimation()->getLastAnimationName().c_str());
}

DragonBonesArmature *DragonBonesArmature::build_armature(const String &p_armature_name) const {
	// The caller owns the new node, so only make one that can show something.
	ERR_FAIL_COND_V_MSG(resource.is_null(), nullptr, "DragonBones: build_armature() needs a resource.");
	ERR_FAIL_COND_V_MSG(!resource->get_armature_names().has(p_armature_name), nullptr, vformat("DragonBones: the resource has no armature named '%s'.", p_armature_name));
	DragonBonesArmature *node = memnew(DragonBonesArmature);
	node->set_resource(resource);
	node->set_armature_name(p_armature_name);
	node->set_time_scale(time_scale);
	node->set_process_callback(process_callback);
	return node;
}

String DragonBonesArmature::get_armature_key() const {
	return resource.is_valid() ? resource->get_data_name() : String();
}

Ref<DragonBonesSlotRef> DragonBonesArmature::get_slot(const String &p_name) {
	Ref<DragonBonesArmatureRef> arm = get_armature();
	return arm.is_valid() ? arm->get_slot(p_name) : Ref<DragonBonesSlotRef>();
}

Ref<DragonBonesBoneRef> DragonBonesArmature::get_bone(const String &p_name) {
	Ref<DragonBonesArmatureRef> arm = get_armature();
	return arm.is_valid() ? arm->get_bone(p_name) : Ref<DragonBonesBoneRef>();
}

void DragonBonesArmature::set_slot_display_index(const String &p_slot, int p_index) {
	if (get_runtime_armature()) {
		if (Slot *slot = armature->getSlot(_std(p_slot))) {
			slot->setDisplayIndex(p_index);
			_pose_changed();
		}
	}
}

Transform2D DragonBonesArmature::get_bone_transform(const String &p_bone) {
	if (get_runtime_armature()) {
		if (Bone *bone = armature->getBone(_std(p_bone))) {
			const Matrix &m = bone->globalTransformMatrix;
			return Transform2D(m.a, m.b, m.c, m.d, m.tx, m.ty);
		}
	}
	return Transform2D();
}

// Events

void DragonBonesArmature::add_event_listener(const String &p_type, const Callable &p_listener, const Variant &p_target) {
	ERR_FAIL_COND(!p_listener.is_valid());
	LocalVector<Callable> &list = listeners[p_type];
	if (list.find(p_listener) < 0) {
		list.push_back(p_listener);
	}
}

void DragonBonesArmature::remove_event_listener(const String &p_type, const Callable &p_listener, const Variant &p_target) {
	LocalVector<Callable> *list = listeners.getptr(p_type);
	if (!list) {
		return;
	}
	if (p_listener.is_null()) {
		list->clear();
	} else {
		list->erase(p_listener);
	}
}

bool DragonBonesArmature::has_event_listener(const String &p_type) {
	const LocalVector<Callable> *list = listeners.getptr(p_type);
	return list && !list->is_empty();
}

void DragonBonesArmature::_dispatch_event(const String &p_type, const Ref<DragonBonesEvent> &p_event) {
	if (const LocalVector<Callable> *list = listeners.getptr(p_type)) {
		const ObjectID id = get_instance_id();
		dragonbones_call_listeners(*list, p_event);
		if (!ObjectDB::get_instance(id)) {
			return; // Freed by a listener.
		}
	}
	static const char *map[][2] = {
		{ "start", "animation_started" },
		{ "loopComplete", "animation_looped" },
		{ "complete", "animation_finished" },
		{ "fadeIn", "fade_in_started" },
		{ "fadeInComplete", "fade_in_finished" },
		{ "fadeOut", "fade_out_started" },
		{ "fadeOutComplete", "fade_out_finished" },
		{ "frameEvent", "frame_event" },
		{ "soundEvent", "sound_event" },
	};
	for (const auto &entry : map) {
		if (p_type == entry[0]) {
			emit_signal(entry[1], p_event);
			return;
		}
	}
}

// Bounds

static void _grow_bounds(Armature *p_armature, const Transform2D &p_xform, Rect2 &r_rect, bool &r_first) {
	for (Slot *slot : p_armature->getSlots()) {
		BlzSlot *bs = static_cast<BlzSlot *>(slot);
		BlzNode *node = bs->get_render_display();
		if (!node || !node->visible || !slot->getVisible()) {
			continue;
		}
		const Transform2D xf = p_xform * node->xform;
		if (node->is_armature) {
			if (slot->getChildArmature()) {
				_grow_bounds(slot->getChildArmature(), xf, r_rect, r_first);
			}
			continue;
		}
		const BlzDisplay *display = static_cast<BlzDisplay *>(node);
		for (const Vector2 &p : display->points) {
			const Vector2 q = xf.xform(p);
			if (r_first) {
				r_rect = Rect2(q, Vector2());
				r_first = false;
			} else {
				r_rect.expand_to(q);
			}
		}
	}
}

Rect2 DragonBonesArmature::get_bounds() {
	Rect2 rect;
	bool first = true;
	if (get_runtime_armature()) {
		_grow_bounds(armature, Transform2D(), rect, first);
	}
	return rect;
}

#ifdef DEBUG_ENABLED
Rect2 DragonBonesArmature::_edit_get_rect() const {
	Rect2 rect;
	bool first = true;
	if (armature) {
		_grow_bounds(armature, Transform2D(), rect, first);
	}
	return first ? Rect2(-16, -16, 32, 32) : rect;
}

bool DragonBonesArmature::_edit_use_rect() const {
	return armature != nullptr;
}
#endif

DragonBonesArmature::DragonBonesArmature() {
}

DragonBonesArmature::~DragonBonesArmature() {
	_free_armature();
	if (debug_canvas_item.is_valid()) {
		RS::get_singleton()->free_rid(debug_canvas_item);
	}
}
