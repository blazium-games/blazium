/**************************************************************************/
/*  cocos_skinning.cpp                                                    */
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

// Skinned models. In Cocos, a character is a node tree: the skeleton's joints
// are ordinary nodes, SkinnedMeshRenderers point at a "skinning root", and a
// SkeletalAnimation on the root plays clips. Meshes, skeleton and clips often
// come from different model files. This rebuilds the rig natively: a
// Skeleton3D made from the joint nodes, skinned MeshInstance3Ds using the
// Skin from Blazium's import of each mesh's model, an AnimationPlayer with the
// clips retargeted from Blazium's import of each animation file, and
// BoneAttachment3Ds for anything parented to a joint.

#include "cocos_scene_builder.h"

#include "core/crypto/crypto_core.h"
#include "core/io/file_access.h"
#include "core/io/json.h"
#include "core/io/resource_loader.h"
#include "scene/3d/bone_attachment_3d.h"
#include "scene/3d/mesh_instance_3d.h"
#include "scene/3d/skeleton_3d.h"
#include "scene/animation/animation_player.h"
#include "scene/resources/3d/skin.h"
#include "scene/resources/animation_library.h"
#include "scene/resources/packed_scene.h"

Node *CocosSceneBuilder::_model_instance(const String &p_path) {
	if (model_instances.has(p_path)) {
		return model_instances[p_path];
	}
	Node *inst = nullptr;
	if (ResourceLoader::exists(db->resource_path(p_path), "PackedScene")) {
		Ref<PackedScene> ps = ResourceLoader::load(db->resource_path(p_path), "PackedScene");
		if (ps.is_valid()) {
			inst = ps->instantiate();
		}
	}
	model_instances[p_path] = inst;
	return inst;
}

// Cocos often exports a character's meshes without a skin and keeps the skin
// (joint list + inverse bind matrices) in a separate skeleton glTF. Blazium's
// import keeps the meshes' bone weights, so the Skin is rebuilt from the
// skeleton file; bind i matches the meshes' JOINTS_0 index i.
Ref<Resource> CocosSceneBuilder::_skin_from_skeleton_asset(const Variant &p_skeleton_ref) {
	const String uuid = p_skeleton_ref.get_type() == Variant::DICTIONARY ? String(Dictionary(p_skeleton_ref).get("__uuid__", String())) : String();
	if (uuid.is_empty()) {
		return Ref<Resource>();
	}
	if (skin_cache.has(uuid)) {
		return skin_cache[uuid];
	}
	skin_cache[uuid] = Ref<Resource>();
	const CocosAssetEntry *e = db->get(uuid);
	if (!e || e->path.get_extension().to_lower() != "gltf") {
		return Ref<Resource>();
	}
	// The model's own file (in a converted project it sits with the imported media).
	const String model_file = FileAccess::exists(e->path) ? e->path : db->resource_path(e->path);
	Variant parsed = JSON::parse_string(FileAccess::get_file_as_string(model_file));
	if (parsed.get_type() != Variant::DICTIONARY) {
		return Ref<Resource>();
	}
	Dictionary gltf = parsed;
	Array skins = gltf.get("skins", Array());
	const int skin_index = e->data.get("gltfIndex", 0);
	if (skin_index < 0 || skin_index >= skins.size()) {
		return Ref<Resource>();
	}
	Dictionary gskin = skins[skin_index];
	Array joints = gskin.get("joints", Array());
	Array nodes = gltf.get("nodes", Array());

	// Inverse bind matrices: a MAT4 float accessor.
	Vector<Transform3D> ibms;
	const int acc_index = gskin.get("inverseBindMatrices", -1);
	Array accessors = gltf.get("accessors", Array());
	Array views = gltf.get("bufferViews", Array());
	Array buffers = gltf.get("buffers", Array());
	if (acc_index >= 0 && acc_index < accessors.size()) {
		Dictionary acc = accessors[acc_index];
		const int view_index = acc.get("bufferView", -1);
		if (view_index >= 0 && view_index < views.size()) {
			Dictionary view = views[view_index];
			const int buf_index = view.get("buffer", 0);
			Vector<uint8_t> data;
			if (buf_index >= 0 && buf_index < buffers.size()) {
				const String uri = Dictionary(buffers[buf_index]).get("uri", String());
				if (uri.begins_with("data:")) {
					const CharString b64 = uri.get_slicec(',', 1).utf8();
					data.resize(b64.length());
					size_t len = 0;
					if (CryptoCore::b64_decode(data.ptrw(), data.size(), &len, (const uint8_t *)b64.get_data(), b64.length()) == OK) {
						data.resize(len);
					} else {
						data.clear();
					}
				} else if (!uri.is_empty()) {
					data = FileAccess::get_file_as_bytes(model_file.get_base_dir().path_join(uri.uri_decode()));
				}
			}
			const int64_t offset = int64_t(view.get("byteOffset", 0)) + int64_t(acc.get("byteOffset", 0));
			const int count = acc.get("count", 0);
			if (int(acc.get("componentType", 0)) == 5126 && offset >= 0 && offset <= data.size() && count >= 0 && int64_t(count) * 64 <= data.size() - offset) {
				float m[16];
				for (int i = 0; i < count; i++) {
					memcpy(m, data.ptr() + offset + int64_t(i) * 64, 64); // May not be aligned.
					// glTF matrices are column-major.
					Transform3D t;
					t.basis.set_column(0, Vector3(m[0], m[1], m[2]));
					t.basis.set_column(1, Vector3(m[4], m[5], m[6]));
					t.basis.set_column(2, Vector3(m[8], m[9], m[10]));
					t.origin = Vector3(m[12], m[13], m[14]);
					ibms.push_back(t);
				}
			}
		}
	}
	Ref<Skin> skin;
	skin.instantiate();
	for (int i = 0; i < joints.size(); i++) {
		const int ni = joints[i];
		const String name = ni >= 0 && ni < nodes.size() ? String(Dictionary(nodes[ni]).get("name", "")) : String();
		skin->add_named_bind(name.validate_node_name(), i < ibms.size() ? ibms[i] : Transform3D());
	}
	skin_cache[uuid] = skin;
	return skin;
}

