/**************************************************************************/
/*  dragonbones_adapter.h                                                 */
/**************************************************************************/
/*                         This file is part of:                          */
/*                            BLAZIUM ENGINE                              */
/*                        https://blazium.app                             */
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

// Bridges the DragonBones C++ runtime (thirdparty/dragonbones) to the
// RenderingServer. Every slot draws into its own canvas item, parented to
// the armature's root canvas item, so slot order, tint and blend modes map
// straight onto canvas item draw index, modulate and material.

#include "core/math/color.h"
#include "core/math/transform_2d.h"
#include "core/object/object_id.h"
#include "core/object/ref_counted.h"
#include "core/templates/hash_map.h"
#include "core/templates/local_vector.h"
#include "core/templates/rid.h"
#include "core/templates/vector.h"
#include "core/variant/callable.h"
#include "scene/resources/texture.h"
#include "servers/rendering/rendering_server_enums.h"

#include <set>

// The DragonBones runtime and its bundled RapidJSON aren't warning-clean
// with `warnings=extra`, so silence them for the thirdparty headers only.
GODOT_GCC_WARNING_PUSH
GODOT_GCC_WARNING_IGNORE("-Wpragmas")
GODOT_GCC_WARNING_IGNORE("-Wclass-memaccess")
GODOT_GCC_WARNING_IGNORE("-Wdeprecated-declarations")
GODOT_GCC_WARNING_IGNORE("-Wnon-virtual-dtor")
GODOT_GCC_WARNING_IGNORE("-Wreorder")
GODOT_GCC_WARNING_IGNORE("-Wshadow")
GODOT_GCC_WARNING_IGNORE("-Wtemplate-body")
GODOT_GCC_WARNING_IGNORE("-Wvirtual-inheritance")
GODOT_CLANG_WARNING_PUSH
GODOT_CLANG_WARNING_IGNORE("-Wunknown-warning-option")
GODOT_CLANG_WARNING_IGNORE("-Wdeprecated-declarations")
GODOT_CLANG_WARNING_IGNORE("-Wnon-virtual-dtor")
GODOT_CLANG_WARNING_IGNORE("-Wnontrivial-memaccess")
GODOT_CLANG_WARNING_IGNORE("-Wreorder-ctor")
GODOT_CLANG_WARNING_IGNORE("-Wshadow-field-in-constructor")
GODOT_CLANG_WARNING_IGNORE("-Wunused-local-typedef") // RapidJSON's static asserts under clang-cl.
GODOT_MSVC_WARNING_PUSH
GODOT_MSVC_WARNING_IGNORE(4996) // std::iterator is deprecated in C++17.
#include <dragonBones/DragonBonesHeaders.h>
GODOT_MSVC_WARNING_POP
GODOT_CLANG_WARNING_POP
GODOT_GCC_WARNING_POP

class Material;
class DragonBonesArmatureRef;

namespace dragonBones {

// A drawable piece of an armature: one canvas item.
class BlzNode {
public:
	RID canvas_item;
	bool is_armature = false;
	bool visible = true;
	Transform2D xform;

	BlzNode();
	virtual ~BlzNode();

	void set_parent(RID p_parent);
	void set_visible(bool p_visible);
	void set_modulate(const Color &p_color);
	void set_draw_index(int p_index);
	void set_material(RID p_material);
	void set_texture_filter(RSE::CanvasItemTextureFilter p_filter);
	void set_texture_repeat(RSE::CanvasItemTextureRepeat p_repeat);
	void set_interpolated(bool p_interpolated);
	void set_transform(const Transform2D &p_xform);
};

// A slot's image or mesh.
class BlzDisplay : public BlzNode {
public:
	Vector<Vector2> points;
	Vector<Vector2> uvs;
	Vector<int> indices;
	RID texture;

	// Images draw as textured rectangles, which the renderer batches; meshes
	// draw as triangles. An image still fills `points` (its four corners), as
	// the bounds are computed from them.
	bool is_rect = false;
	bool rect_transposed = false; // The atlas stores the image rotated.
	Rect2 rect_source; // In texture pixels.

