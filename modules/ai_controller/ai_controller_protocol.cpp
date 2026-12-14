/**************************************************************************/
/*  ai_controller_protocol.cpp                                            */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             BLAZIUM ENGINE                             */
/*                          https://blazium.app                           */
/**************************************************************************/

#include "ai_controller_protocol.h"

#include "core/io/json.h"
#include "core/object/class_db.h"
#include "core/templates/hash_set.h"

static String _gbnf_escape_literal(const String &p_str) {
	String out;
	for (int i = 0; i < p_str.length(); i++) {
		char32_t c = p_str[i];
		switch (c) {
			case '\\':
				out += "\\\\\\\\";
				break;
			case '"':
				out += "\\\\\\\"";
				break;
			case '\n':
				out += "\\\\n";
				break;
			case '\r':
				out += "\\\\r";
				break;
			case '\t':
				out += "\\\\t";
				break;
			default:
				out += String::chr(c);
				break;
		}
	}
	return out;
}

static String _gbnf_rule_id(const String &p_prefix, int &r_counter) {
	r_counter++;
	return p_prefix + "-" + itos(r_counter);
}

static String _schema_to_gbnf_rule(const Dictionary &p_schema, Vector<String> &r_rules, int &r_counter) {
	if (p_schema.is_empty()) {
		return "json-object";
	}

	if (p_schema.has("const")) {
		String rule_name = _gbnf_rule_id("const", r_counter);
		String lit = JSON::stringify(p_schema["const"]);
		r_rules.push_back(rule_name + " ::= \"" + _gbnf_escape_literal(lit) + "\"");
		return rule_name;
	}

	if (p_schema.has("enum") && p_schema["enum"].get_type() == Variant::ARRAY) {
		Array vals = p_schema["enum"];
		if (!vals.is_empty()) {
			String rule_name = _gbnf_rule_id("enum", r_counter);
			String body;
			for (int i = 0; i < vals.size(); i++) {
				if (i > 0) {
					body += " | ";
				}
				String lit = JSON::stringify(vals[i]);
				body += "\"" + _gbnf_escape_literal(lit) + "\"";
			}
			r_rules.push_back(rule_name + " ::= " + body);
			return rule_name;
		}
	}

	String type = p_schema.get("type", "");
	if (type == "string") {
		return "json-string";
	}
	if (type == "integer") {
		return "json-integer";
	}
	if (type == "number") {
		return "json-number";
	}
	if (type == "boolean") {
		return "json-boolean";
	}
	if (type == "null") {
		return "json-null";
	}
	if (type == "array") {
		String rule_name = _gbnf_rule_id("arr", r_counter);
		String item_rule = "json-value";
		if (p_schema.has("items") && p_schema["items"].get_type() == Variant::DICTIONARY) {
			item_rule = _schema_to_gbnf_rule(p_schema["items"], r_rules, r_counter);
		}
		r_rules.push_back(rule_name + " ::= \"[\" ws (" + item_rule + " (ws \",\" ws " + item_rule + ")*)? ws \"]\"");
		return rule_name;
	}

	if (type == "object" || p_schema.has("properties")) {
		Dictionary props = p_schema.get("properties", Dictionary());
		if (props.is_empty()) {
			return "json-object";
		}

		HashSet<String> required_set;
		if (p_schema.has("required") && p_schema["required"].get_type() == Variant::ARRAY) {
			Array req = p_schema["required"];
			for (int i = 0; i < req.size(); i++) {
				required_set.insert(String(req[i]));
			}
		}

		Array keys = props.keys();
		keys.sort();

		// Order required keys first, then optional keys, so grammar is compact and deterministic.
		Vector<String> ordered_keys;
		for (int i = 0; i < keys.size(); i++) {
			String k = keys[i];
			if (required_set.has(k)) {
				ordered_keys.push_back(k);
			}
		}
		for (int i = 0; i < keys.size(); i++) {
			String k = keys[i];
			if (!required_set.has(k)) {
				ordered_keys.push_back(k);
			}
		}

		String rule_name = _gbnf_rule_id("obj", r_counter);
		String expr = "\"{\" ws ";
		bool any_required_before = false;
		for (int i = 0; i < ordered_keys.size(); i++) {
			const String &k = ordered_keys[i];
			Dictionary prop_schema = props[k].get_type() == Variant::DICTIONARY ? Dictionary(props[k]) : Dictionary();
			String val_rule = _schema_to_gbnf_rule(prop_schema, r_rules, r_counter);
			String kv_expr = "\"\\\"" + _gbnf_escape_literal(k) + "\\\"\" ws \":\" ws " + val_rule;

			bool is_req = required_set.has(k);
			if (i == 0) {
				if (is_req) {
					expr += kv_expr;
					any_required_before = true;
				} else {
					expr += "(" + kv_expr + ")?";
				}
			} else {
				if (is_req) {
					expr += " ws \",\" ws " + kv_expr;
					any_required_before = true;
				} else if (any_required_before) {
					expr += " (ws \",\" ws " + kv_expr + ")?";
				} else {
					expr += " (ws \",\"? ws " + kv_expr + ")?";
				}
			}
		}
		expr += " ws \"}\"";
		r_rules.push_back(rule_name + " ::= " + expr);
		return rule_name;
	}

	return "json-value";
}

