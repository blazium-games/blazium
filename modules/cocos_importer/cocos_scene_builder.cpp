/**************************************************************************/
/*  cocos_scene_builder.cpp                                               */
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

#include "cocos_scene_builder.h"

#include "cocos_animation.h"
#include "cocos_script.h"
#include "cocos_uuid.h"

#include "core/config/project_settings.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/json.h"
#include "core/io/resource_loader.h"
#include "core/io/resource_saver.h"
#include "core/math/geometry_2d.h"
#include "core/math/math_funcs.h"
#include "core/object/class_db.h"
#include "core/object/script_language.h"
#include "scene/2d/camera_2d.h"
#include "scene/2d/physics/animatable_body_2d.h"
#include "scene/2d/physics/area_2d.h"
#include "scene/2d/physics/collision_polygon_2d.h"
#include "scene/2d/physics/collision_shape_2d.h"
#include "scene/2d/physics/joints/damped_spring_joint_2d.h"
#include "scene/2d/physics/joints/groove_joint_2d.h"
#include "scene/2d/physics/joints/pin_joint_2d.h"
#include "scene/2d/physics/rigid_body_2d.h"
#include "scene/2d/physics/static_body_2d.h"
#include "scene/2d/polygon_2d.h"
#include "scene/2d/sprite_2d.h"
#include "scene/3d/camera_3d.h"
#include "scene/3d/light_3d.h"
#include "scene/3d/mesh_instance_3d.h"
#include "scene/3d/physics/animatable_body_3d.h"
#include "scene/3d/physics/area_3d.h"
#include "scene/3d/physics/collision_shape_3d.h"
#include "scene/3d/physics/joints/generic_6dof_joint_3d.h"
#include "scene/3d/physics/joints/hinge_joint_3d.h"
#include "scene/3d/physics/joints/pin_joint_3d.h"
#include "scene/3d/physics/rigid_body_3d.h"
#include "scene/3d/physics/static_body_3d.h"
#include "scene/3d/world_environment.h"
#include "scene/animation/animation_player.h"
#include "scene/audio/audio_stream_player.h"
#include "scene/gui/box_container.h"
#include "scene/gui/button.h"
#include "scene/gui/grid_container.h"
#include "scene/gui/label.h"
#include "scene/gui/line_edit.h"
#include "scene/gui/nine_patch_rect.h"
#include "scene/gui/rich_text_label.h"
#include "scene/gui/scroll_container.h"
#include "scene/gui/slider.h"
#include "scene/gui/texture_progress_bar.h"
#include "scene/gui/texture_rect.h"
#include "scene/resources/2d/circle_shape_2d.h"
#include "scene/resources/2d/rectangle_shape_2d.h"
#include "scene/resources/3d/box_shape_3d.h"
#include "scene/resources/3d/capsule_shape_3d.h"
#include "scene/resources/3d/concave_polygon_shape_3d.h" // IWYU pragma: keep. For Ref<ConcavePolygonShape3D>.
#include "scene/resources/3d/convex_polygon_shape_3d.h"
#include "scene/resources/3d/cylinder_shape_3d.h"
#include "scene/resources/3d/primitive_meshes.h"
#include "scene/resources/3d/sphere_shape_3d.h"
#include "scene/resources/3d/world_boundary_shape_3d.h"
#include "scene/resources/animation_library.h"
#include "scene/resources/atlas_texture.h"
#include "scene/resources/audio/audio_stream.h"
#include "scene/resources/environment.h"
#include "scene/resources/font.h"
#include "scene/resources/image_texture.h"
#include "scene/resources/material.h"
#include "scene/resources/packed_scene.h"
#include "scene/resources/physics_material.h"
#include "scene/resources/style_box_texture.h"
#include "scene/theme/theme_db.h"

// Cocos enums used below.
namespace {
enum SpriteType {
	SPRITE_SIMPLE = 0,
	SPRITE_SLICED = 1,
	SPRITE_TILED = 2,
	SPRITE_FILLED = 3,
};
enum SpriteSizeMode {
	SIZE_CUSTOM = 0,
	SIZE_TRIMMED = 1,
	SIZE_RAW = 2,
};
enum FillType {
	FILL_HORIZONTAL = 0,
	FILL_VERTICAL = 1,
	FILL_RADIAL = 2,
};
enum LabelOverflow {
	OVERFLOW_NONE = 0,
	OVERFLOW_CLAMP = 1,
	OVERFLOW_SHRINK = 2,
	OVERFLOW_RESIZE_HEIGHT = 3,
};
enum RigidBody2DType {
	RB2D_STATIC = 0,
	RB2D_KINEMATIC = 1,
	RB2D_DYNAMIC = 2,
	RB2D_ANIMATED = 3,
};
enum RigidBody3DType {
	RB3D_DYNAMIC = 1,
	RB3D_STATIC = 2,
	RB3D_KINEMATIC = 4,
};

// Built-in effect used by unlit materials in Creator 3.x.
const char *BUILTIN_UNLIT_EFFECT = "a3cd009f-0ab0-420d-9278-b9fdab939bbc";

const int MAX_DEPTH = 64;
// Prefabs inside of prefabs multiply. Far more than any real scene has.
const int MAX_NODES = 200000;
// Values below one property.
const int MAX_VALUES = 50000;
// Larger sizes only come from damaged files, and don't fit in memory.
const int MAX_FONT_SIZE = 4096;
const int MAX_COLUMNS = 4096;
const double PIXELS_PER_METER = 32.0; // Cocos' PHYSICS_2D_PTM_RATIO.

bool _is_any(const String &p_type, std::initializer_list<const char *> p_types) {
	for (const char *t : p_types) {
		if (p_type == t) {
			return true;
		}
	}
	return false;
}

bool _is_collider_2d(const String &p_type) {
	return _is_any(p_type, { "cc.BoxCollider2D", "cc.CircleCollider2D", "cc.PolygonCollider2D" });
}

bool _is_collider_3d(const String &p_type) {
	return _is_any(p_type, { "cc.BoxCollider", "cc.SphereCollider", "cc.CapsuleCollider", "cc.CylinderCollider", "cc.ConeCollider", "cc.MeshCollider", "cc.PlaneCollider", "cc.SimplexCollider" });
}

// Creator 2.x joints, by their 3.x names.
String _joint_type(const String &p_type) {
	static const char *names[][2] = { { "cc.RevoluteJoint", "cc.HingeJoint2D" }, { "cc.DistanceJoint", "cc.DistanceJoint2D" }, { "cc.RopeJoint", "cc.DistanceJoint2D" }, { "cc.PrismaticJoint", "cc.SliderJoint2D" }, { "cc.WeldJoint", "cc.FixedJoint2D" }, { "cc.WheelJoint", "cc.WheelJoint2D" } };
	for (const auto &n : names) {
		if (p_type == n[0]) {
			return n[1];
		}
	}
	return p_type;
}

// Creator 2.x used some names for other things: "cc.RigidBody" and
// "cc.ParticleSystem" are 2D there. Gives a component its 3.x name and fields.
void _upgrade_component(Dictionary &p_comp) {
	static const char *names[][2] = {
		{ "cc.RigidBody", "cc.RigidBody2D" },
		{ "cc.PhysicsBoxCollider", "cc.BoxCollider2D" },
		{ "cc.PhysicsCircleCollider", "cc.CircleCollider2D" },
		{ "cc.PhysicsPolygonCollider", "cc.PolygonCollider2D" },
		{ "cc.ParticleSystem", "cc.ParticleSystem2D" },
		{ "cc.RigidBody3D", "cc.RigidBody" },
		{ "cc.BoxCollider3D", "cc.BoxCollider" },
		{ "cc.SphereCollider3D", "cc.SphereCollider" },
		{ "cc.CapsuleCollider3D", "cc.CapsuleCollider" },
		{ "cc.CylinderCollider3D", "cc.CylinderCollider" },
		{ "cc.MeshCollider3D", "cc.MeshCollider" },
		{ "cc.ParticleSystem3D", "cc.ParticleSystem" },
		{ "cc.SkeletonAnimation", "cc.SkeletalAnimation" },
	};
	const String type = p_comp.get("__type__", String());
	if (_is_any(type, { "cc.BoxCollider", "cc.CircleCollider", "cc.PolygonCollider" })) {
		// The lightweight collision system: always 2D, only reports overlaps.
		p_comp["__type__"] = type + "2D";
		p_comp["_sensor"] = true;
		return;
	}
	if (type == "cc.Light") {
		// Directional, point, spot, ambient.
		static const char *lights[] = { "cc.DirectionalLight", "cc.PointLight", "cc.SpotLight" };
		const int kind = p_comp.get("_type", 0);
		if (kind >= 0 && kind < 3) {
			p_comp["__type__"] = lights[kind];
			p_comp["_shadowEnabled"] = int(p_comp.get("_shadowType", 0)) != 0;
			p_comp["_energy"] = p_comp.get("_intensity", 1.0);
		}
		return;
	}
	if (type == "cc.Camera") {
		p_comp["_projection"] = bool(p_comp.get("_ortho", true)) ? 0 : 1;
		p_comp["_orthoHeight"] = p_comp.get("_orthoSize", 10.0);
		p_comp["_near"] = p_comp.get("_nearClip", 1.0);
		p_comp["_far"] = p_comp.get("_farClip", 4096.0);
		p_comp["_priority"] = p_comp.get("_depth", 0.0);
		return;
	}
	if (type == "cc.RigidBody3D") {
		p_comp["_type"] = bool(p_comp.get("_isKinematic", false)) ? RB3D_KINEMATIC : RB3D_DYNAMIC;
		if (double(p_comp.get("_mass", 1.0)) <= 0.0) {
			p_comp["_type"] = RB3D_STATIC;
		}
	}
	for (const auto &n : names) {
		if (type == n[0]) {
			p_comp["__type__"] = n[1];
			return;
		}
	}
}

bool _is_2d_component(const String &p_type) {
	return _is_any(p_type, { "cc.UITransform", "cc.Sprite", "cc.Label", "cc.RichText", "cc.Canvas", "cc.Widget", "cc.Button", "cc.Layout", "cc.Mask", "cc.Graphics", "cc.EditBox", "cc.ScrollView", "cc.ProgressBar", "cc.Toggle", "cc.ToggleContainer", "cc.Slider", "cc.PageView", "cc.UIOpacity", "cc.RigidBody2D", "cc.BoxCollider2D", "cc.CircleCollider2D", "cc.PolygonCollider2D", "cc.TiledMap", "cc.ParticleSystem2D", "cc.BlockInputEvents", "cc.SafeArea", "cc.LabelOutline", "cc.LabelShadow", "sp.Skeleton", "dragonBones.ArmatureDisplay" });
}

bool _is_3d_component(const String &p_type) {
	return _is_any(p_type, { "cc.MeshRenderer", "cc.SkinnedMeshRenderer", "cc.SkinnedMeshBatchRenderer", "cc.DirectionalLight", "cc.SphereLight", "cc.SpotLight", "cc.PointLight", "cc.RigidBody", "cc.SkeletalAnimation", "cc.ParticleSystem", "cc.Terrain", "cc.SphereCollider", "cc.CapsuleCollider", "cc.CylinderCollider", "cc.ConeCollider", "cc.MeshCollider", "cc.PlaneCollider", "cc.SimplexCollider", "cc.ReflectionProbe", "cc.LightProbeGroup" });
}

// Components whose data ends up entirely in Blazium nodes; everything else is
// kept as metadata.
bool _is_fully_mapped(const String &p_type) {
	return _is_any(p_type, { "cc.UITransform", "cc.UIOpacity", "cc.Sprite", "cc.Label", "cc.RichText", "cc.Canvas", "cc.Camera", "cc.DirectionalLight", "cc.SphereLight", "cc.SpotLight", "cc.PointLight", "cc.MeshRenderer", "cc.RigidBody2D", "cc.BoxCollider2D", "cc.CircleCollider2D", "cc.PolygonCollider2D", "cc.PhysicsBoxCollider", "cc.PhysicsCircleCollider", "cc.PhysicsPolygonCollider", "cc.RigidBody", "cc.BoxCollider", "cc.SphereCollider", "cc.CapsuleCollider", "cc.CylinderCollider", "cc.MeshCollider", "cc.PlaneCollider", "cc.CircleCollider", "cc.PolygonCollider", "cc.LabelOutline", "cc.LabelShadow", "cc.TiledMap", "cc.PrefabLink", "cc.Mask", "cc.ParticleSystem", "cc.ParticleSystem2D", "cc.SkinnedMeshRenderer", "cc.SkeletalAnimation" });
}

bool _is_model_file(const String &p_path) {
	const String ext = p_path.get_extension().to_lower();
	return ext == "fbx" || ext == "gltf" || ext == "glb" || ext == "obj" || ext == "dae" || ext == "blend";
}

void _set_control_rect(Control *p_control, const Rect2 &p_rect) {
	p_control->set_position(p_rect.position);
	p_control->set_size(p_rect.size);
}

void _set_visible(Node *p_node, bool p_visible) {
	if (CanvasItem *ci = Object::cast_to<CanvasItem>(p_node)) {
		ci->set_visible(p_visible);
	} else if (Node3D *n3 = Object::cast_to<Node3D>(p_node)) {
		n3->set_visible(p_visible);
	}
}

void _set_owner_recursive(Node *p_node, Node *p_owner) {
	if (p_node != p_owner) {
		p_node->set_owner(p_owner);
		if (!p_node->get_scene_file_path().is_empty()) {
			// Instanced scene: its insides belong to it, what was added doesn't.
			for (int i = 0; i < p_node->get_child_count(false); i++) {
				if (!p_node->get_child(i, false)->get_owner()) {
					_set_owner_recursive(p_node->get_child(i, false), p_owner);
				}
			}
			return;
		}
	}
	// Skip internal children (a RichTextLabel's scrollbar, for example).
	for (int i = 0; i < p_node->get_child_count(false); i++) {
		_set_owner_recursive(p_node->get_child(i, false), p_owner);
	}
}
} // namespace

// ---------------------------------------------------------------------------
// Value helpers
// ---------------------------------------------------------------------------

Variant CocosSceneBuilder::prop(const Dictionary &p_obj, const String &p_name, const Variant &p_default) {
	// Creator stores most fields as "_name"; 2.x sometimes as "_N$name"; user
	// scripts and a few engine fields use the bare name.
	const String underscored = "_" + p_name;
	if (p_obj.has(underscored)) {
		return p_obj[underscored];
	}
	if (p_obj.has(p_name)) {
		return p_obj[p_name];
	}
	const String n = "_N$" + p_name;
	if (p_obj.has(n)) {
		return p_obj[n];
	}
	return p_default;
}

String CocosSceneBuilder::type_of(const Dictionary &p_obj) {
	return p_obj.get("__type__", String());
}

Vector2 CocosSceneBuilder::to_vec2(const Variant &p_v, const Vector2 &p_default) {
	if (p_v.get_type() == Variant::DICTIONARY) {
		Dictionary d = p_v;
		if (d.has("width")) {
			return Vector2(d.get("width", 0.0), d.get("height", 0.0));
		}
		return Vector2(d.get("x", p_default.x), d.get("y", p_default.y));
	}
	if (p_v.get_type() == Variant::ARRAY) {
		Array a = p_v;
		if (a.size() >= 2) {
			return Vector2(a[0], a[1]);
		}
	}
	if (p_v.get_type() == Variant::FLOAT || p_v.get_type() == Variant::INT) {
		return Vector2(p_v, p_v);
	}
	return p_default;
}

Vector3 CocosSceneBuilder::to_vec3(const Variant &p_v, const Vector3 &p_default) {
	if (p_v.get_type() == Variant::DICTIONARY) {
		Dictionary d = p_v;
		return Vector3(d.get("x", p_default.x), d.get("y", p_default.y), d.get("z", p_default.z));
	}
	if (p_v.get_type() == Variant::FLOAT || p_v.get_type() == Variant::INT) {
		return Vector3(p_v, p_v, p_v);
	}
	return p_default;
}

Color CocosSceneBuilder::to_color(const Variant &p_v, const Color &p_default) {
	if (p_v.get_type() != Variant::DICTIONARY) {
		return p_default;
	}
	Dictionary d = p_v;
	if (d.has("r")) {
		return Color(float(d.get("r", 255)) / 255.0, float(d.get("g", 255)) / 255.0, float(d.get("b", 255)) / 255.0, float(d.get("a", 255)) / 255.0);
	}
	if (d.has("x")) { // cc.Vec4 colors (0..1) used by scene globals.
		return Color(d.get("x", 1.0), d.get("y", 1.0), d.get("z", 1.0), d.get("w", 1.0));
	}
	return p_default;
}

Quaternion CocosSceneBuilder::to_quat(const Variant &p_v) {
	if (p_v.get_type() != Variant::DICTIONARY) {
		return Quaternion();
	}
	Dictionary d = p_v;
	Quaternion q(d.get("x", 0.0), d.get("y", 0.0), d.get("z", 0.0), d.get("w", 1.0));
	return q.length_squared() > CMP_EPSILON ? q.normalized() : Quaternion();
}

String CocosSceneBuilder::rich_text_to_bbcode(const String &p_cocos) {
	// Cocos RichText uses HTML-like tags: <color=#ff0000>, <size=30>, <b>, <i>,
	// <u>, <outline color=.. width=..>, <br/>, <img src=..>, <on click=..>.
	String out;
	const int len = p_cocos.length();
	int i = 0;
	while (i < len) {
		const char32_t c = p_cocos[i];
		if (c == '[') {
			out += "[lb]";
			i++;
			continue;
		}
		if (c == '&') {
			static const char *entities[][2] = { { "&lt;", "<" }, { "&gt;", ">" }, { "&quot;", "\"" }, { "&apos;", "'" }, { "&nbsp;", " " }, { "&amp;", "&" } };
			bool found = false;
			for (const auto &entity : entities) {
				if (p_cocos.substr(i, strlen(entity[0])) == entity[0]) {
					out += entity[1];
					i += strlen(entity[0]);
					found = true;
					break;
				}
			}
			if (found) {
				continue;
			}
		}
		if (c != '<') {
			out += String::chr(c);
			i++;
			continue;
		}
		const int close = p_cocos.find_char('>', i);
		if (close < 0) {
			out += p_cocos.substr(i).replace("[", "[lb]");
			break;
		}
		String tag = p_cocos.substr(i + 1, close - i - 1).strip_edges();
		i = close + 1;
		const bool closing = tag.begins_with("/");
		if (closing) {
			tag = tag.substr(1).strip_edges();
		}
		String name = tag;
		String value;
		const int eq = tag.find_char('=');
		const int sp = tag.find_char(' ');
		if (eq >= 0 && (sp < 0 || eq < sp)) {
			name = tag.substr(0, eq).strip_edges();
			value = tag.substr(eq + 1).get_slicec(' ', 0).strip_edges().trim_prefix("\"").trim_suffix("\"").trim_prefix("'").trim_suffix("'");
		} else if (sp >= 0) {
			name = tag.substr(0, sp);
		}
		name = name.to_lower().trim_suffix("/");

		if (name == "br") {
			out += "\n";
		} else if (name == "b" || name == "i" || name == "u") {
			out += closing ? "[/" + name + "]" : "[" + name + "]";
		} else if (name == "color") {
			out += closing ? String("[/color]") : "[color=" + value + "]";
		} else if (name == "size") {
			out += closing ? String("[/font_size]") : "[font_size=" + value + "]";
		} else if (name == "outline") {
			if (closing) {
				out += "[/outline_color][/outline_size]";
			} else {
				String ocolor = "#000000";
				String owidth = "1";
				const Vector<String> parts = tag.split(" ", false);
				for (const String &part : parts) {
					const String k = part.get_slicec('=', 0).strip_edges();
					const String v = part.get_slicec('=', 1).strip_edges().trim_prefix("\"").trim_suffix("\"");
					if (k == "color") {
						ocolor = v;
					} else if (k == "width") {
						owidth = v;
					}
				}
				out += "[outline_size=" + itos(owidth.to_int() * 2) + "][outline_color=" + ocolor + "]";
			}
		}
		// Other tags (<img>, <on click>, unknown) are dropped; their inner text stays.
	}
	return out;
}

// ---------------------------------------------------------------------------
// Bookkeeping
// ---------------------------------------------------------------------------

CocosSceneBuilder::~CocosSceneBuilder() {
	for (Doc *d : docs) {
		memdelete(d);
	}
	for (KeyValue<String, Node *> &kv : model_instances) {
		if (kv.value) {
			memdelete(kv.value);
		}
	}
}

// "assets/a/b.scene", as in the Cocos project: a converted project reads its
// sources from a folder that is deleted at the end.
String CocosSceneBuilder::_source_name(const String &p_path) const {
	const String base = db->get_root().trim_suffix("/") + "/";
	return p_path.begins_with(base) ? "assets/" + p_path.substr(base.length()) : p_path;
}

void CocosSceneBuilder::_warn(const String &p_msg) {
	if (warnings.size() < 500) {
		warnings.push_back(p_msg.replace(db->get_root().trim_suffix("/") + "/", "assets/"));
	}
}

// False for a prefab that contains itself.
bool CocosSceneBuilder::_enter_prefab(const String &p_path) {
	if (prefab_stack.has(p_path)) {
		_warn_once("prefab_cycle:" + p_path, "Prefab '" + p_path + "' contains itself; the inner one is left out.");
		return false;
	}
	prefab_stack.push_back(p_path);
	return true;
}

void CocosSceneBuilder::_warn_once(const String &p_key, const String &p_msg) {
	if (warned.has(p_key)) {
		return;
	}
	warned.insert(p_key);
	_warn(p_msg);
}

CocosSceneBuilder::Doc *CocosSceneBuilder::_load_doc(const String &p_path) {
	if (!json_cache.has(p_path)) {
		const String text = FileAccess::get_file_as_string(p_path);
		if (text.is_empty()) {
			_warn("Could not read '" + p_path + "'.");
			return nullptr;
		}
		Variant parsed = JSON::parse_string(text);
		Array arr;
		if (parsed.get_type() == Variant::ARRAY) {
			arr = parsed;
		} else if (parsed.get_type() == Variant::DICTIONARY) {
			arr.push_back(parsed);
		} else {
			_warn("'" + p_path + "' is not a Cocos Creator JSON scene or prefab.");
			return nullptr;
		}
		json_cache[p_path] = arr;
	}

	Doc *doc = memnew(Doc);
	doc->path = p_path;
	// Each prefab instance gets its own copy so overrides can be applied to it.
	doc->objects = json_cache[p_path].duplicate(true);
	for (int i = 0; i < doc->objects.size(); i++) {
		if (doc->objects[i].get_type() != Variant::DICTIONARY) {
			continue;
		}
		Dictionary o = doc->objects[i];
		if (type_of(o) == "cc.Node") {
			doc->is_v2 = o.has("_contentSize") && !o.has("_lpos");
			break;
		}
	}
	for (int i = 0; doc->is_v2 && i < doc->objects.size(); i++) {
		if (doc->objects[i].get_type() == Variant::DICTIONARY) {
			Dictionary o = doc->objects[i];
			_upgrade_component(o);
		}
	}
	docs.push_back(doc);
	return doc;
}

Variant CocosSceneBuilder::_external(Doc *&r_doc, const Variant &p_ref) const {
	if (p_ref.get_type() != Variant::DICTIONARY || !Dictionary(p_ref).has("__external__")) {
		return p_ref;
	}
	const int index = Dictionary(p_ref)["__external__"];
	ERR_FAIL_INDEX_V(index, int(external_refs.size()), Variant());
	r_doc = external_refs[index].first;
	Dictionary ref;
	ref["__id__"] = external_refs[index].second;
	return ref;
}

int CocosSceneBuilder::_ref_id(const Variant &p_ref) const {
	if (p_ref.get_type() != Variant::DICTIONARY) {
		return -1;
	}
	Dictionary d = p_ref;
	if (!d.has("__id__")) {
		return -1;
	}
	return d["__id__"];
}

Dictionary CocosSceneBuilder::_obj(const Doc *p_doc, const Variant &p_ref) const {
	if (p_ref.get_type() != Variant::DICTIONARY) {
		return Dictionary();
	}
	Dictionary d = p_ref;
	if (!d.has("__id__")) {
		return d; // Inline object.
	}
	const int id = d["__id__"];
	if (id < 0 || id >= p_doc->objects.size() || p_doc->objects[id].get_type() != Variant::DICTIONARY) {
		return Dictionary();
	}
	return p_doc->objects[id];
}

String CocosSceneBuilder::_file_id_of(const Doc *p_doc, const Dictionary &p_obj) const {
	Dictionary info = _obj(p_doc, p_obj.get("_prefab", Variant()));
	if (info.is_empty()) {
		info = _obj(p_doc, p_obj.get("__prefab", Variant()));
	}
	return info.get("fileId", String());
}

void CocosSceneBuilder::_index_file_ids(Doc *p_doc) {
	for (int i = 0; i < p_doc->objects.size(); i++) {
		if (p_doc->objects[i].get_type() != Variant::DICTIONARY) {
			continue;
		}
		const String fid = _file_id_of(p_doc, p_doc->objects[i]);
		if (!fid.is_empty() && !p_doc->file_id_to_obj.has(fid)) {
			p_doc->file_id_to_obj[fid] = i;
		}
	}
}

// DragonBones: a DragonBonesArmature node (modules/dragonbones) reading the
// copied _ske.json / .dbbin, _tex.json and atlas image.
Node *CocosSceneBuilder::_make_dragonbones(Doc *p_doc, const Dictionary &p_comp) {
	if (!ClassDB::class_exists("DragonBonesArmature")) {
		_warn_once("no_dragonbones", "DragonBones armatures need the dragonbones module, which is not in this build; they are imported as empty nodes.");
		return nullptr;
	}
	Node *node = Object::cast_to<Node>(ClassDB::instantiate("DragonBonesArmature"));
	ERR_FAIL_NULL_V(node, nullptr);

	const String skeleton = _resolve_path(prop(p_comp, "dragonAsset", Variant()));
	const String atlas = _resolve_path(prop(p_comp, "dragonAtlasAsset", Variant()));
	if (skeleton.is_empty() || atlas.is_empty()) {
		_warn_once("db_missing_asset", "A DragonBones armature has no skeleton or atlas asset; it is imported without one.");
	} else {
		Ref<Resource> res = Object::cast_to<Resource>(ClassDB::instantiate("DragonBonesResource"));
		res->set("skeleton_file", db->resource_path(skeleton));
		res->set("atlas_file", db->resource_path(atlas));
		// The atlas names its image; Cocos keeps it next to the atlas.
		String image;
		Ref<JSON> json;
		json.instantiate();
		if (json->parse(FileAccess::get_file_as_string(atlas)) == OK && json->get_data().get_type() == Variant::DICTIONARY) {
			image = Dictionary(json->get_data()).get("imagePath", String());
		}
		String image_path = image.is_empty() ? atlas.get_basename() + ".png" : atlas.get_base_dir().path_join(image);
		const String image_res = db->resource_path(image_path);
		if (ResourceLoader::exists(image_res, "Texture2D")) {
			res->set("texture", ResourceLoader::load(image_res, "Texture2D"));
		} else {
			_warn_once("db_notex:" + image_path, "DragonBones atlas image '" + image_path + "' could not be loaded.");
		}
		node->set("resource", res);
	}

	node->set("armature_name", String(prop(p_comp, "armatureName", String())));
	node->set("animation", String(prop(p_comp, "animationName", String())));
	node->set("play_times", int(prop(p_comp, "playTimes", -1)));
	node->set("time_scale", double(prop(p_comp, "timeScale", 1.0)));
	node->set("debug_bones", bool(prop(p_comp, "debugBones", false)));
	if (p_comp.has("_color") && !to_color(p_comp["_color"]).is_equal_approx(Color(1, 1, 1, 1))) {
		// The armature draws through its own canvas items, which inherit
		// modulate (not self_modulate); Cocos children get the tint too.
		Object::cast_to<CanvasItem>(node)->set_modulate(to_color(p_comp["_color"]));
	}
	if (int(prop(p_comp, "defaultCacheMode", 0)) != 0) {
		_warn_once("db_cache", "DragonBones animation cache modes are not used: armatures always animate in real time.");
	}
	if (Array(prop(p_comp, "sockets", Array())).size() > 0) {
		_warn_once("db_sockets", "DragonBones sockets (nodes attached to bones) are imported as plain children that do not follow their bones.");
	}
	return node;
}

String CocosSceneBuilder::_resolve_path(const Variant &p_ref) const {
	if (p_ref.get_type() != Variant::DICTIONARY) {
		return String();
	}
	Dictionary d = p_ref;
	const String uuid = d.get("__uuid__", String());
	return uuid.is_empty() ? String() : db->get_path(uuid);
}

// ---------------------------------------------------------------------------
// Assets
// ---------------------------------------------------------------------------

Ref<Resource> CocosSceneBuilder::_load_asset(const Variant &p_ref, const String &p_type_hint) {
	if (p_ref.get_type() != Variant::DICTIONARY) {
		return Ref<Resource>();
	}
	Dictionary d = p_ref;
	const String uuid = d.get("__uuid__", String());
	if (uuid.is_empty()) {
		return Ref<Resource>();
	}
	const String path = db->get_path(uuid);
	if (path.is_empty()) {
		_warn_once("missing:" + uuid, vformat("Asset %s (%s) is not in the assets folder (built-in Cocos assets are not available).", uuid, String(d.get("__expectedType__", "unknown type"))));
		return Ref<Resource>();
	}
	if (!ResourceLoader::exists(db->resource_path(path), p_type_hint)) {
		_warn_once("noload:" + path, "'" + path + "' was found but Blazium could not import it as " + (p_type_hint.is_empty() ? String("a resource") : p_type_hint) + ".");
		return Ref<Resource>();
	}
	return ResourceLoader::load(db->resource_path(path), p_type_hint);
}

