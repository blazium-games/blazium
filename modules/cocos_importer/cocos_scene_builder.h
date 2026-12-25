/**************************************************************************/
/*  cocos_scene_builder.h                                                 */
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

#include "cocos_asset_db.h"

#include "core/templates/hash_set.h"
#include "core/templates/local_vector.h"
#include "core/variant/array.h"
#include "scene/main/node.h"

class Animation;
class Texture2D;
class Mesh;
class Material;
class Font;
class Curve;
class Gradient;
class Control;
class Container;
class StyleBox;

// Turns a Cocos Creator scene (.scene / 2.x .fire) or prefab (.prefab) into a
// Blazium node tree.
//
// Cocos serializes a scene as a flat JSON array of objects that point at each
// other with {"__id__": n}, and at assets with {"__uuid__": "..."}. Nodes are
// generic; behavior comes from components (cc.Sprite, cc.Label, cc.RigidBody2D,
// user scripts...). Blazium nodes are typed, so each Cocos node becomes the node
// type of its main component (a sprite becomes a Sprite2D, a camera a Camera2D
// or Camera3D, a rigid body a RigidBody2D/3D...) and the remaining components
// become child nodes. Components with no Blazium equivalent (user scripts,
// widgets, animations...) are kept as metadata so nothing is silently lost.
//
// Coordinates: Cocos 2D is Y-up with the Canvas origin at the bottom-left of
// the design resolution; Blazium 2D is Y-down from the top-left. 2D positions
// and rotations are flipped accordingly. Cocos 3D uses the same right-handed,
// Y-up, -Z-forward convention as Blazium, so 3D transforms are copied as-is.
class CocosSceneBuilder {
public:
	struct Options {
		bool import_physics = true;
		bool import_cameras = true;
		bool import_lights = true;
		bool import_audio = true;
		bool import_ui_controls = true;
		bool import_materials = true;
		bool import_animations = true;
		bool attach_scripts = true;
		bool keep_unmapped_components = true;
		bool hide_inactive_nodes = true;
		bool ui_as_controls = true;
	};

private:
	struct Doc;

	struct PrefabPatch {
		enum Kind {
			SET_PROPERTY,
			MOUNT_CHILDREN,
			MOUNT_COMPONENTS,
			REMOVE_COMPONENT,
		};
		Kind kind = SET_PROPERTY;
		Vector<String> local_id; // Path of fileIds, outermost first.
		Array property_path;
		Variant value;
		Doc *src_doc = nullptr; // Document holding mounted objects.
		Vector<int> src_ids;
	};

	struct Doc {
		String path;
		Array objects;
		bool is_v2 = false;
		HashMap<int, Node *> node_of; // Object index -> created node.
		HashSet<int> visited; // Nodes built or being built: each has one parent.
		HashMap<String, int> file_id_to_obj;
		// Patches that apply inside this document, keyed by target fileId.
		HashMap<String, LocalVector<PrefabPatch>> mounted;
		HashSet<String> removed_components;
		// Patches for prefab instances nested in this document, keyed by the
		// fileId of the nested instance's root.
		HashMap<String, LocalVector<PrefabPatch>> forwarded;
		// Nested prefab instances: by the object index of their placeholder, and
		// that index by the instance's own fileId.
		HashMap<int, Doc *> instance_doc;
		HashMap<String, int> instance_ids;
	};

	// What animation tracks need to know about each imported Cocos node.
	struct NodeInfo {
		bool is_2d = true;
		Node *visual = nullptr; // Holds the sprite texture/self_modulate.
		Node *label = nullptr;
		LocalVector<Node *> controls; // Laid out from the content size.
		Vector2 anchor = Vector2(0.5, 0.5);
		bool control = false; // The node itself is a Control.
		Vector2 position_offset; // Added to the flipped Cocos position.
		Vector2 size;
		Vector3 rest_position, rest_euler, rest_scale = Vector3(1, 1, 1); // As Cocos stores them.
		Rect2 baked_rect; // Where Cocos placed it, in the parent Control's space.
	};

	struct PendingAnimation {
		Node *node = nullptr;
		Dictionary component;
	};

	struct PendingJoint {
		Doc *doc = nullptr;
		Node *body = nullptr;
		Dictionary component;
		bool is_2d = true;
	};

	struct PendingSkin {
		Doc *doc = nullptr;
		Node *node = nullptr; // MeshInstance3D (SkinnedMeshRenderer) or the SkeletalAnimation root.
		Dictionary component;
	};

