/**************************************************************************/
/*  test_cocos_importer.h                                                 */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             BLAZIUM ENGINE                             */
/*                          https://blazium.app                           */
/**************************************************************************/
/* Copyright (c) 2024-present Blazium Engine contributors.                */
/* Copyright (c) 2014-present Godot Engine contributors (see AUTHORS.md). */
/* Copyright (c) 2007-2014 Juan Linietsky, Ariel Manzur.                  */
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

#pragma once

#include "tests/test_macros.h"

#include "modules/modules_enabled.gen.h"

#ifdef TOOLS_ENABLED

#include "../cocos_animation.h"
#include "../cocos_asset_db.h"
#include "../cocos_project_converter.h"
#include "../cocos_scene_builder.h"
#include "../cocos_script.h"
#include "../cocos_uuid.h"

#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/json.h"
#include "scene/2d/physics/collision_shape_2d.h"
#include "scene/2d/physics/joints/pin_joint_2d.h"
#include "scene/2d/physics/rigid_body_2d.h"
#include "scene/2d/physics/static_body_2d.h"
#include "scene/3d/camera_3d.h"
#include "scene/gui/button.h"
#include "scene/resources/physics_material.h"
#include "scene/resources/style_box_texture.h"
#include "tests/test_utils.h"

#ifdef MODULE_GDSCRIPT_ENABLED
#include "modules/gdscript/gdscript.h"
#endif