Ref<Texture2D> CocosSceneBuilder::_load_sprite_frame(const Variant &p_ref, Rect2 *r_region, Vector2 *r_raw_size, int *r_borders, Rect2 *r_margin) {
	if (p_ref.get_type() != Variant::DICTIONARY) {
		return Ref<Texture2D>();
	}
	Dictionary ref = p_ref;
	const String uuid = ref.get("__uuid__", String());
	if (uuid.is_empty()) {
		return Ref<Texture2D>();
	}
	const CocosAssetEntry *e = db->get(uuid);
	if (!e) {
		int border = 0;
		Ref<Texture2D> builtin = _builtin_sprite(uuid, &border);
		if (builtin.is_valid()) {
			if (r_region) {
				*r_region = Rect2(Vector2(), builtin->get_size());
			}
			if (r_raw_size) {
				*r_raw_size = builtin->get_size();
			}
			if (r_borders) {
				for (int i = 0; i < 4; i++) {
					r_borders[i] = border;
				}
			}
			if (r_margin) {
				*r_margin = Rect2();
			}
			return builtin;
		}
		_warn_once("missing:" + uuid, vformat("Sprite frame %s is not in the assets folder.", uuid));
		return Ref<Texture2D>();
	}
	const Dictionary &d = e->data;

	String tex_path = e->path;
	if (d.has("imageUuidOrDatabaseUri")) { // 3.x (also atlases / .plist frames)
		const String p = db->get_path(d["imageUuidOrDatabaseUri"]);
		if (!p.is_empty()) {
			tex_path = p;
		}
	} else if (d.has("rawTextureUuid")) { // 2.x
		const String p = db->get_path(d["rawTextureUuid"]);
		if (!p.is_empty()) {
			tex_path = p;
		}
	}

	if (!ResourceLoader::exists(db->resource_path(tex_path), "Texture2D")) {
		_warn_once("notex:" + tex_path, "Image '" + tex_path + "' for sprite frame '" + e->name + "' could not be loaded as a texture.");
		return Ref<Texture2D>();
	}
	Ref<Texture2D> tex = ResourceLoader::load(db->resource_path(tex_path), "Texture2D");
	if (tex.is_null()) {
		return tex;
	}
	const Vector2 tex_size = tex->get_size();

	Rect2 region(Vector2(), tex_size);
	if (d.has("width") && d.has("height")) {
		region = Rect2(d.get("trimX", 0), d.get("trimY", 0), d.get("width", tex_size.x), d.get("height", tex_size.y));
	}
	const Vector2 raw(d.get("rawWidth", region.size.x), d.get("rawHeight", region.size.y));
	const Vector2 frame_size = region.size;
	if (bool(d.get("rotated", false))) {
		tex = _unrotated_frame(*e, tex, region);
		region.position = Vector2();
	}
	if (r_region) {
		*r_region = region;
	}
	if (r_raw_size) {
		*r_raw_size = raw;
	}
	if (r_borders) {
		r_borders[SIDE_LEFT] = d.get("borderLeft", 0);
		r_borders[SIDE_TOP] = d.get("borderTop", 0);
		r_borders[SIDE_RIGHT] = d.get("borderRight", 0);
		r_borders[SIDE_BOTTOM] = d.get("borderBottom", 0);
	}
	if (r_margin) {
		// Transparent padding removed by Cocos' auto-trim. offsetX/offsetY are
		// the trimmed rect's center offset from the raw center (Y-up).
		const Vector2 pad = raw - frame_size;
		const Vector2 off(d.get("offsetX", 0.0), d.get("offsetY", 0.0));
		*r_margin = Rect2(Vector2(pad.x * 0.5 + off.x, pad.y * 0.5 - off.y), pad);
	}
	return tex;
}

// Atlases can store a frame turned by 90 degrees clockwise to save space, and
// Blazium has no such textures: the frame becomes a texture of its own, saved
// next to the atlas so that scenes share it. The region has the size of the
// upright frame.
Ref<Texture2D> CocosSceneBuilder::_unrotated_frame(const CocosAssetEntry &p_frame, const Ref<Texture2D> &p_atlas, const Rect2 &p_region) {
	const String key = "unrotated|" + p_frame.uuid;
	if (frame_cache.has(key)) {
		return frame_cache[key];
	}
	const String folder = db->resource_path(p_frame.path).get_basename() + "_frames";
	const String id = p_frame.uuid.get_slicec('@', 1);
	// The UUID is whatever the .meta says, so it must not lead to another folder.
	const String path = folder.path_join((id.is_empty() ? p_frame.uuid : p_frame.name + "_" + id).validate_filename()) + ".res";
	Ref<Texture2D> texture;
	if (ResourceLoader::exists(path, "Texture2D")) {
		texture = ResourceLoader::load(path, "Texture2D");
	}
	if (texture.is_null()) {
		const Rect2i stored(p_region.position, Vector2(p_region.size.y, p_region.size.x));
		Ref<Image> image = p_atlas->get_image();
		if (image.is_valid() && image->is_compressed() && image->decompress() != OK) {
			image.unref();
		}
		if (image.is_null() || !stored.has_area() || !Rect2i(Vector2i(), image->get_size()).encloses(stored)) {
			_warn_once("rotated:" + p_frame.uuid, "Sprite frame '" + p_frame.name + "' is rotated inside its atlas and could not be read.");
			frame_cache[key] = Ref<Texture2D>();
			return Ref<Texture2D>();
		}
		image = image->get_region(stored);
		image->rotate_90(COUNTERCLOCKWISE);
		texture = ImageTexture::create_from_image(image);
		if (DirAccess::make_dir_recursive_absolute(ProjectSettings::get_singleton()->globalize_path(folder)) == OK && ResourceSaver::save(texture, path, ResourceSaver::FLAG_COMPRESS) == OK) {
			texture->set_path(path);
		}
	}
	frame_cache[key] = texture;
	return texture;
}

// Stand-ins for the sprites built into the Cocos editor (default button,
// splash, toggle...). They are not part of a project's assets folder; without
// these, default-styled UI would import invisible.
Ref<Texture2D> CocosSceneBuilder::_builtin_sprite(const String &p_uuid, int *r_border) {
	enum Kind {
		WHITE,
		PANEL,
		PRESSED, // Darker panels.
		DISABLED,
		CIRCLE,
		CHECK,
	};
	struct Builtin {
		const char *uuid;
		const char *name;
		Kind kind;
	};
	static const Builtin builtins[] = {
		{ "7d8f9b89-4fd1-4c9f-a3ab-38ec7cded7ca", "default_sprite_splash", WHITE },
		{ "20835ba4-6145-4fbc-a58a-051ce700aa3e", "default_btn_normal", PANEL },
		{ "b730527c-3233-41c2-aaf7-7cdab58f9749", "default_panel", PANEL },
		{ "544e49d6-3f05-4fa8-9a9e-091f98fc2ce8", "default_btn_pressed", PRESSED },
		{ "951249e0-9f16-456d-8b85-a6ca954da16b", "default_btn_disabled", DISABLED },
		{ "bd1bcaba-bd7d-4a71-b143-997c882383e4", "default_editbox_bg", PANEL },
		{ "45828f25-b50d-4c52-a591-e19491a62b8c", "default_radio_button_on", CIRCLE },
		{ "afc47931-f066-46b0-90be-9fe61f213428", "default_scrollbar_vertical", PANEL },
		{ "ffb88a8f-af62-48f4-8f1d-3cb606443a43", "default_scrollbar_vertical_bg", PANEL },
		{ "28765e2f-040a-4c65-8e8c-f9d0bb79d863", "default_progressbar_bg", PANEL },
		// Creator 2.x.
		{ "a23235d1-15db-4b95-8439-a2e005bfff91", "default_sprite_splash", WHITE },
		{ "8cdb44ac-a3f6-449f-b354-7cd48cf84061", "default_sprite", PANEL },
		{ "f0048c10-f03e-4c97-b9d3-3506e1d58952", "default_btn_normal", PANEL },
		{ "e9ec654c-97a2-4787-9325-e6a10375219a", "default_btn_pressed", PRESSED },
		{ "29158224-f8dd-4661-a796-1ffab537140e", "default_btn_disabled", DISABLED },
		{ "9bbda31e-ad49-43c9-aaf2-f7d9896bac69", "default_panel", PANEL },
		{ "ff0e91c7-55c6-4086-a39f-cb6e457b8c3b", "default_editbox_bg", PANEL },
		{ "31d8962d-babb-4ec7-be19-8e9f54a4ea99", "default_scrollbar_bg", PANEL },
		{ "6827ca32-0107-4552-bab2-dfb31799bb44", "default_toggle_normal", PANEL },
		{ "90004ad6-2f6d-40e1-93ef-b714375c6f06", "default_toggle_checkmark", CHECK },
		{ "e7aba14b-f956-4480-b254-8d57832e273f", "default_radio_button_off", CIRCLE },
		{ "11bdc4b0-64a8-4eb7-a2a7-9fb9e233e977", "default_toggle_normal", PANEL },
		{ "57520716-48c8-4a19-8acf-41c9f8777fb0", "default_sprite", PANEL },
		{ "f12a23c4-b924-4322-a260-3d982428f1e8", "default_radio_button", CIRCLE },
		{ "158e7e52-3220-4cd7-9694-713e0e6e8278", "default_toggle_checkmark", CHECK },
	};
	const String base = CocosUUID::base(p_uuid);
	const Builtin *found = nullptr;
	for (const Builtin &b : builtins) {
		if (base == b.uuid) {
			found = &b;
			break;
		}
	}
	if (!found) {
		return Ref<Texture2D>();
	}
	const bool panel = found->kind == PANEL || found->kind == PRESSED || found->kind == DISABLED;
	*r_border = panel ? 10 : 0;
	if (builtin_cache.has(base)) {
		return builtin_cache[base];
	}

	const int size = found->kind == WHITE ? 2 : 32;
	Ref<Image> img = Image::create_empty(size, size, false, Image::FORMAT_RGBA8);
	const float shade = found->kind == PRESSED ? 0.75 : (found->kind == DISABLED ? 0.6 : 0.95);
	const Color fill(shade, shade, shade, 1.0);
	const Color edge(0.55, 0.55, 0.58, 1.0);
	for (int y = 0; y < size; y++) {
		for (int x = 0; x < size; x++) {
			Color c(1, 1, 1, 1);
			const Vector2 p(x + 0.5, y + 0.5);
			if (panel) {
				// Rounded rectangle, radius 6, 1px border.
				const float r = 6.0;
				const Vector2 q(MAX(MAX(r - p.x, p.x - (size - r)), 0.0f), MAX(MAX(r - p.y, p.y - (size - r)), 0.0f));
				const float d = q.length() - r; // <= 0 inside the rounded corner arc
				const bool corner = q.x > 0 && q.y > 0;
				const float dist_edge = corner ? -d : MIN(MIN(p.x, p.y), MIN(size - p.x, size - p.y));
				c = dist_edge < 0 ? Color(0, 0, 0, 0) : (dist_edge < 1.0 ? edge : fill);
			} else if (found->kind == CIRCLE) {
				const float d = p.distance_to(Vector2(size, size) * 0.5);
				c = d > size * 0.5 ? Color(0, 0, 0, 0) : (d > size * 0.5 - 1.5 ? edge : fill);
			} else if (found->kind == CHECK) {
				// Two thick strokes forming a check mark.
				const Vector2 a(7, 17), b(13, 23), e2(25, 9);
				const float d1 = Geometry2D::get_closest_point_to_segment(p, a, b).distance_to(p);
				const float d2 = Geometry2D::get_closest_point_to_segment(p, b, e2).distance_to(p);
				c = MIN(d1, d2) < 2.5 ? Color(0.2, 0.2, 0.2, 1) : Color(0, 0, 0, 0);
			}
			img->set_pixel(x, y, c);
		}
	}
	Ref<ImageTexture> tex = ImageTexture::create_from_image(img);
	tex->set_name(found->name);
	builtin_cache[base] = tex;
	_warn_once("builtin:" + base, String("Cocos built-in sprite '") + found->name + "' is replaced by a generated placeholder; swap in your own art.");
	return tex;
}

Ref<Texture2D> CocosSceneBuilder::_frame_texture(const String &p_uuid, const Ref<Texture2D> &p_tex, const Rect2 &p_region, const Rect2 &p_margin) {
	if (p_tex.is_null()) {
		return p_tex;
	}
	const bool full = p_region.position == Vector2() && p_region.size == p_tex->get_size();
	if (full && p_margin.size == Vector2()) {
		return p_tex;
	}
	const String key = p_uuid + "|" + String(Variant(p_margin));
	if (frame_cache.has(key)) {
		return frame_cache[key];
	}
	Ref<AtlasTexture> atlas;
	atlas.instantiate();
	atlas->set_atlas(p_tex);
	atlas->set_region(p_region);
	atlas->set_margin(p_margin);
	frame_cache[key] = atlas;
	return atlas;
}

Ref<Material> CocosSceneBuilder::_load_material(const Variant &p_ref) {
	if (p_ref.get_type() != Variant::DICTIONARY) {
		return Ref<Material>();
	}
	Dictionary ref = p_ref;
	const String uuid = ref.get("__uuid__", String());
	if (uuid.is_empty()) {
		return Ref<Material>();
	}
	if (material_cache.has(uuid)) {
		return material_cache[uuid];
	}
	material_cache[uuid] = Ref<Material>();

	const String path = db->get_path(uuid);
	if (path.is_empty() && CocosUUID::base(uuid) == "d3c7820c-2a98-4429-8bc7-b8453bc9ac41") {
		return Ref<Material>(); // Cocos' built-in default material: Blazium's default stands in.
	}
	if (path.is_empty()) {
		_warn_once("missing:" + uuid, vformat("Material %s is not in the assets folder (built-in Cocos materials are not available).", uuid));
		return Ref<Material>();
	}
	if (path.get_extension().to_lower() != "mtl") {
		// Material embedded in a model file: let the model's own import provide it.
		return Ref<Material>();
	}
	Variant parsed = JSON::parse_string(FileAccess::get_file_as_string(path));
	Dictionary mtl;
	if (parsed.get_type() == Variant::DICTIONARY) {
		mtl = parsed;
	} else if (parsed.get_type() == Variant::ARRAY && Array(parsed).size() > 0) {
		mtl = Array(parsed)[0];
	}
	if (mtl.is_empty()) {
		return Ref<Material>();
	}

	Ref<StandardMaterial3D> mat;
	mat.instantiate();
	mat->set_name(mtl.get("_name", path.get_file().get_basename()));

	const String effect = Dictionary(mtl.get("_effectAsset", Dictionary())).get("__uuid__", String());
	if (effect == BUILTIN_UNLIT_EFFECT) {
		mat->set_shading_mode(BaseMaterial3D::SHADING_MODE_UNSHADED);
	}

	Array props = mtl.get("_props", Array());
	Dictionary p = props.size() > 0 && props[0].get_type() == Variant::DICTIONARY ? Dictionary(props[0]) : Dictionary();

	const Variant main_color = p.get("mainColor", p.get("albedo", Variant()));
	if (main_color.get_type() == Variant::DICTIONARY) {
		const Color c = to_color(main_color);
		mat->set_albedo(c);
		if (c.a < 0.999) {
			mat->set_transparency(BaseMaterial3D::TRANSPARENCY_ALPHA);
		}
	}
	const Variant main_tex = p.get("mainTexture", p.get("albedoMap", Variant()));
	if (main_tex.get_type() == Variant::DICTIONARY) {
		Ref<Texture2D> t = _load_asset(main_tex, "Texture2D");
		if (t.is_valid()) {
			mat->set_texture(BaseMaterial3D::TEXTURE_ALBEDO, t);
		}
	}
	if (p.has("roughness")) {
		mat->set_roughness(p["roughness"]);
	}
	if (p.has("metallic")) {
		mat->set_metallic(p["metallic"]);
	}
	if (p.has("normalMap")) {
		Ref<Texture2D> t = _load_asset(p["normalMap"], "Texture2D");
		if (t.is_valid()) {
			mat->set_feature(BaseMaterial3D::FEATURE_NORMAL_MAPPING, true);
			mat->set_texture(BaseMaterial3D::TEXTURE_NORMAL, t);
		}
	}
	if (p.has("emissive")) {
		const Color em = to_color(p["emissive"], Color(0, 0, 0));
		if (em.get_luminance() > 0.0) {
			mat->set_feature(BaseMaterial3D::FEATURE_EMISSION, true);
			mat->set_emission(em);
		}
	}
	if (p.has("alphaThreshold")) {
		Array defines = mtl.get("_defines", Array());
		Dictionary def0 = defines.size() > 0 && defines[0].get_type() == Variant::DICTIONARY ? Dictionary(defines[0]) : Dictionary();
		if (bool(def0.get("USE_ALPHA_TEST", false))) {
			mat->set_transparency(BaseMaterial3D::TRANSPARENCY_ALPHA_SCISSOR);
			mat->set_alpha_scissor_threshold(p["alphaThreshold"]);
		}
	}
	material_cache[uuid] = mat;
	return mat;
}

static void _collect_meshes(Node *p_node, Vector<Ref<Mesh>> &r_meshes, Vector<String> &r_names) {
	if (MeshInstance3D *mi = Object::cast_to<MeshInstance3D>(p_node)) {
		Ref<Mesh> m = mi->get_mesh();
		if (m.is_valid() && !r_meshes.has(m)) {
			r_meshes.push_back(m);
			r_names.push_back(m->get_name().is_empty() ? String(mi->get_name()) : m->get_name());
		}
	}
	for (int i = 0; i < p_node->get_child_count(); i++) {
		_collect_meshes(p_node->get_child(i), r_meshes, r_names);
	}
}

Ref<Mesh> CocosSceneBuilder::_load_mesh(const Variant &p_ref, const String &p_node_name) {
	if (p_ref.get_type() != Variant::DICTIONARY) {
		return Ref<Mesh>();
	}
	const String uuid = Dictionary(p_ref).get("__uuid__", String());
	if (uuid.is_empty()) {
		return Ref<Mesh>();
	}
	const CocosAssetEntry *e = db->get(uuid);
	if (!e && uuid.contains_char('@')) {
		// Known model, unknown sub-asset id: the reference predates a reimport
		// of the model in Cocos. With a single mesh there is only one candidate.
		const CocosAssetEntry *model = db->get(CocosUUID::base(uuid));
		if (model && _is_model_file(model->path)) {
			model_mesh_cache.erase(model->path); // (re)collect below
			if (ResourceLoader::exists(db->resource_path(model->path), "PackedScene")) {
				Ref<PackedScene> ps = ResourceLoader::load(db->resource_path(model->path), "PackedScene");
				Node *inst = ps.is_valid() ? ps->instantiate() : nullptr;
				Vector<Ref<Mesh>> meshes;
				Vector<String> names;
				if (inst) {
					_collect_meshes(inst, meshes, names);
					memdelete(inst);
				}
				if (meshes.size() == 1) {
					_warn_once("stale:" + uuid, "Mesh " + uuid + " refers to a sub-asset id that '" + model->path + "' no longer has; using its only mesh.");
					return meshes[0];
				}
			}
			_warn_once("stale:" + uuid, "Mesh " + uuid + " refers to a sub-asset id that '" + model->path + "' no longer has.");
			return Ref<Mesh>();
		}
	}
	if (!e) {
		// Most likely one of Cocos' built-in primitives (Create > 3D Object).
		// They all live in the editor's internal primitives.fbx; the sub-asset
		// id says which one. Fall back on the node's default name otherwise.
		static const char *PRIMITIVES_UUID = "1263d74c-8167-4928-91a6-4e2672411f47";
		String n = p_node_name.to_lower();
		if (CocosUUID::base(uuid) == PRIMITIVES_UUID) {
			const String sub = uuid.get_slicec('@', 1);
			const char *by_id[][2] = {
				{ "a804a", "cube" },
				{ "17020", "sphere" },
				{ "2e76e", "plane" },
				{ "801ec", "capsule" },
				{ "38fd2", "cone" },
				{ "fc873", "quad" },
				{ "40ece", "torus" },
				{ "8abdc", "cylinder" },
			};
			for (const auto &pair : by_id) {
				if (sub == pair[0]) {
					n = pair[1];
					break;
				}
			}
		}
		// Creator 2.x's own.
		if (uuid == "046f172c-1574-488b-bbb8-6415a9adb96d") {
			n = "box";
		} else if (uuid == "3bbdb0f6-c5f6-45de-9f33-8b5cbafb4d6d") {
			n = "sphere";
		} else if (uuid == "a1ef2fc9-9c57-418a-8f69-6bed9a7a0e7f") {
			n = "plane";
		}
		Ref<PrimitiveMesh> prim;
		if (n.begins_with("cube") || n.begins_with("box")) {
			prim = memnew(BoxMesh);
		} else if (n.begins_with("sphere")) {
			prim = memnew(SphereMesh);
		} else if (n.begins_with("capsule")) {
			prim = memnew(CapsuleMesh);
		} else if (n.begins_with("cylinder")) {
			prim = memnew(CylinderMesh);
		} else if (n.begins_with("cone")) {
			Ref<CylinderMesh> cone = memnew(CylinderMesh);
			cone->set_top_radius(0.0);
			cone->set_height(1.0);
			prim = cone;
		} else if (n.begins_with("plane")) {
			Ref<PlaneMesh> plane = memnew(PlaneMesh);
			plane->set_size(Size2(10, 10));
			prim = plane;
		} else if (n.begins_with("quad")) {
			prim = memnew(QuadMesh);
		} else if (n.begins_with("torus")) {
			Ref<TorusMesh> torus = memnew(TorusMesh);
			torus->set_inner_radius(0.3); // Cocos: radius 0.4, tube 0.1.
			torus->set_outer_radius(0.5);
			prim = torus;
		}
		if (prim.is_valid()) {
			return prim;
		}
		_warn_once("missing:" + uuid, vformat("Mesh %s is not in the assets folder (built-in Cocos meshes are only recognized by node name).", uuid));
		return Ref<Mesh>();
	}

	const String model_path = e->path;
	if (!model_mesh_cache.has(model_path)) {
		Vector<Ref<Mesh>> meshes;
		Vector<String> names;
		if (ResourceLoader::exists(db->resource_path(model_path), "PackedScene")) {
			Ref<PackedScene> ps = ResourceLoader::load(db->resource_path(model_path), "PackedScene");
			if (ps.is_valid()) {
				Node *inst = ps->instantiate();
				if (inst) {
					_collect_meshes(inst, meshes, names);
					memdelete(inst);
				}
			}
		}
		if (meshes.is_empty()) {
			_warn_once("nomodel:" + model_path, "Model '" + model_path + "' could not be loaded, so its meshes are missing.");
		}
		model_mesh_cache[model_path] = meshes;
		model_mesh_names[model_path] = names;
	}
	const Vector<Ref<Mesh>> &meshes = model_mesh_cache[model_path];
	const Vector<String> &names = model_mesh_names[model_path];
	const String want = e->name.trim_suffix(".mesh");
	// Blazium puts the file's name in front of the mesh's.
	const String prefixed = model_path.get_file().get_basename() + "_" + want;
	for (const String &name : { want, prefixed, prefixed.validate_node_name() }) {
		for (int i = 0; i < meshes.size(); i++) {
			if (names[i] == name) {
				return meshes[i];
			}
		}
	}
	const int index = e->data.get("gltfIndex", -1);
	if (meshes.size() > 1) {
		_warn_once("mesh_guess:" + model_path, "Model '" + model_path + "' has several meshes, and '" + want + "' was not found by its name: check that the right one is shown.");
	}
	if (index >= 0 && index < meshes.size()) {
		return meshes[index];
	}
	return meshes.is_empty() ? Ref<Mesh>() : meshes[0];
}

// ---------------------------------------------------------------------------
// Transforms
// ---------------------------------------------------------------------------

Rect2 CocosSceneBuilder::Content::rect() const {
	// Cocos content box: bottom-left at (-ax*w, -ay*h), Y-up. Flipped to Y-down,
	// its top-left corner is at (-ax*w, -(1-ay)*h).
	return Rect2(Vector2(-anchor.x * size.x, -(1.0 - anchor.y) * size.y), size);
}

CocosSceneBuilder::Content CocosSceneBuilder::_get_content(const Doc *p_doc, const Dictionary &p_node, const LocalVector<Pair<Doc *, Dictionary>> &p_comps) const {
	Content c;
	for (const Pair<Doc *, Dictionary> &comp : p_comps) {
		if (type_of(comp.second) == "cc.UITransform") { // 3.x
			c.size = to_vec2(prop(comp.second, "contentSize"), Vector2(100, 100));
			c.anchor = to_vec2(prop(comp.second, "anchorPoint"), Vector2(0.5, 0.5));
			c.has_size = true;
			break;
		}
	}
	if (!c.has_size && p_node.has("_contentSize")) { // 2.x
		c.size = to_vec2(p_node["_contentSize"]);
		c.anchor = to_vec2(p_node.get("_anchorPoint", Variant()), Vector2(0.5, 0.5));
		c.has_size = true;
	}
	// A negative size spans the same box as the positive size with the anchor
	// mirrored; Cocos then draws the content flipped.
	if (c.size.x < 0) {
		c.size.x = -c.size.x;
		c.anchor.x = 1.0 - c.anchor.x;
		c.flip_h = true;
	}
	if (c.size.y < 0) {
		c.size.y = -c.size.y;
		c.anchor.y = 1.0 - c.anchor.y;
		c.flip_v = true;
	}
	return c;
}

static Array _trs_array(const Dictionary &p_node) {
	Variant trs = p_node.get("_trs", Variant());
	if (trs.get_type() == Variant::DICTIONARY) {
		return Dictionary(trs).get("array", Array());
	}
	if (trs.get_type() == Variant::ARRAY) {
		return trs;
	}
	return Array();
}

Vector2 CocosSceneBuilder::Parent::anchor_point() const {
	if (kind != CONTROL) {
		return Vector2();
	}
	return Vector2(content.anchor.x * content.size.x, (1.0 - content.anchor.y) * content.size.y);
}

void CocosSceneBuilder::_read_local_2d(const Dictionary &n, Vector2 &r_pos, double &r_angle_deg, Vector2 &r_scale) {
	const Array trs = _trs_array(n);
	Vector3 pos;
	Vector3 scale(1, 1, 1);
	double angle_deg = 0.0;

	if (n.has("_lpos")) {
		pos = to_vec3(n["_lpos"]);
	} else if (trs.size() >= 10) {
		pos = Vector3(trs[0], trs[1], trs[2]);
	} else if (n.has("_position")) {
		pos = to_vec3(n["_position"]);
	}

	if (n.has("_euler")) {
		angle_deg = to_vec3(n["_euler"]).z;
	} else if (n.has("_eulerAngles")) {
		angle_deg = to_vec3(n["_eulerAngles"]).z;
	} else if (n.has("_lrot") || n.has("_quat") || trs.size() >= 10) {
		Quaternion q;
		if (n.has("_lrot")) {
			q = to_quat(n["_lrot"]);
		} else if (n.has("_quat")) {
			q = to_quat(n["_quat"]);
		} else {
			q = Quaternion(trs[3], trs[4], trs[5], trs[6]);
		}
		angle_deg = Math::rad_to_deg(2.0 * Math::atan2((double)q.z, (double)q.w));
	} else if (n.has("_rotationX")) {
		angle_deg = -double(n["_rotationX"]); // Old 2.x rotation was clockwise.
	}

	if (n.has("_lscale")) {
		scale = to_vec3(n["_lscale"], Vector3(1, 1, 1));
	} else if (trs.size() >= 10) {
		scale = Vector3(trs[7], trs[8], trs[9]);
	} else if (n.has("_scale")) {
		scale = to_vec3(n["_scale"], Vector3(1, 1, 1));
	} else if (n.has("_scaleX")) {
		scale = Vector3(n["_scaleX"], n.get("_scaleY", 1.0), 1);
	}
	// Cocos is Y-up: flip into Blazium's Y-down.
	r_pos = Vector2(pos.x, -pos.y);
	r_angle_deg = angle_deg;
	r_scale = Vector2(scale.x, scale.y);
}

void CocosSceneBuilder::_apply_transform_2d(Node *p_node, const Dictionary &n, bool p_is_canvas, const Content &p_content, const Parent &p_parent) {
	Node2D *n2 = Object::cast_to<Node2D>(p_node);
	if (!n2) {
		return;
	}
	if (p_is_canvas) {
		// Cocos lays the Canvas over the screen at runtime. Put its anchor where
		// the anchor sits in a design-resolution viewport.
		const Vector2 s = p_content.size;
		n2->set_position(Vector2(s.x * p_content.anchor.x, s.y * (1.0 - p_content.anchor.y)));
		return;
	}
	Vector2 pos;
	double angle_deg = 0.0;
	Vector2 scale;
	_read_local_2d(n, pos, angle_deg, scale);
	// Cocos positions are relative to the parent's anchor point.
	n2->set_position(p_parent.anchor_point() + pos);
	n2->set_rotation(-Math::deg_to_rad(angle_deg));
	n2->set_scale(scale);
}

