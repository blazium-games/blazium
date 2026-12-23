/**************************************************************************/
/*  test_dragonbones.h                                                    */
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

#pragma once

#include "core/io/image.h"
#include "core/io/marshalls.h"
#include "core/object/message_queue.h"
#include "scene/resources/image_texture.h"
#include "tests/test_macros.h"

#include "modules/dragonbones/dragonbones_armature.h"
#include "modules/dragonbones/dragonbones_refs.h"
#include "modules/dragonbones/dragonbones_resource.h"

namespace TestDragonBones {

static const char *skeleton_json = R"({"frameRate":24,"name":"t","version":"5.5","compatibleVersion":"5.5","armature":[
{"type":"Armature","frameRate":24,"name":"Main","bone":[{"name":"root"}],"slot":[{"name":"hand","parent":"root"}],
"skin":[{"name":"","slot":[{"name":"hand","display":[{"name":"img","type":"image"}]}]}],
"animation":[
{"duration":24,"playTimes":0,"name":"move","bone":[{"name":"root","translateFrame":[{"duration":12,"tweenEasing":0},{"duration":12,"tweenEasing":0,"x":10},{"duration":0}]}]},
{"duration":24,"name":"b"},{"duration":24,"name":"c"},{"duration":24,"name":"d"}]},
{"type":"Armature","frameRate":24,"name":"Weapon","bone":[{"name":"root"}],"slot":[],"skin":[{"name":""}],"animation":[{"duration":24,"name":"idle"}]}
]})";
static const char *atlas_json = R"({"name":"t","width":8,"height":8,"imagePath":"t.png","SubTexture":[{"name":"img","x":0,"y":0,"width":4,"height":4}]})";

static PackedByteArray to_bytes(const String &p_text) {
	const CharString utf8 = p_text.utf8();
	PackedByteArray bytes;
	bytes.resize(utf8.length());
	memcpy(bytes.ptrw(), utf8.get_data(), utf8.length());
	return bytes;
}

static Ref<DragonBonesResource> make_resource(const PackedByteArray &p_skeleton, const String &p_atlas = atlas_json) {
	Ref<DragonBonesResource> res;
	res.instantiate();
	res->set_skeleton_data(p_skeleton);
	res->set_atlas_data(p_atlas);
	res->set_texture(ImageTexture::create_from_image(Image::create_empty(8, 8, false, Image::FORMAT_RGBA8)));
	return res;
}

static PackedByteArray make_binary(const String &p_offsets, int p_data_size, const String &p_content = String()) {
	const PackedByteArray header = to_bytes(vformat(R"({"version":"5.5","compatibleVersion":"5.5","name":"bin","frameRate":24,"offset":%s,"armature":[{"type":"Armature","frameRate":24,"name":"Main","bone":[{"name":"root"}]%s}]})", p_offsets, p_content));
	PackedByteArray file = to_bytes("DBDT");
	file.resize_initialized(12 + header.size() + p_data_size);
	encode_uint32(header.size(), file.ptrw() + 8);
	memcpy(file.ptrw() + 12, header.ptr(), header.size());
	return file;
}

// Parsed data and disposed armatures are released by a deferred call.
static void flush() {
	MessageQueue::get_singleton()->flush();
}

static bool is_data_loaded(const String &p_name) {
	return DragonBonesFactory::get_singleton()->get_dragon_bones_data_names().has(p_name);
}

TEST_CASE("[SceneTree][DragonBones] Load and play JSON data") {
	Ref<DragonBonesResource> res = make_resource(to_bytes(skeleton_json));
	CHECK(res->get_armature_names() == PackedStringArray({ "Main", "Weapon" }));
	CHECK(res->get_animation_names("Main").has("move"));

	DragonBonesArmature *node = memnew(DragonBonesArmature);
	node->set_resource(res);
	node->set_armature_name("Main");
	REQUIRE(node->play("move").is_valid());
	node->advance(0.25);
	CHECK(node->get_bone_transform("root").get_origin().x == doctest::Approx(5.0));
	memdelete(node);
	flush();
}