namespace TestCocosImporter {

inline void write_text(const String &p_path, const String &p_text) {
	DirAccess::make_dir_recursive_absolute(p_path.get_base_dir());
	Ref<FileAccess> f = FileAccess::open(p_path, FileAccess::WRITE);
	REQUIRE(f.is_valid());
	f->store_string(p_text);
}

inline String fresh_dir(const String &p_name) {
	const String dir = TestUtils::get_temp_path("cocos_importer/" + p_name);
	Ref<DirAccess> da = DirAccess::open(dir);
	if (da.is_valid()) {
		da->erase_contents_recursive();
	}
	DirAccess::make_dir_recursive_absolute(dir);
	return dir;
}

inline String translate(const String &p_ts, const String &p_name = "Probe") {
	CocosScript::Stats stats;
	String class_name;
	return CocosScript::translate(p_ts, "/project/assets/" + p_name + ".ts", HashMap<String, CocosScript::PropertyHint>(), stats, class_name);
}

inline String method(const String &p_body) {
	return translate("import { Component, Node, Vec3 } from 'cc';\nexport class Probe extends Component {\n" + p_body + "\n}\n");
}

#ifdef MODULE_GDSCRIPT_ENABLED
// Runs run() of a translated component, with the real runtime helper.
inline Variant run(const String &p_body) {
	GDScriptLanguage::get_singleton()->init();
	const String dir = fresh_dir("run");
	const String helper = dir.path_join("cc.gd");
	String helper_code = CocosScript::helper_source().replace(CocosScript::helper_path(), helper);
	// The unit tests run without these singletons registered for scripts.
	for (const char *singleton : { "PhysicsServer2D", "PhysicsServer3D", "RenderingServer", "DisplayServer", "Performance" }) {
		helper_code = helper_code.replace(String(singleton) + ".", vformat("Engine.get_singleton(&\"%s\").", singleton));
	}
	write_text(helper, helper_code.replace(" := Engine.", " = Engine."));
	const String code = method(p_body).replace(CocosScript::helper_path(), helper);
	Ref<GDScript> script;
	script.instantiate();
	script->set_source_code(code);
	const Error err = script->reload();
	CHECK_MESSAGE(err == OK, code);
	if (err != OK) {
		return Variant();
	}
	Node *node = memnew(Node);
	node->set_script(script);
	const Variant result = node->call("run");
	memdelete(node);
	return result;
}

TEST_CASE("[Modules][CocosImporter][SceneTree] Translated TypeScript gives JavaScript's results") {
	SUBCASE("Grouped, falling through and default switch cases") {
		const String body = "f(k: number) { let r = ''; switch (k) { case 1: case 2: r += 'a'; break; case 3: r += 'b'; case 4: r += 'c'; break; default: r += 'd'; } return r; }\n"
							"run() { return this.f(1) + this.f(2) + this.f(3) + this.f(4) + this.f(9); }";
		CHECK(String(run(body)) == "aabccd");
	}
	SUBCASE("break inside an if leaves the switch, continue goes on with the loop") {
		const String body = "run() { let r = ''; for (let i = 0; i < 4; i++) { switch (i) { case 1: if (r) break; r += 'x'; break; case 2: continue; } r += i; } return r; }";
		CHECK(String(run(body)) == "013");
	}
	SUBCASE("A number field matches whole cases") {
		CHECK(String(run("state: number = 0;\nrun() { switch (this.state) { case 0: return 'zero'; } return 'none'; }")) == "zero");
	}
	SUBCASE("|| and && give their operands") {
		CHECK(int(run("run() { const o = { count: 7, none: 0 }; return (o.count || 5) * 10 + (o.none || 5); }")) == 75);
		CHECK(int(run("run() { const o = { a: { b: 3 } }; return o.a && o.a.b; }")) == 3);
	}
	SUBCASE("Division is not integer division") {
		CHECK(double(run("run() { return 5 / 2; }")) == doctest::Approx(2.5));
		CHECK(double(run("run() { let a = 1; a /= 4; return a; }")) == doctest::Approx(0.25));
	}
	SUBCASE("Whole numbers as text") {
		CHECK(String(run("score: number = 0;\nrun() { this.score += 1.5; this.score += 1.5; return 'Score: ' + this.score + `/${10 / 2}`; }")) == "Score: 3/5");
	}
	SUBCASE("Loops that change their variable or list") {
		CHECK(int(run("run() { const a = [1, 1, 2, 1]; for (let i = 0; i < a.length; i++) { if (a[i] == 1) { a.splice(i, 1); i--; } } return a.length; }")) == 1);
		CHECK(int(run("run() { let n = 0; for (let t = 0; t < 1; t += 0.25) { n++; } return n; }")) == 4);
		CHECK(int(run("run() { let n = 0; for (let i = 0, j = 10; i < j; i++, j--) { if (i == 2) continue; n++; } return n; }")) == 4);
		CHECK(int(run("run() { let i = 0; do { i++; if (i >= 3) continue; } while (i < 3); return i; }")) == 3);
		CHECK(int(run("run() { const a = [1, 2, 3]; let s = 0; let i = 0; while (i < 3) { s += a[i++]; } return s; }")) == 6);
	}
	SUBCASE("Truthiness, optional chaining and missing elements") {
		CHECK(String(run("run() { const l: number[] = []; return l ? 'yes' : 'no'; }")) == "yes");
		CHECK(int(run("run() { const l: number[] = []; l?.push(3); return l.length; }")) == 1);
		CHECK(run("run() { const l = [1]; return l[5]; }").get_type() == Variant::NIL);
		CHECK(int(run("run() { const l: number[] = []; l[2] = 7; return l.length; }")) == 3);
	}
	SUBCASE("Callbacks get the index, arrows return calls") {
		CHECK(Array(run("run() { return [5, 5].map((v, i) => i); }")) == Array({ 0, 1 }));
		CHECK(int(run("two() { return 2; }\nrun() { const f = () => this.two(); return f(); }")) == 2);
	}
	SUBCASE("Strings and regular expressions") {
		CHECK(String(run("run() { return 'aXaX'.replace('a', 'b'); }")) == "bXaX");
		CHECK(String(run("run() { return 'a-b-c'.replace(/-/g, '+') + /b{2}/.test('abba'); }")) == "a+b+ctrue");
	}
	SUBCASE("Shadowed locals stay apart") {
		CHECK(int(run("run() { let x = 1; if (x) { let x = 5; x += 1; } return x; }")) == 1);
	}
	SUBCASE("Text and numbers together") {
		CHECK(String(run("v(x) { return x; }\nrun() { return this.v('a') + 1 + (this.v(5) === 'x') + (+this.v('7') + 1); }")) == "a1false8");
	}
	SUBCASE("Rest parameters and Maps with types") {
		CHECK(int(run("sum(a: number, ...rest: number[]) { let s = a; for (const r of rest) { s += r; } return s; }\nrun() { const m = new Map<string, number>(); m.set('a', 4); return this.sum(1, 2, 3) + m.get('a'); }")) == 10);
	}
	SUBCASE("Objects have the keys they were given") {
		CHECK(int(run("run() { const o = { length: 10, scale: 2, name: 3 }; o.scale = 4; return o.length + o.scale + o.name; }")) == 17);
		CHECK(bool(run("run() { const a = { id: 1 }; const b = { id: 1 }; return a !== b && a === a; }")));
	}
	SUBCASE("A game's own classes come before Cocos' names") {
		const String classes = "}\nclass Pool { scale = 1; node = 5; gone = 0; destroy() { this.gone = 1; } on(x) { return x + this.node; } }\nclass Top { static instance: Pool = new Pool(); ";
		CHECK(int(run("run() { const p = new Pool(); p.destroy(); p.scale = 4; return p.gone + p.scale + p.on(2); }\n" + classes)) == 12);
		CHECK(int(run("run() { Top.instance.destroy(); return Top.instance.gone; }\n" + classes)) == 1);
	}
	SUBCASE("Optional members of an interface can be missing") {
		CHECK(String(run("make(c: Config) { c.size = 2; return (c.pos ? 'pos' : 'none') + c.size; }\nrun() { return this.make({ size: 1 }); }\n}\ninterface Config { pos?: Vec3; size?: number;")) == "none2");
	}
	SUBCASE("Plain classes with constructors") {
		const String code = "import { Component } from 'cc';\nclass Point { constructor(public x: number, private y = 2) {} sum() { return this.x + this.y; } }\nexport class Probe extends Component { run() { return new Point(3).sum(); } }";
		CHECK(translate(code).contains("class Point extends RefCounted:"));
	}
}
#endif

TEST_CASE("[Modules][CocosImporter] Classes") {
	SUBCASE("The component is the script, other classes are inside of it") {
		const String code = translate("import { Component } from 'cc';\nclass Item { id = 0; }\n@ccclass('List') export class List extends Component { count = 3; }", "List");
		CHECK(code.contains("\nextends Node\n"));
		CHECK(code.contains("\nvar count = 3\n"));
		CHECK(code.contains("class Item extends RefCounted:"));
	}
	SUBCASE("A base class in another file") {
		const String dir = fresh_dir("inherit");
		write_text(dir.path_join("Actor.ts"), "import { Component } from 'cc';\nexport class Actor extends Component { hp = 5; onLoad() {} hit() { this.hp--; } }");
		CocosScript::Stats stats;
		String name;
		const String code = CocosScript::translate("import { Actor } from './Actor';\nexport class Enemy extends Actor { hp = 9; hit() { super.hit(); this.hp -= 1; } }", dir.path_join("Enemy.ts"), HashMap<String, CocosScript::PropertyHint>(), stats, name);
		CHECK(code.contains("Actor.gd\"\n"));
		CHECK(code.contains("\n\tsuper.hit()\n"));
		CHECK(code.contains("func _init():\n\thp = 9\n"));
		CHECK_FALSE(code.contains("\nvar hp"));
		CHECK_FALSE(code.contains("func _ready"));
		CHECK_FALSE(code.contains("\t# TODO"));
		CHECK_FALSE(code.contains("\n# TODO"));
	}
	SUBCASE("Singletons, shorter overrides and enums of another file") {
		const String dir = fresh_dir("members");
		write_text(dir.path_join("Panel.ts"), "import { Component } from 'cc';\nenum State { A, B }\nexport class Panel extends Component { static instance: Panel; show() {} onHit(damage, who) {} }");
		CocosScript::Stats stats;
		String name;
		const String code = CocosScript::translate("import { Panel } from './Panel';\nenum State { A, X, B }\nexport class Kid extends Panel { onHit() { Panel.instance.show(); return State.B; } }", dir.path_join("Kid.ts"), HashMap<String, CocosScript::PropertyHint>(), stats, name);
		CHECK(code.contains(".instance.cc_show()"));
		CHECK(code.contains("func onHit(_unused0 = null, _unused1 = null):"));
		CHECK(code.contains("enum State_ { A, X, B }"));
		CHECK(code.contains("return State_.B"));
	}
	SUBCASE("A loop whose body can't be translated is left out as a whole") {
		const String code = method("run() { let i = 0; while (i < 3) { window.foo(i); i++; } return i; }");
		CHECK(code.contains("# TODO(cocos): while (i < 3)"));
		CHECK_FALSE(code.contains("\twhile"));
	}
}

// ---------------------------------------------------------------------------

inline Dictionary ref(int p_id) {
	Dictionary d;
	d["__id__"] = p_id;
	return d;
}

inline Ref<CocosAssetDB> scan(const String &p_dir) {
	Ref<CocosAssetDB> db;
	db.instantiate();
	db->scan(p_dir);
	return db;
}

inline Node *build(const String &p_dir, const String &p_file, const HashMap<int, uint32_t> &p_matrix = HashMap<int, uint32_t>()) {
	CocosSceneBuilder builder;
	builder.set_asset_db(scan(p_dir));
	builder.set_collision_matrix(p_matrix);
	Error err = OK;
	Node *root = builder.build(p_dir.path_join(p_file), &err);
	REQUIRE(root != nullptr);
	return root;
}

const char *VEC = "{\"__type__\":\"cc.Vec3\",\"x\":%s,\"y\":%s,\"z\":%s}";

inline String vec(const char *p_x, const char *p_y, const char *p_z) {
	return vformat(VEC, p_x, p_y, p_z);
}

TEST_CASE("[Modules][CocosImporter][SceneTree] Physics bodies") {
	const String dir = fresh_dir("physics");
	write_text(dir.path_join("a.scene"), vformat(R"([
		{"__type__":"cc.SceneAsset","scene":{"__id__":1}},
		{"__type__":"cc.Scene","_name":"a","_children":[{"__id__":2},{"__id__":5}]},
		{"__type__":"cc.Node","_name":"Box","_active":true,"_components":[{"__id__":3},{"__id__":4}],"_children":[],"_lpos":%s,"_lscale":%s},
		{"__type__":"cc.RigidBody2D","node":{"__id__":2},"_enabled":true,"_group":2,"_type":2,"_linearVelocity":{"__type__":"cc.Vec2","x":1,"y":2}},
		{"__type__":"cc.BoxCollider2D","node":{"__id__":2},"_enabled":false,"_size":{"__type__":"cc.Size","width":32,"height":64},"_density":1},
		{"__type__":"cc.Node","_name":"Plain","_active":true,"_components":[],"_children":[],"_lpos":%s,"_lscale":%s}
	])",
												 vec("0", "0", "0"), vec("2", "2", "1"), vec("0", "0", "0"), vec("1", "1", "1")));
	HashMap<int, uint32_t> matrix;
	matrix[1] = 6;
	Node *root = build(dir, "a.scene", matrix);
	RigidBody2D *body = Object::cast_to<RigidBody2D>(root->get_node_or_null(NodePath("Box")));
	REQUIRE(body != nullptr);
	CHECK(body->get_collision_layer() == 2);
	CHECK(body->get_collision_mask() == 6);
	CHECK_MESSAGE(body->get_scale().is_equal_approx(Vector2(1, 1)), "Physics would reset it.");
	CHECK(body->get_linear_velocity().is_equal_approx(Vector2(32, -64)));
	CHECK(body->get_mass() == doctest::Approx(8.0));
	REQUIRE(body->get_physics_material_override().is_valid());
	CHECK(body->get_physics_material_override()->get_friction() == doctest::Approx(0.2));
	CollisionShape2D *shape = Object::cast_to<CollisionShape2D>(body->get_child(0));
	REQUIRE(shape != nullptr);
	CHECK(shape->is_disabled());
	CHECK(shape->get_scale().is_equal_approx(Vector2(2, 2)));
	memdelete(root);
}

