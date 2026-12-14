/**************************************************************************/
/*  ai_controller_registry.cpp                                            */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             BLAZIUM ENGINE                             */
/*                          https://blazium.app                           */
/**************************************************************************/

#include "ai_controller_registry.h"

#include "ai_controller_client.h"
#include "ai_controller_server.h"

#include "core/object/class_db.h"

AIControllerRegistry *AIControllerRegistry::singleton = nullptr;

void AIControllerRegistry::_bind_methods() {
	ClassDB::bind_method(D_METHOD("get_clients"), &AIControllerRegistry::get_clients);
	ClassDB::bind_method(D_METHOD("get_servers"), &AIControllerRegistry::get_servers);
	ClassDB::bind_method(D_METHOD("get_primary_client"), &AIControllerRegistry::get_primary_client);
	ClassDB::bind_method(D_METHOD("get_primary_server"), &AIControllerRegistry::get_primary_server);
	ClassDB::bind_method(D_METHOD("find_client_by_game", "game_name"), &AIControllerRegistry::find_client_by_game);
	ClassDB::bind_method(D_METHOD("get_status_snapshot"), &AIControllerRegistry::get_status_snapshot);
}

AIControllerRegistry *AIControllerRegistry::get_singleton() {
	return singleton;
}

void AIControllerRegistry::_prune_invalid() {
	for (int i = client_ids.size() - 1; i >= 0; i--) {
		if (!Object::cast_to<AIControllerClient>(ObjectDB::get_instance(client_ids[i]))) {
			client_ids.remove_at(i);
		}
	}
	for (int i = server_ids.size() - 1; i >= 0; i--) {
		if (!Object::cast_to<AIControllerServer>(ObjectDB::get_instance(server_ids[i]))) {
			server_ids.remove_at(i);
		}
	}
}

void AIControllerRegistry::register_client(AIControllerClient *p_client) {
	if (!p_client) {
		return;
	}
	ObjectID id = p_client->get_instance_id();
	if (!client_ids.has(id)) {
		client_ids.push_back(id);
	}
}

void AIControllerRegistry::unregister_client(AIControllerClient *p_client) {
	if (!p_client) {
		return;
	}
	client_ids.erase(p_client->get_instance_id());
}

void AIControllerRegistry::register_server(AIControllerServer *p_server) {
	if (!p_server) {
		return;
	}
	ObjectID id = p_server->get_instance_id();
	if (!server_ids.has(id)) {
		server_ids.push_back(id);
	}
}

void AIControllerRegistry::unregister_server(AIControllerServer *p_server) {
	if (!p_server) {
		return;
	}
	server_ids.erase(p_server->get_instance_id());
}

Array AIControllerRegistry::get_clients() {
	_prune_invalid();
	Array out;
	for (int i = 0; i < client_ids.size(); i++) {
		Object *obj = ObjectDB::get_instance(client_ids[i]);
		if (obj) {
			out.push_back(obj);
		}
	}
	return out;
}

Array AIControllerRegistry::get_servers() {
	_prune_invalid();
	Array out;
	for (int i = 0; i < server_ids.size(); i++) {
		Object *obj = ObjectDB::get_instance(server_ids[i]);
		if (obj) {
			out.push_back(obj);
		}
	}
	return out;
}

Object *AIControllerRegistry::get_primary_client() {
	_prune_invalid();
	if (client_ids.is_empty()) {
		return nullptr;
	}
	return ObjectDB::get_instance(client_ids[0]);
}

Object *AIControllerRegistry::get_primary_server() {
	_prune_invalid();
	if (server_ids.is_empty()) {
		return nullptr;
	}
	return ObjectDB::get_instance(server_ids[0]);
}

Object *AIControllerRegistry::find_client_by_game(const String &p_game_name) {
	_prune_invalid();
	for (int i = 0; i < client_ids.size(); i++) {
		AIControllerClient *c = Object::cast_to<AIControllerClient>(ObjectDB::get_instance(client_ids[i]));
		if (c && c->get_game_name() == p_game_name) {
			return c;
		}
	}
	return nullptr;
}

Dictionary AIControllerRegistry::get_status_snapshot() {
	_prune_invalid();
	Array clients_arr;
	for (int i = 0; i < client_ids.size(); i++) {
		AIControllerClient *c = Object::cast_to<AIControllerClient>(ObjectDB::get_instance(client_ids[i]));
		if (c) {
			clients_arr.push_back(c->get_status_dict());
		}
	}
	Array servers_arr;
	for (int i = 0; i < server_ids.size(); i++) {
		AIControllerServer *s = Object::cast_to<AIControllerServer>(ObjectDB::get_instance(server_ids[i]));
		if (s) {
			servers_arr.push_back(s->get_status_dict());
		}
	}
	Dictionary out;
	out["client_count"] = clients_arr.size();
	out["server_count"] = servers_arr.size();
	out["clients"] = clients_arr;
	out["servers"] = servers_arr;
	return out;
}

AIControllerRegistry::AIControllerRegistry() {
	singleton = this;
}

AIControllerRegistry::~AIControllerRegistry() {
	if (singleton == this) {
		singleton = nullptr;
	}
}
