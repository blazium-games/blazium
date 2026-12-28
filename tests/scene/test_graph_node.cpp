/**************************************************************************/
/*  test_graph_node.cpp                                                   */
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

TEST_FORCE_LINK(test_graph_node)

#ifndef ADVANCED_GUI_DISABLED

#include "core/object/message_queue.h"
#include "scene/gui/graph_edit.h"
#include "scene/gui/graph_edit_arranger.h"
#include "scene/gui/graph_frame.h"
#include "scene/gui/graph_node.h"
#include "scene/gui/view_panner.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "scene/resources/style_box_flat.h"
#include "tests/signal_watcher.h"

namespace TestGraphNode {

TEST_CASE("[GraphNode][SceneTree]") {
	SUBCASE("[GraphNode] Graph Node only child on delete should not cause error.") {
		// Setup.
		GraphNode *test_node = memnew(GraphNode);
		test_node->set_name("Graph Node");
		Control *test_child = memnew(Control);
		test_child->set_name("child");
		test_node->add_child(test_child);

		// Test.
		test_node->remove_child(test_child);
		CHECK(test_node->get_child_count(false) == 0);

		memdelete(test_child);
		memdelete(test_node);
	}
}

TEST_CASE("[GraphEdit][SceneTree] Minimap draws frames and nodes with flat and non-flat styles") {
	GraphEdit *graph = memnew(GraphEdit);
	graph->set_size(Size2(640, 360));
	graph->set_minimap_enabled(true);
	graph->add_child(memnew(GraphFrame));
	graph->add_child(memnew(GraphNode));
	SceneTree::get_singleton()->get_root()->add_child(graph);

	GraphEditMinimap *minimap = graph->get_minimap();
	SUBCASE("Default node style supports tinting") {
		Ref<StyleBoxFlat> style = minimap->get_theme_stylebox("node");
		CHECK(style.is_valid());
	}

	SUBCASE("Custom node style need not be flat") {
		Ref<StyleBoxEmpty> style;
		style.instantiate();
		minimap->add_theme_style_override("node", style);
		CHECK(minimap->get_theme_stylebox("node").ptr() == style.ptr());
	}

	// Flush layout changes before requesting a single draw.
	MessageQueue::get_singleton()->flush();
	SIGNAL_WATCH(minimap, SNAME("draw"));
	minimap->queue_redraw();
	MessageQueue::get_singleton()->flush();
	Array signal_args;
	signal_args.push_back(Array());
	SIGNAL_CHECK("draw", signal_args);
	SIGNAL_UNWATCH(minimap, SNAME("draw"));
	memdelete(graph);
}

} // namespace TestGraphNode

#endif // ADVANCED_GUI_DISABLED
