/**************************************************************************/
/*  dragonbones_refs.cpp                                                  */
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

#include "dragonbones_refs.h"

#include "dragonbones_adapter.h"

#include "core/object/class_db.h"

using namespace dragonBones;

// Binds a method under its snake_case name and its DragonBones camelCase name.
#define BIND2(m_snake, m_camel, ...) \
	ClassDB::bind_method(D_METHOD m_snake, __VA_ARGS__); \
	ClassDB::bind_method(D_METHOD m_camel, __VA_ARGS__)

// A property under both names; the camelCase one is not stored.
#define PROP2(m_type, m_snake, m_camel, m_set, m_get) \
	ADD_PROPERTY(PropertyInfo(m_type, m_snake), m_set, m_get); \
	ADD_PROPERTY(PropertyInfo(m_type, m_camel, PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), m_set, m_get)

#define PROP2_OBJ(m_class, m_snake, m_camel, m_set, m_get) \
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, m_snake, PROPERTY_HINT_RESOURCE_TYPE, m_class, PROPERTY_USAGE_NONE), m_set, m_get); \
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, m_camel, PROPERTY_HINT_RESOURCE_TYPE, m_class, PROPERTY_USAGE_NONE), m_set, m_get)

static std::string _std(const String &p_string) {
	return std::string(p_string.utf8().get_data());
}

static String _str(const std::string &p_string) {
	return String::utf8(p_string.c_str());
}

void dragonbones_call_listeners(const LocalVector<Callable> &p_listeners, const Ref<DragonBonesEvent> &p_event) {
	Vector<Callable> copy;
	for (const Callable &c : p_listeners) {
		copy.push_back(c);
	}
	for (const Callable &c : copy) {
		if (!c.is_valid()) {
			continue;
		}
		// Listeners get the event; more arguments that they require are null.
		int argc = 1;
		LocalVector<Variant> args;
		args.push_back(p_event);
		LocalVector<const Variant *> argptrs;
		argptrs.push_back(&args[0]);
		Variant ret;
		Callable::CallError ce;
		c.callp(argptrs.ptr(), argc, ret, ce);
		// One by one: the number expected isn't exact for callables with binds.
		while (ce.error == Callable::CallError::CALL_ERROR_TOO_FEW_ARGUMENTS && argc < 16) {
			argc++;
			args.resize(argc);
			argptrs.resize(argc);
			for (int i = 0; i < argc; i++) {
				argptrs[i] = &args[i];
			}
			c.callp(argptrs.ptr(), argc, ret, ce);
		}
		if (ce.error != Callable::CallError::CALL_OK) {
			ERR_PRINT(vformat("DragonBones: error calling event listener %s: %s.", c, Variant::get_callable_error_text(c, argptrs.ptr(), argc, ce)));
		}
	}
}

// Armature

Ref<DragonBonesArmatureRef> DragonBonesArmatureRef::from(Armature *p_armature) {
	if (!p_armature) {
		return Ref<DragonBonesArmatureRef>();
	}
	BlzArmatureProxy *proxy = static_cast<BlzArmatureProxy *>(static_cast<BlzNode *>(p_armature->getDisplay()));
	return proxy->disposed ? Ref<DragonBonesArmatureRef>() : proxy->get_ref();
}

BlzArmatureProxy *DragonBonesArmatureRef::get_proxy() const {
	return armature ? static_cast<BlzArmatureProxy *>(static_cast<BlzNode *>(armature->getDisplay())) : nullptr;
}

String DragonBonesArmatureRef::get_name() const {
	return armature ? _str(armature->getName()) : String();
}

Ref<DragonBonesAnimationRef> DragonBonesArmatureRef::get_animation() {
	Ref<DragonBonesAnimationRef> ref;
	if (armature) {
		ref.instantiate();
		ref->setup(this);
	}
	return ref;
}

Ref<DragonBonesSlotRef> DragonBonesArmatureRef::get_slot(const String &p_name) {
	Ref<DragonBonesSlotRef> ref;
	if (armature) {
		if (Slot *slot = armature->getSlot(_std(p_name))) {
			ref.instantiate();
			ref->setup(this, slot);
		}
	}
	return ref;
}

Ref<DragonBonesBoneRef> DragonBonesArmatureRef::get_bone(const String &p_name) {
	Ref<DragonBonesBoneRef> ref;
	if (armature) {
		if (Bone *bone = armature->getBone(_std(p_name))) {
			ref.instantiate();
			ref->setup(this, bone);
		}
	}
	return ref;
}

Array DragonBonesArmatureRef::get_slots() {
	Array result;
	if (armature) {
		for (Slot *slot : armature->getSlots()) {
			Ref<DragonBonesSlotRef> ref;
			ref.instantiate();
			ref->setup(this, slot);
			result.push_back(ref);
		}
	}
	return result;
}

Array DragonBonesArmatureRef::get_bones() {
	Array result;
	if (armature) {
		for (Bone *bone : armature->getBones()) {
			Ref<DragonBonesBoneRef> ref;
			ref.instantiate();
			ref->setup(this, bone);
			result.push_back(ref);
		}
	}
	return result;
}

Ref<DragonBonesSlotRef> DragonBonesArmatureRef::get_parent() {
	Ref<DragonBonesSlotRef> ref;
	Slot *slot = armature ? get_proxy()->holder : nullptr;
	if (slot) {
		Ref<DragonBonesArmatureRef> owner = from(slot->getArmature());
		if (owner.is_valid()) {
			ref.instantiate();
			ref->setup(owner, slot);
		}
	}
	return ref;
}

Ref<DragonBonesSlotRef> DragonBonesArmatureRef::contains_point(float p_x, float p_y) {
	Ref<DragonBonesSlotRef> ref;
	if (armature) {
		if (Slot *slot = armature->containsPoint(p_x, p_y)) {
			ref.instantiate();
			ref->setup(this, slot);
		}
	}
	return ref;
}

void DragonBonesArmatureRef::invalidate_update(const String &p_bone_name, bool p_update_slot) {
	if (armature) {
		armature->invalidUpdate(_std(p_bone_name), p_update_slot);
	}
}

void DragonBonesArmatureRef::set_flip_x(bool p_flip) {
	if (armature) {
		armature->setFlipX(p_flip);
	}
}

bool DragonBonesArmatureRef::get_flip_x() const {
	return armature && armature->getFlipX();
}

void DragonBonesArmatureRef::set_flip_y(bool p_flip) {
	if (armature) {
		armature->setFlipY(p_flip);
	}
}

bool DragonBonesArmatureRef::get_flip_y() const {
	return armature && armature->getFlipY();
}

Node *DragonBonesArmatureRef::get_display() const {
	BlzArmatureProxy *proxy = get_proxy();
	return proxy ? Object::cast_to<Node>(ObjectDB::get_instance(proxy->node_id)) : nullptr;
}

void DragonBonesArmatureRef::advance_time(float p_time) {
	ERR_FAIL_COND_MSG(!Math::is_finite(p_time), "DragonBones: the time must be a finite number.");
	if (armature) {
		armature->advanceTime(p_time);
		BlzFactory::get_singleton()->queue_flush();
	}
}

void DragonBonesArmatureRef::dispose_armature() {
	BlzArmatureProxy *proxy = get_proxy();
	if (proxy && !proxy->holder && !get_display()) {
		proxy->dispose_armature(); // Also empties this handle.
	}
}

void DragonBonesArmatureRef::add_event_listener(const String &p_type, const Callable &p_listener, const Variant &p_target) {
	ERR_FAIL_COND(!p_listener.is_valid());
	if (Node *node = get_display()) {
		node->call("add_event_listener", p_type, p_listener);
		return;
	}
	if (BlzArmatureProxy *proxy = get_proxy()) {
		LocalVector<Callable> &list = proxy->script_listeners[p_type];
		if (list.find(p_listener) < 0) {
			list.push_back(p_listener);
		}
	}
}

void DragonBonesArmatureRef::remove_event_listener(const String &p_type, const Callable &p_listener, const Variant &p_target) {
	if (Node *node = get_display()) {
		node->call("remove_event_listener", p_type, p_listener);
		return;
	}
	if (BlzArmatureProxy *proxy = get_proxy()) {
		if (LocalVector<Callable> *list = proxy->script_listeners.getptr(p_type)) {
			if (p_listener.is_null()) {
				list->clear();
			} else {
				list->erase(p_listener);
			}
		}
	}
}

