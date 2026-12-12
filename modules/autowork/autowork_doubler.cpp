/**************************************************************************/
/*  autowork_doubler.cpp                                                  */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             BLAZIUM ENGINE                             */
/*                          https://blazium.app                           */
/**************************************************************************/
/* Copyright (c) 2024-present Blazium Engine contributors.                */
/*                                                                        */
/* Permission is hereby granted, free of charge, to any person obtaining  */
/* a copy of this software and associated documentation files (the        */
/* "Software"), to deal in the Software without restriction, including    */
/* without limitation the rights to use, copy, modify, merge, publish,    */
/* distribute, sublicense, and/or sell copies of the Software, and to     */
/* permit persons to whom the Software is furnished to do so, subject to  */
/* the following conditions:                                              */
/*                                                                        */
/* The above copyright notice and this permission notice shall be         */
/* included in all copies or substantial portions of the Software.        */
/*                                                                        */
/* THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,        */
/* EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF     */
/* MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. */
/* IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY   */
/* CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT,   */
/* TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE      */
/* SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.                 */
/**************************************************************************/

#include "autowork_doubler.h"
#include "autowork_spy.h"
#include "autowork_stubber.h"
#include "core/config/project_settings.h"
#include "core/io/resource_loader.h"
#include "core/object/class_db.h"
#include "core/templates/hash_set.h"
#include "modules/gdscript/gdscript.h"
#include "scene/resources/packed_scene.h"

void AutoworkDoubler::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_spy", "spy"), &AutoworkDoubler::set_spy);
	ClassDB::bind_method(D_METHOD("set_stubber", "stubber"), &AutoworkDoubler::set_stubber);
	ClassDB::bind_method(D_METHOD("double_script", "path", "call_real"), &AutoworkDoubler::double_script, DEFVAL(false));
	ClassDB::bind_method(D_METHOD("double_scene", "path"), &AutoworkDoubler::double_scene);
	ClassDB::bind_method(D_METHOD("set_include_native", "include"), &AutoworkDoubler::set_include_native);
}

AutoworkDoubler::AutoworkDoubler() {
}

AutoworkDoubler::~AutoworkDoubler() {
}

void AutoworkDoubler::set_spy(const Ref<AutoworkSpy> &p_spy) {
	spy = p_spy;
}

void AutoworkDoubler::set_stubber(const Ref<AutoworkStubber> &p_stubber) {
	stubber = p_stubber;
}

static String _get_default_val_str(const Variant &p_val);

void AutoworkDoubler::set_include_native(bool p_include) {
	include_native = p_include;
}

String AutoworkDoubler::_wire_header(bool p_call_real) const {
	ObjectID spy_id = spy.is_valid() ? spy->get_instance_id() : ObjectID();
	ObjectID stub_id = stubber.is_valid() ? stubber->get_instance_id() : ObjectID();
	String header;
	header += "var __autowork_spy = instance_from_id(" + uitos((uint64_t)spy_id) + ")\n";
	header += "var __autowork_stubber = instance_from_id(" + uitos((uint64_t)stub_id) + ")\n";
	header += String("var __autowork_call_real = ") + (p_call_real ? "true" : "false") + "\n\n";
	return header;
}

void AutoworkDoubler::_append_method(String &r_source, const MethodInfo &p_method) const {
	String sig = "func " + String(p_method.name) + "(";
	String call_args = "[";
	String super_args;

	int default_arg_start = p_method.arguments.size() - p_method.default_arguments.size();
	for (int i = 0; i < p_method.arguments.size(); i++) {
		if (i > 0) {
			sig += ", ";
			call_args += ", ";
			super_args += ", ";
		}
		String arg_name = p_method.arguments[i].name;
		if (arg_name.is_empty() || !arg_name.is_valid_identifier()) {
			arg_name = "arg" + itos(i);
		}
		sig += arg_name;
		call_args += arg_name;
		super_args += arg_name;
		if (i >= default_arg_start) {
			sig += " = " + _get_default_val_str(p_method.default_arguments[i - default_arg_start]);
		}
	}
	sig += "):\n";
	call_args += "]";

	r_source += sig;
	r_source += "\tif __autowork_spy:\n";
	r_source += "\t\t__autowork_spy.add_call(self, \"" + String(p_method.name) + "\", " + call_args + ")\n";
	r_source += "\tif __autowork_stubber and __autowork_stubber.should_call_super(self, \"" + String(p_method.name) + "\", " + call_args + "):\n";
	r_source += "\t\treturn super(" + super_args + ")\n";
	r_source += "\tif __autowork_stubber and __autowork_stubber.has_return(self, \"" + String(p_method.name) + "\", " + call_args + "):\n";
	r_source += "\t\treturn __autowork_stubber.get_return(self, \"" + String(p_method.name) + "\", " + call_args + ")\n";
	r_source += "\tif __autowork_call_real:\n";
	r_source += "\t\treturn super(" + super_args + ")\n";
	r_source += "\treturn null\n\n";
}

