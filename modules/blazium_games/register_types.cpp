/**************************************************************************/
/*  register_types.cpp                                                    */
/**************************************************************************/
/*                         This file is part of:                          */
/*                            BLAZIUM ENGINE                              */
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
/**************************************************************************/

#include "register_types.h"

#include "blazium_bug_report_form.h"
#include "blazium_games.h"
#include "blazium_games_log_text.h"
#include "blazium_games_pack.h"

#include "core/config/engine.h"
#include "core/config/project_settings.h"
#include "core/object/class_db.h"
#include "scene/main/scene_tree.h"

#ifdef TOOLS_ENABLED
#include "editor/blazium_games_editor_plugin.h"
#include "editor/plugins/editor_plugin.h"
#endif

static BlaziumGames *blazium_games_singleton = nullptr;

void initialize_blazium_games_module(ModuleInitializationLevel p_level) {
	if (p_level == MODULE_INITIALIZATION_LEVEL_SCENE) {
		GDREGISTER_CLASS(BlaziumGames);
		GDREGISTER_CLASS(BlaziumGamesPackHost);
		GDREGISTER_CLASS(BlaziumBugReportForm);
		blazium_games_singleton = memnew(BlaziumGames);
		Engine::get_singleton()->add_singleton(Engine::Singleton("BlaziumGames", blazium_games_singleton));

		GLOBAL_DEF_BASIC("blazium_games/redistributable", "");
		GLOBAL_DEF_BASIC("blazium_games/chauffeur", "chauffeur");
		GLOBAL_DEF("blazium_games/keep_unsent_bug_reports", false);
		SceneTree::add_idle_callback(&BlaziumGames::idle);
		// The display and the sound are ready by now, and no scene or autoload has run yet.
		if (!Engine::get_singleton()->is_editor_hint() && !Engine::get_singleton()->is_project_manager_hint()) {
			BlaziumGamesLogText::mark_start();
		}
	}

#ifdef TOOLS_ENABLED
	if (p_level == MODULE_INITIALIZATION_LEVEL_EDITOR) {
		GDREGISTER_CLASS(BlaziumGamesEditorPlugin);
		EditorPlugins::add_by_type<BlaziumGamesEditorPlugin>();
	}
#endif
}

void uninitialize_blazium_games_module(ModuleInitializationLevel p_level) {
	if (p_level != MODULE_INITIALIZATION_LEVEL_SCENE) {
		return;
	}
	if (blazium_games_singleton) {
		Engine::get_singleton()->remove_singleton("BlaziumGames");
		memdelete(blazium_games_singleton);
		blazium_games_singleton = nullptr;
	}
}