void AIControllerProtocol::_bind_methods() {
	BIND_ENUM_CONSTANT(PRIORITY_LOW);
	BIND_ENUM_CONSTANT(PRIORITY_MEDIUM);
	BIND_ENUM_CONSTANT(PRIORITY_HIGH);
	BIND_ENUM_CONSTANT(PRIORITY_CRITICAL);

	ClassDB::bind_static_method("AIControllerProtocol", D_METHOD("priority_to_string", "priority"), &AIControllerProtocol::priority_to_string);
	ClassDB::bind_static_method("AIControllerProtocol", D_METHOD("string_to_priority", "priority"), &AIControllerProtocol::string_to_priority);

	ClassDB::bind_static_method("AIControllerProtocol", D_METHOD("build_startup", "game"), &AIControllerProtocol::build_startup);
	ClassDB::bind_static_method("AIControllerProtocol", D_METHOD("build_context", "game", "message", "silent"), &AIControllerProtocol::build_context, DEFVAL(false));
	ClassDB::bind_static_method("AIControllerProtocol", D_METHOD("build_actions_register", "game", "actions"), &AIControllerProtocol::build_actions_register);
	ClassDB::bind_static_method("AIControllerProtocol", D_METHOD("build_actions_unregister", "game", "action_names"), &AIControllerProtocol::build_actions_unregister);
	ClassDB::bind_static_method("AIControllerProtocol", D_METHOD("build_actions_force", "game", "state", "query", "ephemeral_context", "action_names", "priority"), &AIControllerProtocol::build_actions_force, DEFVAL(PRIORITY_LOW));
	ClassDB::bind_static_method("AIControllerProtocol", D_METHOD("build_action_result", "game", "id", "success", "message"), &AIControllerProtocol::build_action_result, DEFVAL(String()));
	ClassDB::bind_static_method("AIControllerProtocol", D_METHOD("build_speech_started", "game", "speaker", "text"), &AIControllerProtocol::build_speech_started, DEFVAL(String()), DEFVAL(String()));
	ClassDB::bind_static_method("AIControllerProtocol", D_METHOD("build_speech_ended", "game"), &AIControllerProtocol::build_speech_ended);
	ClassDB::bind_static_method("AIControllerProtocol", D_METHOD("build_shutdown_ready", "game"), &AIControllerProtocol::build_shutdown_ready);

	ClassDB::bind_static_method("AIControllerProtocol", D_METHOD("build_action_invoke", "id", "name", "data", "encode_data_as_json_string"), &AIControllerProtocol::build_action_invoke, DEFVAL(Dictionary()), DEFVAL(true));
	ClassDB::bind_static_method("AIControllerProtocol", D_METHOD("build_reregister_all"), &AIControllerProtocol::build_reregister_all);
	ClassDB::bind_static_method("AIControllerProtocol", D_METHOD("build_shutdown_graceful", "wants_shutdown"), &AIControllerProtocol::build_shutdown_graceful);
	ClassDB::bind_static_method("AIControllerProtocol", D_METHOD("build_character_metadata", "character_id", "display_name"), &AIControllerProtocol::build_character_metadata);

	ClassDB::bind_static_method("AIControllerProtocol", D_METHOD("build_observation", "game", "observation", "agent_id"), &AIControllerProtocol::build_observation, DEFVAL(String()));
	ClassDB::bind_static_method("AIControllerProtocol", D_METHOD("build_episodic_event", "game", "event_type", "payload", "agent_id"), &AIControllerProtocol::build_episodic_event, DEFVAL(Dictionary()), DEFVAL(String()));
	ClassDB::bind_static_method("AIControllerProtocol", D_METHOD("build_vision_frame", "game", "vision_summary", "agent_id"), &AIControllerProtocol::build_vision_frame, DEFVAL(String()));

	ClassDB::bind_static_method("AIControllerProtocol", D_METHOD("encode_message", "message"), &AIControllerProtocol::encode_message);
	ClassDB::bind_static_method("AIControllerProtocol", D_METHOD("parse_message", "json_text"), &AIControllerProtocol::parse_message);
	ClassDB::bind_static_method("AIControllerProtocol", D_METHOD("parse_action_data", "raw_data"), &AIControllerProtocol::parse_action_data);

	ClassDB::bind_static_method("AIControllerProtocol", D_METHOD("validate_action_name", "name"), &AIControllerProtocol::validate_action_name);
	ClassDB::bind_static_method("AIControllerProtocol", D_METHOD("validate_action_schema", "schema", "strict_neuro"), &AIControllerProtocol::validate_action_schema, DEFVAL(false));
	ClassDB::bind_static_method("AIControllerProtocol", D_METHOD("validate_value_against_schema", "value", "schema"), &AIControllerProtocol::validate_value_against_schema);
	ClassDB::bind_static_method("AIControllerProtocol", D_METHOD("actions_to_gbnf", "actions", "allowed_names"), &AIControllerProtocol::actions_to_gbnf, DEFVAL(PackedStringArray()));
}

