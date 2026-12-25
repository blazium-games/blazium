/**************************************************************************/
/*  cocos_animation.cpp                                                   */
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

#include "cocos_animation.h"

#include "cocos_scene_builder.h"

#include "core/io/file_access.h"
#include "core/io/json.h"
#include "core/math/math_funcs.h"
#include "scene/animation/tween.h"
#include "scene/main/node.h"
#include "scene/resources/texture.h" // IWYU pragma: keep. For Ref<Texture2D>.

namespace {

typedef CocosAnimationResolver::Target Target;

// Cocos RealInterpolationMode.
enum {
	INTERP_LINEAR = 0,
	INTERP_CONSTANT = 1,
	INTERP_CUBIC = 2,
};

struct Key {
	double time = 0.0;
	Variant value;
	int interp = INTERP_LINEAR;
	// INTERP_CUBIC: slopes per second, and their weights where they have one.
	double in_tangent = 0.0, out_tangent = 0.0;
	double in_weight = -1.0, out_weight = -1.0;
	// How the way to the next key is eased: a cubic Bezier or a named easing.
	bool has_bezier = false;
	double bezier[4] = { 0.0, 0.0, 1.0, 1.0 };
	int trans = -1; // Tween::TransitionType
	int ease = Tween::EASE_IN;

	// Two keys and a straight line (or a step) are not the whole story.
	bool curved() const { return interp == INTERP_CUBIC || has_bezier || trans >= 0; }
};

// y of the cubic Bezier (0,0) (x1,y1) (x2,y2) (1,1) at x.
double _bezier_at(double p_x1, double p_y1, double p_x2, double p_y2, double p_x) {
	double low = 0.0;
	double high = 1.0;
	for (int i = 0; i < 40; i++) {
		const double middle = (low + high) * 0.5;
		(Math::bezier_interpolate(0.0, p_x1, p_x2, 1.0, middle) < p_x ? low : high) = middle;
	}
	return Math::bezier_interpolate(0.0, p_y1, p_y2, 1.0, (low + high) * 0.5);
}

// Between two keys, as Cocos evaluates its RealCurve.
double _between(const Key &a, const Key &b, double p_time) {
	const double from = a.value;
	const double to = b.value;
	const double dt = MAX(b.time - a.time, CMP_EPSILON);
	double t = CLAMP((p_time - a.time) / dt, 0.0, 1.0);
	if (a.interp == INTERP_CUBIC) {
		double y1 = from + a.out_tangent * dt / 3.0;
		double y2 = to - b.in_tangent * dt / 3.0;
		if (a.out_weight < 0.0 && b.in_weight < 0.0) {
			return Math::bezier_interpolate(from, y1, y2, to, t);
		}
		auto handle = [&](double p_tangent, double p_weight, double &r_x, double &r_y) {
			const double angle = Math::atan(p_tangent);
			const double w = p_weight >= 0.0 ? p_weight : Math::sqrt(dt * dt * (1.0 + p_tangent * p_tangent)) / 3.0;
			r_x = Math::cos(angle) * w / dt;
			r_y = Math::sin(angle) * w;
		};
		double ax, ay, bx, by;
		handle(a.out_tangent, a.out_weight, ax, ay);
		handle(b.in_tangent, b.in_weight, bx, by);
		y1 = from + ay;
		y2 = to - by;
		double low = 0.0;
		double high = 1.0;
		for (int i = 0; i < 40; i++) {
			const double middle = (low + high) * 0.5;
			(Math::bezier_interpolate(0.0, CLAMP(ax, 0.0, 1.0), CLAMP(1.0 - bx, 0.0, 1.0), 1.0, middle) < t ? low : high) = middle;
		}
		return Math::bezier_interpolate(from, y1, y2, to, (low + high) * 0.5);
	}
	if (a.has_bezier) {
		t = _bezier_at(a.bezier[0], a.bezier[1], a.bezier[2], a.bezier[3], t);
	} else if (a.trans >= 0) {
		t = Tween::run_equation(Tween::TransitionType(a.trans), Tween::EaseType(a.ease), t, 0.0, 1.0, 1.0);
	}
	return from + (to - from) * t;
}

// "quadOut", "sineInOut"... (2.x and 3.0 names).
void _named_easing(const String &p_name, Key &r_key) {
	static const struct {
		const char *name;
		Tween::TransitionType trans;
	} kinds[] = { { "quad", Tween::TRANS_QUAD }, { "cubic", Tween::TRANS_CUBIC }, { "quart", Tween::TRANS_QUART }, { "quint", Tween::TRANS_QUINT }, { "sine", Tween::TRANS_SINE }, { "expo", Tween::TRANS_EXPO }, { "circ", Tween::TRANS_CIRC }, { "elastic", Tween::TRANS_ELASTIC }, { "back", Tween::TRANS_BACK }, { "bounce", Tween::TRANS_BOUNCE } };
	if (p_name == "constant") {
		r_key.interp = INTERP_CONSTANT;
		return;
	}
	for (const auto &k : kinds) {
		if (!p_name.begins_with(k.name)) {
			continue;
		}
		const String way = p_name.trim_prefix(k.name);
		r_key.trans = k.trans;
		r_key.ease = way == "Out" ? Tween::EASE_OUT : (way == "InOut" ? Tween::EASE_IN_OUT : (way == "OutIn" ? Tween::EASE_OUT_IN : Tween::EASE_IN));
		return;
	}
	if (p_name == "smooth" || p_name == "fade") {
		// 3t^2 - 2t^3; close to it for "fade".
		r_key.has_bezier = true;
		r_key.bezier[0] = 1.0 / 3.0;
		r_key.bezier[1] = 0.0;
		r_key.bezier[2] = 2.0 / 3.0;
		r_key.bezier[3] = 1.0;
	}
}

// cc.easing / EasingMethod values: LINEAR, CONSTANT, then four of each kind.
void _easing_method(const Variant &p_method, Key &r_key) {
	if (p_method.get_type() == Variant::STRING) {
		_named_easing(p_method, r_key);
	} else if (p_method.get_type() == Variant::ARRAY && Array(p_method).size() == 4) {
		const Array a = p_method;
		r_key.has_bezier = true;
		for (int i = 0; i < 4; i++) {
			r_key.bezier[i] = a[i];
		}
	} else if (p_method.get_type() == Variant::FLOAT || p_method.get_type() == Variant::INT) {
		static const char *kinds[] = { "quad", "cubic", "quart", "quint", "sine", "expo", "circ", "elastic", "back", "bounce" };
		static const char *ways[] = { "In", "Out", "InOut", "OutIn" };
		const int m = p_method;
		if (m == 1) {
			r_key.interp = INTERP_CONSTANT;
		} else if (m >= 2 && m < 42) {
			_named_easing(String(kinds[(m - 2) / 4]) + ways[(m - 2) % 4], r_key);
		} else if (m == 42 || m == 43) {
			_named_easing("smooth", r_key);
		}
	}
}

// One scalar (or object) curve.
struct Curve {
	LocalVector<Key> keys;

