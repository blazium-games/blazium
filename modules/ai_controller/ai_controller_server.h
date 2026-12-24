/**************************************************************************/
/*  ai_controller_server.h                                                */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             BLAZIUM ENGINE                             */
/*                          https://blazium.app                           */
/**************************************************************************/

#pragma once

#include "ai_controller_backend.h"
#include "ai_controller_protocol.h"

#include "core/io/tcp_server.h"
#include "core/object/object_id.h"
#include "core/templates/hash_map.h"
#include "scene/main/node.h"

#include "modules/modules_enabled.gen.h"
#ifdef MODULE_WEBSOCKET_ENABLED
#include "modules/websocket/websocket_peer.h"
#endif

class AIControllerClient;

// Generic AI Controller server speaking the VedalAI Neuro Game API over WebSocket
// and/or zero-socket direct in-process client bridges. Supports multiple simultaneous games,
// speech-active turn gating, server-side force retries, and pluggable decision backends.
class AIControllerServer : public Node {
	GDCLASS(AIControllerServer, Node);

	struct ActiveForce {
		bool active = false;
		String state;
		String query;
		bool ephemeral_context = false;
		AIControllerProtocol::ForcePriority priority = AIControllerProtocol::PRIORITY_LOW;
		PackedStringArray action_names;
		int retries_used = 0;
		double retry_timer_sec = 0.0;
		bool waiting_for_retry = false;
		String last_error;
		String pending_action_id;
	};

	struct ClientSession {
		int64_t peer_id = 0;
		bool is_direct = false;
		ObjectID direct_client_id;
#ifdef MODULE_WEBSOCKET_ENABLED
		Ref<WebSocketPeer> ws_peer;
#endif
		bool handshake_done = false;
		String game_name;
		HashMap<String, Dictionary> registered_actions;
		Array context_history;
		Dictionary last_observation;
		bool speech_active = false;
		ActiveForce force;
	};

	String character_id = "blazium_ai";
	String character_display_name = "Blazium AI";
	String bind_host = "127.0.0.1";
	int listen_port = 8000;
	String auth_token;
	int max_payload_bytes = 1048576; // 1 MiB
	int max_force_retries = 3;
	double force_retry_delay_sec = 0.25;
	bool encode_action_data_as_json_string = true;

	Ref<TCPServer> tcp_server;
	bool listening = false;
	int64_t next_peer_id = 1;
	int64_t next_action_id = 1;

	HashMap<int64_t, ClientSession> sessions;
	Ref<AIControllerBackend> backend;

	void _send_to_session(ClientSession &p_session, const Dictionary &p_message);
	void _handle_client_message(int64_t p_peer_id, const Dictionary &p_parsed);
	void _trigger_backend_decision(int64_t p_peer_id, const Dictionary &p_force_info);
	void _poll_network(double p_delta);
	void _poll_force_retries(double p_delta);
	Array _session_actions_array(const ClientSession &p_session) const;
	Dictionary _session_state_dict(const ClientSession &p_session) const;

protected:
	static void _bind_methods();
	void _notification(int p_what);

public:
	// Configuration
	void set_character_id(const String &p_id) { character_id = p_id; }
	String get_character_id() const { return character_id; }

	void set_character_display_name(const String &p_name) { character_display_name = p_name; }
	String get_character_display_name() const { return character_display_name; }

	void set_bind_host(const String &p_host) { bind_host = p_host; }
	String get_bind_host() const { return bind_host; }

	void set_listen_port(int p_port) { listen_port = CLAMP(p_port, 1, 65535); }
	int get_listen_port() const { return listen_port; }

	void set_auth_token(const String &p_token) { auth_token = p_token; }
	String get_auth_token() const { return auth_token; }

	void set_max_payload_bytes(int p_bytes) { max_payload_bytes = MAX(4096, p_bytes); }
	int get_max_payload_bytes() const { return max_payload_bytes; }

	void set_max_force_retries(int p_retries) { max_force_retries = MAX(0, p_retries); }
	int get_max_force_retries() const { return max_force_retries; }

	void set_force_retry_delay_sec(double p_sec) { force_retry_delay_sec = MAX(0.0, p_sec); }
	double get_force_retry_delay_sec() const { return force_retry_delay_sec; }

	void set_backend(const Ref<AIControllerBackend> &p_backend) { backend = p_backend; }
	Ref<AIControllerBackend> get_backend() const { return backend; }

	// Network lifecycle
	Error start_listening(int p_port = -1, const String &p_bind_host = "");
	void stop_listening();
	bool is_listening() const { return listening; }

	// Direct in-process client bridge
	int64_t attach_direct_client(AIControllerClient *p_client);
	void detach_direct_client(int64_t p_peer_id);
	void _receive_direct_message(int64_t p_peer_id, const Dictionary &p_message);

	// Server -> Client commands
	String dispatch_action(int64_t p_peer_id, const String &p_action_name, const Dictionary &p_data = Dictionary(), const String &p_custom_id = "");
	void request_reregister_all(int64_t p_peer_id);
	void request_graceful_shutdown(int64_t p_peer_id, bool p_wants_shutdown = true);
	void trigger_decision(int64_t p_peer_id);
	void inject_external_context(int64_t p_peer_id, const String &p_message, bool p_silent = false);

	// Inspection
	PackedInt64Array get_connected_peer_ids() const;
	Array get_peer_actions(int64_t p_peer_id) const;
	Dictionary get_peer_state(int64_t p_peer_id) const;
	bool is_peer_speech_active(int64_t p_peer_id) const;
	Dictionary get_status_dict() const;

	AIControllerServer();
	~AIControllerServer();
};