void CocosSceneBuilder::_forget_node(Node *p_node) {
	for (Doc *d : docs) {
		LocalVector<int> stale;
		for (const KeyValue<int, Node *> &kv : d->node_of) {
			if (kv.value == p_node) {
				stale.push_back(kv.key);
			}
		}
		for (int k : stale) {
			d->node_of.erase(k);
		}
	}
	node_info.erase(p_node);
	for (int64_t i = int64_t(pending_animations.size()) - 1; i >= 0; i--) {
		if (pending_animations[i].node == p_node) {
			pending_animations.remove_at(i);
		}
	}
	for (int64_t i = int64_t(pending_skeletal_animations.size()) - 1; i >= 0; i--) {
		if (pending_skeletal_animations[i].node == p_node) {
			pending_skeletal_animations.remove_at(i);
		}
	}
	for (int64_t i = int64_t(pending_joints.size()) - 1; i >= 0; i--) {
		if (pending_joints[i].body == p_node) {
			pending_joints.remove_at(i);
		}
	}
	for (int64_t i = int64_t(pending_meta.size()) - 1; i >= 0; i--) {
		if (pending_meta[i].node == p_node) {
			pending_meta.remove_at(i);
		}
	}
}

template <typename T>
static void _find_all(Node *p_node, LocalVector<T *> &r_out) {
	if (T *t = Object::cast_to<T>(p_node)) {
		r_out.push_back(t);
	}
	for (int i = 0; i < p_node->get_child_count(); i++) {
		_find_all<T>(p_node->get_child(i), r_out);
	}
}