TEST_CASE("[Modules][CocosImporter][SceneTree] Cameras by priority") {
	const String dir = fresh_dir("cameras");
	write_text(dir.path_join("a.scene"), R"([
		{"__type__":"cc.SceneAsset","scene":{"__id__":1}},
		{"__type__":"cc.Scene","_name":"a","_children":[{"__id__":2},{"__id__":4},{"__id__":6}]},
		{"__type__":"cc.Node","_name":"Debug","_active":false,"_components":[{"__id__":3}],"_children":[]},
		{"__type__":"cc.Camera","node":{"__id__":2},"_enabled":true,"_priority":9},
		{"__type__":"cc.Node","_name":"Low","_active":true,"_components":[{"__id__":5}],"_children":[]},
		{"__type__":"cc.Camera","node":{"__id__":4},"_enabled":true,"_priority":0},
		{"__type__":"cc.Node","_name":"Main","_active":true,"_components":[{"__id__":7}],"_children":[]},
		{"__type__":"cc.Camera","node":{"__id__":6},"_enabled":true,"_priority":1}
	])");
	Node *root = build(dir, "a.scene");
	CHECK(Object::cast_to<Camera3D>(root->get_node(NodePath("Main")))->is_current());
	CHECK_FALSE(Object::cast_to<Camera3D>(root->get_node(NodePath("Low")))->is_current());
	CHECK_FALSE(Object::cast_to<Camera3D>(root->get_node(NodePath("Debug")))->is_current());
	memdelete(root);
}

