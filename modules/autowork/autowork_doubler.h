/**************************************************************************/
/*  autowork_doubler.h                                                    */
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

#include "core/object/ref_counted.h"

// Forward declarations
class AutoworkSpy;
class AutoworkStubber;

class AutoworkDoubler : public RefCounted {
	GDCLASS(AutoworkDoubler, RefCounted);

protected:
	static void _bind_methods();

	Ref<AutoworkSpy> spy;
	Ref<AutoworkStubber> stubber;
	bool include_native = false;

	String _wire_header(bool p_call_real) const;
	void _append_method(String &r_source, const MethodInfo &p_method) const;
	Variant _compile_double(const String &p_extends, const List<MethodInfo> &p_methods, bool p_call_real, const String &p_label);

public:
	AutoworkDoubler();
	~AutoworkDoubler();

	void set_spy(const Ref<AutoworkSpy> &p_spy);
	void set_stubber(const Ref<AutoworkStubber> &p_stubber);
	void set_include_native(bool p_include);

	Variant double_script(const String &p_path, bool p_call_real = false);
	Variant double_scene(const String &p_path);
};
