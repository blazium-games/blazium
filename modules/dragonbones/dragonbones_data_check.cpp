/**************************************************************************/
/*  dragonbones_data_check.cpp                                            */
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

#include "dragonbones_data_check.h"

#include "core/variant/variant.h"

#include <thirdparty/dragonbones/dragonBones/model/AnimationData.h>
#include <thirdparty/dragonbones/dragonBones/model/DisplayData.h>
#include <thirdparty/dragonbones/dragonBones/model/SkinData.h>

using namespace dragonBones;

// Time is a float, and gets a microsecond added at the end of the animation:
// with a higher rate that would be a frame more.
static const unsigned MAX_FRAME_RATE = 100000;

enum { // Indices of DragonBonesData::arraySizes.
	ARRAY_INT,
	ARRAY_FLOAT,
	ARRAY_FRAME_INT,
	ARRAY_FRAME_FLOAT,
	ARRAY_FRAME,
	ARRAY_TIMELINE,
};

static bool _fits(const DragonBonesData *p_data, int p_array, uint64_t p_offset, uint64_t p_count) {
	return p_offset + p_count <= (uint64_t)p_data->arraySizes[p_array];
}

// Offsets above 32767 are stored in 16 signed bits.
static uint64_t _unwrap(int16_t p_offset) {
	return (uint16_t)p_offset;
}

static bool _check_mesh(const DragonBonesData *p_data, const VerticesData &p_vertices) {
	const uint64_t offset = p_vertices.offset;
	if (!_fits(p_data, ARRAY_INT, offset, (unsigned)BinaryOffset::MeshVertexIndices)) {
		return false;
	}
	const int16_t *mesh = p_data->intArray + offset;
	const int vertex_count = mesh[(unsigned)BinaryOffset::MeshVertexCount];
	const int triangle_count = mesh[(unsigned)BinaryOffset::MeshTriangleCount];
	if (vertex_count < 0 || triangle_count < 0 ||
			!_fits(p_data, ARRAY_INT, offset + (unsigned)BinaryOffset::MeshVertexIndices, uint64_t(triangle_count) * 3) ||
			!_fits(p_data, ARRAY_FLOAT, _unwrap(mesh[(unsigned)BinaryOffset::MeshFloatOffset]), uint64_t(vertex_count) * 4)) { // Position and UV.
		return false;
	}
	for (int i = 0; i < triangle_count * 3; i++) {
		const int index = mesh[(unsigned)BinaryOffset::MeshVertexIndices + i];
		if (index < 0 || index >= vertex_count) {
			return false;
		}
	}

	const WeightData *weight = p_vertices.weight;
	if (!weight) {
		return true;
	}
	const uint64_t bone_count = weight->bones.size();
	uint64_t next = (uint64_t)weight->offset + (unsigned)BinaryOffset::WeigthBoneIndices + bone_count;
	uint64_t weight_count = 0;
	for (int i = 0; i < vertex_count; i++) { // Per vertex: bone count, then the index of each.
		if (!_fits(p_data, ARRAY_INT, next, 1)) {
			return false;
		}
		const int count = p_data->intArray[next++];
		if (count < 0 || !_fits(p_data, ARRAY_INT, next, count)) {
			return false;
		}
		for (int j = 0; j < count; j++) {
			const int bone = p_data->intArray[next++];
			if (bone < 0 || (uint64_t)bone >= bone_count) {
				return false;
			}
		}
		weight_count += count;
	}
	return weight_count == weight->count &&
			_fits(p_data, ARRAY_FLOAT, _unwrap(p_data->intArray[weight->offset + (unsigned)BinaryOffset::WeigthFloatOffset]), weight_count * 3); // Weight and position.
}

