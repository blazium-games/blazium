/**************************************************************************/
/*  test_blazium_bug_report_form.h                                        */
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

#pragma once

#include "core/input/input_event.h"
#include "core/object/message_queue.h"
#include "scene/gui/button.h"
#include "scene/gui/check_box.h"
#include "scene/gui/label.h"
#include "scene/gui/panel_container.h"
#include "scene/gui/text_edit.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"

#include "modules/blazium_games/blazium_bug_report_form.h"
#include "modules/blazium_games/blazium_games_log_text.h"
#include "modules/blazium_games/tests/test_blazium_games.h"
#include "modules/modules_enabled.gen.h" // For regex.

namespace TestBlaziumBugReportForm {

struct FormScope {
	TestBlaziumGames::BugScope bugs;
	BlaziumBugReportForm *form = memnew(BlaziumBugReportForm);
	String cancel_while_sending;

	explicit FormScope(bool p_keep = false) :
			bugs(p_keep) {
		OS::get_singleton()->ensure_user_data_dir(); // A game has it from its start, the tests do not.
		bugs.sign_in("ann");
		SceneTree::get_singleton()->get_root()->add_child(form);
	}

	~FormScope() {
		memdelete(form);
		SceneTree::get_singleton()->set_pause(false);
		MessageQueue::get_singleton()->flush();
	}

	void open(const String &p_note = String()) {
		form->open_with_picture(Image::create_empty(64, 32, false, Image::FORMAT_RGB8), p_note);
	}

	template <typename T>
	T *part(const String &p_name) {
		return Object::cast_to<T>(form->get_child(0)->find_child(p_name, true, false));
	}

	String said() { return part<Label>("Status")->get_text(); }

