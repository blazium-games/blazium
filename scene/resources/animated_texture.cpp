/**************************************************************************/
/*  animated_texture.cpp                                                  */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             GODOT ENGINE                               */
/*                        https://godotengine.org                         */
/**************************************************************************/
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

#include "animated_texture.h"

#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/object/message_queue.h"
#include "core/os/mutex.h"
#include "core/os/os.h"
#include "core/templates/hash_map.h"
#include "scene/resources/atlas_texture.h"
#include "scene/resources/compressed_texture.h"
#include "scene/resources/image_texture.h"
#include "scene/resources/portable_compressed_texture.h"
#include "servers/rendering/rendering_server.h"

// Only textures that hold a static image, and notify when it's replaced, can be copied.
// Others may be redrawn at any time (or even depend on the `AnimatedTexture` itself), so a copy would get outdated.
static bool _is_atlas_copyable(const Ref<Texture2D> &p_root_atlas) {
	return Object::cast_to<ImageTexture>(p_root_atlas.ptr()) || Object::cast_to<CompressedTexture2D>(p_root_atlas.ptr()) || Object::cast_to<PortableCompressedTexture2D>(p_root_atlas.ptr());
}

// Reading atlases back is slow, so they are kept until the end of the frame to share them between `AnimatedTexture`s.
static Mutex atlas_images_mutex;
static HashMap<ObjectID, Ref<Image>> atlas_images;

static void _clear_atlas_images() {
	MutexLock lock(atlas_images_mutex);
	atlas_images.clear();
}

static Ref<Image> _read_atlas_image(const Ref<Texture2D> &p_root_atlas) {
	Ref<Image> image = p_root_atlas->get_image();
	if (image.is_null() || image->is_empty()) {
		return Ref<Image>();
	}
	if (image->is_compressed()) {
		image = image->duplicate();
		if (image->decompress() != OK || image->is_compressed()) {
			return Ref<Image>();
		}
	}
	// Regions are relative to the size of the texture, which can be overridden.
	const Size2i size = p_root_atlas->get_size();
	if (size.width > 0 && size.height > 0 && image->get_size() != size) {
		image = image->duplicate();
		image->resize(size.width, size.height, Image::INTERPOLATE_NEAREST); // Avoids bleeding between regions.
	}
	return image;
}

static Ref<Image> _get_atlas_image(const Ref<Texture2D> &p_root_atlas) {
	const ObjectID id = p_root_atlas->get_instance_id();
	{
		MutexLock lock(atlas_images_mutex);
		const Ref<Image> *cached = atlas_images.getptr(id);
		if (cached) {
			return *cached;
		}
	}

	const Ref<Image> image = _read_atlas_image(p_root_atlas);
	if (image.is_valid()) {
		MutexLock lock(atlas_images_mutex);
		if (atlas_images.is_empty()) {
			callable_mp_static(&_clear_atlas_images).call_deferred();
		}
		atlas_images.insert(id, image);
	}
	return image;
}

static Image::Format _get_format_with_alpha(Image::Format p_format) {
	switch (p_format) {
		case Image::FORMAT_L8:
			return Image::FORMAT_LA8;
		case Image::FORMAT_R8:
		case Image::FORMAT_RG8:
		case Image::FORMAT_RGB8:
		case Image::FORMAT_RGB565:
			return Image::FORMAT_RGBA8;
		case Image::FORMAT_RF:
		case Image::FORMAT_RGF:
		case Image::FORMAT_RGBF:
			return Image::FORMAT_RGBAF;
		case Image::FORMAT_RH:
		case Image::FORMAT_RGH:
		case Image::FORMAT_RGBH:
		case Image::FORMAT_RGBE9995:
			return Image::FORMAT_RGBAH;
		case Image::FORMAT_R16:
		case Image::FORMAT_RG16:
		case Image::FORMAT_RGB16:
			return Image::FORMAT_RGBA16;
		default:
			return p_format;
	}
}