	Variant sample(double p_time) const {
		if (keys.is_empty()) {
			return Variant();
		}
		if (p_time <= keys[0].time) {
			return keys[0].value;
		}
		for (uint32_t i = 0; i + 1 < keys.size(); i++) {
			const Key &a = keys[i];
			const Key &b = keys[i + 1];
			if (p_time < b.time) {
				if (a.interp == INTERP_CONSTANT || a.value.get_type() != Variant::FLOAT) {
					return a.value;
				}
				return _between(a, b, p_time);
			}
		}
		return keys[keys.size() - 1].value;
	}
};

// A Cocos property animated through one or more named channels.
struct Prop {
	String path; // Cocos hierarchy path.
	String component; // Empty for node properties.
	String property;
	HashMap<String, Curve> channels; // "value", "x"/"y"/"z"/"w", "r"/"g"/"b"/"a", "width"/"height"...
	LocalVector<String> channel_order;
	bool all_constant = true;
	bool quat = false;
	String part; // Only this part of the property is animated: position's "x".

	Curve &channel(const String &p_name) {
		if (!channels.has(p_name)) {
			channel_order.push_back(p_name);
		}
		return channels[p_name];
	}

	// Key times. Blazium's tracks interpolate one way for all keys, so curves are
	// sampled 30 times a second, and a step in a track that isn't all steps gets
	// a second key right before it.
	Vector<double> times() const {
		Vector<double> all;
		for (const KeyValue<String, Curve> &kv : channels) {
			const LocalVector<Key> &keys = kv.value.keys;
			for (uint32_t i = 0; i < keys.size(); i++) {
				all.push_back(keys[i].time);
				if (i + 1 >= keys.size() || all_constant || keys[i].value.get_type() != Variant::FLOAT) {
					continue;
				}
				const double length = keys[i + 1].time - keys[i].time;
				if (keys[i].interp == INTERP_CONSTANT) {
					if (length > 0.002) {
						all.push_back(keys[i + 1].time - 0.001);
					}
				} else if (keys[i].curved()) {
					const int steps = CLAMP(int(Math::ceil(length * 30.0)), 1, 3000);
					for (int s = 1; s < steps; s++) {
						all.push_back(keys[i].time + length * s / steps);
					}
				}
			}
		}
		all.sort();
		Vector<double> out;
		for (double t : all) {
			if (out.is_empty() || t - out[out.size() - 1] > 0.00001) {
				out.push_back(t);
			}
		}
		return out;
	}

