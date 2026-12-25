/**************************************************************************/
/*  test_tiled_tileson.h                                                  */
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

#pragma once

#include "core/object/class_db.h"
#include "core/object/ref_counted.h"
#include "tests/test_macros.h"

namespace TestTiledTileson {

static String map_with(const String &p_layer_fields, const String &p_layer_tail = "\"data\":[1,1,1,1]", int p_columns = 2, bool p_infinite = false) {
	return vformat(R"({"type":"map","version":"1.10","tiledversion":"1.10.2","orientation":"orthogonal","renderorder":"right-down","width":2,"height":2,"tilewidth":16,"tileheight":16,"infinite":%s,"nextlayerid":2,"nextobjectid":1,"compressionlevel":-1,)", p_infinite ? "true" : "false") +
			vformat(R"("tilesets":[{"firstgid":1,"name":"t","tilewidth":16,"tileheight":16,"tilecount":4,"columns":%d,"spacing":0,"margin":0,"image":"t.png","imagewidth":32,"imageheight":32}],)", p_columns) +
			R"("layers":[{"type":"tilelayer","id":1,"name":"Ground","opacity":1,"visible":true,"x":0,"y":0,"width":2,"height":2,)" + p_layer_fields + p_layer_tail + "}]}";
}

static Ref<RefCounted> parse(const String &p_json) {
	Ref<RefCounted> parser = Ref<RefCounted>(Object::cast_to<RefCounted>(ClassDB::instantiate("TiledTileson")));
	REQUIRE(parser.is_valid());
	ERR_PRINT_OFF;
	Ref<RefCounted> map = parser->call("parse_string", p_json);
	ERR_PRINT_ON;
	return map;
}

TEST_CASE("[Modules][TiledImporter] Maps with tiles that no tileset has still load") {
	CHECK(parse(map_with("")).is_valid());
	CHECK_MESSAGE(parse(map_with("", "\"data\":[1,99,2147483748,1]")).is_valid(), "Unknown tile numbers, plain and flipped.");
	CHECK_MESSAGE(parse(map_with("", "\"data\":[1,2147483649,1,1]")).is_valid(), "A flipped tile of the tileset.");
	CHECK_MESSAGE(parse(map_with("", "\"data\":[1,2147483649,1,1]", 0)).is_valid(), "A tileset without columns.");
}

TEST_CASE("[Modules][TiledImporter] Layers that cannot be read refuse the map") {
	// Four cells with the value 1: plain, and compressed with zlib.
	CHECK(parse(map_with("\"encoding\":\"base64\",\"compression\":\"\",", "\"data\":\"AQAAAAEAAAABAAAAAQAAAA==\"")).is_valid());
	CHECK_FALSE(parse(map_with("\"encoding\":\"base64\",\"compression\":\"zlib\",", "\"data\":\"eJxjZGBgYETCAAA4AAU=\"")).is_valid());

	const String chunks = R"("startx":0,"starty":0,"chunks":[{"x":0,"y":0,"width":2,"height":2,"data":%s}])";
	CHECK(parse(map_with("", vformat(chunks, "[1,1,1,1]"), 2, true)).is_valid());
	CHECK_FALSE(parse(map_with("\"encoding\":\"base64\",", vformat(chunks, "\"AQAAAAEAAAABAAAAAQAAAA==\""), 2, true)).is_valid());
}

} // namespace TestTiledTileson
