/**************************************************************************/
/*  autowork_input_sender.cpp                                             */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             BLAZIUM ENGINE                             */
/*                          https://blazium.app                           */
/**************************************************************************/
/* Copyright (c) 2024-present Blazium Engine contributors.                */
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

#include "autowork_input_sender.h"

#include "core/input/input.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/os/keyboard.h"
#include "core/string/string_name.h"
#include "scene/main/scene_tree.h"
#include "scene/main/timer.h"

void AutoworkInputSender::_bind_methods() {
	ClassDB::bind_method(D_METHOD("mouse_down", "button_index", "position", "target"), &AutoworkInputSender::mouse_down, DEFVAL(Vector2()), DEFVAL(Variant()));
	ClassDB::bind_method(D_METHOD("mouse_up", "button_index", "position", "target"), &AutoworkInputSender::mouse_up, DEFVAL(Vector2()), DEFVAL(Variant()));
	ClassDB::bind_method(D_METHOD("mouse_motion", "position", "relative", "target"), &AutoworkInputSender::mouse_motion, DEFVAL(Vector2()), DEFVAL(Variant()));

	ClassDB::bind_method(D_METHOD("key_down", "keycode", "target"), &AutoworkInputSender::key_down, DEFVAL(Variant()));
	ClassDB::bind_method(D_METHOD("key_up", "keycode", "target"), &AutoworkInputSender::key_up, DEFVAL(Variant()));

	ClassDB::bind_method(D_METHOD("action_down", "action", "strength", "target"), &AutoworkInputSender::action_down, DEFVAL(1.0), DEFVAL(Variant()));
	ClassDB::bind_method(D_METHOD("action_up", "action", "target"), &AutoworkInputSender::action_up, DEFVAL(Variant()));

	ClassDB::bind_method(D_METHOD("reset_inputs"), &AutoworkInputSender::reset_inputs);
	ClassDB::bind_method(D_METHOD("wait", "seconds"), &AutoworkInputSender::wait);
	ClassDB::bind_method(D_METHOD("wait_frames", "frames"), &AutoworkInputSender::wait_frames);
	ClassDB::bind_method(D_METHOD("hold_for", "action", "seconds", "strength"), &AutoworkInputSender::hold_for, DEFVAL(1.0));
	ADD_SIGNAL(MethodInfo("wait_done"));
}

AutoworkInputSender::AutoworkInputSender() {
}

AutoworkInputSender::~AutoworkInputSender() {
}

void AutoworkInputSender::_send_event(Ref<InputEvent> p_event, Node *p_target) {
	if (p_target) {
		if (p_target->is_class("Control")) {
			p_target->call("_gui_input", p_event);
		} else if (p_target->is_class("Window") || p_target->is_class("Viewport")) {
			p_target->call("push_input", p_event);
		} else {
			if (p_target->has_method("_input")) {
				p_target->call("_input", p_event);
			}
			if (p_target->has_method("_unhandled_input")) {
				p_target->call("_unhandled_input", p_event);
			}
		}
	} else {
		Input::get_singleton()->parse_input_event(p_event);
	}
}

void AutoworkInputSender::mouse_down(int p_button_index, const Vector2 &p_position, Node *p_target) {
	Ref<InputEventMouseButton> mb;
	mb.instantiate();
	mb->set_button_index((MouseButton)p_button_index);
	mb->set_pressed(true);
	mb->set_position(p_position);
	mb->set_global_position(p_position);
	last_mouse_position = p_position;
	held_buttons.insert(p_button_index);
	_send_event(mb, p_target);
}

void AutoworkInputSender::mouse_up(int p_button_index, const Vector2 &p_position, Node *p_target) {
	Ref<InputEventMouseButton> mb;
	mb.instantiate();
	mb->set_button_index((MouseButton)p_button_index);
	mb->set_pressed(false);
	mb->set_position(p_position);
	mb->set_global_position(p_position);
	last_mouse_position = p_position;
	held_buttons.erase(p_button_index);
	_send_event(mb, p_target);
}

