/**************************************************************************/
/*  haar_dwt.cpp                                                          */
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

#include "stego/haar_dwt.h"

// Full multi-level 1D Haar decomposition, in place.
// Each pass halves the active length: averages go to [0, half) and details to
// [half, 2 * half). When the active length is odd, its last sample has no pair,
// so it is left untouched at index (n - 1) and carried through unchanged.
// For power-of-two lengths this is identical to a plain dyadic Haar transform.
static void haar_1d_fwd(float *v, int n) {
	if (n < 2) {
		return;
	}
	Vector<float> tmp;
	tmp.resize(n);
	while (n >= 2) {
		const int half = n / 2;
		for (int i = 0; i < half; i++) {
			float a = v[i * 2];
			float b = v[i * 2 + 1];
			tmp.write[i] = (a + b) * 0.5f;
			tmp.write[half + i] = (a - b) * 0.5f;
		}
		// Only write back the paired samples; an odd trailing sample stays at v[n - 1].
		for (int i = 0; i < half * 2; i++) {
			v[i] = tmp[i];
		}
		n = half;
	}
}

// Exact inverse of haar_1d_fwd for any length. Replays the forward passes in
// reverse order using the same sequence of active lengths (n, n / 2, n / 4, ...),
// so non-power-of-two lengths reconstruct correctly instead of being scrambled.
static void haar_1d_inv(float *v, int n) {
	if (n < 2) {
		return;
	}
	int lengths[32];
	int count = 0;
	for (int len = n; len >= 2 && count < 32; len /= 2) {
		lengths[count++] = len;
	}
	Vector<float> tmp;
	tmp.resize(n);
	for (int pass = count - 1; pass >= 0; pass--) {
		const int len = lengths[pass];
		const int half = len / 2;
		for (int i = 0; i < half; i++) {
			float s = v[i];
			float d = v[half + i];
			tmp.write[i * 2] = s + d;
			tmp.write[i * 2 + 1] = s - d;
		}
		// The odd trailing sample (if any) was never transformed; leave v[len - 1] as is.
		for (int i = 0; i < half * 2; i++) {
			v[i] = tmp[i];
		}
	}
}

void ObfuscationHaarDWT::forward_2d(Vector<float> &p_data, int p_width, int p_height, int p_levels) {
	int w = p_width;
	int h = p_height;
	Vector<float> row;
	for (int level = 0; level < p_levels; level++) {
		row.resize(w);
		for (int y = 0; y < h; y++) {
			for (int x = 0; x < w; x++) {
				row.write[x] = p_data[y * p_width + x];
			}
			haar_1d_fwd(row.ptrw(), w);
			for (int x = 0; x < w; x++) {
				p_data.write[y * p_width + x] = row[x];
			}
		}
		Vector<float> col;
		col.resize(h);
		for (int x = 0; x < w; x++) {
			for (int y = 0; y < h; y++) {
				col.write[y] = p_data[y * p_width + x];
			}
			haar_1d_fwd(col.ptrw(), h);
			for (int y = 0; y < h; y++) {
				p_data.write[y * p_width + x] = col[y];
			}
		}
		w /= 2;
		h /= 2;
		if (w < 2 || h < 2) {
			break;
		}
	}
}

void ObfuscationHaarDWT::inverse_2d(Vector<float> &p_data, int p_width, int p_height, int p_levels) {
	int dims_w[8];
	int dims_h[8];
	int w = p_width;
	int h = p_height;
	int levels = 0;
	for (int level = 0; level < p_levels && w >= 2 && h >= 2; level++) {
		dims_w[level] = w;
		dims_h[level] = h;
		w /= 2;
		h /= 2;
		levels++;
	}
	for (int level = levels - 1; level >= 0; level--) {
		w = dims_w[level];
		h = dims_h[level];
		Vector<float> col;
		col.resize(h);
		for (int x = 0; x < w; x++) {
			for (int y = 0; y < h; y++) {
				col.write[y] = p_data[y * p_width + x];
			}
			haar_1d_inv(col.ptrw(), h);
			for (int y = 0; y < h; y++) {
				p_data.write[y * p_width + x] = col[y];
			}
		}
		Vector<float> row;
		row.resize(w);
		for (int y = 0; y < h; y++) {
			for (int x = 0; x < w; x++) {
				row.write[x] = p_data[y * p_width + x];
			}
			haar_1d_inv(row.ptrw(), w);
			for (int x = 0; x < w; x++) {
				p_data.write[y * p_width + x] = row[x];
			}
		}
	}
}