String AIControllerProtocol::priority_to_string(ForcePriority p_priority) {
	switch (p_priority) {
		case PRIORITY_LOW:
			return "low";
		case PRIORITY_MEDIUM:
			return "medium";
		case PRIORITY_HIGH:
			return "high";
		case PRIORITY_CRITICAL:
			return "critical";
	}
	return "low";
}

AIControllerProtocol::ForcePriority AIControllerProtocol::string_to_priority(const String &p_priority) {
	String lower = p_priority.to_lower().strip_edges();
	if (lower == "medium") {
		return PRIORITY_MEDIUM;
	}
	if (lower == "high") {
		return PRIORITY_HIGH;
	}
	if (lower == "critical") {
		return PRIORITY_CRITICAL;
	}
	return PRIORITY_LOW;
}

Dictionary AIControllerProtocol::build_startup(const String &p_game) {
	Dictionary msg;
	msg["command"] = "startup";
	msg["game"] = p_game;
	return msg;
}

Dictionary AIControllerProtocol::build_context(const String &p_game, const String &p_message, bool p_silent) {
	Dictionary data;
	data["message"] = p_message;
	data["silent"] = p_silent;

	Dictionary msg;
	msg["command"] = "context";
	msg["game"] = p_game;
	msg["data"] = data;
	return msg;
}

Dictionary AIControllerProtocol::build_actions_register(const String &p_game, const Array &p_actions) {
	Dictionary data;
	data["actions"] = p_actions;

	Dictionary msg;
	msg["command"] = "actions/register";
	msg["game"] = p_game;
	msg["data"] = data;
	return msg;
}

Dictionary AIControllerProtocol::build_actions_unregister(const String &p_game, const PackedStringArray &p_action_names) {
	Array names;
	for (int i = 0; i < p_action_names.size(); i++) {
		names.push_back(p_action_names[i]);
	}

	Dictionary data;
	data["action_names"] = names;

	Dictionary msg;
	msg["command"] = "actions/unregister";
	msg["game"] = p_game;
	msg["data"] = data;
	return msg;
}

Dictionary AIControllerProtocol::build_actions_force(const String &p_game, const String &p_state, const String &p_query, bool p_ephemeral_context, const PackedStringArray &p_action_names, ForcePriority p_priority) {
	Array names;
	for (int i = 0; i < p_action_names.size(); i++) {
		names.push_back(p_action_names[i]);
	}

	Dictionary data;
	if (!p_state.is_empty()) {
		data["state"] = p_state;
	}
	data["query"] = p_query;
	data["ephemeral_context"] = p_ephemeral_context;
	data["priority"] = priority_to_string(p_priority);
	data["action_names"] = names;

	Dictionary msg;
	msg["command"] = "actions/force";
	msg["game"] = p_game;
	msg["data"] = data;
	return msg;
}

