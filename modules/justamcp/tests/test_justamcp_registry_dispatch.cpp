/**************************************************************************/
/*  test_justamcp_registry_dispatch.cpp                                   */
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

#ifdef TESTS_ENABLED

#include "tests/test_macros.h"

#include "modules/modules_enabled.gen.h"

void test_justamcp_registry_dispatch() {
	TEST_FAIL_COND(!JustAMCPToolsetRegistry::get_singleton(), "JustAMCPToolsetRegistry singleton is required");
	CHECK(JustAMCPToolsetRegistry::get_singleton()->describe_toolset("MCPClient").get("ok", false));
#ifdef MODULE_ASSETTAGS_ENABLED
	CHECK(JustAMCPToolsetRegistry::get_singleton()->describe_toolset("AssetTags").get("ok", false));
#endif
#ifdef MODULE_SEMANTICSEARCH_ENABLED
	CHECK(JustAMCPToolsetRegistry::get_singleton()->describe_toolset("SemanticSearch").get("ok", false));
#endif
#ifdef MODULE_AI_CONTEXT_ENABLED
	CHECK(JustAMCPToolsetRegistry::get_singleton()->describe_toolset("AIContext").get("ok", false));
	CHECK(JustAMCPToolsetRegistry::get_singleton()->call_toolset("AIContext", "ai_context_capabilities", Dictionary()).get("ok", false));
#endif
#ifdef MODULE_LLAMA_CPP_ENABLED
	CHECK(JustAMCPToolsetRegistry::get_singleton()->describe_toolset("LlamaCpp").get("ok", false));
	CHECK(JustAMCPToolsetRegistry::get_singleton()->call_toolset("LlamaCpp", "llama_cpp_status", Dictionary()).get("ok", false));
#endif
#ifdef MODULE_SHERPA_ONNX_ENABLED
	CHECK(JustAMCPToolsetRegistry::get_singleton()->describe_toolset("SherpaOnnx").get("ok", false));
	CHECK(JustAMCPToolsetRegistry::get_singleton()->call_toolset("SherpaOnnx", "sherpa_onnx_status", Dictionary()).get("ok", false));
#endif
#ifdef MODULE_AI_CONTROLLER_ENABLED
	CHECK(JustAMCPToolsetRegistry::get_singleton()->describe_toolset("AIController").get("ok", false));
	CHECK(JustAMCPToolsetRegistry::get_singleton()->call_toolset("AIController", "ai_controller_status", Dictionary()).get("ok", false));
#endif
}

#endif
