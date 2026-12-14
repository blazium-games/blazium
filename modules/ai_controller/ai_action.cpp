/**************************************************************************/
/*  ai_action.cpp                                                         */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             BLAZIUM ENGINE                             */
/*                          https://blazium.app                           */
/**************************************************************************/

#include "ai_action.h"

#include "core/object/class_db.h"

void AIActionResult::_bind_methods() {
	ClassDB::bind_static_method("AIActionResult", D_METHOD("success", "message"), &AIActionResult::success, DEFVAL(String()));
	ClassDB::bind_static_method("AIActionResult", D_METHOD("failure", "message"), &AIActionResult::failure, DEFVAL(String()));
	ClassDB::bind_method(D_METHOD("is_success"), &AIActionResult::is_success);
	ClassDB::bind_method(D_METHOD("get_message"), &AIActionResult::get_message);
}

Ref<AIActionResult> AIActionResult::success(const String &p_message) {
	Ref<AIActionResult> res;
	res.instantiate();
	res->succeeded = true;
	res->message = p_message;
	return res;
}

Ref<AIActionResult> AIActionResult::failure(const String &p_message) {
	Ref<AIActionResult> res;
	res.instantiate();
	res->succeeded = false;
	res->message = p_message;
	return res;
}

void AIAction::_bind_methods() {
	ClassDB::bind_static_method("AIAction", D_METHOD("create", "name", "description", "schema", "validate", "execute"), &AIAction::create, DEFVAL(Dictionary()), DEFVAL(Callable()), DEFVAL(Callable()));

	ClassDB::bind_static_method("AIAction", D_METHOD("schema_object", "properties", "required"), &AIAction::schema_object, DEFVAL(PackedStringArray()));
	ClassDB::bind_static_method("AIAction", D_METHOD("schema_string", "description"), &AIAction::schema_string, DEFVAL(String()));
	ClassDB::bind_static_method("AIAction", D_METHOD("schema_enum", "values", "description"), &AIAction::schema_enum, DEFVAL(String()));
	ClassDB::bind_static_method("AIAction", D_METHOD("schema_int", "min", "max", "description"), &AIAction::schema_int, DEFVAL(INT64_MIN), DEFVAL(INT64_MAX), DEFVAL(String()));
	ClassDB::bind_static_method("AIAction", D_METHOD("schema_number", "min", "max", "description"), &AIAction::schema_number, DEFVAL(-1e300), DEFVAL(1e300), DEFVAL(String()));
	ClassDB::bind_static_method("AIAction", D_METHOD("schema_bool", "description"), &AIAction::schema_bool, DEFVAL(String()));
	ClassDB::bind_static_method("AIAction", D_METHOD("schema_array", "items_schema", "description"), &AIAction::schema_array, DEFVAL(String()));

	ClassDB::bind_method(D_METHOD("set_action_name", "name"), &AIAction::set_action_name);
	ClassDB::bind_method(D_METHOD("get_action_name"), &AIAction::get_action_name);
	ClassDB::bind_method(D_METHOD("set_action_description", "description"), &AIAction::set_action_description);
	ClassDB::bind_method(D_METHOD("get_action_description"), &AIAction::get_action_description);
	ClassDB::bind_method(D_METHOD("set_action_schema", "schema"), &AIAction::set_action_schema);
	ClassDB::bind_method(D_METHOD("get_action_schema"), &AIAction::get_action_schema);
	ClassDB::bind_method(D_METHOD("set_validate_callable", "callable"), &AIAction::set_validate_callable);
	ClassDB::bind_method(D_METHOD("set_execute_callable", "callable"), &AIAction::set_execute_callable);

	ClassDB::bind_method(D_METHOD("validate_action", "data", "state"), &AIAction::validate_action);
	ClassDB::bind_method(D_METHOD("execute_action", "state"), &AIAction::execute_action);
	ClassDB::bind_method(D_METHOD("to_protocol_dict"), &AIAction::to_protocol_dict);

	GDVIRTUAL_BIND(_get_name);
	GDVIRTUAL_BIND(_get_description);
	GDVIRTUAL_BIND(_get_schema);
	GDVIRTUAL_BIND(_validate_action, "data", "state");
	GDVIRTUAL_BIND(_execute_action, "state");
}

Ref<AIAction> AIAction::create(const String &p_name, const String &p_description, const Dictionary &p_schema, const Callable &p_validate, const Callable &p_execute) {
	Ref<AIAction> act;
	act.instantiate();
	act->action_name = p_name;
	act->action_description = p_description;
	act->action_schema = p_schema;
	act->validate_callable = p_validate;
	act->execute_callable = p_execute;
	return act;
}

Dictionary AIAction::schema_object(const Dictionary &p_properties, const PackedStringArray &p_required) {
	Dictionary s;
	s["type"] = "object";
	s["properties"] = p_properties;
	if (!p_required.is_empty()) {
		Array req;
		for (int i = 0; i < p_required.size(); i++) {
			req.push_back(p_required[i]);
		}
		s["required"] = req;
	}
	return s;
}

Dictionary AIAction::schema_string(const String &p_description) {
	Dictionary s;
	s["type"] = "string";
	if (!p_description.is_empty()) {
		s["description"] = p_description;
	}
	return s;
}

