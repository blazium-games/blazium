/**************************************************************************/
/*  project_converter.h                                                   */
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

#include "core/string/ustring.h"
#include "core/templates/local_vector.h"
#include "core/templates/vector.h"

// A project from another engine that the project manager's Import menu can
// turn into a new Blazium project. Modules register one per engine at the
// editor initialization level.
//
// Conversion writes a clean project into an empty destination folder:
//  1. prepare() runs in the project manager (lay out project.blazium, copy
//     media, stage the sources that still need converting).
//  2. If the converter needs imported assets (scenes referencing textures,
//     models...), the project manager then opens the new project once,
//     headless, with get_editor_pass_args() after "--"; the module finishes the
//     job there and removes whatever it staged.
class ProjectConverter {
	static LocalVector<ProjectConverter *> converters;

public:
	virtual ~ProjectConverter() {}

	// Shown in the Import menu as "<name> Project...".
	virtual String get_name() const = 0;
	// Whether the folder is a project of this engine (its root).
	virtual bool is_source_project(const String &p_dir) const = 0;
	// A name for the new project, from the source project.
	virtual String get_project_name(const String &p_source_dir) const;
	// Writes the new project into p_dest_dir, which is new or empty.
	virtual Error prepare(const String &p_source_dir, const String &p_dest_dir, String &r_error) = 0;
	// User arguments for the headless pass; empty when none is needed.
	virtual Vector<String> get_editor_pass_args() const { return Vector<String>(); }
	// The headless pass was stopped on request, not by a problem.
	virtual void canceled(const String &p_project_dir) {}
	// Written by the headless pass: a short summary for the project manager.
	static String result_file(const String &p_project_dir) { return p_project_dir.path_join(".godot/project_conversion_result.txt"); }

	// Takes ownership.
	static void add_converter(ProjectConverter *p_converter);
	static void remove_converter(ProjectConverter *p_converter);
	static const LocalVector<ProjectConverter *> &get_converters() { return converters; }
};
