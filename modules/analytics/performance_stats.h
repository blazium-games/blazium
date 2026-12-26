/**************************************************************************/
/*  performance_stats.h                                                   */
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

#include <cmath>
#include <cstdint>
#include <cstring>

// Plain arithmetic for performance windows. Nothing here allocates, reads a
// file or needs the engine, so it can run in every frame and be tested alone.

struct PerformanceValue {
	uint64_t count = 0;
	double sum = 0.0;
	double lowest = 0.0;
	double highest = 0.0;

	// Only a level that the game measures itself can be below zero.
	void add(double p_value, bool p_signed = false) {
		if (!std::isfinite(p_value) || (p_value < 0.0 && !p_signed)) {
			return;
		}
		lowest = count == 0 || p_value < lowest ? p_value : lowest;
		highest = count == 0 || p_value > highest ? p_value : highest;
		sum += p_value;
		count++;
	}

	void clear() { *this = PerformanceValue(); }
};

// The bucket layout of the metrics service. Bucket 0 holds values up to 2^-10,
// bucket i values up to 2^(i/8 - 10), and bucket 401 everything above 2^40.
struct PerformanceHistogram {
	static constexpr int BUCKET_COUNT = 402;

	PerformanceValue value;
	uint32_t buckets[BUCKET_COUNT] = {};

	static int bucket_of(double p_value) {
		if (p_value <= upper(0)) {
			return 0;
		}
		if (p_value > upper(400)) {
			return 401;
		}
		int i = int(std::ceil((std::log2(p_value) + 10.0) * 8.0));
		i = i < 1 ? 1 : (i > 400 ? 400 : i);
		// The logarithm can round a value on a bound to the wrong side.
		if (p_value <= upper(i - 1)) {
			i--;
		} else if (p_value > upper(i)) {
			i++;
		}
		return i;
	}

	static double upper(int p_bucket) { return std::exp2(p_bucket / 8.0 - 10.0); }

	void add(double p_value) {
		if (!std::isfinite(p_value) || p_value < 0.0) {
			return;
		}
		value.add(p_value);
		buckets[bucket_of(p_value)]++;
	}

	void clear() { *this = PerformanceHistogram(); }
};

// Decides what one pass of the main loop means: an ordinary frame, a frame that
// loaded a scene, or a gap that says nothing about the game.
class PerformanceFrameGate {
public:
	static constexpr uint64_t MAX_LOADING_USEC = 10000000;
	static constexpr uint64_t MAX_GAP_USEC = 60000000;

	enum Kind {
		SKIPPED,
		FRAME,
		LOADING,
		SCENE_CHANGED,
	};

	struct Result {
		Kind kind = SKIPPED;
		double msec = 0.0;
	};

private:
	uint64_t last = 0;
	uint64_t scene = 0;
	uint64_t loading = 0;
	bool background = false;

public:
	// The first frame after this call has no length: it would include the pause.
	void set_background(bool p_background) {
		background = p_background;
		last = 0;
		loading = 0;
	}

	bool is_background() const { return background; }

	void reset() {
		last = 0;
		loading = 0;
	}

	// p_scene is any number that differs between scene instances, or 0 for none.
	Result step(uint64_t p_now, uint64_t p_scene) {
		Result out;
		if (background) {
			return out;
		}
		const uint64_t length = last != 0 && p_now > last ? p_now - last : 0;
		const bool known = last != 0 && length <= MAX_GAP_USEC;
		last = p_now;
		if (p_scene != scene || loading != 0) {
			loading += known ? length : 0;
			if (p_scene == 0 && known && loading < MAX_LOADING_USEC) {
				out.kind = LOADING; // The old scene is gone and the new one is not there yet.
				return out;
			}
			scene = p_scene;
			out.kind = SCENE_CHANGED;
			out.msec = p_scene != 0 ? loading / 1000.0 : 0.0;
			loading = 0;
			return out;
		}
		if (known) {
			out.kind = FRAME;
			out.msec = length / 1000.0;
		}
		return out;
	}
};

// How much was sent in the last hour, by the minute. The minute that is only
// partly older than an hour still counts.
class PerformanceByteBudget {
	static constexpr int MINUTES = 61;
	uint32_t used[MINUTES] = {};
	uint64_t minute = 0;

public:
	bool take(uint64_t p_msec, uint32_t p_bytes, uint32_t p_limit) {
		const uint64_t now = p_msec / 60000;
		if (now >= minute + MINUTES) {
			memset(used, 0, sizeof(used));
		} else {
			for (uint64_t i = minute + 1; i <= now; i++) {
				used[i % MINUTES] = 0;
			}
		}
		minute = now;
		uint64_t total = p_bytes;
		for (uint32_t bytes : used) {
			total += bytes;
		}
		if (total > p_limit) {
			return false;
		}
		used[now % MINUTES] += p_bytes;
		return true;
	}
};

// Growth of a counter that other code may set back to zero at any time.
inline uint32_t performance_counter_growth(uint32_t p_before, uint32_t p_now) {
	return p_now >= p_before ? p_now - p_before : p_now;
}
