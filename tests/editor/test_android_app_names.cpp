/**************************************************************************/
/*  test_android_app_names.cpp                                            */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             GODOT ENGINE                               */
/*                        https://godotengine.org                         */
/**************************************************************************/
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

#include "tests/test_macros.h"

TEST_FORCE_LINK(test_android_app_names)

#ifdef TOOLS_ENABLED

#include "platform/android/export/gradle_export_util.h"

namespace TestAndroidAppNames {

TEST_CASE("[Editor][Android] A translated app name reaches every folder of its language") {
	Dictionary names;
	names["es"] = "Juego";
	names["he"] = "Mishak";
	names["id"] = "Permainan";
	names["pt_BR"] = "Jogo";
	names["zh_TW"] = "Youxi";

	// Exact, and another country of the same language.
	CHECK(_get_app_name_for_locale(names, "es", "Game") == "Juego");
	CHECK(_get_app_name_for_locale(names, "es_ES", "Game") == "Juego");
	CHECK(_get_app_name_for_locale(names, "pt", "Game") == "Jogo");

	// Android uses the old codes for Hebrew and Indonesian.
	CHECK(_get_app_name_for_locale(names, "iw", "Game") == "Mishak");
	CHECK(_get_app_name_for_locale(names, "in", "Game") == "Permainan");

	// Hong Kong uses the traditional script of Taiwan. Simplified Chinese does not.
	CHECK(_get_app_name_for_locale(names, "zh_HK", "Game") == "Youxi");
	CHECK(_get_app_name_for_locale(names, "zh", "Game") == "Game");

	CHECK(_get_app_name_for_locale(names, "fr", "Game") == "Game");
	CHECK(_get_app_name_for_locale(Dictionary(), "es", "Game") == "Game");

	// The closest name wins, whatever the order.
	names["es_ES"] = "Juego de Espana";
	names["zh_HK"] = "Yauhei";
	CHECK(_get_app_name_for_locale(names, "es_ES", "Game") == "Juego de Espana");
	CHECK(_get_app_name_for_locale(names, "es", "Game") == "Juego");
	CHECK(_get_app_name_for_locale(names, "zh_HK", "Game") == "Yauhei");

	// A name for Mexico is no name for Spain.
	Dictionary mexico;
	mexico["es_MX"] = "Juego";
	CHECK(_get_app_name_for_locale(mexico, "es_ES", "Game") == "Game");
}

} // namespace TestAndroidAppNames

#endif // TOOLS_ENABLED