// Mirrors the way `AtlasTexture` draws itself.
static Ref<Image> _crop_atlas_image(const Ref<AtlasTexture> &p_atlas_texture, const Ref<Image> &p_root_image) {
	Ref<Image> source = p_root_image;
	const Ref<AtlasTexture> nested = p_atlas_texture->get_atlas();
	if (nested.is_valid()) {
		source = _crop_atlas_image(nested, p_root_image);
		if (source.is_null()) {
			return Ref<Image>();
		}
	}

	Rect2i region = Rect2i(p_atlas_texture->get_region().position.round(), p_atlas_texture->get_region().size.floor());
	if (region.size.width == 0) {
		region.size.width = source->get_width();
	}
	if (region.size.height == 0) {
		region.size.height = source->get_height();
	}
	const Size2i size = p_atlas_texture->get_size();
	if (size.width <= 0 || size.height <= 0) {
		return Ref<Image>();
	}

	const Point2i offset = p_atlas_texture->get_margin().position;
	Ref<Image> image = Image::create_empty(size.width, size.height, false, source->get_format());
	image->blit_rect(source, region, offset);

	// The part of the image that was actually copied from the atlas.
	Rect2i copied = region.intersection(Rect2i(Point2i(), source->get_size()));
	copied.position += offset - region.position;

	const Image::Format alpha_format = _get_format_with_alpha(source->get_format());
	if (alpha_format != source->get_format() && !copied.encloses(Rect2i(Point2i(), size))) {
		// The margin has to be transparent.
		image->convert(alpha_format);
		Ref<Image> opaque = image;
		image = Image::create_empty(size.width, size.height, false, alpha_format);
		image->blit_rect(opaque, copied, copied.position);
	}

	if (source->has_mipmaps()) {
		image->generate_mipmaps();
	}
	return image;
}

// Such frames look the same as the atlas itself (even if they exceed it), so there is no need to copy it.
static bool _is_whole_atlas(const Ref<AtlasTexture> &p_atlas_texture) {
	for (Ref<AtlasTexture> E = p_atlas_texture; E.is_valid(); E = E->get_atlas()) {
		const Ref<Texture2D> atlas = E->get_atlas();
		if (atlas.is_null() || E->get_margin() != Rect2() || E->get_region().position.round() != Point2()) {
			return false;
		}
		const Size2 region_size = E->get_region().size.floor();
		const Size2 atlas_size = atlas->get_size();
		if ((region_size.width != 0 && region_size.width < atlas_size.width) || (region_size.height != 0 && region_size.height < atlas_size.height)) {
			return false;
		}
	}
	return true;
}

static Ref<Texture2D> _get_root_atlas(const Ref<AtlasTexture> &p_atlas_texture) {
	Ref<Texture2D> root = p_atlas_texture;
	for (Ref<AtlasTexture> E = root; E.is_valid(); E = root) {
		root = E->get_atlas();
	}
	return root;
}

void AnimatedTexture::_atlas_changed(ObjectID p_texture) {
	// May be called from any thread.
	{
		MutexLock lock(atlas_images_mutex);
		atlas_images.erase(p_texture);
	}
	for (Frame &frame : frames) {
		AtlasFrame &atlas_frame = frame.atlas_frame;
		if (atlas_frame.source_id.get() == uint64_t(p_texture) || atlas_frame.root_atlas_id.get() == uint64_t(p_texture)) {
			atlas_frame.dirty.set();
		}
	}
}

void AnimatedTexture::_clear_atlas_frame(AtlasFrame &r_atlas_frame) {
	const Callable atlas_changed = callable_mp(this, &AnimatedTexture::_atlas_changed);
	if (r_atlas_frame.source.is_valid()) {
		r_atlas_frame.source->disconnect_changed(atlas_changed);
	}
	if (r_atlas_frame.root_atlas.is_valid()) {
		r_atlas_frame.root_atlas->disconnect_changed(atlas_changed);
	}
	r_atlas_frame.texture.unref();
	r_atlas_frame.source.unref();
	r_atlas_frame.root_atlas.unref();
	r_atlas_frame.source_id.set(0);
	r_atlas_frame.root_atlas_id.set(0);
	r_atlas_frame.dirty.set();
}