const char *INNER_UUID = "11111111-1111-4111-8111-111111111111";
const char *OUTER_UUID = "22222222-2222-4222-8222-222222222222";

TEST_CASE("[Modules][CocosImporter][SceneTree] Overrides and references into nested prefabs") {
	const String dir = fresh_dir("prefabs");
	write_text(dir.path_join("Inner.prefab"), R"([
		{"__type__":"cc.Prefab","data":{"__id__":1}},
		{"__type__":"cc.Node","_name":"Inner","_active":true,"_children":[{"__id__":3}],"_components":[],"_prefab":{"__id__":2}},
		{"__type__":"cc.PrefabInfo","root":{"__id__":1},"fileId":"innerRoot"},
		{"__type__":"cc.Node","_name":"Part","_active":true,"_children":[],"_components":[],"_prefab":{"__id__":4}},
		{"__type__":"cc.PrefabInfo","root":{"__id__":1},"fileId":"part"}
	])");
	write_text(dir.path_join("Inner.prefab.meta"), vformat("{\"ver\":\"1\",\"uuid\":\"%s\"}", INNER_UUID));
	write_text(dir.path_join("Outer.prefab"), vformat(R"([
		{"__type__":"cc.Prefab","data":{"__id__":1}},
		{"__type__":"cc.Node","_name":"Outer","_active":true,"_children":[{"__id__":3}],"_components":[],"_prefab":{"__id__":2}},
		{"__type__":"cc.PrefabInfo","root":{"__id__":1},"fileId":"outerRoot"},
		{"__type__":"cc.Node","_prefab":{"__id__":4}},
		{"__type__":"cc.PrefabInfo","root":{"__id__":3},"asset":{"__uuid__":"%s"},"fileId":"innerRoot","instance":{"__id__":5}},
		{"__type__":"cc.PrefabInstance","fileId":"innerInstance","prefabRootNode":{"__id__":1},"mountedChildren":[],"mountedComponents":[],"propertyOverrides":[],"removedComponents":[]}
	])",
													  INNER_UUID));
	write_text(dir.path_join("Outer.prefab.meta"), vformat("{\"ver\":\"1\",\"uuid\":\"%s\"}", OUTER_UUID));
	write_text(dir.path_join("a.scene"), vformat(R"([
		{"__type__":"cc.SceneAsset","scene":{"__id__":1}},
		{"__type__":"cc.Scene","_name":"a","_children":[{"__id__":2},{"__id__":7}]},
		{"__type__":"cc.Node","_prefab":{"__id__":3}},
		{"__type__":"cc.PrefabInfo","root":{"__id__":2},"asset":{"__uuid__":"%s"},"fileId":"outerRoot","instance":{"__id__":4}},
		{"__type__":"cc.PrefabInstance","fileId":"outerInstance","mountedChildren":[],"mountedComponents":[],"propertyOverrides":[{"__id__":5}],"removedComponents":[]},
		{"__type__":"CCPropertyOverrideInfo","targetInfo":{"__id__":6},"propertyPath":["_name"],"value":"Renamed"},
		{"__type__":"cc.TargetInfo","localID":["innerInstance","part"]},
		{"__type__":"cc.Node","_name":"User","_active":true,"_children":[],"_components":[{"__id__":8}]},
		{"__type__":"cc.Unknown","node":{"__id__":7},"_enabled":true,"target":null},
		{"__type__":"cc.TargetOverrideInfo","source":{"__id__":8},"sourceInfo":null,"propertyPath":["target"],"target":{"__id__":2},"targetInfo":{"__id__":10}},
		{"__type__":"cc.TargetInfo","localID":["innerInstance","part"]}
	])",
												 OUTER_UUID));
	Node *root = build(dir, "a.scene");
	Node *part = root->get_node_or_null(NodePath("Outer/Inner/Renamed"));
	CHECK_MESSAGE(part != nullptr, "The scene renames a node two prefabs down.");
	Node *user = root->get_node_or_null(NodePath("User"));
	REQUIRE(user != nullptr);
	const Array components = user->get_meta("cocos_components", Array());
	REQUIRE(components.size() == 1);
	CHECK(Dictionary(Dictionary(components[0])["properties"])["target"] == Variant(NodePath("Outer/Inner/Renamed")));
	memdelete(root);
}