bool DragonBonesArmatureRef::has_event_listener(const String &p_type) const {
	if (Node *node = get_display()) {
		return node->call("has_event_listener", p_type);
	}
	if (BlzArmatureProxy *proxy = get_proxy()) {
		const LocalVector<Callable> *list = proxy->script_listeners.getptr(p_type);
		return list && !list->is_empty();
	}
	return false;
}

DragonBonesArmatureRef::~DragonBonesArmatureRef() {
	// An armature built from a script that never got a slot or a node goes
	// with its last handle.
	if (armature) {
		BlzArmatureProxy *proxy = get_proxy();
		if (proxy) {
			proxy->ref_id = ObjectID();
			if (proxy->orphan && !proxy->holder && proxy->node_id.is_null()) {
				proxy->dispose_armature();
			}
		}
	}
}

void DragonBonesArmatureRef::_bind_methods() {
	ClassDB::bind_method(D_METHOD("is_valid"), &DragonBonesArmatureRef::is_valid);
	ClassDB::bind_method(D_METHOD("get_name"), &DragonBonesArmatureRef::get_name);
	BIND2(("get_animation"), ("getAnimation"), &DragonBonesArmatureRef::get_animation);
	BIND2(("get_slot", "name"), ("getSlot", "name"), &DragonBonesArmatureRef::get_slot);
	BIND2(("get_bone", "name"), ("getBone", "name"), &DragonBonesArmatureRef::get_bone);
	BIND2(("get_slots"), ("getSlots"), &DragonBonesArmatureRef::get_slots);
	BIND2(("get_bones"), ("getBones"), &DragonBonesArmatureRef::get_bones);
	ClassDB::bind_method(D_METHOD("get_parent"), &DragonBonesArmatureRef::get_parent);
	BIND2(("contains_point", "x", "y"), ("containsPoint", "x", "y"), &DragonBonesArmatureRef::contains_point);
	BIND2(("invalidate_update", "bone_name", "update_slot"), ("invalidUpdate", "bone_name", "update_slot"), &DragonBonesArmatureRef::invalidate_update, DEFVAL(String()), DEFVAL(false));
	ClassDB::bind_method(D_METHOD("set_flip_x", "flip"), &DragonBonesArmatureRef::set_flip_x);
	ClassDB::bind_method(D_METHOD("get_flip_x"), &DragonBonesArmatureRef::get_flip_x);
	ClassDB::bind_method(D_METHOD("set_flip_y", "flip"), &DragonBonesArmatureRef::set_flip_y);
	ClassDB::bind_method(D_METHOD("get_flip_y"), &DragonBonesArmatureRef::get_flip_y);
	ClassDB::bind_method(D_METHOD("get_display"), &DragonBonesArmatureRef::get_display);
	BIND2(("advance_time", "time"), ("advanceTime", "time"), &DragonBonesArmatureRef::advance_time);
	ClassDB::bind_method(D_METHOD("dispose_armature"), &DragonBonesArmatureRef::dispose_armature);
	BIND2(("add_event_listener", "type", "listener", "target"), ("addEventListener", "type", "listener", "target"), &DragonBonesArmatureRef::add_event_listener, DEFVAL(Variant()));
	BIND2(("remove_event_listener", "type", "listener", "target"), ("removeEventListener", "type", "listener", "target"), &DragonBonesArmatureRef::remove_event_listener, DEFVAL(Callable()), DEFVAL(Variant()));
	BIND2(("has_event_listener", "type"), ("hasEventListener", "type"), &DragonBonesArmatureRef::has_event_listener);

	ADD_PROPERTY(PropertyInfo(Variant::STRING, "name", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "", "get_name");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "animation", PROPERTY_HINT_RESOURCE_TYPE, "DragonBonesAnimationRef", PROPERTY_USAGE_NONE), "", "get_animation");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "parent", PROPERTY_HINT_RESOURCE_TYPE, "DragonBonesSlotRef", PROPERTY_USAGE_NONE), "", "get_parent");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "display", PROPERTY_HINT_RESOURCE_TYPE, "Node", PROPERTY_USAGE_NONE), "", "get_display");
	PROP2(Variant::BOOL, "flip_x", "flipX", "set_flip_x", "get_flip_x");
	PROP2(Variant::BOOL, "flip_y", "flipY", "set_flip_y", "get_flip_y");
}

// Animation

Animation *DragonBonesAnimationRef::_resolve() const {
	return owner.is_valid() && owner->get_armature() ? owner->get_armature()->getAnimation() : nullptr;
}

Ref<DragonBonesAnimationStateRef> DragonBonesAnimationRef::_state(AnimationState *p_state) const {
	Ref<DragonBonesAnimationStateRef> ref;
	if (p_state) {
		ref.instantiate();
		ref->setup(owner, p_state);
	}
	return ref;
}

AnimationState *dragonbones_play(Animation *p_animation, const String &p_name, int p_play_times) {
	std::string name = _std(p_name);
	if (name.empty()) {
		// The last animation may be gone after replace_animation().
		AnimationState *last = p_animation->getLastAnimationState();
		if (last && !p_animation->hasAnimation(last->getName())) {
			for (const std::string &n : p_animation->getAnimationNames()) {
				if (p_animation->hasAnimation(n)) {
					name = n;
					break;
				}
			}
			if (name.empty()) {
				return nullptr;
			}
		}
	} else {
		ERR_FAIL_COND_V_MSG(!p_animation->hasAnimation(name), nullptr, vformat("DragonBones: no animation named '%s'.", p_name));
	}
	AnimationState *state = p_animation->play(name, p_play_times);
	BlzFactory::get_singleton()->queue_flush();
	return state;
}

// The animation to play p_name on, or null (with an error) if it has no such
// animation. The runtime doesn't report that.
Animation *DragonBonesAnimationRef::_resolve_for(const String &p_name) const {
	Animation *a = _resolve();
	ERR_FAIL_COND_V_MSG(a && !a->hasAnimation(_std(p_name)), nullptr, vformat("DragonBones: no animation named '%s'.", p_name));
	return a;
}

Ref<DragonBonesAnimationStateRef> DragonBonesAnimationRef::play(const String &p_name, int p_play_times) {
	Animation *a = _resolve();
	return a ? _state(dragonbones_play(a, p_name, p_play_times)) : Ref<DragonBonesAnimationStateRef>();
}

Ref<DragonBonesAnimationStateRef> DragonBonesAnimationRef::fade_in(const String &p_name, float p_fade_in_time, int p_play_times, int p_layer, const String &p_group, int p_fade_out_mode) {
	Animation *a = _resolve_for(p_name);
	return a ? _state(a->fadeIn(_std(p_name), p_fade_in_time, p_play_times, p_layer, _std(p_group), (AnimationFadeOutMode)CLAMP(p_fade_out_mode, 0, 5))) : Ref<DragonBonesAnimationStateRef>();
}

Ref<DragonBonesAnimationStateRef> DragonBonesAnimationRef::goto_and_play_by_time(const String &p_name, float p_time, int p_play_times) {
	Animation *a = _resolve_for(p_name);
	return a ? _state(a->gotoAndPlayByTime(_std(p_name), p_time, p_play_times)) : Ref<DragonBonesAnimationStateRef>();
}

Ref<DragonBonesAnimationStateRef> DragonBonesAnimationRef::goto_and_play_by_frame(const String &p_name, int p_frame, int p_play_times) {
	Animation *a = _resolve_for(p_name);
	return a ? _state(a->gotoAndPlayByFrame(_std(p_name), MAX(0, p_frame), p_play_times)) : Ref<DragonBonesAnimationStateRef>();
}

Ref<DragonBonesAnimationStateRef> DragonBonesAnimationRef::goto_and_play_by_progress(const String &p_name, float p_progress, int p_play_times) {
	Animation *a = _resolve_for(p_name);
	return a ? _state(a->gotoAndPlayByProgress(_std(p_name), p_progress, p_play_times)) : Ref<DragonBonesAnimationStateRef>();
}

