/**************************************************************************/
/*  llama_cpp_text_utils.h                                                */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             BLAZIUM ENGINE                             */
/*                          https://blazium.app                           */
/**************************************************************************/

#pragma once

#include <cstddef>
#include <string>
#include <vector>

// Pure helpers for streaming generated text: UTF-8 boundary handling and stop-sequence matching.
// Kept free of engine dependencies so they can be exercised directly by unit tests.
namespace LlamaCppText {

// Returns the largest index <= p_index that starts a UTF-8 code point (never inside a multi-byte sequence).
inline size_t utf8_boundary_at_or_before(const std::string &p_bytes, size_t p_index) {
	if (p_index >= p_bytes.size()) {
		return p_bytes.size();
	}
	while (p_index > 0 && (static_cast<unsigned char>(p_bytes[p_index]) & 0xC0) == 0x80) {
		--p_index;
	}
	return p_index;
}

// Length of the prefix that contains only complete UTF-8 sequences. A trailing partial sequence is excluded
// so it can be held back until the next token completes it.
inline size_t utf8_complete_length(const std::string &p_bytes) {
	const size_t n = p_bytes.size();
	for (size_t back = 1; back <= 4 && back <= n; ++back) {
		unsigned char c = static_cast<unsigned char>(p_bytes[n - back]);
		if ((c & 0xC0) == 0x80) {
			continue; // continuation byte, keep looking for the lead byte
		}
		size_t need = 1;
		if ((c & 0x80) == 0) {
			need = 1;
		} else if ((c & 0xE0) == 0xC0) {
			need = 2;
		} else if ((c & 0xF0) == 0xE0) {
			need = 3;
		} else if ((c & 0xF8) == 0xF0) {
			need = 4;
		}
		if (back < need) {
			return n - back;
		}
		return n;
	}
	return n;
}

// Longest stop sequence length in bytes (0 if none).
inline size_t max_stop_length(const std::vector<std::string> &p_stops) {
	size_t longest = 0;
	for (const std::string &s : p_stops) {
		if (s.size() > longest) {
			longest = s.size();
		}
	}
	return longest;
}

// Earliest position >= p_from where any non-empty stop sequence begins. Returns npos when none matches.
// r_match_len receives the length of the matched stop sequence.
inline size_t find_first_stop(const std::string &p_text, const std::vector<std::string> &p_stops, size_t p_from, size_t &r_match_len) {
	size_t best = std::string::npos;
	r_match_len = 0;
	for (const std::string &s : p_stops) {
		if (s.empty()) {
			continue;
		}
		size_t pos = p_text.find(s, p_from);
		if (pos != std::string::npos && (best == std::string::npos || pos < best)) {
			best = pos;
			r_match_len = s.size();
		}
	}
	return best;
}

// Returns p_text truncated before the first stop sequence (or unchanged when none matches).
inline std::string trim_at_stop(const std::string &p_text, const std::vector<std::string> &p_stops) {
	size_t len = 0;
	size_t pos = find_first_stop(p_text, p_stops, 0, len);
	if (pos == std::string::npos) {
		return p_text;
	}
	return p_text.substr(0, pos);
}

} // namespace LlamaCppText
