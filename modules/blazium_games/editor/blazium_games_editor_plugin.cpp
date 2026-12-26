/**************************************************************************/
/*  blazium_games_editor_plugin.cpp                                       */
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

#ifdef TOOLS_ENABLED

#include "blazium_games_editor_plugin.h"

#include "../blazium_games_pack.h"

#include "core/config/project_settings.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#if __has_include("core/object/callable_mp.h")
#include "core/object/callable_mp.h"
#else
#include "core/object/callable_method_pointer.h"
#endif
#include "core/input/shortcut.h"
#include "core/os/os.h"
#include "editor/docks/editor_dock.h"
#include "editor/editor_interface.h"
#include "scene/gui/box_container.h"
#include "scene/gui/button.h"
#include "scene/gui/line_edit.h"
#include "scene/gui/option_button.h"
#include "scene/gui/text_edit.h"

class BlaziumGamesDock : public VBoxContainer {
	GDCLASS(BlaziumGamesDock, VBoxContainer);

	LineEdit *directory = nullptr;
	LineEdit *channel = nullptr;
	LineEdit *access = nullptr;
	LineEdit *secret = nullptr;
	OptionButton *kind = nullptr;
	TextEdit *output = nullptr;

	String _dir() const {
		String path = directory->get_text().strip_edges();
		if (path.begins_with("res://")) {
			path = ProjectSettings::get_singleton()->globalize_path(path);
		}
		return path;
	}

	void _log(const String &p_text) {
		output->set_text(output->get_text() + p_text + "\n");
	}

	bool _chauffeur(const List<String> &p_args) {
		const String bin = ProjectSettings::get_singleton()->get("blazium_games/chauffeur");
		const String token = access->get_text();
		const String key = secret->get_text();
		if (!token.is_empty()) {
			OS::get_singleton()->set_environment("BLAZIUM_ACCESS_TOKEN", token);
		}
		if (!key.is_empty()) {
			OS::get_singleton()->set_environment("BLAZIUM_SECRET_KEY", key);
		}
		String pipe;
		int code = 1;
		const Error err = OS::get_singleton()->execute(bin, p_args, &pipe, &code, true);
		if (!token.is_empty()) {
			OS::get_singleton()->set_environment("BLAZIUM_ACCESS_TOKEN", "");
		}
		if (!key.is_empty()) {
			OS::get_singleton()->set_environment("BLAZIUM_SECRET_KEY", "");
		}
		_log(err == OK ? pipe : String("chauffeur did not run"));
		return err == OK && code == 0;
	}

	void _validate() {
		Ref<BlaziumGamesPackHost> host;
		host.instantiate();
		PackedStringArray errors = kind->get_selected() == 0 ? host->validate_sapi_dir(_dir()) : host->validate_lobby_dir(_dir());
		if (errors.is_empty()) {
			_log("valid");
		}
		for (int i = 0; i < errors.size(); i++) {
			_log(errors[i]);
		}
	}

	void _preview() {
		Ref<BlaziumGamesPackHost> host;
		host.instantiate();
		host->set_kind(kind->get_selected() == 0 ? "sapi" : "lobby");
		host->set_pack_dir(_dir());
		_log(vformat("preview %s", host->run_tests(_dir())));
	}

	void _publish() {
		List<String> args;
		if (kind->get_selected() == 0) {
			args.push_back("sapi");
			args.push_back("publish");
			args.push_back("--dir");
			args.push_back(_dir());
			args.push_back("--channel");
			args.push_back(channel->get_text().strip_edges());
		} else {
			args.push_back("lobby");
			args.push_back("publish");
			args.push_back("--dir");
			args.push_back(_dir());
			args.push_back("--type");
			args.push_back("scripted");
		}
		_chauffeur(args);
	}

