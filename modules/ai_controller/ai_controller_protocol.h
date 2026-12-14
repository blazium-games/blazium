/**************************************************************************/
/*  ai_controller_protocol.h                                              */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             BLAZIUM ENGINE                             */
/*                          https://blazium.app                           */
/**************************************************************************/

#pragma once

#include "core/object/ref_counted.h"
#include "core/variant/array.h"
#include "core/variant/dictionary.h"
#include "core/variant/typed_array.h"

// Wire codec, JSON Schema validator, and JSON-Schema-to-GBNF converter for the
// VedalAI Neuro Game API and generic AIController extension envelopes.
class AIControllerProtocol : public RefCounted {
	GDCLASS(AIControllerProtocol, RefCounted);

public:
	enum ForcePriority {
		PRIORITY_LOW = 0,
		PRIORITY_MEDIUM = 1,
		PRIORITY_HIGH = 2,
		PRIORITY_CRITICAL = 3,
	};

protected:
	static void _bind_methods();

public:
	static String priority_to_string(ForcePriority p_priority);
	static ForcePriority string_to_priority(const String &p_priority);

	// Client -> Server (Neuro Game API v1)
	static Dictionary build_startup(const String &p_game);
	static Dictionary build_context(const String &p_game, const String &p_message, bool p_silent = false);
	static Dictionary build_actions_register(const String &p_game, const Array &p_actions);
	static Dictionary build_actions_unregister(const String &p_game, const PackedStringArray &p_action_names);
	static Dictionary build_actions_force(const String &p_game, const String &p_state, const String &p_query, bool p_ephemeral_context, const PackedStringArray &p_action_names, ForcePriority p_priority = PRIORITY_LOW);
	static Dictionary build_action_result(const String &p_game, const String &p_id, bool p_success, const String &p_message = "");
	static Dictionary build_speech_started(const String &p_game, const String &p_speaker = "", const String &p_text = "");
	static Dictionary build_speech_ended(const String &p_game);
	static Dictionary build_shutdown_ready(const String &p_game);

	// Server -> Client (Neuro Game API v1)
	static Dictionary build_action_invoke(const String &p_id, const String &p_name, const Variant &p_data = Dictionary(), bool p_encode_data_as_json_string = true);
	static Dictionary build_reregister_all();
	static Dictionary build_shutdown_graceful(bool p_wants_shutdown);
	static Dictionary build_character_metadata(const String &p_character_id, const String &p_display_name);

	// Generic AIController extensions (ignored by strict Neuro servers)
	static Dictionary build_observation(const String &p_game, const Dictionary &p_observation, const String &p_agent_id = "");
	static Dictionary build_episodic_event(const String &p_game, const String &p_event_type, const Dictionary &p_payload = Dictionary(), const String &p_agent_id = "");
	static Dictionary build_vision_frame(const String &p_game, const Dictionary &p_vision_summary, const String &p_agent_id = "");

	// Parsing & validation
	static String encode_message(const Dictionary &p_message);
	static Dictionary parse_message(const String &p_json_text);
	static Dictionary parse_action_data(const Variant &p_raw_data);

	static bool validate_action_name(const String &p_name);
	static Dictionary validate_action_schema(const Dictionary &p_schema, bool p_strict_neuro = false);
	static Dictionary validate_value_against_schema(const Variant &p_value, const Dictionary &p_schema);

	// Constrained tool-calling grammar generation for LlamaCppSession
	static String actions_to_gbnf(const Array &p_actions, const PackedStringArray &p_allowed_names = PackedStringArray());
};

VARIANT_ENUM_CAST(AIControllerProtocol::ForcePriority);
