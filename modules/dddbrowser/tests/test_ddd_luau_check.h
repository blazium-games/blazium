/**************************************************************************/
/*  test_ddd_luau_check.h                                                 */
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

#include "tests/test_macros.h"

#include "modules/dddbrowser/ddd_luau_check.h"
#include "modules/modules_enabled.gen.h"

namespace TestDDDLuauCheck {

#ifdef MODULE_LUAU_MODULE_ENABLED
TEST_CASE("[Modules][DDDBrowser] Check Luau accepts the entity template") {
	const Dictionary result = DDDLuauCheck::check_source(DDDLuauCheck::entity_template());
	const String message = result["message"];
	CHECK(message == "DDD Luau compile check passed.");
	CHECK(bool(result["ok"]));
}

TEST_CASE("[Modules][DDDBrowser] Check Luau accepts the gamemode template") {
	const Dictionary result = DDDLuauCheck::check_source(DDDLuauCheck::gamemode_template());
	const String message = result["message"];
	CHECK(message == "DDD Luau compile check passed.");
	CHECK(bool(result["ok"]));
}

TEST_CASE("[Modules][DDDBrowser] Check Luau reports a syntax error in process") {
	const Dictionary result = DDDLuauCheck::check_source("function (\n");
	CHECK_FALSE(bool(result["ok"]));
	CHECK_FALSE(String(result["message"]).is_empty());
}
#endif

} // namespace TestDDDLuauCheck