	double num(const String &p_channel, double p_time, double p_default = 0.0) const {
		const Curve *c = channels.getptr(p_channel);
		if (!c) {
			return p_default;
		}
		const Variant v = c->sample(p_time);
		return v.get_type() == Variant::FLOAT || v.get_type() == Variant::INT ? double(v) : p_default;
	}
};

Dictionary _obj(const Array &p_objects, const Variant &p_ref) {
	if (p_ref.get_type() != Variant::DICTIONARY) {
		return Dictionary();
	}
	Dictionary d = p_ref;
	if (!d.has("__id__")) {
		return d;
	}
	const int id = d["__id__"];
	return id >= 0 && id < p_objects.size() && p_objects[id].get_type() == Variant::DICTIONARY ? Dictionary(p_objects[id]) : Dictionary();
}

void _note_interp(Prop &p_prop, int p_interp) {
	p_prop.all_constant = p_prop.all_constant && p_interp == INTERP_CONSTANT;
}

// cc.RealCurve / cc.QuatCurve / cc.ObjectCurve -> Curve.
Curve _read_curve(const Array &p_objects, const Dictionary &p_curve, Prop &r_prop) {
	Curve c;
	Array times = p_curve.get("_times", Array());
	Array values = p_curve.get("_values", Array());
	const bool object_curve = CocosSceneBuilder::type_of(p_curve) == "cc.ObjectCurve";
	for (int i = 0; i < times.size() && i < values.size(); i++) {
		Key k;
		k.time = times[i];
		Variant v = values[i];
		if (object_curve) {
			k.interp = INTERP_CONSTANT;
			k.value = v;
		} else if (v.get_type() == Variant::DICTIONARY && Dictionary(v).has("value")) {
			Dictionary kv = v;
			k.interp = kv.get("interpolationMode", INTERP_LINEAR);
			k.value = kv["value"];
			k.in_tangent = kv.get("leftTangent", 0.0);
			k.out_tangent = kv.get("rightTangent", 0.0);
			const int weights = kv.get("tangentWeightMode", 0); // LEFT = 1, RIGHT = 2.
			k.in_weight = weights & 1 ? double(kv.get("leftTangentWeight", 0.0)) : -1.0;
			k.out_weight = weights & 2 ? double(kv.get("rightTangentWeight", 0.0)) : -1.0;
			if (k.interp == INTERP_LINEAR) {
				_easing_method(kv.get("easingMethod", 0), k);
			}
		} else {
			k.value = v;
		}
		if (k.value.get_type() == Variant::INT) {
			k.value = double(k.value);
		}
		_note_interp(r_prop, k.interp);
		c.keys.push_back(k);
	}
	return c;
}

// Resolves a 3.x cc.animation.TrackPath to (hierarchy path, component, property).
bool _read_binding(const Array &p_objects, const Dictionary &p_track, Prop &r_prop) {
	Dictionary binding = p_track.get("_binding", Dictionary());
	Dictionary path = _obj(p_objects, binding.get("path", Variant()));
	Array parts = path.get("_paths", Array());
	String hierarchy;
	for (int i = 0; i < parts.size(); i++) {
		if (parts[i].get_type() == Variant::STRING) {
			if (!r_prop.property.is_empty()) {
				if (!r_prop.part.is_empty()) {
					return false;
				}
				r_prop.part = parts[i];
				continue;
			}
			r_prop.property = parts[i];
			continue;
		}
		Dictionary seg = _obj(p_objects, parts[i]);
		const String t = CocosSceneBuilder::type_of(seg);
		if (t == "cc.animation.HierarchyPath") {
			hierarchy = hierarchy.is_empty() ? String(seg.get("path", "")) : hierarchy.path_join(seg.get("path", ""));
		} else if (t == "cc.animation.ComponentPath") {
			r_prop.component = seg.get("component", String());
		} else {
			return false;
		}
	}
	r_prop.path = hierarchy;
	return !r_prop.property.is_empty();
}

// 3.x: cc.AnimationClip with "_tracks".
void _read_v3(const Array &p_objects, const Dictionary &p_clip, LocalVector<Prop> &r_props, PackedStringArray &r_warnings) {
	static const char *vector_channels[] = { "x", "y", "z", "w" };
	static const char *color_channels[] = { "r", "g", "b", "a" };
	static const char *size_channels[] = { "width", "height" };

	Array tracks = p_clip.get("_tracks", Array());
	for (int i = 0; i < tracks.size(); i++) {
		Dictionary track = _obj(p_objects, tracks[i]);
		const String type = CocosSceneBuilder::type_of(track);
		Prop prop;
		if (!_read_binding(p_objects, track, prop)) {
			r_warnings.push_back("Skipped a " + type + " with an unsupported binding.");
			continue;
		}

		if (track.has("_channel")) { // Single-curve tracks: Quat, Object.
			Dictionary ch = _obj(p_objects, track["_channel"]);
			prop.quat = type == "cc.animation.QuatTrack";
			prop.channel("value") = _read_curve(p_objects, _obj(p_objects, ch.get("_curve", Variant())), prop);
		} else {
			Array chans = track.get("_channels", Array());
			for (int c = 0; c < chans.size(); c++) {
				Dictionary ch = _obj(p_objects, chans[c]);
				String name;
				if (ch.has("property")) { // UntypedTrackChannel
					name = ch["property"];
				} else if (type == "cc.animation.ColorTrack") {
					name = c < 4 ? color_channels[c] : "";
				} else if (type == "cc.animation.SizeTrack") {
					name = c < 2 ? size_channels[c] : "";
				} else if (type == "cc.animation.RealTrack") {
					name = "value";
				} else {
					name = c < 4 ? vector_channels[c] : "";
				}
				Dictionary curve = _obj(p_objects, ch.get("_curve", Variant()));
				if (name.is_empty() || Array(curve.get("_times", Array())).is_empty()) {
					continue; // Unused channels (VectorTrack keeps 4) have no keys.
				}
				prop.channel(name) = _read_curve(p_objects, curve, prop);
			}
			if (track.has("_nComponents")) {
				// Drop "w" etc. beyond the declared component count.
				const int n = MAX(0, int(track["_nComponents"]));
				for (int c = n; c < 4; c++) {
					prop.channels.erase(vector_channels[c]);
				}
			}
		}
		if (!prop.channels.is_empty()) {
			r_props.push_back(prop);
		}
	}
}

// Splits a Cocos value into named channels on r_prop for key p_time.
void _add_value_key(Prop &r_prop, double p_time, const Variant &p_value, int p_interp) {
	auto add = [&](const String &p_ch, const Variant &p_v) {
		Key key;
		key.time = p_time;
		key.value = p_v.get_type() == Variant::INT ? Variant(double(p_v)) : p_v;
		key.interp = p_interp;
		r_prop.channel(p_ch).keys.push_back(key);
	};
	if (p_value.get_type() == Variant::DICTIONARY) {
		Dictionary d = p_value;
		const String t = CocosSceneBuilder::type_of(d);
		if (t == "cc.Quat") {
			r_prop.quat = true;
			add("value", d);
			return;
		}
		if (!d.has("__uuid__") && !d.has("__id__")) {
			for (const char *c : { "x", "y", "z", "r", "g", "b", "a", "width", "height" }) {
				if (d.has(c)) {
					add(c, d[c]);
				}
			}
			return;
		}
	}
	add("value", p_value);
}

// 3.0 - 3.2: "_keys" holds shared time arrays, "_curves" the values.
void _read_v3_legacy(const Array &p_objects, const Dictionary &p_clip, LocalVector<Prop> &r_props, PackedStringArray &r_warnings) {
	Array key_sets = p_clip.get("_keys", Array());
	Array curves = p_clip.get("_curves", Array());
	for (int i = 0; i < curves.size(); i++) {
		Dictionary curve = curves[i];
		Prop prop;
		Array modifiers;
		const int common = curve.get("commonTarget", -1); // Shared by several curves.
		const Array commons = p_clip.get("_commonTargets", Array());
		if (common >= 0 && common < commons.size()) {
			modifiers = Array(_obj(p_objects, commons[common]).get("modifiers", Array())).duplicate();
		}
		modifiers.append_array(curve.get("modifiers", Array()));
		bool ok = true;
		for (int m = 0; m < modifiers.size(); m++) {
			if (modifiers[m].get_type() == Variant::STRING) {
				if (prop.property.is_empty()) {
					prop.property = modifiers[m];
				} else if (prop.part.is_empty()) {
					prop.part = modifiers[m];
				} else {
					ok = false;
				}
				continue;
			}
			Dictionary seg = _obj(p_objects, modifiers[m]);
			const String t = CocosSceneBuilder::type_of(seg);
			if (t == "cc.animation.HierarchyPath") {
				prop.path = prop.path.is_empty() ? String(seg.get("path", "")) : prop.path.path_join(seg.get("path", ""));
			} else if (t == "cc.animation.ComponentPath") {
				prop.component = seg.get("component", String());
			} else {
				ok = false;
			}
		}
		Dictionary data = curve.get("data", Dictionary());
		const int key_index = data.get("keys", -1);
		if (!ok || prop.property.is_empty() || key_index < 0 || key_index >= key_sets.size()) {
			r_warnings.push_back("Skipped a legacy animation curve with an unsupported target.");
			continue;
		}
		Array times = key_sets[key_index];
		Array values = data.get("values", Array());
		const int interp = bool(data.get("interpolate", true)) ? INTERP_LINEAR : INTERP_CONSTANT;
		for (int k = 0; k < times.size() && k < values.size(); k++) {
			const bool object = values[k].get_type() == Variant::DICTIONARY && Dictionary(values[k]).has("__uuid__");
			const bool discrete = object || values[k].get_type() == Variant::BOOL || values[k].get_type() == Variant::STRING;
			_note_interp(prop, discrete ? INTERP_CONSTANT : interp);
			_add_value_key(prop, times[k], values[k], discrete ? INTERP_CONSTANT : interp);
		}
		// One easing for all keys, or one per key (sparse: { "0": ... }).
		const Variant easings = data.get("easingMethods", Variant());
		for (KeyValue<String, Curve> &kv : prop.channels) {
			for (uint32_t k = 0; k < kv.value.keys.size(); k++) {
				Variant method = data.get("easingMethod", Variant());
				if (easings.get_type() == Variant::ARRAY && int(k) < Array(easings).size()) {
					method = Array(easings)[k];
				} else if (easings.get_type() == Variant::DICTIONARY) {
					method = Dictionary(easings).get(itos(k), method);
				}
				if (kv.value.keys[k].interp == INTERP_LINEAR) {
					_easing_method(method, kv.value.keys[k]);
				}
			}
		}
		if (!prop.channels.is_empty()) {
			r_props.push_back(prop);
		}
	}
}

// 2.x: cc.AnimationClip with "curveData": { props, comps, paths: { "a/b": { props, comps } } }.
void _read_v2_props(const Dictionary &p_props, const String &p_path, const String &p_component, LocalVector<Prop> &r_props) {
	for (const Variant *k = p_props.next(); k; k = p_props.next(k)) {
		Array frames = p_props[*k];
		Prop prop;
		prop.path = p_path;
		prop.component = p_component;
		prop.property = *k;
		for (int i = 0; i < frames.size(); i++) {
			Dictionary f = frames[i];
			int interp = INTERP_LINEAR;
			const Variant curve = f.get("curve", Variant());
			if (curve.get_type() == Variant::STRING && String(curve) == "constant") {
				interp = INTERP_CONSTANT;
			}
			_note_interp(prop, interp);
			const double t = f.get("frame", 0.0);
			Variant v = f.get("value", Variant());
			auto add = [&](const String &p_ch, const Variant &p_v) {
				Key key;
				key.time = t;
				key.value = p_v.get_type() == Variant::INT ? Variant(double(p_v)) : p_v;
				key.interp = interp;
				if (interp == INTERP_LINEAR) {
					_easing_method(curve, key);
				}
				prop.channel(p_ch).keys.push_back(key);
			};
			if (v.get_type() == Variant::ARRAY) { // [x, y] / [x, y, z]
				Array a = v;
				static const char *names[] = { "x", "y", "z" };
				for (int c = 0; c < a.size() && c < 3; c++) {
					add(names[c], a[c]);
				}
			} else if (v.get_type() == Variant::DICTIONARY && !Dictionary(v).has("__uuid__")) {
				Dictionary d = v;
				for (const char *c : { "x", "y", "z", "r", "g", "b", "a", "width", "height" }) {
					if (d.has(c)) {
						add(c, d[c]);
					}
				}
			} else {
				add("value", v);
			}
		}
		if (!prop.channels.is_empty()) {
			r_props.push_back(prop);
		}
	}
}

void _read_v2(const Dictionary &p_clip, LocalVector<Prop> &r_props) {
	Dictionary data = p_clip.get("curveData", Dictionary());
	auto read_node = [&](const Dictionary &p_node, const String &p_path) {
		_read_v2_props(p_node.get("props", Dictionary()), p_path, String(), r_props);
		Dictionary comps = p_node.get("comps", Dictionary());
		for (const Variant *c = comps.next(); c; c = comps.next(c)) {
			_read_v2_props(comps[*c], p_path, *c, r_props);
		}
	};
	read_node(data, String());
	Dictionary paths = data.get("paths", Dictionary());
	for (const Variant *p = paths.next(); p; p = paths.next(p)) {
		read_node(paths[*p], *p);
	}
}

// Several curves on parts of one property ("x" and "y" of a position, a 2.x width
// and height) become one track: two on the same property would add up.
void _merge_parts(LocalVector<Prop> &r_props) {
	for (Prop &p : r_props) {
		if (p.component.is_empty() && (p.property == "width" || p.property == "height") && p.channels.has("value")) {
			p.part = p.property;
			p.property = "size";
		}
		if (!p.part.is_empty() && p.channels.has("value")) {
			const Curve c = p.channels["value"];
			p.channels.erase("value");
			p.channel(p.part) = c;
		}
	}
	for (uint32_t i = 0; i < r_props.size(); i++) {
		for (uint32_t j = i + 1; j < r_props.size();) {
			Prop &a = r_props[i];
			const Prop &b = r_props[j];
			if (a.part.is_empty() || b.part.is_empty() || a.path != b.path || a.component != b.component || a.property != b.property) {
				j++;
				continue;
			}
			for (const KeyValue<String, Curve> &kv : b.channels) {
				a.channel(kv.key) = kv.value;
			}
			a.all_constant = a.all_constant && b.all_constant;
			r_props.remove_at(j);
		}
	}
}

// --- Emitting Blazium tracks ---

struct Emitter {
	Ref<Animation> anim;
	PackedStringArray *warnings = nullptr;
	double speed = 1.0; // Of the clip: its keys come that much sooner.