Rect2 CocosSceneBuilder::_apply_ui_layout(Control *c, const Dictionary &n, bool p_is_canvas, const Content &p_content, const Parent &p_parent, const Dictionary &p_widget) {
	const Vector2 size = p_content.size;
	const Vector2 pivot(p_content.anchor.x * size.x, (1.0 - p_content.anchor.y) * size.y);
	c->set_pivot_offset(pivot);
	// When content outgrows its box (a Label wider than its rect, say), grow
	// around the Cocos anchor like Cocos does, not only to the right/bottom.
	auto grow = [](double p_a) { return p_a < 0.01 ? Control::GROW_DIRECTION_END : (p_a > 0.99 ? Control::GROW_DIRECTION_BEGIN : Control::GROW_DIRECTION_BOTH); };
	c->set_h_grow_direction(grow(p_content.anchor.x));
	c->set_v_grow_direction(grow(1.0 - p_content.anchor.y));

	if (p_is_canvas) {
		// The Canvas fills the screen; its children anchor to its center (or
		// wherever its anchor is), like Cocos keeps them.
		c->set_anchors_and_offsets_preset(Control::PRESET_FULL_RECT);
		return Rect2(Vector2(), size);
	}

	Vector2 pos;
	double angle_deg = 0.0;
	Vector2 scale;
	_read_local_2d(n, pos, angle_deg, scale);
	c->set_rotation(-Math::deg_to_rad(angle_deg));
	c->set_scale(scale);

	if (p_parent.kind != Parent::CONTROL) {
		// Under a Node2D (or nothing) anchors have no parent rect: place the
		// box directly, relative to the parent's origin.
		for (int side = 0; side < 4; side++) {
			c->set_anchor(Side(side), 0.0, false, false);
		}
		const Vector2 tl = pos - pivot;
		c->set_offset(SIDE_LEFT, tl.x);
		c->set_offset(SIDE_TOP, tl.y);
		c->set_offset(SIDE_RIGHT, tl.x + size.x);
		c->set_offset(SIDE_BOTTOM, tl.y + size.y);
		return Rect2(tl, size);
	}

	// Default: pinned to the parent's anchor point, which is how a Cocos node
	// without a Widget behaves when its parent resizes.
	const Vector2 psize = p_parent.content.size;
	const Vector2 pa(p_parent.content.anchor.x, 1.0 - p_parent.content.anchor.y);
	const Vector2 tl = p_parent.anchor_point() + pos - pivot;
	float anchors[4] = { (float)pa.x, (float)pa.y, (float)pa.x, (float)pa.y }; // L T R B
	float offsets[4] = { (float)(tl.x - pa.x * psize.x), (float)(tl.y - pa.y * psize.y), 0, 0 };
	offsets[SIDE_RIGHT] = offsets[SIDE_LEFT] + size.x;
	offsets[SIDE_BOTTOM] = offsets[SIDE_TOP] + size.y;

	// Blazium anchors can only refer to the parent. A Widget aligned to some
	// other node keeps the position Cocos saved (correct at design size).
	const bool other_target = !p_widget.is_empty() && prop(p_widget, "target").get_type() == Variant::DICTIONARY;
	if (other_target) {
		_warn_once("widget_target", "Widgets aligned to a node other than their parent keep their saved position (no adaptive alignment).");
	}
	if (!p_widget.is_empty() && !other_target && bool(prop(p_widget, "enabled", true))) {
		// cc.Widget align flags: TOP=1 MID=2 BOT=4 LEFT=8 CENTER=16 RIGHT=32.
		const int flags = prop(p_widget, "alignFlags", 0);
		auto val = [&](const char *p_name) { return double(prop(p_widget, p_name, 0.0)); };
		auto abs_flag = [&](const char *p_name) { return bool(prop(p_widget, p_name, true)); };
		const bool l = flags & 8, r = flags & 32, hc = flags & 16;
		const bool t = flags & 1, b = flags & 4, vc = flags & 2;
		// Values are pixels, or fractions of the parent when not absolute.
		const double left = val("left"), right = val("right"), top = val("top"), bottom = val("bottom");
		const double hcv = val("horizontalCenter"), vcv = val("verticalCenter");
		const bool al = abs_flag("isAbsLeft"), ar = abs_flag("isAbsRight"), at = abs_flag("isAbsTop"), ab = abs_flag("isAbsBottom");
		const bool ahc = abs_flag("isAbsHorizontalCenter"), avc = abs_flag("isAbsVerticalCenter");

		// Cocos aligns the node's *scaled* box. Blazium scales around the pivot,
		// so shift the unscaled box: visual_min = L + p - s*p, visual_max = L + p + s*(w - p).
		const double dx_left = (1.0 - scale.x) * pivot.x; // visual left  - L
		const double dx_right = scale.x * size.x + (1.0 - scale.x) * pivot.x - size.x; // visual right - (L + w)
		const double dx_center = scale.x * size.x * 0.5 + (1.0 - scale.x) * pivot.x - size.x * 0.5;
		const double dy_top = (1.0 - scale.y) * pivot.y;
		const double dy_bottom = scale.y * size.y + (1.0 - scale.y) * pivot.y - size.y;
		const double dy_center = scale.y * size.y * 0.5 + (1.0 - scale.y) * pivot.y - size.y * 0.5;
		// Between two sides, the scaled box is the one that fills the space.
		auto unscale = [&](Side p_from, Side p_to, double p_scale, double p_pivot) {
			if (p_scale <= 0.0 || Math::is_equal_approx(p_scale, 1.0)) {
				return;
			}
			const double length = anchors[p_to] - anchors[p_from];
			const double extra = offsets[p_to] - offsets[p_from];
			anchors[p_from] += p_pivot * length * (1.0 - 1.0 / p_scale);
			offsets[p_from] += p_pivot * extra * (1.0 - 1.0 / p_scale);
			anchors[p_to] = anchors[p_from] + length / p_scale;
			offsets[p_to] = offsets[p_from] + extra / p_scale;
		};
		if (l || r) {
			anchors[SIDE_LEFT] = l ? (al ? 0.0 : left) : (ar ? 1.0 : 1.0 - right);
			anchors[SIDE_RIGHT] = r ? (ar ? 1.0 : 1.0 - right) : anchors[SIDE_LEFT];
			if (l && r) {
				offsets[SIDE_LEFT] = al ? left : 0.0;
				offsets[SIDE_RIGHT] = ar ? -right : 0.0;
				unscale(SIDE_LEFT, SIDE_RIGHT, scale.x, size.x > 0.0 ? pivot.x / size.x : 0.5);
			} else if (l) {
				offsets[SIDE_LEFT] = (al ? left : 0.0) - dx_left;
				offsets[SIDE_RIGHT] = offsets[SIDE_LEFT] + size.x;
			} else {
				offsets[SIDE_RIGHT] = (ar ? -right : 0.0) - dx_right;
				offsets[SIDE_LEFT] = offsets[SIDE_RIGHT] - size.x;
			}
		} else if (hc) {
			anchors[SIDE_LEFT] = anchors[SIDE_RIGHT] = ahc ? 0.5 : 0.5 + hcv;
			offsets[SIDE_LEFT] = (ahc ? hcv : 0.0) - size.x * 0.5 - dx_center;
			offsets[SIDE_RIGHT] = offsets[SIDE_LEFT] + size.x;
		}
		if (t || b) {
			anchors[SIDE_TOP] = t ? (at ? 0.0 : top) : (ab ? 1.0 : 1.0 - bottom);
			anchors[SIDE_BOTTOM] = b ? (ab ? 1.0 : 1.0 - bottom) : anchors[SIDE_TOP];
			if (t && b) {
				offsets[SIDE_TOP] = at ? top : 0.0;
				offsets[SIDE_BOTTOM] = ab ? -bottom : 0.0;
				unscale(SIDE_TOP, SIDE_BOTTOM, scale.y, size.y > 0.0 ? pivot.y / size.y : 0.5);
			} else if (t) {
				offsets[SIDE_TOP] = (at ? top : 0.0) - dy_top;
				offsets[SIDE_BOTTOM] = offsets[SIDE_TOP] + size.y;
			} else {
				offsets[SIDE_BOTTOM] = (ab ? -bottom : 0.0) - dy_bottom;
				offsets[SIDE_TOP] = offsets[SIDE_BOTTOM] - size.y;
			}
		} else if (vc) {
			// Cocos' vertical center is Y-up.
			anchors[SIDE_TOP] = anchors[SIDE_BOTTOM] = avc ? 0.5 : 0.5 - vcv;
			offsets[SIDE_TOP] = (avc ? -vcv : 0.0) - size.y * 0.5 - dy_center;
			offsets[SIDE_BOTTOM] = offsets[SIDE_TOP] + size.y;
		}
	}
	for (int side = 0; side < 4; side++) {
		c->set_anchor(Side(side), anchors[side], false, true); // L,T then R,B: pushing keeps L<=R.
	}
	for (int side = 0; side < 4; side++) {
		c->set_offset(Side(side), offsets[side]);
	}
	return Rect2(tl, size);
}

// Blazium containers decide child positions themselves. Use one only when its
// arrangement reproduces the positions Cocos saved (which already include the
// layout's result); otherwise the exact saved positions are kept.
bool CocosSceneBuilder::_container_matches_baked(Container *p_container, const Dictionary &lc, const Content &p_content, const LocalVector<Control *> &p_items, const LocalVector<Control *> &p_spacers) {
	const Vector2 box = p_content.size;
	const double tol = 1.0;
	auto baked = [&](Control *p_item, Rect2 &r_rect) {
		const NodeInfo *ii = node_info.getptr(p_item);
		if (!ii) {
			return false;
		}
		r_rect = ii->baked_rect;
		return true;
	};
	for (Control *item : p_items) {
		// Text-sized controls can be larger than Cocos' box with Blazium fonts,
		// which would make the container grow.
		const Vector2 msz = item->get_custom_minimum_size();
		if (msz.x <= 0.0 || msz.y <= 0.0 || Object::cast_to<Label>(item) || Object::cast_to<RichTextLabel>(item) || Object::cast_to<LineEdit>(item) || item->get_scale() != Vector2(1, 1) || !Math::is_zero_approx(item->get_rotation())) {
			return false;
		}
	}
	if (GridContainer *grid = Object::cast_to<GridContainer>(p_container)) {
		const int cols = grid->get_columns();
		const double sx = prop(lc, "spacingX", 0.0), sy = prop(lc, "spacingY", 0.0);
		Vector<double> col_w, row_h;
		col_w.resize(cols);
		col_w.fill(0.0);
		for (uint32_t i = 0; i < p_items.size(); i++) {
			const int c = i % cols, r = i / cols;
			if (r >= row_h.size()) {
				row_h.push_back(0.0);
			}
			const Vector2 sz = p_items[i]->get_custom_minimum_size();
			col_w.write[c] = MAX(col_w[c], sz.x);
			row_h.write[r] = MAX(row_h[r], sz.y);
		}
		double total_w = 0.0, total_h = 0.0;
		for (double w : col_w) {
			total_w += w;
		}
		for (double h : row_h) {
			total_h += h;
		}
		total_w += sx * MAX(0, cols - 1);
		total_h += sy * MAX(0, row_h.size() - 1);
		if (total_w > box.x + tol || total_h > box.y + tol) {
			return false;
		}
		for (uint32_t i = 0; i < p_items.size(); i++) {
			const int c = i % cols, r = i / cols;
			double x = 0.0, y = 0.0;
			for (int k = 0; k < c; k++) {
				x += col_w[k] + sx;
			}
			for (int k = 0; k < r; k++) {
				y += row_h[k] + sy;
			}
			const Vector2 sz = p_items[i]->get_custom_minimum_size();
			const Vector2 tl(x + (col_w[c] - sz.x) * 0.5, y + (row_h[r] - sz.y) * 0.5);
			Rect2 b;
			if (!baked(p_items[i], b) || (b.position - tl).length() > tol) {
				return false;
			}
		}
		return true;
	}

	BoxContainer *bx = Object::cast_to<BoxContainer>(p_container);
	if (!bx) {
		return false;
	}
	const bool horizontal = Object::cast_to<HBoxContainer>(bx) != nullptr;
	const int axis = horizontal ? 0 : 1;
	const double sep = prop(lc, horizontal ? "spacingX" : "spacingY", 0.0);
	LocalVector<Control *> seq;
	if (p_spacers.size() > 0 && String(p_spacers[0]->get_name()) == "_PaddingStart") {
		seq.push_back(p_spacers[0]);
	}
	for (Control *item : p_items) {
		seq.push_back(item);
	}
	for (Control *sp : p_spacers) {
		if (String(sp->get_name()) == "_PaddingEnd") {
			seq.push_back(sp);
		}
	}
	double total = 0.0;
	for (uint32_t i = 0; i < seq.size(); i++) {
		total += seq[i]->get_custom_minimum_size()[axis] + (i > 0 ? sep : 0.0);
	}
	if (total > box[axis] + tol) {
		return false;
	}
	for (Control *item : p_items) {
		if (item->get_custom_minimum_size()[1 - axis] > box[1 - axis] + tol) {
			return false; // The box would widen to fit the item.
		}
	}
	if (int(prop(lc, "resizeMode", 0)) == 2 && Math::abs(total - box[axis]) > tol) {
		return false; // RESIZE_CHILDREN: EXPAND_FILL would redistribute any leftover space.
	}
	const bool rtl = bx->get_layout_direction() == Control::LAYOUT_DIRECTION_RTL;
	const bool end = bx->get_alignment() == BoxContainer::ALIGNMENT_END;
	double cursor = end ? box[axis] - total : 0.0;
	for (uint32_t i = 0; i < seq.size(); i++) {
		const Vector2 sz = seq[i]->get_custom_minimum_size();
		if (i > 0) {
			cursor += sep;
		}
		Vector2 tl;
		tl[axis] = (horizontal && rtl) ? box.x - cursor - sz.x : cursor;
		tl[1 - axis] = (box[1 - axis] - sz[1 - axis]) * 0.5;
		cursor += sz[axis];
		if (p_spacers.has(seq[i])) {
			continue;
		}
		Rect2 b;
		if (!baked(seq[i], b) || (b.position - tl).length() > tol) {
			return false;
		}
	}
	return true;
}

void CocosSceneBuilder::_apply_transform_3d(Node *p_node, const Dictionary &n) {
	Node3D *n3 = Object::cast_to<Node3D>(p_node);
	if (!n3) {
		return;
	}
	const Array trs = _trs_array(n);
	if (n.has("_lpos")) {
		n3->set_position(to_vec3(n["_lpos"]));
	} else if (trs.size() >= 10) {
		n3->set_position(Vector3(trs[0], trs[1], trs[2]));
	} else if (n.has("_position")) {
		n3->set_position(to_vec3(n["_position"]));
	}
	if (n.has("_lrot")) {
		n3->set_quaternion(to_quat(n["_lrot"]));
	} else if (trs.size() >= 10) {
		n3->set_quaternion(Quaternion(trs[3], trs[4], trs[5], trs[6]).normalized());
	} else if (n.has("_euler")) {
		const Vector3 e = to_vec3(n["_euler"]);
		n3->set_quaternion(CocosAnimation::euler_to_quaternion(e));
	}
	if (n.has("_lscale")) {
		n3->set_scale(to_vec3(n["_lscale"], Vector3(1, 1, 1)));
	} else if (trs.size() >= 10) {
		n3->set_scale(Vector3(trs[7], trs[8], trs[9]));
	}
}

// ---------------------------------------------------------------------------
// 2D visuals and UI
// ---------------------------------------------------------------------------

Node *CocosSceneBuilder::_make_sprite(Doc *p_doc, const Dictionary &p_comp, const Content &p_content, const Color &p_tint, bool p_allow_sprite2d) {
	const int type = prop(p_comp, "type", SPRITE_SIMPLE);
	const int size_mode = prop(p_comp, "sizeMode", SIZE_TRIMMED);
	const Variant frame_ref = prop(p_comp, "spriteFrame");
	const String frame_uuid = frame_ref.get_type() == Variant::DICTIONARY ? String(Dictionary(frame_ref).get("__uuid__", String())) : String();

	Rect2 region;
	Vector2 raw;
	int borders[4] = { 0, 0, 0, 0 };
	Rect2 margin;
	Ref<Texture2D> tex = _load_sprite_frame(frame_ref, &region, &raw, borders, &margin);

	const Color color = to_color(prop(p_comp, "color"), Color(1, 1, 1, 1)) * p_tint;
	const Vector2 frame_size = size_mode == SIZE_RAW ? raw : region.size;
	const Vector2 size = p_content.has_size ? p_content.size : frame_size;
	const bool fits = tex.is_null() || !p_content.has_size || ((size - frame_size).abs().x < 0.5 && (size - frame_size).abs().y < 0.5);
	const Rect2 rect = Content{ size, p_content.anchor, true }.rect();

	Node *result = nullptr;
	if (type == SPRITE_SIMPLE && p_allow_sprite2d && fits) {
		Sprite2D *s = memnew(Sprite2D);
		s->set_texture(_frame_texture(frame_uuid, tex, region, size_mode == SIZE_RAW ? margin : Rect2()));
		s->set_centered(true);
		s->set_offset(Vector2((0.5 - p_content.anchor.x) * size.x, (p_content.anchor.y - 0.5) * size.y));
		s->set_self_modulate(color);
		result = s;
	} else if (type == SPRITE_SLICED) {
		NinePatchRect *np = memnew(NinePatchRect);
		np->set_texture(_frame_texture(frame_uuid, tex, region, Rect2()));
		for (int side = 0; side < 4; side++) {
			np->set_patch_margin(Side(side), borders[side]);
		}
		np->set_self_modulate(color);
		_set_control_rect(np, rect);
		result = np;
	} else if (type == SPRITE_FILLED) {
		TextureProgressBar *pb = memnew(TextureProgressBar);
		pb->set_progress_texture(_frame_texture(frame_uuid, tex, region, Rect2()));
		pb->set_nine_patch_stretch(true);
		pb->set_min(0);
		pb->set_max(100);
		const double range = prop(p_comp, "fillRange", 1.0);
		const double start = prop(p_comp, "fillStart", 0.0);
		pb->set_value(Math::abs(range) * 100.0);
		switch (int(prop(p_comp, "fillType", FILL_HORIZONTAL))) {
			case FILL_VERTICAL:
				pb->set_fill_mode(range >= 0 ? TextureProgressBar::FILL_BOTTOM_TO_TOP : TextureProgressBar::FILL_TOP_TO_BOTTOM);
				break;
			case FILL_RADIAL: {
				pb->set_fill_mode(range >= 0 ? TextureProgressBar::FILL_COUNTER_CLOCKWISE : TextureProgressBar::FILL_CLOCKWISE);
				// Cocos measures counter-clockwise from +X; Blazium clockwise from the top.
				pb->set_radial_initial_angle(Math::fposmod(90.0 - start * 360.0, 360.0));
				const Vector2 center = to_vec2(prop(p_comp, "fillCenter"), Vector2(0.5, 0.5));
				pb->set_radial_center_offset(Vector2((center.x - 0.5) * size.x, (0.5 - center.y) * size.y));
			} break;
			default:
				pb->set_fill_mode(range >= 0 ? TextureProgressBar::FILL_LEFT_TO_RIGHT : TextureProgressBar::FILL_RIGHT_TO_LEFT);
				break;
		}
		pb->set_self_modulate(color);
		_set_control_rect(pb, rect);
		result = pb;
	} else {
		TextureRect *tr = memnew(TextureRect);
		tr->set_texture(_frame_texture(frame_uuid, tex, region, size_mode == SIZE_RAW ? margin : Rect2()));
		tr->set_expand_mode(TextureRect::EXPAND_IGNORE_SIZE);
		tr->set_stretch_mode(type == SPRITE_TILED ? TextureRect::STRETCH_TILE : TextureRect::STRETCH_SCALE);
		tr->set_self_modulate(color);
		_set_control_rect(tr, rect);
		result = tr;
	}

	if (Control *c = Object::cast_to<Control>(result)) {
		c->set_mouse_filter(Control::MOUSE_FILTER_IGNORE);
	}
	if (Sprite2D *s2 = Object::cast_to<Sprite2D>(result)) {
		s2->set_flip_h(p_content.flip_h);
		s2->set_flip_v(p_content.flip_v);
	} else if (TextureRect *trf = Object::cast_to<TextureRect>(result)) {
		trf->set_flip_h(p_content.flip_h);
		trf->set_flip_v(p_content.flip_v);
	}
	if (tex.is_null() && !frame_uuid.is_empty()) {
		result->set_meta("cocos_missing_sprite_frame", frame_uuid);
	}
	result->set_name("Sprite");
	return result;
}

Node *CocosSceneBuilder::_make_label(Doc *p_doc, const Dictionary &p_comp, const LocalVector<Pair<Doc *, Dictionary>> &p_comps, const Content &p_content, const Color &p_tint) {
	Label *l = memnew(Label);
	l->set_name("Label");
	l->set_text(prop(p_comp, "string", String()));
	l->set_mouse_filter(Control::MOUSE_FILTER_IGNORE);
	_set_control_rect(l, p_content.rect());

	const int font_size = CLAMP(int(prop(p_comp, "fontSize", 40)), 1, MAX_FONT_SIZE);
	l->add_theme_font_size_override("font_size", font_size);
	l->add_theme_color_override("font_color", to_color(prop(p_comp, "color"), Color(1, 1, 1, 1)) * p_tint);

	switch (int(prop(p_comp, "horizontalAlign", 1))) {
		case 0:
			l->set_horizontal_alignment(HORIZONTAL_ALIGNMENT_LEFT);
			break;
		case 2:
			l->set_horizontal_alignment(HORIZONTAL_ALIGNMENT_RIGHT);
			break;
		default:
			l->set_horizontal_alignment(HORIZONTAL_ALIGNMENT_CENTER);
			break;
	}
	switch (int(prop(p_comp, "verticalAlign", 1))) {
		case 0:
			l->set_vertical_alignment(VERTICAL_ALIGNMENT_TOP);
			break;
		case 2:
			l->set_vertical_alignment(VERTICAL_ALIGNMENT_BOTTOM);
			break;
		default:
			l->set_vertical_alignment(VERTICAL_ALIGNMENT_CENTER);
			break;
	}

	const int overflow = prop(p_comp, "overflow", OVERFLOW_NONE);
	if (overflow != OVERFLOW_NONE && bool(prop(p_comp, "enableWrapText", true))) {
		l->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	}
	if (overflow == OVERFLOW_CLAMP) {
		l->set_clip_text(true);
	}

	Ref<Font> font;
	if (!bool(prop(p_comp, "isSystemFontUsed", false))) {
		font = _load_asset(prop(p_comp, "font", prop(p_comp, "file")), "Font"); // "_N$file" in 2.x.
		if (font.is_valid()) {
			l->add_theme_font_override("font", font);
		}
	}

	if (overflow == OVERFLOW_SHRINK && p_content.has_size) {
		// Cocos shrinks the font until the text fits the box. Blazium labels
		// cannot, so bake the fitted size for the imported text.
		Ref<Font> metrics = font.is_valid() ? font : ThemeDB::get_singleton()->get_fallback_font();
		const String text = l->get_text();
		if (metrics.is_valid() && !text.is_empty()) {
			const bool wrap = bool(prop(p_comp, "enableWrapText", true));
			auto fits = [&](int p_size) {
				const Size2 sz = metrics->get_multiline_string_size(text, HORIZONTAL_ALIGNMENT_LEFT, wrap ? p_content.size.x : -1, p_size);
				return sz.x <= p_content.size.x + 0.5 && sz.y <= p_content.size.y + 0.5;
			};
			int fitted = font_size;
			if (font_size > 4 && !fits(font_size)) {
				// The largest size that fits, but at least 4.
				fitted = 4;
				int too_large = font_size;
				while (too_large - fitted > 1) {
					const int middle = (fitted + too_large) / 2;
					(fits(middle) ? fitted : too_large) = middle;
				}
			}
			if (fitted != font_size) {
				l->add_theme_font_size_override("font_size", fitted);
				l->set_meta("cocos_shrink_font_size", font_size);
			}
		}
	}
	const double line_height = prop(p_comp, "lineHeight", 0.0);
	if (line_height > 0.0) {
		Ref<Font> metrics = font.is_valid() ? font : ThemeDB::get_singleton()->get_fallback_font();
		if (metrics.is_valid()) {
			l->add_theme_constant_override("line_spacing", int(Math::round(line_height * l->get_theme_font_size("font_size") / MAX(font_size, 1) - metrics->get_height(l->get_theme_font_size("font_size")))));
		}
	}

	// Outline / shadow: inline on 3.8+ labels, separate components before that.
	Color outline_color;
	int outline_width = 0;
	bool shadow = false;
	Color shadow_color;
	Vector2 shadow_offset;
	int shadow_blur = 0;
	if (bool(prop(p_comp, "enableOutline", false))) {
		outline_color = to_color(prop(p_comp, "outlineColor"), Color(0, 0, 0));
		outline_width = prop(p_comp, "outlineWidth", 2);
	}
	if (bool(prop(p_comp, "enableShadow", false))) {
		shadow = true;
		shadow_color = to_color(prop(p_comp, "shadowColor"), Color(0, 0, 0));
		shadow_offset = to_vec2(prop(p_comp, "shadowOffset"), Vector2(2, 2));
		shadow_blur = prop(p_comp, "shadowBlur", 2);
	}
	for (const Pair<Doc *, Dictionary> &c : p_comps) {
		const String t = type_of(c.second);
		if (t == "cc.LabelOutline") {
			outline_color = to_color(prop(c.second, "color"), Color(0, 0, 0));
			outline_width = prop(c.second, "width", 1);
		} else if (t == "cc.LabelShadow") {
			shadow = true;
			shadow_color = to_color(prop(c.second, "color"), Color(0, 0, 0));
			shadow_offset = to_vec2(prop(c.second, "offset"), Vector2(2, 2));
			shadow_blur = prop(c.second, "blur", 2);
		}
	}
	if (outline_width > 0) {
		l->add_theme_color_override("font_outline_color", outline_color);
		l->add_theme_constant_override("outline_size", outline_width * 2);
	}
	if (shadow) {
		l->add_theme_color_override("font_shadow_color", shadow_color);
		l->add_theme_constant_override("shadow_offset_x", int(shadow_offset.x));
		l->add_theme_constant_override("shadow_offset_y", int(-shadow_offset.y));
		l->add_theme_constant_override("shadow_outline_size", shadow_blur);
	}
	return l;
}

Node *CocosSceneBuilder::_make_rich_text(Doc *p_doc, const Dictionary &p_comp, const Content &p_content, const Color &p_tint) {
	RichTextLabel *r = memnew(RichTextLabel);
	r->set_name("RichText");
	r->set_use_bbcode(true);
	r->set_scroll_active(false);
	r->set_mouse_filter(Control::MOUSE_FILTER_IGNORE);
	r->set_self_modulate(p_tint);
	_set_control_rect(r, p_content.rect());

	String text = rich_text_to_bbcode(prop(p_comp, "string", String()));
	switch (int(prop(p_comp, "horizontalAlign", 0))) {
		case 1:
			text = "[center]" + text + "[/center]";
			break;
		case 2:
			text = "[right]" + text + "[/right]";
			break;
		default:
			break;
	}
	r->set_text(text);
	r->add_theme_font_size_override("normal_font_size", CLAMP(int(prop(p_comp, "fontSize", 40)), 1, MAX_FONT_SIZE));
	if (to_color(prop(p_comp, "fontColor"), Color(1, 1, 1)) != Color(1, 1, 1)) {
		r->add_theme_color_override("default_color", to_color(prop(p_comp, "fontColor")));
	}
	Ref<Font> font = _load_asset(prop(p_comp, "font", prop(p_comp, "file")), "Font"); // "_N$file" in 2.x.
	if (font.is_valid()) {
		r->add_theme_font_override("normal_font", font);
	}
	if (double(prop(p_comp, "maxWidth", 0.0)) <= 0.0) {
		r->set_autowrap_mode(TextServer::AUTOWRAP_OFF);
	}
	return r;
}

Node *CocosSceneBuilder::_make_button(Doc *p_doc, const Dictionary &p_comp, const Content &p_content) {
	// The node's own sprite/label draw the button; this flat Button only gives
	// it input, focus and a pressed signal.
	Button *b = memnew(Button);
	b->set_name("Button");
	b->set_flat(true);
	b->set_disabled(!bool(prop(p_comp, "interactable", true)));
	_set_control_rect(b, p_content.rect());
	return b;
}

Node *CocosSceneBuilder::_make_edit_box(Doc *p_doc, const Dictionary &p_comp, const Content &p_content) {
	LineEdit *le = memnew(LineEdit);
	le->set_name("EditBox");
	le->set_flat(true);
	le->set_text(prop(p_comp, "string", String()));
	le->set_placeholder(prop(p_comp, "placeholder", String()));
	const int max_len = prop(p_comp, "maxLength", -1);
	if (max_len > 0) {
		le->set_max_length(max_len);
	}
	if (int(prop(p_comp, "inputFlag", 5)) == 0) { // InputFlag.PASSWORD
		le->set_secret(true);
	}
	const int font_size = MIN(int(prop(p_comp, "fontSize", 0)), MAX_FONT_SIZE);
	if (font_size > 0) {
		le->add_theme_font_size_override("font_size", font_size);
	}
	_set_control_rect(le, p_content.rect());
	return le;
}