Dictionary AIAction::schema_enum(const Array &p_values, const String &p_description) {
	Dictionary s;
	s["enum"] = p_values;
	if (!p_description.is_empty()) {
		s["description"] = p_description;
	}
	return s;
}

Dictionary AIAction::schema_int(int64_t p_min, int64_t p_max, const String &p_description) {
	Dictionary s;
	s["type"] = "integer";
	if (p_min != INT64_MIN) {
		s["minimum"] = p_min;
	}
	if (p_max != INT64_MAX) {
		s["maximum"] = p_max;
	}
	if (!p_description.is_empty()) {
		s["description"] = p_description;
	}
	return s;
}

Dictionary AIAction::schema_number(double p_min, double p_max, const String &p_description) {
	Dictionary s;
	s["type"] = "number";
	if (p_min > -1e299) {
		s["minimum"] = p_min;
	}
	if (p_max < 1e299) {
		s["maximum"] = p_max;
	}
	if (!p_description.is_empty()) {
		s["description"] = p_description;
	}
	return s;
}

Dictionary AIAction::schema_bool(const String &p_description) {
	Dictionary s;
	s["type"] = "boolean";
	if (!p_description.is_empty()) {
		s["description"] = p_description;
	}
	return s;
}

Dictionary AIAction::schema_array(const Dictionary &p_items_schema, const String &p_description) {
	Dictionary s;
	s["type"] = "array";
	if (!p_items_schema.is_empty()) {
		s["items"] = p_items_schema;
	}
	if (!p_description.is_empty()) {
		s["description"] = p_description;
	}
	return s;
}

String AIAction::get_action_name() const {
	String ret;
	if (GDVIRTUAL_CALL(_get_name, ret)) {
		return ret;
	}
	if (action_name.is_empty()) {
		ERR_PRINT("AIAction: action name is empty. Override _get_name() or set action_name via AIAction.create().");
	}
	return action_name;
}

String AIAction::get_action_description() const {
	String ret;
	if (GDVIRTUAL_CALL(_get_description, ret)) {
		return ret;
	}
	if (action_description.is_empty()) {
		ERR_PRINT(vformat("AIAction '%s': description is empty. Override _get_description() or set action_description.", action_name));
	}
	return action_description;
}

Dictionary AIAction::get_action_schema() const {
	Dictionary ret;
	if (GDVIRTUAL_CALL(_get_schema, ret)) {
		return ret;
	}
	return action_schema;
}

Ref<AIActionResult> AIAction::validate_action(const Dictionary &p_data, const Dictionary &p_state) {
	Ref<AIActionResult> ret;
	if (GDVIRTUAL_CALL(_validate_action, p_data, p_state, ret)) {
		if (ret.is_null()) {
			ERR_PRINT(vformat("AIAction '%s': _validate_action() returned null; treating as failure.", get_action_name()));
			return AIActionResult::failure("Validation returned null.");
		}
		return ret;
	}

	if (validate_callable.is_valid()) {
		Variant args[2] = { p_data, p_state };
		const Variant *argptrs[2] = { &args[0], &args[1] };
		Variant res;
		Callable::CallError ce;
		validate_callable.callp(argptrs, 2, res, ce);
		if (ce.error != Callable::CallError::CALL_OK) {
			return AIActionResult::failure(vformat("Validate callable error (%d).", ce.error));
		}
		if (res.get_type() == Variant::OBJECT) {
			Ref<AIActionResult> obj_res = res;
			if (obj_res.is_valid()) {
				return obj_res;
			}
		}
		if (res.get_type() == Variant::BOOL) {
			return bool(res) ? AIActionResult::success() : AIActionResult::failure("Action validation failed.");
		}
		if (res.get_type() == Variant::DICTIONARY) {
			Dictionary d = res;
			return bool(d.get("success", false)) ? AIActionResult::success(d.get("message", "")) : AIActionResult::failure(d.get("message", ""));
		}
		return AIActionResult::success();
	}

	// Default when no validator is provided: pass data through in state and succeed.
	Dictionary state = p_state;
	state["data"] = p_data;
	return AIActionResult::success();
}

void AIAction::execute_action(const Dictionary &p_state) {
	if (GDVIRTUAL_CALL(_execute_action, p_state)) {
		return;
	}
	if (execute_callable.is_valid()) {
		Variant args[1] = { p_state };
		const Variant *argptrs[1] = { &args[0] };
		Variant res;
		Callable::CallError ce;
		execute_callable.callp(argptrs, 1, res, ce);
		if (ce.error != Callable::CallError::CALL_OK) {
			ERR_PRINT(vformat("AIAction '%s': execute callable failed with error %d.", get_action_name(), ce.error));
		}
		return;
	}
	ERR_PRINT(vformat("AIAction '%s': neither _execute_action() nor execute_callable is implemented.", get_action_name()));
}

Dictionary AIAction::to_protocol_dict() const {
	Dictionary d;
	d["name"] = get_action_name();
	d["description"] = get_action_description();
	Dictionary schema = get_action_schema();
	if (!schema.is_empty()) {
		d["schema"] = schema;
	}
	return d;
}
