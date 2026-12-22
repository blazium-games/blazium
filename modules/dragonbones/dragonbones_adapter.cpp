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
#include "scene/resources/canvas_item_material.h"
#include "scene/resources/texture.h"
#include "servers/rendering/rendering_server.h"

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
			// From here on, region is the rectangle the image covers in the
			// atlas (width and height swap for images stored rotated).
			Rectangle region;
			region.x = td->region.x;
			region.y = td->region.y;
			region.width = td->rotated ? td->region.height : td->region.width;
			region.height = td->rotated ? td->region.width : td->region.height;
			td->texture = render_texture.ptr();
			td->region = region;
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
	DragonBonesArmature *node = Object::cast_to<DragonBonesArmature>(ObjectDB::get_instance(node_id));
	const LocalVector<Callable> *listeners = script_listeners.getptr(type);
	if (!node && (!listeners || listeners->is_empty())) {
		return;
	}

	Ref<DragonBonesEvent> event = DragonBonesEvent::from(p_value);
	if (listeners) {
		dragonbones_call_listeners(*listeners, event);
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
	if (armature) {
		armature->dispose();
	}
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

void BlzArmatureProxy::apply_texture_settings(RSE::CanvasItemTextureFilter p_filter, RSE::CanvasItemTextureRepeat p_repeat) {
	texture_filter = p_filter;
	texture_repeat = p_repeat;
	for (Slot *slot : armature->getSlots()) {
		BlzNode *display = static_cast<BlzSlot *>(slot)->get_own_display();
		display->set_texture_filter(p_filter);
		display->set_texture_repeat(p_repeat);
		// Armatures that aren't shown now get the settings when they are.
		if (Armature *child = slot->getChildArmature()) {
			_proxy_of(child)->apply_texture_settings(p_filter, p_repeat);
		}
	}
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
		_proxy_of(_childArmature)->apply_texture_settings(proxy->texture_filter, proxy->texture_repeat);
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

	Armature *previous = nullptr;
	std::vector<std::pair<void *, DisplayType>> list = _displayList;
	if (list.size() <= (std::size_t)_displayIndex) {
		list.resize(_displayIndex + 1, std::make_pair(nullptr, DisplayType::Image));
	} else if (list[_displayIndex].second == DisplayType::Armature) {
		previous = static_cast<Armature *>(list[_displayIndex].first);
	}
	list[_displayIndex] = std::make_pair(static_cast<void *>(p_armature), DisplayType::Armature);
	if (_setDisplayList(list)) {
		update(-1);
	}

	if (!previous || std::find(_displayList.cbegin(), _displayList.cend(), std::make_pair(static_cast<void *>(previous), DisplayType::Armature)) != _displayList.cend()) {
		return;
	}
	BlzArmatureProxy *proxy = _proxy_of(previous);
	if (proxy->has_ref()) {
		proxy->orphan = true; // Now it goes with its last handle.
	} else {
		previous->dispose();
		BlzFactory::get_singleton()->queue_flush();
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
		Ref<CanvasItemMaterial> mat = BlzFactory::get_blend_material(_blendMode);
		render_display->set_material(mat.is_valid() ? mat->get_rid() : RID());
	}
}

void BlzSlot::_updateColor() {
	if (render_display) {
		render_display->set_modulate(Color(_colorTransform.redMultiplier, _colorTransform.greenMultiplier, _colorTransform.blueMultiplier, _colorTransform.alphaMultiplier));
	}
}

static Vector2 _atlas_uv(const BlzTextureData *p_td, float p_u, float p_v, float p_w, float p_h) {
	const Rectangle &r = p_td->region;
	if (p_td->rotated) {
		return Vector2((r.x + (1.0f - p_v) * r.width) / p_w, (r.y + p_u * r.height) / p_h);
	}
	return Vector2((r.x + p_u * r.width) / p_w, (r.y + p_v * r.height) / p_h);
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
				uw[i] = _atlas_uv(td, float_array[uv_offset + i * 2], float_array[uv_offset + i * 2 + 1], atlas_w, atlas_h);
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
			// The atlas description may be for another size than the texture.
			const Vector2 to_pixels(td->texture->get_width() / atlas_w, td->texture->get_height() / atlas_h);
			display->rect_transposed = td->rotated;
			display->rect_source = Rect2(Point2(td->region.x, td->region.y) * to_pixels, Size2(td->region.width, td->region.height) * to_pixels);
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
				if (bone != nullptr) {
					const Matrix &m = bone->globalTransformMatrix;
					const float weight = float_array[iV++];
					float xl = float_array[iV++] * scale;
					float yl = float_array[iV++] * scale;
					if (has_ffd) {
						xl += deform[iF++];
						yl += deform[iF++];
					}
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
static Ref<CanvasItemMaterial> blend_multiply;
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
	if (!pending_data_removal.empty()) {
		// Once more, so armatures disposed by event listeners are gone too.
		dragon_bones_instance->advanceTime(0.0f);
		const std::set<std::string> names = pending_data_removal;
		for (const std::string &name : names) {
			if (data_users.find(name) != data_users.end()) {
				continue; // Removed when its last user goes, see release_data().
			}
			pending_data_removal.erase(name);
			removeDragonBonesData(name, true);
			removeTextureAtlasData(name, true);
			const auto atlases = data_atlases.find(name);
			if (atlases != data_atlases.end()) {
				const std::set<std::string> atlas_names = atlases->second;
				data_atlases.erase(atlases);
				for (const std::string &atlas : atlas_names) {
					release_data(atlas);
				}
			}
		}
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
	if (pending_data_removal.find(p_name) != pending_data_removal.end()) {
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

Ref<CanvasItemMaterial> BlzFactory::get_blend_material(BlendMode p_mode) {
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
				blend_multiply->set_blend_mode(CanvasItemMaterial::BLEND_MODE_MUL);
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
			return Ref<CanvasItemMaterial>();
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
		BlzFactory *factory = get_singleton();
		if (factory->data_atlases[p_package.dataName].insert(atlas).second) {
			factory->retain_data(atlas);
		}
	}
	return armature;
}

Slot *BlzFactory::_buildSlot(const BuildArmaturePackage &p_package, const SlotData *p_slot_data, Armature *p_armature) const {
	BlzSlot *slot = BaseObject::borrowObject<BlzSlot>();
	BlzDisplay *display = new BlzDisplay();
	slot->init(p_slot_data, p_armature, static_cast<BlzNode *>(display), static_cast<BlzNode *>(display));
	return slot;
}

} // namespace dragonBones