	void _enable_lobby() {
		List<String> args;
		args.push_back("lobby");
		args.push_back("set");
		args.push_back("--enabled");
		args.push_back("true");
		args.push_back("--type");
		args.push_back("scripted");
		_chauffeur(args);
	}

protected:
	static void _bind_methods() {}

public:
	BlaziumGamesDock() {
		directory = memnew(LineEdit);
		directory->set_placeholder("res://sapi");
		add_child(directory);
		channel = memnew(LineEdit);
		channel->set_placeholder("channel");
		add_child(channel);
		kind = memnew(OptionButton);
		kind->add_item("Scripted API");
		kind->add_item("Scripted lobby");
		add_child(kind);
		access = memnew(LineEdit);
		access->set_placeholder("access token (session only)");
		access->set_secret(true);
		add_child(access);
		secret = memnew(LineEdit);
		secret->set_placeholder("secret key (session only)");
		secret->set_secret(true);
		add_child(secret);
		Button *validate = memnew(Button);
		validate->set_text("Validate");
		validate->connect("pressed", callable_mp(this, &BlaziumGamesDock::_validate));
		add_child(validate);
		Button *preview = memnew(Button);
		preview->set_text("Preview tests");
		preview->connect("pressed", callable_mp(this, &BlaziumGamesDock::_preview));
		add_child(preview);
		Button *publish = memnew(Button);
		publish->set_text("Publish");
		publish->connect("pressed", callable_mp(this, &BlaziumGamesDock::_publish));
		add_child(publish);
		Button *enable = memnew(Button);
		enable->set_text("Enable scripted lobby");
		enable->connect("pressed", callable_mp(this, &BlaziumGamesDock::_enable_lobby));
		add_child(enable);
		output = memnew(TextEdit);
		output->set_editable(false);
		output->set_custom_minimum_size(Size2(0, 160));
		add_child(output);
	}
};

void BlaziumGamesExportPlugin::_export_begin(const HashSet<String> &p_features, bool p_debug, const String &p_path, int p_flags) {
	(void)p_debug;
	(void)p_flags;
	export_path = p_path;
	export_features = p_features;
}

PackedStringArray BlaziumGamesExportPlugin::_get_export_features(const Ref<EditorExportPlatform> &p_platform, bool p_debug) const {
	(void)p_platform;
	(void)p_debug;
	PackedStringArray features;
	features.push_back("blazium_games");
	return features;
}

void BlaziumGamesExportPlugin::_export_end() {
	if (export_path.is_empty()) {
		return;
	}
	const String dest_dir = export_path.get_base_dir();
	String src = ProjectSettings::get_singleton()->get("blazium_games/redistributable");
	if (src.begins_with("res://")) {
		src = ProjectSettings::get_singleton()->globalize_path(src);
	}
	Ref<DirAccess> da = DirAccess::create(DirAccess::ACCESS_FILESYSTEM);
	const bool desktop = export_features.has("windows") || export_features.has("linux") || export_features.has("linuxbsd");
	if (desktop && da.is_valid() && !src.is_empty() && FileAccess::exists(src)) {
		const bool windows = export_features.has("windows");
		const String name = windows ? "blazium_api64.dll" : "libblazium_api.so";
		da->copy(src, dest_dir.path_join(name));
	}
	const String blaze = ProjectSettings::get_singleton()->globalize_path("res://game.blaze");
	if (da.is_valid() && FileAccess::exists(blaze)) {
		da->copy(blaze, dest_dir.path_join("game.blaze"));
	}
	export_path = String();
	export_features.clear();
}

void BlaziumGamesEditorPlugin::_notification(int p_what) {
	if (p_what == NOTIFICATION_ENTER_TREE) {
		export_plugin.instantiate();
		add_export_plugin(export_plugin);
		dock = memnew(EditorDock);
		dock->set_title("Blazium Games");
		dock->set_default_slot(EditorDock::DOCK_SLOT_RIGHT_UL);
		dock->add_child(memnew(BlaziumGamesDock));
		add_dock(dock);
	} else if (p_what == NOTIFICATION_EXIT_TREE) {
		remove_dock(dock);
		memdelete(dock);
		dock = nullptr;
		remove_export_plugin(export_plugin);
		export_plugin.unref();
	}
}

#endif