Ref<DragonBonesAnimationStateRef> DragonBonesAnimationRef::goto_and_stop_by_time(const String &p_name, float p_time) {
	Animation *a = _resolve_for(p_name);
	return a ? _state(a->gotoAndStopByTime(_std(p_name), p_time)) : Ref<DragonBonesAnimationStateRef>();
}

Ref<DragonBonesAnimationStateRef> DragonBonesAnimationRef::goto_and_stop_by_frame(const String &p_name, int p_frame) {
	Animation *a = _resolve_for(p_name);
	return a ? _state(a->gotoAndStopByFrame(_std(p_name), MAX(0, p_frame))) : Ref<DragonBonesAnimationStateRef>();
}

Ref<DragonBonesAnimationStateRef> DragonBonesAnimationRef::goto_and_stop_by_progress(const String &p_name, float p_progress) {
	Animation *a = _resolve_for(p_name);
	return a ? _state(a->gotoAndStopByProgress(_std(p_name), p_progress)) : Ref<DragonBonesAnimationStateRef>();
}

Ref<DragonBonesAnimationStateRef> DragonBonesAnimationRef::get_state(const String &p_name) const {
	Animation *a = _resolve();
	return a ? _state(a->getState(_std(p_name))) : Ref<DragonBonesAnimationStateRef>();
}

Ref<DragonBonesAnimationStateRef> DragonBonesAnimationRef::get_last_animation_state() const {
	Animation *a = _resolve();
	return a ? _state(a->getLastAnimationState()) : Ref<DragonBonesAnimationStateRef>();
}

void DragonBonesAnimationRef::stop(const String &p_name) {
	if (Animation *a = _resolve()) {
		a->stop(_std(p_name));
	}
}

void DragonBonesAnimationRef::reset() {
	if (Animation *a = _resolve()) {
		a->reset();
	}
}

bool DragonBonesAnimationRef::has_animation(const String &p_name) const {
	Animation *a = _resolve();
	return a && a->hasAnimation(_std(p_name));
}

bool DragonBonesAnimationRef::is_playing() const {
	Animation *a = _resolve();
	return a && a->isPlaying();
}

bool DragonBonesAnimationRef::is_completed() const {
	Animation *a = _resolve();
	return a && a->isCompleted();
}

String DragonBonesAnimationRef::get_last_animation_name() const {
	Animation *a = _resolve();
	return a ? _str(a->getLastAnimationName()) : String();
}

PackedStringArray DragonBonesAnimationRef::get_animation_names() const {
	PackedStringArray names;
	if (Animation *a = _resolve()) {
		for (const std::string &n : a->getAnimationNames()) {
			names.push_back(_str(n));
		}
	}
	return names;
}

void DragonBonesAnimationRef::set_time_scale(float p_scale) {
	ERR_FAIL_COND(!Math::is_finite(p_scale));
	if (Animation *a = _resolve()) {
		a->timeScale = p_scale;
	}
}

float DragonBonesAnimationRef::get_time_scale() const {
	Animation *a = _resolve();
	return a ? a->timeScale : 1.0f;
}