Variant AutoworkDoubler::_compile_double(const String &p_extends, const List<MethodInfo> &p_methods, bool p_call_real, const String &p_label) {
	String source_code = "extends " + p_extends + "\n\n";
	source_code += _wire_header(p_call_real);
	for (const MethodInfo &mi : p_methods) {
		if (String(mi.name).begins_with("@") || mi.name == StringName("_init")) {
			continue;
		}
		_append_method(source_code, mi);
	}

	Ref<GDScript> doubled;
	doubled.instantiate();
	doubled->set_source_code(source_code);
	Error err = doubled->reload();
	if (err != OK) {
		ERR_FAIL_V_MSG(Variant(), "Failed to compile doubled script for: " + p_label);
	}
	return doubled;
}

// Helper to stringify variants into GDScript literals
static String _get_default_val_str(const Variant &p_val) {
	if (p_val.get_type() == Variant::STRING || p_val.get_type() == Variant::STRING_NAME) {
		return "\"" + p_val.operator String().replace("\"", "\\\"") + "\"";
	} else if (p_val.get_type() == Variant::NIL) {
		return "null";
	} else {
		return p_val.operator String();
	}
}

Variant AutoworkDoubler::double_script(const String &p_path, bool p_call_real) {
	Ref<Script> base_script = ResourceLoader::load(p_path);
	if (base_script.is_null()) {
		ERR_FAIL_V_MSG(Variant(), "Could not load script for doubling: " + p_path);
	}
	Ref<GDScript> gd_script = base_script;
	if (gd_script.is_null()) {
		ERR_FAIL_V_MSG(Variant(), "Only GDScript is supported for doubling currently: " + p_path);
	}

	List<MethodInfo> methods;
	gd_script->get_script_method_list(&methods);
	HashSet<StringName> present;
	for (const MethodInfo &mi : methods) {
		present.insert(mi.name);
	}
	if (include_native) {
		StringName native = gd_script->get_instance_base_type();
		if (native != StringName() && ClassDB::class_exists(native)) {
			List<MethodInfo> native_methods;
			ClassDB::get_method_list(native, &native_methods, true);
			for (const MethodInfo &mi : native_methods) {
				if (present.has(mi.name) || String(mi.name).begins_with("_")) {
					continue;
				}
				methods.push_back(mi);
				present.insert(mi.name);
			}
		}
	}
	return _compile_double("\"" + p_path + "\"", methods, p_call_real, p_path);
}

Variant AutoworkDoubler::double_scene(const String &p_path) {
	Ref<PackedScene> scene = ResourceLoader::load(p_path);
	if (scene.is_null()) {
		ERR_FAIL_V_MSG(Variant(), "Could not load scene for doubling: " + p_path);
	}
	Node *root = scene->instantiate();
	if (!root) {
		ERR_FAIL_V_MSG(Variant(), "Could not instantiate scene for doubling: " + p_path);
	}
	Ref<Script> root_script = root->get_script();
	String script_path = root_script.is_valid() ? root_script->get_path() : String();
	memdelete(root);
	if (script_path.is_empty()) {
		ERR_FAIL_V_MSG(Variant(), "Scene root has no script path to double: " + p_path);
	}
	Variant doubled_script = double_script(script_path, false);
	if (doubled_script.get_type() == Variant::NIL) {
		return Variant();
	}
	Node *doubled_root = scene->instantiate();
	doubled_root->set_script(doubled_script);
	Ref<PackedScene> packed;
	packed.instantiate();
	Error err = packed->pack(doubled_root);
	memdelete(doubled_root);
	if (err != OK) {
		ERR_FAIL_V_MSG(Variant(), "Could not pack doubled scene: " + p_path);
	}
	return packed;
}
