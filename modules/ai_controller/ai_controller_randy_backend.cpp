/**************************************************************************/
/*  ai_controller_randy_backend.cpp                                       */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             BLAZIUM ENGINE                             */
/*                          https://blazium.app                           */
/**************************************************************************/

#include "ai_controller_randy_backend.h"

#include "core/object/class_db.h"
#include "core/templates/hash_set.h"

void AIControllerRandyBackend::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_seed", "seed"), &AIControllerRandyBackend::set_seed);
	ClassDB::bind_method(D_METHOD("get_seed"), &AIControllerRandyBackend::get_seed);
	ClassDB::bind_method(D_METHOD("generate_sample_for_schema", "schema"), &AIControllerRandyBackend::generate_sample_for_schema);

	ADD_PROPERTY(PropertyInfo(Variant::INT, "seed"), "set_seed", "get_seed");
}

void AIControllerRandyBackend::set_seed(int64_t p_seed) {
	seed_value = p_seed;
	if (rng.is_valid()) {
		rng->set_seed(static_cast<uint64_t>(p_seed));
	}
}

Variant AIControllerRandyBackend::_synthesize_value(const Dictionary &p_schema, int p_depth) {
	if (p_schema.is_empty() || p_depth > 6) {
		return Dictionary();
	}

	if (p_schema.has("const")) {
		return p_schema["const"];
	}

	if (p_schema.has("enum") && p_schema["enum"].get_type() == Variant::ARRAY) {
		Array vals = p_schema["enum"];
		if (!vals.is_empty()) {
			int idx = rng->randi_range(0, vals.size() - 1);
			return vals[idx];
		}
	}

	String type = p_schema.get("type", "");
	if (type == "boolean") {
		return rng->randi_range(0, 1) == 1;
	}
	if (type == "null") {
		return Variant();
	}
	if (type == "integer") {
		int64_t lo = p_schema.has("minimum") ? int64_t(p_schema["minimum"]) : 0;
		int64_t hi = p_schema.has("maximum") ? int64_t(p_schema["maximum"]) : MAX(lo, lo + 10);
		if (hi < lo) {
			hi = lo;
		}
		return rng->randi_range(static_cast<int>(lo), static_cast<int>(hi));
	}
	if (type == "number") {
		double lo = p_schema.has("minimum") ? double(p_schema["minimum"]) : 0.0;
		double hi = p_schema.has("maximum") ? double(p_schema["maximum"]) : MAX(lo, lo + 10.0);
		return rng->randf_range(static_cast<float>(lo), static_cast<float>(hi));
	}
	if (type == "string") {
		int min_len = p_schema.has("minLength") ? MAX(1, int(p_schema["minLength"])) : 4;
		int max_len = p_schema.has("maxLength") ? MAX(min_len, int(p_schema["maxLength"])) : MAX(min_len, 12);
		int target_len = rng->randi_range(min_len, MIN(max_len, 32));
		String s;
		for (int i = 0; i < target_len; i++) {
			s += String::chr('a' + rng->randi_range(0, 25));
		}
		return s;
	}
	if (type == "array") {
		Array arr;
		int min_items = p_schema.has("minItems") ? MAX(0, int(p_schema["minItems"])) : 1;
		int max_items = p_schema.has("maxItems") ? MAX(min_items, int(p_schema["maxItems"])) : MAX(min_items, 3);
		int count = rng->randi_range(min_items, MIN(max_items, 5));
		Dictionary item_schema = p_schema.has("items") && p_schema["items"].get_type() == Variant::DICTIONARY ? Dictionary(p_schema["items"]) : Dictionary();
		for (int i = 0; i < count; i++) {
			arr.push_back(_synthesize_value(item_schema, p_depth + 1));
		}
		return arr;
	}

	if (type == "object" || p_schema.has("properties")) {
		Dictionary obj;
		Dictionary props = p_schema.get("properties", Dictionary());
		HashSet<String> req_set;
		if (p_schema.has("required") && p_schema["required"].get_type() == Variant::ARRAY) {
			Array req = p_schema["required"];
			for (int i = 0; i < req.size(); i++) {
				req_set.insert(String(req[i]));
			}
		}

		Array keys = props.keys();
		for (int i = 0; i < keys.size(); i++) {
			String k = keys[i];
			bool include = req_set.has(k) || (rng->randi_range(0, 1) == 1);
			if (!include) {
				continue;
			}
			Dictionary prop_schema = props[k].get_type() == Variant::DICTIONARY ? Dictionary(props[k]) : Dictionary();
			obj[k] = _synthesize_value(prop_schema, p_depth + 1);
		}
		return obj;
	}

	return Dictionary();
}

Variant AIControllerRandyBackend::generate_sample_for_schema(const Dictionary &p_schema) {
	return _synthesize_value(p_schema, 0);
}

Dictionary AIControllerRandyBackend::decide_action(AIControllerServer *p_server, int64_t p_peer_id, const Dictionary &p_game_state, const Array &p_actions, const Dictionary &p_force_info) {
	(void)p_server;
	(void)p_peer_id;
	(void)p_game_state;

	if (p_actions.is_empty()) {
		return Dictionary();
	}

	HashSet<String> forced_set;
	if (p_force_info.has("action_names") && p_force_info["action_names"].get_type() == Variant::ARRAY) {
		Array fn = p_force_info["action_names"];
		for (int i = 0; i < fn.size(); i++) {
			forced_set.insert(String(fn[i]));
		}
	}

	Vector<Dictionary> candidates;
	for (int i = 0; i < p_actions.size(); i++) {
		if (p_actions[i].get_type() != Variant::DICTIONARY) {
			continue;
		}
		Dictionary act = p_actions[i];
		String name = act.get("name", "");
		if (name.is_empty()) {
			continue;
		}
		if (!forced_set.is_empty() && !forced_set.has(name)) {
			continue;
		}
		candidates.push_back(act);
	}

	if (candidates.is_empty()) {
		return Dictionary();
	}

	int pick = rng->randi_range(0, candidates.size() - 1);
	const Dictionary &chosen = candidates[pick];

	Dictionary decision;
	decision["action"] = chosen.get("name", "");
	Dictionary schema = chosen.get("schema", Dictionary());
	if (!schema.is_empty()) {
		Variant generated = _synthesize_value(schema, 0);
		decision["data"] = generated.get_type() == Variant::DICTIONARY ? Dictionary(generated) : Dictionary();
	} else {
		decision["data"] = Dictionary();
	}
	return decision;
}

AIControllerRandyBackend::AIControllerRandyBackend() {
	rng.instantiate();
	rng->randomize();
}