void DragonBonesAnimationRef::_bind_methods() {
	ClassDB::bind_method(D_METHOD("play", "name", "play_times"), &DragonBonesAnimationRef::play, DEFVAL(String()), DEFVAL(-1));
	BIND2(("fade_in", "name", "fade_in_time", "play_times", "layer", "group", "fade_out_mode"), ("fadeIn", "name", "fade_in_time", "play_times", "layer", "group", "fade_out_mode"), &DragonBonesAnimationRef::fade_in, DEFVAL(-1), DEFVAL(-1), DEFVAL(0), DEFVAL(String()), DEFVAL(3));
	BIND2(("goto_and_play_by_time", "name", "time", "play_times"), ("gotoAndPlayByTime", "name", "time", "play_times"), &DragonBonesAnimationRef::goto_and_play_by_time, DEFVAL(0), DEFVAL(-1));
	BIND2(("goto_and_play_by_frame", "name", "frame", "play_times"), ("gotoAndPlayByFrame", "name", "frame", "play_times"), &DragonBonesAnimationRef::goto_and_play_by_frame, DEFVAL(0), DEFVAL(-1));
	BIND2(("goto_and_play_by_progress", "name", "progress", "play_times"), ("gotoAndPlayByProgress", "name", "progress", "play_times"), &DragonBonesAnimationRef::goto_and_play_by_progress, DEFVAL(0), DEFVAL(-1));
	BIND2(("goto_and_stop_by_time", "name", "time"), ("gotoAndStopByTime", "name", "time"), &DragonBonesAnimationRef::goto_and_stop_by_time, DEFVAL(0));
	BIND2(("goto_and_stop_by_frame", "name", "frame"), ("gotoAndStopByFrame", "name", "frame"), &DragonBonesAnimationRef::goto_and_stop_by_frame, DEFVAL(0));
	BIND2(("goto_and_stop_by_progress", "name", "progress"), ("gotoAndStopByProgress", "name", "progress"), &DragonBonesAnimationRef::goto_and_stop_by_progress, DEFVAL(0));
	BIND2(("get_state", "name"), ("getState", "name"), &DragonBonesAnimationRef::get_state);
	ClassDB::bind_method(D_METHOD("get_last_animation_state"), &DragonBonesAnimationRef::get_last_animation_state);
	ClassDB::bind_method(D_METHOD("stop", "name"), &DragonBonesAnimationRef::stop, DEFVAL(String()));
	ClassDB::bind_method(D_METHOD("reset"), &DragonBonesAnimationRef::reset);
	BIND2(("has_animation", "name"), ("hasAnimation", "name"), &DragonBonesAnimationRef::has_animation);
	BIND2(("is_playing"), ("isPlaying"), &DragonBonesAnimationRef::is_playing);
	BIND2(("is_completed"), ("isCompleted"), &DragonBonesAnimationRef::is_completed);
	ClassDB::bind_method(D_METHOD("get_last_animation_name"), &DragonBonesAnimationRef::get_last_animation_name);
	ClassDB::bind_method(D_METHOD("get_animation_names"), &DragonBonesAnimationRef::get_animation_names);
	ClassDB::bind_method(D_METHOD("set_time_scale", "scale"), &DragonBonesAnimationRef::set_time_scale);
	ClassDB::bind_method(D_METHOD("get_time_scale"), &DragonBonesAnimationRef::get_time_scale);

	PROP2(Variant::FLOAT, "time_scale", "timeScale", "set_time_scale", "get_time_scale");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "last_animation_name", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "", "get_last_animation_name");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "lastAnimationName", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "", "get_last_animation_name");
	ADD_PROPERTY(PropertyInfo(Variant::PACKED_STRING_ARRAY, "animation_names", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "", "get_animation_names");
	ADD_PROPERTY(PropertyInfo(Variant::PACKED_STRING_ARRAY, "animationNames", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "", "get_animation_names");
	PROP2_OBJ("DragonBonesAnimationStateRef", "last_animation_state", "lastAnimationState", "", "get_last_animation_state");
}

// Animation state

void DragonBonesAnimationStateRef::setup(const Ref<DragonBonesArmatureRef> &p_owner, AnimationState *p_state, bool p_of_event) {
	owner = p_owner;
	state = p_state;
	of_event = p_of_event;
	generation = p_state ? p_state->generation : 0;
}

AnimationState *DragonBonesAnimationStateRef::_resolve() const {
	if (!state || owner.is_null() || !owner->get_armature()) {
		return nullptr;
	}
	// States are never deleted, only recycled (see BlzFactory).
	if (state->generation != generation) {
		return nullptr;
	}
	if (of_event) {
		return state;
	}
	for (AnimationState *s : owner->get_armature()->getAnimation()->getStates()) {
		if (s == state) {
			return state;
		}
	}
	return nullptr;
}

#define STATE_GET(m_default, m_expr) \
	AnimationState *s = _resolve(); \
	return s ? (m_expr) : (m_default)
#define STATE_SET(m_stmt) \
	if (AnimationState *s = _resolve()) { \
		m_stmt; \
	}

String DragonBonesAnimationStateRef::get_name() const {
	STATE_GET(String(), _str(s->getName()));
}
String DragonBonesAnimationStateRef::get_group() const {
	STATE_GET(String(), _str(s->group));
}
int DragonBonesAnimationStateRef::get_layer() const {
	STATE_GET(0, (int)s->layer);
}
void DragonBonesAnimationStateRef::set_time_scale(float p_value) {
	ERR_FAIL_COND(!Math::is_finite(p_value));
	STATE_SET(s->timeScale = p_value);
}
float DragonBonesAnimationStateRef::get_time_scale() const {
	STATE_GET(1.0f, s->timeScale);
}
void DragonBonesAnimationStateRef::set_weight(float p_value) {
	ERR_FAIL_COND(!Math::is_finite(p_value));
	STATE_SET(s->weight = p_value);
}
float DragonBonesAnimationStateRef::get_weight() const {
	STATE_GET(0.0f, s->weight);
}
void DragonBonesAnimationStateRef::set_reset_to_pose(bool p_value) {
	STATE_SET(s->resetToPose = p_value);
}
bool DragonBonesAnimationStateRef::get_reset_to_pose() const {
	STATE_GET(false, s->resetToPose);
}
void DragonBonesAnimationStateRef::set_auto_fade_out_time(float p_value) {
	ERR_FAIL_COND(!Math::is_finite(p_value));
	STATE_SET(s->autoFadeOutTime = p_value);
}
float DragonBonesAnimationStateRef::get_auto_fade_out_time() const {
	STATE_GET(0.0f, s->autoFadeOutTime);
}
float DragonBonesAnimationStateRef::get_fade_total_time() const {
	STATE_GET(0.0f, s->fadeTotalTime);
}
void DragonBonesAnimationStateRef::set_current_time(float p_value) {
	ERR_FAIL_COND(!Math::is_finite(p_value));
	STATE_SET(s->setCurrentTime(p_value));
}
float DragonBonesAnimationStateRef::get_current_time() const {
	STATE_GET(0.0f, s->getCurrentTime());
}
float DragonBonesAnimationStateRef::get_total_time() const {
	STATE_GET(0.0f, s->getTotalTime());
}
void DragonBonesAnimationStateRef::set_play_times(int p_value) {
	STATE_SET(s->playTimes = (unsigned)MAX(0, p_value));
}
int DragonBonesAnimationStateRef::get_play_times() const {
	STATE_GET(0, (int)s->playTimes);
}
int DragonBonesAnimationStateRef::get_current_play_times() const {
	STATE_GET(0, (int)s->getCurrentPlayTimes());
}
void DragonBonesAnimationStateRef::set_additive_blending(bool p_value) {
	STATE_SET(s->additiveBlending = p_value);
}
bool DragonBonesAnimationStateRef::get_additive_blending() const {
	STATE_GET(false, s->additiveBlending);
}
void DragonBonesAnimationStateRef::set_display_control(bool p_value) {
	STATE_SET(s->displayControl = p_value);
}
bool DragonBonesAnimationStateRef::get_display_control() const {
	STATE_GET(false, s->displayControl);
}
void DragonBonesAnimationStateRef::set_action_enabled(bool p_value) {
	STATE_SET(s->actionEnabled = p_value);
}
bool DragonBonesAnimationStateRef::get_action_enabled() const {
	STATE_GET(false, s->actionEnabled);
}
bool DragonBonesAnimationStateRef::is_playing() const {
	STATE_GET(false, s->isPlaying());
}
bool DragonBonesAnimationStateRef::is_completed() const {
	STATE_GET(true, s->isCompleted());
}
bool DragonBonesAnimationStateRef::is_fade_in() const {
	STATE_GET(false, s->isFadeIn());
}
bool DragonBonesAnimationStateRef::is_fade_out() const {
	STATE_GET(false, s->isFadeOut());
}
bool DragonBonesAnimationStateRef::is_fade_complete() const {
	STATE_GET(true, s->isFadeComplete());
}
void DragonBonesAnimationStateRef::play() {
	STATE_SET(s->play());
}
void DragonBonesAnimationStateRef::stop() {
	STATE_SET(s->stop());
}
void DragonBonesAnimationStateRef::fade_out(float p_time, bool p_pause_playhead) {
	STATE_SET(s->fadeOut(p_time, p_pause_playhead));
}
void DragonBonesAnimationStateRef::add_bone_mask(const String &p_bone, bool p_recursive) {
	STATE_SET(s->addBoneMask(_std(p_bone), p_recursive));
}
void DragonBonesAnimationStateRef::remove_bone_mask(const String &p_bone, bool p_recursive) {
	STATE_SET(s->removeBoneMask(_std(p_bone), p_recursive));
}
void DragonBonesAnimationStateRef::remove_all_bone_mask() {
	STATE_SET(s->removeAllBoneMask());
}
bool DragonBonesAnimationStateRef::contains_bone_mask(const String &p_bone) const {
	STATE_GET(false, s->containsBoneMask(_std(p_bone)));
}

void DragonBonesAnimationStateRef::_bind_methods() {
	ClassDB::bind_method(D_METHOD("is_valid"), &DragonBonesAnimationStateRef::is_valid);
	ClassDB::bind_method(D_METHOD("get_name"), &DragonBonesAnimationStateRef::get_name);
	ClassDB::bind_method(D_METHOD("get_group"), &DragonBonesAnimationStateRef::get_group);
	ClassDB::bind_method(D_METHOD("get_layer"), &DragonBonesAnimationStateRef::get_layer);
	ClassDB::bind_method(D_METHOD("set_time_scale", "value"), &DragonBonesAnimationStateRef::set_time_scale);
	ClassDB::bind_method(D_METHOD("get_time_scale"), &DragonBonesAnimationStateRef::get_time_scale);
	ClassDB::bind_method(D_METHOD("set_weight", "value"), &DragonBonesAnimationStateRef::set_weight);
	ClassDB::bind_method(D_METHOD("get_weight"), &DragonBonesAnimationStateRef::get_weight);
	ClassDB::bind_method(D_METHOD("set_reset_to_pose", "value"), &DragonBonesAnimationStateRef::set_reset_to_pose);
	ClassDB::bind_method(D_METHOD("get_reset_to_pose"), &DragonBonesAnimationStateRef::get_reset_to_pose);
	ClassDB::bind_method(D_METHOD("set_auto_fade_out_time", "value"), &DragonBonesAnimationStateRef::set_auto_fade_out_time);
	ClassDB::bind_method(D_METHOD("get_auto_fade_out_time"), &DragonBonesAnimationStateRef::get_auto_fade_out_time);
	ClassDB::bind_method(D_METHOD("get_fade_total_time"), &DragonBonesAnimationStateRef::get_fade_total_time);
	ClassDB::bind_method(D_METHOD("set_current_time", "value"), &DragonBonesAnimationStateRef::set_current_time);
	ClassDB::bind_method(D_METHOD("get_current_time"), &DragonBonesAnimationStateRef::get_current_time);
	ClassDB::bind_method(D_METHOD("get_total_time"), &DragonBonesAnimationStateRef::get_total_time);
	ClassDB::bind_method(D_METHOD("set_play_times", "value"), &DragonBonesAnimationStateRef::set_play_times);
	ClassDB::bind_method(D_METHOD("get_play_times"), &DragonBonesAnimationStateRef::get_play_times);
	ClassDB::bind_method(D_METHOD("get_current_play_times"), &DragonBonesAnimationStateRef::get_current_play_times);
	ClassDB::bind_method(D_METHOD("set_additive_blending", "value"), &DragonBonesAnimationStateRef::set_additive_blending);
	ClassDB::bind_method(D_METHOD("get_additive_blending"), &DragonBonesAnimationStateRef::get_additive_blending);
	ClassDB::bind_method(D_METHOD("set_display_control", "value"), &DragonBonesAnimationStateRef::set_display_control);
	ClassDB::bind_method(D_METHOD("get_display_control"), &DragonBonesAnimationStateRef::get_display_control);
	ClassDB::bind_method(D_METHOD("set_action_enabled", "value"), &DragonBonesAnimationStateRef::set_action_enabled);
	ClassDB::bind_method(D_METHOD("get_action_enabled"), &DragonBonesAnimationStateRef::get_action_enabled);
	BIND2(("is_playing"), ("isPlaying"), &DragonBonesAnimationStateRef::is_playing);
	BIND2(("is_completed"), ("isCompleted"), &DragonBonesAnimationStateRef::is_completed);
	BIND2(("is_fade_in"), ("isFadeIn"), &DragonBonesAnimationStateRef::is_fade_in);
	BIND2(("is_fade_out"), ("isFadeOut"), &DragonBonesAnimationStateRef::is_fade_out);
	BIND2(("is_fade_complete"), ("isFadeComplete"), &DragonBonesAnimationStateRef::is_fade_complete);
	ClassDB::bind_method(D_METHOD("play"), &DragonBonesAnimationStateRef::play);
	ClassDB::bind_method(D_METHOD("stop"), &DragonBonesAnimationStateRef::stop);
	BIND2(("fade_out", "time", "pause_playhead"), ("fadeOut", "time", "pause_playhead"), &DragonBonesAnimationStateRef::fade_out, DEFVAL(true));
	BIND2(("add_bone_mask", "bone", "recursive"), ("addBoneMask", "bone", "recursive"), &DragonBonesAnimationStateRef::add_bone_mask, DEFVAL(true));
	BIND2(("remove_bone_mask", "bone", "recursive"), ("removeBoneMask", "bone", "recursive"), &DragonBonesAnimationStateRef::remove_bone_mask, DEFVAL(true));
	BIND2(("remove_all_bone_mask"), ("removeAllBoneMask"), &DragonBonesAnimationStateRef::remove_all_bone_mask);
	BIND2(("contains_bone_mask", "bone"), ("containsBoneMask", "bone"), &DragonBonesAnimationStateRef::contains_bone_mask);

	ADD_PROPERTY(PropertyInfo(Variant::STRING, "name", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "", "get_name");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "group", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "", "get_group");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "layer", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "", "get_layer");
	PROP2(Variant::FLOAT, "time_scale", "timeScale", "set_time_scale", "get_time_scale");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "weight", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "set_weight", "get_weight");
	PROP2(Variant::BOOL, "reset_to_pose", "resetToPose", "set_reset_to_pose", "get_reset_to_pose");
	PROP2(Variant::FLOAT, "auto_fade_out_time", "autoFadeOutTime", "set_auto_fade_out_time", "get_auto_fade_out_time");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "fade_total_time", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "", "get_fade_total_time");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "fadeTotalTime", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "", "get_fade_total_time");
	PROP2(Variant::FLOAT, "current_time", "currentTime", "set_current_time", "get_current_time");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "total_time", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "", "get_total_time");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "totalTime", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "", "get_total_time");
	PROP2(Variant::INT, "play_times", "playTimes", "set_play_times", "get_play_times");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "current_play_times", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "", "get_current_play_times");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "currentPlayTimes", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "", "get_current_play_times");
	PROP2(Variant::BOOL, "additive_blending", "additiveBlending", "set_additive_blending", "get_additive_blending");
	PROP2(Variant::BOOL, "display_control", "displayControl", "set_display_control", "get_display_control");
	PROP2(Variant::BOOL, "action_enabled", "actionEnabled", "set_action_enabled", "get_action_enabled");
}