	struct PendingScript {
		Doc *doc = nullptr;
		Node *node = nullptr;
		Dictionary component;
		String gd_path;
	};

	struct PendingEvent {
		Doc *doc = nullptr;
		Node *control = nullptr;
		Variant handlers; // Array of cc.ClickEvent / cc.EventHandler.
		String signal;
		int signal_args = 0;
	};

	struct PendingCamera {
		Node *camera = nullptr;
		double priority = 0.0;
	};

	struct PendingMeta {
		Node *node = nullptr;
		Doc *doc = nullptr;
		String key;
		Variant raw;
	};

	struct Content {
		Vector2 size;
		Vector2 anchor = Vector2(0.5, 0.5);
		bool has_size = false;
		bool flip_h = false; // Cocos allowed a negative width/height (drawn mirrored).
		bool flip_v = false;
		// Godot-space rectangle of the content relative to the node origin.
		Rect2 rect() const;
	};

	// What a node is being built under; decides how its transform is written.
	struct Parent {
		enum Kind {
			ROOT,
			SPATIAL,
			NODE2D,
			CONTROL,
		};
		Kind kind = ROOT;
		Content content; // The parent Cocos node's content box.
		bool is_2d() const { return kind == NODE2D || kind == CONTROL; }
		// The parent's Cocos anchor point, in the parent's Blazium local space
		// (a Control's top-left origin, or a Node2D's origin).
		Vector2 anchor_point() const;
	};

	// Built-in UI behavior that links several nodes, wired after the tree exists.
	struct PendingUI {
		enum Kind {
			SCROLL_VIEW,
			TOGGLE,
			TOGGLE_CONTAINER,
			SLIDER,
			PROGRESS_BAR,
			EDIT_BOX,
		};
		Kind kind = SCROLL_VIEW;
		Doc *doc = nullptr;
		Node *node = nullptr;
		Dictionary component;
	};

	Options options;
	Ref<CocosAssetDB> db;
	LocalVector<Doc *> docs;
	LocalVector<PendingMeta> pending_meta;
	LocalVector<PendingAnimation> pending_animations;
	LocalVector<PendingJoint> pending_joints;
	LocalVector<PendingUI> pending_ui;
	LocalVector<PendingSkin> pending_skinned_meshes;
	LocalVector<PendingScript> pending_scripts;
	LocalVector<PendingEvent> pending_events;
	LocalVector<PendingCamera> pending_cameras;
	LocalVector<Pair<Node *, Ref<Animation>>> event_animations; // Animated node, clip with events.
	// Objects in other documents that a reference was pointed at (see _external).
	LocalVector<Pair<Doc *, int>> external_refs;
	HashMap<int, uint32_t> collision_matrix; // Collision group index -> mask.
	LocalVector<PendingSkin> pending_skeletal_animations;
	HashMap<String, Node *> model_instances; // Imported model scenes, for skins and clips.
	HashMap<Node *, NodeInfo> node_info;
	HashMap<String, Array> json_cache;
	HashMap<String, Ref<Material>> material_cache;
	HashMap<String, Ref<Texture2D>> frame_cache;
	HashMap<String, Ref<Texture2D>> builtin_cache;
	HashMap<String, Vector<Ref<Mesh>>> model_mesh_cache;
	HashMap<String, Vector<String>> model_mesh_names;
	PackedStringArray warnings;
	HashSet<String> warned;
	Node *root = nullptr;
	LocalVector<String> prefab_stack; // The prefabs being expanded.
	int node_count = 0;
	int value_count = 0;

	bool _enter_prefab(const String &p_path);
	String _source_name(const String &p_path) const;
	void _warn(const String &p_msg);
	void _warn_once(const String &p_key, const String &p_msg);

	Doc *_load_doc(const String &p_path);
	Dictionary _obj(const Doc *p_doc, const Variant &p_ref) const;
	int _ref_id(const Variant &p_ref) const;

