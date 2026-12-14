/**************************************************************************/
/*  ai_action.h                                                           */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             BLAZIUM ENGINE                             */
/*                          https://blazium.app                           */
/**************************************************************************/

#pragma once

#include "core/object/gdvirtual.gen.h"
#include "core/object/ref_counted.h"
#include "core/variant/array.h"
#include "core/variant/callable.h"
#include "core/variant/dictionary.h"

// Validation outcome returned by AIAction::_validate_action().
class AIActionResult : public RefCounted {
	GDCLASS(AIActionResult, RefCounted);

	bool succeeded = false;
	String message;

protected:
	static void _bind_methods();

public:
	static Ref<AIActionResult> success(const String &p_message = "");
	static Ref<AIActionResult> failure(const String &p_message = "");

	bool is_success() const { return succeeded; }
	String get_message() const { return message; }

	AIActionResult() = default;
	AIActionResult(bool p_success, const String &p_message) :
			succeeded(p_success), message(p_message) {}
};

// Action definition that can either be subclassed via GDVIRTUAL overrides (Neuro SDK style)
// or constructed declaratively via AIAction::create(...) with Callables.
class AIAction : public RefCounted {
	GDCLASS(AIAction, RefCounted);

	String action_name;
	String action_description;
	Dictionary action_schema;
	Callable validate_callable;
	Callable execute_callable;

protected:
	static void _bind_methods();

	GDVIRTUAL0RC(String, _get_name);
	GDVIRTUAL0RC(String, _get_description);
	GDVIRTUAL0RC(Dictionary, _get_schema);
	GDVIRTUAL2R(Ref<AIActionResult>, _validate_action, Dictionary, Dictionary);
	GDVIRTUAL1(_execute_action, Dictionary);

public:
	static Ref<AIAction> create(const String &p_name, const String &p_description, const Dictionary &p_schema = Dictionary(), const Callable &p_validate = Callable(), const Callable &p_execute = Callable());

	// JSON Schema builder helpers.
	static Dictionary schema_object(const Dictionary &p_properties, const PackedStringArray &p_required = PackedStringArray());
	static Dictionary schema_string(const String &p_description = "");
	static Dictionary schema_enum(const Array &p_values, const String &p_description = "");
	static Dictionary schema_int(int64_t p_min = INT64_MIN, int64_t p_max = INT64_MAX, const String &p_description = "");
	static Dictionary schema_number(double p_min = -1e300, double p_max = 1e300, const String &p_description = "");
	static Dictionary schema_bool(const String &p_description = "");
	static Dictionary schema_array(const Dictionary &p_items_schema, const String &p_description = "");

	void set_action_name(const String &p_name) { action_name = p_name; }
	void set_action_description(const String &p_desc) { action_description = p_desc; }
	void set_action_schema(const Dictionary &p_schema) { action_schema = p_schema; }
	void set_validate_callable(const Callable &p_callable) { validate_callable = p_callable; }
	void set_execute_callable(const Callable &p_callable) { execute_callable = p_callable; }

	String get_action_name() const;
	String get_action_description() const;
	Dictionary get_action_schema() const;

	Ref<AIActionResult> validate_action(const Dictionary &p_data, const Dictionary &p_state);
	void execute_action(const Dictionary &p_state);

	Dictionary to_protocol_dict() const;

	AIAction() = default;
	~AIAction() = default;
};