	// Presses Send and waits for the answer.
	void send(int p_status) {
		TestBlaziumGames::bug_status = p_status;
		part<Button>("Send")->emit_signal("pressed");
		cancel_while_sending = part<Button>("Cancel")->get_text();
		for (int i = 0; i < 5000 && bugs.games->is_bug_pending(); i++) {
			OS::get_singleton()->delay_usec(1000);
			bugs.games->poll();
		}
		MessageQueue::get_singleton()->flush();
	}
};

TEST_CASE("[SceneTree][BlaziumBugReportForm] nothing goes along that the player did not tick") {
	FormScope scope;
	if (scope.bugs.games->is_library_loaded()) {
		return; // The library sends the report itself.
	}
	scope.open("Level 3");
	CHECK(SceneTree::get_singleton()->is_paused());
	CHECK(scope.form->is_open());
	CHECK_FALSE(scope.part<CheckBox>("SendPicture")->is_pressed());
	CHECK_FALSE(scope.part<CheckBox>("SendDetails")->is_pressed());
	CHECK(scope.part<CheckBox>("SendDetails")->get_text().contains("a note from the game"));
	CHECK(TestBlaziumGames::bug_posts.is_empty());

	scope.send(200); // No text yet.
	CHECK(TestBlaziumGames::bug_posts.is_empty());
	CHECK(scope.said() == scope.form->get_text(BlaziumBugReportForm::TEXT_HINT));

	scope.part<TextEdit>("Message")->set_text("The door is stuck");
	scope.send(200);
	REQUIRE(TestBlaziumGames::bug_posts.size() == 1);
	const String body = TestBlaziumGames::bug_posts[0].body;
	CHECK(body.contains("The door is stuck"));
	CHECK_FALSE(body.contains("screenshot"));
	CHECK_FALSE(body.contains("Level 3"));
	CHECK_FALSE(body.contains("language: "));
	CHECK(scope.said() == scope.form->get_text(BlaziumBugReportForm::TEXT_SENT));
	CHECK_FALSE(scope.part<Button>("Send")->is_visible());

	scope.form->close();
	CHECK_FALSE(scope.form->is_open());
	CHECK_FALSE(SceneTree::get_singleton()->is_paused());
}

TEST_CASE("[SceneTree][BlaziumBugReportForm] the picture and each named detail go along when they are ticked") {
	FormScope scope;
	if (scope.bugs.games->is_library_loaded()) {
		return;
	}
	scope.open("Level 3");
	scope.part<TextEdit>("Message")->set_text("The door is stuck");
	scope.part<CheckBox>("SendPicture")->set_pressed(true);
	scope.part<CheckBox>("SendDetails")->set_pressed(true);
	scope.send(200);
	REQUIRE(TestBlaziumGames::bug_posts.size() == 1);
	const String body = TestBlaziumGames::bug_posts[0].body;
	CHECK(body.contains("filename=\"screenshot.jpeg\""));
	for (const char *part : { "scene: ", "time: ", "engine: Blazium ", "system: ", "window: ", "language: ", "Level 3" }) {
		CHECK_MESSAGE(body.contains(part), part);
	}
	CHECK_FALSE(FileAccess::exists("user://blazium_bug_report_form.jpg"));
}

TEST_CASE("[SceneTree][BlaziumBugReportForm] after a failure the text stays and a second try is the same report") {
	FormScope scope;
	if (scope.bugs.games->is_library_loaded()) {
		return;
	}
	scope.open();
	scope.part<TextEdit>("Message")->set_text("The door is stuck");
	scope.send(0);
	CHECK(scope.said() == scope.form->get_text(BlaziumBugReportForm::TEXT_NO_CONNECTION));
	CHECK(scope.part<TextEdit>("Message")->get_text() == "The door is stuck");
	CHECK_FALSE(scope.part<Button>("Send")->is_disabled());
	CHECK(scope.cancel_while_sending == scope.form->get_text(BlaziumBugReportForm::TEXT_CLOSE));
	CHECK(scope.part<Button>("Cancel")->get_text() == scope.form->get_text(BlaziumBugReportForm::TEXT_CANCEL));
	scope.send(200);
	REQUIRE(TestBlaziumGames::bug_posts.size() == 2);
	CHECK(TestBlaziumGames::bug_posts[0].key == TestBlaziumGames::bug_posts[1].key);
	CHECK(scope.said() == scope.form->get_text(BlaziumBugReportForm::TEXT_SENT));
}

TEST_CASE("[SceneTree][BlaziumBugReportForm] a kept report is named as kept, and the player can delete it") {
	FormScope scope(true);
	if (scope.bugs.games->is_library_loaded()) {
		return;
	}
	for (int i = 0; i < 5; i++) {
		scope.open();
		scope.part<TextEdit>("Message")->set_text("Report " + itos(i));
		scope.send(0);
		CHECK(scope.said() == scope.form->get_text(BlaziumBugReportForm::TEXT_SAVED));
		CHECK(scope.part<Button>("DeleteSaved")->is_visible());
		scope.form->close();
		MessageQueue::get_singleton()->flush();
		SceneTree::get_singleton()->process(0);
	}
	scope.open();
	scope.part<TextEdit>("Message")->set_text("Report 5");
	scope.send(0);
	CHECK(scope.said() == scope.form->get_text(BlaziumBugReportForm::TEXT_TOO_MANY_SAVED));
	scope.part<Button>("DeleteSaved")->emit_signal("pressed");
	CHECK(scope.bugs.games->saved_bug_report_count() == 0);
	CHECK(scope.said() == scope.form->get_text(BlaziumBugReportForm::TEXT_SAVED_DELETED));
	CHECK_FALSE(scope.part<Button>("DeleteSaved")->is_visible());
}

TEST_CASE("[SceneTree][BlaziumBugReportForm] a school or child session sends only for a signed-in player") {
	FormScope scope;
	if (scope.bugs.games->is_library_loaded()) {
		return;
	}
	const bool before = TelemetryConsent::is_restricted_session();
	TelemetryConsent::set_restricted_session(true);
	scope.open();
	scope.part<TextEdit>("Message")->set_text("The door is stuck");
	blazium_connect_restore("");
	scope.send(200);
	CHECK(TestBlaziumGames::bug_posts.is_empty());
	CHECK(scope.said() == scope.form->get_text(BlaziumBugReportForm::TEXT_RESTRICTED));
	scope.bugs.sign_in("ann");
	scope.send(200);
	CHECK(TestBlaziumGames::bug_posts.size() == 1);
	TelemetryConsent::set_restricted_session(before);
}

TEST_CASE("[BlaziumBugReportForm] the words of the service reach the player, and codes do not") {
	Dictionary refused;
	refused["code"] = "request_failed";
	refused["error"] = "Reporting is off for this project.";
	CHECK(BlaziumBugReportForm::failure_text(refused) == "Reporting is off for this project.");
	Dictionary inner;
	inner["message"] = "Ask your teacher.";
	refused["error"] = inner;
	CHECK(BlaziumBugReportForm::failure_text(refused) == "Ask your teacher.");
	inner["message"] = "request_failed";
	CHECK(BlaziumBugReportForm::failure_text(refused).is_empty());
}

TEST_CASE("[SceneTree][BlaziumBugReportForm] the keyboard, the gamepad and a small window work") {
	FormScope scope;
	scope.open();
	TextEdit *message = scope.part<TextEdit>("Message");
	CHECK(message->has_focus());
	Ref<InputEventKey> tab;
	tab.instantiate();
	tab->set_keycode(Key::TAB);
	tab->set_pressed(true);
	message->emit_signal("gui_input", tab);
	CHECK_FALSE(message->has_focus());
	message->grab_focus();
	Ref<InputEventJoypadButton> down;
	down.instantiate();
	down->set_button_index(JoyButton::DPAD_DOWN);
	down->set_pressed(true);
	message->emit_signal("gui_input", down);
	CHECK_FALSE(message->has_focus());

	Control *root = Object::cast_to<Control>(scope.form->get_child(0));
	root->set_anchors_preset(Control::PRESET_TOP_LEFT);
	for (const Size2 &room : { Size2(390, 700), Size2(1360, 768) }) {
		root->set_size(room);
		MessageQueue::get_singleton()->flush();
		CHECK_MESSAGE(Rect2(Point2(), room).encloses(scope.part<PanelContainer>("Panel")->get_rect()), room);
	}
}

#ifdef MODULE_REGEX_ENABLED
TEST_CASE("[BlaziumBugReportForm] the log starts with the game and names nobody") {
	const String file = OS::get_singleton()->get_cache_path().path_join("blazium_bug_form_log_" + itos(OS::get_singleton()->get_process_id()) + ".txt");
	const PackedStringArray homes = { "C:\\Homes\\ann.lee", "" };
	const PackedStringArray names = { "ANNS-DESK", "Ann Lee", "", "Invented Card 5", "Invented Chip 9" };
	const String boot = "Engine v4.8.stable\nVulkan 1.4.312 - Forward+ - Using Device #0: Invented - Invented Card 5\nCommand line: --password\n  opensesame\nComputer name: ANNS-DESK\n";
	const String mark = String(BlaziumGamesLogText::GAME_START) + "\n";
	const String game = "opened the chest\nERROR: Invalid call. Nonexistent function 'open' in base 'Nil'.\n   at: _ready (res://door_03.gd:41)\ndoor 3 at (12.5, -3.25, 100.0), code 126, 2026-12-27 03:21:12";
	const String later = "\nsaved C:\\Homes\\ann.lee\\save.dat for Ann Lee on anns-desk\ncopied E:\\Users\\ann.lee\\a.dat to /home/annlee/a.dat"
						 "\nGET https://example.test/v1/me?access_token=opensesame&x=1\nAuthorization: Bearer opensesame1234\nstarted with --password open,sesame --level 3"
						 "\napi_key = 'opensesame', password: open sesame\nuserId: ann\njoined 203.0.113.7, mail ann.lee@example.test, steam 76561190000000001, fe80::1ff:fe23:4567:890a, 0a-1b-2c-3d-4e-5f"
						 "\ndevice a1b2c3d4e5f60718293a4b5c6d7e8f90 on Invented Card 5\nopaque Zq8Xw2Lm5Np7Rt1Vb4Kc9Hd3Gf6Js0Ya end";
	const auto log = [&](const String &p_text, int64_t p_from) {
		Ref<FileAccess> out = FileAccess::open(file, FileAccess::WRITE);
		REQUIRE(out.is_valid());
		out->store_string(p_text);
		out.unref();
		return BlaziumGamesLogText::end(file, p_from, homes, names);
	};
	const auto safe = [](const String &p_log) {
		for (const char *value : { "ann", "opensesame", "open sesame", "open,sesame", "a1b2c3d4e5", "Invented", "203.0.113", "76561190", "fe23", "0a-1b", "Zq8X" }) {
			CHECK_MESSAGE(p_log.findn(value) < 0, value);
		}
	};
	CHECK(log(boot + mark + game, 0) == game);
	CHECK(log(boot + mark + game, -1).is_empty()); // Nobody knows where the game starts.
	CHECK(log(boot + game, 0).is_empty());

	const String all = log(boot + mark + game + later, boot.length());
	safe(all);
	CHECK(all.begins_with(game));
	CHECK(all.contains("saved ...\\save.dat for ... on ..."));
	CHECK(all.ends_with("opaque ... end"));

	const int64_t limit = BlaziumGamesLogText::LIMIT;
	CHECK(log(boot + String("x").repeat(limit - boot.length() - 20) + mark + game, 0) == game); // A mark across two reads.
	const String tail = log(boot + mark + String("another line\n").repeat(20000) + game + later, boot.length());
	safe(tail);
	CHECK(tail.length() > limit / 2);
	CHECK(tail.length() <= limit);
	CHECK(tail.begins_with("another line\n"));
	CHECK(tail.contains(game));
	CHECK(BlaziumGamesLogText::clean(String("x").repeat(5000), homes, names).length() <= BlaziumGamesLogText::MAX_LINE);

	DirAccess::remove_absolute(file);
	CHECK(BlaziumGamesLogText::end(file, 0, homes, names).is_empty());
}
#endif // MODULE_REGEX_ENABLED

} // namespace TestBlaziumBugReportForm