void AnimatedTexture::_update_atlas_frames(const Ref<Texture2D> &p_root_atlas) {
	// Reading the atlas back is slow, so do it once for all of the frames that use it, and only if it's needed.
	Ref<Image> root_image;
	bool needs_root_image = _is_atlas_copyable(p_root_atlas);

	const Callable atlas_changed = callable_mp(this, &AnimatedTexture::_atlas_changed);
	for (int i = 0; i < frame_count; i++) {
		AtlasFrame &atlas_frame = frames[i].atlas_frame;
		const Ref<AtlasTexture> atlas_texture = frames[i].texture;
		if (atlas_texture.is_null() || !atlas_frame.dirty.is_set() || _get_root_atlas(atlas_texture) != p_root_atlas) {
			continue;
		}

		_clear_atlas_frame(atlas_frame);
		atlas_frame.source = atlas_texture;
		atlas_frame.root_atlas = p_root_atlas;
		atlas_frame.source_id.set(atlas_texture->get_instance_id());
		atlas_frame.root_atlas_id.set(p_root_atlas.is_valid() ? uint64_t(p_root_atlas->get_instance_id()) : 0);

		// Several frames usually share the same atlas, hence the reference counting.
		// `AtlasTexture` forwards changes from nested `AtlasTexture`s, but not from the root atlas.
		atlas_texture->connect_changed(atlas_changed.bind(atlas_texture->get_instance_id()), CONNECT_REFERENCE_COUNTED);
		if (p_root_atlas.is_valid()) {
			p_root_atlas->connect_changed(atlas_changed.bind(p_root_atlas->get_instance_id()), CONNECT_REFERENCE_COUNTED);
		}

		// Changes made from now on require another update.
		atlas_frame.dirty.clear();

		if (_is_whole_atlas(atlas_texture)) {
			continue;
		}
		if (needs_root_image) {
			root_image = _get_atlas_image(p_root_atlas);
			needs_root_image = false;
		}
		if (root_image.is_valid()) {
			const Ref<Image> image = _crop_atlas_image(atlas_texture, root_image);
			if (image.is_valid()) {
				atlas_frame.texture = ImageTexture::create_from_image(image);
			}
		}
	}
}

RID AnimatedTexture::_get_current_frame_rid() {
	const Frame &frame = frames[current_frame];
	const Ref<AtlasTexture> atlas_texture = frame.texture;
	if (atlas_texture.is_null()) {
		return frame.texture->get_rid();
	}

	if (frame.atlas_frame.dirty.is_set()) {
		_update_atlas_frames(_get_root_atlas(atlas_texture));
	}

	// Use the whole atlas if the frame covers all of it, or if its contents can't be copied.
	return frame.atlas_frame.texture.is_valid() ? frame.atlas_frame.texture->get_rid() : atlas_texture->get_rid();
}

void AnimatedTexture::_update_proxy() {
	RWLockRead r(rw_lock);

	float delta;
	if (prev_ticks == 0) {
		delta = 0;
		prev_ticks = OS::get_singleton()->get_ticks_usec();
	} else {
		uint64_t ticks = OS::get_singleton()->get_ticks_usec();
		delta = float(double(ticks - prev_ticks) / 1000000.0);
		prev_ticks = ticks;
	}

	time += delta;

	float speed = speed_scale == 0 ? 0 : std::abs(1.0 / speed_scale);

	int iter_max = frame_count;
	while (iter_max && !pause) {
		float frame_limit = frames[current_frame].duration * speed;

		if (time > frame_limit) {
			if (speed_scale > 0.0) {
				current_frame++;
			} else {
				current_frame--;
			}
			if (current_frame >= frame_count) {
				if (one_shot) {
					current_frame = frame_count - 1;
				} else {
					current_frame = 0;
				}
			} else if (current_frame < 0) {
				if (one_shot) {
					current_frame = 0;
				} else {
					current_frame = frame_count - 1;
				}
			}
			time -= frame_limit;

		} else {
			break;
		}
		iter_max--;
	}

	if (frames[current_frame].texture.is_valid()) {
		RenderingServer::get_singleton()->texture_proxy_update(proxy, _get_current_frame_rid());
	}
}