TEST_CASE("[Modules][CocosImporter][SceneTree] Creator 2.x") {
	const String dir = fresh_dir("v2");
	write_text(dir.path_join("Coin.prefab"), R"([
		{"__type__":"cc.Prefab","data":{"__id__":1}},
		{"__type__":"cc.Node","_name":"Coin","_active":true,"_children":[{"__id__":2}],"_components":[],"_prefab":{"__id__":4},"_contentSize":{"__type__":"cc.Size","width":10,"height":10},"_trs":{"__type__":"TypedArray","ctor":"Float64Array","array":[0,0,0,0,0,0,1,3,3,1]}},
		{"__type__":"cc.Node","_name":"Shine","_active":true,"_children":[],"_components":[],"_prefab":{"__id__":3},"_contentSize":{"__type__":"cc.Size","width":1,"height":1}},
		{"__type__":"cc.PrefabInfo","root":{"__id__":1},"fileId":"shine"},
		{"__type__":"cc.PrefabInfo","root":{"__id__":1},"fileId":"coin","sync":true}
	])");
	write_text(dir.path_join("Coin.prefab.meta"), vformat("{\"ver\":\"1\",\"uuid\":\"%s\"}", INNER_UUID));
	write_text(dir.path_join("a.fire"), vformat(R"([
		{"__type__":"cc.SceneAsset","scene":{"__id__":1}},
		{"__type__":"cc.Scene","_name":"a","_children":[{"__id__":2},{"__id__":4},{"__id__":8}]},
		{"__type__":"cc.Node","_name":"Coin7","_active":true,"_children":[],"_components":[],"_prefab":{"__id__":3},"_contentSize":{"__type__":"cc.Size","width":0,"height":0},"_trs":{"__type__":"TypedArray","ctor":"Float64Array","array":[30,40,0,0,0,0,1,1,1,1]}},
		{"__type__":"cc.PrefabInfo","root":{"__id__":2},"asset":{"__uuid__":"%s"},"fileId":"coin","sync":true},
		{"__type__":"cc.Node","_name":"Door","_active":true,"_children":[],"_components":[{"__id__":5},{"__id__":6},{"__id__":7}],"_contentSize":{"__type__":"cc.Size","width":0,"height":0}},
		{"__type__":"cc.RigidBody","node":{"__id__":4},"_enabled":true,"_type":2},
		{"__type__":"cc.PhysicsBoxCollider","node":{"__id__":4},"_enabled":true},
		{"__type__":"cc.RevoluteJoint","node":{"__id__":4},"_enabled":true,"connectedBody":{"__id__":9},"enableLimit":true,"lowerAngle":-10,"upperAngle":20},
		{"__type__":"cc.Node","_name":"Wall","_active":true,"_children":[],"_components":[{"__id__":9},{"__id__":10}],"_contentSize":{"__type__":"cc.Size","width":0,"height":0}},
		{"__type__":"cc.RigidBody","node":{"__id__":8},"_enabled":true,"_type":0},
		{"__type__":"cc.PhysicsBoxCollider","node":{"__id__":8},"_enabled":true}
	])",
												INNER_UUID));
	Node *root = build(dir, "a.fire");
	Node2D *coin = Object::cast_to<Node2D>(root->get_node_or_null(NodePath("Coin7")));
	REQUIRE(coin != nullptr);
	CHECK_MESSAGE(coin->has_node(NodePath("Shine")), "Auto-synced instances are filled from their prefab.");
	CHECK(coin->get_position().is_equal_approx(Vector2(30, -40)));
	CHECK(coin->get_scale().is_equal_approx(Vector2(3, 3)));
	Node *door = root->get_node_or_null(NodePath("Door"));
	REQUIRE(door != nullptr);
	PinJoint2D *pin = nullptr;
	for (int i = 0; i < door->get_child_count(); i++) {
		pin = pin ? pin : Object::cast_to<PinJoint2D>(door->get_child(i));
	}
	REQUIRE(pin != nullptr);
	CHECK_MESSAGE(Object::cast_to<StaticBody2D>(door->get_parent()->get_node(NodePath("Wall"))), "\"cc.RigidBody\" is 2D in Creator 2.x.");
	CHECK(pin->is_angular_limit_enabled());
	CHECK(pin->get_node(pin->get_node_b()) == root->get_node(NodePath("Wall")));
	memdelete(root);
}