void AutoworkInputSender::mouse_motion(const Vector2 &p_position, const Vector2 &p_relative, Node *p_target) {
	Ref<InputEventMouseMotion> mm;
	mm.instantiate();
	mm->set_position(p_position);
	mm->set_global_position(p_position);
	mm->set_relative(p_relative);
	_send_event(mm, p_target);
}

void AutoworkInputSender::key_down(int p_keycode, Node *p_target) {
	Ref<InputEventKey> k;
	k.instantiate();
	k->set_keycode((Key)p_keycode);
	k->set_pressed(true);
	held_keys.insert(p_keycode);
	_send_event(k, p_target);
}

void AutoworkInputSender::key_up(int p_keycode, Node *p_target) {
	Ref<InputEventKey> k;
	k.instantiate();
	k->set_keycode((Key)p_keycode);
	k->set_pressed(false);
	held_keys.erase(p_keycode);
	_send_event(k, p_target);
}

void AutoworkInputSender::action_down(const StringName &p_action, float p_strength, Node *p_target) {
	Ref<InputEventAction> ea;
	ea.instantiate();
	ea->set_action(p_action);
	ea->set_pressed(true);
	ea->set_strength(p_strength);
	held_actions.insert(p_action);
	_send_event(ea, p_target);
}

void AutoworkInputSender::action_up(const StringName &p_action, Node *p_target) {
	Ref<InputEventAction> ea;
	ea.instantiate();
	ea->set_action(p_action);
	ea->set_pressed(false);
	ea->set_strength(0.0);
	held_actions.erase(p_action);
	_send_event(ea, p_target);
}

void AutoworkInputSender::reset_inputs() {
	Vector<int> keys;
	for (int key : held_keys) {
		keys.push_back(key);
	}
	for (int key : keys) {
		key_up(key);
	}
	Vector<int> buttons;
	for (int button : held_buttons) {
		buttons.push_back(button);
	}
	for (int button : buttons) {
		mouse_up(button, last_mouse_position);
	}
	Vector<StringName> actions;
	for (const StringName &action : held_actions) {
		actions.push_back(action);
	}
	for (const StringName &action : actions) {
		action_up(action);
	}
	Input *input = Input::get_singleton();
	if (input) {
		input->flush_buffered_events();
	}
}

void AutoworkInputSender::_on_wait_frame() {
	frames_left--;
	if (frames_left >= 0) {
		return;
	}
	SceneTree *tree = SceneTree::get_singleton();
	if (tree && tree->is_connected("process_frame", callable_mp(this, &AutoworkInputSender::_on_wait_frame))) {
		tree->disconnect("process_frame", callable_mp(this, &AutoworkInputSender::_on_wait_frame));
	}
	emit_signal("wait_done");
}

void AutoworkInputSender::_release_held_action(const StringName &p_action) {
	action_up(p_action);
}

Signal AutoworkInputSender::wait(double p_seconds) {
	SceneTree *tree = SceneTree::get_singleton();
	ERR_FAIL_NULL_V(tree, Signal());
	Ref<SceneTreeTimer> timer = tree->create_timer(MAX(p_seconds, 0.0), true, true);
	return Signal(timer.ptr(), "timeout");
}

Signal AutoworkInputSender::wait_frames(int p_frames) {
	SceneTree *tree = SceneTree::get_singleton();
	ERR_FAIL_NULL_V(tree, Signal());
	frames_left = p_frames - 1;
	Callable counter = callable_mp(this, &AutoworkInputSender::_on_wait_frame);
	if (!tree->is_connected("process_frame", counter)) {
		tree->connect("process_frame", counter);
	}
	return Signal(this, "wait_done");
}

Signal AutoworkInputSender::hold_for(const StringName &p_action, double p_seconds, float p_strength) {
	action_down(p_action, p_strength);
	SceneTree *tree = SceneTree::get_singleton();
	ERR_FAIL_NULL_V(tree, Signal());
	Ref<SceneTreeTimer> timer = tree->create_timer(MAX(p_seconds, 0.0), true, true);
	timer->connect("timeout", callable_mp(this, &AutoworkInputSender::_release_held_action).bind(p_action), CONNECT_ONE_SHOT);
	return Signal(timer.ptr(), "timeout");
}