// Transform

void DragonBonesTransformRef::setup(const Ref<DragonBonesArmatureRef> &p_owner, TransformObject *p_object, bool p_is_bone, Kind p_kind) {
	owner = p_owner;
	object = p_object;
	is_bone = p_is_bone;
	kind = p_kind;
}

void *DragonBonesTransformRef::_transform() const {
	if (!object || owner.is_null() || !owner->get_armature()) {
		return nullptr;
	}
	Armature *arm = owner->get_armature();
	bool found = false;
	if (is_bone) {
		for (Bone *b : arm->getBones()) {
			found = found || b == object;
		}
	} else {
		for (Slot *s : arm->getSlots()) {
			found = found || s == object;
		}
	}
	if (!found) {
		return nullptr;
	}
	switch (kind) {
		case OFFSET:
			return &object->offset;
		case GLOBAL:
			if (!is_bone) {
				static_cast<BlzSlot *>(object)->update_hidden_transform();
			}
			object->updateGlobalTransform();
			return &object->global;
		case ORIGIN:
			return const_cast<Transform *>(object->origin);
		case ANIMATION_POSE:
			return is_bone ? &static_cast<Bone *>(object)->animationPose : nullptr;
	}
	return nullptr;
}

void DragonBonesTransformRef::_changed() const {
	if (kind != OFFSET || !object) {
		return;
	}
	if (is_bone) {
		static_cast<Bone *>(object)->invalidUpdate();
	} else {
		static_cast<Slot *>(object)->invalidUpdate();
	}
}

#define XF_GET(m_field) \
	Transform *t = static_cast<Transform *>(_transform()); \
	return t ? t->m_field : 0.0f
#define XF_SET(m_field) \
	if (Transform *t = static_cast<Transform *>(_transform())) { \
		t->m_field = p_value; \
		_changed(); \
	}

void DragonBonesTransformRef::set_x(float p_value) {
	XF_SET(x);
}
float DragonBonesTransformRef::get_x() const {
	XF_GET(x);
}
void DragonBonesTransformRef::set_y(float p_value) {
	XF_SET(y);
}
float DragonBonesTransformRef::get_y() const {
	XF_GET(y);
}
void DragonBonesTransformRef::set_rotation(float p_value) {
	XF_SET(rotation);
}
float DragonBonesTransformRef::get_rotation() const {
	XF_GET(rotation);
}
void DragonBonesTransformRef::set_skew(float p_value) {
	XF_SET(skew);
}
float DragonBonesTransformRef::get_skew() const {
	XF_GET(skew);
}
void DragonBonesTransformRef::set_scale_x(float p_value) {
	XF_SET(scaleX);
}
float DragonBonesTransformRef::get_scale_x() const {
	Transform *t = static_cast<Transform *>(_transform());
	return t ? t->scaleX : 1.0f;
}
void DragonBonesTransformRef::set_scale_y(float p_value) {
	XF_SET(scaleY);
}
float DragonBonesTransformRef::get_scale_y() const {
	Transform *t = static_cast<Transform *>(_transform());
	return t ? t->scaleY : 1.0f;
}

void DragonBonesTransformRef::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_x", "value"), &DragonBonesTransformRef::set_x);
	ClassDB::bind_method(D_METHOD("get_x"), &DragonBonesTransformRef::get_x);
	ClassDB::bind_method(D_METHOD("set_y", "value"), &DragonBonesTransformRef::set_y);
	ClassDB::bind_method(D_METHOD("get_y"), &DragonBonesTransformRef::get_y);
	ClassDB::bind_method(D_METHOD("set_rotation", "value"), &DragonBonesTransformRef::set_rotation);
	ClassDB::bind_method(D_METHOD("get_rotation"), &DragonBonesTransformRef::get_rotation);
	ClassDB::bind_method(D_METHOD("set_skew", "value"), &DragonBonesTransformRef::set_skew);
	ClassDB::bind_method(D_METHOD("get_skew"), &DragonBonesTransformRef::get_skew);
	ClassDB::bind_method(D_METHOD("set_scale_x", "value"), &DragonBonesTransformRef::set_scale_x);
	ClassDB::bind_method(D_METHOD("get_scale_x"), &DragonBonesTransformRef::get_scale_x);
	ClassDB::bind_method(D_METHOD("set_scale_y", "value"), &DragonBonesTransformRef::set_scale_y);
	ClassDB::bind_method(D_METHOD("get_scale_y"), &DragonBonesTransformRef::get_scale_y);

	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "x", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "set_x", "get_x");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "y", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "set_y", "get_y");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "rotation", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "set_rotation", "get_rotation");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "skew", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "set_skew", "get_skew");
	PROP2(Variant::FLOAT, "scale_x", "scaleX", "set_scale_x", "get_scale_x");
	PROP2(Variant::FLOAT, "scale_y", "scaleY", "set_scale_y", "get_scale_y");
}

// Bone

Bone *DragonBonesBoneRef::get_bone() const {
	if (!bone || owner.is_null() || !owner->get_armature()) {
		return nullptr;
	}
	for (Bone *b : owner->get_armature()->getBones()) {
		if (b == bone) {
			return bone;
		}
	}
	return nullptr;
}

String DragonBonesBoneRef::get_name() const {
	Bone *b = get_bone();
	return b ? _str(b->getName()) : String();
}

Ref<DragonBonesBoneRef> DragonBonesBoneRef::get_parent() const {
	Ref<DragonBonesBoneRef> ref;
	Bone *b = get_bone();
	if (b && b->getParent()) {
		ref.instantiate();
		ref->setup(owner, b->getParent());
	}
	return ref;
}