TEST_CASE("[Modules][CocosImporter][SceneTree] The root of a UI prefab is a Control") {
	const String dir = fresh_dir("ui");
	write_text(dir.path_join("Item.prefab"), R"([
		{"__type__":"cc.Prefab","data":{"__id__":1}},
		{"__type__":"cc.Node","_name":"Item","_active":true,"_children":[],"_components":[{"__id__":2},{"__id__":3},{"__id__":4}],"_lpos":{"__type__":"cc.Vec3","x":0,"y":0,"z":0}},
		{"__type__":"cc.UITransform","node":{"__id__":1},"_contentSize":{"__type__":"cc.Size","width":100,"height":40},"_anchorPoint":{"__type__":"cc.Vec2","x":0.5,"y":0.5}},
		{"__type__":"cc.Button","node":{"__id__":1},"_enabled":true,"_transition":2,"_target":{"__id__":1},"_normalSprite":{"__uuid__":"20835ba4-6145-4fbc-a58a-051ce700aa3e@f9941"},"_pressedSprite":{"__uuid__":"00000000-0000-4000-8000-000000000000@f9941"}},
		{"__type__":"cc.Sprite","node":{"__id__":1},"_enabled":true,"_type":1,"_spriteFrame":{"__uuid__":"20835ba4-6145-4fbc-a58a-051ce700aa3e@f9941"}}
	])");
	Node *root = build(dir, "Item.prefab");
	Button *button = Object::cast_to<Button>(root);
	REQUIRE(button != nullptr);
	CHECK(button->get_size().is_equal_approx(Vector2(100, 40)));
	CHECK_MESSAGE(Object::cast_to<StyleBoxTexture>(button->get_theme_stylebox("pressed").ptr()) != nullptr, "A missing state picture falls back to the button's own.");
	memdelete(root);
}

