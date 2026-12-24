/**************************************************************************/
/*  register_types.cpp                                                    */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             BLAZIUM ENGINE                             */
/*                          https://blazium.app                           */
/**************************************************************************/

#include "register_types.h"

#include "ai_action.h"
#include "ai_action_window.h"
#include "ai_controller_backend.h"
#include "ai_controller_client.h"
#include "ai_controller_local_llm_backend.h"
#include "ai_controller_protocol.h"
#include "ai_controller_randy_backend.h"
#include "ai_controller_registry.h"
#include "ai_controller_server.h"
#include "ai_controller_voice_bridge.h"
#include "ai_controller_voice_channel.h"
#include "neuro_controller.h"

#include "core/config/engine.h"
#include "core/config/project_settings.h"
#include "core/object/class_db.h"

static AIControllerRegistry *ai_controller_registry = nullptr;

static void ai_controller_register_project_settings() {
	GLOBAL_DEF("ai_controller/connection/default_ws_url", "");
	GLOBAL_DEF("ai_controller/connection/reconnect_interval_sec", 3.0);
	GLOBAL_DEF("ai_controller/actions/dying_grace_period_sec", 2.0);
	GLOBAL_DEF("ai_controller/server/default_bind_host", "127.0.0.1");
	GLOBAL_DEF("ai_controller/server/default_port", 8000);
	GLOBAL_DEF("ai_controller/server/max_force_retries", 3);
	GLOBAL_DEF("ai_controller/voice/sample_rate", 48000);
}

void initialize_ai_controller_module(ModuleInitializationLevel p_level) {
	if (p_level != MODULE_INITIALIZATION_LEVEL_SCENE) {
		return;
	}

	ai_controller_register_project_settings();

	GDREGISTER_CLASS(AIControllerRegistry);
	GDREGISTER_CLASS(AIControllerProtocol);
	GDREGISTER_CLASS(AIActionResult);
	GDREGISTER_CLASS(AIAction);
	GDREGISTER_CLASS(AIActionWindow);
	GDREGISTER_CLASS(AIControllerClient);
	GDREGISTER_CLASS(NeuroController);
	GDREGISTER_CLASS(AIControllerBackend);
	GDREGISTER_CLASS(AIControllerRandyBackend);
	GDREGISTER_CLASS(AIControllerLocalLLMBackend);
	GDREGISTER_CLASS(AIControllerServer);
	GDREGISTER_CLASS(AIControllerVoiceChannel);
	GDREGISTER_CLASS(AIControllerVoiceBridge);

	ai_controller_registry = memnew(AIControllerRegistry);
	Engine::get_singleton()->add_singleton(Engine::Singleton("AIControllerRegistry", ai_controller_registry));
}

void uninitialize_ai_controller_module(ModuleInitializationLevel p_level) {
	if (p_level != MODULE_INITIALIZATION_LEVEL_SCENE) {
		return;
	}

	if (ai_controller_registry) {
		Engine::get_singleton()->remove_singleton("AIControllerRegistry");
		memdelete(ai_controller_registry);
		ai_controller_registry = nullptr;
	}
}