void DragonBonesBoneRef::set_visible(bool p_visible) {
	if (Bone *b = get_bone()) {
		b->setVisible(p_visible);
	}
}

bool DragonBonesBoneRef::is_visible() const {
	Bone *b = get_bone();
	return b && b->getVisible();
}

static Ref<DragonBonesTransformRef> _xf(const Ref<DragonBonesArmatureRef> &p_owner, TransformObject *p_object, bool p_is_bone, DragonBonesTransformRef::Kind p_kind) {
	Ref<DragonBonesTransformRef> ref;
	if (p_object) {
		ref.instantiate();
		ref->setup(p_owner, p_object, p_is_bone, p_kind);
	}
	return ref;
}

Ref<DragonBonesTransformRef> DragonBonesBoneRef::get_offset() const {
	return _xf(owner, get_bone(), true, DragonBonesTransformRef::OFFSET);
}
Ref<DragonBonesTransformRef> DragonBonesBoneRef::get_global() const {
	return _xf(owner, get_bone(), true, DragonBonesTransformRef::GLOBAL);
}
Ref<DragonBonesTransformRef> DragonBonesBoneRef::get_origin() const {
	return _xf(owner, get_bone(), true, DragonBonesTransformRef::ORIGIN);
}
Ref<DragonBonesTransformRef> DragonBonesBoneRef::get_animation_pose() const {
	return _xf(owner, get_bone(), true, DragonBonesTransformRef::ANIMATION_POSE);
}

Transform2D DragonBonesBoneRef::get_global_transform() const {
	if (Bone *b = get_bone()) {
		const Matrix &m = b->globalTransformMatrix;
		return Transform2D(m.a, m.b, m.c, m.d, m.tx, m.ty);
	}
	return Transform2D();
}

float DragonBonesBoneRef::get_length() const {
	Bone *b = get_bone();
	return b ? b->getBoneData()->length : 0.0f;
}

bool DragonBonesBoneRef::contains(const Ref<DragonBonesBoneRef> &p_bone) const {
	Bone *b = get_bone();
	return b && p_bone.is_valid() && p_bone->get_bone() && b->contains(p_bone->get_bone());
}

void DragonBonesBoneRef::invalidate_update() {
	if (Bone *b = get_bone()) {
		b->invalidUpdate();
	}
}

void DragonBonesBoneRef::_bind_methods() {
	ClassDB::bind_method(D_METHOD("get_name"), &DragonBonesBoneRef::get_name);
	ClassDB::bind_method(D_METHOD("get_parent"), &DragonBonesBoneRef::get_parent);
	ClassDB::bind_method(D_METHOD("set_visible", "visible"), &DragonBonesBoneRef::set_visible);
	ClassDB::bind_method(D_METHOD("is_visible"), &DragonBonesBoneRef::is_visible);
	ClassDB::bind_method(D_METHOD("get_offset"), &DragonBonesBoneRef::get_offset);
	ClassDB::bind_method(D_METHOD("get_global"), &DragonBonesBoneRef::get_global);
	ClassDB::bind_method(D_METHOD("get_origin"), &DragonBonesBoneRef::get_origin);
	ClassDB::bind_method(D_METHOD("get_animation_pose"), &DragonBonesBoneRef::get_animation_pose);
	ClassDB::bind_method(D_METHOD("get_global_transform"), &DragonBonesBoneRef::get_global_transform);
	ClassDB::bind_method(D_METHOD("get_length"), &DragonBonesBoneRef::get_length);
	ClassDB::bind_method(D_METHOD("contains", "bone"), &DragonBonesBoneRef::contains);
	BIND2(("invalidate_update"), ("invalidUpdate"), &DragonBonesBoneRef::invalidate_update);

	ADD_PROPERTY(PropertyInfo(Variant::STRING, "name", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "", "get_name");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "parent", PROPERTY_HINT_RESOURCE_TYPE, "DragonBonesBoneRef", PROPERTY_USAGE_NONE), "", "get_parent");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "visible", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "set_visible", "is_visible");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "offset", PROPERTY_HINT_RESOURCE_TYPE, "DragonBonesTransformRef", PROPERTY_USAGE_NONE), "", "get_offset");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "global", PROPERTY_HINT_RESOURCE_TYPE, "DragonBonesTransformRef", PROPERTY_USAGE_NONE), "", "get_global");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "origin", PROPERTY_HINT_RESOURCE_TYPE, "DragonBonesTransformRef", PROPERTY_USAGE_NONE), "", "get_origin");
	PROP2_OBJ("DragonBonesTransformRef", "animation_pose", "animationPose", "", "get_animation_pose");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "length", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "", "get_length");
}

// Slot

Slot *DragonBonesSlotRef::get_slot() const {
	if (!slot || owner.is_null() || !owner->get_armature()) {
		return nullptr;
	}
	for (Slot *s : owner->get_armature()->getSlots()) {
		if (s == slot) {
			return slot;
		}
	}
	return nullptr;
}

String DragonBonesSlotRef::get_name() const {
	Slot *s = get_slot();
	return s ? _str(s->getName()) : String();
}

Ref<DragonBonesBoneRef> DragonBonesSlotRef::get_parent() const {
	Ref<DragonBonesBoneRef> ref;
	Slot *s = get_slot();
	if (s && s->getParent()) {
		ref.instantiate();
		ref->setup(owner, s->getParent());
	}
	return ref;
}

void DragonBonesSlotRef::set_visible(bool p_visible) {
	if (Slot *s = get_slot()) {
		s->setVisible(p_visible);
	}
}

bool DragonBonesSlotRef::is_visible() const {
	Slot *s = get_slot();
	return s && s->getVisible();
}

void DragonBonesSlotRef::set_display_index(int p_index) {
	if (Slot *s = get_slot()) {
		s->setDisplayIndex(p_index);
	}
}

int DragonBonesSlotRef::get_display_index() const {
	Slot *s = get_slot();
	return s ? s->getDisplayIndex() : -1;
}

void DragonBonesSlotRef::set_child_armature(const Ref<DragonBonesArmatureRef> &p_armature) {
	Slot *s = get_slot();
	if (!s) {
		return;
	}
	Armature *child = p_armature.is_valid() ? p_armature->get_armature() : nullptr;
	if (child) {
		BlzArmatureProxy *proxy = p_armature->get_proxy();
		ERR_FAIL_COND_MSG(proxy && proxy->node_id.is_valid(), "DragonBones: the armature of a DragonBonesArmature node can't become a child armature.");
		ERR_FAIL_COND_MSG(proxy->holder && child != s->getChildArmature(), "DragonBones: this armature is already the child of a slot.");
		Armature *parent = s->getArmature();
		ERR_FAIL_COND_MSG(parent == child || static_cast<BlzArmatureProxy *>(static_cast<BlzNode *>(parent->getDisplay()))->is_inside(child), "DragonBones: an armature can't be put into one of its own slots.");
	}
	// As in the TypeScript and C# runtimes (the C++ one disposes it), the
	// previous child armature stays alive while a script has a handle to
	// it, so it can be shown again; otherwise it is disposed.
	static_cast<BlzSlot *>(s)->replace_child_armature(child);
}

Ref<DragonBonesArmatureRef> DragonBonesSlotRef::get_child_armature() const {
	Slot *s = get_slot();
	return s ? DragonBonesArmatureRef::from(s->getChildArmature()) : Ref<DragonBonesArmatureRef>();
}

Ref<DragonBonesTransformRef> DragonBonesSlotRef::get_offset() const {
	return _xf(owner, get_slot(), false, DragonBonesTransformRef::OFFSET);
}
Ref<DragonBonesTransformRef> DragonBonesSlotRef::get_global() const {
	return _xf(owner, get_slot(), false, DragonBonesTransformRef::GLOBAL);
}
Ref<DragonBonesTransformRef> DragonBonesSlotRef::get_origin() const {
	return _xf(owner, get_slot(), false, DragonBonesTransformRef::ORIGIN);
}

Transform2D DragonBonesSlotRef::get_global_transform() const {
	if (Slot *s = get_slot()) {
		static_cast<BlzSlot *>(s)->update_hidden_transform();
		const Matrix &m = s->globalTransformMatrix;
		return Transform2D(m.a, m.b, m.c, m.d, m.tx, m.ty);
	}
	return Transform2D();
}

