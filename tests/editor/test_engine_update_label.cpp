/**************************************************************************/
/*  test_engine_update_label.cpp                                          */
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

TEST_FORCE_LINK(test_engine_update_label)

#ifdef TOOLS_ENABLED

#include "core/io/json.h"
#include "editor/project_manager/engine_update_label.h"

namespace TestEngineUpdateLabel {

TEST_CASE("[Editor][EngineUpdateLabel] A newer Blazium release is found") {
	// The format of https://blazium.app/api/versions-release.json.
	const Array versions = JSON::parse_string(R"([
		{"name":"0.9","releases":[{"name":"0.9.142"},{"name":"0.9.83"}]},
		{"name":"0.6","releases":[{"name":"0.6.1001"},{"name":"0.6.927"}]},
		{"name":"broken","releases":[{"name":"unknown"},{}]},
		{"name":"empty"}
	])");
	REQUIRE(versions.size() == 4);
	CHECK(EngineUpdateLabel::find_newer_version(versions, 0, 9, 141, false) == "0.9.142");
	CHECK(EngineUpdateLabel::find_newer_version(versions, 0, 9, 142, false).is_empty());
	CHECK(EngineUpdateLabel::find_newer_version(versions, 0, 9, 143, false).is_empty());
	CHECK(EngineUpdateLabel::find_newer_version(versions, 1, 0, 0, false).is_empty());
	// An editor of an older line, with and without "newest patch" only.
	CHECK(EngineUpdateLabel::find_newer_version(versions, 0, 6, 927, false) == "0.9.142");
	CHECK(EngineUpdateLabel::find_newer_version(versions, 0, 6, 927, true) == "0.6.1001");
	CHECK(EngineUpdateLabel::find_newer_version(versions, 0, 6, 1001, true).is_empty());
	CHECK(EngineUpdateLabel::find_newer_version(Array(), 0, 9, 142, false).is_empty());
}

} // namespace TestEngineUpdateLabel

#endif // TOOLS_ENABLED