Node *CocosSceneBuilder::_make_tiled_map(Doc *p_doc, const Dictionary &p_comp, const Content &p_content) {
	const String path = _resolve_path(prop(p_comp, "tmxFile"));
	if (path.is_empty() || !ResourceLoader::exists(db->resource_path(path), "PackedScene")) {
		_warn_once("tmx:" + path, "Tiled map '" + path + "' could not be loaded. Enable the Tiled importer for .tmx files to bring it in.");
		return nullptr;
	}
	Ref<PackedScene> ps = ResourceLoader::load(db->resource_path(path), "PackedScene");
	Node *inst = ps.is_valid() ? ps->instantiate(PackedScene::GEN_EDIT_STATE_INSTANCE) : nullptr;
	if (!inst) {
		return nullptr;
	}
	inst->set_scene_file_path(db->resource_path(path));
	if (Node2D *n2 = Object::cast_to<Node2D>(inst)) {
		n2->set_position(p_content.rect().position);
	}
	return inst;
}

// ---------------------------------------------------------------------------
// Cameras, lights, meshes, audio
// ---------------------------------------------------------------------------

Node *CocosSceneBuilder::_make_camera(const Dictionary &p_comp, bool p_2d) {
	if (p_2d) {
		Camera2D *c = memnew(Camera2D);
		c->set_name("Camera");
		_set_target_texture(c, p_comp);
		return c;
	}
	Camera3D *c = memnew(Camera3D);
	c->set_name("Camera");
	if (int(prop(p_comp, "projection", 1)) == 0) {
		c->set_projection(Camera3D::PROJECTION_ORTHOGONAL);
		c->set_size(double(prop(p_comp, "orthoHeight", 10.0)) * 2.0);
	} else {
		c->set_fov(prop(p_comp, "fov", 45.0));
		c->set_keep_aspect_mode(int(prop(p_comp, "fovAxis", 0)) == 1 ? Camera3D::KEEP_WIDTH : Camera3D::KEEP_HEIGHT);
	}
	c->set_near(MAX(0.001, double(prop(p_comp, "near", 1.0))));
	c->set_far(prop(p_comp, "far", 1000.0));
	_set_target_texture(c, p_comp);
	return c;
}

// camera.targetTexture: kept as metadata; the scene's render-texture binder
// gives the camera a viewport to draw into.
void CocosSceneBuilder::_set_target_texture(Node *p_camera, const Dictionary &p_comp) {
	const Variant ref = prop(p_comp, "targetTexture", Variant());
	if (ref.get_type() != Variant::DICTIONARY) {
		return;
	}
	Ref<Texture2D> t = _load_asset(ref, "Texture2D");
	if (t.is_valid() && t->has_meta("cc_render_texture")) {
		p_camera->set_meta("cc_target_texture", t);
		if (Object::cast_to<Camera2D>(p_camera)) {
			_warn_once("rt_ui_camera", "UI cameras that render into a render texture keep drawing to the screen.");
		}
	}
}

static bool _is_rt_placeholder(const Variant &p_value) {
	Ref<Texture2D> t = p_value;
	if (t.is_valid() && t->has_meta("cc_render_texture")) {
		return true;
	}
	Ref<AtlasTexture> at = p_value;
	return at.is_valid() && at->get_atlas().is_valid() && at->get_atlas()->has_meta("cc_render_texture");
}

static bool _uses_render_textures(Node *p_node) {
	if (p_node->has_meta("cc_target_texture")) {
		return true;
	}
	if (Object::cast_to<CanvasItem>(p_node) && _is_rt_placeholder(p_node->get("texture"))) {
		return true;
	}
	if (GeometryInstance3D *gi = Object::cast_to<GeometryInstance3D>(p_node)) {
		LocalVector<Ref<Material>> mats;
		mats.push_back(gi->get_material_override());
		if (MeshInstance3D *mi = Object::cast_to<MeshInstance3D>(p_node)) {
			for (int i = 0; i < mi->get_surface_override_material_count(); i++) {
				mats.push_back(mi->get_surface_override_material(i));
			}
		}
		for (const Ref<Material> &m : mats) {
			Ref<BaseMaterial3D> bm = m;
			if (bm.is_valid() && _is_rt_placeholder(bm->get_texture(BaseMaterial3D::TEXTURE_ALBEDO))) {
				return true;
			}
		}
	}
	for (int i = 0; i < p_node->get_child_count(); i++) {
		if (_uses_render_textures(p_node->get_child(i))) {
			return true;
		}
	}
	return false;
}

Node *CocosSceneBuilder::_make_light(const String &p_type, const Dictionary &p_comp) {
	Light3D *light = nullptr;
	if (p_type == "cc.DirectionalLight") {
		light = memnew(DirectionalLight3D);
		// Cocos expresses sun strength in lux (65000 is its default sun).
		const double lux = prop(p_comp, "illuminanceHDR", prop(p_comp, "illuminance", 65000.0));
		light->set_param(Light3D::PARAM_ENERGY, CLAMP(lux / 65000.0, 0.0, 16.0));
	} else if (p_type == "cc.SpotLight") {
		SpotLight3D *spot = memnew(SpotLight3D);
		spot->set_param(Light3D::PARAM_RANGE, prop(p_comp, "range", 1.0));
		spot->set_param(Light3D::PARAM_SPOT_ANGLE, double(prop(p_comp, "spotAngle", 60.0)) * 0.5);
		light = spot;
	} else {
		OmniLight3D *omni = memnew(OmniLight3D);
		omni->set_param(Light3D::PARAM_RANGE, prop(p_comp, "range", 1.0));
		light = omni;
	}
	if (p_comp.has("_energy")) {
		light->set_param(Light3D::PARAM_ENERGY, CLAMP(double(p_comp["_energy"]), 0.0, 16.0)); // 2.x
	}
	light->set_name("Light");
	light->set_color(to_color(prop(p_comp, "color"), Color(1, 1, 1)));
	light->set_shadow(prop(p_comp, "shadowEnabled", false));
	return light;
}

Node *CocosSceneBuilder::_make_mesh(Doc *p_doc, const Dictionary &p_comp, const String &p_node_name) {
	MeshInstance3D *mi = memnew(MeshInstance3D);
	mi->set_name("Mesh");
	Ref<Mesh> mesh = _load_mesh(prop(p_comp, "mesh"), p_node_name);
	if (mesh.is_valid()) {
		mi->set_mesh(mesh);
	}
	if (options.import_materials && mesh.is_valid()) {
		Array mats = prop(p_comp, "materials", Array());
		for (int i = 0; i < mats.size() && i < mesh->get_surface_count(); i++) {
			Ref<Material> m = _load_material(mats[i]);
			if (m.is_valid()) {
				mi->set_surface_override_material(i, m);
			}
		}
	}
	if (int(prop(p_comp, "shadowCastingMode", 0)) == 0) {
		mi->set_cast_shadows_setting(GeometryInstance3D::SHADOW_CASTING_SETTING_OFF);
	}
	return mi;
}

Node *CocosSceneBuilder::_make_audio(Doc *p_doc, const Dictionary &p_comp) {
	AudioStreamPlayer *ap = memnew(AudioStreamPlayer);
	ap->set_name("AudioSource");
	Ref<AudioStream> stream = _load_asset(prop(p_comp, "clip"), "AudioStream");
	if (stream.is_valid()) {
		ap->set_stream(stream);
	}
	const double volume = prop(p_comp, "volume", 1.0);
	ap->set_volume_db(volume <= 0.0 ? -80.0 : Math::linear_to_db(volume));
	ap->set_autoplay(prop(p_comp, "playOnAwake", prop(p_comp, "playOnLoad", false)));
	if (bool(prop(p_comp, "loop", false))) {
		ap->set_meta("cocos_loop", true);
		_warn_once("audio_loop", "Looping AudioSources are marked with 'cocos_loop' metadata; enable Loop in the audio file's import settings.");
	}
	return ap;
}

// ---------------------------------------------------------------------------
// Physics
// ---------------------------------------------------------------------------

Node *CocosSceneBuilder::_make_body_2d(const Dictionary &p_body, bool p_has_body, bool p_all_sensors) {
	if (!p_has_body) {
		// Colliders without a rigid body are static in Cocos, or pure triggers.
		return p_all_sensors ? (Node *)memnew(Area2D) : (Node *)memnew(StaticBody2D);
	}
	const int type = prop(p_body, "type", RB2D_DYNAMIC);
	if (type == RB2D_STATIC) {
		return memnew(StaticBody2D);
	}
	if (type == RB2D_KINEMATIC || type == RB2D_ANIMATED) {
		return memnew(AnimatableBody2D);
	}
	RigidBody2D *rb = memnew(RigidBody2D);
	rb->set_gravity_scale(prop(p_body, "gravityScale", 1.0));
	rb->set_linear_damp(prop(p_body, "linearDamping", 0.0));
	rb->set_angular_damp(prop(p_body, "angularDamping", 0.0));
	rb->set_lock_rotation_enabled(prop(p_body, "fixedRotation", false));
	rb->set_can_sleep(prop(p_body, "allowSleep", true));
	if (bool(prop(p_body, "bullet", false))) {
		rb->set_continuous_collision_detection_mode(RigidBody2D::CCD_MODE_CAST_SHAPE);
	}
	if (bool(prop(p_body, "enabledContactListener", false))) {
		rb->set_contact_monitor(true);
		rb->set_max_contacts_reported(8);
	}
	// Box2D's units: meters (32 pixels each) and radians.
	const Vector2 v = to_vec2(prop(p_body, "linearVelocity"));
	rb->set_linear_velocity(Vector2(v.x, -v.y) * PIXELS_PER_METER);
	rb->set_angular_velocity(-double(prop(p_body, "angularVelocity", 0.0)));
	return rb;
}

Node *CocosSceneBuilder::_make_shape_2d(const String &p_type, const Dictionary &p_comp) {
	const Vector2 off = to_vec2(prop(p_comp, "offset"));
	const Vector2 pos(off.x, -off.y);
	if (p_type.contains("Polygon")) {
		CollisionPolygon2D *cp = memnew(CollisionPolygon2D);
		cp->set_name("CollisionPolygon");
		Array pts = prop(p_comp, "points", Array());
		PackedVector2Array poly;
		for (int i = 0; i < pts.size(); i++) {
			const Vector2 p = to_vec2(pts[i]);
			poly.push_back(Vector2(p.x, -p.y));
		}
		cp->set_polygon(poly);
		cp->set_position(pos);
		cp->set_disabled(!bool(prop(p_comp, "enabled", true)));
		return cp;
	}
	CollisionShape2D *cs = memnew(CollisionShape2D);
	cs->set_name("CollisionShape");
	cs->set_position(pos);
	cs->set_disabled(!bool(prop(p_comp, "enabled", true)));
	if (p_type.contains("Circle")) {
		Ref<CircleShape2D> s;
		s.instantiate();
		s->set_radius(prop(p_comp, "radius", 50.0));
		cs->set_shape(s);
	} else {
		Ref<RectangleShape2D> s;
		s.instantiate();
		s->set_size(to_vec2(prop(p_comp, "size"), Vector2(100, 100)));
		cs->set_shape(s);
	}
	return cs;
}

// Layer and mask from the node's collision group and the project's matrix.
void CocosSceneBuilder::_set_collision_bits(Object *p_body, const Dictionary &p_node, const Dictionary &p_body_comp, bool p_v2) const {
	uint32_t group = 1;
	if (p_v2) {
		group = 1u << CLAMP(int(prop(p_node, "groupIndex", 0)), 0, 31);
	} else {
		group = uint32_t(int64_t(double(prop(p_body_comp, "group", 1))));
	}
	uint32_t mask = 0;
	bool known = false;
	for (int i = 0; i < 32; i++) {
		if (group & (1u << i)) {
			if (const uint32_t *m = collision_matrix.getptr(i)) {
				mask |= *m;
				known = true;
			}
		}
	}
	if (group == 1 && !known) {
		return; // Blazium's defaults: layer 1 meets layer 1.
	}
	p_body->set("collision_layer", group);
	p_body->set("collision_mask", known ? mask : 0xFFFFFFFFu);
}

// Physics resets the scale of a moving 2D body: give it to the children instead.
void CocosSceneBuilder::_bake_body_scale(Node *p_body) {
	RigidBody2D *body = Object::cast_to<RigidBody2D>(p_body);
	if (!body || body->get_scale().is_equal_approx(Vector2(1, 1))) {
		return;
	}
	const Vector2 s = body->get_scale();
	body->set_scale(Vector2(1, 1));
	for (int i = 0; i < body->get_child_count(false); i++) {
		Node *child = body->get_child(i, false);
		if (Node2D *n2 = Object::cast_to<Node2D>(child)) {
			n2->set_position(n2->get_position() * s);
			n2->set_scale(n2->get_scale() * s);
		} else if (Control *c = Object::cast_to<Control>(child)) {
			c->set_position((c->get_position() + c->get_pivot_offset()) * s - c->get_pivot_offset());
			c->set_scale(c->get_scale() * s);
		}
	}
}

// Cocos draws its cameras by priority, so the highest one is what is seen.
void CocosSceneBuilder::_pick_current_camera() {
	Camera3D *best = nullptr;
	double priority = 0.0;
	for (const PendingCamera &pc : pending_cameras) {
		bool active = true;
		for (Node *n = pc.camera; n; n = n->get_parent()) {
			active = active && n->get_process_mode() != Node::PROCESS_MODE_DISABLED;
		}
		Camera3D *cam = Object::cast_to<Camera3D>(pc.camera);
		if (active && cam && (!best || pc.priority > priority)) {
			best = cam;
			priority = pc.priority;
		}
	}
	if (best) {
		best->set_current(true);
	}
	pending_cameras.clear();
}

Node *CocosSceneBuilder::_make_body_3d(const Dictionary &p_body, bool p_has_body, bool p_all_triggers) {
	if (!p_has_body) {
		return p_all_triggers ? (Node *)memnew(Area3D) : (Node *)memnew(StaticBody3D);
	}
	const int type = prop(p_body, "type", RB3D_DYNAMIC);
	if (type == RB3D_STATIC) {
		return memnew(StaticBody3D);
	}
	if (type == RB3D_KINEMATIC) {
		return memnew(AnimatableBody3D);
	}
	RigidBody3D *rb = memnew(RigidBody3D);
	rb->set_mass(MAX(0.001, double(prop(p_body, "mass", 1.0))));
	rb->set_linear_damp(prop(p_body, "linearDamping", 0.1));
	rb->set_angular_damp(prop(p_body, "angularDamping", 0.1));
	if (!bool(prop(p_body, "useGravity", true))) {
		rb->set_gravity_scale(0.0);
	}
	const Vector3 lf = to_vec3(prop(p_body, "linearFactor"), Vector3(1, 1, 1));
	const Vector3 af = to_vec3(prop(p_body, "angularFactor"), Vector3(1, 1, 1));
	rb->set_axis_lock(PS3DE::BODY_AXIS_LINEAR_X, lf.x == 0.0);
	rb->set_axis_lock(PS3DE::BODY_AXIS_LINEAR_Y, lf.y == 0.0);
	rb->set_axis_lock(PS3DE::BODY_AXIS_LINEAR_Z, lf.z == 0.0);
	rb->set_axis_lock(PS3DE::BODY_AXIS_ANGULAR_X, af.x == 0.0);
	rb->set_axis_lock(PS3DE::BODY_AXIS_ANGULAR_Y, af.y == 0.0);
	rb->set_axis_lock(PS3DE::BODY_AXIS_ANGULAR_Z, af.z == 0.0);
	return rb;
}

Node *CocosSceneBuilder::_make_shape_3d(Doc *p_doc, const String &p_type, const Dictionary &p_comp) {
	CollisionShape3D *cs = memnew(CollisionShape3D);
	cs->set_name("CollisionShape");
	cs->set_position(to_vec3(prop(p_comp, "center")));
	cs->set_disabled(!bool(prop(p_comp, "enabled", true)));

	// Capsules and cylinders can point along X, Y or Z in Cocos; Blazium's are Y.
	auto orient = [&]() {
		switch (int(prop(p_comp, "direction", 1))) {
			case 0:
				cs->set_rotation(Vector3(0, 0, Math::PI * 0.5));
				break;
			case 2:
				cs->set_rotation(Vector3(Math::PI * 0.5, 0, 0));
				break;
			default:
				break;
		}
	};

	if (p_type == "cc.SphereCollider") {
		Ref<SphereShape3D> s;
		s.instantiate();
		s->set_radius(prop(p_comp, "radius", 0.5));
		cs->set_shape(s);
	} else if (p_type == "cc.CapsuleCollider") {
		Ref<CapsuleShape3D> s;
		s.instantiate();
		const double r = prop(p_comp, "radius", 0.5);
		s->set_radius(r);
		s->set_height(double(prop(p_comp, "cylinderHeight", 1.0)) + 2.0 * r);
		cs->set_shape(s);
		orient();
	} else if (p_type == "cc.CylinderCollider" || p_type == "cc.ConeCollider") {
		Ref<CylinderShape3D> s;
		s.instantiate();
		s->set_radius(prop(p_comp, "radius", 0.5));
		s->set_height(prop(p_comp, "height", 2.0));
		cs->set_shape(s);
		orient();
		if (p_type == "cc.ConeCollider") {
			_warn_once("cone", "Cone colliders are imported as cylinders.");
		}
	} else if (p_type == "cc.MeshCollider") {
		Ref<Mesh> mesh = _load_mesh(prop(p_comp, "mesh"), String());
		if (mesh.is_valid()) {
			if (bool(prop(p_comp, "convex", false))) {
				cs->set_shape(mesh->create_convex_shape());
			} else {
				cs->set_shape(mesh->create_trimesh_shape());
			}
		}
	} else if (p_type == "cc.SimplexCollider") {
		// Up to four corners: a point, a line, a triangle or a tetrahedron.
		const Array vertices = prop(p_comp, "vertices", Array());
		const int count = MIN(int(prop(p_comp, "shapeType", 4)), vertices.size());
		if (count <= 1) {
			Ref<SphereShape3D> s;
			s.instantiate();
			s->set_radius(0.02);
			if (count == 1) {
				cs->set_position(cs->get_position() + to_vec3(vertices[0]));
			}
			cs->set_shape(s);
		} else {
			Vector<Vector3> points;
			for (int i = 0; i < count; i++) {
				points.push_back(to_vec3(vertices[i]));
				if (count < 4) {
					points.push_back(to_vec3(vertices[i]) + Vector3(0, 0.02, 0)); // Hulls need some volume.
				}
			}
			if (count == 2) {
				points.push_back(points[0] + Vector3(0.02, 0, 0.02));
			}
			Ref<ConvexPolygonShape3D> s;
			s.instantiate();
			s->set_points(points);
			cs->set_shape(s);
		}
	} else if (p_type == "cc.PlaneCollider") {
		Ref<WorldBoundaryShape3D> s;
		s.instantiate();
		const Vector3 n = to_vec3(prop(p_comp, "normal"), Vector3(0, 1, 0)).normalized();
		s->set_plane(Plane(n, double(prop(p_comp, "constant", 0.0))));
		cs->set_shape(s);
	} else {
		Ref<BoxShape3D> s;
		s.instantiate();
		s->set_size(to_vec3(prop(p_comp, "size"), Vector3(1, 1, 1)));
		cs->set_shape(s);
	}
	return cs;
}

// ---------------------------------------------------------------------------
// UI as Controls
// ---------------------------------------------------------------------------

Ref<StyleBox> CocosSceneBuilder::_sprite_stylebox(const Dictionary &p_sprite, const Variant &p_frame_override, const Color &p_modulate) {
	const Variant frame = p_frame_override.get_type() == Variant::DICTIONARY ? p_frame_override : prop(p_sprite, "spriteFrame");
	Rect2 region;
	int borders[4] = { 0, 0, 0, 0 };
	Ref<Texture2D> tex = _load_sprite_frame(frame, &region, nullptr, borders, nullptr);
	if (tex.is_null()) {
		Ref<StyleBoxEmpty> empty;
		empty.instantiate();
		return empty;
	}
	const String uuid = frame.get_type() == Variant::DICTIONARY ? String(Dictionary(frame).get("__uuid__", String())) : String();
	Ref<StyleBoxTexture> sb;
	sb.instantiate();
	sb->set_texture(_frame_texture(uuid, tex, region, Rect2()));
	const int type = p_sprite.is_empty() ? SPRITE_SLICED : int(prop(p_sprite, "type", SPRITE_SIMPLE));
	if (type == SPRITE_SLICED) {
		for (int side = 0; side < 4; side++) {
			sb->set_texture_margin(Side(side), borders[side]);
		}
	} else if (type == SPRITE_TILED) {
		sb->set_h_axis_stretch_mode(StyleBoxTexture::AXIS_STRETCH_MODE_TILE);
		sb->set_v_axis_stretch_mode(StyleBoxTexture::AXIS_STRETCH_MODE_TILE);
	}
	const Color sprite_color = p_sprite.is_empty() ? Color(1, 1, 1) : to_color(prop(p_sprite, "color"), Color(1, 1, 1));
	sb->set_modulate(sprite_color * p_modulate);
	return sb;
}

Node *CocosSceneBuilder::_node_of_component(Doc *p_doc, const Variant &p_target) const {
	const Variant p_ref = _external(p_doc, p_target);
	const int id = _ref_id(p_ref);
	if (id < 0) {
		return nullptr;
	}
	const Dictionary obj = _obj(p_doc, p_ref);
	const int node_id = type_of(obj) == "cc.Node" ? id : _ref_id(obj.get("node", Variant()));
	Node *const *n = p_doc->node_of.getptr(node_id);
	return n ? *n : nullptr;
}

Control *CocosSceneBuilder::_make_ui_primary(Doc *p_doc, const LocalVector<Pair<Doc *, Dictionary>> &p_comps, const Content &p_content, const Color &p_tint, LocalVector<Node *> &r_extras, bool &r_hide_edit_box_labels) {
	auto find = [&](std::initializer_list<const char *> p_types) -> const Pair<Doc *, Dictionary> * {
		for (const Pair<Doc *, Dictionary> &c : p_comps) {
			if (_is_any(type_of(c.second), p_types)) {
				return &c;
			}
		}
		return nullptr;
	};
	const Pair<Doc *, Dictionary> *sprite = find({ "cc.Sprite" });
	const Dictionary sprite_comp = sprite ? sprite->second : Dictionary();
	const Pair<Doc *, Dictionary> *label = find({ "cc.Label" });
	const Pair<Doc *, Dictionary> *rich = find({ "cc.RichText" });

	Control *c = nullptr;
	bool sprite_used = false; // The sprite became part of the control's style.
	bool label_used = false;

	if (options.import_ui_controls) {
		if (const Pair<Doc *, Dictionary> *eb = find({ "cc.EditBox" })) {
			LineEdit *le = Object::cast_to<LineEdit>(_make_edit_box(eb->first, eb->second, p_content));
			le->set_flat(!sprite);
			if (sprite) {
				Ref<StyleBox> sb = _sprite_stylebox(sprite_comp, Variant(), p_tint);
				le->add_theme_style_override("normal", sb);
				le->add_theme_style_override("focus", sb);
				le->add_theme_style_override("read_only", sb);
				sprite_used = true;
			}
			r_hide_edit_box_labels = true;
			_queue_events(eb->first, le, prop(eb->second, "textChanged", Array()), "text_changed", 1);
			_queue_events(eb->first, le, prop(eb->second, "editingDidBegan", Array()), "focus_entered", 0);
			_queue_events(eb->first, le, prop(eb->second, "editingReturn", Array()), "text_submitted", 1);
			_queue_events(eb->first, le, prop(eb->second, "editingDidEnded", Array()), "focus_exited", 0);
			PendingUI pu;
			pu.kind = PendingUI::EDIT_BOX;
			pu.doc = eb->first;
			pu.node = le;
			pu.component = eb->second;
			pending_ui.push_back(pu);
			c = le;
		} else if (const Pair<Doc *, Dictionary> *sl = find({ "cc.Slider" })) {
			Slider *slider = int(prop(sl->second, "direction", 0)) == 1 ? (Slider *)memnew(VSlider) : (Slider *)memnew(HSlider);
			slider->set_min(0.0);
			slider->set_max(1.0);
			slider->set_step(0.0);
			slider->set_value(prop(sl->second, "progress", 0.5));
			if (sprite) {
				slider->add_theme_style_override("slider", _sprite_stylebox(sprite_comp, Variant(), p_tint));
				sprite_used = true;
			}
			Ref<StyleBoxEmpty> none;
			none.instantiate();
			slider->add_theme_style_override("grabber_area", none);
			slider->add_theme_style_override("grabber_area_highlight", none);
			_queue_events(sl->first, slider, prop(sl->second, "slideEvents", Array()), "value_changed", 1);
			PendingUI pu;
			pu.kind = PendingUI::SLIDER;
			pu.doc = sl->first;
			pu.node = slider;
			pu.component = sl->second;
			pending_ui.push_back(pu);
			c = slider;
		} else if (const Pair<Doc *, Dictionary> *pbc = find({ "cc.ProgressBar" })) {
			if (int(prop(pbc->second, "mode", 0)) != 2) { // FILLED keeps the bar's own filled sprite.
				TextureProgressBar *pb = memnew(TextureProgressBar);
				pb->set_min(0);
				pb->set_max(100);
				pb->set_step(0);
				pb->set_value(double(prop(pbc->second, "progress", 1.0)) * 100.0);
				pb->set_nine_patch_stretch(true);
				if (sprite) {
					Rect2 region;
					int borders[4] = { 0, 0, 0, 0 };
					const Variant frame = prop(sprite_comp, "spriteFrame");
					Ref<Texture2D> tex = _load_sprite_frame(frame, &region, nullptr, borders, nullptr);
					pb->set_under_texture(_frame_texture(frame.get_type() == Variant::DICTIONARY ? String(Dictionary(frame).get("__uuid__", String())) : String(), tex, region, Rect2()));
					for (int side = 0; side < 4; side++) {
						pb->set_stretch_margin(Side(side), borders[side]);
					}
					pb->set_tint_under(to_color(prop(sprite_comp, "color"), Color(1, 1, 1)) * p_tint);
					sprite_used = true;
				}
				PendingUI pu;
				pu.kind = PendingUI::PROGRESS_BAR;
				pu.doc = pbc->first;
				pu.node = pb;
				pu.component = pbc->second;
				pending_ui.push_back(pu);
				c = pb;
			}
		} else if (const Pair<Doc *, Dictionary> *btn = find({ "cc.Toggle", "cc.Button" })) {
			const Dictionary &bc = btn->second;
			Button *b = memnew(Button);
			b->set_focus_mode(Control::FOCUS_NONE);
			b->set_disabled(!bool(prop(bc, "interactable", true)));
			b->set_text_alignment(HORIZONTAL_ALIGNMENT_CENTER);

			// Transitions act on the button's own sprite unless it targets another node.
			const int target_id = _ref_id(prop(bc, "target"));
			const int self_id = _ref_id(bc.get("node", Variant()));
			const bool own_sprite = sprite && (target_id < 0 || target_id == self_id);
			const int transition = prop(bc, "transition", 0); // NONE, COLOR, SPRITE, SCALE
			Ref<StyleBox> base = own_sprite ? _sprite_stylebox(sprite_comp, Variant(), p_tint) : Ref<StyleBox>(memnew(StyleBoxEmpty));
			struct State {
				const char *style;
				const char *color;
				const char *sprite;
			};
			const State states[] = {
				{ "normal", "normalColor", "normalSprite" },
				{ "hover", "hoverColor", "hoverSprite" },
				{ "pressed", "pressedColor", "pressedSprite" },
				{ "disabled", "disabledColor", "disabledSprite" },
			};
			Ref<StyleBox> pressed_sb = base;
			for (const State &st : states) {
				Ref<StyleBox> sb = base;
				if (own_sprite && transition == 1) {
					// The state's color replaces the sprite's.
					Dictionary plain = sprite_comp.duplicate();
					plain.erase("_color");
					plain.erase("color");
					sb = _sprite_stylebox(plain, Variant(), p_tint * to_color(prop(bc, st.color), Color(1, 1, 1)));
				} else if (own_sprite && transition == 2 && prop(bc, st.sprite).get_type() == Variant::DICTIONARY) {
					sb = _sprite_stylebox(sprite_comp, prop(bc, st.sprite), p_tint);
					if (Object::cast_to<StyleBoxEmpty>(sb.ptr())) {
						sb = base; // The state's picture is missing: better than nothing.
					}
				}
				b->add_theme_style_override(st.style, sb);
				if (String(st.style) == "pressed") {
					pressed_sb = sb;
				}
			}
			b->add_theme_style_override("hover_pressed", pressed_sb);
			Ref<StyleBoxEmpty> none;
			none.instantiate();
			b->add_theme_style_override("focus", none);
			if (transition == 3) {
				_warn_once("button_scale", "Button SCALE transitions are not converted (no built-in Blazium equivalent); add a Tween in the button's script.");
			} else if (!own_sprite && (transition == 1 || transition == 2) && target_id >= 0) {
				_warn_once("button_target", "Button color/sprite transitions on another target node are not converted.");
			}
			sprite_used = own_sprite;
			_queue_meta(b, btn->first, "cocos_click_events", prop(bc, "clickEvents", Array()));
			_queue_events(btn->first, b, prop(bc, "clickEvents", Array()), "pressed", 0);
			if (type_of(bc) == "cc.Toggle") {
				_queue_events(btn->first, b, prop(bc, "checkEvents", Array()), "toggled", 1);
				b->set_toggle_mode(true);
				b->set_pressed_no_signal(prop(bc, "isChecked", true));
				PendingUI pu;
				pu.kind = PendingUI::TOGGLE;
				pu.doc = btn->first;
				pu.node = b;
				pu.component = bc;
				pending_ui.push_back(pu);
			}
			c = b;
		}
	}

	if (!c && sprite) {
		Node *s = _make_sprite(sprite->first, sprite_comp, p_content, p_tint, false);
		c = Object::cast_to<Control>(s);
		sprite_used = true;
	}
	if (!c && label) {
		c = Object::cast_to<Control>(_make_label(label->first, label->second, p_comps, p_content, p_tint));
		if (!bool(prop(label->second, "enabled", true))) {
			c->set_self_modulate(Color(1, 1, 1, 0));
		}
		label_used = true;
	}
	if (!c && rich) {
		c = Object::cast_to<Control>(_make_rich_text(rich->first, rich->second, p_content, p_tint));
		rich = nullptr;
	}
	if (!c) {
		c = memnew(Control);
		c->set_mouse_filter(Control::MOUSE_FILTER_IGNORE);
	}
	if (sprite && !sprite_used) {
		r_extras.push_back(_make_sprite(sprite->first, sprite_comp, p_content, p_tint, false));
	}
	if (label && !label_used) {
		r_extras.push_back(_make_label(label->first, label->second, p_comps, p_content, p_tint));
		_set_visible(r_extras[r_extras.size() - 1], prop(label->second, "enabled", true));
	}
	if (rich) {
		r_extras.push_back(_make_rich_text(rich->first, rich->second, p_content, p_tint));
	}
	if (sprite && !bool(prop(sprite_comp, "enabled", true)) && sprite_used && !Object::cast_to<BaseButton>(c)) {
		c->set_self_modulate(Color(1, 1, 1, 0)); // Disabled sprite: keep the node, hide the drawing.
	}

	if (find({ "cc.BlockInputEvents" })) {
		c->set_mouse_filter(Control::MOUSE_FILTER_STOP);
	}
	if (const Pair<Doc *, Dictionary> *sv = find({ "cc.ScrollView", "cc.PageView" })) {
		PendingUI pu;
		pu.kind = PendingUI::SCROLL_VIEW;
		pu.doc = sv->first;
		pu.node = c;
		pu.component = sv->second;
		pending_ui.push_back(pu);
	}
	if (const Pair<Doc *, Dictionary> *tc = find({ "cc.ToggleContainer" })) {
		PendingUI pu;
		pu.kind = PendingUI::TOGGLE_CONTAINER;
		pu.doc = tc->first;
		pu.node = c;
		pu.component = tc->second;
		pending_ui.push_back(pu);
	}
	return c;
}