	// Node building.
	Node *_build_node(Doc *p_doc, int p_id, const Parent &p_parent, int p_depth);
	Node *_instantiate_prefab(Doc *p_outer, int p_node_id, const Dictionary &p_prefab_info, const LocalVector<PrefabPatch> &p_inherited, const Parent &p_parent, int p_depth);
	Node *_instance_model_scene(const String &p_path, const LocalVector<PrefabPatch> &p_patches, const String &p_root_id, int p_depth);
	void _collect_instance_patches(Doc *p_outer, const Dictionary &p_instance, LocalVector<PrefabPatch> &r_patches);
	void _apply_target_overrides();
	bool _find_in_instance(Doc *p_doc, int p_node_id, const Array &p_local_id, Doc *&r_doc, int &r_id) const;
	// Follows a reference into another document; leaves other references alone.
	Variant _external(Doc *&r_doc, const Variant &p_ref) const;
	void _set_collision_bits(Object *p_body, const Dictionary &p_node, const Dictionary &p_body_comp, bool p_v2) const;
	void _bake_body_scale(Node *p_body);
	void _pick_current_camera();
	void _route_animation_events();
	Variant _transplant(Doc *p_from, Doc *p_to, const Variant &p_value, HashMap<int, int> &r_copied, int p_depth);
	void _collect_references(Doc *p_doc, const Variant &p_value, HashMap<Doc *, HashSet<int>> &r_seen, HashSet<Node *> &r_nodes, int p_depth) const;
	void _apply_property_patch(Doc *p_doc, int p_obj_id, const PrefabPatch &p_patch);
	void _index_file_ids(Doc *p_doc);
	String _file_id_of(const Doc *p_doc, const Dictionary &p_obj) const;

	Content _get_content(const Doc *p_doc, const Dictionary &p_node, const LocalVector<Pair<Doc *, Dictionary>> &p_comps) const;
	void _apply_transform_2d(Node *p_node, const Dictionary &p_cc_node, bool p_is_canvas, const Content &p_content, const Parent &p_parent);
	Rect2 _apply_ui_layout(Control *p_control, const Dictionary &p_cc_node, bool p_is_canvas, const Content &p_content, const Parent &p_parent, const Dictionary &p_widget);
	bool _container_matches_baked(Container *p_container, const Dictionary &p_layout, const Content &p_content, const LocalVector<Control *> &p_items, const LocalVector<Control *> &p_spacers);
	static void _read_local_2d(const Dictionary &p_cc_node, Vector2 &r_pos, double &r_angle_deg, Vector2 &r_scale);
	void _apply_transform_3d(Node *p_node, const Dictionary &p_cc_node);

	// Component -> node converters. Each returns a new configured node or nullptr.
	Node *_make_sprite(Doc *p_doc, const Dictionary &p_comp, const Content &p_content, const Color &p_tint, bool p_allow_sprite2d);
	Node *_make_label(Doc *p_doc, const Dictionary &p_comp, const LocalVector<Pair<Doc *, Dictionary>> &p_comps, const Content &p_content, const Color &p_tint);
	Node *_make_rich_text(Doc *p_doc, const Dictionary &p_comp, const Content &p_content, const Color &p_tint);
	Node *_make_button(Doc *p_doc, const Dictionary &p_comp, const Content &p_content);
	Node *_make_edit_box(Doc *p_doc, const Dictionary &p_comp, const Content &p_content);
	Node *_make_camera(const Dictionary &p_comp, bool p_2d);
	Node *_make_light(const String &p_type, const Dictionary &p_comp);
	Node *_make_mesh(Doc *p_doc, const Dictionary &p_comp, const String &p_node_name);
	Node *_make_audio(Doc *p_doc, const Dictionary &p_comp);
	Node *_make_particles_3d(Doc *p_doc, const Dictionary &p_comp);
	Node *_make_particles_2d(Doc *p_doc, const Dictionary &p_comp);
	Node *_make_dragonbones(Doc *p_doc, const Dictionary &p_comp);
	void _set_target_texture(Node *p_camera, const Dictionary &p_comp);
	void _curve_range(Doc *p_doc, const Variant &p_ref, double &r_min, double &r_max) const;
	Ref<Curve> _curve_of(Doc *p_doc, const Variant &p_range_ref) const;
	Ref<Gradient> _gradient_of(Doc *p_doc, const Variant &p_range_ref, Color *r_color) const;
	Node *_make_tiled_map(Doc *p_doc, const Dictionary &p_comp, const Content &p_content);
	Node *_make_body_2d(const Dictionary &p_body, bool p_has_body, bool p_all_sensors);
	Node *_make_body_3d(const Dictionary &p_body, bool p_has_body, bool p_all_triggers);
	Node *_make_shape_2d(const String &p_type, const Dictionary &p_comp);
	Node *_make_shape_3d(Doc *p_doc, const String &p_type, const Dictionary &p_comp);
	void _setup_world_environment(Doc *p_doc, const Dictionary &p_scene);
	void _build_animations();
	void _build_ui_links();
	void _build_skinned_models();
	void _attach_scripts();
	void _queue_events(Doc *p_doc, Node *p_control, const Variant &p_handlers, const String &p_signal, int p_signal_args);
	Variant _data_value(Doc *p_doc, const Variant &p_raw, int p_depth);
	bool _is_data(Doc *p_doc, const Variant &p_raw) const;
	Variant _script_value(Doc *p_doc, const Variant &p_raw, Variant::Type p_type, int p_depth = 0);
	Node *_component_node(Node *p_node, const String &p_type) const;
	Node *_model_instance(const String &p_path);
	Ref<Resource> _skin_from_skeleton_asset(const Variant &p_skeleton_ref);
	HashMap<String, Ref<Resource>> skin_cache;
	void _forget_node(Node *p_node);
	void _update_references(Node *p_old, Node *p_new);
	void _replace_node(Node *p_old, Node *p_new);
	Node *_node_of_component(Doc *p_doc, const Variant &p_component_ref) const;
	Ref<StyleBox> _sprite_stylebox(const Dictionary &p_sprite, const Variant &p_frame_override, const Color &p_modulate);
	Control *_make_ui_primary(Doc *p_doc, const LocalVector<Pair<Doc *, Dictionary>> &p_comps, const Content &p_content, const Color &p_tint, LocalVector<Node *> &r_extras, bool &r_hide_edit_box_labels);
	void _build_joints();
	Node *_joint_target(Doc *p_doc, const Variant &p_body_ref) const;