TEST_CASE("[SceneTree][DragonBones] Data stays loaded while an armature uses it") {
	Ref<DragonBonesResource> a = make_resource(to_bytes(skeleton_json));
	Ref<DragonBonesResource> b = make_resource(to_bytes(skeleton_json));
	const String b_name = b->get_data_name();
	DragonBonesFactory *factory = DragonBonesFactory::get_singleton();

	SUBCASE("Animations of another resource") {
		DragonBonesArmature *node = memnew(DragonBonesArmature);
		node->set_resource(a);
		node->set_armature_name("Main");
		REQUIRE(factory->replace_animation(node->get_armature(), factory->get_armature_data("Main", b_name)));
		node->play("move");
		SUBCASE("Freed") {
			b.unref();
		}
		SUBCASE("Edited") {
			b->set_scale(2.0);
		}
		flush();
		CHECK(is_data_loaded(b_name));
		node->advance(0.25);
		flush();
		CHECK(node->get_bone_transform("root").get_origin().x == doctest::Approx(5.0));
		for (int i = 0; i < 20; i++) { // Through every keyframe, which are read from the data.
			node->advance(0.1);
		}
		memdelete(node);
		flush();
		CHECK_FALSE(is_data_loaded(b_name));
	}

	SUBCASE("Skin and slot display of another resource") {
		DragonBonesArmature *node = memnew(DragonBonesArmature);
		node->set_resource(a);
		node->set_armature_name("Main");
		SUBCASE("Skin") {
			REQUIRE(factory->replace_skin(node->get_armature(), factory->get_armature_data("Main", b_name)->get_default_skin()));
		}
		SUBCASE("Slot display") {
			REQUIRE(factory->replace_slot_display(b_name, "Main", "hand", "img", node->get_slot("hand")));
		}
		b.unref();
		flush();
		CHECK(is_data_loaded(b_name));
		node->advance(0.1);
		CHECK(node->get_bounds().has_area());
		memdelete(node);
		flush();
		CHECK_FALSE(is_data_loaded(b_name));
	}

	SUBCASE("Armature built without a node") {
		Ref<DragonBonesArmatureRef> armature = factory->build_armature("Main", b_name);
		b.unref();
		flush();
		CHECK(armature->is_valid());
		CHECK(armature->get_name() == "Main");
		armature->get_animation()->play("move");
		armature->advance_time(0.25);
		armature.unref();
		flush();
		CHECK_FALSE(is_data_loaded(b_name));
	}

	SUBCASE("Atlas of another resource") {
		const String a_name = a->get_data_name();
		Ref<DragonBonesArmatureRef> armature = factory->build_armature("Main", a_name, "", b_name);
		armature.unref();
		b.unref();
		flush();
		CHECK_MESSAGE(is_data_loaded(b_name), "The displays of the first resource point into the atlas.");
		armature = factory->build_armature("Main", a_name);
		armature->advance_time(0.1);
		armature.unref();
		a.unref();
		flush();
		flush();
		CHECK_FALSE(is_data_loaded(a_name));
		CHECK_FALSE(is_data_loaded(b_name));
	}
}