bool DragonBonesSlotRef::contains_point(float p_x, float p_y) {
	Slot *s = get_slot();
	return s && s->containsPoint(p_x, p_y);
}

void DragonBonesSlotRef::invalidate_update() {
	if (Slot *s = get_slot()) {
		s->invalidUpdate();
	}
}

void DragonBonesSlotRef::_bind_methods() {
	ClassDB::bind_method(D_METHOD("get_name"), &DragonBonesSlotRef::get_name);
	ClassDB::bind_method(D_METHOD("get_parent"), &DragonBonesSlotRef::get_parent);
	ClassDB::bind_method(D_METHOD("set_visible", "visible"), &DragonBonesSlotRef::set_visible);
	ClassDB::bind_method(D_METHOD("is_visible"), &DragonBonesSlotRef::is_visible);
	ClassDB::bind_method(D_METHOD("set_display_index", "index"), &DragonBonesSlotRef::set_display_index);
	ClassDB::bind_method(D_METHOD("get_display_index"), &DragonBonesSlotRef::get_display_index);
	ClassDB::bind_method(D_METHOD("set_child_armature", "armature"), &DragonBonesSlotRef::set_child_armature);
	ClassDB::bind_method(D_METHOD("get_child_armature"), &DragonBonesSlotRef::get_child_armature);
	ClassDB::bind_method(D_METHOD("get_offset"), &DragonBonesSlotRef::get_offset);
	ClassDB::bind_method(D_METHOD("get_global"), &DragonBonesSlotRef::get_global);
	ClassDB::bind_method(D_METHOD("get_origin"), &DragonBonesSlotRef::get_origin);
	ClassDB::bind_method(D_METHOD("get_global_transform"), &DragonBonesSlotRef::get_global_transform);
	BIND2(("contains_point", "x", "y"), ("containsPoint", "x", "y"), &DragonBonesSlotRef::contains_point);
	BIND2(("invalidate_update"), ("invalidUpdate"), &DragonBonesSlotRef::invalidate_update);

	ADD_PROPERTY(PropertyInfo(Variant::STRING, "name", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "", "get_name");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "parent", PROPERTY_HINT_RESOURCE_TYPE, "DragonBonesBoneRef", PROPERTY_USAGE_NONE), "", "get_parent");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "visible", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "set_visible", "is_visible");
	PROP2(Variant::INT, "display_index", "displayIndex", "set_display_index", "get_display_index");
	PROP2_OBJ("DragonBonesArmatureRef", "child_armature", "childArmature", "set_child_armature", "get_child_armature");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "offset", PROPERTY_HINT_RESOURCE_TYPE, "DragonBonesTransformRef", PROPERTY_USAGE_NONE), "", "get_offset");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "global", PROPERTY_HINT_RESOURCE_TYPE, "DragonBonesTransformRef", PROPERTY_USAGE_NONE), "", "get_global");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "origin", PROPERTY_HINT_RESOURCE_TYPE, "DragonBonesTransformRef", PROPERTY_USAGE_NONE), "", "get_origin");
}

// Event

Ref<DragonBonesEvent> DragonBonesEvent::from(EventObject *p_event) {
	Ref<DragonBonesEvent> ev;
	ev.instantiate();
	if (!p_event) {
		return ev;
	}
	ev->type = _str(p_event->type);
	ev->name = _str(p_event->name);
	ev->time = p_event->time;
	ev->armature = DragonBonesArmatureRef::from(p_event->armature);
	if (p_event->bone) {
		ev->bone.instantiate();
		ev->bone->setup(ev->armature, p_event->bone);
	}
	if (p_event->slot) {
		ev->slot.instantiate();
		ev->slot->setup(ev->armature, p_event->slot);
	}
	if (p_event->animationState) {
		ev->animation_state.instantiate();
		ev->animation_state->setup(ev->armature, p_event->animationState, true);
	}
	if (p_event->data) {
		if (!p_event->data->getInts().empty()) {
			ev->int_data = p_event->data->getInts()[0];
		}
		if (!p_event->data->getFloats().empty()) {
			ev->float_data = p_event->data->getFloats()[0];
		}
		if (!p_event->data->getStrings().empty()) {
			ev->string_data = _str(p_event->data->getStrings()[0]);
		}
	}
	return ev;
}

void DragonBonesEvent::_bind_methods() {
	ClassDB::bind_method(D_METHOD("get_event_type"), &DragonBonesEvent::get_event_type);
	ClassDB::bind_method(D_METHOD("get_name"), &DragonBonesEvent::get_name);
	ClassDB::bind_method(D_METHOD("get_time"), &DragonBonesEvent::get_time);
	ClassDB::bind_method(D_METHOD("get_armature"), &DragonBonesEvent::get_armature);
	ClassDB::bind_method(D_METHOD("get_bone"), &DragonBonesEvent::get_bone);
	ClassDB::bind_method(D_METHOD("get_slot"), &DragonBonesEvent::get_slot);
	ClassDB::bind_method(D_METHOD("get_animation_state"), &DragonBonesEvent::get_animation_state);
	ClassDB::bind_method(D_METHOD("get_int_data"), &DragonBonesEvent::get_int_data);
	ClassDB::bind_method(D_METHOD("get_float_data"), &DragonBonesEvent::get_float_data);
	ClassDB::bind_method(D_METHOD("get_string_data"), &DragonBonesEvent::get_string_data);

	ADD_PROPERTY(PropertyInfo(Variant::STRING, "type", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "", "get_event_type");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "name", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "", "get_name");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "time", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "", "get_time");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "armature", PROPERTY_HINT_RESOURCE_TYPE, "DragonBonesArmatureRef", PROPERTY_USAGE_NONE), "", "get_armature");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "bone", PROPERTY_HINT_RESOURCE_TYPE, "DragonBonesBoneRef", PROPERTY_USAGE_NONE), "", "get_bone");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "slot", PROPERTY_HINT_RESOURCE_TYPE, "DragonBonesSlotRef", PROPERTY_USAGE_NONE), "", "get_slot");
	PROP2_OBJ("DragonBonesAnimationStateRef", "animation_state", "animationState", "", "get_animation_state");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "int_data", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "", "get_int_data");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "float_data", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "", "get_float_data");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "string_data", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "", "get_string_data");
}

// Skin / armature data

void DragonBonesSkinRef::_bind_methods() {
	ClassDB::bind_method(D_METHOD("get_name"), &DragonBonesSkinRef::get_name);
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "name", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "", "get_name");
}

static ArmatureData *_armature_data(const String &p_armature, const String &p_dragon_bones) {
	BlzFactory *f = BlzFactory::get_singleton();
	return f ? f->getArmatureData(_std(p_armature), _std(p_dragon_bones)) : nullptr;
}

PackedStringArray DragonBonesArmatureDataRef::get_animation_names() const {
	PackedStringArray names;
	if (ArmatureData *ad = _armature_data(armature_name, dragon_bones_name)) {
		for (const std::string &n : ad->animationNames) {
			names.push_back(_str(n));
		}
	}
	return names;
}

Ref<DragonBonesSkinRef> DragonBonesArmatureDataRef::get_skin(const String &p_name) const {
	Ref<DragonBonesSkinRef> ref;
	ArmatureData *ad = _armature_data(armature_name, dragon_bones_name);
	if (!ad) {
		return ref;
	}
	SkinData *skin = p_name.is_empty() ? ad->defaultSkin : ad->getSkin(_std(p_name));
	if (skin) {
		ref.instantiate();
		ref->dragon_bones_name = dragon_bones_name;
		ref->armature_name = armature_name;
		ref->skin_name = _str(skin->name);
	}
	return ref;
}

Ref<DragonBonesSkinRef> DragonBonesArmatureDataRef::get_default_skin() const {
	return get_skin(String());
}

