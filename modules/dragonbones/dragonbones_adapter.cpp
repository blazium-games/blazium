/**************************************************************************/
/*  dragonbones_adapter.cpp                                               */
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

#include "dragonbones_adapter.h"

#include "dragonbones_armature.h"
#include "dragonbones_refs.h"

#include "core/object/callable_mp.h"
#include "core/object/object.h"
#include "scene/resources/atlas_texture.h"
#include "scene/resources/canvas_item_material.h"
#include "scene/resources/material.h"
#include "scene/resources/shader.h"
#include "scene/resources/texture.h"
#include "servers/rendering/rendering_server.h"

void dragonBonesAssertFailed(const char *p_condition, const char *p_file, int p_line) {
	_err_print_error("DragonBones", p_file, p_line, p_condition, "The DragonBones runtime got unexpected data.");
}

namespace dragonBones {

// BlzNode

BlzNode::BlzNode() {
	canvas_item = RS::get_singleton()->canvas_item_create();
}

BlzNode::~BlzNode() {
	if (canvas_item.is_valid() && RS::get_singleton()) {
		RS::get_singleton()->free_rid(canvas_item);
	}
}

void BlzNode::set_parent(RID p_parent) {
	RS::get_singleton()->canvas_item_set_parent(canvas_item, p_parent);
}

void BlzNode::set_visible(bool p_visible) {
	visible = p_visible;
	RS::get_singleton()->canvas_item_set_visible(canvas_item, p_visible);
}

void BlzNode::set_modulate(const Color &p_color) {
	RS::get_singleton()->canvas_item_set_modulate(canvas_item, p_color);
}

void BlzNode::set_draw_index(int p_index) {
	RS::get_singleton()->canvas_item_set_draw_index(canvas_item, p_index);
}

void BlzNode::set_material(RID p_material) {
	RS::get_singleton()->canvas_item_set_material(canvas_item, p_material);
}

void BlzNode::set_texture_filter(RSE::CanvasItemTextureFilter p_filter) {
	RS::get_singleton()->canvas_item_set_default_texture_filter(canvas_item, p_filter);
}

void BlzNode::set_texture_repeat(RSE::CanvasItemTextureRepeat p_repeat) {
	RS::get_singleton()->canvas_item_set_default_texture_repeat(canvas_item, p_repeat);
}

void BlzNode::set_interpolated(bool p_interpolated) {
	RS::get_singleton()->canvas_item_set_interpolated(canvas_item, p_interpolated);
}

void BlzNode::set_transform(const Transform2D &p_xform) {
	xform = p_xform;
	RS::get_singleton()->canvas_item_set_transform(canvas_item, p_xform);
}

// BlzDisplay

void BlzDisplay::redraw() {
	RenderingServer *rs = RS::get_singleton();
	rs->canvas_item_clear(canvas_item);
	if (points.is_empty() || !texture.is_valid()) {
		return;
	}
	if (is_rect) {
		// The renderer swaps the destination size of transposed rectangles, and
		// a rotated image also runs bottom to top in the atlas: flip it (the
		// negative source height).
		const Vector2 size = points[3];
		if (rect_transposed) {
			rs->canvas_item_add_texture_rect_region(canvas_item, Rect2(0, 0, size.y, size.x), texture, Rect2(rect_source.position, Size2(rect_source.size.x, -rect_source.size.y)), Color(1, 1, 1, 1), true, false);
		} else {
			rs->canvas_item_add_texture_rect_region(canvas_item, Rect2(Point2(), size), texture, rect_source, Color(1, 1, 1, 1), false, false);
		}
		return;
	}
	if (indices.is_empty()) {
		return;
	}
	static const Vector<Color> white = { Color(1, 1, 1, 1) };
	rs->canvas_item_add_triangle_array(canvas_item, indices, points, white, uvs, Vector<int>(), Vector<float>(), texture);
}

// Texture atlas

TextureData *BlzTextureAtlasData::createTexture() const {
	return BaseObject::borrowObject<BlzTextureData>();
}

void BlzTextureAtlasData::set_render_texture(Texture2D *p_texture) {
	if (render_texture.ptr() == p_texture) {
		return;
	}
	render_texture = Ref<Texture2D>(p_texture);
	if (render_texture.is_null()) {
		return;
	}
	if (width == 0 || height == 0) {
		width = render_texture->get_width();
		height = render_texture->get_height();
	}
	for (const auto &pair : textures) {
		BlzTextureData *td = static_cast<BlzTextureData *>(pair.second);
		if (td->texture == nullptr) {
			// The region is the rectangle the image covers in the atlas, so an
			// image stored rotated is region.height wide.
			td->texture = render_texture.ptr();
		}
	}
}

// Armature proxy

void BlzArmatureProxy::addDBEventListener(const std::string &p_type, const std::function<void(EventObject *)> &p_listener) {
	native_listeners[p_type].push_back(p_listener);
}

void BlzArmatureProxy::removeDBEventListener(const std::string &p_type, const std::function<void(EventObject *)> &p_listener) {
	// std::function has no identity; native listeners are removed by type.
	native_listeners.erase(p_type);
}

void BlzArmatureProxy::dispatchDBEvent(const std::string &p_type, EventObject *p_value) {
	const auto native = native_listeners.find(p_type);
	if (native != native_listeners.end()) {
		const std::vector<std::function<void(EventObject *)>> copy = native->second;
		for (const auto &listener : copy) {
			listener(p_value);
		}
	}

	const String type = String::utf8(p_type.c_str());
	if (is_disposed()) {
		return;
	}
	// A listener can free the node, and this proxy too.
	const ObjectID id = node_id;
	DragonBonesArmature *node = Object::cast_to<DragonBonesArmature>(ObjectDB::get_instance(id));
	const LocalVector<Callable> *listeners = script_listeners.getptr(type);
	if (!node && (!listeners || listeners->is_empty())) {
		return;
	}

	Ref<DragonBonesEvent> event = DragonBonesEvent::from(p_value);
	if (listeners) {
		dragonbones_call_listeners(*listeners, event);
		node = Object::cast_to<DragonBonesArmature>(ObjectDB::get_instance(id));
	}
	if (node) {
		node->_dispatch_event(type, event);
	}
}

void BlzArmatureProxy::dbClear() {
	if (DragonBonesArmatureRef *ref = Object::cast_to<DragonBonesArmatureRef>(ObjectDB::get_instance(ref_id))) {
		ref->armature = nullptr;
	}
	armature = nullptr;
	if (BlzFactory *factory = BlzFactory::get_singleton()) {
		for (const std::string &name : used_data) {
			factory->release_data(name);
		}
	}
	// Armature::_onClear drops its pointer to the proxy right after this.
	delete this;
}

void BlzArmatureProxy::dispose(bool p_dispose_proxy) {
	dispose_armature();
}

void BlzArmatureProxy::dispose_armature() {
	if (!armature || disposed) {
		return;
	}
	disposed = true;
	if (DragonBonesArmatureRef *ref = Object::cast_to<DragonBonesArmatureRef>(ObjectDB::get_instance(ref_id))) {
		ref->armature = nullptr;
	}
	ref_id = ObjectID();
	armature->dispose();
	if (BlzFactory *factory = BlzFactory::get_singleton()) {
		factory->queue_flush();
	}
}

bool BlzArmatureProxy::is_disposed() const {
	return disposed || (holder && static_cast<BlzArmatureProxy *>(static_cast<BlzNode *>(holder->getArmature()->getDisplay()))->is_disposed());
}

bool BlzArmatureProxy::is_inside(const Armature *p_armature) const {
	return holder && (holder->getArmature() == p_armature || static_cast<BlzArmatureProxy *>(static_cast<BlzNode *>(holder->getArmature()->getDisplay()))->is_inside(p_armature));
}

void BlzArmatureProxy::use_data(const std::string &p_name) {
	if (!p_name.empty() && used_data.insert(p_name).second) {
		BlzFactory::get_singleton()->retain_data(p_name);
	}
}

static BlzArmatureProxy *_proxy_of(Armature *p_armature) {
	return static_cast<BlzArmatureProxy *>(static_cast<BlzNode *>(p_armature->getDisplay()));
}

void BlzArmatureProxy::use_data_recursive(const std::string &p_name) {
	use_data(p_name);
	for (Slot *slot : armature->getSlots()) {
		for (const auto &display : slot->getDisplayList()) {
			if (display.first != nullptr && display.second == DisplayType::Armature) {
				_proxy_of(static_cast<Armature *>(display.first))->use_data_recursive(p_name);
			}
		}
	}
}

void BlzArmatureProxy::apply_canvas_settings() {
	set_interpolated(interpolated);
	for (Slot *slot : armature->getSlots()) {
		BlzNode *display = static_cast<BlzSlot *>(slot)->get_own_display();
		display->set_texture_filter(texture_filter);
		display->set_texture_repeat(texture_repeat);
		display->set_interpolated(interpolated);
		// Armatures that aren't shown now get the settings when they are.
		if (Armature *child = slot->getChildArmature()) {
			_proxy_of(child)->inherit_canvas_settings(this);
		}
	}
}

void BlzArmatureProxy::inherit_canvas_settings(const BlzArmatureProxy *p_parent) {
	texture_filter = p_parent->texture_filter;
	texture_repeat = p_parent->texture_repeat;
	interpolated = p_parent->interpolated;
	apply_canvas_settings();
}

bool BlzArmatureProxy::has_ref() const {
	return ref_id.is_valid() && ObjectDB::get_instance(ref_id) != nullptr;
}

Ref<DragonBonesArmatureRef> BlzArmatureProxy::get_ref() {
	if (DragonBonesArmatureRef *existing = Object::cast_to<DragonBonesArmatureRef>(ObjectDB::get_instance(ref_id))) {
		return Ref<DragonBonesArmatureRef>(existing);
	}
	Ref<DragonBonesArmatureRef> ref;
	ref.instantiate();
	ref->armature = armature;
	ref_id = ref->get_instance_id();
	return ref;
}

// Slot

void BlzSlot::_onClear() {
	Slot::_onClear();
	texture_scale = 1.0f;
	render_display = nullptr;
}

void BlzSlot::_disposeDisplay(void *p_value, bool p_is_release) {
	if (!p_is_release && p_value) {
		delete static_cast<BlzNode *>(p_value);
	}
}

void BlzSlot::_onUpdateDisplay() {
	render_display = static_cast<BlzNode *>(_display != nullptr ? _display : _rawDisplay);
}

void BlzSlot::_addDisplay() {
	render_display->set_parent(_proxy_of(_armature)->canvas_item);
	render_display->set_draw_index(_zOrder);
}

void BlzSlot::_replaceDisplay(void *p_value, bool p_is_armature_display) {
	BlzNode *prev = static_cast<BlzNode *>(p_value);
	if (prev) {
		prev->set_parent(RID());
	}
	const BlzArmatureProxy *proxy = _proxy_of(_armature);
	render_display->set_parent(proxy->canvas_item);
	render_display->set_draw_index(_zOrder);
	if (_childArmature) {
		_proxy_of(_childArmature)->inherit_canvas_settings(proxy);
	}
	texture_scale = 1.0f;
}

void BlzSlot::replace_child_armature(Armature *p_armature) {
	if (_childArmature == p_armature) {
		return;
	}
	if (_displayIndex < 0) {
		if (!_displayList.empty()) {
			return; // The slot is hidden, as in Slot::setDisplay().
		}
		_displayIndex = 0;
	}
	ERR_FAIL_COND_MSG(_displayIndex >= MAX_DISPLAYS, "DragonBones: the slot's display index is out of range.");

	Armature *previous = nullptr;
	std::vector<std::pair<void *, DisplayType>> list = _displayList;
	if (list.size() <= (std::size_t)_displayIndex) {
		list.resize(_displayIndex + 1, std::make_pair(nullptr, DisplayType::Image));
	} else if (list[_displayIndex].second == DisplayType::Armature) {
		previous = static_cast<Armature *>(list[_displayIndex].first);
	}
	list[_displayIndex] = std::make_pair(static_cast<void *>(p_armature), DisplayType::Armature);
	if (p_armature) {
		_proxy_of(p_armature)->holder = this;
	}
	if (_setDisplayList(list)) {
		update(-1);
	}

	if (!previous || std::find(_displayList.cbegin(), _displayList.cend(), std::make_pair(static_cast<void *>(previous), DisplayType::Armature)) != _displayList.cend()) {
		return;
	}
	BlzArmatureProxy *proxy = _proxy_of(previous);
	proxy->holder = nullptr;
	if (proxy->has_ref()) {
		proxy->orphan = true; // Now it goes with its last handle.
	} else {
		proxy->dispose_armature();
	}
}

void BlzSlot::update_hidden_transform() {
	const bool skinned = _deformVertices != nullptr && _deformVertices->verticesData != nullptr && _deformVertices->verticesData->weight != nullptr;
	if (_display == nullptr || (skinned && _display == _meshDisplay)) {
		updateTransformAndMatrix();
	}
}

void BlzSlot::_removeDisplay() {
	if (render_display) {
		render_display->set_parent(RID());
	}
}

void BlzSlot::_updateZOrder() {
	render_display->set_draw_index(_zOrder);
}

void BlzSlot::_updateVisible() {
	render_display->set_visible(_parent->getVisible() && _visible);
}

void BlzSlot::_updateBlendMode() {
	if (_childArmature) {
		for (Slot *slot : _childArmature->getSlots()) {
			slot->_blendMode = _blendMode;
			slot->_updateBlendMode();
		}
		return;
	}
	if (render_display) {
		Ref<Material> mat = BlzFactory::get_blend_material(_blendMode);
		render_display->set_material(mat.is_valid() ? mat->get_rid() : RID());
	}
}

void BlzSlot::_updateColor() {
	if (render_display) {
		render_display->set_modulate(Color(_colorTransform.redMultiplier, _colorTransform.greenMultiplier, _colorTransform.blueMultiplier, _colorTransform.alphaMultiplier));
	}
}

// A position in the atlas, in the units of its description.
static Vector2 _atlas_position(const BlzTextureData *p_td, float p_u, float p_v) {
	const Rectangle &r = p_td->region;
	if (p_td->rotated) {
		return Vector2(r.x + (1.0f - p_v) * r.width, r.y + p_u * r.height);
	}
	return Vector2(r.x + p_u * r.width, r.y + p_v * r.height);
}

// The part of the texture that is actually drawn from (the whole texture that
// r_size gets the size of) that p_texture covers.
static Rect2 _texture_area(const Texture2D *p_texture, Vector2 &r_size) {
	Rect2 area(Point2(), p_texture->get_size());
	r_size = area.size;
	const Texture2D *texture = p_texture;
	Ref<Texture2D> parent;
	while (const AtlasTexture *atlas = Object::cast_to<AtlasTexture>(texture)) {
		parent = atlas->get_atlas();
		if (parent.is_null()) {
			break;
		}
		area.position += atlas->get_region().position - atlas->get_margin().position;
		texture = parent.ptr();
		r_size = texture->get_size();
	}
	return area;
}

void BlzSlot::_updateFrame() {
	const VerticesData *vertices_data = (_deformVertices != nullptr && _display == _meshDisplay) ? _deformVertices->verticesData : nullptr;
	BlzTextureData *td = static_cast<BlzTextureData *>(_textureData);
	if (render_display == nullptr || render_display->is_armature) {
		return;
	}
	BlzDisplay *display = static_cast<BlzDisplay *>(render_display);

	if (_displayIndex >= 0 && _display != nullptr && td != nullptr && td->texture != nullptr) {
		const BlzTextureAtlasData *atlas = static_cast<const BlzTextureAtlasData *>(td->parent);
		const float atlas_w = atlas->width > 0 ? float(atlas->width) : float(td->texture->get_width());
		const float atlas_h = atlas->height > 0 ? float(atlas->height) : float(td->texture->get_height());
		display->texture = td->texture->get_rid();
		// The atlas description may be for another size than the texture, and
		// the texture may be a part of a larger one.
		Vector2 full_size;
		const Rect2 area = _texture_area(td->texture, full_size);
		const Vector2 to_pixels = area.size / Vector2(atlas_w, atlas_h);

		display->is_rect = vertices_data == nullptr;
		if (vertices_data != nullptr) { // Mesh.
			const DragonBonesData *data = vertices_data->data;
			const int16_t *int_array = data->intArray;
			const float *float_array = data->floatArray;
			const unsigned vertex_count = int_array[vertices_data->offset + (unsigned)BinaryOffset::MeshVertexCount];
			const unsigned triangle_count = int_array[vertices_data->offset + (unsigned)BinaryOffset::MeshTriangleCount];
			int vertex_offset = int_array[vertices_data->offset + (unsigned)BinaryOffset::MeshFloatOffset];
			if (vertex_offset < 0) {
				vertex_offset += 65536;
			}
			const unsigned uv_offset = vertex_offset + vertex_count * 2;
			const float scale = _armature->_armatureData->scale;

			display->points.resize(vertex_count);
			display->uvs.resize(vertex_count);
			Vector2 *pw = display->points.ptrw();
			Vector2 *uw = display->uvs.ptrw();
			for (unsigned i = 0; i < vertex_count; i++) {
				pw[i] = Vector2(float_array[vertex_offset + i * 2] * scale, float_array[vertex_offset + i * 2 + 1] * scale);
				uw[i] = (area.position + _atlas_position(td, float_array[uv_offset + i * 2], float_array[uv_offset + i * 2 + 1]) * to_pixels) / full_size;
			}
			display->indices.resize(triangle_count * 3);
			int *iw = display->indices.ptrw();
			for (unsigned i = 0; i < triangle_count * 3; i++) {
				iw[i] = int_array[vertices_data->offset + (unsigned)BinaryOffset::MeshVertexIndices + i];
			}
			texture_scale = 1.0f;
			if (vertices_data->weight != nullptr) {
				_identityTransform();
			}
		} else { // Image.
			texture_scale = td->parent->scale * _armature->_armatureData->scale;
			// Size of the image as authored (the atlas may store it rotated).
			const float w = td->rotated ? td->region.height : td->region.width;
			const float h = td->rotated ? td->region.width : td->region.height;
			display->points = { Vector2(0, 0), Vector2(0, h), Vector2(w, 0), Vector2(w, h) };
			display->uvs.clear();
			display->indices.clear();
			display->rect_transposed = td->rotated;
			display->rect_source = Rect2(area.position + Point2(td->region.x, td->region.y) * to_pixels, Size2(td->region.width, td->region.height) * to_pixels);
		}
		display->redraw();
		_visibleDirty = true;
		_blendModeDirty = true;
		_colorDirty = true;
		return;
	}

	display->points.clear();
	display->redraw();
	display->set_visible(false);
}

void BlzSlot::_updateMesh() {
	if (render_display == nullptr || render_display->is_armature) {
		return;
	}
	const float scale = _armature->_armatureData->scale;
	const std::vector<float> &deform = _deformVertices->vertices;
	const std::vector<Bone *> &bones = _deformVertices->bones;
	const VerticesData *vertices_data = _deformVertices->verticesData;
	if (vertices_data == nullptr) {
		return;
	}
	const WeightData *weight_data = vertices_data->weight;
	const bool has_ffd = !deform.empty();
	BlzDisplay *display = static_cast<BlzDisplay *>(render_display);

	const DragonBonesData *data = vertices_data->data;
	const int16_t *int_array = data->intArray;
	const float *float_array = data->floatArray;
	const unsigned vertex_count = int_array[vertices_data->offset + (unsigned)BinaryOffset::MeshVertexCount];
	if ((unsigned)display->points.size() != vertex_count) {
		return;
	}
	Vector2 *pw = display->points.ptrw();

	if (weight_data != nullptr) {
		int weight_float_offset = int_array[weight_data->offset + (unsigned)BinaryOffset::WeigthFloatOffset];
		if (weight_float_offset < 0) {
			weight_float_offset += 65536;
		}
		std::size_t iB = weight_data->offset + (unsigned)BinaryOffset::WeigthBoneIndices + bones.size();
		std::size_t iV = (std::size_t)weight_float_offset;
		std::size_t iF = 0;
		for (unsigned i = 0; i < vertex_count; i++) {
			const unsigned bone_count = (unsigned)int_array[iB++];
			float xg = 0.0f, yg = 0.0f;
			for (unsigned j = 0; j < bone_count; j++) {
				const unsigned bone_index = (unsigned)int_array[iB++];
				const Bone *bone = bones[bone_index];
				const float weight = float_array[iV++];
				float xl = float_array[iV++] * scale;
				float yl = float_array[iV++] * scale;
				if (has_ffd) {
					xl += deform[iF++];
					yl += deform[iF++];
				}
				if (bone != nullptr) { // An armature that shows a mesh of another one may lack it.
					const Matrix &m = bone->globalTransformMatrix;
					xg += (m.a * xl + m.c * yl + m.tx) * weight;
					yg += (m.b * xl + m.d * yl + m.ty) * weight;
				}
			}
			pw[i] = Vector2(xg, yg);
		}
	} else if (has_ffd) {
		int vertex_offset = int_array[vertices_data->offset + (unsigned)BinaryOffset::MeshFloatOffset];
		if (vertex_offset < 0) {
			vertex_offset += 65536;
		}
		for (unsigned i = 0; i < vertex_count; i++) {
			pw[i] = Vector2(float_array[vertex_offset + i * 2] * scale + deform[i * 2], float_array[vertex_offset + i * 2 + 1] * scale + deform[i * 2 + 1]);
		}
	}
	display->redraw();
}

void BlzSlot::_identityTransform() {
	if (render_display) {
		render_display->set_transform(Transform2D());
	}
}

void BlzSlot::_updateTransform() {
	if (!render_display) {
		return;
	}
	const Matrix &m = globalTransformMatrix;
	Vector2 pos(m.tx, m.ty);
	if (render_display == _rawDisplay || render_display == _meshDisplay) {
		pos.x -= m.a * _pivotX + m.c * _pivotY;
		pos.y -= m.b * _pivotX + m.d * _pivotY;
	}
	const float s = render_display->is_armature ? 1.0f : texture_scale;
	render_display->set_transform(Transform2D(m.a * s, m.b * s, m.c * s, m.d * s, pos.x, pos.y));
}

// Factory

BlzFactory *BlzFactory::singleton = nullptr;
static Ref<CanvasItemMaterial> blend_add;
static Ref<ShaderMaterial> blend_multiply;
static Ref<CanvasItemMaterial> blend_subtract;

void BlzFactory::create() {
	if (!singleton) {
		singleton = new BlzFactory();
	}
}

void BlzFactory::destroy() {
	if (singleton) {
		singleton->flush();
		delete singleton;
		singleton = nullptr;
	}
	BaseObject::clearPool();
	free_blend_materials();
}

BlzFactory::BlzFactory() {
	dragon_bones_instance = new DragonBones(this);
	_dragonBones = dragon_bones_instance;
	// Handles and events recognize recycled objects by their generation, so
	// pooled objects must stay in memory.
	BaseObject::setMaxCount(0, UINT32_MAX);
}

BlzFactory::~BlzFactory() {
	clear(true);
	_dragonBones = nullptr;
	delete dragon_bones_instance;
	dragon_bones_instance = nullptr;
}

static void _flush_factory() {
	if (BlzFactory *f = BlzFactory::get_singleton()) {
		f->flush();
	}
}

void BlzFactory::queue_flush() {
	if (flush_queued) {
		return;
	}
	flush_queued = true;
	callable_mp_static(&_flush_factory).call_deferred();
}

void BlzFactory::flush() {
	flush_queued = false;
	dragon_bones_instance->advanceTime(0.0f);
	if (pending_data_removal.empty()) {
		return;
	}

	// Keep the data that armatures point into and that resources still own,
	// and the atlases which the displays of that data point into in turn.
	std::set<std::string> in_use;
	std::vector<std::string> to_visit;
	for (const auto &pair : data_users) {
		to_visit.push_back(pair.first);
	}
	for (const auto &pair : data_atlases) {
		if (pending_data_removal.find(pair.first) == pending_data_removal.end()) {
			to_visit.push_back(pair.first);
		}
	}
	while (!to_visit.empty()) {
		const std::string name = to_visit.back();
		to_visit.pop_back();
		if (!in_use.insert(name).second) {
			continue;
		}
		const auto atlases = data_atlases.find(name);
		if (atlases != data_atlases.end()) {
			to_visit.insert(to_visit.end(), atlases->second.begin(), atlases->second.end());
		}
	}

	const std::set<std::string> names = pending_data_removal;
	for (const std::string &name : names) {
		if (in_use.find(name) != in_use.end()) {
			continue; // Tried again when an armature releases its data.
		}
		pending_data_removal.erase(name);
		data_atlases.erase(name);
		removeDragonBonesData(name, true);
		removeTextureAtlasData(name, true);
	}
}

void BlzFactory::queue_remove_data(const std::string &p_name) {
	pending_data_removal.insert(p_name);
	queue_flush();
}

void BlzFactory::retain_data(const std::string &p_name) {
	data_users[p_name]++;
}

void BlzFactory::release_data(const std::string &p_name) {
	const auto users = data_users.find(p_name);
	if (users == data_users.end() || --users->second > 0) {
		return;
	}
	data_users.erase(users);
	if (!pending_data_removal.empty()) {
		queue_flush();
	}
}

std::string BlzFactory::find_data_name(const DragonBonesData *p_data) const {
	for (const auto &pair : _dragonBonesDataMap) {
		if (pair.second == p_data) {
			return pair.first;
		}
	}
	return std::string();
}

DragonBonesData *BlzFactory::parse_skeleton(const char *p_data, const std::string &p_name, float p_scale) {
	return parseDragonBonesData(p_data, p_name, p_scale);
}

TextureAtlasData *BlzFactory::parse_atlas(const char *p_json, Texture2D *p_texture, const std::string &p_name, float p_scale) {
	return parseTextureAtlasData(p_json, p_texture, p_name, p_scale);
}

void BlzFactory::replace_animation(Armature *p_armature, ArmatureData *p_data, bool p_replace_all) {
	std::map<std::string, AnimationData *> animations;
	if (!p_replace_all) {
		animations = p_armature->getAnimation()->getAnimations();
	}
	for (const auto &pair : p_data->animations) {
		animations[pair.first] = pair.second;
	}
	p_armature->getAnimation()->setAnimations(animations);

	SkinData *skin = p_data->defaultSkin;
	if (!skin) {
		return;
	}
	const std::string data_name = find_data_name(p_data->parent);
	for (Slot *slot : p_armature->getSlots()) {
		const std::vector<DisplayData *> *displays = skin->getDisplays(slot->getName());
		if (!displays) {
			continue;
		}
		const auto &list = slot->getDisplayList();
		for (std::size_t i = 0; i < list.size() && i < displays->size(); i++) {
			const DisplayData *display = (*displays)[i];
			if (!list[i].first || list[i].second != DisplayType::Armature || !display || display->type != DisplayType::Armature) {
				continue;
			}
			if (ArmatureData *child_data = getArmatureData(display->path, data_name)) {
				replace_animation(static_cast<Armature *>(list[i].first), child_data, p_replace_all);
			}
		}
	}
}

Ref<Material> BlzFactory::get_blend_material(BlendMode p_mode) {
	switch (p_mode) {
		case BlendMode::Add:
		case BlendMode::Screen:
		case BlendMode::Lighten:
			if (blend_add.is_null()) {
				blend_add.instantiate();
				blend_add->set_blend_mode(CanvasItemMaterial::BLEND_MODE_ADD);
			}
			return blend_add;
		case BlendMode::Multiply:
		case BlendMode::Darken:
			if (blend_multiply.is_null()) {
				blend_multiply.instantiate();
				// CanvasItemMaterial's multiply ignores alpha: transparent parts
				// of an image would darken what is behind them. Unshaded, as light
				// and CanvasModulate already apply to what it multiplies.
				Ref<Shader> shader;
				shader.instantiate();
				shader->set_code("shader_type canvas_item;\nrender_mode blend_mul, unshaded;\n\nvoid fragment() {\n\tCOLOR = vec4(mix(vec3(1.0), COLOR.rgb, COLOR.a), 1.0);\n}\n");
				blend_multiply->set_shader(shader);
			}
			return blend_multiply;
		case BlendMode::Subtract:
		case BlendMode::Difference:
			if (blend_subtract.is_null()) {
				blend_subtract.instantiate();
				blend_subtract->set_blend_mode(CanvasItemMaterial::BLEND_MODE_SUB);
			}
			return blend_subtract;
		default:
			return Ref<Material>();
	}
}

void BlzFactory::free_blend_materials() {
	blend_add.unref();
	blend_multiply.unref();
	blend_subtract.unref();
}

TextureAtlasData *BlzFactory::_buildTextureAtlasData(TextureAtlasData *p_data, void *p_texture) const {
	if (p_data != nullptr) {
		if (p_texture != nullptr) {
			static_cast<BlzTextureAtlasData *>(p_data)->set_render_texture(static_cast<Texture2D *>(p_texture));
		}
		return p_data;
	}
	return BaseObject::borrowObject<BlzTextureAtlasData>();
}

Armature *BlzFactory::_buildArmature(const BuildArmaturePackage &p_package) const {
	Armature *armature = BaseObject::borrowObject<Armature>();
	BlzArmatureProxy *proxy = new BlzArmatureProxy();
	// The display pointer must be the BlzNode base: slots cast it back.
	armature->init(p_package.armature, proxy, static_cast<BlzNode *>(proxy), _dragonBones);
	proxy->use_data(p_package.dataName);
	const std::string &atlas = p_package.textureAtlasName;
	if (!atlas.empty() && atlas != p_package.dataName) {
		// The displays of the data keep pointing into that atlas afterwards.
		get_singleton()->data_atlases[p_package.dataName].insert(atlas);
	}
	return armature;
}

Armature *BlzFactory::_buildChildArmature(const BuildArmaturePackage *p_package, Slot *p_slot, DisplayData *p_display) const {
	// Without a package (replaced skins and displays) the base class would take
	// the armature from any loaded data that has one of that name.
	const std::string data_name = p_package ? p_package->dataName : find_data_name(p_display->parent->parent->parent);
	Armature *child = nullptr;
	if (getArmatureData(p_display->path, data_name)) {
		child = buildArmature(p_display->path, data_name, "", p_package ? p_package->textureAtlasName : data_name);
	}
	if (child) {
		_proxy_of(child)->holder = p_slot;
	}
	return child;
}

Slot *BlzFactory::_buildSlot(const BuildArmaturePackage &p_package, const SlotData *p_slot_data, Armature *p_armature) const {
	BlzSlot *slot = BaseObject::borrowObject<BlzSlot>();
	BlzDisplay *display = new BlzDisplay();
	slot->init(p_slot_data, p_armature, static_cast<BlzNode *>(display), static_cast<BlzNode *>(display));
	return slot;
}

} // namespace dragonBones
