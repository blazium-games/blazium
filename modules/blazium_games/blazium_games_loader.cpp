/**************************************************************************/
/*  blazium_games_loader.cpp                                              */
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

#include "blazium_games_loader.h"

#include "core/io/file_access.h"
#include "core/os/os.h"

static const char *const blazium_games_symbols[] = {
#include "blazium_games_symbols.inc"
};

const char *const *BlaziumGamesLoader::symbol_names() {
	return blazium_games_symbols;
}

int BlaziumGamesLoader::symbol_count() {
	return (int)(sizeof(blazium_games_symbols) / sizeof(blazium_games_symbols[0]));
}

void *BlaziumGamesLoader::_symbol(const char *p_name) {
	if (!loaded || p_name == nullptr) {
		return nullptr;
	}
	const String key = String::utf8(p_name);
	if (void **found = symbols.getptr(key)) {
		return *found;
	}
	if (!library) {
		symbols.insert(key, nullptr);
		return nullptr;
	}
	void *symbol = nullptr;
	const Error err = OS::get_singleton()->get_dynamic_library_symbol_handle(library, p_name, symbol, true);
	if (err != OK) {
		symbol = nullptr;
	}
	symbols.insert(key, symbol);
	return symbol;
}

bool BlaziumGamesLoader::has_symbol(const char *p_name) const {
	if (!loaded || p_name == nullptr || !library) {
		return false;
	}
	void *symbol = nullptr;
	const Error err = OS::get_singleton()->get_dynamic_library_symbol_handle(library, p_name, symbol, true);
	return err == OK && symbol != nullptr;
}

bool BlaziumGamesLoader::try_load() {
	if (loaded) {
		return library != nullptr || fake;
	}
	loaded = true;

#if defined(WINDOWS_ENABLED) || defined(LINUXBSD_ENABLED)
	Vector<String> candidates;
#if defined(WINDOWS_ENABLED)
	candidates.push_back("blazium_api64.dll");
#else
	candidates.push_back("libblazium_api.so");
#endif
	const String exe_dir = OS::get_singleton()->get_executable_path().get_base_dir();
	for (int i = 0; i < candidates.size(); i++) {
		String path = exe_dir.path_join(candidates[i]);
		if (!FileAccess::exists(path)) {
			path = candidates[i];
		}
		if (!FileAccess::exists(path)) {
			continue;
		}
		void *handle = nullptr;
		if (OS::get_singleton()->open_dynamic_library(path, handle) == OK && handle) {
			library = handle;
			break;
		}
	}
#endif
	return library != nullptr;
}

void BlaziumGamesLoader::unload() {
	if (library) {
		OS::get_singleton()->close_dynamic_library(library);
		library = nullptr;
	}
	symbols.clear();
	loaded = false;
	fake = false;
}

void BlaziumGamesLoader::load_fake(const HashMap<String, void *> &p_symbols) {
	unload();
	symbols = p_symbols;
	loaded = true;
	fake = true;
}
