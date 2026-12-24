/**************************************************************************/
/*  autowork_stubber.h                                                    */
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
#include "core/string/string_name.h"

class AutoworkStubber : public RefCounted {
	GDCLASS(AutoworkStubber, RefCounted);

protected:
	static void _bind_methods();
	Dictionary returns;
	Dictionary call_supers;

public:
	AutoworkStubber();
	~AutoworkStubber();

	void set_return(const Variant &p_object, const StringName &p_method_name, const Variant &p_return_value, const Variant &p_args = Variant());
	void mark_call_super(const Variant &p_object, const StringName &p_method_name, const Variant &p_args = Variant());
	void move_stub(const Variant &p_object, const StringName &p_method_name, const Variant &p_from_args, const Variant &p_to_args);
	Variant get_return(const Variant &p_object, const StringName &p_method_name, const Array &p_args = Array());
	bool has_return(const Variant &p_object, const StringName &p_method_name, const Array &p_args = Array());
	bool should_call_super(const Variant &p_object, const StringName &p_method_name, const Array &p_args = Array());
	void clear();
};
