/**************************************************************************/
/*  test_ip.cpp                                                           */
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

TEST_FORCE_LINK(test_ip)

#include "core/io/ip.h"
#include "core/os/os.h"

#ifdef THREADS_ENABLED
#include <atomic>
#include <chrono>
#include <thread>
#endif

namespace TestIP {

TEST_CASE("[IP] resolve_hostname") {
	for (int x = 0; x < 1000; x++) {
		IPAddress IPV4 = IP::get_singleton()->resolve_hostname("localhost", IP::TYPE_IPV4);
		CHECK("127.0.0.1" == String(IPV4));
		IPAddress IPV6 = IP::get_singleton()->resolve_hostname("localhost", IP::TYPE_IPV6);
		CHECK("0:0:0:0:0:0:0:1" == String(IPV6));
	}
}

#ifdef THREADS_ENABLED
static std::atomic<int> lookup_msec;
static std::atomic<int> lookups_running;

class SlowIP : public IP {
	GDSOFTCLASS(SlowIP, IP);

	IP *previous = nullptr;

	static bool _lookup(const char *p_hostname, Type p_type, std::vector<LookupAddress> &r_addresses) {
		lookups_running++;
		std::this_thread::sleep_for(std::chrono::milliseconds(lookup_msec.load()));
		LookupAddress address;
		address.bytes[0] = 10;
		address.bytes[3] = 7;
		r_addresses.push_back(address);
		lookups_running--;
		return true;
	}

public:
	virtual LookupFunction _get_lookup_function() const override { return _lookup; }
	virtual void get_local_interfaces(HashMap<String, Interface_Info> *r_interfaces) const override {}

	SlowIP(IP *p_previous) :
			previous(p_previous) {}
	~SlowIP() { singleton = previous; }
};

static void wait_for_lookups() {
	for (int i = 0; i < 1000 && lookups_running > 0; i++) {
		OS::get_singleton()->delay_usec(10000);
	}
	CHECK(lookups_running == 0);
}

TEST_CASE("[IP] A queued lookup returns its address") {
	lookup_msec = 20;
	IP *ip = memnew(SlowIP(IP::get_singleton()));
	const IP::ResolverID id = ip->resolve_hostname_queue_item("queued.test", IP::TYPE_IPV4);
	for (int i = 0; i < 1000 && ip->get_resolve_item_status(id) == IP::RESOLVER_STATUS_WAITING; i++) {
		OS::get_singleton()->delay_usec(10000);
	}
	CHECK(ip->get_resolve_item_status(id) == IP::RESOLVER_STATUS_DONE);
	CHECK(String(ip->get_resolve_item_address(id)) == "10.0.0.7");
	memdelete(ip);
	wait_for_lookups();
}

TEST_CASE("[IP] The end does not wait for a lookup without an answer") {
	lookup_msec = 4000;
	IP *ip = memnew(SlowIP(IP::get_singleton()));
	ip->resolve_hostname_queue_item("first.test", IP::TYPE_IPV4);
	ip->resolve_hostname_queue_item("second.test", IP::TYPE_IPV4);
	for (int i = 0; i < 1000 && lookups_running == 0; i++) {
		OS::get_singleton()->delay_usec(1000);
	}
	const uint64_t start = OS::get_singleton()->get_ticks_msec();
	memdelete(ip);
	CHECK(OS::get_singleton()->get_ticks_msec() - start < 2000);
	CHECK_MESSAGE(lookups_running == 1, "The second lookup must not start.");
	wait_for_lookups();
}

TEST_CASE("[IP] A lookup may be answered at any moment of the end") {
	for (int msec = 0; msec < 300; msec += 10) {
		lookup_msec = msec;
		IP *ip = memnew(SlowIP(IP::get_singleton()));
		ip->resolve_hostname_queue_item("late.test", IP::TYPE_IPV4);
		OS::get_singleton()->delay_usec((msec % 40) * 1000);
		memdelete(ip);
	}
	wait_for_lookups();
}
#endif // THREADS_ENABLED

} // namespace TestIP