TEST_CASE("[SceneTree][DragonBones] Swap child armatures") {
	Ref<DragonBonesResource> res = make_resource(to_bytes(skeleton_json));
	DragonBonesFactory *factory = DragonBonesFactory::get_singleton();
	Ref<DragonBonesArmatureRef> body = factory->build_armature("Main", res->get_data_name());
	Ref<DragonBonesArmatureRef> sword = factory->build_armature("Weapon", res->get_data_name());
	Ref<DragonBonesArmatureRef> axe = factory->build_armature("Weapon", res->get_data_name());
	Ref<DragonBonesSlotRef> slot = body->get_slot("hand");

	slot->set_child_armature(sword);
	CHECK(slot->get_child_armature() == sword);
	slot->set_child_armature(axe);
	flush();
	CHECK(slot->get_child_armature() == axe);
	CHECK_MESSAGE(sword->is_valid(), "The armature that was swapped out can be used again.");
	CHECK(sword->get_parent().is_null());
	slot->set_child_armature(sword);
	flush();
	CHECK(slot->get_child_armature() == sword);
	slot->set_child_armature(Ref<DragonBonesArmatureRef>());
	flush();
	CHECK(slot->get_child_armature().is_null());
	CHECK(sword->is_valid());

	ERR_PRINT_OFF;
	slot->set_child_armature(body);
	ERR_PRINT_ON;
	CHECK_MESSAGE(slot->get_child_armature().is_null(), "An armature can't contain itself.");

	slot->set_child_armature(sword);
	body.unref();
	slot.unref();
	flush();
	CHECK_MESSAGE(!sword->is_valid(), "A child armature goes with its parent.");
}

TEST_CASE("[SceneTree][DragonBones] Animation state handles don't outlive their state") {
	Ref<DragonBonesResource> res = make_resource(to_bytes(skeleton_json));
	DragonBonesArmature *node = memnew(DragonBonesArmature);
	node->set_resource(res);
	node->set_armature_name("Main");
	Ref<DragonBonesAnimationStateRef> state = node->play("move");
	node->advance(0.1);
	CHECK(state->is_valid());
	for (const String name : { "b", "c", "d", "b" }) {
		node->play(name);
		for (int i = 0; i < 3; i++) {
			node->advance(0.05);
			flush();
		}
		CHECK_FALSE(state->is_valid());
	}
	memdelete(node);
	flush();
}

TEST_CASE("[SceneTree][DragonBones] Reject malformed files") {
	const String offsets = "[0,4,4,4,8,4,12,4,16,4,20,4]";
	const PackedByteArray binary = make_binary(offsets, 24);
	CHECK(make_resource(binary)->get_armature_names() == PackedStringArray({ "Main" }));

	ERR_PRINT_OFF;
	for (int i = 0; i < binary.size(); i++) {
		CHECK(make_resource(binary.slice(0, i))->get_armature_names().is_empty());
	}
	PackedByteArray long_header = binary;
	encode_uint32(0xFFFFFFFF, long_header.ptrw() + 8);
	CHECK(make_resource(long_header)->get_armature_names().is_empty());
	CHECK(make_resource(make_binary("[0,4]", 24))->get_armature_names().is_empty());
	CHECK(make_resource(make_binary("[0,4,4,4,8,4,12,4,16,4,4294967295,4]", 24))->get_armature_names().is_empty());

	for (const String json : { "{\"armature\": [ oops", "[\"armature\",\"frameRate\"]", "null", "{\"armature\": 1}" }) {
		CHECK(make_resource(to_bytes(json))->get_armature_names().is_empty());
		CHECK((json.begins_with("{\"armature\": 1") || make_resource(to_bytes(skeleton_json), json)->get_armature_names().is_empty()));
	}
	ERR_PRINT_ON;
	flush();
}