// What referred to p_old now refers to p_new.
void CocosSceneBuilder::_update_references(Node *p_old, Node *p_new) {
	auto update = [&](Node *&r_node) {
		if (r_node == p_old) {
			r_node = p_new;
		}
	};
	update(root);
	for (Doc *d : docs) {
		for (KeyValue<int, Node *> &kv : d->node_of) {
			update(kv.value);
		}
	}
	if (node_info.has(p_old)) {
		node_info[p_new] = NodeInfo(node_info[p_old]);
		node_info.erase(p_old);
	}
	for (KeyValue<Node *, NodeInfo> &kv : node_info) {
		update(kv.value.visual);
		update(kv.value.label);
		for (Node *&control : kv.value.controls) {
			update(control);
		}
	}
	for (PendingAnimation &pa : pending_animations) {
		update(pa.node);
	}
	for (PendingJoint &pj : pending_joints) {
		update(pj.body);
	}
	for (PendingMeta &pm : pending_meta) {
		update(pm.node);
	}
	for (PendingUI &pu : pending_ui) {
		update(pu.node);
	}
	for (PendingScript &ps : pending_scripts) {
		update(ps.node);
	}
	for (PendingEvent &pe : pending_events) {
		update(pe.control);
	}
	for (PendingSkin &ps : pending_skinned_meshes) {
		update(ps.node);
	}
	for (PendingSkin &ps : pending_skeletal_animations) {
		update(ps.node);
	}
}

void CocosSceneBuilder::_replace_node(Node *p_old, Node *p_new) {
	p_new->set_name(p_old->get_name());
	if (p_old->get_parent()) {
		p_old->replace_by(p_new, true);
	} else {
		// Not attached yet (owners are assigned later): move the children over.
		while (p_old->get_child_count(false)) {
			Node *child = p_old->get_child(0, false);
			p_old->remove_child(child);
			p_new->add_child(child);
		}
		List<StringName> keys;
		p_old->get_meta_list(&keys);
		for (const StringName &key : keys) {
			p_new->set_meta(key, p_old->get_meta(key));
		}
	}
	_update_references(p_old, p_new);
	memdelete(p_old);
}

static Ref<Texture2D> _control_texture(Node *p_node) {
	if (TextureRect *tr = Object::cast_to<TextureRect>(p_node)) {
		return tr->get_texture();
	}
	if (NinePatchRect *np = Object::cast_to<NinePatchRect>(p_node)) {
		return np->get_texture();
	}
	if (Sprite2D *sp = Object::cast_to<Sprite2D>(p_node)) {
		return sp->get_texture();
	}
	if (TextureProgressBar *pb = Object::cast_to<TextureProgressBar>(p_node)) {
		return pb->get_progress_texture();
	}
	if (Control *c = Object::cast_to<Control>(p_node)) {
		// A Button drawing its sprite through a StyleBoxTexture (slider handles).
		if (c->has_theme_stylebox_override("normal")) {
			Ref<StyleBoxTexture> sb = c->get_theme_stylebox("normal");
			if (sb.is_valid()) {
				return sb->get_texture();
			}
		}
	}
	return Ref<Texture2D>();
}

void CocosSceneBuilder::_build_ui_links() {
	// Toggle groups first: their buttons must still be in place.
	for (uint32_t i = 0; i < pending_ui.size(); i++) {
		const PendingUI pu = pending_ui[i];
		const Dictionary &c = pu.component;
		switch (pu.kind) {
			case PendingUI::TOGGLE: {
				// The checkmark is another node's sprite: show it while pressed.
				Node *mark = _node_of_component(pu.doc, prop(c, "checkMark"));
				if (mark && mark != pu.node) {
					_set_visible(mark, Object::cast_to<BaseButton>(pu.node)->is_pressed());
					pu.node->connect(SNAME("toggled"), Callable(mark, "set_visible"), Object::CONNECT_PERSIST);
				}
			} break;
			case PendingUI::TOGGLE_CONTAINER: {
				Ref<ButtonGroup> group;
				group.instantiate();
				group->set_allow_unpress(prop(c, "allowSwitchOff", false));
				for (int j = 0; j < pu.node->get_child_count(false); j++) {
					BaseButton *bb = Object::cast_to<BaseButton>(pu.node->get_child(j, false));
					if (bb && bb->is_toggle_mode()) {
						bb->set_button_group(group);
					}
				}
			} break;
			case PendingUI::SLIDER: {
				Node *handle = _node_of_component(pu.doc, prop(c, "handle"));
				Ref<Texture2D> tex = handle ? _control_texture(handle) : Ref<Texture2D>();
				if (tex.is_valid()) {
					Control *ctl = Object::cast_to<Control>(pu.node);
					ctl->add_theme_icon_override("grabber", tex);
					ctl->add_theme_icon_override("grabber_highlight", tex);
					ctl->add_theme_icon_override("grabber_disabled", tex);
				}
				if (handle && handle != pu.node) {
					_set_visible(handle, false); // The slider draws its own grabber.
				}
			} break;
			case PendingUI::PROGRESS_BAR: {
				TextureProgressBar *pb = Object::cast_to<TextureProgressBar>(pu.node);
				Node *bar = _node_of_component(pu.doc, prop(c, "barSprite"));
				Ref<Texture2D> tex = bar ? _control_texture(bar) : Ref<Texture2D>();
				if (tex.is_valid()) {
					pb->set_progress_texture(tex);
					if (CanvasItem *ci = Object::cast_to<CanvasItem>(bar)) {
						pb->set_tint_progress(ci->get_self_modulate());
					}
				}
				if (bar && bar != pu.node) {
					_set_visible(bar, false);
				}
				const bool reverse = prop(c, "reverse", false);
				if (int(prop(c, "mode", 0)) == 1) {
					pb->set_fill_mode(reverse ? TextureProgressBar::FILL_TOP_TO_BOTTOM : TextureProgressBar::FILL_BOTTOM_TO_TOP);
				} else {
					pb->set_fill_mode(reverse ? TextureProgressBar::FILL_RIGHT_TO_LEFT : TextureProgressBar::FILL_LEFT_TO_RIGHT);
				}
			} break;
			case PendingUI::EDIT_BOX: {
				LineEdit *le = Object::cast_to<LineEdit>(pu.node);
				if (Label *text = Object::cast_to<Label>(_node_of_component(pu.doc, prop(c, "textLabel")))) {
					le->add_theme_font_size_override("font_size", text->get_theme_font_size("font_size"));
					le->add_theme_color_override("font_color", text->get_theme_color("font_color"));
				}
				if (Label *ph = Object::cast_to<Label>(_node_of_component(pu.doc, prop(c, "placeholderLabel")))) {
					le->add_theme_color_override("font_placeholder_color", ph->get_theme_color("font_color"));
				}
			} break;
			default:
				break;
		}
	}

	// Scroll views: Cocos nests ScrollView > view (masked) > content. The
	// masked view becomes a ScrollContainer that scrolls the content.
	for (uint32_t i = 0; i < pending_ui.size(); i++) {
		const PendingUI pu = pending_ui[i];
		if (pu.kind != PendingUI::SCROLL_VIEW) {
			continue;
		}
		const Dictionary &c = pu.component;
		Control *content = Object::cast_to<Control>(_node_of_component(pu.doc, prop(c, "content")));
		Control *view = content ? Object::cast_to<Control>(content->get_parent()) : nullptr;
		if (!content || !view || view == pu.node || Object::cast_to<ScrollContainer>(view)) {
			_warn_once("scroll_layout", "A ScrollView without the usual view/content nesting is kept as plain Controls.");
			continue;
		}
		ScrollContainer *sc = memnew(ScrollContainer);
		for (int side = 0; side < 4; side++) {
			sc->set_anchor(Side(side), view->get_anchor(Side(side)), false, true);
			sc->set_offset(Side(side), view->get_offset(Side(side)));
		}
		sc->set_pivot_offset(view->get_pivot_offset());
		sc->set_rotation(view->get_rotation());
		sc->set_scale(view->get_scale());
		sc->set_visible(view->is_visible());
		sc->set_process_mode(view->get_process_mode());
		sc->set_modulate(view->get_modulate());
		sc->set_clip_contents(true);
		bool horizontal = prop(c, "horizontal", false);
		bool vertical = prop(c, "vertical", true);
		if (type_of(c) == "cc.PageView") {
			const bool dir_vertical = int(prop(c, "direction", 0)) == 1; // HORIZONTAL=0, VERTICAL=1
			horizontal = !dir_vertical;
			vertical = dir_vertical;
		}
		sc->set_horizontal_scroll_mode(horizontal ? ScrollContainer::SCROLL_MODE_AUTO : ScrollContainer::SCROLL_MODE_DISABLED);
		sc->set_vertical_scroll_mode(vertical ? ScrollContainer::SCROLL_MODE_AUTO : ScrollContainer::SCROLL_MODE_DISABLED);
		if (view->has_meta("cocos_components")) {
			sc->set_meta("cocos_components", view->get_meta("cocos_components"));
		}
		const NodeInfo *ci = node_info.getptr(content);
		if (ci) {
			// Only the scrolling axes keep the content's size; on a fixed axis it
			// would make the ScrollContainer itself grow.
			content->set_custom_minimum_size(Vector2(horizontal ? ci->size.x : 0.0, vertical ? ci->size.y : 0.0));
		}
		_replace_node(view, sc);
		// Cocos draws its own scroll bars as nodes; ScrollContainer has native ones.
		for (const char *bar : { "horizontalScrollBar", "verticalScrollBar" }) {
			if (Node *bar_node = _node_of_component(pu.doc, prop(c, bar))) {
				_set_visible(bar_node, false);
			}
		}
		if (type_of(c) == "cc.PageView") {
			_warn_once("pageview", "PageView becomes a ScrollContainer; page snapping and indicators need a script.");
		}
	}
	pending_ui.clear();
}

// ---------------------------------------------------------------------------
// Prefabs
// ---------------------------------------------------------------------------

void CocosSceneBuilder::_collect_instance_patches(Doc *p_outer, const Dictionary &p_instance, LocalVector<PrefabPatch> &r_patches) {
	auto local_id = [&](const Variant &p_target) {
		Vector<String> ids;
		Array arr = _obj(p_outer, p_target).get("localID", Array());
		for (int i = 0; i < arr.size(); i++) {
			ids.push_back(arr[i]);
		}
		return ids;
	};

	Array overrides = p_instance.get("propertyOverrides", Array());
	for (int i = 0; i < overrides.size(); i++) {
		Dictionary o = _obj(p_outer, overrides[i]);
		PrefabPatch p;
		p.kind = PrefabPatch::SET_PROPERTY;
		p.local_id = local_id(o.get("targetInfo", Variant()));
		p.property_path = o.get("propertyPath", Array());
		p.value = o.get("value", Variant());
		p.src_doc = p_outer;
		r_patches.push_back(p);
	}

	struct Mount {
		const char *list;
		const char *items;
		PrefabPatch::Kind kind;
	};
	const Mount mounts[] = {
		{ "mountedChildren", "nodes", PrefabPatch::MOUNT_CHILDREN },
		{ "mountedComponents", "components", PrefabPatch::MOUNT_COMPONENTS },
	};
	for (const Mount &m : mounts) {
		Array list = p_instance.get(m.list, Array());
		for (int i = 0; i < list.size(); i++) {
			Dictionary info = _obj(p_outer, list[i]);
			PrefabPatch p;
			p.kind = m.kind;
			p.local_id = local_id(info.get("targetInfo", Variant()));
			p.src_doc = p_outer;
			Array items = info.get(m.items, Array());
			for (int j = 0; j < items.size(); j++) {
				const int id = _ref_id(items[j]);
				if (id >= 0) {
					p.src_ids.push_back(id);
				}
			}
			r_patches.push_back(p);
		}
	}

	Array removed = p_instance.get("removedComponents", Array());
	for (int i = 0; i < removed.size(); i++) {
		PrefabPatch p;
		p.kind = PrefabPatch::REMOVE_COMPONENT;
		p.local_id = local_id(removed[i]);
		r_patches.push_back(p);
	}
}

// A value of p_from's file for use in p_to: the plain objects it refers to are
// added to p_to, nodes and components stay references into p_from.
Variant CocosSceneBuilder::_transplant(Doc *p_from, Doc *p_to, const Variant &p_value, HashMap<int, int> &r_copied, int p_depth) {
	if (p_depth > 64) {
		return Variant();
	}
	if (p_value.get_type() == Variant::ARRAY) {
		Array out;
		for (const Variant &v : Array(p_value)) {
			out.push_back(_transplant(p_from, p_to, v, r_copied, p_depth + 1));
		}
		return out;
	}
	if (p_value.get_type() != Variant::DICTIONARY) {
		return p_value;
	}
	const Dictionary d = p_value;
	if (!d.has("__id__")) {
		Dictionary out;
		for (const Variant *k = d.next(); k; k = d.next(k)) {
			out[*k] = _transplant(p_from, p_to, d[*k], r_copied, p_depth + 1);
		}
		return out;
	}
	const int id = d["__id__"];
	const Dictionary obj = _obj(p_from, d);
	if (obj.is_empty()) {
		return Variant();
	}
	Dictionary ref;
	if (type_of(obj) == "cc.Node" || type_of(obj) == "cc.Scene" || obj.has("node")) {
		ref["__external__"] = int(external_refs.size());
		external_refs.push_back(Pair<Doc *, int>(p_from, id));
		return ref;
	}
	if (!r_copied.has(id)) {
		const int at = p_to->objects.size();
		r_copied[id] = at; // First: it can refer to itself.
		p_to->objects.push_back(Dictionary());
		Dictionary copy;
		for (const Variant *k = obj.next(); k; k = obj.next(k)) {
			copy[*k] = _transplant(p_from, p_to, obj[*k], r_copied, p_depth + 1);
		}
		p_to->objects[at] = copy;
	}
	ref["__id__"] = r_copied[id];
	return ref;
}

void CocosSceneBuilder::_apply_property_patch(Doc *p_doc, int p_obj_id, const PrefabPatch &p_patch) {
	if (p_patch.property_path.is_empty()) {
		return;
	}
	const String first_key = p_patch.property_path[0];
	if (first_key == "lightmapSettings" || first_key == "_prefab" || first_key == "__editorExtras__") {
		return; // Editor bookkeeping with no runtime meaning.
	}
	HashMap<int, int> copied;
	const Variant value = p_patch.src_doc ? _transplant(p_patch.src_doc, p_doc, p_patch.value, copied, 0) : p_patch.value.duplicate(true);
	Variant cur = p_doc->objects[p_obj_id];
	for (int i = 0; i < p_patch.property_path.size() - 1; i++) {
		const String key = p_patch.property_path[i];
		Variant next;
		if (cur.get_type() == Variant::DICTIONARY) {
			next = Dictionary(cur).get(key, Variant());
		} else if (cur.get_type() == Variant::ARRAY && key.is_valid_int() && key.to_int() >= 0 && key.to_int() < Array(cur).size()) {
			next = Array(cur)[key.to_int()];
		}
		if (_ref_id(next) >= 0) {
			next = _obj(p_doc, next); // Follow {"__id__"} into the prefab.
		}
		if (next.get_type() != Variant::DICTIONARY && next.get_type() != Variant::ARRAY) {
			return;
		}
		cur = next;
	}
	const String last = p_patch.property_path[p_patch.property_path.size() - 1];
	if (cur.get_type() == Variant::DICTIONARY) {
		Dictionary d = cur;
		d[last] = value;
	} else if (cur.get_type() == Variant::ARRAY) {
		// Lists can grow: "length" comes first, then the new elements.
		Array a = cur;
		if (last == "length") {
			a.resize(CLAMP(int(value), 0, 4096));
		} else if (last.is_valid_int() && last.to_int() >= 0 && last.to_int() < 4096) {
			if (last.to_int() >= a.size()) {
				a.resize(last.to_int() + 1);
			}
			a[last.to_int()] = value;
		}
	}
}

// The object p_local_id names inside the prefab instance at p_node_id: the
// instances to go through, then the object itself.
bool CocosSceneBuilder::_find_in_instance(Doc *p_doc, int p_node_id, const Array &p_local_id, Doc *&r_doc, int &r_id) const {
	Doc *const *found = p_doc->instance_doc.getptr(p_node_id);
	if (!found || p_local_id.is_empty()) {
		return false;
	}
	Doc *doc = *found;
	for (int i = 0; i < p_local_id.size() - 1; i++) {
		const int *placeholder = doc->instance_ids.getptr(String(p_local_id[i]));
		Doc *const *inner = placeholder ? doc->instance_doc.getptr(*placeholder) : nullptr;
		if (!inner) {
			return false;
		}
		doc = *inner;
	}
	const int *id = doc->file_id_to_obj.getptr(String(p_local_id[p_local_id.size() - 1]));
	if (!id) {
		return false;
	}
	r_doc = doc;
	r_id = *id;
	// The root of an instance nested right there is its placeholder's content.
	return true;
}

// Creator 3.4+ stores references into (or from) prefab instances apart from the
// component, whose own field is null. Puts them where they belong. Inner files
// first, so that the outer ones win.
void CocosSceneBuilder::_apply_target_overrides() {
	for (int64_t d = int64_t(docs.size()) - 1; d >= 0; d--) {
		Doc *doc = docs[d];
		for (int i = 0; i < doc->objects.size(); i++) {
			if (doc->objects[i].get_type() != Variant::DICTIONARY || type_of(doc->objects[i]) != "cc.TargetOverrideInfo") {
				continue;
			}
			const Dictionary o = doc->objects[i];
			const Array path = o.get("propertyPath", Array());
			Doc *source_doc = doc;
			int source = _ref_id(o.get("source", Variant()));
			Doc *target_doc = doc;
			int target = _ref_id(o.get("target", Variant()));
			if (source < 0 || target < 0 || path.is_empty()) {
				continue;
			}
			const Array source_id = _obj(doc, o.get("sourceInfo", Variant())).get("localID", Array());
			const Array target_id = _obj(doc, o.get("targetInfo", Variant())).get("localID", Array());
			bool ok = source_id.is_empty() || _find_in_instance(doc, source, source_id, source_doc, source);
			if (ok && !target_id.is_empty() && !_find_in_instance(doc, target, target_id, target_doc, target)) {
				// Part of a model: its instance is the closest there is.
				ok = !doc->instance_doc.has(target) && doc->node_of.has(target);
				target_doc = doc;
			}
			if (!ok || source >= source_doc->objects.size() || source_doc->objects[source].get_type() != Variant::DICTIONARY) {
				_warn_once("target_override:" + String(path[0]), "A reference into a prefab ('" + String(path[0]) + "') could not be resolved.");
				continue;
			}
			// Walk to the field and set it.
			Variant cur = source_doc->objects[source];
			for (int p = 0; p < path.size() - 1 && cur.get_type() != Variant::NIL; p++) {
				const String key = path[p];
				Variant next;
				if (cur.get_type() == Variant::DICTIONARY) {
					next = Dictionary(cur).get(key, Variant());
				} else if (cur.get_type() == Variant::ARRAY && key.is_valid_int() && key.to_int() >= 0 && key.to_int() < Array(cur).size()) {
					next = Array(cur)[key.to_int()];
				}
				cur = _ref_id(next) >= 0 ? Variant(_obj(source_doc, next)) : next;
			}
			Dictionary ref;
			ref["__external__"] = int(external_refs.size());
			const String last = path[path.size() - 1];
			if (cur.get_type() == Variant::DICTIONARY) {
				Dictionary fields = cur;
				fields[last] = ref;
			} else if (cur.get_type() == Variant::ARRAY && last.is_valid_int() && last.to_int() >= 0 && last.to_int() < 4096) {
				Array a = cur;
				if (last.to_int() >= a.size()) {
					a.resize(last.to_int() + 1);
				}
				a[last.to_int()] = ref;
			} else {
				continue;
			}
			external_refs.push_back(Pair<Doc *, int>(target_doc, target));
		}
	}
}

Node *CocosSceneBuilder::_instance_model_scene(const String &p_path, const LocalVector<PrefabPatch> &p_patches, const String &p_root_id, int p_depth) {
	if (!ResourceLoader::exists(db->resource_path(p_path), "PackedScene")) {
		_warn_once("nomodel:" + p_path, "Model '" + p_path + "' could not be loaded.");
		return nullptr;
	}
	Ref<PackedScene> ps = ResourceLoader::load(db->resource_path(p_path), "PackedScene");
	Node *inst = ps.is_valid() ? ps->instantiate(PackedScene::GEN_EDIT_STATE_INSTANCE) : nullptr;
	if (!inst) {
		return nullptr;
	}
	inst->set_scene_file_path(db->resource_path(p_path));

	// Overrides of the model's root (name, transform, active) are applied. Cocos
	// names the nodes inside of a model by ids that only its own import knows.
	Dictionary root_props;
	Parent child_ctx;
	child_ctx.kind = Parent::SPATIAL;
	for (const PrefabPatch &p : p_patches) {
		const bool on_root = p.local_id.is_empty() || p_root_id.is_empty() || (p.local_id.size() == 1 && p.local_id[0] == p_root_id);
		if (p.kind == PrefabPatch::MOUNT_CHILDREN) {
			for (int id : p.src_ids) {
				if (Node *child = _build_node(p.src_doc, id, child_ctx, p_depth + 1)) {
					inst->add_child(child, true);
				}
			}
			if (!on_root) {
				_warn_once("model_mount:" + p_path, "Nodes added below a part of the model '" + p_path + "' are put below the model itself.");
			}
			continue;
		}
		if (p.kind == PrefabPatch::MOUNT_COMPONENTS) {
			for (int id : p.src_ids) {
				if (id < 0 || id >= p.src_doc->objects.size() || p.src_doc->objects[id].get_type() != Variant::DICTIONARY) {
					continue;
				}
				const Dictionary c = p.src_doc->objects[id];
				const String t = type_of(c);
				_queue_meta(inst, p.src_doc, "cocos_components", c);
				const String gd = CocosUUID::is_compressed(t) ? db->resource_path(db->get_path(CocosUUID::decompress(t))) : String();
				if (options.attach_scripts && gd.get_extension() == "gd" && FileAccess::exists(gd)) {
					PendingScript psc;
					psc.doc = p.src_doc;
					psc.node = inst;
					psc.component = c;
					psc.gd_path = gd;
					pending_scripts.push_back(psc);
				} else {
					_warn_once("model_component:" + t, "Component '" + t + "' added to a model instance is kept as metadata.");
				}
			}
			continue;
		}
		if (p.kind != PrefabPatch::SET_PROPERTY || p.property_path.size() != 1) {
			continue;
		}
		const String key = p.property_path[0];
		if (!on_root) {
			if (!_is_any(key, { "lightmapSettings", "_prefab", "__editorExtras__", "_skinningRoot", "_name" })) {
				_warn_once("model_part:" + p_path + key, "An override of '" + key + "' on a part of the model '" + p_path + "' is not applied.");
			}
			continue;
		}
		if (_is_any(key, { "_name", "_lpos", "_lrot", "_lscale", "_euler", "_active" })) {
			root_props[key] = p.value;
		} else if (_is_any(key, { "lightmapSettings", "_prefab", "__editorExtras__", "_skinningRoot" })) {
			continue; // Editor bookkeeping / rebuilt by Blazium's model import.
		} else {
			_warn_once("model_override:" + key, "Overrides of '" + key + "' on model instances are not applied.");
		}
	}
	if (root_props.has("_name")) {
		inst->set_name(String(root_props["_name"]).validate_node_name());
	}
	_apply_transform_3d(inst, root_props);
	if (options.hide_inactive_nodes && !bool(root_props.get("_active", true))) {
		_set_visible(inst, false);
		inst->set_process_mode(Node::PROCESS_MODE_DISABLED);
	}
	return inst;
}

Node *CocosSceneBuilder::_instantiate_prefab(Doc *p_outer, int p_node_id, const Dictionary &p_prefab_info, const LocalVector<PrefabPatch> &p_inherited, const Parent &p_parent, int p_depth) {
	const String uuid = Dictionary(p_prefab_info.get("asset", Dictionary())).get("__uuid__", String());
	if (uuid.is_empty()) {
		return nullptr;
	}
	const String path = db->get_path(uuid);
	if (path.is_empty()) {
		_warn_once("missing:" + uuid, vformat("Prefab %s used in '%s' is not in the assets folder.", uuid, p_outer->path));
		return nullptr;
	}

	// This instance's own overrides first, then the ones forwarded from the
	// files that contain it, so the outermost file wins (as in Cocos).
	LocalVector<PrefabPatch> patches;
	_collect_instance_patches(p_outer, _obj(p_outer, p_prefab_info.get("instance", Variant())), patches);
	for (const PrefabPatch &p : p_inherited) {
		patches.push_back(p);
	}

	if (_is_model_file(path)) {
		// Dropping an .fbx/.gltf into a Cocos scene instances the model's
		// auto-generated prefab; use Blazium's import of the same model.
		Node *n = _instance_model_scene(path, patches, p_prefab_info.get("fileId", String()), p_depth);
		if (n) {
			p_outer->node_of[p_node_id] = n;
		}
		return n;
	}

	Doc *pdoc = _load_doc(path);
	if (!pdoc || pdoc->objects.is_empty()) {
		return nullptr;
	}
	_index_file_ids(pdoc);
	const int root_id = _ref_id(Dictionary(pdoc->objects[0]).get("data", Variant()));
	if (root_id < 0) {
		_warn("'" + path + "' has no root node.");
		return nullptr;
	}

	for (const PrefabPatch &p : patches) {
		if (p.local_id.is_empty()) {
			continue;
		}
		if (p.local_id.size() > 1) {
			// Targets something inside a prefab nested in this one.
			PrefabPatch fwd = p;
			fwd.local_id = p.local_id.slice(1);
			pdoc->forwarded[p.local_id[0]].push_back(fwd);
			continue;
		}
		const String &fid = p.local_id[0];
		switch (p.kind) {
			case PrefabPatch::SET_PROPERTY:
				if (pdoc->file_id_to_obj.has(fid)) {
					_apply_property_patch(pdoc, pdoc->file_id_to_obj[fid], p);
				}
				break;
			case PrefabPatch::MOUNT_CHILDREN:
			case PrefabPatch::MOUNT_COMPONENTS:
				pdoc->mounted[fid].push_back(p);
				break;
			case PrefabPatch::REMOVE_COMPONENT:
				pdoc->removed_components.insert(fid);
				break;
		}
	}

	if (!_enter_prefab(path)) {
		return nullptr;
	}
	p_outer->instance_doc[p_node_id] = pdoc;
	Node *n = _build_node(pdoc, root_id, p_parent, p_depth + 1);
	prefab_stack.remove_at(prefab_stack.size() - 1);
	if (n) {
		n->set_meta("cocos_prefab", db->resource_path(path));
		p_outer->node_of[p_node_id] = n;
	}
	return n;
}