Dictionary AIControllerProtocol::build_action_result(const String &p_game, const String &p_id, bool p_success, const String &p_message) {
	Dictionary data;
	data["id"] = p_id;
	data["success"] = p_success;
	if (!p_message.is_empty()) {
		data["message"] = p_message;
	}

	Dictionary msg;
	msg["command"] = "action/result";
	msg["game"] = p_game;
	msg["data"] = data;
	return msg;
}

Dictionary AIControllerProtocol::build_speech_started(const String &p_game, const String &p_speaker, const String &p_text) {
	Dictionary data;
	if (!p_speaker.is_empty()) {
		data["speaker"] = p_speaker;
	}
	if (!p_text.is_empty()) {
		data["text"] = p_text;
	}

	Dictionary msg;
	msg["command"] = "speech/started";
	msg["game"] = p_game;
	if (!data.is_empty()) {
		msg["data"] = data;
	}
	return msg;
}

Dictionary AIControllerProtocol::build_speech_ended(const String &p_game) {
	Dictionary msg;
	msg["command"] = "speech/ended";
	msg["game"] = p_game;
	return msg;
}

Dictionary AIControllerProtocol::build_shutdown_ready(const String &p_game) {
	Dictionary msg;
	msg["command"] = "shutdown/ready";
	msg["game"] = p_game;
	return msg;
}

Dictionary AIControllerProtocol::build_action_invoke(const String &p_id, const String &p_name, const Variant &p_data, bool p_encode_data_as_json_string) {
	Dictionary data;
	data["id"] = p_id;
	data["name"] = p_name;

	if (p_data.get_type() != Variant::NIL) {
		if (p_encode_data_as_json_string) {
			if (p_data.get_type() == Variant::STRING) {
				data["data"] = p_data;
			} else {
				data["data"] = JSON::stringify(p_data);
			}
		} else {
			data["data"] = p_data;
		}
	}

	Dictionary msg;
	msg["command"] = "action";
	msg["data"] = data;
	return msg;
}

Dictionary AIControllerProtocol::build_reregister_all() {
	Dictionary msg;
	msg["command"] = "actions/reregister_all";
	return msg;
}

Dictionary AIControllerProtocol::build_shutdown_graceful(bool p_wants_shutdown) {
	Dictionary data;
	data["wants_shutdown"] = p_wants_shutdown;

	Dictionary msg;
	msg["command"] = "shutdown/graceful";
	msg["data"] = data;
	return msg;
}

Dictionary AIControllerProtocol::build_character_metadata(const String &p_character_id, const String &p_display_name) {
	Dictionary data;
	data["character_id"] = p_character_id;
	data["character_display_name"] = p_display_name;

	Dictionary msg;
	msg["command"] = "character";
	msg["data"] = data;
	return msg;
}

Dictionary AIControllerProtocol::build_observation(const String &p_game, const Dictionary &p_observation, const String &p_agent_id) {
	Dictionary data;
	data["observation"] = p_observation;
	if (!p_agent_id.is_empty()) {
		data["agent_id"] = p_agent_id;
	}

	Dictionary msg;
	msg["command"] = "context/observation";
	msg["game"] = p_game;
	msg["data"] = data;
	return msg;
}

Dictionary AIControllerProtocol::build_episodic_event(const String &p_game, const String &p_event_type, const Dictionary &p_payload, const String &p_agent_id) {
	Dictionary data;
	data["event_type"] = p_event_type;
	data["payload"] = p_payload;
	if (!p_agent_id.is_empty()) {
		data["agent_id"] = p_agent_id;
	}

	Dictionary msg;
	msg["command"] = "context/event";
	msg["game"] = p_game;
	msg["data"] = data;
	return msg;
}

Dictionary AIControllerProtocol::build_vision_frame(const String &p_game, const Dictionary &p_vision_summary, const String &p_agent_id) {
	Dictionary data;
	data["vision"] = p_vision_summary;
	if (!p_agent_id.is_empty()) {
		data["agent_id"] = p_agent_id;
	}

	Dictionary msg;
	msg["command"] = "context/vision";
	msg["game"] = p_game;
	msg["data"] = data;
	return msg;
}

