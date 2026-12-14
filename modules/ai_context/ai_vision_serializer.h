/**************************************************************************/
/*  ai_vision_serializer.h                                                */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             BLAZIUM ENGINE                             */
/*                          https://blazium.app                           */
/**************************************************************************/

#pragma once

#include "core/io/image.h"
#include "core/object/ref_counted.h"
#include "core/templates/hash_map.h"
#include "core/variant/callable.h"

class Node;
class Viewport;

// Converts screen captures, scene-tree state and game dictionaries into compact text, tensors and PNG payloads
// for text-only, vision-language and ONNX encoder models. Stateless except for the frame-delta keyframe and the
// registered state adapters.
class AIVisionSerializer : public RefCounted {
	GDCLASS(AIVisionSerializer, RefCounted);

	Ref<Image> last_frame;
	HashMap<String, Callable> adapters;

protected:
	static void _bind_methods();

public:
	// Image pipeline.
	Ref<Image> capture_image(const Ref<Image> &p_src, int p_target_width = 64, int p_target_height = 64, bool p_grayscale = true, Rect2i p_region = Rect2i()) const;
	Ref<Image> capture_viewport_grayscale(Viewport *p_viewport, int p_width = 0, int p_height = 0, Rect2i p_region = Rect2i()) const;
	String image_to_ascii(const Ref<Image> &p_image, int p_cols = 48, int p_rows = 24) const;
	String image_to_base64_png(const Ref<Image> &p_image) const;
	PackedFloat32Array image_to_float_tensor(const Ref<Image> &p_image, bool p_normalize_0_1 = true) const;

	// Keyframe gating: returns true when the frame differs enough from the last accepted keyframe.
	float compute_frame_delta(const Ref<Image> &p_prev, const Ref<Image> &p_curr) const;
	bool should_update_frame(const Ref<Image> &p_frame, float p_delta_threshold = 0.02f);
	void reset_last_frame();

	// Game-specific state adapters. A callable returns a Dictionary or String.
	void register_adapter(const String &p_name, const Callable &p_serializer);
	void unregister_adapter(const String &p_name);
	bool has_adapter(const String &p_name) const;
	PackedStringArray get_adapter_names() const;
	void clear_adapters();

	// Scene-tree and dictionary state.
	Dictionary serialize_node_state(Node *p_node, int p_max_depth = 3, PackedStringArray p_property_whitelist = PackedStringArray()) const;
	Dictionary diff_state(const Dictionary &p_prev, const Dictionary &p_curr) const;
	String serialize_dict_to_markdown(const Dictionary &p_state, const String &p_title = "") const;
	String build_state_context(const Dictionary &p_base_state = Dictionary()) const;

	AIVisionSerializer();
	~AIVisionSerializer();
};