// ---------------------------------------------------------------------------
// Node tree
// ---------------------------------------------------------------------------

Node *CocosSceneBuilder::_build_node(Doc *p_doc, int p_id, const Parent &p_parent, int p_depth) {
	if (p_depth > MAX_DEPTH) {
		_warn_once("too_deep:" + p_doc->path, vformat("'%s' has nodes more than %d levels deep, which are left out.", p_doc->path, MAX_DEPTH));
		return nullptr;
	}
	if (p_id < 0 || p_id >= p_doc->objects.size()) {
		return nullptr;
	}
	if (p_doc->visited.has(p_id)) {
		_warn_once("node_twice:" + p_doc->path, "'" + p_doc->path + "' has nodes with more than one parent; they are only converted once.");
		return nullptr;
	}
	if (++node_count > MAX_NODES) {
		_warn_once("too_many_nodes", vformat("The scene has more than %d nodes; the rest are left out.", MAX_NODES));
		return nullptr;
	}
	p_doc->visited.insert(p_id);
	const Dictionary n = p_doc->objects[p_id];

	// Nested prefab instance: in Creator 3.4+ the node is just a placeholder;
	// the real content comes from the prefab file plus overrides.
	const Dictionary prefab_info = _obj(p_doc, n.get("_prefab", Variant()));
	if (!prefab_info.is_empty() && !_obj(p_doc, prefab_info.get("instance", Variant())).is_empty()) {
		// Outer files name a nested instance by the instance's own id.
		const String fid = _obj(p_doc, prefab_info["instance"]).get("fileId", String());
		static const LocalVector<PrefabPatch> no_patches;
		const LocalVector<PrefabPatch> *fwd = fid.is_empty() ? nullptr : p_doc->forwarded.getptr(fid);
		if (!fwd) {
			fwd = p_doc->forwarded.getptr(prefab_info.get("fileId", String()));
		}
		p_doc->instance_ids[fid] = p_id;
		Node *inst = _instantiate_prefab(p_doc, p_id, prefab_info, fwd ? *fwd : no_patches, p_parent, p_depth);
		if (inst) {
			return inst;
		}
		// Fall through and build whatever the placeholder holds.
	}
	if (p_doc->is_v2 && bool(prefab_info.get("sync", false)) && _ref_id(prefab_info.get("root", Variant())) == p_id && !prefab_stack.has(db->get_path(Dictionary(prefab_info.get("asset", Dictionary())).get("__uuid__", String())))) {
		// Creator 2.x "auto sync" instances: the node keeps its name, place and
		// rotation, all else comes from the prefab.
		LocalVector<PrefabPatch> own;
		auto keep = [&](const Array &p_path, const Variant &p_value) {
			PrefabPatch p;
			p.local_id.push_back(prefab_info.get("fileId", String()));
			p.property_path = p_path;
			p.value = p_value;
			own.push_back(p);
		};
		for (const char *key : { "_name", "_active", "_position", "_quat", "_eulerAngles", "_rotationX", "_rotationY", "_zIndex" }) {
			if (n.has(key)) {
				keep(Array({ key }), n[key]);
			}
		}
		const Array trs = _trs_array(n);
		for (int i = 0; i < 7 && i < trs.size(); i++) {
			keep(Array({ "_trs", "array", itos(i) }), trs[i]);
		}
		if (Node *inst = _instantiate_prefab(p_doc, p_id, prefab_info, own, p_parent, p_depth)) {
			return inst;
		}
	}

	const String node_fid = _file_id_of(p_doc, n);
	const LocalVector<PrefabPatch> *mounted = node_fid.is_empty() ? nullptr : p_doc->mounted.getptr(node_fid);

	LocalVector<Pair<Doc *, Dictionary>> comps;
	Array comp_refs = n.get("_components", Array());
	for (int i = 0; i < comp_refs.size(); i++) {
		Dictionary c = _obj(p_doc, comp_refs[i]);
		if (c.is_empty()) {
			continue;
		}
		const String cfid = _file_id_of(p_doc, c);
		if (!cfid.is_empty() && p_doc->removed_components.has(cfid)) {
			continue;
		}
		comps.push_back(Pair<Doc *, Dictionary>(p_doc, c));
	}
	if (mounted) {
		for (const PrefabPatch &p : *mounted) {
			if (p.kind == PrefabPatch::MOUNT_COMPONENTS) {
				for (int id : p.src_ids) {
					if (id < 0 || id >= p.src_doc->objects.size() || p.src_doc->objects[id].get_type() != Variant::DICTIONARY) {
						continue;
					}
					Dictionary c = p.src_doc->objects[id];
					{
						comps.push_back(Pair<Doc *, Dictionary>(p.src_doc, c));
					}
				}
			}
		}
	}

	auto find = [&](std::initializer_list<const char *> p_types) -> const Pair<Doc *, Dictionary> * {
		for (const Pair<Doc *, Dictionary> &c : comps) {
			if (_is_any(type_of(c.second), p_types)) {
				return &c;
			}
		}
		return nullptr;
	};

	// --- 2D or 3D? ---
	bool has_2d = false;
	bool has_3d = false;
	for (const Pair<Doc *, Dictionary> &c : comps) {
		const String t = type_of(c.second);
		has_2d = has_2d || _is_2d_component(t) || _is_collider_2d(t);
		has_3d = has_3d || _is_3d_component(t);
	}
	bool v2_3d = p_doc->is_v2 && bool(n.get("_is3DNode", false));
	if (const Pair<Doc *, Dictionary> *cam = p_doc->is_v2 ? find({ "cc.Camera" }) : nullptr) {
		v2_3d = v2_3d || int(prop(cam->second, "projection", 0)) == 1;
	}
	// A 3D renderer (mesh, skinned mesh, particles, lights) makes a node 3D even
	// with a UITransform: Cocos draws 3D inside UI through UIMeshRenderer.
	const bool is_2d = !has_3d && (has_2d || (p_doc->is_v2 ? !v2_3d : p_parent.is_2d()));

	const Content content = _get_content(p_doc, n, comps);
	const bool is_canvas = find({ "cc.Canvas" }) != nullptr;

	// 2.x keeps tint and opacity on the node itself.
	Color tint(1, 1, 1, 1);
	if (p_doc->is_v2 && n.has("_color")) {
		tint = to_color(n["_color"]);
		tint.a = 1.0;
	}
	double opacity = p_doc->is_v2 ? double(n.get("_opacity", 255)) / 255.0 : 1.0;
	if (const Pair<Doc *, Dictionary> *op = find({ "cc.UIOpacity" })) {
		opacity *= double(prop(op->second, "opacity", 255)) / 255.0;
	}

	Node *primary = nullptr;
	LocalVector<Node *> extras; // Drawn under the Cocos children, in order.
	LocalVector<Node *> shapes; // Collision shapes for the body.
	bool hide_edit_box_labels = false;

	// UI nodes become Controls. Anything that has to be a Node2D (physics,
	// cameras, particles, skeletal 2D, tile maps) keeps the Node2D path.
	bool needs_node2d = find({ "cc.Camera", "cc.ParticleSystem2D", "sp.Skeleton", "dragonBones.ArmatureDisplay", "cc.TiledMap", "cc.RigidBody2D" }) != nullptr;
	for (const Pair<Doc *, Dictionary> &c : comps) {
		needs_node2d = needs_node2d || _is_collider_2d(type_of(c.second));
	}
	// A node without a UITransform inside UI is a zero-size Control: its
	// children then anchor to its position, as they do in Cocos.
	// The root of a UI prefab is a Control, too: it is instanced into UI later.
	bool ui_prefab = p_parent.kind == Parent::ROOT && p_depth == 0;
	if (ui_prefab) {
		ui_prefab = p_doc->is_v2 ? find({ "cc.Button", "cc.Toggle", "cc.ToggleContainer", "cc.Slider", "cc.ProgressBar", "cc.EditBox", "cc.ScrollView", "cc.PageView", "cc.Layout", "cc.Widget" }) != nullptr : find({ "cc.UITransform" }) != nullptr;
	}
	const bool ui = options.ui_as_controls && is_2d && !needs_node2d && ((is_canvas && content.has_size) || p_parent.kind == Parent::CONTROL || ui_prefab);
	const Pair<Doc *, Dictionary> *widget = find({ "cc.Widget" });

	Container *layout_container = nullptr;
	Rect2 baked_rect;
	const Pair<Doc *, Dictionary> *layout = ui ? find({ "cc.Layout" }) : nullptr;
	if (ui) {
		Control *c = _make_ui_primary(p_doc, comps, content, tint, extras, hide_edit_box_labels);
		if (layout) {
			// LayoutType: NONE=0, HORIZONTAL=1, VERTICAL=2, GRID=3.
			const int lt = prop(layout->second, "layoutType", prop(layout->second, "type", 0));
			if (lt >= 1 && lt <= 3 && c->get_class_name() == SNAME("Control") && extras.is_empty()) {
				const Dictionary &lc = layout->second;
				if (lt == 3) {
					GridContainer *grid = memnew(GridContainer);
					grid->add_theme_constant_override("h_separation", int(prop(lc, "spacingX", 0)));
					grid->add_theme_constant_override("v_separation", int(prop(lc, "spacingY", 0)));
					layout_container = grid;
				} else {
					BoxContainer *box = lt == 1 ? (BoxContainer *)memnew(HBoxContainer) : (BoxContainer *)memnew(VBoxContainer);
					box->add_theme_constant_override("separation", int(prop(lc, lt == 1 ? "spacingX" : "spacingY", 0)));
					if (lt == 1 && int(prop(lc, "horizontalDirection", 0)) == 1) {
						box->set_layout_direction(Control::LAYOUT_DIRECTION_RTL);
					}
					if (lt == 2 && int(prop(lc, "verticalDirection", 1)) == 0) {
						box->set_alignment(BoxContainer::ALIGNMENT_END);
						_warn_once("layout_btt", "Bottom-to-top vertical layouts are aligned to the bottom but keep top-to-bottom child order.");
					}
					layout_container = box;
				}
				layout_container->set_mouse_filter(c->get_mouse_filter());
				for (PendingUI &pu : pending_ui) {
					if (pu.node == c) {
						pu.node = layout_container; // e.g. a ToggleContainer on the same node
					}
				}
				memdelete(c);
				c = layout_container;
			} else if (lt >= 1) {
				_warn_once("layout_drawn", "Layouts on nodes that draw something themselves (sprite, button...) keep their editor-baked child positions.");
			}
		}
		primary = c;
		if (const Pair<Doc *, Dictionary> *mask = find({ "cc.Mask" })) {
			const int mask_type = prop(mask->second, "type", 0);
			const bool sprite_stencil = p_doc->is_v2 ? mask_type == 2 : mask_type == 3;
			if (sprite_stencil && (Object::cast_to<TextureRect>(c) || Object::cast_to<NinePatchRect>(c))) {
				c->set_clip_children_mode(CanvasItem::CLIP_CHILDREN_ONLY);
			} else {
				c->set_clip_contents(true);
				if (mask_type == 1) {
					_warn_once("mask_ellipse_ui", "Ellipse masks on UI nodes clip to their rectangle.");
				}
			}
			if (bool(prop(mask->second, "inverted", false))) {
				_warn_once("mask_inverted", "Inverted masks are imported as normal (non-inverted) masks.");
			}
		}
	} else if (is_2d) {
		// Physics body (or static/trigger body for bare colliders).
		const Pair<Doc *, Dictionary> *body = find({ "cc.RigidBody2D" });
		LocalVector<const Pair<Doc *, Dictionary> *> colliders;
		for (const Pair<Doc *, Dictionary> &c : comps) {
			if (_is_collider_2d(type_of(c.second))) {
				colliders.push_back(&c);
			}
		}
		if (options.import_physics && (body || !colliders.is_empty())) {
			bool all_sensors = true;
			for (const Pair<Doc *, Dictionary> *c : colliders) {
				all_sensors = all_sensors && bool(prop(c->second, "sensor", false));
			}
			primary = _make_body_2d(body ? body->second : Dictionary(), body != nullptr, all_sensors);
			_set_collision_bits(primary, n, body ? body->second : Dictionary(), p_doc->is_v2);
			if (RigidBody2D *rb = Object::cast_to<RigidBody2D>(primary)) {
				// Box2D weighs shapes: density times area.
				double mass = 0.0;
				for (const Pair<Doc *, Dictionary> *c : colliders) {
					const String t = type_of(c->second);
					double area = 0.0;
					if (t.contains("Circle")) {
						area = Math::PI * Math::pow(double(prop(c->second, "radius", 50.0)), 2.0);
					} else if (t.contains("Polygon")) {
						const Array pts = prop(c->second, "points", Array());
						for (int i = 0; i < pts.size(); i++) {
							area += to_vec2(pts[i]).cross(to_vec2(pts[(i + 1) % pts.size()])) * 0.5;
						}
						area = Math::abs(area);
					} else {
						const Vector2 s = to_vec2(prop(c->second, "size"), Vector2(100, 100));
						area = Math::abs(s.x * s.y);
					}
					mass += area * double(prop(c->second, "density", 1.0));
				}
				Vector2 pos, scale;
				double angle;
				_read_local_2d(n, pos, angle, scale);
				rb->set_mass(CLAMP(mass * Math::abs(scale.x * scale.y) / (PIXELS_PER_METER * PIXELS_PER_METER), 0.001, 1000000.0));
			}
			const bool is_area = Object::cast_to<Area2D>(primary) != nullptr;
			Area2D *sensor_area = nullptr;
			for (const Pair<Doc *, Dictionary> *c : colliders) {
				Node *shape = _make_shape_2d(type_of(c->second), c->second);
				if (!is_area && bool(prop(c->second, "sensor", false))) {
					// A body cannot have trigger shapes in Blazium; give them an Area2D.
					if (!sensor_area) {
						sensor_area = memnew(Area2D);
						sensor_area->set_name("Sensor");
						_set_collision_bits(sensor_area, n, body ? body->second : Dictionary(), p_doc->is_v2);
						shapes.push_back(sensor_area);
					}
					sensor_area->add_child(shape, true);
				} else {
					shapes.push_back(shape);
				}
			}
			if (!colliders.is_empty()) {
				const Dictionary &c0 = colliders[0]->second;
				const double friction = prop(c0, "friction", 0.2);
				const double bounce = prop(c0, "restitution", 0.0);
				{ // Always: Blazium's own default friction is 1.
					Ref<PhysicsMaterial> pm;
					pm.instantiate();
					pm->set_friction(friction);
					pm->set_bounce(bounce);
					if (RigidBody2D *rb = Object::cast_to<RigidBody2D>(primary)) {
						rb->set_physics_material_override(pm);
					} else if (StaticBody2D *sb = Object::cast_to<StaticBody2D>(primary)) {
						sb->set_physics_material_override(pm);
					}
				}
			}
		}

		if (const Pair<Doc *, Dictionary> *cam = find({ "cc.Camera" })) {
			if (options.import_cameras) {
				Node *c = _make_camera(cam->second, true);
				const double zoom = prop(cam->second, "zoomRatio", 1.0); // 2.x
				Object::cast_to<Camera2D>(c)->set_enabled(prop(cam->second, "enabled", true));
				if (Camera2D *c2 = Object::cast_to<Camera2D>(c); c2 && zoom != 1.0 && zoom > 0.0) {
					c2->set_zoom(Vector2(zoom, zoom)); // Around the center, so not anchored as below.
				} else if (c2 && p_parent.kind == Parent::CONTROL) {
					// UI canvases are Controls that follow the window size. A camera
					// centered on the design resolution would shift them at any other
					// size, so it is anchored top-left at the canvas origin instead;
					// only a camera moved away from the canvas center scrolls.
					c2->set_anchor_mode(Camera2D::ANCHOR_MODE_FIXED_TOP_LEFT);
					c2->set_offset(-p_parent.anchor_point());
				}
				if (!primary) {
					primary = c;
				} else {
					extras.push_back(c);
				}
			}
		}
		if (const Pair<Doc *, Dictionary> *spr = find({ "cc.Sprite" })) {
			Node *s = _make_sprite(spr->first, spr->second, content, tint, primary == nullptr);
			if (!bool(prop(spr->second, "enabled", true))) {
				_set_visible(s, false);
			}
			if (!primary && Object::cast_to<Sprite2D>(s)) {
				primary = s;
			} else {
				extras.push_back(s);
			}
		}
		if (const Pair<Doc *, Dictionary> *ps = find({ "cc.ParticleSystem2D" })) {
			Node *particles = _make_particles_2d(ps->first, ps->second);
			if (!primary) {
				primary = particles;
			} else {
				extras.push_back(particles);
			}
		}
		if (const Pair<Doc *, Dictionary> *dbc = find({ "dragonBones.ArmatureDisplay" })) {
			if (Node *arm = _make_dragonbones(dbc->first, dbc->second)) {
				if (!bool(prop(dbc->second, "enabled", true))) {
					_set_visible(arm, false);
				}
				if (!primary) {
					primary = arm;
				} else {
					extras.push_back(arm);
				}
			}
		}
		if (const Pair<Doc *, Dictionary> *tm = find({ "cc.TiledMap" })) {
			if (Node *m = _make_tiled_map(tm->first, tm->second, content)) {
				extras.push_back(m);
			}
		}
		if (const Pair<Doc *, Dictionary> *lab = find({ "cc.Label" })) {
			Node *l = _make_label(lab->first, lab->second, comps, content, tint);
			if (!bool(prop(lab->second, "enabled", true))) {
				_set_visible(l, false);
			}
			extras.push_back(l);
		}
		if (const Pair<Doc *, Dictionary> *rt = find({ "cc.RichText" })) {
			extras.push_back(_make_rich_text(rt->first, rt->second, content, tint));
		}
		if (options.import_ui_controls) {
			if (const Pair<Doc *, Dictionary> *eb = find({ "cc.EditBox" })) {
				extras.push_back(_make_edit_box(eb->first, eb->second, content));
				hide_edit_box_labels = true;
			}
			if (const Pair<Doc *, Dictionary> *btn = find({ "cc.Button" })) {
				Node *b = _make_button(btn->first, btn->second, content);
				_queue_meta(b, btn->first, "cocos_click_events", prop(btn->second, "clickEvents", Array()));
				_queue_events(btn->first, b, prop(btn->second, "clickEvents", Array()), "pressed", 0);
				extras.push_back(b);
			}
		}
		if (const Pair<Doc *, Dictionary> *mask = find({ "cc.Mask" })) {
			// 3.x: GRAPHICS_RECT=0, GRAPHICS_ELLIPSE=1, GRAPHICS_STENCIL=2, SPRITE_STENCIL=3.
			// 2.x: RECT=0, ELLIPSE=1, IMAGE_STENCIL=2.
			const int mask_type = prop(mask->second, "type", 0);
			const bool sprite_stencil = p_doc->is_v2 ? mask_type == 2 : mask_type == 3;
			if (bool(prop(mask->second, "inverted", false))) {
				_warn_once("mask_inverted", "Inverted masks are imported as normal (non-inverted) masks.");
			}
			if (sprite_stencil && Object::cast_to<Sprite2D>(primary)) {
				Object::cast_to<CanvasItem>(primary)->set_clip_children_mode(CanvasItem::CLIP_CHILDREN_ONLY);
			} else if (!primary && content.has_size) {
				// The node itself becomes the clip shape.
				Polygon2D *shape = memnew(Polygon2D);
				const Rect2 r = content.rect();
				Vector<Vector2> poly;
				if (mask_type == 1) {
					const int segments = CLAMP(int(prop(mask->second, "segments", 64)), 8, 256);
					for (int i = 0; i < segments; i++) {
						const double a = Math::TAU * i / segments;
						poly.push_back(r.get_center() + Vector2(Math::cos(a) * r.size.x * 0.5, Math::sin(a) * r.size.y * 0.5));
					}
				} else {
					poly.push_back(r.position);
					poly.push_back(Vector2(r.position.x + r.size.x, r.position.y));
					poly.push_back(r.position + r.size);
					poly.push_back(Vector2(r.position.x, r.position.y + r.size.y));
					if (mask_type == 2 && !p_doc->is_v2) {
						_warn_once("mask_graphics", "Graphics-stencil masks are imported as rectangle masks.");
					}
				}
				shape->set_polygon(poly);
				shape->set_clip_children_mode(CanvasItem::CLIP_CHILDREN_ONLY);
				primary = shape;
			} else {
				_warn_once("mask_other", "Some masks could not be converted (the masked node is also a physics body, camera or stencil without a sprite).");
			}
		}
		if (!primary) {
			primary = memnew(Node2D);
		}
	} else {
		const Pair<Doc *, Dictionary> *body = find({ "cc.RigidBody" });
		LocalVector<const Pair<Doc *, Dictionary> *> colliders;
		for (const Pair<Doc *, Dictionary> &c : comps) {
			if (_is_collider_3d(type_of(c.second))) {
				colliders.push_back(&c);
			}
		}
		if (options.import_physics && (body || !colliders.is_empty())) {
			bool all_triggers = true;
			for (const Pair<Doc *, Dictionary> *c : colliders) {
				all_triggers = all_triggers && bool(prop(c->second, "isTrigger", false));
			}
			primary = _make_body_3d(body ? body->second : Dictionary(), body != nullptr, all_triggers);
			_set_collision_bits(primary, n, body ? body->second : Dictionary(), p_doc->is_v2);
			for (const Pair<Doc *, Dictionary> *c : colliders) {
				// .pmtl physics material: Blazium has one per body.
				const String pmtl = db->get_path(Dictionary(prop(c->second, "material", Dictionary())).get("__uuid__", String()));
				if (pmtl.get_extension().to_lower() != "pmtl") {
					continue;
				}
				const Variant parsed = JSON::parse_string(FileAccess::get_file_as_string(pmtl));
				const Dictionary data = parsed.get_type() == Variant::DICTIONARY ? Dictionary(parsed) : Dictionary();
				Ref<PhysicsMaterial> pm;
				pm.instantiate();
				pm->set_friction(CLAMP(double(prop(data, "friction", 0.6)), 0.0, 1.0));
				pm->set_bounce(CLAMP(double(prop(data, "restitution", 0.0)), 0.0, 1.0));
				if (RigidBody3D *rb = Object::cast_to<RigidBody3D>(primary)) {
					rb->set_physics_material_override(pm);
				} else if (StaticBody3D *sb = Object::cast_to<StaticBody3D>(primary)) {
					sb->set_physics_material_override(pm);
				}
				break;
			}
			const bool is_area = Object::cast_to<Area3D>(primary) != nullptr;
			Area3D *trigger_area = nullptr;
			for (const Pair<Doc *, Dictionary> *c : colliders) {
				Node *shape = _make_shape_3d(c->first, type_of(c->second), c->second);
				if (!is_area && bool(prop(c->second, "isTrigger", false))) {
					if (!trigger_area) {
						trigger_area = memnew(Area3D);
						trigger_area->set_name("Trigger");
						_set_collision_bits(trigger_area, n, body ? body->second : Dictionary(), p_doc->is_v2);
						shapes.push_back(trigger_area);
					}
					trigger_area->add_child(shape, true);
				} else {
					shapes.push_back(shape);
				}
			}
		}

		auto claim = [&](Node *p_feature) {
			if (!p_feature) {
				return;
			}
			if (!primary) {
				primary = p_feature;
			} else {
				extras.push_back(p_feature);
			}
		};
		if (options.import_cameras) {
			if (const Pair<Doc *, Dictionary> *cam = find({ "cc.Camera" })) {
				Node *c = _make_camera(cam->second, false);
				if (bool(prop(cam->second, "enabled", true)) && !c->has_meta("cc_target_texture")) {
					PendingCamera pc;
					pc.camera = c;
					pc.priority = prop(cam->second, "priority", 0.0);
					pending_cameras.push_back(pc);
				}
				claim(c);
			}
		}
		const Pair<Doc *, Dictionary> *claim_light = nullptr;
		if (options.import_lights) {
			if (const Pair<Doc *, Dictionary> *light = find({ "cc.DirectionalLight", "cc.SphereLight", "cc.PointLight", "cc.SpotLight" })) {
				claim_light = light;
			}
		}
		// A disabled renderer is kept, hidden, beside the node rather than as
		// the node itself, so the node's children stay visible.
		auto claim_renderer = [&](Node *p_feature, const Dictionary &p_comp) {
			if (p_feature && !bool(prop(p_comp, "enabled", true))) {
				_set_visible(p_feature, false);
				if (!primary) {
					primary = memnew(Node3D);
				}
				extras.push_back(p_feature);
				return;
			}
			claim(p_feature);
		};
		if (claim_light) {
			claim_renderer(_make_light(type_of(claim_light->second), claim_light->second), claim_light->second);
		}
		if (const Pair<Doc *, Dictionary> *ps = find({ "cc.ParticleSystem" })) {
			claim_renderer(_make_particles_3d(ps->first, ps->second), ps->second);
		}
		if (const Pair<Doc *, Dictionary> *mesh = find({ "cc.MeshRenderer", "cc.SkinnedMeshRenderer" })) {
			Node *mi = _make_mesh(mesh->first, mesh->second, n.get("_name", String()));
			claim_renderer(mi, mesh->second);
			if (type_of(mesh->second) == "cc.SkinnedMeshRenderer") {
				PendingSkin ps;
				ps.doc = mesh->first;
				ps.node = mi;
				ps.component = mesh->second;
				pending_skinned_meshes.push_back(ps);
			}
		}
		if (!primary) {
			primary = memnew(Node3D);
		}
	}

	if (options.import_audio) {
		if (const Pair<Doc *, Dictionary> *audio = find({ "cc.AudioSource" })) {
			extras.push_back(_make_audio(audio->first, audio->second));
		}
	}

	// --- Node-level properties ---
	String name = String(n.get("_name", String())).validate_node_name();
	primary->set_name(name.is_empty() ? String("Node") : name);
	if (ui) {
		baked_rect = _apply_ui_layout(Object::cast_to<Control>(primary), n, is_canvas, content, p_parent, widget ? widget->second : Dictionary());
		if (find({ "cc.SafeArea" })) {
			Object::cast_to<Control>(primary)->set_anchors_and_offsets_preset(Control::PRESET_FULL_RECT);
		}
	} else if (is_2d) {
		_apply_transform_2d(primary, n, is_canvas, content, p_parent);
	} else {
		_apply_transform_3d(primary, n);
	}
	if (const Pair<Doc *, Dictionary> *sorting = find({ "cc.Sorting2D", "cc.Sorting" })) {
		if (CanvasItem *ci = Object::cast_to<CanvasItem>(primary)) {
			ci->set_z_index(CLAMP(int(prop(sorting->second, "sortingOrder", 0)), -4096, 4096));
		}
	}
	if (opacity < 0.999) {
		if (CanvasItem *ci = Object::cast_to<CanvasItem>(primary)) {
			Color m = ci->get_modulate();
			m.a *= opacity;
			ci->set_modulate(m);
		}
	}
	if (options.hide_inactive_nodes && !bool(n.get("_active", true))) {
		_set_visible(primary, false);
		primary->set_process_mode(Node::PROCESS_MODE_DISABLED);
	}
	if (is_canvas && content.has_size) {
		primary->set_meta("cocos_design_resolution", content.size);
	}

	// --- Children ---
	// Helper nodes (Sprite, Label, Button...) must not take the name of a Cocos
	// child, or that child would be renamed and animation paths would break.
	HashSet<String> child_names;
	{
		Array kids = n.get("_children", Array());
		for (int i = 0; i < kids.size(); i++) {
			const Dictionary kid = _obj(p_doc, kids[i]);
			child_names.insert(String(kid.get("_name", String())).validate_node_name());
		}
	}
	for (Node *e : extras) {
		String en = e->get_name();
		while (child_names.has(en)) {
			en += "_";
		}
		e->set_name(en);
		if (ui) {
			if (Control *ec = Object::cast_to<Control>(e)) {
				ec->set_anchors_and_offsets_preset(Control::PRESET_FULL_RECT);
			}
		}
		primary->add_child(e, true);
	}
	for (Node *s : shapes) {
		primary->add_child(s, true);
	}
	p_doc->node_of[p_id] = primary;

	NodeInfo info;
	if (is_2d) {
		Vector2 pos, scale;
		double angle = 0.0;
		_read_local_2d(n, pos, angle, scale);
		info.rest_position = Vector3(pos.x, -pos.y, 0);
		info.rest_euler = Vector3(0, 0, angle);
		info.rest_scale = Vector3(scale.x, scale.y, 1);
	} else if (Node3D *n3 = Object::cast_to<Node3D>(primary)) {
		info.rest_position = n3->get_position();
		const Vector3 e = n3->get_basis().orthonormalized().get_euler(EulerOrder::YZX);
		info.rest_euler = n.has("_euler") ? to_vec3(n["_euler"]) : Vector3(Math::rad_to_deg(e.x), Math::rad_to_deg(e.y), Math::rad_to_deg(e.z));
		info.rest_scale = n3->get_scale();
	}
	info.is_2d = is_2d;
	info.anchor = content.anchor;
	info.size = content.size;
	info.control = ui;
	info.baked_rect = baked_rect;
	if (ui) {
		const Vector2 pivot(content.anchor.x * content.size.x, (1.0 - content.anchor.y) * content.size.y);
		info.position_offset = p_parent.anchor_point() - pivot;
		if (Object::cast_to<TextureRect>(primary) || Object::cast_to<NinePatchRect>(primary)) {
			info.visual = primary;
		}
		if (Object::cast_to<Label>(primary)) {
			info.label = primary;
		}
	} else {
		info.position_offset = p_parent.anchor_point();
	}
	if (Object::cast_to<Sprite2D>(primary)) {
		info.visual = primary;
	}
	for (Node *e : extras) {
		if (!info.visual && String(e->get_name()).begins_with("Sprite")) {
			info.visual = e;
		}
		if (!info.label && Object::cast_to<Label>(e)) {
			info.label = e;
		}
		if (Object::cast_to<Control>(e)) {
			info.controls.push_back(e);
		}
	}
	node_info[primary] = info;
	if (options.import_physics && (Object::cast_to<PhysicsBody2D>(primary) || Object::cast_to<PhysicsBody3D>(primary))) {
		for (const Pair<Doc *, Dictionary> &c : comps) {
			const String t = type_of(c.second);
			if (_joint_type(t).ends_with("Joint2D") || t.ends_with("Constraint")) {
				PendingJoint pj;
				pj.doc = c.first;
				pj.body = primary;
				pj.component = c.second;
				pj.is_2d = is_2d;
				pending_joints.push_back(pj);
			}
		}
	}
	if (const Pair<Doc *, Dictionary> *skel = find({ "cc.SkeletalAnimation" })) {
		PendingSkin ps;
		ps.doc = skel->first;
		ps.node = primary;
		ps.component = skel->second;
		pending_skeletal_animations.push_back(ps);
	}
	if (options.import_animations) {
		if (const Pair<Doc *, Dictionary> *anim = find({ "cc.Animation" })) {
			PendingAnimation pa;
			pa.node = primary;
			pa.component = anim->second;
			pending_animations.push_back(pa);
		}
	}

	Parent child_ctx;
	child_ctx.kind = ui ? Parent::CONTROL : (is_2d ? Parent::NODE2D : Parent::SPATIAL);
	child_ctx.content = content;

	Array children = n.get("_children", Array());
	for (int i = 0; i < children.size(); i++) {
		Node *child = _build_node(p_doc, _ref_id(children[i]), child_ctx, p_depth + 1);
		if (child) {
			primary->add_child(child, true);
		}
	}
	if (mounted) {
		for (const PrefabPatch &p : *mounted) {
			if (p.kind != PrefabPatch::MOUNT_CHILDREN) {
				continue;
			}
			for (int id : p.src_ids) {
				Node *child = _build_node(p.src_doc, id, child_ctx, p_depth + 1);
				if (child) {
					primary->add_child(child, true);
				}
			}
		}
	}
	_bake_body_scale(primary);
	if (layout_container) {
		const Dictionary &lc = layout->second;
		const int lt = prop(lc, "layoutType", prop(lc, "type", 0));
		const int resize = prop(lc, "resizeMode", 0); // NONE, CONTAINER, CHILDREN
		LocalVector<Control *> items;
		for (int i = 0; i < primary->get_child_count(false); i++) {
			if (Control *cc = Object::cast_to<Control>(primary->get_child(i, false))) {
				items.push_back(cc);
			}
		}
		Vector2 cell = to_vec2(prop(lc, "cellSize"), Vector2());
		for (Control *item : items) {
			const NodeInfo *ii = node_info.getptr(item);
			const Vector2 sz = ii ? ii->size : Vector2();
			if (cell == Vector2()) {
				cell = sz;
			}
			item->set_custom_minimum_size(sz);
			const bool stretch_main = resize == 2;
			if (lt == 1) {
				item->set_h_size_flags(stretch_main ? Control::SIZE_EXPAND_FILL : Control::SIZE_SHRINK_BEGIN);
				item->set_v_size_flags(Control::SIZE_SHRINK_CENTER);
			} else if (lt == 2) {
				item->set_v_size_flags(stretch_main ? Control::SIZE_EXPAND_FILL : Control::SIZE_SHRINK_BEGIN);
				item->set_h_size_flags(Control::SIZE_SHRINK_CENTER);
			} else {
				item->set_h_size_flags(Control::SIZE_SHRINK_CENTER);
				item->set_v_size_flags(Control::SIZE_SHRINK_CENTER);
			}
		}
		if (lt == 3) {
			GridContainer *grid = Object::cast_to<GridContainer>(layout_container);
			const int constraint = prop(lc, "constraint", 0); // NONE, FIXED_ROW, FIXED_COL
			const int num = CLAMP(int(prop(lc, "constraintNum", 2)), 1, MAX_COLUMNS);
			int columns;
			if (constraint == 2) {
				columns = num;
			} else if (constraint == 1) {
				columns = MAX(1, int(Math::ceil(double(items.size()) / num)));
			} else {
				const double sx = prop(lc, "spacingX", 0.0);
				const double avail = content.size.x - double(prop(lc, "paddingLeft", 0.0)) - double(prop(lc, "paddingRight", 0.0));
				columns = int(CLAMP(Math::floor((avail + sx) / MAX(cell.x + sx, 1.0)), 1.0, double(MAX_COLUMNS)));
			}
			grid->set_columns(columns);
			if (int(prop(lc, "startAxis", 0)) == 1) {
				_warn_once("grid_vertical", "Grid layouts filling column-first are imported filling row-first.");
			}
		} else {
			// Containers have no padding: emulate the main-axis padding with spacers.
			const int sep = prop(lc, lt == 1 ? "spacingX" : "spacingY", 0);
			const double pad_start = prop(lc, lt == 1 ? "paddingLeft" : "paddingTop", 0.0);
			const double pad_end = prop(lc, lt == 1 ? "paddingRight" : "paddingBottom", 0.0);
			auto spacer = [&](const char *p_name, double p_pad) -> Control * {
				Control *sp = memnew(Control);
				sp->set_name(p_name);
				sp->set_mouse_filter(Control::MOUSE_FILTER_IGNORE);
				const double len = MAX(0.0, p_pad - sep);
				sp->set_custom_minimum_size(lt == 1 ? Vector2(len, 0) : Vector2(0, len));
				return sp;
			};
			if (pad_start > 0.0) {
				Control *sp = spacer("_PaddingStart", pad_start);
				primary->add_child(sp, true);
				primary->move_child(sp, 0);
			}
			if (pad_end > 0.0) {
				primary->add_child(spacer("_PaddingEnd", pad_end), true);
			}
		}
		LocalVector<Control *> spacers;
		for (int i = 0; i < primary->get_child_count(false); i++) {
			Control *cc = Object::cast_to<Control>(primary->get_child(i, false));
			if (cc && String(cc->get_name()).begins_with("_Padding")) {
				spacers.push_back(cc);
			}
		}
		if (!_container_matches_baked(layout_container, lc, content, items, spacers)) {
			// Keep Cocos' exact positions; the layout stays as metadata.
			for (Control *sp : spacers) {
				primary->remove_child(sp);
				memdelete(sp);
			}
			for (Control *item : items) {
				item->set_custom_minimum_size(Vector2());
				item->set_h_size_flags(Control::SIZE_FILL);
				item->set_v_size_flags(Control::SIZE_FILL);
			}
			Control *plain = memnew(Control);
			plain->set_mouse_filter(layout_container->get_mouse_filter());
			for (int side = 0; side < 4; side++) {
				plain->set_anchor(Side(side), layout_container->get_anchor(Side(side)), false, true);
				plain->set_offset(Side(side), layout_container->get_offset(Side(side)));
			}
			plain->set_pivot_offset(layout_container->get_pivot_offset());
			plain->set_rotation(layout_container->get_rotation());
			plain->set_scale(layout_container->get_scale());
			plain->set_h_grow_direction(layout_container->get_h_grow_direction());
			plain->set_v_grow_direction(layout_container->get_v_grow_direction());
			plain->set_visible(layout_container->is_visible());
			plain->set_modulate(layout_container->get_modulate());
			plain->set_process_mode(layout_container->get_process_mode());
			plain->set_clip_contents(layout_container->is_clipping_contents());
			_replace_node(layout_container, plain);
			primary = plain;
			layout_container = nullptr;
		}
	}

	// cc.PrefabLink is left on empty placeholder nodes by Creator's 2.x -> 3.x
	// project upgrade; the linked prefab is what should appear there.
	for (const Pair<Doc *, Dictionary> &c : comps) {
		if (type_of(c.second) != "cc.PrefabLink") {
			continue;
		}
		if (!children.is_empty()) {
			continue; // The linked content is already inlined under the node.
		}
		const String link_uuid = Dictionary(prop(c.second, "prefab", Dictionary())).get("__uuid__", String());
		const String link_path = link_uuid.is_empty() ? String() : db->get_path(link_uuid);
		if (link_path.is_empty()) {
			_warn_once("missing:" + link_uuid, vformat("Linked prefab %s is not in the assets folder.", link_uuid));
			continue;
		}
		if (_is_model_file(link_path)) {
			// A model's auto-generated prefab: use Blazium's import of the model.
			if (Node *model = _instance_model_scene(link_path, LocalVector<PrefabPatch>(), String(), p_depth)) {
				primary->add_child(model, true);
			}
			continue;
		}
		Doc *ldoc = _load_doc(link_path);
		if (!ldoc || ldoc->objects.is_empty()) {
			continue;
		}
		_index_file_ids(ldoc);
		if (!_enter_prefab(link_path)) {
			continue;
		}
		Node *linked = _build_node(ldoc, _ref_id(Dictionary(ldoc->objects[0]).get("data", Variant())), child_ctx, p_depth + 1);
		prefab_stack.remove_at(prefab_stack.size() - 1);
		if (linked) {
			linked->set_meta("cocos_prefab", db->resource_path(link_path));
			primary->add_child(linked, true);
		}
	}

	if (hide_edit_box_labels) {
		// Cocos' EditBox draws through these helper children; LineEdit draws itself.
		for (int i = 0; i < primary->get_child_count(false); i++) {
			Node *child = primary->get_child(i, false);
			const String cn = child->get_name();
			if (cn == "TEXT_LABEL" || cn == "PLACEHOLDER_LABEL") {
				_set_visible(child, false);
			}
		}
	}

	// --- Everything without a direct equivalent becomes metadata ---
	if (options.keep_unmapped_components) {
		for (const Pair<Doc *, Dictionary> &c : comps) {
			const String t = type_of(c.second);
			const bool ui_mapped = ui && options.import_ui_controls && _is_any(t, { "cc.Widget", "cc.Button", "cc.Toggle", "cc.Slider", "cc.ProgressBar", "cc.EditBox", "cc.ScrollView", "cc.ToggleContainer", "cc.BlockInputEvents", "cc.SafeArea", "cc.ScrollBar" });
			const bool layout_mapped = t == "cc.Layout" && layout_container;
			const bool mapped = _is_fully_mapped(t) || ui_mapped || layout_mapped || t == "cc.Sorting2D" || (t == "cc.AudioSource" && options.import_audio) || (t == "cc.Animation" && options.import_animations);
			if (!mapped) {
				_queue_meta(primary, c.first, "cocos_components", c.second);
			}
			if (options.attach_scripts && !t.begins_with("cc.") && CocosUUID::is_compressed(t)) {
				const String ts = db->get_path(CocosUUID::decompress(t));
				const String gd = db->resource_path(ts);
				if (ts.get_extension() == "ts" && FileAccess::exists(gd)) {
					PendingScript psc;
					psc.doc = c.first;
					psc.node = primary;
					psc.component = c.second;
					psc.gd_path = gd;
					pending_scripts.push_back(psc);
				}
			}
		}
	}
	return primary;
}

