/**************************************************************************/
/*  test_blazium_games_pack.h                                             */
/**************************************************************************/
/*                         This file is part of:                          */
/*                            BLAZIUM ENGINE                              */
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

#pragma once

#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/os/os.h"
#include "tests/test_macros.h"

#include "modules/blazium_games/blazium_games_pack.h"
#include "modules/modules_enabled.gen.h"

#include <initializer_list>
#ifdef MODULE_AUTOWORK_ENABLED
#include "modules/autowork/autowork_stubber.h"
#endif

namespace TestBlaziumGamesPack {

static Array args(std::initializer_list<Variant> p_items) {
	Array out;
	for (const Variant &item : p_items) {
		out.push_back(item);
	}
	return out;
}

TEST_CASE("[BlaziumGamesPack] data boards crypto and http stay in memory") {
	Ref<BlaziumGamesPackHost> host;
	host.instantiate();
	host->set_kind("sapi");

	host->invoke("data.set", args({ String("global"), String("k"), String("v") }));
	CHECK(String(host->invoke("data.get", args({ String("global"), String("k") }))) == "v");
	host->invoke("data.set", args({ String("channel:live"), String("k"), 3 }));
	CHECK((int)host->invoke("data.get", args({ String("channel:live"), String("k") })) == 3);
	host->invoke("data.set", args({ String("user:player"), String("n"), 1 }));
	CHECK(bool(host->invoke("data.cas", args({ String("user:player"), String("n"), 1, 2 }))));
	CHECK_FALSE(bool(host->invoke("data.cas", args({ String("user:player"), String("n"), 1, 9 }))));

	host->invoke("board.submit", args({ String("scores"), 10, Dictionary() }));
	host->invoke("board.submit", args({ String("scores"), 4, Dictionary() }));
	Array top = host->invoke("board.top", args({ String("scores"), 10 }));
	REQUIRE(top.size() == 1);
	CHECK((double)Dictionary(top[0])["score"] == 10.0);
	CHECK((int)host->invoke("board.count", args({ String("scores") })) == 1);
	Array rank = host->invoke("board.rank", args({ String("scores"), String("player") }));
	CHECK((int)rank[0] == 1);
	Array around = host->invoke("board.around", args({ String("scores"), String("player"), 1 }));
	CHECK(around.size() == 1);
	host->invoke("board.reset", args({ String("scores") }));
	CHECK((int)host->invoke("board.count", args({ String("scores") })) == 0);

	CHECK(String(host->invoke("std.crypto.sha256", args({ String("abc") }))) == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
	Array verdict = host->invoke("std.validate", args({ 1, Dictionary() }));
	Dictionary schema;
	schema["type"] = "number";
	schema["min"] = 5;
	verdict = host->invoke("std.validate", args({ 1, schema }));
	CHECK_FALSE(bool(verdict[0]));

	CHECK(host->invoke("std.random.pick", args({ 7, Array() })).get_type() == Variant::NIL);
	Array list;
	list.push_back("alpha");
	list.push_back("beta");
	CHECK(String(host->invoke("std.random.pick", args({ 7, list }))) == "alpha");
	CHECK(String(host->invoke("std.random.pick", args({ 7, list }))) == "alpha");

	Dictionary reply = host->invoke("api.http", args({ String("https://example.test/hook") }));
	CHECK((int)reply["status"] == 200);
	host->set_http_allow(PackedStringArray(), false);
	Dictionary blocked = host->invoke("system.http_request", args({ String("https://evil.test") }));
	CHECK(bool(blocked["__raise"]));

	host->set_kind("lobby");
	host->set_http_allow(PackedStringArray({ "good.test" }), true);
	Dictionary allowed = host->invoke("system.http_request", args({ String("https://good.test/x") }));
	CHECK((int)allowed["status"] == 200);
	Dictionary denied = host->invoke("system.http_request", args({ String("https://evil.test") }));
	CHECK(String(Dictionary(denied["err"])["code"]) == "not_declared");

	host->invoke("data.set", args({ String("global"), String("shared"), String("yes") }));
	CHECK(String(host->invoke("data.get", args({ String("global"), String("shared") }))) == "yes");
	host->begin_callback();
	host->invoke("data.set", args({ String("lobby"), String("temp"), String("drop") }));
	host->rollback_callback();
	CHECK(host->invoke("data.get", args({ String("lobby"), String("temp") })).get_type() == Variant::NIL);

	CHECK(bool(host->invoke("lobby.ban", args({ String("other") }))));
	CHECK(bool(host->invoke("lobby.start_timer", args({ 5, String("on_timer") }))));
	CHECK(String(host->invoke("user.get_id", args({}))) == "player");
	Dictionary sapi = host->invoke("sapi.call", args({ String("hello"), Dictionary() }));
	CHECK(bool(sapi["ok"]));
}

TEST_CASE("[BlaziumGamesPack] preview script sees dummies and not the os library") {
	Ref<BlaziumGamesPackHost> host;
	host.instantiate();
	host->set_kind("sapi");
	const String source = R"(
t.eq(std.crypto.sha256("abc"), "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad")
local before = std.time.now()
t.clock.advance(5)
t.eq(std.time.now(), before + 5)
data.global:set("k", "v")
t.eq(data.global:get("k"), "v")
t.eq(os, nil)
t.eq(debug, nil)
t.eq(loadstring, nil)
t.ok(api.http({ url = "https://example.test" }).status == 200)
local logic = { handler = function(req) return 200, { ok = true } end }
local status = t.call(logic, {})
t.eq(status, 200)
t.ok(false)
)";
	const Dictionary result = host->eval(source);
	CHECK(bool(result["ok"]));
	CHECK((int)result["failed"] == 1);
	CHECK((int)result["passed"] >= 1);
}

TEST_CASE("[BlaziumGamesPack] custom logic names and lobby manifest") {
	Ref<BlaziumGamesPackHost> host;
	host.instantiate();
	const String root = OS::get_singleton()->get_cache_path().path_join("blazium_games_pack_test");
	Ref<DirAccess> dir = DirAccess::create(DirAccess::ACCESS_FILESYSTEM);
	dir->make_dir_recursive(root);
	Ref<FileAccess> daily = FileAccess::open(root.path_join("daily.luau"), FileAccess::WRITE);
	daily->store_string("return {}\n");
	daily.unref();
	Ref<FileAccess> items = FileAccess::open(root.path_join("items.luau"), FileAccess::WRITE);
	items->store_string("return {}\n");
	items.unref();
	const PackedStringArray sapi_errors = host->validate_sapi_dir(root);
	CHECK(sapi_errors.size() >= 2);

	String huge;
	huge = String("0123456789abcdef").repeat(1100);
	Ref<FileAccess> manifest = FileAccess::open(root.path_join("blazium.json"), FileAccess::WRITE);
	manifest->store_string("{\"uses\":[\"nope\"],\"pad\":\"" + huge + "\"}");
	manifest.unref();
	const PackedStringArray lobby_errors = host->validate_lobby_dir(root);
	bool saw_size = false;
	bool saw_uses = false;
	for (int i = 0; i < lobby_errors.size(); i++) {
		if (lobby_errors[i].contains("16 KiB")) {
			saw_size = true;
		}
		if (lobby_errors[i].contains("unknown uses")) {
			saw_uses = true;
		}
	}
	CHECK(saw_size);
	CHECK(saw_uses);
	dir->remove(root.path_join("daily.luau"));
	dir->remove(root.path_join("items.luau"));
	dir->remove(root.path_join("blazium.json"));
}

#ifdef MODULE_AUTOWORK_ENABLED
TEST_CASE("[BlaziumGamesPack] autowork stub replaces api.http") {
	Ref<BlaziumGamesPackHost> host;
	host.instantiate();
	host->set_kind("sapi");
	Ref<AutoworkStubber> stubber;
	stubber.instantiate();
	Dictionary forced;
	forced["status"] = 418;
	forced["ok"] = true;
	stubber->set_return(host, SNAME("api.http"), forced);
	host->set_stubber(stubber);
	Dictionary reply = host->invoke("api.http", args({ String("https://example.test") }));
	CHECK((int)reply["status"] == 418);
	stubber->clear();
	Dictionary restored = host->invoke("api.http", args({ String("https://example.test") }));
	CHECK((int)restored["status"] == 200);
}
#endif

} // namespace TestBlaziumGamesPack