void CocosSceneBuilder::_build_skinned_models() {
	// Group skinned meshes by their skinning root.
	HashMap<Node *, LocalVector<PendingSkin>> by_root;
	for (const PendingSkin &ps : pending_skinned_meshes) {
		Node *root_node = _node_of_component(ps.doc, prop(ps.component, "skinningRoot"));
		if (!root_node) {
			// Without an explicit root, use the nearest SkeletalAnimation ancestor.
			for (Node *n = ps.node->get_parent(); n && !root_node; n = n->get_parent()) {
				for (const PendingSkin &sa : pending_skeletal_animations) {
					if (sa.node == n) {
						root_node = n;
					}
				}
			}
		}
		if (root_node) {
			by_root[root_node].push_back(ps);
		}
	}

	// Joints that something else still needs: a script, collision, animation...
	HashSet<Node *> used;
	for (const KeyValue<Node *, LocalVector<PendingSkin>> &kv : by_root) {
		used.insert(kv.key);
	}
	for (const PendingSkin &ps : pending_skinned_meshes) {
		used.insert(ps.node);
	}
	for (const PendingScript &ps : pending_scripts) {
		used.insert(ps.node);
	}
	for (const PendingMeta &pm : pending_meta) {
		used.insert(pm.node);
	}
	for (const PendingAnimation &pa : pending_animations) {
		used.insert(pa.node);
	}
	for (const PendingJoint &pj : pending_joints) {
		used.insert(pj.body);
	}
	HashSet<Node *> animated;
	for (const PendingSkin &ps : pending_skeletal_animations) {
		animated.insert(ps.node);
	}

	HashMap<Node *, Skeleton3D *> skeletons;
	for (KeyValue<Node *, LocalVector<PendingSkin>> &kv : by_root) {
		Node *skin_root = kv.key;
		// The joints are whatever the meshes' skins bind to, found by name.
		LocalVector<Ref<Skin>> skins;
		LocalVector<String> joint_names;
		for (const PendingSkin &ps : kv.value) {
			MeshInstance3D *mi = Object::cast_to<MeshInstance3D>(ps.node);
			if (!mi || mi->get_mesh().is_null()) {
				skins.push_back(Ref<Skin>());
				continue;
			}
			Ref<Skin> skin;
			const String model = db->get_path(Dictionary(prop(ps.component, "mesh", Dictionary())).get("__uuid__", String()));
			if (Node *inst = model.is_empty() ? nullptr : _model_instance(model)) {
				LocalVector<MeshInstance3D *> mis;
				_find_all<MeshInstance3D>(inst, mis);
				for (MeshInstance3D *m : mis) {
					if (m->get_mesh() == mi->get_mesh()) {
						skin = m->get_skin();
						break;
					}
				}
			}
			if (skin.is_null()) {
				skin = _skin_from_skeleton_asset(prop(ps.component, "skeleton"));
			}
			skins.push_back(skin);
			if (skin.is_valid()) {
				for (int b = 0; b < skin->get_bind_count(); b++) {
					const String bn = skin->get_bind_name(b);
					if (!bn.is_empty() && !joint_names.has(bn)) {
						joint_names.push_back(bn);
					}
				}
			}
		}
		if (joint_names.is_empty()) {
			_warn_once("skin_noskin:" + String(skin_root->get_name()), "Skinned meshes under '" + String(skin_root->get_name()) + "' have no named skin in Blazium's model import; they stay in their bind pose.");
			continue;
		}

		// Joint nodes under the root, in tree order (parents before children).
		LocalVector<Node3D *> joints;
		HashSet<String> found_names;
		HashMap<Node *, int> bone_of;
		LocalVector<Node *> stack;
		stack.push_back(skin_root);
		while (!stack.is_empty()) {
			Node *n = stack[stack.size() - 1];
			stack.remove_at(stack.size() - 1);
			for (int i = n->get_child_count(false) - 1; i >= 0; i--) {
				stack.push_back(n->get_child(i, false));
			}
			Node3D *n3 = Object::cast_to<Node3D>(n);
			if (n3 && n != skin_root && joint_names.has(String(n->get_name())) && !found_names.has(String(n->get_name()))) {
				joints.push_back(n3);
				found_names.insert(String(n->get_name())); // Bone names are unique.
			}
		}
		// Order joints breadth-first so every bone comes after its parent.
		{
			LocalVector<Node3D *> ordered;
			LocalVector<Node *> q;
			q.push_back(skin_root);
			for (uint32_t qi = 0; qi < q.size(); qi++) {
				Node *n = q[qi];
				Node3D *n3 = Object::cast_to<Node3D>(n);
				if (n3 && joints.has(n3)) {
					ordered.push_back(n3);
				}
				for (int i = 0; i < n->get_child_count(false); i++) {
					q.push_back(n->get_child(i, false));
				}
			}
			joints = ordered;
		}
		if (joints.is_empty()) {
			_warn_once("skin_nojoints:" + String(skin_root->get_name()), "No joint nodes matching the skin were found under '" + String(skin_root->get_name()) + "'.");
			continue;
		}

		Skeleton3D *skel = memnew(Skeleton3D);
		skel->set_name("Skeleton3D");
		skin_root->add_child(skel, true);
		for (uint32_t j = 0; j < joints.size(); j++) {
			Node3D *jn = joints[j];
			const int b = skel->add_bone(jn->get_name());
			bone_of[jn] = b;
			// Parent bone: nearest ancestor joint. Rest: transform relative to it,
			// through any non-joint nodes in between.
			Transform3D rest = jn->get_transform();
			int parent_bone = -1;
			for (Node *a = jn->get_parent(); a && a != skin_root; a = a->get_parent()) {
				if (bone_of.has(a)) {
					parent_bone = bone_of[a];
					break;
				}
				if (Node3D *a3 = Object::cast_to<Node3D>(a)) {
					rest = a3->get_transform() * rest;
				}
			}
			skel->set_bone_parent(b, parent_bone);
			skel->set_bone_rest(b, rest);
		}
		skel->reset_bone_poses();
		skeletons[skin_root] = skel;

		// A joint is only a bone now. One that is more than that stays, on an
		// attachment that follows the bone, with its children. So do the children
		// (weapons, sockets) of the others.
		HashMap<Node *, BoneAttachment3D *> kept;
		for (Node3D *jn : joints) {
			const bool keep = used.has(jn) || animated.has(jn) || jn->get_class_name() != SNAME("Node3D");
			LocalVector<Node *> extra;
			for (int i = 0; i < jn->get_child_count(false); i++) {
				Node *c = jn->get_child(i, false);
				if (!bone_of.has(c)) {
					extra.push_back(c);
				}
			}
			if (!keep && extra.is_empty()) {
				continue;
			}
			BoneAttachment3D *att = memnew(BoneAttachment3D);
			att->set_name(String(jn->get_name()) + "_Attachment");
			skel->add_child(att, true);
			att->set_bone_name(jn->get_name());
			if (keep) {
				kept[jn] = att;
				continue;
			}
			for (Node *c : extra) {
				jn->remove_child(c);
				att->add_child(c, true);
			}
			_update_references(jn, att);
		}
		// The joint nodes are now bones: drop them, deepest first.
		for (int64_t j = int64_t(joints.size()) - 1; j >= 0; j--) {
			Node3D *jn = joints[j];
			Node *parent = jn->get_parent();
			if (!parent) {
				continue;
			}
			if (BoneAttachment3D *const *att = kept.getptr(jn)) {
				parent->remove_child(jn);
				jn->set_transform(Transform3D());
				(*att)->add_child(jn, true);
				continue;
			}
			// Any remaining children are other joints, already detached below.
			while (jn->get_child_count(false)) {
				Node *c = jn->get_child(0, false);
				jn->remove_child(c);
				parent->add_child(c, true); // Only bones remain; removed next.
			}
			parent->remove_child(jn);
			_forget_node(jn);
			memdelete(jn);
		}
		// Remove now-empty containers of the joint hierarchy (e.g. "cocos_skel").
		for (int i = skin_root->get_child_count(false) - 1; i >= 0; i--) {
			Node *c = skin_root->get_child(i, false);
			if (c != skel && Object::cast_to<Node3D>(c) && !Object::cast_to<MeshInstance3D>(c) && c->get_child_count(false) == 0 && c->get_class_name() == SNAME("Node3D") && !used.has(c)) {
				skin_root->remove_child(c);
				_forget_node(c);
				memdelete(c);
			}
		}

		for (uint32_t i = 0; i < kv.value.size(); i++) {
			MeshInstance3D *mi = Object::cast_to<MeshInstance3D>(kv.value[i].node);
			if (mi && skins[i].is_valid()) {
				mi->set_skin(skins[i]);
				mi->set_skeleton_path(mi->get_path_to(skel));
			}
		}
	}

	// Skeletal animation clips: retarget Blazium's import of each clip onto the
	// rebuilt skeleton.
	for (const PendingSkin &sa : pending_skeletal_animations) {
		Skeleton3D *const *skel_ptr = skeletons.getptr(sa.node);
		if (!skel_ptr) {
			continue;
		}
		Skeleton3D *skel = *skel_ptr;
		const String skel_path = String(sa.node->get_path_to(skel));
		Ref<AnimationLibrary> lib;
		lib.instantiate();
		String autoplay;
		const String default_uuid = Dictionary(prop(sa.component, "defaultClip", Dictionary())).get("__uuid__", String());
		Array clips = prop(sa.component, "clips", Array());
		for (int i = 0; i < clips.size(); i++) {
			const String uuid = clips[i].get_type() == Variant::DICTIONARY ? String(Dictionary(clips[i]).get("__uuid__", String())) : String();
			const CocosAssetEntry *e = uuid.is_empty() ? nullptr : db->get(uuid);
			if (!e) {
				continue;
			}
			Node *inst = _model_instance(e->path);
			if (!inst) {
				_warn_once("clipmodel:" + e->path, "Animation file '" + e->path + "' could not be loaded.");
				continue;
			}
			LocalVector<AnimationPlayer *> players;
			_find_all<AnimationPlayer>(inst, players);
			const String want = e->name.trim_suffix(".animation");
			Ref<Animation> src;
			for (AnimationPlayer *ap : players) {
				LocalVector<StringName> names;
				ap->get_animation_list(&names);
				for (const StringName &nm : names) {
					const String base = String(nm).get_slicec('/', String(nm).get_slice_count("/") - 1);
					if (base == want || (src.is_null() && names.size() == 1)) {
						src = ap->get_animation(nm);
					}
				}
			}
			if (src.is_null()) {
				_warn_once("clipmissing:" + uuid, "Clip '" + want + "' was not found in Blazium's import of '" + e->path + "'.");
				continue;
			}
			Ref<Animation> anim = src->duplicate();
			anim->set_meta("cocos_source", _source_name(e->path));
			const int source_tracks = anim->get_track_count();
			for (int t = anim->get_track_count() - 1; t >= 0; t--) {
				const NodePath tp = anim->track_get_path(t);
				String bone = tp.get_subname_count() > 0 ? String(tp.get_concatenated_subnames()) : String();
				if (bone.is_empty() && tp.get_name_count() > 0) {
					bone = tp.get_name(tp.get_name_count() - 1); // Joint imported as a node.
				}
				if (skel->find_bone(bone) < 0) {
					anim->remove_track(t);
					continue;
				}
				anim->track_set_path(t, NodePath(skel_path + ":" + bone));
			}
			if (anim->get_track_count() < source_tracks) {
				_warn_once("clip_partial:" + uuid, vformat("Clip '%s' from '%s': %d of %d tracks match no bone of the rebuilt skeleton and were dropped.", want, e->path, source_tracks - anim->get_track_count(), source_tracks));
			}
			String name = want.is_empty() ? String("clip") : want.replace("/", "_").replace(":", "_");
			while (lib->has_animation(name)) {
				name += "_";
			}
			lib->add_animation(name, anim);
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
		if (!autoplay.is_empty() && bool(prop(sa.component, "playOnLoad", false))) {
			player->set_autoplay(autoplay);
		}
		sa.node->add_child(player, true);
	}
	pending_skinned_meshes.clear();
	pending_skeletal_animations.clear();
}