String AIControllerProtocol::encode_message(const Dictionary &p_message) {
	return JSON::stringify(p_message);
}

Dictionary AIControllerProtocol::parse_message(const String &p_json_text) {
	Dictionary out;
	out["ok"] = false;

	Ref<JSON> json;
	json.instantiate();
	Error err = json->parse(p_json_text);
	if (err != OK) {
		out["error"] = vformat("JSON parse error at line %d: %s", json->get_error_line(), json->get_error_message());
		return out;
	}

	Variant parsed = json->get_data();
	if (parsed.get_type() != Variant::DICTIONARY) {
		out["error"] = "Protocol message must be a JSON object.";
		return out;
	}

	Dictionary obj = parsed;
	if (!obj.has("command") || obj["command"].get_type() != Variant::STRING) {
		out["error"] = "Protocol message missing string 'command' field.";
		return out;
	}

	out["ok"] = true;
	out["command"] = String(obj["command"]);
	out["game"] = obj.has("game") ? String(obj["game"]) : String();
	out["data"] = obj.has("data") ? obj["data"] : Variant(Dictionary());
	out["raw"] = obj;
	return out;
}

Dictionary AIControllerProtocol::parse_action_data(const Variant &p_raw_data) {
	Dictionary out;
	out["ok"] = false;

	if (p_raw_data.get_type() == Variant::NIL) {
		out["ok"] = true;
		out["data"] = Dictionary();
		return out;
	}

	if (p_raw_data.get_type() == Variant::DICTIONARY) {
		out["ok"] = true;
		out["data"] = Dictionary(p_raw_data);
		return out;
	}

	if (p_raw_data.get_type() == Variant::STRING) {
		String text = String(p_raw_data).strip_edges();
		if (text.is_empty()) {
			out["ok"] = true;
			out["data"] = Dictionary();
			return out;
		}
		Ref<JSON> json;
		json.instantiate();
		Error err = json->parse(text);
		if (err != OK) {
			out["error"] = vformat("Invalid action data JSON: %s", json->get_error_message());
			return out;
		}
		Variant v = json->get_data();
		if (v.get_type() == Variant::NIL) {
			out["ok"] = true;
			out["data"] = Dictionary();
			return out;
		}
		if (v.get_type() != Variant::DICTIONARY) {
			out["error"] = "Action data JSON must decode to an object.";
			return out;
		}
		out["ok"] = true;
		out["data"] = Dictionary(v);
		return out;
	}

	out["error"] = "Action data must be a JSON string, Dictionary, or null.";
	return out;
}

