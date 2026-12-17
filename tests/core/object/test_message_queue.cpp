/**************************************************************************/
/*  test_message_queue.cpp                                                */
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

#include "tests/test_macros.h"

TEST_FORCE_LINK(test_message_queue)

#include "core/object/callable_mp.h"
#include "core/object/message_queue.h"
#include "core/object/object.h"

namespace TestMessageQueue {

class QueueTestReceiver : public Object {
	GDCLASS(QueueTestReceiver, Object);

public:
	CallQueue *queue = nullptr;
	int calls = 0;
	int clear_attempt_calls = 0;
	bool trigger_overflow = false;
	bool trigger_clear = false;

	void handle_dict(const Dictionary &p_dict) {
		calls++;
		CHECK(p_dict.has("key"));

		if (trigger_overflow && queue) {
			trigger_overflow = false;
			// Push until the bounded queue overflows and invokes statistics() mid-flush.
			Dictionary extra;
			extra["key"] = 42;
			Variant arg = extra;
			const Variant *args[1] = { &arg };
			Error err = OK;
			for (int i = 0; i < 512; i++) {
				err = queue->push_callablep(callable_mp(this, &QueueTestReceiver::handle_dict), args, 1, false);
				if (err == ERR_OUT_OF_MEMORY) {
					break;
				}
			}
			CHECK_EQ(err, ERR_OUT_OF_MEMORY);
		}
	}

	void handle_clear() {
		clear_attempt_calls++;
		if (trigger_clear && queue) {
			trigger_clear = false;
			ERR_PRINT_OFF;
			queue->clear();
			ERR_PRINT_ON;
		}
	}
};

TEST_CASE("[CallQueue] statistics() during active flush does not double-destroy messages") {
	// Small 2-page queue so overflow triggers statistics() quickly during flush().
	CallQueue queue(nullptr, 2, "TestOverflowQueue");
	QueueTestReceiver *receiver = memnew(QueueTestReceiver);
	receiver->queue = &queue;
	receiver->trigger_overflow = true;

	Dictionary initial;
	initial["key"] = 1;
	Variant arg = initial;
	const Variant *args[1] = { &arg };

	CHECK_EQ(queue.push_callablep(callable_mp(receiver, &QueueTestReceiver::handle_dict), args, 1, false), OK);
	CHECK_EQ(queue.push_callablep(callable_mp(receiver, &QueueTestReceiver::handle_dict), args, 1, false), OK);

	ERR_PRINT_OFF;
	queue.flush();
	ERR_PRINT_ON;

	// Both initial messages plus all messages that fit before OOM must have executed cleanly.
	CHECK_GT(receiver->calls, 2);
	CHECK_FALSE(queue.has_messages());

	memdelete(receiver);
}

TEST_CASE("[CallQueue] clear() during active flush is rejected safely") {
	CallQueue queue(nullptr, 2, "TestClearQueue");
	QueueTestReceiver *receiver = memnew(QueueTestReceiver);
	receiver->queue = &queue;
	receiver->trigger_clear = true;

	CHECK_EQ(queue.push_callablep(callable_mp(receiver, &QueueTestReceiver::handle_clear), nullptr, 0, false), OK);
	CHECK_EQ(queue.push_callablep(callable_mp(receiver, &QueueTestReceiver::handle_clear), nullptr, 0, false), OK);

	queue.flush();

	// Both callbacks must still execute because clear() is ignored while flushing.
	CHECK_EQ(receiver->clear_attempt_calls, 2);
	CHECK_FALSE(queue.has_messages());

	memdelete(receiver);
}

} // namespace TestMessageQueue