	void redraw();
};

class BlzTextureData : public TextureData {
	BIND_CLASS_TYPE_A(BlzTextureData);

public:
	Texture2D *texture = nullptr;

protected:
	void _onClear() override {
		TextureData::_onClear();
		texture = nullptr;
	}
};

class BlzTextureAtlasData : public TextureAtlasData {
	BIND_CLASS_TYPE_B(BlzTextureAtlasData);

	// Keeps the texture alive as long as the atlas, which can outlive the
	// resource it was loaded from (see BlzFactory::retain_data).
	Ref<Texture2D> render_texture;

public:
	BlzTextureAtlasData() { _onClear(); }
	~BlzTextureAtlasData() { _onClear(); }

	TextureData *createTexture() const override;
	void set_render_texture(Texture2D *p_texture);

protected:
	void _onClear() override {
		TextureAtlasData::_onClear();
		render_texture.unref();
	}
};

class BlzArmatureProxy : public BlzNode, public IArmatureProxy {
	Armature *armature = nullptr;
	std::map<std::string, std::vector<std::function<void(EventObject *)>>> native_listeners;
	// The parsed data this armature points into.
	std::set<std::string> used_data;

public:
	// The DragonBonesArmature node that owns this armature (root armatures only).
	ObjectID node_id;
	// The script-side handle, created on demand.
	ObjectID ref_id;
	// Built by the script factory without a node; disposed with its last handle.
	bool orphan = false;
	// Waiting to return to its pool.
	bool disposed = false;
	// The slot whose display list holds this armature. Unlike
	// Armature::getParent(), also set while the slot shows another display.
	Slot *holder = nullptr;
	// Canvas item settings of the node, applied to every slot.
	RSE::CanvasItemTextureFilter texture_filter = RSE::CANVAS_ITEM_TEXTURE_FILTER_DEFAULT;
	RSE::CanvasItemTextureRepeat texture_repeat = RSE::CANVAS_ITEM_TEXTURE_REPEAT_DEFAULT;
	bool interpolated = true;
	// Listeners added from scripts (addEventListener / add_event_listener).
	HashMap<String, LocalVector<Callable>> script_listeners;

	BlzArmatureProxy() { is_armature = true; }

	bool hasDBEventListener(const std::string &p_type) const override { return true; }
	void addDBEventListener(const std::string &p_type, const std::function<void(EventObject *)> &p_listener) override;
	void removeDBEventListener(const std::string &p_type, const std::function<void(EventObject *)> &p_listener) override;
	void dispatchDBEvent(const std::string &p_type, EventObject *p_value) override;

	void dbInit(Armature *p_armature) override { armature = p_armature; }
	void dbClear() override;
	void dbUpdate() override {}
	void dispose(bool p_dispose_proxy) override;

	Armature *getArmature() const override { return armature; }
	Animation *getAnimation() const override { return armature ? armature->getAnimation() : nullptr; }

	// Keeps the data registered as p_name loaded while this armature lives.
	void use_data(const std::string &p_name);
	// The same for this armature and every armature in its slots.
	void use_data_recursive(const std::string &p_name);
	// Applies the canvas item settings to this armature and its children.
	void apply_canvas_settings();
	void inherit_canvas_settings(const BlzArmatureProxy *p_parent);

	// Disposes the armature (once) and empties its script handle.
	void dispose_armature();
	// Whether this armature or one that contains it was disposed.
	bool is_disposed() const;
	// Whether a slot of p_armature, at any depth, holds this armature.
	bool is_inside(const Armature *p_armature) const;

	bool has_ref() const;
	// Returns (creating if needed) the scripting handle of this armature.
	Ref<DragonBonesArmatureRef> get_ref();
};

class BlzSlot : public Slot {
	BIND_CLASS_TYPE_A(BlzSlot);

