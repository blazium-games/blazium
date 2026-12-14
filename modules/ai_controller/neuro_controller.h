/**************************************************************************/
/*  neuro_controller.h                                                    */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             BLAZIUM ENGINE                             */
/*                          https://blazium.app                           */
/**************************************************************************/

#pragma once

#include "ai_controller_client.h"

// Thin VedalAI Neuro preset over AIControllerClient.
// Enables strict Neuro wire mode, reads NEURO_SDK_WS_URL automatically,
// and exposes ergonomics matching addons/neuro-sdk.
class NeuroController : public AIControllerClient {
	GDCLASS(NeuroController, AIControllerClient);

protected:
	static void _bind_methods();

public:
	Error register_neuro_actions(const Array &p_actions);
	void unregister_neuro_actions(const PackedStringArray &p_names);
	void send_neuro_context(const String &p_message, bool p_silent = false);
	void force_neuro_actions(const String &p_state, const String &p_query, const PackedStringArray &p_action_names, bool p_ephemeral_context = false, AIControllerProtocol::ForcePriority p_priority = AIControllerProtocol::PRIORITY_LOW);

	NeuroController();
	~NeuroController() = default;
};