	void key(int p_track, double p_time, const Variant &p_value) {
		anim->track_insert_key(p_track, p_time / speed, p_value);
	}

	int track(const NodePath &p_node, const String &p_property, const Prop &p_prop, bool p_discrete = false) {
		const int t = anim->add_track(Animation::TYPE_VALUE);
		String base = String(p_node);
		anim->track_set_path(t, NodePath((base.is_empty() ? String(".") : base) + ":" + p_property));
		if (p_discrete) {
			anim->value_track_set_update_mode(t, Animation::UPDATE_DISCRETE);
		} else if (p_prop.all_constant) {
			anim->track_set_interpolation_type(t, Animation::INTERPOLATION_NEAREST);
		}
		// Cocos holds the last value until the clip starts over.
		anim->track_set_interpolation_loop_wrap(t, false);
		return t;
	}

	void warn(const String &p_msg) {
		if (!warnings->has(p_msg)) {
			warnings->push_back(p_msg);
		}
	}
};

bool _is_on(const Prop &p_prop, double p_time) {
	const Curve *c = p_prop.channels.getptr("value");
	return !c || c->sample(p_time).booleanize();
}

void _emit(Emitter &e, const Prop &p, const Target &tgt, CocosAnimationResolver *p_resolver) {
	const Vector<double> times = p.times();
	const String &prop = p.property;
	const String &comp = p.component;
	const bool v2_node_prop = comp.is_empty();

	// Parts without keys keep the node's own value.
	auto vec3_at = [&](double t, const Vector3 &def) {
		return Vector3(p.num("x", t, def.x), p.num("y", t, def.y), p.num("z", t, def.z));
	};
	auto quat_at = [&](double t) {
		const Curve *c = p.channels.getptr("value");
		return c ? CocosSceneBuilder::to_quat(c->sample(t)) : Quaternion();
	};
	auto color_at = [&](double t) {
		return Color(p.num("r", t, 255) / 255.0, p.num("g", t, 255) / 255.0, p.num("b", t, 255) / 255.0, p.num("a", t, 255) / 255.0);
	};

	// Node transform.
	if (v2_node_prop && prop == "position") {
		const int t = e.track(tgt.node, "position", p);
		for (double time : times) {
			const Vector3 v = vec3_at(time, tgt.rest_position);
			e.key(t, time, tgt.is_2d ? Variant(Vector2(v.x, -v.y) + tgt.position_offset) : Variant(v));
		}
		return;
	}
	if (v2_node_prop && (prop == "x" || prop == "y") && tgt.is_2d) {
		const int t = e.track(tgt.node, "position:" + prop, p);
		for (double time : times) {
			const double v = p.num("value", time);
			e.key(t, time, prop == "y" ? -v + tgt.position_offset.y : v + tgt.position_offset.x);
		}
		return;
	}
	if (v2_node_prop && prop == "scale") {
		const int t = e.track(tgt.node, "scale", p);
		for (double time : times) {
			// 2.x stores uniform scale as a single number.
			const double uniform = p.num("value", time, 1.0);
			const Vector3 v = p.channels.has("value") ? Vector3(uniform, uniform, uniform) : vec3_at(time, tgt.rest_scale);
			e.key(t, time, tgt.is_2d ? Variant(Vector2(v.x, v.y)) : Variant(v));
		}
		return;
	}
	if (v2_node_prop && (prop == "scaleX" || prop == "scaleY")) {
		const int t = e.track(tgt.node, String("scale:") + (prop == "scaleX" ? "x" : "y"), p);
		for (double time : times) {
			e.key(t, time, p.num("value", time, 1.0));
		}
		return;
	}
	if (v2_node_prop && (prop == "eulerAngles" || prop == "angle" || (prop == "rotation" && !p.quat))) {
		if (tgt.is_2d) {
			const int t = e.track(tgt.node, "rotation", p);
			for (double time : times) {
				double deg;
				if (prop == "eulerAngles") {
					deg = p.num("z", time, tgt.rest_euler.z);
				} else if (prop == "angle") {
					deg = p.num("value", time);
				} else {
					deg = -p.num("value", time); // 2.x "rotation" is clockwise.
				}
				e.key(t, time, -Math::deg_to_rad(deg));
			}
		} else {
			// Cocos turns in the order Y, Z, X, which a quaternion takes care of.
			// Turns are split up, so that none is long enough to go the other way.
			const int t = e.track(tgt.node, "quaternion", p);
			for (int i = 0; i < times.size(); i++) {
				const Vector3 at = vec3_at(times[i], tgt.rest_euler);
				e.key(t, times[i], CocosAnimation::euler_to_quaternion(at));
				if (i + 1 < times.size() && !p.all_constant) {
					const Vector3 next = vec3_at(times[i + 1], tgt.rest_euler);
					const Vector3 turn = (next - at).abs();
					const int steps = CLAMP(int(Math::ceil(MAX(turn.x, MAX(turn.y, turn.z)) / 15.0)), 1, 1000);
					for (int s = 1; s < steps; s++) {
						const double f = double(s) / steps;
						e.key(t, Math::lerp(times[i], times[i + 1], f), CocosAnimation::euler_to_quaternion(at.lerp(next, f)));
					}
				}
			}
		}
		return;
	}
	if (v2_node_prop && prop == "rotation" && p.quat) {
		if (tgt.is_2d) {
			const int t = e.track(tgt.node, "rotation", p);
			double previous = 0.0;
			for (int i = 0; i < times.size(); i++) {
				const Quaternion q = quat_at(times[i]);
				double angle = -2.0 * Math::atan2((double)q.z, (double)q.w);
				if (i > 0) {
					angle = previous + Math::wrapf(angle - previous, -Math::PI, Math::PI); // The short way.
				}
				e.key(t, times[i], angle);
				previous = angle;
			}
		} else {
			const int t = e.track(tgt.node, "quaternion", p);
			for (double time : times) {
				e.key(t, time, quat_at(time));
			}
		}
		return;
	}
	if (v2_node_prop && prop == "active") {
		const int t = e.track(tgt.node, "visible", p, true);
		for (double time : times) {
			const Curve *c = p.channels.getptr("value");
			e.key(t, time, c ? c->sample(time).booleanize() : true);
		}
		// Inactive nodes don't run scripts or physics, either.
		const int m = e.track(tgt.node, "process_mode", p, true);
		for (double time : times) {
			e.key(m, time, _is_on(p, time) ? Node::PROCESS_MODE_INHERIT : Node::PROCESS_MODE_DISABLED);
		}
		return;
	}

	// Opacity: cc.UIOpacity, or the 2.x node property. Cascades like Cocos.
	if ((comp == "cc.UIOpacity" || v2_node_prop) && prop == "opacity") {
		const int t = e.track(tgt.node, "modulate:a", p);
		for (double time : times) {
			e.key(t, time, p.num("value", time, 255.0) / 255.0);
		}
		return;
	}

	// Colors.
	if (prop == "color" && (comp == "cc.Sprite" || comp == "cc.Label" || v2_node_prop)) {
		const bool label = comp == "cc.Label" || (v2_node_prop && tgt.visual.is_empty() && !tgt.label.is_empty());
		if (label && !tgt.label.is_empty()) {
			const int t = e.track(tgt.label, "theme_override_colors/font_color", p);
			for (double time : times) {
				e.key(t, time, color_at(time));
			}
		} else {
			const int t = e.track(tgt.visual.is_empty() ? tgt.node : tgt.visual, "self_modulate", p);
			for (double time : times) {
				e.key(t, time, color_at(time));
			}
		}
		return;
	}

	// Sprite frame flipbooks.
	if (comp == "cc.Sprite" && prop == "spriteFrame") {
		const int t = e.track(tgt.visual.is_empty() ? tgt.node : tgt.visual, "texture", p, true);
		const Curve *c = p.channels.getptr("value");
		for (double time : times) {
			e.key(t, time, c ? Variant(p_resolver->load_sprite_frame(c->sample(time))) : Variant());
		}
		return;
	}

	// Label text and size.
	if (comp == "cc.Label" && (prop == "string" || prop == "fontSize")) {
		if (tgt.label.is_empty()) {
			e.warn("Label tracks on '" + p.path + "' have no Label to animate.");
			return;
		}
		const bool text = prop == "string";
		const int t = e.track(tgt.label, text ? "text" : "theme_override_font_sizes/font_size", p, true);
		const Curve *c = p.channels.getptr("value");
		for (double time : times) {
			const Variant v = c ? c->sample(time) : Variant();
			e.key(t, time, text ? Variant(String(v)) : Variant(int(Math::round(double(v)))));
		}
		return;
	}

	// Content size: re-lay out the Control children (sprite rect, label, button).
	if ((comp == "cc.UITransform" && prop == "contentSize") || (v2_node_prop && prop == "size")) {
		if (tgt.control) {
			// Resize the Control, keeping its Cocos anchor point in place.
			const Vector2 anchor_pt = tgt.position + Vector2(tgt.anchor.x * tgt.size.x, (1.0 - tgt.anchor.y) * tgt.size.y);
			const int ts = e.track(tgt.node, "size", p);
			const int tp = e.track(tgt.node, "position", p);
			for (double time : times) {
				const double w = p.num("width", time, tgt.size.x);
				const double h = p.num("height", time, tgt.size.y);
				e.key(ts, time, Vector2(w, h));
				e.key(tp, time, anchor_pt - Vector2(tgt.anchor.x * w, (1.0 - tgt.anchor.y) * h));
			}
			e.warn("Content-size tracks on Controls also animate position; combine them with position tracks by hand if both are animated.");
			return;
		}
		if (tgt.controls.is_empty()) {
			e.warn("Content-size tracks on '" + (p.path.is_empty() ? String("/") : p.path) + "' only resize Control children; this node has none.");
			return;
		}
		for (const NodePath &ctrl : tgt.controls) {
			const int ts = e.track(ctrl, "size", p);
			const int tp = e.track(ctrl, "position", p);
			for (double time : times) {
				const double w = p.num("width", time, tgt.size.x);
				const double h = p.num("height", time, tgt.size.y);
				e.key(ts, time, Vector2(w, h));
				e.key(tp, time, Vector2(-tgt.anchor.x * w, -(1.0 - tgt.anchor.y) * h));
			}
		}
		return;
	}

	e.warn("Animated property '" + (comp.is_empty() ? String() : comp + ".") + prop + "' is not converted.");
}

} // namespace

