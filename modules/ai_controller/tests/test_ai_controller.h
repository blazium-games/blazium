/**************************************************************************/
/*  test_ai_controller.h                                                  */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             BLAZIUM ENGINE                             */
/*                          https://blazium.app                           */
/**************************************************************************/

#pragma once

#include "tests/test_macros.h"

#include "../ai_action.h"
#include "../ai_action_window.h"
#include "../ai_controller_backend.h"
#include "../ai_controller_client.h"
#include "../ai_controller_local_llm_backend.h"
#include "../ai_controller_protocol.h"
#include "../ai_controller_randy_backend.h"
#include "../ai_controller_registry.h"
#include "../ai_controller_server.h"
#include "../ai_controller_voice_bridge.h"
#include "../ai_controller_voice_channel.h"
#include "../neuro_controller.h"

#include "core/io/json.h"
#include "core/object/callable_mp.h"

namespace TestAIController {

struct ActionProbe {
	int validate_calls = 0;
	int execute_calls = 0;
	String last_choice;
	bool should_succeed = true;
};

class ProbeCallableTarget : public Object {
	GDCLASS(ProbeCallableTarget, Object);

public:
	ActionProbe *probe = nullptr;

	Ref<AIActionResult> validate_fn(const Dictionary &p_data, Dictionary p_state) {
		if (probe) {
			probe->validate_calls++;
		}
		if (probe && !probe->should_succeed) {
			return AIActionResult::failure("rejected by probe");
		}
		p_state["choice"] = p_data.get("choice", "");
		return AIActionResult::success("validated ok");
	}