void DragonBonesArmatureDataRef::_bind_methods() {
	ClassDB::bind_method(D_METHOD("get_name"), &DragonBonesArmatureDataRef::get_name);
	ClassDB::bind_method(D_METHOD("get_animation_names"), &DragonBonesArmatureDataRef::get_animation_names);
	ClassDB::bind_method(D_METHOD("get_default_skin"), &DragonBonesArmatureDataRef::get_default_skin);
	BIND2(("get_skin", "name"), ("getSkin", "name"), &DragonBonesArmatureDataRef::get_skin);
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "name", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "", "get_name");
	ADD_PROPERTY(PropertyInfo(Variant::PACKED_STRING_ARRAY, "animation_names", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "", "get_animation_names");
	ADD_PROPERTY(PropertyInfo(Variant::PACKED_STRING_ARRAY, "animationNames", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "", "get_animation_names");
	PROP2_OBJ("DragonBonesSkinRef", "default_skin", "defaultSkin", "", "get_default_skin");
}

// Factory

DragonBonesFactory *DragonBonesFactory::singleton = nullptr;

DragonBonesFactory::DragonBonesFactory() {
	singleton = this;
}

DragonBonesFactory::~DragonBonesFactory() {
	if (singleton == this) {
		singleton = nullptr;
	}
}

Ref<DragonBonesArmatureRef> DragonBonesFactory::build_armature(const String &p_armature_name, const String &p_dragon_bones_name, const String &p_skin_name, const String &p_atlas_name) {
	BlzFactory *f = BlzFactory::get_singleton();
	ERR_FAIL_NULL_V(f, Ref<DragonBonesArmatureRef>());
	ERR_FAIL_COND_V_MSG(!p_atlas_name.is_empty() && !f->getTextureAtlasData(_std(p_atlas_name)), Ref<DragonBonesArmatureRef>(), vformat("DragonBones: no texture atlas named '%s' is loaded.", p_atlas_name));
	ERR_FAIL_NULL_V_MSG(_armature_data(p_armature_name, p_dragon_bones_name), Ref<DragonBonesArmatureRef>(), vformat("DragonBones: no armature named '%s' is loaded.", p_armature_name));
	Armature *armature = f->buildArmature(_std(p_armature_name), _std(p_dragon_bones_name), _std(p_skin_name), _std(p_atlas_name.is_empty() ? p_dragon_bones_name : p_atlas_name));
	ERR_FAIL_NULL_V_MSG(armature, Ref<DragonBonesArmatureRef>(), vformat("DragonBones: no armature named '%s' is loaded.", p_armature_name));
	BlzArmatureProxy *proxy = static_cast<BlzArmatureProxy *>(static_cast<BlzNode *>(armature->getDisplay()));
	proxy->orphan = true;
	armature->advanceTime(0);
	return Ref<DragonBonesArmatureRef>(proxy->get_ref());
}

Ref<DragonBonesArmatureDataRef> DragonBonesFactory::get_armature_data(const String &p_armature_name, const String &p_dragon_bones_name) const {
	Ref<DragonBonesArmatureDataRef> ref;
	ArmatureData *ad = _armature_data(p_armature_name, p_dragon_bones_name);
	if (ad) {
		ref.instantiate();
		ref->armature_name = p_armature_name;
		ref->dragon_bones_name = ad->parent ? _str(ad->parent->name) : p_dragon_bones_name;
		// The factory registers data under the resource's key, which may
		// differ from the name stored in the data.
		BlzFactory *f = BlzFactory::get_singleton();
		if (f && !f->getDragonBonesData(_std(ref->dragon_bones_name))) {
			ref->dragon_bones_name = p_dragon_bones_name;
		}
	}
	return ref;
}

bool DragonBonesFactory::replace_slot_display(const String &p_dragon_bones_name, const String &p_armature_name, const String &p_slot_name, const String &p_display_name, const Ref<DragonBonesSlotRef> &p_slot, int p_display_index) {
	BlzFactory *f = BlzFactory::get_singleton();
	ERR_FAIL_NULL_V(f, false);
	ERR_FAIL_COND_V(p_slot.is_null() || !p_slot->get_slot(), false);
	ERR_FAIL_COND_V_MSG(p_display_index >= BlzSlot::MAX_DISPLAYS, false, "DragonBones: the display index is out of range.");
	ArmatureData *ad = _armature_data(p_armature_name, p_dragon_bones_name);
	if (!ad || !ad->defaultSkin) {
		return false;
	}
	DisplayData *display = ad->defaultSkin->getDisplay(_std(p_slot_name), _std(p_display_name));
	if (!display) {
		return false;
	}
	Slot *slot = p_slot->get_slot();
	DragonBonesArmatureRef::from(slot->getArmature())->get_proxy()->use_data(f->find_data_name(ad->parent));
	f->replaceDisplay(slot, display, p_display_index < 0 ? slot->getDisplayIndex() : p_display_index);
	return true;
}

bool DragonBonesFactory::replace_skin(const Ref<DragonBonesArmatureRef> &p_armature, const Ref<DragonBonesSkinRef> &p_skin, bool p_is_override, const PackedStringArray &p_exclude) {
	BlzFactory *f = BlzFactory::get_singleton();
	ERR_FAIL_NULL_V(f, false);
	ERR_FAIL_COND_V(p_armature.is_null() || !p_armature->get_armature() || p_skin.is_null(), false);
	ArmatureData *ad = _armature_data(p_skin->armature_name, p_skin->dragon_bones_name);
	ERR_FAIL_NULL_V(ad, false);
	SkinData *skin = ad->getSkin(_std(p_skin->skin_name));
	ERR_FAIL_NULL_V(skin, false);
	std::vector<std::string> exclude;
	for (const String &e : p_exclude) {
		exclude.push_back(_std(e));
	}
	p_armature->get_proxy()->use_data(f->find_data_name(ad->parent));
	return f->replaceSkin(p_armature->get_armature(), skin, p_is_override, exclude.empty() ? nullptr : &exclude);
}

bool DragonBonesFactory::replace_animation(const Ref<DragonBonesArmatureRef> &p_armature, const Ref<DragonBonesArmatureDataRef> &p_data, bool p_is_replace_all) {
	BlzFactory *f = BlzFactory::get_singleton();
	ERR_FAIL_NULL_V(f, false);
	ERR_FAIL_COND_V(p_armature.is_null() || !p_armature->get_armature() || p_data.is_null(), false);
	ArmatureData *ad = _armature_data(p_data->armature_name, p_data->dragon_bones_name);
	ERR_FAIL_NULL_V(ad, false);
	p_armature->get_proxy()->use_data_recursive(f->find_data_name(ad->parent));
	f->replace_animation(p_armature->get_armature(), ad, p_is_replace_all);
	return true;
}

PackedStringArray DragonBonesFactory::get_dragon_bones_data_names() const {
	PackedStringArray names;
	if (BlzFactory *f = BlzFactory::get_singleton()) {
		for (const auto &pair : f->getAllDragonBonesData()) {
			names.push_back(_str(pair.first));
		}
	}
	return names;
}

void DragonBonesFactory::_bind_methods() {
	BIND2(("get_instance"), ("getInstance"), &DragonBonesFactory::get_instance);
	BIND2(("build_armature", "armature_name", "dragon_bones_name", "skin_name", "atlas_name"), ("buildArmature", "armature_name", "dragon_bones_name", "skin_name", "atlas_name"), &DragonBonesFactory::build_armature, DEFVAL(String()), DEFVAL(String()), DEFVAL(String()));
	BIND2(("get_armature_data", "armature_name", "dragon_bones_name"), ("getArmatureData", "armature_name", "dragon_bones_name"), &DragonBonesFactory::get_armature_data, DEFVAL(String()));
	BIND2(("replace_slot_display", "dragon_bones_name", "armature_name", "slot_name", "display_name", "slot", "display_index"), ("replaceSlotDisplay", "dragon_bones_name", "armature_name", "slot_name", "display_name", "slot", "display_index"), &DragonBonesFactory::replace_slot_display, DEFVAL(-1));
	BIND2(("replace_skin", "armature", "skin", "is_override", "exclude"), ("replaceSkin", "armature", "skin", "is_override", "exclude"), &DragonBonesFactory::replace_skin, DEFVAL(false), DEFVAL(PackedStringArray()));
	BIND2(("replace_animation", "armature", "data", "is_replace_all"), ("replaceAnimation", "armature", "data", "is_replace_all"), &DragonBonesFactory::replace_animation, DEFVAL(true));
	ClassDB::bind_method(D_METHOD("get_dragon_bones_data_names"), &DragonBonesFactory::get_dragon_bones_data_names);
}