TEST_CASE("[SceneTree][DragonBones] Reject damaged binary data") {
	const String offsets = "[0,24,24,4,28,4,32,4,36,4,40,24]";
	const String mesh = R"(,"slot":[{"name":"s","parent":"root"}],"skin":[{"slot":[{"name":"s","display":[{"name":"m","type":"mesh","offset":%d}]}]}])";
	const String animation = R"(,"animation":[{"name":"a","duration":4,"offset":[0,0,0],"action":%d}])";
	auto load = [&](const String &p_content, int p_offset, const Vector<int> &p_values = {}) {
		PackedByteArray file = make_binary(offsets, 64, vformat(p_content, p_offset));
		for (int i = 0; i < p_values.size(); i++) {
			encode_uint16(p_values[i], file.ptrw() + file.size() - 24 + i * 2); // The timelines.
		}
		return make_resource(file)->get_armature_names().size();
	};
	CHECK(load(mesh, 0) == 1);
	CHECK(load(animation, 0, { 100, 0, 1, 0, 0, 0 }) == 1);
	CHECK(load(animation, 0, { 100, 0, 2, 0, 0, 0, 0 }) == 1);

	ERR_PRINT_OFF;
	CHECK(load(mesh, 10) == 0);
	CHECK(load(mesh, 2147483647) == 0);
	CHECK(load(animation, 0) == 0); // Without keyframes.
	CHECK(load(animation, 0, { 100, 0, 1, 0, 0, 1 }) == 0);
	CHECK(load(animation, 0, { 100, 0, 8, 0, 0 }) == 0);
	CHECK(load(animation, 12) == 0);
	CHECK(load(animation, 2147483647) == 0);
	CHECK(make_resource(to_bytes(String(skeleton_json).replace_first("\"duration\":24", "\"duration\":2147483648")))->get_armature_names().is_empty());
	ERR_PRINT_ON;
	flush();
}

TEST_CASE("[SceneTree][DragonBones] A child armature stays while its slot shows something else") {
	Ref<DragonBonesResource> res = make_resource(to_bytes(skeleton_json));
	DragonBonesFactory *factory = DragonBonesFactory::get_singleton();
	Ref<DragonBonesArmatureRef> body = factory->build_armature("Main", res->get_data_name());
	Ref<DragonBonesArmatureRef> sword = factory->build_armature("Weapon", res->get_data_name());
	Ref<DragonBonesSlotRef> slot = body->get_slot("hand");
	slot->set_child_armature(sword);
	slot->set_display_index(-1);
	body->advance_time(0.1);
	sword->dispose_armature();
	CHECK_MESSAGE(sword->is_valid(), "It is still in the slot.");
	sword.unref();
	flush();
	slot->set_display_index(0);
	body->advance_time(0.1);
	CHECK(slot->get_child_armature().is_valid());
	body.unref();
	slot.unref();
	flush();
}

TEST_CASE("[SceneTree][DragonBones] Change a bone mask during a fade") {
	Ref<DragonBonesResource> res = make_resource(to_bytes(skeleton_json));
	DragonBonesArmature *node = memnew(DragonBonesArmature);
	node->set_resource(res);
	node->set_armature_name("Weapon");
	Ref<DragonBonesAnimationStateRef> state = node->fade_in("idle", 1.0);
	node->advance(0.1);
	state->add_bone_mask("nothing");
	node->advance(0.1);
	node->advance(1.0);
	flush();
	CHECK(state->is_fade_complete());
	memdelete(node);
	flush();
}

TEST_CASE("[SceneTree][DragonBones] Reject bad references") {
	const String bad[][2] = {
		{ R"("name":"hand","parent":"root")", R"("name":"hand","parent":"gone")" },
		{ R"("bone":[{"name":"root"}],"slot":[{"name":"hand")", R"("bone":[{"name":"root","parent":"root"}],"slot":[{"name":"hand")" },
		{ R"({"name":"img","type":"image"})", R"({"name":"Main","type":"armature"})" },
	};
	for (const auto &change : bad) {
		const String json = String(skeleton_json).replace_first(change[0], change[1]);
		REQUIRE(json != skeleton_json);
		ERR_PRINT_OFF;
		CHECK(make_resource(to_bytes(json))->get_armature_names().is_empty());
		ERR_PRINT_ON;
	}
	// Numbers as Godot writes them.
	Ref<DragonBonesResource> res = make_resource(to_bytes(String(skeleton_json).replace("24", "24.0").replace("12,", "12.0,")));
	DragonBonesArmature *node = memnew(DragonBonesArmature);
	node->set_resource(res);
	node->set_armature_name("Main");
	node->play("move");
	node->advance(0.25);
	CHECK(node->get_bone_transform("root").get_origin().x == doctest::Approx(5.0));
	memdelete(node);
	flush();
}

} // namespace TestDragonBones