Array CocosAnimation::load_clip_json(const String &p_path) {
	Ref<FileAccess> f = FileAccess::open(p_path, FileAccess::READ);
	if (f.is_null() || f->get_length() < 2) {
		return Array();
	}
	const String text = f->get_as_utf8_string();
	if (!text.strip_edges().begins_with("[") && !text.strip_edges().begins_with("{")) {
		return Array();
	}
	Variant parsed = JSON::parse_string(text);
	Array arr;
	if (parsed.get_type() == Variant::ARRAY) {
		arr = parsed;
	} else if (parsed.get_type() == Variant::DICTIONARY) {
		arr.push_back(parsed);
	}
	if (arr.is_empty() || CocosSceneBuilder::type_of(arr[0]) != "cc.AnimationClip") {
		return Array();
	}
	return arr;
}

bool CocosAnimation::guess_is_2d(const Array &p_objects) {
	const Dictionary clip = p_objects[0];
	if (clip.has("curveData")) {
		return true; // Creator 2.x animation is almost always 2D.
	}
	for (int i = 0; i < p_objects.size(); i++) {
		if (p_objects[i].get_type() != Variant::DICTIONARY) {
			continue;
		}
		const String component = Dictionary(p_objects[i]).get("component", String());
		if (component == "cc.UITransform" || component == "cc.Sprite" || component == "cc.Label" || component == "cc.UIOpacity") {
			return true;
		}
	}
	return false;
}

