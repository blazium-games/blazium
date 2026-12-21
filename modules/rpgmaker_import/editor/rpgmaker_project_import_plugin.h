/**************************************************************************/
/*  rpgmaker_project_import_plugin.h                                      */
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
/* RPG Maker, including RPG Maker MV and RPG Maker MZ, is a trademark     */
/* of Gotcha Gotcha Games Inc. Blazium is not affiliated with,            */
/* sponsored by, or endorsed by Gotcha Gotcha Games Inc. or KADOKAWA.     */
/**************************************************************************/

#pragma once

#include "editor/project_manager/project_import_plugin.h"

// Adds "RPG Maker MV" and "RPG Maker MZ" to the project manager import menu.
// Both convert inside this module.

class RpgMakerMvProjectImportPlugin : public ProjectImportPlugin {
public:
	String get_id() const override;
	String get_file_filter() const override;
	String get_file_filter_description() const override;
	bool recognizes_path(const String &p_path) const override;
	bool selects_directory(const String &p_path) const override;
	String get_suggested_directory_name(const String &p_path) const override;
	String get_import_message(const String &p_path) const override;
	Error import_project(const String &p_source, const String &p_destination, String &r_error) override;
};

class RpgMakerMzProjectImportPlugin : public ProjectImportPlugin {
public:
	String get_id() const override;
	String get_file_filter() const override;
	String get_file_filter_description() const override;
	bool recognizes_path(const String &p_path) const override;
	bool selects_directory(const String &p_path) const override;
	String get_suggested_directory_name(const String &p_path) const override;
	String get_import_message(const String &p_path) const override;
	Error import_project(const String &p_source, const String &p_destination, String &r_error) override;
};
