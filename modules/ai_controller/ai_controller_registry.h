/**************************************************************************/
/*  ai_controller_registry.h                                              */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             BLAZIUM ENGINE                             */
/*                          https://blazium.app                           */
/**************************************************************************/

#pragma once

#include "core/object/object.h"
#include "core/object/object_id.h"
#include "core/templates/vector.h"
#include "core/variant/array.h"
#include "core/variant/dictionary.h"

class AIControllerClient;
class AIControllerServer;

// Runtime discovery singleton tracking live AIControllerClient and AIControllerServer nodes.
// Enables JustAMCP, RemoteControl, Autowork, and game scripts to inspect or drive active controllers.
class AIControllerRegistry : public Object {
	GDCLASS(AIControllerRegistry, Object);

	static AIControllerRegistry *singleton;

	Vector<ObjectID> client_ids;
	Vector<ObjectID> server_ids;

	void _prune_invalid();

protected:
	static void _bind_methods();

public:
	static AIControllerRegistry *get_singleton();

	void register_client(AIControllerClient *p_client);
	void unregister_client(AIControllerClient *p_client);
	void register_server(AIControllerServer *p_server);
	void unregister_server(AIControllerServer *p_server);

	Array get_clients();
	Array get_servers();
	Object *get_primary_client();
	Object *get_primary_server();
	Object *find_client_by_game(const String &p_game_name);
	Dictionary get_status_snapshot();

	AIControllerRegistry();
	~AIControllerRegistry();
};