void CocosSceneBuilder::_setup_world_environment(Doc *p_doc, const Dictionary &p_scene) {
	const Dictionary globals = _obj(p_doc, p_scene.get("_globals", Variant()));
	if (globals.is_empty()) {
		return;
	}
	Ref<Environment> env;
	env.instantiate();
	bool used = false;

	const Dictionary ambient = _obj(p_doc, globals.get("ambient", Variant()));
	if (!ambient.is_empty()) {
		Variant sky = prop(ambient, "skyColorHDR", prop(ambient, "skyColorLDR", prop(ambient, "skyColor")));
		if (sky.get_type() == Variant::DICTIONARY) {
			env->set_ambient_source(Environment::AMBIENT_SOURCE_COLOR);
			Color c = to_color(sky);
			c.a = 1.0;
			env->set_ambient_light_color(c);
			const double illum = prop(ambient, "skyIllumHDR", prop(ambient, "skyIllum", 20000.0));
			env->set_ambient_light_energy(CLAMP(illum / 20000.0, 0.0, 16.0));
			used = true;
		}
	}
	const Dictionary fog = _obj(p_doc, globals.get("fog", Variant()));
	if (!fog.is_empty() && bool(prop(fog, "enabled", false))) {
		env->set_fog_enabled(true);
		env->set_fog_light_color(to_color(prop(fog, "fogColor"), Color(0.8, 0.8, 0.8)));
		env->set_fog_density(prop(fog, "fogDensity", 0.3));
		used = true;
	}
	if (!used) {
		return;
	}
	WorldEnvironment *we = memnew(WorldEnvironment);
	we->set_name("WorldEnvironment");
	we->set_environment(env);
	root->add_child(we, true);
	root->move_child(we, 0);
}

// ---------------------------------------------------------------------------
// Metadata
// ---------------------------------------------------------------------------

void CocosSceneBuilder::_queue_meta(Node *p_node, Doc *p_doc, const String &p_key, const Variant &p_raw) {
	PendingMeta m;
	m.node = p_node;
	m.doc = p_doc;
	m.key = p_key;
	m.raw = p_raw;
	pending_meta.push_back(m);
}

Variant CocosSceneBuilder::_to_variant(Doc *p_doc, const Variant &p_value, int p_depth) {
	if (p_depth == 0) {
		value_count = 0;
	}
	// Objects that all refer to each other would be written over and over.
	if (p_depth > 8 || ++value_count > MAX_VALUES) {
		return Variant();
	}
	if (p_value.get_type() == Variant::ARRAY) {
		Array in = p_value;
		Array out;
		for (int i = 0; i < in.size(); i++) {
			out.push_back(_to_variant(p_doc, in[i], p_depth + 1));
		}
		return out;
	}
	if (p_value.get_type() != Variant::DICTIONARY) {
		return p_value;
	}
	Dictionary d = p_value;

	if (d.has("__external__")) {
		Doc *doc = p_doc;
		const Variant ref = _external(doc, p_value);
		return _to_variant(doc, ref, p_depth);
	}
	if (d.has("__id__")) {
		const int id = d["__id__"];
		if (id < 0 || id >= p_doc->objects.size()) {
			return Variant();
		}
		const Dictionary obj = p_doc->objects[id];
		const String t = type_of(obj);
		auto path_to = [&](int p_node_id) -> Variant {
			Node *const *target = p_doc->node_of.getptr(p_node_id);
			return target ? Variant(root->get_path_to(*target)) : Variant();
		};
		if (t == "cc.Node" || t == "cc.Scene") {
			return path_to(id);
		}
		if (obj.has("node")) { // A component reference.
			Dictionary ref;
			ref["node"] = path_to(_ref_id(obj["node"]));
			ref["component"] = t;
			return ref;
		}
		return _to_variant(p_doc, obj, p_depth + 1);
	}
	if (d.has("__uuid__")) {
		const String uuid = d["__uuid__"];
		const String path = db->get_path(uuid);
		return path.is_empty() ? "cocos-uuid:" + uuid : db->resource_path(path);
	}

	const String t = type_of(d);
	if (t == "cc.Vec2" || t == "cc.Size") {
		return to_vec2(d);
	}
	if (t == "cc.Vec3") {
		return to_vec3(d);
	}
	if (t == "cc.Vec4") {
		return Vector4(d.get("x", 0.0), d.get("y", 0.0), d.get("z", 0.0), d.get("w", 0.0));
	}
	if (t == "cc.Color") {
		return to_color(d);
	}
	if (t == "cc.Quat") {
		return to_quat(d);
	}
	if (t == "cc.Rect") {
		return Rect2(d.get("x", 0.0), d.get("y", 0.0), d.get("width", 0.0), d.get("height", 0.0));
	}
	if (t == "TypedArray") {
		return d.get("array", Array());
	}

	Dictionary out;
	for (const Variant *k = d.next(); k; k = d.next(k)) {
		const String key = *k;
		if (key == "_objFlags" || key == "__editorExtras__" || key == "__prefab") {
			continue;
		}
		out[key == "__type__" ? String("type") : key] = _to_variant(p_doc, d[*k], p_depth + 1);
	}
	// cc.ClickEvent / cc.EventHandler name the target script by compressed
	// UUID; add the script it points at.
	const String component_id = d.get("_componentId", String());
	if (CocosUUID::is_compressed(component_id)) {
		const String script = db->get_path(CocosUUID::decompress(component_id));
		if (!script.is_empty()) {
			out["component_script"] = db->resource_path(script);
			if (String(out.get("component", String())).is_empty()) {
				out["component"] = script.get_file().get_basename();
			}
		}
	}
	return out;
}

Dictionary CocosSceneBuilder::_component_to_dict(Doc *p_doc, const Dictionary &p_comp) {
	Dictionary out;
	const String t = type_of(p_comp);
	out["type"] = t;
	if (!t.begins_with("cc.") && CocosUUID::is_compressed(t)) {
		// User script: __type__ is the script's compressed UUID.
		const String uuid = CocosUUID::decompress(t);
		const String path = db->get_path(uuid);
		out["script_uuid"] = uuid;
		if (!path.is_empty()) {
			out["script"] = db->resource_path(path);
			out["type"] = path.get_file().get_basename();
		} else {
			// e.g. a component from an editor extension outside assets/.
			out["type"] = "unresolved_script";
		}
	}
	out["enabled"] = bool(prop(p_comp, "enabled", true));

	Dictionary props;
	for (const Variant *k = p_comp.next(); k; k = p_comp.next(k)) {
		const String key = *k;
		if (key.begins_with("__") || _is_any(key, { "node", "_objFlags", "_name", "_id", "_enabled" })) {
			continue;
		}
		props[key] = _to_variant(p_doc, p_comp[*k], 0);
	}
	out["properties"] = props;
	return out;
}

void CocosSceneBuilder::_flush_meta() {
	for (const PendingMeta &m : pending_meta) {
		if (m.key == "cocos_components") {
			Array arr = m.node->has_meta(m.key) ? Array(m.node->get_meta(m.key)) : Array();
			arr.push_back(_component_to_dict(m.doc, m.raw));
			m.node->set_meta(m.key, arr);
		} else {
			const Variant v = _to_variant(m.doc, m.raw, 0);
			if (!(v.get_type() == Variant::ARRAY && Array(v).is_empty())) {
				m.node->set_meta(m.key, v);
			}
		}
	}
	pending_meta.clear();
}

// ---------------------------------------------------------------------------
// Entry point
// ---------------------------------------------------------------------------

Node *CocosSceneBuilder::build(const String &p_path, Error *r_error) {
	*r_error = OK;
	ERR_FAIL_COND_V(db.is_null(), nullptr);

	Doc *doc = _load_doc(p_path);
	if (!doc || doc->objects.is_empty()) {
		*r_error = ERR_PARSE_ERROR;
		return nullptr;
	}
	_index_file_ids(doc);

	const Dictionary first = doc->objects[0];
	const String first_type = type_of(first);

	if (first_type == "cc.Prefab") {
		root = _build_node(doc, _ref_id(first.get("data", Variant())), Parent(), 0);
	} else {
		int scene_id = -1;
		if (first_type == "cc.SceneAsset") {
			scene_id = _ref_id(first.get("scene", Variant()));
		}
		if (scene_id < 0) {
			for (int i = 0; i < doc->objects.size(); i++) {
				if (type_of(doc->objects[i]) == "cc.Scene") {
					scene_id = i;
					break;
				}
			}
		}
		if (scene_id < 0) {
			_warn("No cc.Scene or cc.Prefab found in '" + p_path + "'.");
			*r_error = ERR_PARSE_ERROR;
			return nullptr;
		}
		const Dictionary scene = doc->objects[scene_id];

		LocalVector<Node *> top;
		bool any_3d = false;
		bool any_control = false;
		Array children = scene.get("_children", Array());
		for (int i = 0; i < children.size(); i++) {
			Node *c = _build_node(doc, _ref_id(children[i]), Parent(), 1);
			if (c) {
				top.push_back(c);
				any_3d = any_3d || Object::cast_to<Node3D>(c) != nullptr;
				any_control = any_control || Object::cast_to<Control>(c) != nullptr;
			}
		}
		// A Control under a Node2D has no rect to anchor to, so a scene with a
		// UI canvas gets a plain Node root (Controls then anchor to the viewport).
		if (any_3d) {
			root = memnew(Node3D);
		} else if (any_control) {
			root = memnew(Node);
		} else {
			root = memnew(Node2D);
		}
		doc->node_of[scene_id] = root;
		String name = String(scene.get("_name", String())).validate_node_name();
		root->set_name(name.is_empty() ? p_path.get_file().get_basename().validate_node_name() : name);
		for (Node *c : top) {
			root->add_child(c, true);
		}
		if (doc->is_v2) {
			// 2.x draws nodes outside of the Canvas, too, from the bottom left
			// corner of the screen; the Canvas starts at the top left here.
			double height = 0.0;
			for (Node *c : top) {
				height = MAX(height, Vector2(c->get_meta("cocos_design_resolution", Vector2())).y);
			}
			for (Node *c : top) {
				Node2D *n2 = Object::cast_to<Node2D>(c);
				if (n2 && height > 0.0 && !c->has_meta("cocos_design_resolution")) {
					n2->set_position(n2->get_position() + Vector2(0, height));
					_warn_once("outside_canvas", "Nodes outside of the Canvas are moved down by its height, because the origin is at the top left; add it to positions that scripts give them.");
				}
			}
		}
		if (any_3d) {
			_setup_world_environment(doc, scene);
		}
	}

	if (!root) {
		*r_error = ERR_PARSE_ERROR;
		return nullptr;
	}
	_apply_target_overrides();
	_build_ui_links();
	_build_skinned_models();
	_build_animations();
	_build_joints();
	_attach_scripts();
	_route_animation_events();
	_pick_current_camera();
	if (_uses_render_textures(root) && ResourceLoader::exists(CocosScript::render_texture_binder_path())) {
		// First child: binds before the other scripts' _ready runs.
		Node *binder = memnew(Node);
		binder->set_name("CocosRenderTextures");
		binder->set_script(ResourceLoader::load(CocosScript::render_texture_binder_path()));
		root->add_child(binder);
		root->move_child(binder, 0);
	}
	if (root->has_meta("cocos_edit_events") && ResourceLoader::exists(CocosScript::event_binder_path())) {
		Node *binder = memnew(Node);
		binder->set_name("CocosEditBoxEvents");
		binder->set_script(ResourceLoader::load(CocosScript::event_binder_path()));
		root->add_child(binder, true);
	}
	_set_owner_recursive(root, root);
	_flush_meta();
	root->set_meta("cocos_source", _source_name(p_path));
	if (!warnings.is_empty()) {
		root->set_meta("cocos_import_warnings", warnings);
	}
	return root;
}

// ---------------------------------------------------------------------------
// Animation
// ---------------------------------------------------------------------------

Ref<Texture2D> CocosSceneBuilder::sprite_frame_texture(const Variant &p_ref) {
	Rect2 region;
	Rect2 margin;
	Ref<Texture2D> tex = _load_sprite_frame(p_ref, &region, nullptr, nullptr, &margin);
	const String uuid = p_ref.get_type() == Variant::DICTIONARY ? String(Dictionary(p_ref).get("__uuid__", String())) : String();
	return _frame_texture(uuid, tex, region, Rect2());
}

// Resolves clip paths against the imported nodes under the animated node.
class CocosSceneAnimationResolver : public CocosAnimationResolver {
public:
	CocosSceneBuilder *builder = nullptr;
	Node *base = nullptr;

	virtual Target resolve(const String &p_cocos_path) override {
		Target t;
		Node *node = base;
		const String path = p_cocos_path.trim_prefix("/").trim_suffix("/");
		if (!path.is_empty()) {
			Vector<String> parts = path.split("/");
			String godot_path;
			for (const String &part : parts) {
				godot_path = godot_path.is_empty() ? part.validate_node_name() : godot_path.path_join(part.validate_node_name());
			}
			node = base->get_node_or_null(NodePath(godot_path));
		}
		if (!node) {
			return t;
		}
		const CocosSceneBuilder::NodeInfo *info = builder->node_info.getptr(node);
		t.found = true;
		t.node = base->get_path_to(node);
		if (info) {
			t.is_2d = info->is_2d;
			t.anchor = info->anchor;
			t.control = info->control;
			t.position_offset = info->position_offset;
			t.size = info->size;
			t.position = info->baked_rect.position;
			t.rest_position = info->rest_position;
			t.rest_euler = info->rest_euler;
			t.rest_scale = info->rest_scale;
			if (info->visual) {
				t.visual = base->get_path_to(info->visual);
			}
			if (info->label) {
				t.label = base->get_path_to(info->label);
			}
			for (Node *c : info->controls) {
				t.controls.push_back(base->get_path_to(c));
			}
		} else {
			t.is_2d = Object::cast_to<Node3D>(node) == nullptr;
		}
		return t;
	}

	virtual Ref<Texture2D> load_sprite_frame(const Variant &p_ref) override {
		return builder->sprite_frame_texture(p_ref);
	}
};

static String _animation_name(const String &p_name) {
	String n = p_name;
	for (const char *bad : { "/", ":", ",", "[", "]" }) {
		n = n.replace(bad, "_");
	}
	return n.is_empty() ? String("clip") : n;
}

void CocosSceneBuilder::_build_animations() {
	for (const PendingAnimation &pa : pending_animations) {
		Array clips = prop(pa.component, "clips", Array());
		const String default_uuid = Dictionary(prop(pa.component, "defaultClip", Dictionary())).get("__uuid__", String());

		Ref<AnimationLibrary> lib;
		lib.instantiate();
		String autoplay;

		CocosSceneAnimationResolver resolver;
		resolver.builder = this;
		resolver.base = pa.node;

		for (int i = 0; i < clips.size(); i++) {
			const String uuid = clips[i].get_type() == Variant::DICTIONARY ? String(Dictionary(clips[i]).get("__uuid__", String())) : String();
			if (uuid.is_empty()) {
				continue;
			}
			const String path = db->get_path(uuid);
			if (path.is_empty()) {
				_warn_once("missing:" + uuid, vformat("Animation clip %s is not in the assets folder.", uuid));
				continue;
			}
			if (path.get_extension().to_lower() != "anim") {
				_warn_once("modelclip:" + path, "Animation clips stored in models ('" + path + "') are not converted; use the animations of Blazium's import of the model.");
				continue;
			}
			const Array objects = CocosAnimation::load_clip_json(path);
			if (objects.is_empty()) {
				_warn_once("badclip:" + path, "'" + path + "' is not a Cocos animation clip.");
				continue;
			}
			PackedStringArray clip_warnings;
			Ref<Animation> anim = CocosAnimation::convert(objects, &resolver, clip_warnings);
			for (const String &w : clip_warnings) {
				_warn_once("clip:" + path + w, path.get_file() + ": " + w);
			}
			if (anim.is_null()) {
				continue;
			}
			String name = _animation_name(anim->get_name().is_empty() ? path.get_file().get_basename() : anim->get_name());
			while (lib->has_animation(name)) {
				name += "_";
			}
			lib->add_animation(name, anim);
			event_animations.push_back(Pair<Node *, Ref<Animation>>(pa.node, anim));
			if (uuid == default_uuid) {
				autoplay = name;
			}
		}
		if (lib->get_animation_list_size() == 0) {
			continue;
		}
		AnimationPlayer *player = memnew(AnimationPlayer);
		player->set_name("AnimationPlayer");
		player->add_animation_library(StringName(), lib);
		if (!autoplay.is_empty() && bool(prop(pa.component, "playOnLoad", false))) {
			player->set_autoplay(autoplay);
		}
		pa.node->add_child(player, true);
	}
	pending_animations.clear();
}