	void execute_fn(const Dictionary &p_state) {
		if (probe) {
			probe->execute_calls++;
			probe->last_choice = p_state.get("choice", "");
		}
	}
};

TEST_CASE("[AIController] Protocol codec, validation, and GBNF generation") {
	// Action name validation
	CHECK(AIControllerProtocol::validate_action_name("play_move"));
	CHECK(AIControllerProtocol::validate_action_name("move-north_1"));
	CHECK_FALSE(AIControllerProtocol::validate_action_name(""));
	CHECK_FALSE(AIControllerProtocol::validate_action_name("PlayMove"));
	CHECK_FALSE(AIControllerProtocol::validate_action_name("bad name!"));

	// Strict Neuro schema validation flags $ref / oneOf
	Dictionary bad_schema;
	bad_schema["$ref"] = "#/defs/foo";
	Dictionary check_strict = AIControllerProtocol::validate_action_schema(bad_schema, true);
	CHECK_FALSE(bool(check_strict["valid"]));
	Dictionary check_relaxed = AIControllerProtocol::validate_action_schema(bad_schema, false);
	CHECK(bool(check_relaxed["valid"]));

	// Neuro wire action.data supports both JSON string and Dictionary
	Dictionary invoke_str = AIControllerProtocol::build_action_invoke("id_1", "move", Dictionary(), true);
	String encoded = AIControllerProtocol::encode_message(invoke_str);
	Dictionary parsed = AIControllerProtocol::parse_message(encoded);
	CHECK(bool(parsed["ok"]));
	CHECK(String(parsed["command"]) == "action");

	Dictionary pd_str = AIControllerProtocol::parse_action_data("{\"x\": 3}");
	CHECK(bool(pd_str["ok"]));
	CHECK(int(Dictionary(pd_str["data"])["x"]) == 3);

	Dictionary pd_bad = AIControllerProtocol::parse_action_data("{not valid json");
	CHECK_FALSE(bool(pd_bad["ok"]));

	// Force priority mapping
	CHECK(AIControllerProtocol::priority_to_string(AIControllerProtocol::PRIORITY_CRITICAL) == "critical");
	CHECK(AIControllerProtocol::string_to_priority("HIGH") == AIControllerProtocol::PRIORITY_HIGH);

	// JSON Schema -> GBNF grammar
	Dictionary props;
	props["square"] = AIAction::schema_int(0, 8, "Board square");
	Array dirs;
	dirs.push_back("north");
	dirs.push_back("south");
	props["dir"] = AIAction::schema_enum(dirs);
	PackedStringArray req;
	req.push_back("square");
	Dictionary schema = AIAction::schema_object(props, req);

	Ref<AIAction> act = AIAction::create("play", "Play a square", schema);
	Array actions;
	actions.push_back(act->to_protocol_dict());
	String gbnf = AIControllerProtocol::actions_to_gbnf(actions);
	CHECK(gbnf.contains("root ::="));
	CHECK(gbnf.contains("play"));
	CHECK(gbnf.contains("square"));
	CHECK(gbnf.contains("north"));
}

TEST_CASE("[AIController] Two-phase AIAction validation-before-execution and AIActionWindow lifecycle") {
	AIControllerClient *client = memnew(AIControllerClient);
	client->set_game_name("TicTacToe");

	ActionProbe probe;
	ProbeCallableTarget *target = memnew(ProbeCallableTarget);
	target->probe = &probe;

	Dictionary props;
	Array choices;
	choices.push_back("rock");
	choices.push_back("paper");
	props["choice"] = AIAction::schema_enum(choices);
	PackedStringArray req;
	req.push_back("choice");
	Dictionary schema = AIAction::schema_object(props, req);

	Ref<AIAction> act = AIAction::create(
			"pick",
			"Pick a move",
			schema,
			callable_mp(target, &ProbeCallableTarget::validate_fn),
			callable_mp(target, &ProbeCallableTarget::execute_fn));

	AIActionWindow *win = client->create_action_window();
	CHECK(win->get_window_state() == AIActionWindow::STATE_BUILDING);
	CHECK(win->add_action(act) == OK);
	win->set_force(0.0, "Choose rock or paper", "Round 1", false, AIControllerProtocol::PRIORITY_HIGH);
	CHECK(win->register_window() == OK);
	CHECK(win->get_window_state() == AIActionWindow::STATE_FORCED);
	CHECK(client->has_active_forced_window());

	// Second forced window must be refused while first is active.
	AIActionWindow *win2 = client->create_action_window();
	CHECK(win2->add_action(act) == OK);
	win2->set_force(0.0, "Duplicate force");
	CHECK(win2->register_window() == ERR_BUSY);

	// Invalid schema payload must fail before calling validator/executor and keep window open.
	Dictionary bad_data;
	bad_data["choice"] = "lizard";
	Dictionary res_bad = client->invoke_action_locally("pick", bad_data);
	CHECK_FALSE(bool(res_bad["success"]));
	CHECK(probe.validate_calls == 0);
	CHECK(probe.execute_calls == 0);
	CHECK_FALSE(win->is_ended());

	// Valid payload succeeds, ends window BEFORE execution, and hands state dictionary over.
	Dictionary good_data;
	good_data["choice"] = "rock";
	Dictionary res_ok = client->invoke_action_locally("pick", good_data);
	CHECK(bool(res_ok["success"]));
	CHECK(probe.validate_calls == 1);
	CHECK(probe.execute_calls == 1);
	CHECK(probe.last_choice == "rock");
	CHECK(win->is_ended());
	CHECK_FALSE(client->has_active_forced_window());

	// Subsequent call during dying grace period fails cleanly as expired.
	Dictionary res_late = client->invoke_action_locally("pick", good_data);
	CHECK_FALSE(bool(res_late["success"]));

	memdelete(target);
	memdelete(client);
}

TEST_CASE("[AIController] Direct in-process Client <-> Server roundtrip with Randy backend and speech gating") {
	AIControllerServer *server = memnew(AIControllerServer);
	server->set_character_id("neuro_test");
	server->set_character_display_name("Neuro Test");
	server->set_force_retry_delay_sec(0.0);

	Ref<AIControllerRandyBackend> randy;
	randy.instantiate();
	randy->set_seed(42);
	server->set_backend(randy);

	AIControllerClient *client = memnew(AIControllerClient);
	client->set_game_name("DirectTestGame");

	ActionProbe probe;
	ProbeCallableTarget *target = memnew(ProbeCallableTarget);
	target->probe = &probe;

	Dictionary props;
	Array choices;
	choices.push_back("left");
	choices.push_back("right");
	props["choice"] = AIAction::schema_enum(choices);
	PackedStringArray req;
	req.push_back("choice");
	Dictionary schema = AIAction::schema_object(props, req);

	Ref<AIAction> act = AIAction::create(
			"turn",
			"Turn left or right",
			schema,
			callable_mp(target, &ProbeCallableTarget::validate_fn),
			callable_mp(target, &ProbeCallableTarget::execute_fn));

	CHECK(client->attach_local_server(server) == OK);
	CHECK(client->is_connected_to_server());
	CHECK(client->get_character_id() == "neuro_test");
	CHECK(client->get_character_display_name() == "Neuro Test");

	CHECK(client->register_action(act) == OK);
	PackedInt64Array peers = server->get_connected_peer_ids();
	CHECK(peers.size() == 1);
	CHECK(server->get_peer_actions(peers[0]).size() == 1);

	// Speech gating: while speech is active, non-critical force is deferred until speech/ended.
	client->notify_speech_started("Narrator", "Hold on...");
	CHECK(server->is_peer_speech_active(peers[0]));

	PackedStringArray forced_names;
	forced_names.push_back("turn");
	client->force_actions("Corridor", "Pick a direction", forced_names, false, AIControllerProtocol::PRIORITY_LOW);
	CHECK(probe.execute_calls == 0);

	// Ending speech releases the deferred force and Randy executes a schema-valid action.
	client->notify_speech_ended();
	CHECK_FALSE(server->is_peer_speech_active(peers[0]));
	CHECK(probe.execute_calls == 1);
	CHECK((probe.last_choice == "left" || probe.last_choice == "right"));

	client->detach_local_server();
	memdelete(target);
	memdelete(client);
	memdelete(server);
}

TEST_CASE("[AIController] VoiceChannel PCM resampling, int16 conversion, and direct pairing") {
	// Stereo 24 kHz -> Mono 48 kHz should double frame count and average channels.
	PackedFloat32Array stereo_24k;
	stereo_24k.resize(480 * 2); // 20 ms at 24 kHz stereo
	for (int i = 0; i < 480; i++) {
		stereo_24k.set(i * 2, 0.5f);
		stereo_24k.set(i * 2 + 1, 0.5f);
	}
	PackedFloat32Array mono_48k = AIControllerVoiceChannel::resample_to_mono(stereo_24k, 24000, 2, 48000);
	CHECK(mono_48k.size() == 960);
	CHECK(Math::is_equal_approx(mono_48k[10], 0.5f, 0.01f));

	// Int16 LE roundtrip
	PackedByteArray pcm16 = AIControllerVoiceChannel::float_pcm_to_int16_le(mono_48k);
	CHECK(pcm16.size() == 960 * 2);
	PackedFloat32Array restored = AIControllerVoiceChannel::int16_le_to_float_pcm(pcm16);
	CHECK(restored.size() == 960);
	CHECK(Math::is_equal_approx(restored[10], 0.5f, 0.01f));

	// Direct pairing & ring-buffer cap
	AIControllerVoiceChannel *ch_a = memnew(AIControllerVoiceChannel);
	AIControllerVoiceChannel *ch_b = memnew(AIControllerVoiceChannel);
	ch_b->set_max_buffer_seconds(1);
	ch_b->set_target_sample_rate(8000);
	ch_a->set_target_sample_rate(8000);
	ch_a->pair_direct_channel(ch_b);
	CHECK(ch_a->is_voice_ready());
	CHECK(ch_b->is_voice_ready());

	ch_a->register_speaker("player1", "Alice");
	CHECK(String(ch_b->get_registered_speakers().get("player1", "")) == "Alice");

	PackedFloat32Array big_chunk;
	big_chunk.resize(12000); // 1.5s at 8 kHz > 1s cap
	ch_a->send_agent_audio(big_chunk, 8000, 1);
	CHECK(ch_b->get_buffered_sample_count() == 8000);

	PackedFloat32Array drained = ch_b->drain_received_audio();
	CHECK(drained.size() == 8000);
	CHECK(ch_b->get_buffered_sample_count() == 0);

	memdelete(ch_a);
	memdelete(ch_b);
}

TEST_CASE("[AIController] NeuroController preset defaults") {
	NeuroController *neuro = memnew(NeuroController);
	CHECK(neuro->is_strict_neuro_mode());
	CHECK(neuro->get_auto_connect());
	CHECK(neuro->get_auto_reconnect());
	memdelete(neuro);
}

} // namespace TestAIController