// ---------------------------------------------------------------------------

class OneNode : public CocosAnimationResolver {
public:
	Target target;
	virtual Target resolve(const String &p_cocos_path) override { return target; }
	virtual Ref<Texture2D> load_sprite_frame(const Variant &p_ref) override { return Ref<Texture2D>(); }
};

inline Ref<Animation> convert_clip(const String &p_json, bool p_2d) {
	OneNode node;
	node.target.found = true;
	node.target.is_2d = p_2d;
	node.target.node = NodePath(".");
	node.target.rest_position = Vector3(300, 0, 0);
	PackedStringArray warnings;
	return CocosAnimation::convert(JSON::parse_string(p_json), &node, warnings);
}

inline String track(const char *p_type, const char *p_property, const String &p_channels) {
	return vformat("{\"__type__\":\"cc.animation.%s\",\"_binding\":{\"path\":{\"_paths\":[\"%s\"]}},%s}", p_type, p_property, p_channels);
}

TEST_CASE("[Modules][CocosImporter] Animation clips") {
	const String none = "{\"_curve\":{\"__type__\":\"cc.RealCurve\",\"_times\":[],\"_values\":[]}}";
	SUBCASE("Speed, looping, resting values and held ends") {
		const String y = "{\"_curve\":{\"__type__\":\"cc.RealCurve\",\"_times\":[0,1],\"_values\":[{\"value\":0},{\"value\":10}]}}";
		const Ref<Animation> anim = convert_clip("[{\"__type__\":\"cc.AnimationClip\",\"_name\":\"bob\",\"_duration\":2,\"speed\":0.5,\"wrapMode\":2,\"_tracks\":[" + track("VectorTrack", "position", "\"_nComponents\":3,\"_channels\":[" + none + "," + y + "," + none + "]") + "]}]", false);
		REQUIRE(anim.is_valid());
		CHECK(anim->get_length() == doctest::Approx(4.0));
		CHECK(anim->get_loop_mode() == Animation::LOOP_LINEAR);
		REQUIRE(anim->get_track_count() == 1);
		CHECK_FALSE(anim->track_get_interpolation_loop_wrap(0));
		CHECK(anim->track_get_key_time(0, 1) == doctest::Approx(2.0));
		CHECK(Vector3(anim->track_get_key_value(0, 1)).is_equal_approx(Vector3(300, 10, 0)));
	}
	SUBCASE("Cubic keys follow their tangents") {
		// From 0 to 0, up and down again: automatic smoothing would stay at 0.
		const String x = "{\"_curve\":{\"__type__\":\"cc.RealCurve\",\"_times\":[0,1],\"_values\":[{\"value\":0,\"interpolationMode\":2,\"rightTangent\":4,\"leftTangent\":0},{\"value\":0,\"interpolationMode\":2,\"rightTangent\":0,\"leftTangent\":-4}]}}";
		const Ref<Animation> anim = convert_clip("[{\"__type__\":\"cc.AnimationClip\",\"_duration\":1,\"_tracks\":[" + track("VectorTrack", "position", "\"_nComponents\":3,\"_channels\":[" + x + "," + none + "," + none + "]") + "]}]", false);
		REQUIRE(anim->get_track_count() == 1);
		CHECK(Vector3(anim->value_track_interpolate(0, 0.5)).x == doctest::Approx(1.0).epsilon(0.01));
	}
	SUBCASE("2D turns take the short way") {
		const Ref<Animation> anim = convert_clip("[{\"__type__\":\"cc.AnimationClip\",\"_duration\":1,\"_tracks\":[" + track("QuatTrack", "rotation", "\"_channel\":{\"_curve\":{\"__type__\":\"cc.QuatCurve\",\"_times\":[0,1],\"_values\":[{\"value\":{\"__type__\":\"cc.Quat\",\"x\":0,\"y\":0,\"z\":0.9962,\"w\":0.0872}},{\"value\":{\"__type__\":\"cc.Quat\",\"x\":0,\"y\":0,\"z\":-0.9962,\"w\":0.0872}}]}}") + "]}]", true);
		REQUIRE(anim->get_track_count() == 1);
		const double turn = Math::abs(double(anim->track_get_key_value(0, 1)) - double(anim->track_get_key_value(0, 0)));
		CHECK(Math::rad_to_deg(turn) == doctest::Approx(20.0).epsilon(0.02));
	}
	SUBCASE("Euler angles turn around Y, Z, X") {
		CHECK(CocosAnimation::euler_to_quaternion(Vector3(90, 0, 90)).xform(Vector3(1, 0, 0)).is_equal_approx(Vector3(0, 1, 0)));
	}
	SUBCASE("2.x curves with easing") {
		const Ref<Animation> anim = convert_clip("[{\"__type__\":\"cc.AnimationClip\",\"_duration\":1,\"curveData\":{\"props\":{\"scaleX\":[{\"frame\":0,\"value\":1,\"curve\":\"quadIn\"},{\"frame\":1,\"value\":2}]}}}]", true);
		REQUIRE(anim.is_valid());
		REQUIRE(anim->get_track_count() == 1);
		CHECK(double(anim->value_track_interpolate(0, 0.5)) == doctest::Approx(1.25).epsilon(0.01));
	}
}

