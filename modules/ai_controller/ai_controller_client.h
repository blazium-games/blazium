/**************************************************************************/
/*  ai_controller_client.h                                                */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             BLAZIUM ENGINE                             */
/*                          https://blazium.app                           */
/**************************************************************************/

#pragma once

#include "ai_action.h"
#include "ai_action_window.h"
#include "ai_controller_protocol.h"

#include "core/io/image.h"
#include "core/object/object_id.h"
#include "core/templates/hash_map.h"
#include "scene/main/node.h"

#include "modules/modules_enabled.gen.h"
#ifdef MODULE_WEBSOCKET_ENABLED
#include "modules/websocket/websocket_peer.h"
#endif

class AIControllerServer;

// Generic AI Controller client supporting both VedalAI Neuro WebSocket servers and
// zero-socket in-process AIControllerServer instances. Runs with PROCESS_MODE_ALWAYS
// and degrades gracefully when offline so games remain playable.
class AIControllerClient : public Node {
	GDCLASS(AIControllerClient, Node);

public:
	enum TransportMode {
		TRANSPORT_WEBSOCKET = 0,
		TRANSPORT_DIRECT = 1,
	};

private:
	struct DyingActionEntry {
		Ref<AIAction> action;
		double expires_at_sec = 0.0;
	};

	String game_name = "BlaziumGame";
	String agent_id;
	String ws_url;
	String auth_token;
	bool strict_neuro_mode = false;
	bool auto_connect = false;
	bool auto_reconnect = true;
	double reconnect_interval_sec = 3.0;
	double dying_grace_period_sec = 2.0;

	TransportMode transport_mode = TRANSPORT_WEBSOCKET;
	ObjectID local_server_id;
	int64_t local_peer_id = 0;

#ifdef MODULE_WEBSOCKET_ENABLED
	Ref<WebSocketPeer> ws_peer;
#endif
	bool is_open = false;
	bool was_ever_connecting = false;
	double reconnect_timer_sec = 0.0;
	double elapsed_time_sec = 0.0;

	String character_id;
	String character_display_name;

	HashMap<String, Ref<AIAction>> permanent_actions;
	Vector<ObjectID> active_windows;
	ObjectID active_forced_window_id;
	HashMap<String, DyingActionEntry> dying_actions;

	AIControllerServer *_get_local_server() const;
	void _send_protocol_message(const Dictionary &p_message);
	void _send_startup_and_sync();
	void _handle_incoming_message(const Dictionary &p_parsed);
	void _handle_action_invocation(const Dictionary &p_data);
	void _prune_dying_actions();
	void _record_dying_action(const Ref<AIAction> &p_action);
	Ref<AIAction> _resolve_action(const String &p_name, AIActionWindow *&r_window, bool &r_is_dying);
	String _resolve_ws_url() const;
	void _poll_websocket(double p_delta);

protected:
	static void _bind_methods();
	void _notification(int p_what);

public:
	// Configuration
	void set_game_name(const String &p_name) { game_name = p_name; }
	String get_game_name() const { return game_name; }

	void set_agent_id(const String &p_id) { agent_id = p_id; }
	String get_agent_id() const { return agent_id; }

	void set_ws_url(const String &p_url) { ws_url = p_url; }
	String get_ws_url() const { return ws_url; }

	void set_auth_token(const String &p_token) { auth_token = p_token; }
	String get_auth_token() const { return auth_token; }

	void set_strict_neuro_mode(bool p_strict) { strict_neuro_mode = p_strict; }
	bool is_strict_neuro_mode() const { return strict_neuro_mode; }

	void set_auto_connect(bool p_enabled) { auto_connect = p_enabled; }
	bool get_auto_connect() const { return auto_connect; }

	void set_auto_reconnect(bool p_enabled) { auto_reconnect = p_enabled; }
	bool get_auto_reconnect() const { return auto_reconnect; }

	void set_reconnect_interval_sec(double p_sec) { reconnect_interval_sec = MAX(0.25, p_sec); }
	double get_reconnect_interval_sec() const { return reconnect_interval_sec; }

	void set_dying_grace_period_sec(double p_sec) { dying_grace_period_sec = MAX(0.0, p_sec); }
	double get_dying_grace_period_sec() const { return dying_grace_period_sec; }

	TransportMode get_transport_mode() const { return transport_mode; }

	// Connection lifecycle
	Error connect_to_server(const String &p_url = "", const String &p_auth_token = "");
	void disconnect_from_server(int p_code = 1000, const String &p_reason = "");
	bool is_connected_to_server() const { return is_open; }

	// Zero-socket in-process direct bridge
	Error attach_local_server(Object *p_server);
	void detach_local_server();
	void _receive_direct_message(const Dictionary &p_message);

	// Character metadata
	String get_character_id() const { return character_id; }
	String get_character_display_name() const { return character_display_name; }

	// Permanent action registry
	Error register_action(const Ref<AIAction> &p_action);
	Error register_actions(const Array &p_actions);
	void unregister_action(const String &p_name);
	void unregister_actions(const PackedStringArray &p_names);
	PackedStringArray get_registered_action_names() const;
	Array get_registered_action_dicts() const;

	// Ephemeral ActionWindow factory & internal coordination
	AIActionWindow *create_action_window(Node *p_parent = nullptr);
	bool has_active_forced_window() const;
	AIActionWindow *get_active_forced_window() const;
	void _on_window_registered(AIActionWindow *p_window);
	void _on_window_forced(AIActionWindow *p_window, const String &p_state, const String &p_query, bool p_ephemeral_context, const PackedStringArray &p_action_names, AIControllerProtocol::ForcePriority p_priority);
	void _on_window_ended(AIActionWindow *p_window);

	// Context, speech, shutdown & generic observation hooks
	void send_context(const String &p_message, bool p_silent = false);
	void notify_speech_started(const String &p_speaker = "", const String &p_text = "");
	void notify_speech_ended();
	void notify_shutdown_ready();
	void force_actions(const String &p_state, const String &p_query, const PackedStringArray &p_action_names, bool p_ephemeral_context = false, AIControllerProtocol::ForcePriority p_priority = AIControllerProtocol::PRIORITY_LOW);

	void send_observation(const Dictionary &p_observation);
	void send_episodic_event(const String &p_event_type, const Dictionary &p_payload = Dictionary());
	void send_vision_frame(const Ref<Image> &p_image, const Dictionary &p_metadata = Dictionary());

	// Programmatic / test action injection (e.g. JustAMCP / Autowork / unit tests)
	Dictionary invoke_action_locally(const String &p_name, const Dictionary &p_data = Dictionary(), const String &p_id = "");

	Dictionary get_status_dict() const;

	AIControllerClient();
	~AIControllerClient();
};

VARIANT_ENUM_CAST(AIControllerClient::TransportMode);
