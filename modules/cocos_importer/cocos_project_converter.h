/**************************************************************************/
/*  cocos_project_converter.h                                             */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             BLAZIUM ENGINE                             */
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

#pragma once

#ifdef TOOLS_ENABLED

#include "editor/plugins/editor_plugin.h"
#include "editor/project_manager/project_converter.h"

// The project manager's "Import > Cocos Creator Project...": converts a Cocos
// Creator project (folder or ZIP) into a new, clean Blazium project.
//
// prepare() (in the project manager) writes project.blazium, copies the media
// Blazium imports natively (textures, audio, models, fonts, JSON) to the same
// relative paths, and stages the Cocos sources (scenes, prefabs, scripts,
// .meta files...) in .godot/cocos_conversion. The project manager then opens
// the new project once, headless; CocosConversionPlugin builds the .tscn and
// .gd files from the staged sources and removes the staging folder.
class CocosProjectConverter : public ProjectConverter {
	static int failed_items;

public:
	static constexpr const char *STAGING_DIR = "res://.godot/cocos_conversion";

	virtual String get_name() const override { return "Cocos Creator"; }
	virtual bool is_source_project(const String &p_dir) const override;
	virtual String get_project_name(const String &p_source_dir) const override;
	virtual Error prepare(const String &p_source_dir, const String &p_dest_dir, String &r_error) override;
	virtual Vector<String> get_editor_pass_args() const override;
	virtual void canceled(const String &p_project_dir) override;

	// The headless pass, in the new project.
	static bool has_pending_job();
	static bool is_job_running(); // By this or another process.
	static String run_pending_job();
	// Of the last job: scenes, scripts and files that were left out.
	static int get_failed_items() { return failed_items; }
};

class CocosConversionPlugin : public EditorPlugin {
	GDCLASS(CocosConversionPlugin, EditorPlugin);

	int idle_frames = 0;
	bool done = false;
	bool waiting = false;

protected:
	void _notification(int p_what);
	static void _bind_methods();

public:
	virtual String get_plugin_name() const override { return "CocosConversion"; }

	// Scripting/automation: lay out a new project from a Cocos project
	// (returns an error message, empty on success; the folder must be new or
	// empty). Open it once with
	// "--headless --editor --path <dest> -- --cocos-convert" to finish.
	static String prepare_project(const String &p_source_dir, const String &p_dest_dir);
};

#endif // TOOLS_ENABLED