	friend class CocosSceneAnimationResolver;

	// Assets.
	Ref<Texture2D> _builtin_sprite(const String &p_uuid, int *r_border);
	Ref<Texture2D> _load_sprite_frame(const Variant &p_ref, Rect2 *r_region = nullptr, Vector2 *r_raw_size = nullptr, int *r_borders = nullptr, Rect2 *r_margin = nullptr);
	Ref<Resource> _load_asset(const Variant &p_ref, const String &p_type_hint = String());
	Ref<Material> _load_material(const Variant &p_ref);
	Ref<Mesh> _load_mesh(const Variant &p_ref, const String &p_node_name);
	Ref<Texture2D> _unrotated_frame(const CocosAssetEntry &p_frame, const Ref<Texture2D> &p_atlas, const Rect2 &p_region);
	Ref<Texture2D> _frame_texture(const String &p_uuid, const Ref<Texture2D> &p_tex, const Rect2 &p_region, const Rect2 &p_margin);
	String _resolve_path(const Variant &p_ref) const;

	// Metadata conversion (runs after the whole tree exists, so node references
	// can be turned into NodePaths).
	void _queue_meta(Node *p_node, Doc *p_doc, const String &p_key, const Variant &p_raw);
	Variant _to_variant(Doc *p_doc, const Variant &p_value, int p_depth);
	Dictionary _component_to_dict(Doc *p_doc, const Dictionary &p_comp);
	void _flush_meta();

public:
	static Variant prop(const Dictionary &p_obj, const String &p_name, const Variant &p_default = Variant());
	static String type_of(const Dictionary &p_obj);
	static Vector2 to_vec2(const Variant &p_v, const Vector2 &p_default = Vector2());
	static Vector3 to_vec3(const Variant &p_v, const Vector3 &p_default = Vector3());
	static Color to_color(const Variant &p_v, const Color &p_default = Color(1, 1, 1, 1));
	static Quaternion to_quat(const Variant &p_v);
	static String rich_text_to_bbcode(const String &p_cocos);

	void set_options(const Options &p_options) { options = p_options; }
	// The project's physics settings: which groups each collision group meets.
	void set_collision_matrix(const HashMap<int, uint32_t> &p_matrix) { collision_matrix = p_matrix; }
	void set_asset_db(const Ref<CocosAssetDB> &p_db) { db = p_db; }

	// Texture for a sprite frame reference (with trimming applied), for
	// animation flipbooks.
	Ref<Texture2D> sprite_frame_texture(const Variant &p_ref);

	// Builds the tree for p_path. Returns nullptr and sets r_error on failure.
	Node *build(const String &p_path, Error *r_error);
	const PackedStringArray &get_warnings() const { return warnings; }

	~CocosSceneBuilder();
};
