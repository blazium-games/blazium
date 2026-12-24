/**************************************************************************/
/*  neuro_controller.cpp                                                  */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             BLAZIUM ENGINE                             */
/*                          https://blazium.app                           */
/**************************************************************************/

#include "neuro_controller.h"

#include "core/object/class_db.h"

void NeuroController::_bind_methods() {
	ClassDB::bind_method(D_METHOD("register_neuro_actions", "actions"), &NeuroController::register_neuro_actions);
	ClassDB::bind_method(D_METHOD("unregister_neuro_actions", "names"), &NeuroController::unregister_neuro_actions);
	ClassDB::bind_method(D_METHOD("send_neuro_context", "message", "silent"), &NeuroController::send_neuro_context, DEFVAL(false));
	ClassDB::bind_method(D_METHOD("force_neuro_actions", "state", "query", "action_names", "ephemeral_context", "priority"), &NeuroController::force_neuro_actions, DEFVAL(false), DEFVAL(AIControllerProtocol::PRIORITY_LOW));
}

Error NeuroController::register_neuro_actions(const Array &p_actions) {
	return register_actions(p_actions);
}

void NeuroController::unregister_neuro_actions(const PackedStringArray &p_names) {
	unregister_actions(p_names);
}

void NeuroController::send_neuro_context(const String &p_message, bool p_silent) {
	send_context(p_message, p_silent);
}

void NeuroController::force_neuro_actions(const String &p_state, const String &p_query, const PackedStringArray &p_action_names, bool p_ephemeral_context, AIControllerProtocol::ForcePriority p_priority) {
	force_actions(p_state, p_query, p_action_names, p_ephemeral_context, p_priority);
}

NeuroController::NeuroController() {
	set_strict_neuro_mode(true);
	set_auto_connect(true);
	set_auto_reconnect(true);
}