static bool _check_timeline(const AnimationData *p_animation, const TimelineData *p_timeline) {
	const ArmatureData *armature = p_animation->parent;
	const DragonBonesData *data = armature->parent;
	const uint64_t offset = p_timeline->offset;
	const uint64_t frame_offsets = offset + (unsigned)BinaryOffset::TimelineFrameOffset;
	if (!_fits(data, ARRAY_TIMELINE, offset, (unsigned)BinaryOffset::TimelineFrameOffset)) {
		return false;
	}
	const uint16_t *timeline = data->timelineArray + offset;
	const uint64_t frame_count = timeline[(unsigned)BinaryOffset::TimelineKeyFrameCount];
	if (frame_count == 0 || timeline[(unsigned)BinaryOffset::TimelineScale] == 0 || !_fits(data, ARRAY_TIMELINE, frame_offsets, frame_count)) {
		return false;
	}
	if (frame_count > 1) {
		if (p_timeline->frameIndicesOffset < 0 || (uint64_t)p_timeline->frameIndicesOffset + p_animation->frameCount + 1 > data->frameIndices.size()) {
			return false;
		}
		for (uint64_t i = 0; i <= p_animation->frameCount; i++) {
			if (data->frameIndices[p_timeline->frameIndicesOffset + i] >= frame_count) {
				return false;
			}
		}
	}

	const TimelineType type = p_timeline->type;
	const bool tweened = type != TimelineType::Action && type != TimelineType::ZOrder && type != TimelineType::SlotDisplay;
	for (uint64_t i = 0; i < frame_count; i++) {
		const uint64_t frame = (uint64_t)p_animation->frameOffset + timeline[(unsigned)BinaryOffset::TimelineFrameOffset + i];
		if (tweened) {
			if (frame_count == 1) {
				continue; // Only the values are used.
			}
			// Position and type, then the easing or the samples of a curve, if any.
			if (!_fits(data, ARRAY_FRAME, frame, 2)) {
				return false;
			}
			const int tween = data->frameArray[frame + (unsigned)BinaryOffset::FrameTweenType];
			if (tween == (int)TweenType::None || tween == (int)TweenType::Line) {
				continue;
			}
			if (!_fits(data, ARRAY_FRAME, frame, (unsigned)BinaryOffset::FrameCurveSamples)) {
				return false;
			}
			if (tween == (int)TweenType::Curve) {
				const int samples = data->frameArray[frame + (unsigned)BinaryOffset::FrameTweenEasingOrCurveSampleCount];
				if (samples < 0 || !_fits(data, ARRAY_FRAME, frame + (unsigned)BinaryOffset::FrameCurveSamples, samples)) {
					return false;
				}
			}
			continue;
		}
		// Position, then the display index, or a count and that many indices.
		if (!_fits(data, ARRAY_FRAME, frame, 2)) {
			return false;
		}
		const int count = data->frameArray[frame + 1];
		if (type == TimelineType::SlotDisplay || (type == TimelineType::ZOrder && count <= 0)) {
			continue;
		}
		if (count < 0 || !_fits(data, ARRAY_FRAME, frame + 2, count)) {
			return false;
		}
		if (type == TimelineType::Action) {
			for (int j = 0; j < count; j++) {
				const int action = data->frameArray[frame + 2 + j];
				if (action < 0 || (size_t)action >= armature->actions.size()) {
					return false;
				}
			}
		}
	}

	const uint64_t values = timeline[(unsigned)BinaryOffset::TimelineFrameValueOffset];
	const uint64_t int_values = p_animation->frameIntOffset + values;
	const uint64_t float_values = p_animation->frameFloatOffset + values;
	switch (type) {
		case TimelineType::BoneAll:
			return _fits(data, ARRAY_FRAME_FLOAT, float_values, frame_count * 6);
		case TimelineType::BoneTranslate:
		case TimelineType::BoneRotate:
		case TimelineType::BoneScale:
			return _fits(data, ARRAY_FRAME_FLOAT, float_values, frame_count * 2);
		case TimelineType::IKConstraint:
			return _fits(data, ARRAY_FRAME_INT, int_values, frame_count * 2);
		case TimelineType::SlotColor: {
			if (!_fits(data, ARRAY_FRAME_INT, int_values, frame_count)) {
				return false;
			}
			for (uint64_t i = 0; i < frame_count; i++) {
				if (!_fits(data, ARRAY_INT, _unwrap(data->frameIntArray[int_values + i]), 8)) {
					return false;
				}
			}
			return true;
		}
		case TimelineType::SlotDeform: {
			const uint64_t deform_offset = (uint64_t)p_animation->frameIntOffset + timeline[(unsigned)BinaryOffset::TimelineFrameValueCount];
			if (!_fits(data, ARRAY_FRAME_INT, deform_offset, (unsigned)BinaryOffset::DeformFloatOffset + 1)) {
				return false;
			}
			const int16_t *deform = data->frameIntArray + deform_offset;
			const int deform_count = deform[(unsigned)BinaryOffset::DeformCount];
			const int value_count = deform[(unsigned)BinaryOffset::DeformValueCount];
			const int value_offset = deform[(unsigned)BinaryOffset::DeformValueOffset];
			if (deform_count < 0 || value_count < 0 || value_offset < 0 || !_fits(data, ARRAY_FRAME_FLOAT, float_values, frame_count * value_count)) {
				return false;
			}
			// The values that don't change are stored once.
			const int constant_count = MAX(MIN(value_offset, deform_count), deform_count - value_count);
			return constant_count == 0 || _fits(data, ARRAY_FRAME_FLOAT, p_animation->frameFloatOffset + _unwrap(deform[(unsigned)BinaryOffset::DeformFloatOffset]), constant_count);
		}
		default:
			return true; // Not used by the runtime.
	}
}

static bool _check_timelines(const AnimationData *p_animation, const std::map<std::string, std::vector<TimelineData *>> &p_timelines) {
	for (const auto &pair : p_timelines) {
		for (const TimelineData *timeline : pair.second) {
			if (timeline && !_check_timeline(p_animation, timeline)) {
				return false;
			}
		}
	}
	return true;
}

bool dragonbones_check_data(const DragonBonesData *p_data, String &r_error) {
	for (const auto &armature_pair : p_data->armatures) {
		const ArmatureData *armature = armature_pair.second;
		const String armature_name = String::utf8(armature->name.c_str());
		if (armature->frameRate > MAX_FRAME_RATE) {
			r_error = vformat("armature '%s' has an invalid frame rate", armature_name);
			return false;
		}
		for (const auto &skin_pair : armature->skins) {
			for (const auto &slot_pair : skin_pair.second->displays) {
				for (const DisplayData *display : slot_pair.second) {
					if (!display || display->type != DisplayType::Mesh) {
						continue;
					}
					if (!_check_mesh(p_data, static_cast<const MeshDisplayData *>(display)->vertices)) {
						r_error = vformat("armature '%s': the data of mesh '%s' is damaged or missing", armature_name, String::utf8(display->name.c_str()));
						return false;
					}
				}
			}
		}
		for (const auto &animation_pair : armature->animations) {
			const AnimationData *animation = animation_pair.second;
			if ((animation->actionTimeline && !_check_timeline(animation, animation->actionTimeline)) ||
					(animation->zOrderTimeline && !_check_timeline(animation, animation->zOrderTimeline)) ||
					!_check_timelines(animation, animation->boneTimelines) ||
					!_check_timelines(animation, animation->slotTimelines) ||
					!_check_timelines(animation, animation->constraintTimelines)) {
				r_error = vformat("armature '%s': the data of animation '%s' is damaged", armature_name, String::utf8(animation->name.c_str()));
				return false;
			}
		}
	}
	return true;
}