void AnimatedTexture::set_frames(int p_frames) {
	ERR_FAIL_COND(p_frames < 1 || p_frames > MAX_FRAMES);

	RWLockWrite r(rw_lock);

	frame_count = p_frames;
}

int AnimatedTexture::get_frames() const {
	return frame_count;
}

void AnimatedTexture::set_current_frame(int p_frame) {
	ERR_FAIL_COND(p_frame < 0 || p_frame >= frame_count);

	RWLockWrite r(rw_lock);

	current_frame = p_frame;
	time = 0;
}

int AnimatedTexture::get_current_frame() const {
	return current_frame;
}

void AnimatedTexture::set_pause(bool p_pause) {
	RWLockWrite r(rw_lock);
	pause = p_pause;
}

bool AnimatedTexture::get_pause() const {
	return pause;
}

void AnimatedTexture::set_one_shot(bool p_one_shot) {
	RWLockWrite r(rw_lock);
	one_shot = p_one_shot;
}

bool AnimatedTexture::get_one_shot() const {
	return one_shot;
}

void AnimatedTexture::set_frame_texture(int p_frame, const Ref<Texture2D> &p_texture) {
	ERR_FAIL_COND(p_texture == this);
	ERR_FAIL_INDEX(p_frame, MAX_FRAMES);

	RWLockWrite w(rw_lock);

	frames[p_frame].texture = p_texture;
	_clear_atlas_frame(frames[p_frame].atlas_frame);
}

Ref<Texture2D> AnimatedTexture::get_frame_texture(int p_frame) const {
	ERR_FAIL_INDEX_V(p_frame, MAX_FRAMES, Ref<Texture2D>());

	RWLockRead r(rw_lock);

	return frames[p_frame].texture;
}

void AnimatedTexture::set_frame_duration(int p_frame, float p_duration) {
	ERR_FAIL_INDEX(p_frame, MAX_FRAMES);

	RWLockWrite r(rw_lock);

	frames[p_frame].duration = p_duration;
}

float AnimatedTexture::get_frame_duration(int p_frame) const {
	ERR_FAIL_INDEX_V(p_frame, MAX_FRAMES, 0);

	RWLockRead r(rw_lock);

	return frames[p_frame].duration;
}

void AnimatedTexture::set_speed_scale(float p_scale) {
	ERR_FAIL_COND(p_scale < -1000 || p_scale >= 1000);

	RWLockWrite r(rw_lock);

	speed_scale = p_scale;
}

float AnimatedTexture::get_speed_scale() const {
	return speed_scale;
}

int AnimatedTexture::get_width() const {
	RWLockRead r(rw_lock);

	if (frames[current_frame].texture.is_null()) {
		return 1;
	}

	return frames[current_frame].texture->get_width();
}

int AnimatedTexture::get_height() const {
	RWLockRead r(rw_lock);

	if (frames[current_frame].texture.is_null()) {
		return 1;
	}

	return frames[current_frame].texture->get_height();
}

RID AnimatedTexture::get_rid() const {
	return proxy;
}

bool AnimatedTexture::has_alpha() const {
	RWLockRead r(rw_lock);

	if (frames[current_frame].texture.is_null()) {
		return false;
	}

	return frames[current_frame].texture->has_alpha();
}

Ref<Image> AnimatedTexture::get_image() const {
	RWLockRead r(rw_lock);

	if (frames[current_frame].texture.is_null()) {
		return Ref<Image>();
	}

	return frames[current_frame].texture->get_image();
}

bool AnimatedTexture::is_pixel_opaque(int p_x, int p_y) const {
	RWLockRead r(rw_lock);

	if (frames[current_frame].texture.is_valid()) {
		return frames[current_frame].texture->is_pixel_opaque(p_x, p_y);
	}
	return true;
}

void AnimatedTexture::_validate_property(PropertyInfo &p_property) const {
	String prop = p_property.name;
	if (prop.begins_with("frame_")) {
		int frame = prop.get_slicec('/', 0).get_slicec('_', 1).to_int();
		if (frame >= frame_count) {
			p_property.usage = PROPERTY_USAGE_NONE;
		}
	}
}

