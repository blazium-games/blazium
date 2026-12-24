/**************************************************************************/
/*  justamcp_analytics_watch.h                                            */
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

#include "core/os/os.h"
#include "core/variant/array.h"
#include "core/variant/dictionary.h"

// The queue file that the game of this project writes. In the editor,
// Analytics::get_queue_directory() names the editor's own telemetry queue, so
// it must not be used to look at the game.
inline String justamcp_game_analytics_queue_dir() {
	const OS *os = OS::get_singleton();
	if (!os) {
		return String();
	}
	if (os->has_environment("BLAZIUM_ANALYTICS_QUEUE_DIR")) {
		const String env = os->get_environment("BLAZIUM_ANALYTICS_QUEUE_DIR");
		if (!env.is_empty()) {
			return env;
		}
	}
	return os->get_user_data_dir().path_join("analytics");
}

// Returns one page of queued events. Events leave the queue when they are sent,
// so a position alone does not stay valid. An event_id does.
inline Dictionary justamcp_analytics_watch_page(const Array &p_events, const Dictionary &p_params) {
	const int since_index = MAX(0, int(p_params.get("since_index", 0)));
	const int limit = CLAMP(int(p_params.get("limit", 100)), 1, 500);
	const String event_filter = String(p_params.get("event_filter", "")).strip_edges().to_lower();
	const String since_event_id = String(p_params.get("since_event_id", "")).strip_edges();
	const int total = p_events.size();

	int start = since_index;
	bool reset = false;
	if (!since_event_id.is_empty()) {
		start = -1;
		for (int i = total - 1; i >= 0; i--) {
			if (String(Dictionary(p_events[i]).get("event_id", "")) == since_event_id) {
				start = i + 1;
				break;
			}
		}
		reset = start < 0;
	} else if (since_index > total) {
		reset = true;
	}
	if (reset) {
		start = 0;
	}

	Array out_events;
	int next_index = start;
	for (; next_index < total && out_events.size() < limit; next_index++) {
		const Dictionary row = p_events[next_index];
		if (!event_filter.is_empty() && !String(row.get("event", "")).to_lower().contains(event_filter)) {
			continue;
		}
		Dictionary ev = row.duplicate(true);
		ev["index"] = next_index;
		out_events.push_back(ev);
	}

	Dictionary out;
	out["events"] = out_events;
	out["count"] = out_events.size();
	out["total_recorded"] = total;
	out["since_index"] = since_index;
	out["next_index"] = next_index;
	out["next_event_id"] = next_index > 0 ? String(Dictionary(p_events[next_index - 1]).get("event_id", "")) : String();
	out["reset"] = reset;
	out["events_may_be_missed"] = reset;
	// Without an event_id, a queue that was sent and filled up again past
	// since_index looks the same as one that only grew.
	const bool cursor_verified = !since_event_id.is_empty() || since_index == 0 || reset;
	out["cursor_verified"] = cursor_verified;
	if (reset) {
		out["note"] = "The last event you saw is no longer in the queue, so reading restarted at the first queued event. Events that were sent since the last call are missing, and some events may be repeated.";
	} else if (!cursor_verified) {
		out["note"] = "since_index alone cannot show that the queue was sent and filled again. Pass next_event_id as since_event_id when it is not empty.";
	}
	return out;
}