Quaternion CocosAnimation::euler_to_quaternion(const Vector3 &p_degrees) {
	const Vector3 r(Math::deg_to_rad(p_degrees.x), Math::deg_to_rad(p_degrees.y), Math::deg_to_rad(p_degrees.z));
	return Basis::from_euler(r, EulerOrder::YZX).get_rotation_quaternion();
}

Ref<Animation> CocosAnimation::convert(const Array &p_objects, CocosAnimationResolver *p_resolver, PackedStringArray &r_warnings) {
	ERR_FAIL_COND_V(p_objects.is_empty(), Ref<Animation>());
	const Dictionary clip = p_objects[0];

	LocalVector<Prop> props;
	if (clip.has("curveData")) {
		_read_v2(clip, props);
	} else if (clip.has("_tracks")) {
		_read_v3(p_objects, clip, props, r_warnings);
	} else if (clip.has("_curves")) {
		_read_v3_legacy(p_objects, clip, props, r_warnings);
	} else {
		r_warnings.push_back("Animation clip '" + String(clip.get("_name", "")) + "' has no tracks in a known format.");
	}

	_merge_parts(props);

	Emitter e;
	e.speed = Math::abs(double(clip.get("speed", 1.0)));
	if (e.speed < 0.0001) {
		e.speed = 1.0; // Would never move.
	}
	e.anim.instantiate();
	e.warnings = &r_warnings;
	e.anim->set_name(clip.get("_name", String()));

	double length = clip.get("_duration", 0.0);
	for (const Prop &p : props) {
		const Vector<double> times = p.times();
		if (!times.is_empty()) {
			length = MAX(length, times[times.size() - 1]);
		}
		const Target tgt = p_resolver->resolve(p.path);
		if (!tgt.found) {
			e.warn("Animation path '" + p.path + "' does not match any node.");
			continue;
		}
		_emit(e, p, tgt, p_resolver);
	}

	// Events call methods on the animated node, where ported scripts go.
	Array events = clip.get("_events", clip.get("events", Array()));
	if (!events.is_empty()) {
		const int t = e.anim->add_track(Animation::TYPE_METHOD);
		e.anim->track_set_path(t, NodePath("."));
		for (int i = 0; i < events.size(); i++) {
			Dictionary ev = events[i];
			Dictionary key;
			key["method"] = StringName(String(ev.get("func", "")));
			key["args"] = ev.get("params", Array());
			e.key(t, ev.get("frame", 0.0), key);
		}
	}

	e.anim->set_length(MAX(length / e.speed, 0.001));
	const int wrap = clip.get("wrapMode", 1);
	// WrapMode: Normal=1, Loop=2, PingPong=22, Reverse=36, LoopReverse=38, PingPongReverse=54.
	if (wrap == 22 || wrap == 54) {
		e.anim->set_loop_mode(Animation::LOOP_PINGPONG);
	} else if (wrap & 2) {
		e.anim->set_loop_mode(Animation::LOOP_LINEAR);
	}
	if (wrap & 32) {
		e.warn("Reverse wrap modes are imported playing forwards.");
	}
	if (e.speed != 1.0) {
		e.anim->set_meta("cocos_speed", e.speed); // Already in the key times; scripts read and set it.
	}
	return e.anim;
}