void AnimatedTexture::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_frames", "frames"), &AnimatedTexture::set_frames);
	ClassDB::bind_method(D_METHOD("get_frames"), &AnimatedTexture::get_frames);

	ClassDB::bind_method(D_METHOD("set_current_frame", "frame"), &AnimatedTexture::set_current_frame);
	ClassDB::bind_method(D_METHOD("get_current_frame"), &AnimatedTexture::get_current_frame);

	ClassDB::bind_method(D_METHOD("set_pause", "pause"), &AnimatedTexture::set_pause);
	ClassDB::bind_method(D_METHOD("get_pause"), &AnimatedTexture::get_pause);

	ClassDB::bind_method(D_METHOD("set_one_shot", "one_shot"), &AnimatedTexture::set_one_shot);
	ClassDB::bind_method(D_METHOD("get_one_shot"), &AnimatedTexture::get_one_shot);

	ClassDB::bind_method(D_METHOD("set_speed_scale", "scale"), &AnimatedTexture::set_speed_scale);
	ClassDB::bind_method(D_METHOD("get_speed_scale"), &AnimatedTexture::get_speed_scale);

	ClassDB::bind_method(D_METHOD("set_frame_texture", "frame", "texture"), &AnimatedTexture::set_frame_texture);
	ClassDB::bind_method(D_METHOD("get_frame_texture", "frame"), &AnimatedTexture::get_frame_texture);

	ClassDB::bind_method(D_METHOD("set_frame_duration", "frame", "duration"), &AnimatedTexture::set_frame_duration);
	ClassDB::bind_method(D_METHOD("get_frame_duration", "frame"), &AnimatedTexture::get_frame_duration);

	ADD_PROPERTY(PropertyInfo(Variant::INT, "frames", PROPERTY_HINT_RANGE, "1," + itos(MAX_FRAMES), PROPERTY_USAGE_DEFAULT | PROPERTY_USAGE_UPDATE_ALL_IF_MODIFIED), "set_frames", "get_frames");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "current_frame", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "set_current_frame", "get_current_frame");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "pause"), "set_pause", "get_pause");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "one_shot"), "set_one_shot", "get_one_shot");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "speed_scale", PROPERTY_HINT_RANGE, "-60,60,0.1,or_less,or_greater"), "set_speed_scale", "get_speed_scale");

	for (int i = 0; i < MAX_FRAMES; i++) {
		ADD_PROPERTYI(PropertyInfo(Variant::OBJECT, "frame_" + itos(i) + "/texture", PROPERTY_HINT_RESOURCE_TYPE, Texture2D::get_class_static(), PROPERTY_USAGE_DEFAULT | PROPERTY_USAGE_INTERNAL), "set_frame_texture", "get_frame_texture", i);
		ADD_PROPERTYI(PropertyInfo(Variant::FLOAT, "frame_" + itos(i) + "/duration", PROPERTY_HINT_RANGE, "0.0,16.0,0.01,or_greater,suffix:s", PROPERTY_USAGE_DEFAULT | PROPERTY_USAGE_INTERNAL), "set_frame_duration", "get_frame_duration", i);
	}

	BIND_CONSTANT(MAX_FRAMES);
}

void AnimatedTexture::_finish_non_thread_safe_setup() {
	RenderingServer::get_singleton()->connect("frame_pre_draw", callable_mp(this, &AnimatedTexture::_update_proxy));
}

AnimatedTexture::AnimatedTexture() {
	//proxy = RS::get_singleton()->texture_create();
	proxy_ph = RS::get_singleton()->texture_2d_placeholder_create();
	proxy = RS::get_singleton()->texture_proxy_create(proxy_ph);

	RenderingServer::get_singleton()->texture_set_force_redraw_if_visible(proxy, true);

	MessageQueue::get_main_singleton()->push_callable(callable_mp(this, &AnimatedTexture::_finish_non_thread_safe_setup));
}

AnimatedTexture::~AnimatedTexture() {
	ERR_FAIL_NULL(RenderingServer::get_singleton());
	RS::get_singleton()->free_rid(proxy);
	RS::get_singleton()->free_rid(proxy_ph);
}