bool AIControllerProtocol::validate_action_name(const String &p_name) {
	if (p_name.is_empty() || p_name.length() > 64) {
		return false;
	}
	for (int i = 0; i < p_name.length(); i++) {
		char32_t c = p_name[i];
		bool ok = (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '-';
		if (!ok) {
			return false;
		}
	}
	return true;
}

static void _check_schema_recursive(const Dictionary &p_schema, bool p_strict_neuro, const String &p_path, Array &r_errors) {
	if (p_strict_neuro) {
		static const char *forbidden[] = { "$ref", "$defs", "definitions", "oneOf", "anyOf", "allOf", "not", "patternProperties", "additionalProperties", nullptr };
		for (int i = 0; forbidden[i] != nullptr; i++) {
			if (p_schema.has(forbidden[i])) {
				r_errors.push_back(vformat("%s: keyword '%s' is not supported in strict Neuro mode.", p_path, forbidden[i]));
			}
		}
	}

	if (p_schema.has("properties") && p_schema["properties"].get_type() == Variant::DICTIONARY) {
		Dictionary props = p_schema["properties"];
		Array keys = props.keys();
		for (int i = 0; i < keys.size(); i++) {
			String k = keys[i];
			if (props[k].get_type() == Variant::DICTIONARY) {
				_check_schema_recursive(props[k], p_strict_neuro, p_path + "." + k, r_errors);
			}
		}
	}

	if (p_schema.has("items") && p_schema["items"].get_type() == Variant::DICTIONARY) {
		_check_schema_recursive(p_schema["items"], p_strict_neuro, p_path + "[]", r_errors);
	}
}

Dictionary AIControllerProtocol::validate_action_schema(const Dictionary &p_schema, bool p_strict_neuro) {
	Dictionary out;
	Array errors;
	if (!p_schema.is_empty()) {
		_check_schema_recursive(p_schema, p_strict_neuro, "$", errors);
	}
	out["valid"] = errors.is_empty();
	out["errors"] = errors;
	return out;
}

Dictionary AIControllerProtocol::validate_value_against_schema(const Variant &p_value, const Dictionary &p_schema) {
	Dictionary out;
	out["valid"] = true;

	if (p_schema.is_empty()) {
		return out;
	}

	if (p_schema.has("const")) {
		if (p_value != p_schema["const"]) {
			out["valid"] = false;
			out["error"] = "Value does not match const constraint.";
			return out;
		}
	}

	if (p_schema.has("enum") && p_schema["enum"].get_type() == Variant::ARRAY) {
		Array allowed = p_schema["enum"];
		bool found = false;
		for (int i = 0; i < allowed.size(); i++) {
			if (allowed[i] == p_value) {
				found = true;
				break;
			}
		}
		if (!found) {
			out["valid"] = false;
			out["error"] = "Value is not in allowed enum list.";
			return out;
		}
	}

	String type = p_schema.get("type", "");
	if (type == "string") {
		if (p_value.get_type() != Variant::STRING) {
			out["valid"] = false;
			out["error"] = "Expected string.";
			return out;
		}
		String s = p_value;
		if (p_schema.has("minLength") && s.length() < int(p_schema["minLength"])) {
			out["valid"] = false;
			out["error"] = "String shorter than minLength.";
			return out;
		}
		if (p_schema.has("maxLength") && s.length() > int(p_schema["maxLength"])) {
			out["valid"] = false;
			out["error"] = "String longer than maxLength.";
			return out;
		}
	} else if (type == "integer") {
		bool is_int = (p_value.get_type() == Variant::INT);
		if (!is_int && p_value.get_type() == Variant::FLOAT) {
			double d = p_value;
			is_int = (Math::floor(d) == d);
		}
		if (!is_int) {
			out["valid"] = false;
			out["error"] = "Expected integer.";
			return out;
		}
		double d = p_value;
		if (p_schema.has("minimum") && d < double(p_schema["minimum"])) {
			out["valid"] = false;
			out["error"] = "Integer below minimum.";
			return out;
		}
		if (p_schema.has("maximum") && d > double(p_schema["maximum"])) {
			out["valid"] = false;
			out["error"] = "Integer above maximum.";
			return out;
		}
	} else if (type == "number") {
		if (p_value.get_type() != Variant::INT && p_value.get_type() != Variant::FLOAT) {
			out["valid"] = false;
			out["error"] = "Expected number.";
			return out;
		}
		double d = p_value;
		if (p_schema.has("minimum") && d < double(p_schema["minimum"])) {
			out["valid"] = false;
			out["error"] = "Number below minimum.";
			return out;
		}
		if (p_schema.has("maximum") && d > double(p_schema["maximum"])) {
			out["valid"] = false;
			out["error"] = "Number above maximum.";
			return out;
		}
	} else if (type == "boolean") {
		if (p_value.get_type() != Variant::BOOL) {
			out["valid"] = false;
			out["error"] = "Expected boolean.";
			return out;
		}
	} else if (type == "null") {
		if (p_value.get_type() != Variant::NIL) {
			out["valid"] = false;
			out["error"] = "Expected null.";
			return out;
		}
	} else if (type == "array") {
		if (p_value.get_type() != Variant::ARRAY) {
			out["valid"] = false;
			out["error"] = "Expected array.";
			return out;
		}
		Array arr = p_value;
		if (p_schema.has("minItems") && arr.size() < int(p_schema["minItems"])) {
			out["valid"] = false;
			out["error"] = "Array has fewer than minItems.";
			return out;
		}
		if (p_schema.has("maxItems") && arr.size() > int(p_schema["maxItems"])) {
			out["valid"] = false;
			out["error"] = "Array has more than maxItems.";
			return out;
		}
		if (p_schema.has("items") && p_schema["items"].get_type() == Variant::DICTIONARY) {
			Dictionary item_schema = p_schema["items"];
			for (int i = 0; i < arr.size(); i++) {
				Dictionary r = validate_value_against_schema(arr[i], item_schema);
				if (!bool(r["valid"])) {
					return r;
				}
			}
		}
	} else if (type == "object" || p_schema.has("properties")) {
		if (p_value.get_type() != Variant::DICTIONARY) {
			out["valid"] = false;
			out["error"] = "Expected object.";
			return out;
		}
		Dictionary dict = p_value;
		if (p_schema.has("required") && p_schema["required"].get_type() == Variant::ARRAY) {
			Array req = p_schema["required"];
			for (int i = 0; i < req.size(); i++) {
				String k = req[i];
				if (!dict.has(k)) {
					out["valid"] = false;
					out["error"] = vformat("Missing required property '%s'.", k);
					return out;
				}
			}
		}
		if (p_schema.has("properties") && p_schema["properties"].get_type() == Variant::DICTIONARY) {
			Dictionary props = p_schema["properties"];
			Array keys = dict.keys();
			for (int i = 0; i < keys.size(); i++) {
				String k = keys[i];
				if (props.has(k) && props[k].get_type() == Variant::DICTIONARY) {
					Dictionary r = validate_value_against_schema(dict[k], props[k]);
					if (!bool(r["valid"])) {
						out["valid"] = false;
						out["error"] = vformat("Property '%s': %s", k, String(r["error"]));
						return out;
					}
				}
			}
		}
	}

	return out;
}

String AIControllerProtocol::actions_to_gbnf(const Array &p_actions, const PackedStringArray &p_allowed_names) {
	HashSet<String> allowed_set;
	for (int i = 0; i < p_allowed_names.size(); i++) {
		allowed_set.insert(p_allowed_names[i]);
	}

	Vector<String> rules;
	Vector<String> alternatives;
	int counter = 0;

	for (int i = 0; i < p_actions.size(); i++) {
		if (p_actions[i].get_type() != Variant::DICTIONARY) {
			continue;
		}
		Dictionary act = p_actions[i];
		String name = act.get("name", "");
		if (name.is_empty()) {
			continue;
		}
		if (!allowed_set.is_empty() && !allowed_set.has(name)) {
			continue;
		}

		Dictionary schema = act.get("schema", Dictionary());
		String data_rule = _schema_to_gbnf_rule(schema, rules, counter);
		String alt_rule = _gbnf_rule_id("act", counter);
		rules.push_back(alt_rule + " ::= \"{\" ws \"\\\"action\\\"\" ws \":\" ws \"\\\"" + _gbnf_escape_literal(name) + "\\\"\" ws \",\" ws \"\\\"data\\\"\" ws \":\" ws " + data_rule + " ws \"}\"");
		alternatives.push_back(alt_rule);
	}

	if (alternatives.is_empty()) {
		return String();
	}

	String out = "root ::= ";
	for (int i = 0; i < alternatives.size(); i++) {
		if (i > 0) {
			out += " | ";
		}
		out += alternatives[i];
	}
	out += "\n";

	for (int i = 0; i < rules.size(); i++) {
		out += rules[i] + "\n";
	}

	// Standard JSON primitives for GBNF.
	out +=
			"ws ::= [ \\t\\n\\r]*\n"
			"json-value ::= json-object | json-array | json-string | json-number | json-boolean | json-null\n"
			"json-object ::= \"{\" ws (json-string ws \":\" ws json-value (ws \",\" ws json-string ws \":\" ws json-value)*)? ws \"}\"\n"
			"json-array ::= \"[\" ws (json-value (ws \",\" ws json-value)*)? ws \"]\"\n"
			"json-string ::= \"\\\"\" ([^\"\\\\\\x00-\\x1F] | \"\\\\\" ([\"\\\\/bfnrt] | \"u\" [0-9a-fA-F]{4}))* \"\\\"\"\n"
			"json-integer ::= \"-\"? (\"0\" | [1-9] [0-9]*)\n"
			"json-number ::= json-integer (\".\" [0-9]+)? ([eE] [+-]? [0-9]+)?\n"
			"json-boolean ::= \"true\" | \"false\"\n"
			"json-null ::= \"null\"\n";

	return out;
}
