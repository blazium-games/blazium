/**************************************************************************/
/*  test_script_errors.h                                                  */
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

void test_script_error_places();
void test_script_error_limits();
void test_script_error_threads();
void test_script_error_consent();
void test_script_error_refused();

TEST_CASE("[Modules][Analytics] script errors are counted by place") {
	test_script_error_places();
}

TEST_CASE("[Modules][Analytics] script errors have a limit for new places") {
	test_script_error_limits();
}

TEST_CASE("[Modules][Analytics] script errors can come from any thread") {
	test_script_error_threads();
}

TEST_CASE("[SceneTree][Modules][Analytics] script errors leave no file and no request without consent") {
	test_script_error_consent();
}

TEST_CASE("[SceneTree][Modules][Analytics] script errors stop for this run when the service refuses them") {
	test_script_error_refused();
}
