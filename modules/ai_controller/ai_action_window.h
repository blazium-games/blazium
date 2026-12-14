/**************************************************************************/
/*  ai_action_window.h                                                    */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             BLAZIUM ENGINE                             */
/*                          https://blazium.app                           */
/**************************************************************************/

#pragma once

#include "ai_action.h"
#include "ai_controller_protocol.h"

#include "core/object/object_id.h"
#include "scene/main/node.h"

class AIControllerClient;

// Ephemeral action window matching the VedalAI Neuro SDK ActionWindow lifecycle:
// STATE_BUILDING -> STATE_REGISTERED -> STATE_FORCED (optional) -> STATE_ENDED.
class AIActionWindow : public Node {
	GDCLASS(AIActionWindow, Node);

public:
	enum WindowState {
		STATE_BUILDING = 0,
		STATE_REGISTERED = 1,
		STATE_FORCED = 2,
		STATE_ENDED = 3,
	};

private:
	ObjectID client_id;
	WindowState state = STATE_BUILDING;

	Vector<Ref<AIAction>> actions;

	bool has_context = false;
	String context_message;
	bool context_silent = false;

	bool has_force = false;
	double force_timeout_sec = 0.0;
	double force_elapsed_sec = 0.0;
	bool force_dispatched = false;
	String force_query;
	String force_state;
	bool force_ephemeral_context = false;
	AIControllerProtocol::ForcePriority force_priority = AIControllerProtocol::PRIORITY_LOW;

	AIControllerClient *_get_client() const;
	void _dispatch_force();

protected:
	static void _bind_methods();
	void _notification(int p_what);

public:
	void bind_client(AIControllerClient *p_client);

	Error add_action(const Ref<AIAction> &p_action);
	Error add_actions(const Array &p_actions);
	void set_context(const String &p_message, bool p_silent = false);
	void set_force(double p_timeout_sec, const String &p_query, const String &p_state = "", bool p_ephemeral_context = false, AIControllerProtocol::ForcePriority p_priority = AIControllerProtocol::PRIORITY_LOW);

	Error register_window();
	void end_window(const String &p_reason = "ended");

	WindowState get_window_state() const { return state; }
	bool is_ended() const { return state == STATE_ENDED; }
	bool is_forced() const { return state == STATE_FORCED; }
	Array get_actions() const;
	PackedStringArray get_action_names() const;
	Ref<AIAction> find_action(const String &p_name) const;

	// Called by AIControllerClient on reconnect/reregister_all or after action validation succeeds.
	void resend_force_if_active();
	void notify_action_succeeded(const String &p_action_name, const String &p_result_message);

	AIActionWindow();
	~AIActionWindow();
};

VARIANT_ENUM_CAST(AIActionWindow::WindowState);