	float texture_scale = 1.0f;
	BlzNode *render_display = nullptr;

public:
	// Guards against display lists of an absurd size.
	static constexpr int MAX_DISPLAYS = 65536;

	void _updateVisible() override;
	void _updateBlendMode() override;
	void _updateColor() override;

	BlzNode *get_render_display() const { return render_display; }
	BlzNode *get_own_display() const { return static_cast<BlzNode *>(_rawDisplay); }

	// Like Slot::setChildArmature(), but an armature that scripts still have a
	// handle to is detached instead of disposed, so it can be shown again.
	void replace_child_armature(Armature *p_armature);
	// Brings globalTransformMatrix up to date for slots that the runtime skips
	// because they show nothing or a skinned mesh.
	void update_hidden_transform();

protected:
	void _onClear() override;
	void _initDisplay(void *p_value, bool p_is_retain) override {}
	void _disposeDisplay(void *p_value, bool p_is_release) override;
	void _onUpdateDisplay() override;
	void _addDisplay() override;
	void _replaceDisplay(void *p_value, bool p_is_armature_display) override;
	void _removeDisplay() override;
	void _updateZOrder() override;
	void _updateFrame() override;
	void _updateMesh() override;
	void _updateTransform() override;
	void _identityTransform() override;
};

class BlzFactory : public BaseFactory, public IEventDispatcher {
	static BlzFactory *singleton;
	DragonBones *dragon_bones_instance = nullptr;
	bool flush_queued = false;
	std::set<std::string> pending_data_removal;
	// How many armatures point into each data set.
	std::map<std::string, int> data_users;
	// Atlases that a data set's displays point into, besides its own.
	std::map<std::string, std::set<std::string>> data_atlases;

public:
	static BlzFactory *get_singleton() { return singleton; }
	static void create();
	static void destroy();

	BlzFactory();
	~BlzFactory();

	// IEventDispatcher (sound events of every armature).
	bool hasDBEventListener(const std::string &p_type) const override { return false; }
	void dispatchDBEvent(const std::string &p_type, EventObject *p_value) override {}
	void addDBEventListener(const std::string &p_type, const std::function<void(EventObject *)> &p_listener) override {}
	void removeDBEventListener(const std::string &p_type, const std::function<void(EventObject *)> &p_listener) override {}

	DragonBones *get_dragon_bones() const { return dragon_bones_instance; }

	// DragonBones dispatches buffered events and returns disposed objects to
	// their pools in DragonBones::advanceTime. Armatures advance on their own
	// node clocks, so this runs once per frame (deferred) to do that work.
	void queue_flush();
	void flush();
	// Removes parsed data once no armature uses it anymore.
	void queue_remove_data(const std::string &p_name);
	void retain_data(const std::string &p_name);
	void release_data(const std::string &p_name);
	// The name p_data is registered under, or an empty string.
	std::string find_data_name(const DragonBonesData *p_data) const;

	DragonBonesData *parse_skeleton(const char *p_data, const std::string &p_name, float p_scale);
	TextureAtlasData *parse_atlas(const char *p_json, Texture2D *p_texture, const std::string &p_name, float p_scale);

	// Like BaseFactory::replaceAnimation(), but finds the data of nested
	// armatures by the name it is registered under.
	void replace_animation(Armature *p_armature, ArmatureData *p_data, bool p_replace_all);

	static Ref<Material> get_blend_material(BlendMode p_mode);
	static void free_blend_materials();

protected:
	TextureAtlasData *_buildTextureAtlasData(TextureAtlasData *p_data, void *p_texture) const override;
	Armature *_buildArmature(const BuildArmaturePackage &p_package) const override;
	Armature *_buildChildArmature(const BuildArmaturePackage *p_package, Slot *p_slot, DisplayData *p_display) const override;
	Slot *_buildSlot(const BuildArmaturePackage &p_package, const SlotData *p_slot_data, Armature *p_armature) const override;
};

} // namespace dragonBones
