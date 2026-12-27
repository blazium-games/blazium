/**************************************************************************/
/*  test_crash_reporter_stub.h                                            */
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

#include "core/config/engine.h"
#include "core/object/class_db.h"
#include "tests/test_macros.h"

namespace TestCrashReporterStub {

TEST_CASE("[CrashReporter] a build without the crash reporter still has the class") {
	Object *reporter = Engine::get_singleton()->get_singleton_object("CrashReporter");
	REQUIRE(reporter != nullptr);
	CHECK(reporter->get_class() == "CrashReporter");
	CHECK_FALSE(bool(reporter->call("is_available")));
	CHECK_FALSE(bool(reporter->call("is_enabled")));

	reporter->call("add_breadcrumb", "Inventory opened");
	reporter->call("set_enabled", true);
	CHECK_FALSE(bool(reporter->call("is_enabled")));
	CHECK(Array(reporter->call("get_pending_reports")).is_empty());
	CHECK(int(reporter->call("upload_pending")) == ERR_UNAVAILABLE);
	CHECK(int(reporter->call("launch_reporter")) == ERR_UNAVAILABLE);
	CHECK(ClassDB::has_signal("CrashReporter", "upload_succeeded"));
	CHECK(ClassDB::get_integer_constant("CrashReporter", "UPLOAD_BOTH") == 3);
}

} // namespace TestCrashReporterStub
