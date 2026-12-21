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

// The DragonBones runtime and its bundled RapidJSON aren't warning-clean
// with `warnings=extra`, so silence them for the thirdparty headers only.
GODOT_GCC_WARNING_PUSH
GODOT_GCC_WARNING_IGNORE("-Wpragmas")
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
GODOT_CLANG_WARNING_IGNORE("-Wreorder-ctor")
GODOT_CLANG_WARNING_IGNORE("-Wshadow-field-in-constructor")
GODOT_CLANG_WARNING_IGNORE("-Wunused-local-typedef") // RapidJSON's static asserts under clang-cl.
GODOT_MSVC_WARNING_PUSH
GODOT_MSVC_WARNING_IGNORE(4996) // std::iterator is deprecated in C++17.
#include <dragonBones/DragonBonesHeaders.h>
GODOT_MSVC_WARNING_POP
GODOT_CLANG_WARNING_POP
GODOT_GCC_WARNING_POP

class Texture2D;
class CanvasItemMaterial;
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

	Texture2D *render_texture = nullptr;

public:
	BlzTextureAtlasData() { _onClear(); }
	~BlzTextureAtlasData() { _onClear(); }

	TextureData *createTexture() const override;
	Texture2D *get_render_texture() const { return render_texture; }
	void set_render_texture(Texture2D *p_texture);

protected:
	void _onClear() override {
		TextureAtlasData::_onClear();
		render_texture = nullptr;
	}
};

class BlzArmatureProxy : public BlzNode, public IArmatureProxy {
	Armature *armature = nullptr;
	std::map<std::string, std::vector<std::function<void(EventObject *)>>> native_listeners;

public:
	// The DragonBonesArmature node that owns this armature (root armatures only).
	ObjectID node_id;
	// The script-side handle, created on demand.
	ObjectID ref_id;
	// Built by the script factory without a node; disposed with its last handle.
	bool orphan = false;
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

	// Returns (creating if needed) the scripting handle of this armature.
	Ref<DragonBonesArmatureRef> get_ref();
};

class BlzSlot : public Slot {
	BIND_CLASS_TYPE_A(BlzSlot);

	float texture_scale = 1.0f;
	BlzNode *render_display = nullptr;

public:
	void _updateVisible() override;
	void _updateBlendMode() override;
	void _updateColor() override;

	BlzNode *get_render_display() const { return render_display; }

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
	std::vector<std::string> pending_data_removal;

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
	// Removes parsed data after the armatures using it are gone.
	void queue_remove_data(const std::string &p_name);

	DragonBonesData *parse_skeleton(const char *p_data, const std::string &p_name, float p_scale);
	TextureAtlasData *parse_atlas(const char *p_json, Texture2D *p_texture, const std::string &p_name, float p_scale);

	static Ref<CanvasItemMaterial> get_blend_material(BlendMode p_mode);
	static void free_blend_materials();

protected:
	TextureAtlasData *_buildTextureAtlasData(TextureAtlasData *p_data, void *p_texture) const override;
	Armature *_buildArmature(const BuildArmaturePackage &p_package) const override;
	Slot *_buildSlot(const BuildArmaturePackage &p_package, const SlotData *p_slot_data, Armature *p_armature) const override;
};

} // namespace dragonBones
