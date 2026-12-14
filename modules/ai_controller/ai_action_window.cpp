/**************************************************************************/
/*  ai_action_window.cpp                                                  */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             BLAZIUM ENGINE                             */
/*                          https://blazium.app                           */
/**************************************************************************/

#include "ai_action_window.h"

#include "ai_controller_client.h"

#include "core/object/class_db.h"

void AIActionWindow::_bind_methods() {
	BIND_ENUM_CONSTANT(STATE_BUILDING);
	BIND_ENUM_CONSTANT(STATE_REGISTERED);
	BIND_ENUM_CONSTANT(STATE_FORCED);
	BIND_ENUM_CONSTANT(STATE_ENDED);

	ClassDB::bind_method(D_METHOD("add_action", "action"), &AIActionWindow::add_action);
	ClassDB::bind_method(D_METHOD("add_actions", "actions"), &AIActionWindow::add_actions);
	ClassDB::bind_method(D_METHOD("set_context", "message", "silent"), &AIActionWindow::set_context, DEFVAL(false));
	ClassDB::bind_method(D_METHOD("set_force", "timeout_sec", "query", "state", "ephemeral_context", "priority"), &AIActionWindow::set_force, DEFVAL(String()), DEFVAL(false), DEFVAL(AIControllerProtocol::PRIORITY_LOW));

	ClassDB::bind_method(D_METHOD("register_window"), &AIActionWindow::register_window);
	ClassDB::bind_method(D_METHOD("end_window", "reason"), &AIActionWindow::end_window, DEFVAL(String("ended")));

	ClassDB::bind_method(D_METHOD("get_window_state"), &AIActionWindow::get_window_state);
	ClassDB::bind_method(D_METHOD("is_ended"), &AIActionWindow::is_ended);
	ClassDB::bind_method(D_METHOD("is_forced"), &AIActionWindow::is_forced);
	ClassDB::bind_method(D_METHOD("get_actions"), &AIActionWindow::get_actions);
	ClassDB::bind_method(D_METHOD("get_action_names"), &AIActionWindow::get_action_names);

	ADD_SIGNAL(MethodInfo("window_registered"));
	ADD_SIGNAL(MethodInfo("window_forced"));
	ADD_SIGNAL(MethodInfo("window_ended", PropertyInfo(Variant::STRING, "reason")));
	ADD_SIGNAL(MethodInfo("action_executed", PropertyInfo(Variant::STRING, "action_name"), PropertyInfo(Variant::STRING, "result_message")));
}

AIControllerClient *AIActionWindow::_get_client() const {
	if (client_id.is_null()) {
		return nullptr;
	}
	return Object::cast_to<AIControllerClient>(ObjectDB::get_instance(client_id));
}

void AIActionWindow::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_PROCESS: {
			if (state == STATE_REGISTERED && has_force && !force_dispatched) {
				force_elapsed_sec += get_process_delta_time();
				if (force_elapsed_sec >= force_timeout_sec) {
					_dispatch_force();
				}
			}
		} break;
		case NOTIFICATION_EXIT_TREE:
		case NOTIFICATION_PREDELETE: {
			if (state != STATE_ENDED) {
				end_window("parent_exited");
			}
		} break;
	}
}

void AIActionWindow::bind_client(AIControllerClient *p_client) {
	client_id = p_client ? p_client->get_instance_id() : ObjectID();
}

Error AIActionWindow::add_action(const Ref<AIAction> &p_action) {
	ERR_FAIL_COND_V_MSG(state != STATE_BUILDING, ERR_ALREADY_IN_USE, "AIActionWindow: actions can only be added while in STATE_BUILDING.");
	ERR_FAIL_COND_V_MSG(p_action.is_null(), ERR_INVALID_PARAMETER, "AIActionWindow: action is null.");

	String name = p_action->get_action_name();
	ERR_FAIL_COND_V_MSG(name.is_empty(), ERR_INVALID_PARAMETER, "AIActionWindow: action name cannot be empty.");

	// Name-based uniqueness: override existing action with same name.
	for (int i = 0; i < actions.size(); i++) {
		if (actions[i]->get_action_name() == name) {
			actions.write[i] = p_action;
			return OK;
		}
	}
	actions.push_back(p_action);
	return OK;
}

Error AIActionWindow::add_actions(const Array &p_actions) {
	ERR_FAIL_COND_V_MSG(state != STATE_BUILDING, ERR_ALREADY_IN_USE, "AIActionWindow: actions can only be added while in STATE_BUILDING.");
	for (int i = 0; i < p_actions.size(); i++) {
		Ref<AIAction> act = p_actions[i];
		Error err = add_action(act);
		if (err != OK) {
			return err;
		}
	}
	return OK;
}

