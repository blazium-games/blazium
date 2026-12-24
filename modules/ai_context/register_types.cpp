/**************************************************************************/
/*  register_types.cpp                                                    */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             BLAZIUM ENGINE                             */
/*                          https://blazium.app                           */
/**************************************************************************/

#include "register_types.h"

#include "ai_agent_bridge.h"
#include "ai_context.h"
#include "ai_interaction_log.h"
#include "ai_memory_store.h"
#include "ai_vision_serializer.h"

#include "core/config/project_settings.h"
#include "core/object/class_db.h"

static void ai_context_register_project_settings() {
	GLOBAL_DEF("ai_context/memory/default_backend", 0);
	GLOBAL_DEF("ai_context/memory/max_entries", 10000);
	GLOBAL_DEF("ai_context/vision/default_width", 64);
	GLOBAL_DEF("ai_context/vision/default_height", 64);
	GLOBAL_DEF("ai_context/logging/max_file_size_mb", 50);
}

void initialize_ai_context_module(ModuleInitializationLevel p_level) {
	if (p_level != MODULE_INITIALIZATION_LEVEL_SCENE) {
		return;
	}

	ai_context_register_project_settings();

	GDREGISTER_CLASS(AIVisionSerializer);
	GDREGISTER_CLASS(AIMemoryStore);
	GDREGISTER_CLASS(AIContext);
	GDREGISTER_CLASS(AIInteractionLog);
	GDREGISTER_CLASS(AIAgentBridge);
}

void uninitialize_ai_context_module(ModuleInitializationLevel p_level) {
	(void)p_level;
}
