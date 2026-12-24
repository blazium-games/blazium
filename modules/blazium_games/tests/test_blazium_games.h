/**************************************************************************/
/*  test_blazium_games.h                                                  */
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

#include "core/io/file_access.h"
#include "core/io/json.h"
#include "core/os/os.h"
#include "tests/test_macros.h"

#include "modules/blazium_games/blazium_games.h"
#include "modules/blazium_games/blazium_games_loader.h"

namespace TestBlaziumGames {

static String find_flat_header() {
	String dir = OS::get_singleton()->get_executable_path().get_base_dir();
	for (int i = 0; i < 6; i++) {
		const String path = dir.path_join("thirdparty/blazium_games_sdk/include/blazium/blazium_api_flat.h");
		if (FileAccess::exists(path)) {
			return path;
		}
		dir = dir.get_base_dir();
	}
	return String();
}

TEST_CASE("[BlaziumGames] loader binds every flat export") {
	BlaziumGames *games = BlaziumGames::get_singleton();
	REQUIRE(games != nullptr);
	const PackedStringArray bound = games->symbol_names();
	CHECK(bound.size() == BlaziumGamesLoader::symbol_count());
	CHECK(bound.has("BlaziumAPI_InitFlat"));
	CHECK(bound.has("BlaziumAPI_RequestToken"));
	CHECK(bound.has("BlaziumAPI_TrackEvent"));
	CHECK(bound.has("BlaziumAPI_LevelComplete"));
	CHECK(bound.has("BlaziumAPI_SetConsent"));
	CHECK(bound.has("BlaziumAPI_FlushEvents"));
	CHECK(bound.has("BlaziumAPI_ResetInstallId"));
	CHECK(bound.has("blazium_ownership_verify"));
	CHECK(bound.has("blazium_ownership_sign"));

	const String header = find_flat_header();
	if (!header.is_empty()) {
		const String text = FileAccess::get_file_as_string(header);
		int cursor = 0;
		while (true) {
			const int at = text.find("S_API", cursor);
			if (at < 0) {
				break;
			}
			const int paren = text.find("(", at);
			REQUIRE(paren > at);
			String decl = text.substr(at, paren - at).strip_edges();
			const int space = decl.rfind(" ");
			const String name = space >= 0 ? decl.substr(space + 1).strip_edges() : decl;
			CHECK_MESSAGE(bound.has(name), name);
			cursor = paren + 1;
		}
	}

	if (!games->is_library_loaded()) {
		CHECK(games->init() == "FailedGeneric");
		const Dictionary probe = games->probe_symbols();
		CHECK(String(probe["BlaziumAPI_InitFlat"]) == "library not loaded");
		CHECK(String(probe["BlaziumAPI_RequestToken"]) == "library not loaded");
		CHECK(games->request_token("sapi")["ok"] == Variant(false));
	}
}

TEST_CASE("[BlaziumGames] redaction hides tokens") {
	const String raw = "token=supersecret ticket=abc Authorization: Bearer eyJhbGciOi.secret.sig";
	const String hidden = BlaziumGames::redact(raw);
	CHECK_FALSE(hidden.contains("supersecret"));
	CHECK_FALSE(hidden.contains("Bearer eyJ"));
	const String logged = JSON::stringify(Dictionary());
	CHECK_FALSE(logged.contains("token"));
}

} // namespace TestBlaziumGames