TEST_CASE("[Modules][CocosImporter] Preparing a project") {
	const String source = fresh_dir("source");
	write_text(source.path_join("package.json"), "{\"name\":\"demo\",\"creator\":{\"version\":\"3.8.4\"}}");
	write_text(source.path_join("assets/map.tmx"), "<map/>");
	write_text(source.path_join("assets/movie.mp4"), "x");
	const String taken = fresh_dir("taken");
	write_text(taken.path_join("project.blazium"), "mine");
	ERR_PRINT_OFF;
	CHECK_FALSE(CocosConversionPlugin::prepare_project(source, taken).is_empty());
	CHECK(FileAccess::get_file_as_string(taken.path_join("project.blazium")) == "mine");
	const String dest = fresh_dir("dest").path_join("new");
	CHECK(CocosConversionPlugin::prepare_project(source, dest).is_empty());
	ERR_PRINT_ON;
	CHECK(FileAccess::exists(dest.path_join("map.tmx")));
	CHECK(FileAccess::get_file_as_string(dest.path_join("project.blazium")).contains("Jolt Physics"));
	const Dictionary job = JSON::parse_string(FileAccess::get_file_as_string(dest.path_join(".godot/cocos_conversion/job.json")));
	CHECK(Dictionary(job["dropped"]).has(".mp4"));
}

TEST_CASE("[Modules][CocosImporter] Links and folders that lead back into the source") {
	const String source = fresh_dir("linked");
	write_text(source.path_join("package.json"), "{\"name\":\"demo\",\"creator\":{\"version\":\"3.8.4\"}}");
	write_text(source.path_join("assets/a.json"), "{}");
	ERR_PRINT_OFF;
	CHECK_FALSE(CocosConversionPlugin::prepare_project(source, source.path_join("assets/new")).is_empty());
	CHECK_FALSE(DirAccess::exists(source.path_join("assets/new")));
	const String dest = fresh_dir("linked_dest");
	Ref<DirAccess> da = DirAccess::create(DirAccess::ACCESS_FILESYSTEM);
	if (da->create_link(source.path_join("assets"), source.path_join("assets/loop")) == OK) { // Not allowed everywhere.
		CHECK(CocosConversionPlugin::prepare_project(source, dest).is_empty());
		CHECK_FALSE(DirAccess::exists(dest.path_join("loop")));
		da->remove(source.path_join("assets/loop"));
	}
	ERR_PRINT_ON;
}

TEST_CASE("[Modules][CocosImporter] Compressed UUIDs") {
	const String uuid = "dfb24d20-524e-45cc-b256-dbe19b1c946f";
	CHECK(CocosUUID::is_compressed("dfb240gUk5FzLJW2+GbHJRv"));
	CHECK(CocosUUID::decompress("dfb240gUk5FzLJW2+GbHJRv") == uuid);
}

} // namespace TestCocosImporter

#endif // TOOLS_ENABLED