// Cocos calls an event's function on every component of the animated node. Here
// those are the node's script and the children that hold the others.
void CocosSceneBuilder::_route_animation_events() {
	for (const Pair<Node *, Ref<Animation>> &ea : event_animations) {
		Ref<Animation> anim = ea.second;
		int track = -1;
		for (int t = 0; t < anim->get_track_count(); t++) {
			if (anim->track_get_type(t) == Animation::TYPE_METHOD) {
				track = t;
			}
		}
		if (track < 0) {
			continue;
		}
		LocalVector<Node *> hosts;
		hosts.push_back(ea.first);
		for (int i = 0; i < ea.first->get_child_count(false); i++) {
			if (ea.first->get_child(i, false)->has_meta("cocos_component_host")) {
				hosts.push_back(ea.first->get_child(i, false));
			}
		}
		LocalVector<Pair<double, Dictionary>> events;
		for (int k = 0; k < anim->track_get_key_count(track); k++) {
			events.push_back(Pair<double, Dictionary>(anim->track_get_key_time(track, k), anim->track_get_key_value(track, k)));
		}
		anim->remove_track(track);
		HashSet<String> called;
		for (Node *host : hosts) {
			const Ref<Script> script = host->get_script();
			if (script.is_null()) {
				continue;
			}
			int out = -1;
			for (const Pair<double, Dictionary> &ev : events) {
				const String name = ev.second.get("method", String());
				const StringName method = CocosScript::gd_member_name(name);
				if (!script->has_method(method)) {
					continue;
				}
				if (out < 0) {
					out = anim->add_track(Animation::TYPE_METHOD);
					anim->track_set_path(out, ea.first->get_path_to(host));
				}
				Dictionary key = ev.second.duplicate();
				key["method"] = method;
				anim->track_insert_key(out, ev.first, key);
				called.insert(name);
			}
		}
		for (const Pair<double, Dictionary> &ev : events) {
			const String name = ev.second.get("method", String());
			if (!called.has(name)) {
				_warn_once("event_function:" + name, "Animation event '" + name + "' has no function in the scripts of '" + String(ea.first->get_name()) + "'.");
			}
		}
	}
	event_animations.clear();
}

// ---------------------------------------------------------------------------
// Joints
// ---------------------------------------------------------------------------

static Transform2D _global_xform_2d(Node *p_node) {
	Transform2D g;
	for (Node *n = p_node; n; n = n->get_parent()) {
		if (Node2D *n2 = Object::cast_to<Node2D>(n)) {
			g = n2->get_transform() * g;
		}
	}
	return g;
}

Node *CocosSceneBuilder::_joint_target(Doc *p_doc, const Variant &p_target) const {
	// connectedBody points at the other body's RigidBody component.
	const Variant p_body_ref = _external(p_doc, p_target);
	const Dictionary comp = _obj(p_doc, p_body_ref);
	if (comp.is_empty()) {
		return nullptr;
	}
	Node *const *n = p_doc->node_of.getptr(_ref_id(comp.get("node", Variant())));
	return n ? *n : nullptr;
}

void CocosSceneBuilder::_build_joints() {
	for (const PendingJoint &pj : pending_joints) {
		const Dictionary &c = pj.component;
		const String type = _joint_type(type_of(c));
		if (!bool(prop(c, "enabled", true))) {
			continue;
		}
		Node *other = _joint_target(pj.doc, prop(c, "connectedBody"));
		const bool collide = prop(c, "collideConnected", prop(c, "enableCollision", false));

		if (pj.is_2d) {
			if (other && !Object::cast_to<PhysicsBody2D>(other)) {
				other = nullptr;
			}
			const Vector2 a_raw = to_vec2(prop(c, "anchor"));
			const Vector2 b_raw = to_vec2(prop(c, "connectedAnchor"));
			const Vector2 anchor_a(a_raw.x, -a_raw.y);
			const Vector2 anchor_b(b_raw.x, -b_raw.y);

			if (!other) {
				// Box2D attaches to the world; Blazium 2D joints need a second body.
				StaticBody2D *ground = memnew(StaticBody2D);
				ground->set_name(String(pj.body->get_name()) + "_JointAnchor");
				ground->set_position(_global_xform_2d(pj.body).xform(anchor_a));
				root->add_child(ground, true);
				other = ground;
			}
			const Vector2 b_global = _global_xform_2d(other).xform(Object::cast_to<StaticBody2D>(other) && String(other->get_name()).ends_with("_JointAnchor") ? Vector2() : anchor_b);
			const Vector2 b_local = _global_xform_2d(pj.body).affine_inverse().xform(b_global);

			Joint2D *joint = nullptr;
			if (type == "cc.HingeJoint2D" || type == "cc.FixedJoint2D" || type == "cc.WheelJoint2D" || type == "cc.WeldJoint2D") {
				PinJoint2D *pin = memnew(PinJoint2D);
				if (type == "cc.HingeJoint2D" && bool(prop(c, "enableLimit", false))) {
					// Y-down flips the sense of rotation, so the limits swap.
					pin->set_angular_limit_enabled(true);
					pin->set_angular_limit_lower(-Math::deg_to_rad(double(prop(c, "upperAngle", 0.0))));
					pin->set_angular_limit_upper(-Math::deg_to_rad(double(prop(c, "lowerAngle", 0.0))));
				} else if (type == "cc.FixedJoint2D" || type == "cc.WeldJoint2D") {
					pin->set_angular_limit_enabled(true);
					pin->set_angular_limit_lower(0.0);
					pin->set_angular_limit_upper(0.0);
				}
				if (bool(prop(c, "enableMotor", false))) {
					pin->set_motor_enabled(true);
					pin->set_motor_target_velocity(-Math::deg_to_rad(double(prop(c, "motorSpeed", 0.0))));
				}
				if (type == "cc.WheelJoint2D") {
					_warn_once("wheel_joint", "WheelJoint2D is imported as a PinJoint2D (motor kept, suspension spring dropped).");
				}
				pin->set_position(anchor_a);
				joint = pin;
			} else if (type == "cc.SpringJoint2D" || type == "cc.DistanceJoint2D") {
				DampedSpringJoint2D *spring = memnew(DampedSpringJoint2D);
				const Vector2 dir = b_local - anchor_a;
				const double current = MAX(dir.length(), 1.0);
				double rest = current;
				if (type == "cc.SpringJoint2D" && !bool(prop(c, "autoCalcDistance", false))) {
					rest = prop(c, "distance", current);
				} else if (type == "cc.DistanceJoint2D" && !bool(prop(c, "autoCalcDistance", true))) {
					rest = prop(c, "maxLength", current);
				}
				if (type_of(c) == "cc.DistanceJoint") {
					rest = prop(c, "distance", current); // 2.x
				} else if (type_of(c) == "cc.RopeJoint") {
					rest = prop(c, "maxLength", current);
				}
				spring->set_position(anchor_a);
				spring->set_rotation(Math::atan2(-dir.x, dir.y)); // Spring runs along local +Y.
				spring->set_length(current); // Where the other end is attached.
				spring->set_rest_length(rest);
				if (type == "cc.DistanceJoint2D") {
					spring->set_stiffness(64.0); // Stiffest spring: approximates a rope/rod.
					_warn_once("distance_joint", "DistanceJoint2D is approximated by a stiff DampedSpringJoint2D.");
				} else {
					spring->set_stiffness(CLAMP(double(prop(c, "frequency", 5.0)) * 4.0, 0.1, 64.0));
					spring->set_damping(CLAMP(double(prop(c, "dampingRatio", 0.7)), 0.01, 16.0));
					_warn_once("spring_joint", "SpringJoint2D frequency/damping are mapped approximately to DampedSpringJoint2D stiffness/damping; tune them if needed.");
				}
				joint = spring;
			} else if (type == "cc.SliderJoint2D") {
				GrooveJoint2D *groove = memnew(GrooveJoint2D);
				const double angle = Math::deg_to_rad(double(prop(c, "angle", 0.0)));
				const Vector2 axis(Math::cos(angle), -Math::sin(angle));
				double lower = -1000.0;
				double upper = 1000.0;
				if (bool(prop(c, "enableLimit", false))) {
					lower = prop(c, "lowerLimit", 0.0);
					upper = prop(c, "upperLimit", 0.0);
				}
				groove->set_position(anchor_a + axis * lower);
				groove->set_rotation(Math::atan2(-axis.x, axis.y));
				groove->set_length(MAX(upper - lower, 1.0));
				groove->set_initial_offset(-lower);
				joint = groove;
			} else {
				continue; // Mouse and relative joints: metadata only.
			}
			joint->set_name(type.trim_prefix("cc."));
			joint->set_exclude_nodes_from_collision(!collide);
			pj.body->add_child(joint, true);
			joint->set_node_a(joint->get_path_to(pj.body));
			joint->set_node_b(joint->get_path_to(other));
			continue;
		}

		// 3D
		if (other && !Object::cast_to<PhysicsBody3D>(other)) {
			other = nullptr;
		}
		Joint3D *joint = nullptr;
		const Vector3 pivot = to_vec3(prop(c, "pivotA"));
		if (type == "cc.HingeConstraint") {
			HingeJoint3D *hinge = memnew(HingeJoint3D);
			const Dictionary limit = _obj(pj.doc, prop(c, "limitData"));
			if (bool(prop(limit, "enabled", false))) {
				hinge->set_flag(HingeJoint3D::FLAG_USE_LIMIT, true);
				hinge->set_param(HingeJoint3D::PARAM_LIMIT_LOWER, Math::deg_to_rad(CLAMP(double(prop(limit, "lowerLimit", 0.0)), -180.0, 180.0)));
				hinge->set_param(HingeJoint3D::PARAM_LIMIT_UPPER, Math::deg_to_rad(CLAMP(double(prop(limit, "upperLimit", 0.0)), -180.0, 180.0)));
			}
			const Dictionary motor = _obj(pj.doc, prop(c, "motorData"));
			if (bool(prop(motor, "enabled", false))) {
				hinge->set_flag(HingeJoint3D::FLAG_ENABLE_MOTOR, true);
				hinge->set_param(HingeJoint3D::PARAM_MOTOR_TARGET_VELOCITY, Math::deg_to_rad(double(prop(motor, "motorVelocity", 0.0))));
				hinge->set_param(HingeJoint3D::PARAM_MOTOR_MAX_IMPULSE, MAX(0.0, double(prop(motor, "motorForceLimit", 0.0))) / 60.0); // Per physics step.
			}
			// The hinge turns around the joint's local Z axis.
			const Vector3 axis = to_vec3(prop(c, "axis", prop(c, "axisA")), Vector3(0, 1, 0)).normalized();
			if (axis.length_squared() > CMP_EPSILON) {
				hinge->set_quaternion(Quaternion(Vector3(0, 0, 1), axis));
			}
			joint = hinge;
		} else if (type == "cc.PointToPointConstraint") {
			joint = memnew(PinJoint3D);
		} else if (type == "cc.FixedConstraint" || type == "cc.ConfigurableConstraint") {
			// Generic6DOF locks every axis by default, which is a fixed joint.
			Generic6DOFJoint3D *dof = memnew(Generic6DOFJoint3D);
			joint = dof;
			if (type == "cc.ConfigurableConstraint") {
				// Motion: FREE = 0, LIMITED = 1, LOCKED = 2.
				const Vector3 x = to_vec3(prop(c, "axis"), Vector3(1, 0, 0)).normalized();
				Vector3 y = to_vec3(prop(c, "secondaryAxis"), Vector3(0, 1, 0));
				y = (y - x * x.dot(y)).normalized();
				if (x.is_normalized() && y.is_normalized()) {
					dof->set_basis(Basis(x, y, x.cross(y)));
				}
				const Dictionary linear = _obj(pj.doc, prop(c, "linearLimitSettings"));
				const Dictionary angular = _obj(pj.doc, prop(c, "angularLimitSettings"));
				const Vector3 lower = to_vec3(prop(linear, "lower"));
				const Vector3 upper = to_vec3(prop(linear, "upper"));
				const char *motions[] = { "xMotion", "yMotion", "zMotion" };
				const char *turns[] = { "twistMotion", "swing1Motion", "swing2Motion" };
				const char *extents[] = { "twistExtent", "swingExtent1", "swingExtent2" };
				for (int axis = 0; axis < 3; axis++) {
					const String suffix = String::chr('x' + axis);
					const int motion = prop(linear, motions[axis], 2);
					dof->set("linear_limit_" + suffix + "/enabled", motion != 0);
					dof->set("linear_limit_" + suffix + "/lower_distance", motion == 1 ? lower[axis] : 0.0);
					dof->set("linear_limit_" + suffix + "/upper_distance", motion == 1 ? upper[axis] : 0.0);
					const int turn = prop(angular, turns[axis], 2);
					const double extent = Math::deg_to_rad(double(prop(angular, extents[axis], 0.0))) * 0.5; // The whole range.
					dof->set("angular_limit_" + suffix + "/enabled", turn != 0);
					dof->set("angular_limit_" + suffix + "/lower_angle", turn == 1 ? -extent : 0.0);
					dof->set("angular_limit_" + suffix + "/upper_angle", turn == 1 ? extent : 0.0);
				}
				for (const char *driver : { "linearDriverSettings", "angularDriverSettings" }) {
					const Dictionary d = _obj(pj.doc, prop(c, driver));
					for (const char *drive : { "xDrive", "yDrive", "zDrive", "twistDrive", "swingDrive1", "swingDrive2" }) {
						if (int(prop(d, drive, 0)) != 0) {
							_warn_once("configurable_drive", "The motors of ConfigurableConstraints are not converted.");
						}
					}
				}
			}
		} else {
			continue;
		}
		joint->set_name(type.trim_prefix("cc."));
		joint->set_position(pivot);
		joint->set_exclude_nodes_from_collision(!collide);
		pj.body->add_child(joint, true);
		joint->set_node_a(joint->get_path_to(pj.body));
		if (other) {
			joint->set_node_b(joint->get_path_to(other));
		}
	}
	pending_joints.clear();
}

// ---------------------------------------------------------------------------
// Scripts
// ---------------------------------------------------------------------------

void CocosSceneBuilder::_queue_events(Doc *p_doc, Node *p_control, const Variant &p_handlers, const String &p_signal, int p_signal_args) {
	if (p_handlers.get_type() != Variant::ARRAY || Array(p_handlers).is_empty()) {
		return;
	}
	PendingEvent pe;
	pe.doc = p_doc;
	pe.control = p_control;
	pe.handlers = p_handlers;
	pe.signal = p_signal;
	pe.signal_args = p_signal_args;
	pending_events.push_back(pe);
}

// The values of a plain (non-component) class in a script property.
Variant CocosSceneBuilder::_data_value(Doc *p_doc, const Variant &p_raw, int p_depth) {
	Doc *doc = p_doc;
	const Variant raw = _external(doc, p_raw);
	if (p_depth == 0) {
		value_count = 0;
	}
	if (p_depth > 8 || ++value_count > MAX_VALUES) {
		return Variant();
	}
	if (raw.get_type() == Variant::ARRAY) {
		Array out;
		for (const Variant &v : Array(raw)) {
			out.push_back(_data_value(doc, v, p_depth + 1));
		}
		return out;
	}
	if (raw.get_type() != Variant::DICTIONARY) {
		return raw;
	}
	const Dictionary obj = _obj(doc, raw);
	const String t = type_of(obj);
	if (obj.has("__uuid__") || t == "cc.Node" || obj.has("node") || (t.begins_with("cc.") && !t.begins_with("cc.ClickEvent"))) {
		const Variant v = _to_variant(doc, raw, 1);
		return v.get_type() == Variant::NODE_PATH || v.get_type() == Variant::DICTIONARY || (v.get_type() == Variant::STRING && String(v).begins_with("res://")) ? _script_value(doc, raw, Variant::OBJECT, 1) : v;
	}
	Dictionary out;
	for (const Variant *k = obj.next(); k; k = obj.next(k)) {
		const String key = *k;
		if (key != "__type__" && key != "_objFlags" && key != "__editorExtras__" && key != "__prefab") {
			out[CocosScript::gd_member_name(key)] = _data_value(doc, obj[*k], p_depth + 1);
		}
	}
	return out;
}

// Whether a serialized value is (a list of) objects of a script's plain class.
bool CocosSceneBuilder::_is_data(Doc *p_doc, const Variant &p_raw) const {
	if (p_raw.get_type() == Variant::ARRAY) {
		const Array a = p_raw;
		return !a.is_empty() && _is_data(p_doc, a[0]);
	}
	const Dictionary obj = _obj(p_doc, p_raw);
	const String t = type_of(obj);
	return !t.is_empty() && !t.begins_with("cc.") && !obj.has("node") && !obj.has("__uuid__") && t != "TypedArray";
}

// Converts a serialized Cocos value for an exported property of type p_type.
Variant CocosSceneBuilder::_script_value(Doc *p_doc, const Variant &p_raw, Variant::Type p_type, int p_depth) {
	const Variant v = _to_variant(p_doc, p_raw, p_depth);
	if (p_type == Variant::OBJECT) {
		if (v.get_type() == Variant::NODE_PATH) {
			return root->get_node_or_null(v); // Node references stay node references.
		}
		if (v.get_type() == Variant::DICTIONARY && Dictionary(v).has("node")) {
			// A component reference: the node created for that component.
			const Variant np = Dictionary(v)["node"];
			Node *n = np.get_type() == Variant::NODE_PATH ? root->get_node_or_null(np) : nullptr;
			return n ? Variant(_component_node(n, Dictionary(v).get("component", String()))) : Variant();
		}
		if (v.get_type() == Variant::STRING && String(v).begins_with("res://") && ResourceLoader::exists(v)) {
			return ResourceLoader::load(v);
		}
		return Variant();
	}
	if (p_type == Variant::ARRAY && v.get_type() == Variant::ARRAY) {
		Array in = v;
		Array raw = p_raw;
		Array out;
		for (int i = 0; i < in.size(); i++) {
			const Variant e = in[i];
			if (e.get_type() == Variant::NODE_PATH || (e.get_type() == Variant::DICTIONARY && Dictionary(e).has("node")) || (e.get_type() == Variant::STRING && String(e).begins_with("res://"))) {
				out.push_back(_script_value(p_doc, raw[i], Variant::OBJECT));
			} else {
				out.push_back(e);
			}
		}
		return out;
	}
	if (p_type == Variant::FLOAT && (v.get_type() == Variant::INT || v.get_type() == Variant::FLOAT)) {
		return double(v);
	}
	if (p_type == Variant::INT && (v.get_type() == Variant::INT || v.get_type() == Variant::FLOAT)) {
		return int64_t(double(v));
	}
	if (p_type != Variant::NIL && v.get_type() != p_type) {
		return Variant(); // Incompatible: leave the script's default.
	}
	return v;
}

// The Blazium node a Cocos component reference points at: the node itself,
// the child the importer created for that component (a Label under a Node2D,
// an AnimationPlayer...), or the node carrying that script.
Node *CocosSceneBuilder::_component_node(Node *p_node, const String &p_type) const {
	if (!p_node || p_type.is_empty()) {
		return p_node;
	}
	LocalVector<Node *> candidates;
	candidates.push_back(p_node);
	for (int i = 0; i < p_node->get_child_count(false); i++) {
		candidates.push_back(p_node->get_child(i, false));
	}
	if (CocosUUID::is_compressed(p_type) || (!p_type.begins_with("cc.") && !p_type.contains("."))) {
		String base = p_type;
		if (CocosUUID::is_compressed(p_type)) {
			base = db->get_path(CocosUUID::decompress(p_type)).get_file().get_basename();
		}
		for (Node *c : candidates) {
			// Also a script that extends the one asked for.
			for (Ref<Script> s = c->get_script(); s.is_valid(); s = s->get_base_script()) {
				if (s->get_path().get_file().get_basename() == base) {
					return c;
				}
			}
		}
		return p_node;
	}
	static const char *classes[][2] = {
		{ "cc.Label", "Label,RichTextLabel" },
		{ "cc.RichText", "RichTextLabel" },
		{ "cc.Sprite", "Sprite2D,TextureRect,NinePatchRect" },
		{ "cc.Button", "BaseButton" },
		{ "cc.Toggle", "BaseButton" },
		{ "cc.EditBox", "LineEdit" },
		{ "cc.Slider", "Range" },
		{ "cc.ProgressBar", "Range" },
		{ "cc.ScrollView", "ScrollContainer" },
		{ "cc.Animation", "AnimationPlayer" },
		{ "cc.SkeletalAnimation", "AnimationPlayer" },
		{ "cc.AudioSource", "AudioStreamPlayer,AudioStreamPlayer3D,AudioStreamPlayer2D" },
		{ "cc.Camera", "Camera3D,Camera2D" },
		{ "cc.MeshRenderer", "MeshInstance3D" },
		{ "cc.SkinnedMeshRenderer", "MeshInstance3D" },
		{ "cc.RigidBody", "RigidBody3D" },
		{ "cc.RigidBody2D", "RigidBody2D" },
		{ "cc.ParticleSystem", "CPUParticles3D" },
		{ "cc.ParticleSystem2D", "CPUParticles2D" },
		{ "dragonBones.ArmatureDisplay", "DragonBonesArmature" },
		{ "cc.DirectionalLight", "DirectionalLight3D" },
		{ "cc.SphereLight", "OmniLight3D" },
		{ "cc.SpotLight", "SpotLight3D" },
	};
	for (const auto &entry : classes) {
		if (p_type != entry[0]) {
			continue;
		}
		const Vector<String> names = String(entry[1]).split(",");
		for (const String &cls : names) {
			for (Node *c : candidates) {
				if (c->is_class(cls)) {
					return c;
				}
			}
		}
	}
	return p_node;
}

static Variant _nodes_to_paths(const Variant &p_value, Node *p_from) {
	if (p_value.get_type() == Variant::ARRAY) {
		Array out;
		for (const Variant &v : Array(p_value)) {
			out.push_back(_nodes_to_paths(v, p_from));
		}
		return out;
	}
	if (p_value.get_type() == Variant::DICTIONARY) {
		const Dictionary in = p_value;
		Dictionary out;
		for (const Variant *k = in.next(); k; k = in.next(k)) {
			out[*k] = _nodes_to_paths(in[*k], p_from);
		}
		return out;
	}
	Node *node = Object::cast_to<Node>(p_value.get_type() == Variant::OBJECT ? p_value.operator Object *() : nullptr);
	return node ? Variant(p_from->get_path_to(node)) : p_value;
}

void CocosSceneBuilder::_attach_scripts() {
	// Attach every script first, so references between script components
	// resolve to their hosts whatever their order.
	LocalVector<Pair<const PendingScript *, Node *>> attached;
	for (const PendingScript &ps : pending_scripts) {
		Ref<Script> script = ResourceLoader::load(ps.gd_path, "Script");
		if (script.is_null() || !script->is_script_valid()) {
			_warn_once("script_invalid:" + ps.gd_path, "'" + ps.gd_path + "' does not compile, so it is not attached (its values stay in cocos_components metadata).");
			continue;
		}
		Node *host = ps.node;
		if (Ref<Script>(host->get_script()).is_valid()) {
			// One script per node in Blazium: extra components become child nodes.
			Node *child = memnew(Node);
			child->set_name(ps.gd_path.get_file().get_basename());
			child->set_meta("cocos_component_host", true);
			host->add_child(child, true);
			host = child;
		}
		if (!ClassDB::is_parent_class(host->get_class_name(), script->get_instance_base_type())) {
			_warn_once("script_base:" + ps.gd_path, "'" + ps.gd_path + "' is not a component, so it is not attached.");
			continue;
		}
		if (!bool(prop(ps.component, "enabled", true))) {
			host->set_meta("cocos_disabled", true); // Loads, but doesn't start.
		}
		host->set_script(script);
		attached.push_back(Pair<const PendingScript *, Node *>(&ps, host));
	}
	for (const Pair<const PendingScript *, Node *> &a : attached) {
		const PendingScript &ps = *a.first;
		Node *host = a.second;
		Ref<Script> script = host->get_script();

		List<PropertyInfo> props;
		script->get_script_property_list(&props);
		HashMap<String, Variant::Type> types;
		HashMap<String, String> array_elements; // Typed array property -> element class.
		for (const PropertyInfo &pi : props) {
			if (pi.usage & PROPERTY_USAGE_STORAGE) {
				types[pi.name] = pi.type;
				if (pi.type == Variant::ARRAY && pi.hint == PROPERTY_HINT_ARRAY_TYPE && !pi.hint_string.is_empty()) {
					array_elements[pi.name] = pi.hint_string.get_slicec(':', pi.hint_string.get_slice_count(":") - 1);
				}
			}
		}
		for (const Variant *k = ps.component.next(); k; k = ps.component.next(k)) {
			const String key = *k;
			if (key.begins_with("_") || key == "node") {
				continue;
			}
			const String gname = CocosScript::gd_member_name(key);
			const Variant::Type *type = types.getptr(gname);
			if (!type) {
				// An object that the script makes itself: its values, for when it loads.
				if (_obj(ps.doc, ps.component[*k]).size() > 0 && ps.component[*k].get_type() == Variant::DICTIONARY && _is_data(ps.doc, ps.component[*k])) {
					Dictionary values = host->get_meta("cocos_data_values", Dictionary());
					values[gname] = _nodes_to_paths(_data_value(ps.doc, ps.component[*k], 0), host);
					host->set_meta("cocos_data_values", values);
				}
				continue;
			}
			const bool data = (*type == Variant::ARRAY || *type == Variant::DICTIONARY) && !array_elements.has(gname) && _is_data(ps.doc, ps.component[*k]);
			Variant value = data ? _data_value(ps.doc, ps.component[*k], 0) : _script_value(ps.doc, ps.component[*k], *type);
			if (const String *elem = array_elements.getptr(gname); elem && value.get_type() == Variant::ARRAY) {
				// Typed export (Array[Node], Array[Texture2D]...): keep matching values.
				Array typed;
				typed.set_typed(Variant::OBJECT, StringName(*elem), Variant());
				const Array in = value;
				for (int i = 0; i < in.size(); i++) {
					Object *o = in[i];
					if (o && o->is_class(*elem)) {
						typed.push_back(in[i]);
					} else {
						typed.push_back(Variant());
					}
				}
				value = typed;
			}
			if (value.get_type() != Variant::NIL) {
				if (data) {
					// Scenes can't store nodes inside of dictionaries: paths, which the
					// component turns into nodes when it loads.
					value = _nodes_to_paths(value, host);
					Array fields = host->get_meta("cocos_data_fields", Array());
					fields.push_back(gname);
					host->set_meta("cocos_data_fields", fields);
				}
				host->set(gname, value);
			}
		}
	}

	// Editor-assigned event handlers (Button clickEvents, Toggle checkEvents...)
	// become persistent signal connections to the generated methods.
	for (const PendingEvent &pe : pending_events) {
		Array handlers = pe.handlers;
		for (int i = 0; i < handlers.size(); i++) {
			const Dictionary h = _obj(pe.doc, handlers[i]);
			Doc *target_doc = pe.doc;
			const int target_id = _ref_id(_external(target_doc, h.get("target", Variant())));
			Node *const *target_ptr = target_doc->node_of.getptr(target_id);
			const String method = CocosScript::gd_member_name(h.get("handler", String()));
			if (!target_ptr || method.is_empty()) {
				continue;
			}
			// The component may be identified by compressed UUID or class name.
			String gd_path;
			const String cid = h.get("_componentId", String());
			if (CocosUUID::is_compressed(cid)) {
				const String ts = db->get_path(CocosUUID::decompress(cid));
				gd_path = ts.is_empty() ? String() : db->resource_path(ts);
			}
			const String comp_name = h.get("component", String());
			Node *host = nullptr;
			LocalVector<Node *> candidates;
			candidates.push_back(*target_ptr);
			for (int c = 0; c < (*target_ptr)->get_child_count(false); c++) {
				candidates.push_back((*target_ptr)->get_child(c, false));
			}
			for (Node *cand : candidates) {
				Ref<Script> s = cand->get_script();
				if (s.is_valid() && (s->get_path() == gd_path || (!comp_name.is_empty() && s->get_path().get_file().get_basename() == comp_name))) {
					host = cand;
					break;
				}
			}
			if (!host) {
				_warn_once("event_target:" + method, "Event handler '" + method + "' has no attached script to call; it stays in the cocos_click_events metadata.");
				continue;
			}
			Ref<Script> s = host->get_script();
			List<MethodInfo> methods;
			s->get_script_method_list(&methods);
			int argc = -1;
			for (const MethodInfo &mi : methods) {
				if (mi.name == method) {
					argc = mi.arguments.size();
				}
			}
			if (argc < 0) {
				_warn_once("event_method:" + method, "Event handler '" + method + "' is not in the generated script.");
				continue;
			}
			if (Object::cast_to<LineEdit>(pe.control)) {
				// (editbox, custom), or (text, editbox, custom) for textChanged: a
				// scene can't bind a node to a signal, so a helper connects these.
				Dictionary ev;
				ev["control"] = root->get_path_to(pe.control);
				ev["signal"] = pe.signal;
				ev["target"] = root->get_path_to(host);
				ev["method"] = method;
				ev["custom"] = h.get("customEventData", String());
				Array list = root->get_meta("cocos_edit_events", Array());
				list.push_back(ev);
				root->set_meta("cocos_edit_events", list);
				continue;
			}
			// Cocos calls handler(event, customEventData); the signal supplies
			// pe.signal_args values of its own first.
			Callable cb(host, StringName(method));
			const Variant custom = h.get("customEventData", String());
			if (pe.signal_args == 0) {
				if (argc >= 2) {
					cb = cb.bind(Variant(), custom);
				} else if (argc == 1) {
					cb = cb.bind(Variant());
				}
			} else if (argc == 0) {
				cb = cb.unbind(pe.signal_args);
			} else if (argc >= 2) {
				cb = cb.bind(custom);
			}
			pe.control->connect(StringName(pe.signal), cb, Object::CONNECT_PERSIST);
		}
	}
	pending_scripts.clear();
	pending_events.clear();
}
