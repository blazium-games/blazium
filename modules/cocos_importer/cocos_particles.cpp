/**************************************************************************/
/*  cocos_particles.cpp                                                   */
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

// Particle systems: cc.ParticleSystem (3D, Unity-like modules) becomes a
// CPUParticles3D, cc.ParticleSystem2D (Cocos2d-x style, inline or .plist) a
// CPUParticles2D. CPU particles take their settings directly on the node, so
// nothing depends on a process material.

#include "cocos_scene_builder.h"

#include "core/crypto/crypto_core.h"
#include "core/io/compression.h"
#include "core/io/image.h"
#include "core/io/resource_loader.h"
#include "core/io/xml_parser.h"
#include "scene/2d/cpu_particles_2d.h"
#include "scene/3d/cpu_particles_3d.h"
#include "scene/main/timer.h"
#include "scene/resources/3d/primitive_meshes.h"
#include "scene/resources/canvas_item_material.h"
#include "scene/resources/curve.h"
#include "scene/resources/gradient.h"
#include "scene/resources/image_texture.h"
#include "scene/resources/material.h"

namespace {
// More only come from damaged files, and don't fit in memory.
const int MAX_PARTICLES = 100000;

// cc.CurveRange modes.
enum {
	RANGE_CONSTANT = 0,
	RANGE_CURVE = 1,
	RANGE_TWO_CURVES = 2,
	RANGE_TWO_CONSTANTS = 3,
};
// cc.GradientRange modes.
enum {
	GRAD_COLOR = 0,
	GRAD_GRADIENT = 1,
	GRAD_TWO_COLORS = 2,
	GRAD_TWO_GRADIENTS = 3,
	GRAD_RANDOM_COLOR = 4,
};

Dictionary _deref(const Array &p_objects, const Variant &p_ref) {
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

// Keys of a range's curve (times are already normalized to the lifetime):
// "spline..." is a cc.RealCurve; older files have "curve...", a
// cc.AnimationCurve.
void _range_keys(const Array &p_objects, const Dictionary &p_range, const String &p_name, Vector<double> &r_times, Vector<double> &r_values) {
	const Dictionary curve = _deref(p_objects, p_range.get(p_name, Variant()));
	Array times = curve.get("_times", Array());
	Array values = curve.get("_values", Array());
	for (int i = 0; i < times.size() && i < values.size(); i++) {
		r_times.push_back(times[i]);
		const Variant v = values[i];
		r_values.push_back(v.get_type() == Variant::DICTIONARY ? double(Dictionary(v).get("value", 0.0)) : double(v));
	}
	if (!r_times.is_empty()) {
		return;
	}
	const Array keys = _deref(p_objects, p_range.get(p_name.replace("spline", "curve"), Variant())).get("keyFrames", Array());
	for (const Variant &k : keys) {
		const Dictionary key = _deref(p_objects, k);
		r_times.push_back(key.get("time", 0.0));
		r_values.push_back(key.get("value", 0.0));
	}
}
} // namespace

void CocosSceneBuilder::_curve_range(Doc *p_doc, const Variant &p_ref, double &r_min, double &r_max) const {
	const Dictionary r = _deref(p_doc->objects, p_ref);
	if (r.is_empty()) {
		r_min = r_max = (p_ref.get_type() == Variant::FLOAT || p_ref.get_type() == Variant::INT) ? double(p_ref) : 0.0;
		return;
	}
	const double mult = r.get("multiplier", 1.0);
	switch (int(r.get("mode", RANGE_CONSTANT))) {
		case RANGE_TWO_CONSTANTS:
			r_min = r.get("constantMin", 0.0);
			r_max = r.get("constantMax", 0.0);
			break;
		case RANGE_CURVE:
		case RANGE_TWO_CURVES: {
			// Use the curves' extremes as the range; the shape over the lifetime
			// is applied separately where Blazium supports a curve.
			r_min = DBL_MAX;
			r_max = -DBL_MAX;
			for (const char *k : { "spline", "splineMin", "splineMax" }) {
				Vector<double> t, v;
				_range_keys(p_doc->objects, r, k, t, v);
				for (double x : v) {
					r_min = MIN(r_min, x * mult);
					r_max = MAX(r_max, x * mult);
				}
			}
			if (r_min > r_max) {
				r_min = r_max = 0.0;
			}
		} break;
		default:
			r_min = r_max = r.get("constant", 0.0);
			break;
	}
	if (r_min > r_max) {
		SWAP(r_min, r_max);
	}
}

Ref<Curve> CocosSceneBuilder::_curve_of(Doc *p_doc, const Variant &p_range_ref) const {
	const Dictionary r = _deref(p_doc->objects, p_range_ref);
	const int mode = r.get("mode", RANGE_CONSTANT);
	if (mode != RANGE_CURVE && mode != RANGE_TWO_CURVES) {
		return Ref<Curve>();
	}
	Vector<double> t, v;
	_range_keys(p_doc->objects, r, mode == RANGE_CURVE ? "spline" : "splineMax", t, v);
	if (t.is_empty()) {
		return Ref<Curve>();
	}
	const double mult = r.get("multiplier", 1.0);
	Ref<Curve> c;
	c.instantiate();
	double lo = 0.0, hi = 1.0;
	for (double x : v) {
		lo = MIN(lo, x * mult);
		hi = MAX(hi, x * mult);
	}
	c->set_min_value(lo);
	c->set_max_value(hi);
	for (int i = 0; i < t.size(); i++) {
		c->add_point(Vector2(CLAMP(t[i], 0.0, 1.0), v[i] * mult));
	}
	return c;
}

Ref<Gradient> CocosSceneBuilder::_gradient_of(Doc *p_doc, const Variant &p_range_ref, Color *r_color) const {
	const Dictionary r = _deref(p_doc->objects, p_range_ref);
	if (r.is_empty()) {
		return Ref<Gradient>();
	}
	const int mode = r.get("_mode", r.get("mode", GRAD_COLOR));
	if (r_color) {
		*r_color = to_color(r.get("color", Variant()), Color(1, 1, 1));
	}
	Ref<Gradient> g;
	if (mode == GRAD_TWO_COLORS) {
		g.instantiate();
		g->set_offsets(Vector<float>({ 0.0f, 1.0f }));
		g->set_colors(Vector<Color>({ to_color(r.get("colorMin", Variant())), to_color(r.get("colorMax", Variant())) }));
		return g;
	}
	if (mode != GRAD_GRADIENT && mode != GRAD_TWO_GRADIENTS && mode != GRAD_RANDOM_COLOR) {
		return g;
	}
	const Dictionary grad = _deref(p_doc->objects, r.get(mode == GRAD_TWO_GRADIENTS ? "gradientMax" : "gradient", Variant()));
	Array color_keys = grad.get("colorKeys", Array());
	Array alpha_keys = grad.get("alphaKeys", Array());
	if (color_keys.is_empty() && alpha_keys.is_empty()) {
		return g;
	}
	// Blazium gradients hold RGBA per stop; merge Cocos' separate color and
	// alpha keys by sampling both at every key time.
	auto sample_color = [&](double t) {
		if (color_keys.is_empty()) {
			return Color(1, 1, 1);
		}
		Dictionary prev = _deref(p_doc->objects, color_keys[0]);
		if (t <= double(prev.get("time", 0.0))) {
			return to_color(prev.get("color", Variant()));
		}
		for (int i = 1; i < color_keys.size(); i++) {
			Dictionary next = _deref(p_doc->objects, color_keys[i]);
			const double t0 = prev.get("time", 0.0), t1 = next.get("time", 1.0);
			if (t <= t1) {
				const double f = t1 > t0 ? (t - t0) / (t1 - t0) : 0.0;
				return to_color(prev.get("color", Variant())).lerp(to_color(next.get("color", Variant())), f);
			}
			prev = next;
		}
		return to_color(prev.get("color", Variant()));
	};
	auto sample_alpha = [&](double t) {
		if (alpha_keys.is_empty()) {
			return 1.0;
		}
		Dictionary prev = _deref(p_doc->objects, alpha_keys[0]);
		if (t <= double(prev.get("time", 0.0))) {
			return double(prev.get("alpha", 255)) / 255.0;
		}
		for (int i = 1; i < alpha_keys.size(); i++) {
			Dictionary next = _deref(p_doc->objects, alpha_keys[i]);
			const double t0 = prev.get("time", 0.0), t1 = next.get("time", 1.0);
			if (t <= t1) {
				const double f = t1 > t0 ? (t - t0) / (t1 - t0) : 0.0;
				return Math::lerp(double(prev.get("alpha", 255)), double(next.get("alpha", 255)), f) / 255.0;
			}
			prev = next;
		}
		return double(prev.get("alpha", 255)) / 255.0;
	};
	Vector<double> times;
	for (const Array &keys : { color_keys, alpha_keys }) {
		for (int i = 0; i < keys.size(); i++) {
			const double t = _deref(p_doc->objects, keys[i]).get("time", 0.0);
			if (!times.has(t)) {
				times.push_back(t);
			}
		}
	}
	times.sort();
	Vector<float> offsets;
	Vector<Color> colors;
	for (double t : times) {
		Color c = sample_color(t);
		c.a = sample_alpha(t);
		offsets.push_back(t);
		colors.push_back(c);
	}
	g.instantiate();
	g->set_offsets(offsets);
	g->set_colors(colors);
	return g;
}

// Blazium's one-shot particles emit for a single lifetime. A system that emits
// for a while and stops does so through a timer.
static void _stop_after(Node *p_particles, double p_seconds, bool p_playing) {
	Timer *timer = memnew(Timer);
	timer->set_name("StopEmitting");
	timer->set_one_shot(true);
	timer->set_wait_time(MAX(p_seconds, 0.001));
	timer->set_autostart(p_playing);
	p_particles->add_child(timer, true);
	timer->connect(SNAME("timeout"), Callable(p_particles, "set_emitting").bind(false), Object::CONNECT_PERSIST);
}

Node *CocosSceneBuilder::_make_particles_3d(Doc *p_doc, const Dictionary &c) {
	CPUParticles3D *p = memnew(CPUParticles3D);
	p->set_name("Particles");
	auto obj = [&](const char *p_key) { return _deref(p_doc->objects, prop(c, p_key)); };
	auto module_on = [&](const Dictionary &m) { return !m.is_empty() && bool(m.get("_enable", m.get("enable", false))); };

	double life_min, life_max;
	_curve_range(p_doc, prop(c, "startLifetime"), life_min, life_max);
	life_max = MAX(life_max, 0.01);
	p->set_lifetime(life_max);
	p->set_lifetime_randomness(CLAMP(1.0 - life_min / life_max, 0.0, 1.0));

	double rate_min, rate_max;
	_curve_range(p_doc, prop(c, "rateOverTime"), rate_min, rate_max);
	int burst_count = 0;
	Array bursts = prop(c, "bursts", Array());
	for (int i = 0; i < bursts.size(); i++) {
		const Dictionary b = _deref(p_doc->objects, bursts[i]);
		double bmin, bmax;
		_curve_range(p_doc, b.get("count", Variant()), bmin, bmax);
		burst_count = MIN(burst_count + int(CLAMP(MAX(bmax, double(b.get("maxCount", 0))), 0.0, double(MAX_PARTICLES))), MAX_PARTICLES);
	}
	const int capacity = CLAMP(int(prop(c, "capacity", 100)), 1, MAX_PARTICLES);
	const double from_rate = Math::ceil(rate_max * life_max);
	p->set_amount(int(CLAMP(MAX(from_rate, double(burst_count)), 1.0, double(capacity))));
	if (rate_max <= 0.0 && burst_count > 0) {
		p->set_explosiveness_ratio(1.0); // Bursts only.
	}
	const bool loop = prop(c, "loop", true);
	const bool playing = bool(prop(c, "playOnAwake", true)) && (rate_max > 0.0 || burst_count > 0);
	if (!loop && rate_max > 0.0) {
		_stop_after(p, double(prop(c, "duration", 5.0)) / MAX(0.001, double(prop(c, "simulationSpeed", 1.0))), playing);
	} else {
		p->set_one_shot(!loop);
	}
	p->set_emitting(playing);
	if (rate_max <= 0.0 && burst_count == 0) {
		_warn_once("particles_silent", "Particle systems that only emit by distance are imported stopped.");
	}
	double delay_min, delay_max;
	_curve_range(p_doc, prop(c, "startDelay"), delay_min, delay_max);
	if (delay_max > 0.0) {
		_warn_once("particles_delay", "The start delay of particle systems is not converted.");
	}
	if (bool(prop(c, "prewarm", false))) {
		p->set_pre_process_time(life_max);
	}
	p->set_speed_scale(prop(c, "simulationSpeed", 1.0));
	p->set_use_local_coordinates(int(prop(c, "simulationSpace", 1)) != 0); // World=0, Local=1, Custom=2

	double vmin, vmax;
	_curve_range(p_doc, prop(c, "startSpeed"), vmin, vmax);
	p->set_param_min(CPUParticles3D::PARAM_INITIAL_LINEAR_VELOCITY, vmin);
	p->set_param_max(CPUParticles3D::PARAM_INITIAL_LINEAR_VELOCITY, vmax);
	p->set_direction(Vector3(0, 0, -1)); // Cocos emits along the node's -Z.
	p->set_spread(0.0);

	double smin, smax;
	_curve_range(p_doc, prop(c, bool(prop(c, "startSize3D", false)) ? "startSizeX" : "startSize"), smin, smax);
	if (smax <= 0.0) {
		_curve_range(p_doc, prop(c, "startSizeX"), smin, smax);
	}
	p->set_param_min(CPUParticles3D::PARAM_SCALE, smin);
	p->set_param_max(CPUParticles3D::PARAM_SCALE, smax);

	double rmin, rmax;
	_curve_range(p_doc, prop(c, "startRotationZ"), rmin, rmax);
	p->set_param_min(CPUParticles3D::PARAM_ANGLE, Math::rad_to_deg(rmin));
	p->set_param_max(CPUParticles3D::PARAM_ANGLE, Math::rad_to_deg(rmax));

	double gmin, gmax;
	_curve_range(p_doc, prop(c, "gravityModifier"), gmin, gmax);
	Vector3 gravity(0, -9.8 * gmax, 0);

	Color start_color(1, 1, 1);
	Ref<Gradient> initial = _gradient_of(p_doc, prop(c, "startColor"), &start_color);
	p->set_color(start_color);
	if (initial.is_valid()) {
		p->set_color(Color(1, 1, 1));
		p->set_color_initial_ramp(initial);
	}

	const Dictionary shape = obj("shapeModule");
	if (module_on(shape)) {
		// ShapeType: Box=0, Circle=1, Cone=2, Sphere=3, Hemisphere=4.
		const int type = shape.get("_shapeType", shape.get("shapeType", 2));
		const double radius = shape.get("radius", 1.0);
		const Vector3 scale = to_vec3(shape.get("_scale", Variant()), Vector3(1, 1, 1));
		switch (type) {
			case 0:
				p->set_emission_shape(CPUParticles3D::EMISSION_SHAPE_BOX);
				p->set_emission_box_extents(scale * 0.5);
				break;
			case 1:
				p->set_emission_shape(CPUParticles3D::EMISSION_SHAPE_RING);
				p->set_emission_ring_axis(Vector3(0, 0, 1));
				p->set_emission_ring_radius(radius);
				p->set_emission_ring_inner_radius(radius * (1.0 - double(shape.get("radiusThickness", 1.0))));
				p->set_emission_ring_height(0.0);
				p->set_spread(90.0);
				p->set_flatness(1.0);
				break;
			case 3:
			case 4:
				p->set_emission_shape(CPUParticles3D::EMISSION_SHAPE_SPHERE);
				p->set_emission_sphere_radius(radius);
				p->set_spread(type == 3 ? 180.0 : 90.0);
				break;
			default: // Cone: emit within the cone angle around -Z.
				p->set_emission_shape(radius > 0.001 ? CPUParticles3D::EMISSION_SHAPE_SPHERE : CPUParticles3D::EMISSION_SHAPE_POINT);
				p->set_emission_sphere_radius(radius);
				p->set_spread(Math::rad_to_deg(double(shape.get("_angle", Math::deg_to_rad(25.0)))));
				break;
		}
	}

	const Dictionary col_mod = obj("colorOverLifetimeModule");
	if (module_on(col_mod)) {
		Ref<Gradient> ramp = _gradient_of(p_doc, col_mod.get("color", Variant()), nullptr);
		if (ramp.is_valid()) {
			p->set_color_ramp(ramp);
		}
	}
	const Dictionary size_mod = obj("sizeOvertimeModule");
	if (module_on(size_mod)) {
		Ref<Curve> curve = _curve_of(p_doc, size_mod.get(bool(size_mod.get("separateAxes", false)) ? "x" : "size", Variant()));
		if (curve.is_valid()) {
			p->set_param_curve(CPUParticles3D::PARAM_SCALE, curve);
		}
	}
	const Dictionary force_mod = obj("forceOvertimeModule");
	if (module_on(force_mod)) {
		double fx0, fx1, fy0, fy1, fz0, fz1;
		_curve_range(p_doc, force_mod.get("x", Variant()), fx0, fx1);
		_curve_range(p_doc, force_mod.get("y", Variant()), fy0, fy1);
		_curve_range(p_doc, force_mod.get("z", Variant()), fz0, fz1);
		gravity += Vector3((fx0 + fx1) * 0.5, (fy0 + fy1) * 0.5, (fz0 + fz1) * 0.5);
	}
	p->set_gravity(gravity);
	const Dictionary rot_mod = obj("rotationOvertimeModule");
	if (module_on(rot_mod)) {
		double z0, z1;
		_curve_range(p_doc, rot_mod.get("z", Variant()), z0, z1);
		p->set_param_min(CPUParticles3D::PARAM_ANGULAR_VELOCITY, Math::rad_to_deg(z0));
		p->set_param_max(CPUParticles3D::PARAM_ANGULAR_VELOCITY, Math::rad_to_deg(z1));
	}
	for (const char *unsupported : { "velocityOvertimeModule", "limitVelocityOvertimeModule", "trailModule", "noiseModule" }) {
		if (module_on(obj(unsupported))) {
			_warn_once(String("particles_") + unsupported, String("Particle module '") + unsupported + "' is not converted.");
		}
	}

	// Rendering: a camera-facing quad with the particle material's texture.
	Ref<StandardMaterial3D> mat;
	mat.instantiate();
	mat->set_billboard_mode(BaseMaterial3D::BILLBOARD_PARTICLES);
	mat->set_shading_mode(BaseMaterial3D::SHADING_MODE_UNSHADED);
	mat->set_flag(BaseMaterial3D::FLAG_ALBEDO_FROM_VERTEX_COLOR, true);
	mat->set_transparency(BaseMaterial3D::TRANSPARENCY_ALPHA);
	Array mats = prop(c, "materials", Array());
	const Dictionary renderer = obj("renderer");
	Variant mat_ref = mats.size() > 0 ? mats[0] : renderer.get("_cpuMaterial", renderer.get("_mainMaterial", Variant()));
	if (Ref<StandardMaterial3D> src = _load_material(mat_ref); src.is_valid()) {
		mat->set_texture(BaseMaterial3D::TEXTURE_ALBEDO, src->get_texture(BaseMaterial3D::TEXTURE_ALBEDO));
		mat->set_albedo(src->get_albedo());
	}
	if (Ref<Texture2D> tex = _load_asset(renderer.get("_mainTexture", Variant()), "Texture2D"); tex.is_valid()) {
		mat->set_texture(BaseMaterial3D::TEXTURE_ALBEDO, tex);
	}
	const Dictionary anim_mod = obj("textureAnimationModule");
	if (module_on(anim_mod)) {
		mat->set_particles_anim_h_frames(MAX(1, int(anim_mod.get("numTilesX", 1))));
		mat->set_particles_anim_v_frames(MAX(1, int(anim_mod.get("numTilesY", 1))));
		mat->set_particles_anim_loop(true);
		const double cycles = MAX(1.0, double(anim_mod.get("cycleCount", 1)));
		p->set_param_min(CPUParticles3D::PARAM_ANIM_SPEED, cycles);
		p->set_param_max(CPUParticles3D::PARAM_ANIM_SPEED, cycles);
	}
	Ref<Mesh> mesh;
	if (int(renderer.get("_renderMode", 0)) == 4) { // Mesh particles
		mesh = _load_mesh(renderer.get("_mesh", Variant()), String());
	}
	if (mesh.is_null()) {
		Ref<QuadMesh> quad;
		quad.instantiate();
		quad->set_size(Size2(1, 1));
		mesh = quad;
	} else {
		mat->set_billboard_mode(BaseMaterial3D::BILLBOARD_DISABLED);
	}
	p->set_mesh(mesh);
	p->set_material_override(mat); // The mesh can be a model's, which others use.
	return p;
}

// --- 2D -------------------------------------------------------------------

namespace {
// Reads a Cocos2d-x particle .plist into a flat dictionary.
Dictionary _read_plist(const String &p_path) {
	Dictionary out;
	Ref<XMLParser> xml;
	xml.instantiate();
	if (xml->open(p_path) != OK) {
		return out;
	}
	String key;
	String element;
	int depth = 0;
	while (xml->read() == OK) {
		switch (xml->get_node_type()) {
			case XMLParser::NODE_ELEMENT:
				element = xml->get_node_name();
				if (element == "dict") {
					depth++;
				} else if ((element == "true" || element == "false") && depth == 1 && !key.is_empty()) {
					out[key] = element == "true";
					key = String();
				}
				break;
			case XMLParser::NODE_ELEMENT_END:
				if (xml->get_node_name() == "dict") {
					depth--;
				}
				element = String();
				break;
			case XMLParser::NODE_TEXT: {
				if (depth != 1 || element.is_empty()) {
					break;
				}
				const String text = xml->get_node_data().strip_edges();
				if (element == "key") {
					key = text;
				} else if (!key.is_empty()) {
					if (element == "real") {
						out[key] = text.to_float();
					} else if (element == "integer") {
						out[key] = text.to_int();
					} else {
						out[key] = text;
					}
					key = String();
				}
			} break;
			default:
				break;
		}
	}
	return out;
}

// The texture embedded in a particle plist: base64 of a gzip'd PNG.
Ref<Texture2D> _plist_embedded_texture(const String &p_b64) {
	if (p_b64.is_empty()) {
		return Ref<Texture2D>();
	}
	const CharString cs = p_b64.utf8();
	Vector<uint8_t> raw;
	raw.resize(cs.length());
	size_t len = 0;
	if (CryptoCore::b64_decode(raw.ptrw(), raw.size(), &len, (const uint8_t *)cs.get_data(), cs.length()) != OK) {
		return Ref<Texture2D>();
	}
	raw.resize(len);
	Vector<uint8_t> png;
	if (raw.size() > 2 && raw[0] == 0x1f && raw[1] == 0x8b) {
		if (Compression::decompress_dynamic(&png, 16 * 1024 * 1024, raw.ptr(), raw.size(), Compression::MODE_GZIP) != OK) {
			return Ref<Texture2D>();
		}
	} else {
		png = raw;
	}
	Ref<Image> img;
	img.instantiate();
	if (img->load_png_from_buffer(png) != OK) {
		return Ref<Texture2D>();
	}
	return ImageTexture::create_from_image(img);
}
} // namespace

Node *CocosSceneBuilder::_make_particles_2d(Doc *p_doc, const Dictionary &c) {
	CPUParticles2D *p = memnew(CPUParticles2D);
	p->set_name("Particles");

	// Values come from the component when "custom" is ticked, from the .plist
	// otherwise. Map both to one set of names.
	const bool custom = prop(c, "custom", false);
	const String plist_path = _resolve_path(prop(c, "file"));
	Dictionary plist = plist_path.is_empty() ? Dictionary() : _read_plist(plist_path);
	auto num = [&](const char *p_comp_key, const char *p_plist_key, double p_default) -> double {
		if ((custom || plist.is_empty()) && prop(c, p_comp_key).get_type() != Variant::NIL) {
			return prop(c, p_comp_key);
		}
		if (plist.has(p_plist_key)) {
			return plist[p_plist_key];
		}
		return prop(c, p_comp_key, p_default);
	};
	auto col = [&](const char *p_comp_key, const char *p_plist_prefix, const Color &p_default) -> Color {
		if ((custom || plist.is_empty()) && prop(c, p_comp_key).get_type() == Variant::DICTIONARY) {
			return to_color(prop(c, p_comp_key), p_default);
		}
		const String pre = p_plist_prefix;
		if (plist.has(pre + "Red")) {
			return Color(plist.get(pre + "Red", 1.0), plist.get(pre + "Green", 1.0), plist.get(pre + "Blue", 1.0), plist.get(pre + "Alpha", 1.0));
		}
		return to_color(prop(c, p_comp_key), p_default);
	};

	const int total = CLAMP(int(num("totalParticles", "maxParticles", 150)), 1, MAX_PARTICLES);
	const double duration = num("duration", "duration", -1.0);
	const double life = MAX(0.01, num("life", "particleLifespan", 1.0));
	const double life_var = Math::abs(num("lifeVar", "particleLifespanVariance", 0.0));
	double rate = num("emissionRate", "emissionRate", 0.0);
	if (rate <= 0.0) {
		rate = total / life;
	}
	const double lifetime = life + life_var;
	p->set_lifetime(lifetime);
	p->set_lifetime_randomness(CLAMP(2.0 * life_var / lifetime, 0.0, 1.0));
	p->set_amount(int(CLAMP(Math::ceil(rate * lifetime), 1.0, double(total))));
	const bool playing = prop(c, "playOnLoad", true);
	if (duration >= 0.0) {
		_stop_after(p, duration, playing);
	}
	p->set_emitting(playing);
	p->set_use_local_coordinates(int(num("positionType", "positionType", 0)) == 2); // FREE, RELATIVE, GROUPED

	const double angle = Math::deg_to_rad(num("angle", "angle", 90.0));
	p->set_direction(Vector2(Math::cos(angle), -Math::sin(angle)));
	p->set_spread(MIN(180.0, Math::abs(num("angleVar", "angleVariance", 0.0))));

	const double speed = num("speed", "speed", 0.0), speed_var = Math::abs(num("speedVar", "speedVariance", 0.0));
	p->set_param_min(CPUParticles2D::PARAM_INITIAL_LINEAR_VELOCITY, MAX(0.0, speed - speed_var));
	p->set_param_max(CPUParticles2D::PARAM_INITIAL_LINEAR_VELOCITY, speed + speed_var);
	Vector2 gravity;
	if ((custom || plist.is_empty()) && prop(c, "gravity").get_type() == Variant::DICTIONARY) {
		gravity = to_vec2(prop(c, "gravity"));
	} else {
		gravity = Vector2(plist.get("gravityx", 0.0), plist.get("gravityy", 0.0));
	}
	p->set_gravity(Vector2(gravity.x, -gravity.y));
	const double radial = num("radialAccel", "radialAcceleration", 0.0), radial_var = Math::abs(num("radialAccelVar", "radialAccelVariance", 0.0));
	p->set_param_min(CPUParticles2D::PARAM_RADIAL_ACCEL, radial - radial_var);
	p->set_param_max(CPUParticles2D::PARAM_RADIAL_ACCEL, radial + radial_var);
	// Y-down reverses the sense of tangential acceleration.
	const double tangential = num("tangentialAccel", "tangentialAcceleration", 0.0), tangential_var = Math::abs(num("tangentialAccelVar", "tangentialAccelVariance", 0.0));
	p->set_param_min(CPUParticles2D::PARAM_TANGENTIAL_ACCEL, -tangential - tangential_var);
	p->set_param_max(CPUParticles2D::PARAM_TANGENTIAL_ACCEL, -tangential + tangential_var);
	if (int(num("emitterMode", "emitterType", 0)) == 1) {
		// Radius mode orbits the emitter; approximate with orbit velocity.
		const double rps = num("rotatePerS", "rotatePerSecond", 0.0) / 360.0;
		p->set_param_min(CPUParticles2D::PARAM_ORBIT_VELOCITY, -rps);
		p->set_param_max(CPUParticles2D::PARAM_ORBIT_VELOCITY, -rps);
		p->set_emission_shape(CPUParticles2D::EMISSION_SHAPE_RING);
		p->set_emission_ring_radius(num("startRadius", "maxRadius", 0.0));
		p->set_emission_ring_inner_radius(num("startRadius", "maxRadius", 0.0));
		_warn_once("particles_radius", "2D particles in radius mode are approximated with a ring emitter and orbit velocity.");
	} else {
		Vector2 pos_var;
		if ((custom || plist.is_empty()) && prop(c, "posVar").get_type() == Variant::DICTIONARY) {
			pos_var = to_vec2(prop(c, "posVar"));
		} else {
			pos_var = Vector2(plist.get("sourcePositionVariancex", 0.0), plist.get("sourcePositionVariancey", 0.0));
		}
		if (pos_var != Vector2()) {
			p->set_emission_shape(CPUParticles2D::EMISSION_SHAPE_RECTANGLE);
			p->set_emission_rect_extents(pos_var.abs());
		}
	}

	// Texture: sprite frame, the plist's texture reference, or its embedded image.
	Ref<Texture2D> tex;
	if (prop(c, "spriteFrame").get_type() == Variant::DICTIONARY) {
		tex = sprite_frame_texture(prop(c, "spriteFrame"));
	}
	if (tex.is_null() && plist.has("spriteFrameUuid")) {
		Dictionary ref;
		ref["__uuid__"] = plist["spriteFrameUuid"];
		tex = sprite_frame_texture(ref);
	}
	if (tex.is_null() && plist.has("textureFileName") && !plist_path.is_empty()) {
		const String tex_path = plist_path.get_base_dir().path_join(plist["textureFileName"]);
		if (ResourceLoader::exists(db->resource_path(tex_path), "Texture2D")) {
			tex = ResourceLoader::load(db->resource_path(tex_path), "Texture2D");
		}
	}
	if (tex.is_null()) {
		tex = _plist_embedded_texture(plist.get("textureImageData", String()));
	}
	if (tex.is_null()) {
		// Like Cocos' built-in particle texture: a soft white dot. Without a
		// texture Blazium would draw hard squares.
		static const int SIZE = 32;
		Ref<Image> img = Image::create_empty(SIZE, SIZE, false, Image::FORMAT_RGBA8);
		for (int y = 0; y < SIZE; y++) {
			for (int x = 0; x < SIZE; x++) {
				const float d = Vector2(x + 0.5f - SIZE * 0.5f, y + 0.5f - SIZE * 0.5f).length() / (SIZE * 0.5f);
				const float a = CLAMP(1.0f - d, 0.0f, 1.0f);
				img->set_pixel(x, y, Color(1, 1, 1, a * a));
			}
		}
		tex = ImageTexture::create_from_image(img);
		tex->set_name("cocos_default_particle");
		_warn_once("particle_default_tex", "2D particle systems without a texture use a generated soft-dot texture.");
	}
	p->set_texture(tex);
	const double tex_w = tex.is_valid() ? MAX(1.0f, tex->get_size().x) : 1.0;

	// Sizes are in pixels; Blazium scales the texture.
	const double start = num("startSize", "startParticleSize", 32.0), start_var = Math::abs(num("startSizeVar", "startParticleSizeVariance", 0.0));
	double end = num("endSize", "finishParticleSize", -1.0);
	if (end < 0.0) {
		end = start; // START_SIZE_EQUAL_TO_END_SIZE
	}
	p->set_param_min(CPUParticles2D::PARAM_SCALE, MAX(0.0, start - start_var) / tex_w);
	p->set_param_max(CPUParticles2D::PARAM_SCALE, (start + start_var) / tex_w);
	if (start > 0.0 && !Math::is_equal_approx(start, end)) {
		Ref<Curve> curve;
		curve.instantiate();
		curve->set_max_value(MAX(1.0, end / start));
		curve->add_point(Vector2(0, 1));
		curve->add_point(Vector2(1, end / start));
		p->set_param_curve(CPUParticles2D::PARAM_SCALE, curve);
	}
	const double spin = num("startSpin", "rotationStart", 0.0), spin_var = Math::abs(num("startSpinVar", "rotationStartVariance", 0.0));
	const double end_spin = num("endSpin", "rotationEnd", spin);
	p->set_param_min(CPUParticles2D::PARAM_ANGLE, spin - spin_var);
	p->set_param_max(CPUParticles2D::PARAM_ANGLE, spin + spin_var);
	if (!Math::is_equal_approx(spin, end_spin)) {
		const double av = (end_spin - spin) / life;
		p->set_param_min(CPUParticles2D::PARAM_ANGULAR_VELOCITY, av);
		p->set_param_max(CPUParticles2D::PARAM_ANGULAR_VELOCITY, av);
	}
	if (bool(num("rotationIsDir", "rotationIsDir", 0.0))) {
		p->set_particle_flag(CPUParticles2D::PARTICLE_FLAG_ALIGN_Y_TO_VELOCITY, true);
	}

	const Color start_color = col("startColor", "startColor", Color(1, 1, 1));
	const Color end_color = col("endColor", "finishColor", Color(1, 1, 1, 0));
	Ref<Gradient> ramp;
	ramp.instantiate();
	ramp->set_offsets(Vector<float>({ 0.0f, 1.0f }));
	ramp->set_colors(Vector<Color>({ start_color, end_color }));
	p->set_color_ramp(ramp);
	const Color color_var = col("startColorVar", "startColorVariance", Color(0, 0, 0, 0));
	if (color_var.r + color_var.g + color_var.b + color_var.a > 0.0) {
		Ref<Gradient> initial;
		initial.instantiate();
		initial->set_offsets(Vector<float>({ 0.0f, 1.0f }));
		const Color low(1.0 - color_var.r * 0.5, 1.0 - color_var.g * 0.5, 1.0 - color_var.b * 0.5, 1.0 - color_var.a * 0.5);
		initial->set_colors(Vector<Color>({ low, Color(1, 1, 1, 1) }));
		p->set_color_initial_ramp(initial);
	}

	// Additive blending (destination factor ONE), the classic glow look.
	const int dst = (custom || plist.is_empty()) ? int(prop(c, "dstBlendFactor", 4)) : int(plist.get("blendFuncDestination", 771));
	if (dst == 1) {
		Ref<CanvasItemMaterial> m;
		m.instantiate();
		m->set_blend_mode(CanvasItemMaterial::BLEND_MODE_ADD);
		p->set_material(m);
	}
	return p;
}