void AIActionWindow::set_context(const String &p_message, bool p_silent) {
	ERR_FAIL_COND_MSG(state != STATE_BUILDING, "AIActionWindow: context can only be set while in STATE_BUILDING.");
	has_context = true;
	context_message = p_message;
	context_silent = p_silent;
}

void AIActionWindow::set_force(double p_timeout_sec, const String &p_query, const String &p_state, bool p_ephemeral_context, AIControllerProtocol::ForcePriority p_priority) {
	ERR_FAIL_COND_MSG(state != STATE_BUILDING, "AIActionWindow: force can only be configured while in STATE_BUILDING.");
	has_force = true;
	force_timeout_sec = MAX(0.0, p_timeout_sec);
	force_query = p_query;
	force_state = p_state;
	force_ephemeral_context = p_ephemeral_context;
	force_priority = p_priority;
}

Error AIActionWindow::register_window() {
	ERR_FAIL_COND_V_MSG(state != STATE_BUILDING, ERR_ALREADY_IN_USE, "AIActionWindow: window already registered or ended.");
	ERR_FAIL_COND_V_MSG(actions.is_empty(), ERR_INVALID_DATA, "AIActionWindow: cannot register an empty window.");

	AIControllerClient *client = _get_client();
	ERR_FAIL_NULL_V_MSG(client, ERR_UNCONFIGURED, "AIActionWindow: no AIControllerClient bound.");

	if (has_force && client->has_active_forced_window()) {
		ERR_FAIL_V_MSG(ERR_BUSY, "AIActionWindow: another forced window is already active on this client.");
	}

	state = STATE_REGISTERED;
	client->_on_window_registered(this);

	if (has_context) {
		client->send_context(context_message, context_silent);
	}

	emit_signal("window_registered");

	if (has_force) {
		if (force_timeout_sec <= 0.0) {
			_dispatch_force();
		} else {
			force_elapsed_sec = 0.0;
			set_process(true);
		}
	}

	return OK;
}

void AIActionWindow::_dispatch_force() {
	if (state != STATE_REGISTERED || force_dispatched) {
		return;
	}
	AIControllerClient *client = _get_client();
	if (!client) {
		return;
	}
	if (client->has_active_forced_window() && client->get_active_forced_window() != this) {
		ERR_PRINT("AIActionWindow: cannot force because another forced window is currently active.");
		return;
	}

	force_dispatched = true;
	state = STATE_FORCED;
	set_process(false);

	client->_on_window_forced(this, force_state, force_query, force_ephemeral_context, get_action_names(), force_priority);
	emit_signal("window_forced");
}

void AIActionWindow::resend_force_if_active() {
	if (state != STATE_FORCED) {
		return;
	}
	AIControllerClient *client = _get_client();
	if (client) {
		client->_on_window_forced(this, force_state, force_query, force_ephemeral_context, get_action_names(), force_priority);
	}
}

void AIActionWindow::notify_action_succeeded(const String &p_action_name, const String &p_result_message) {
	if (state == STATE_ENDED) {
		return;
	}
	// Transition to ENDED and unregister sibling actions BEFORE the action executes,
	// preventing double-triggering if execution mutates scene state or takes time.
	end_window("action_succeeded");
	emit_signal("action_executed", p_action_name, p_result_message);
}

void AIActionWindow::end_window(const String &p_reason) {
	if (state == STATE_ENDED) {
		return;
	}
	WindowState prev = state;
	state = STATE_ENDED;
	set_process(false);

	AIControllerClient *client = _get_client();
	if (client && (prev == STATE_REGISTERED || prev == STATE_FORCED)) {
		client->_on_window_ended(this);
	}

	emit_signal("window_ended", p_reason);
}

Array AIActionWindow::get_actions() const {
	Array out;
	for (int i = 0; i < actions.size(); i++) {
		out.push_back(actions[i]);
	}
	return out;
}

PackedStringArray AIActionWindow::get_action_names() const {
	PackedStringArray out;
	for (int i = 0; i < actions.size(); i++) {
		out.push_back(actions[i]->get_action_name());
	}
	return out;
}

Ref<AIAction> AIActionWindow::find_action(const String &p_name) const {
	for (int i = 0; i < actions.size(); i++) {
		if (actions[i]->get_action_name() == p_name) {
			return actions[i];
		}
	}
	return Ref<AIAction>();
}

AIActionWindow::AIActionWindow() {
	set_process_mode(PROCESS_MODE_ALWAYS);
	set_process(false);
}

AIActionWindow::~AIActionWindow() {
	if (state != STATE_ENDED) {
		state = STATE_ENDED;
	}
}
