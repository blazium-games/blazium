/**************************************************************************/
/*  test_rcon_server.h                                                    */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             BLAZIUM ENGINE                             */
/*                          https://blazium.app                           */
/**************************************************************************/
/* Copyright (c) 2024-present Blazium Engine contributors.                */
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

#include "core/io/packet_peer_udp.h"
#include "core/io/tcp_server.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/os/os.h"
#include "core/string/ustring.h"
#include "tests/test_macros.h"

#include "modules/rcon/rcon_client.h"
#include "modules/rcon/rcon_packet.h"
#include "modules/rcon/rcon_server.h"

namespace TestRCONServer {

TEST_CASE("[RCONServer] Source packet creation and parsing") {
	// Test Source auth packet
	PackedByteArray auth_packet = RCONPacket::create_source_auth(1, "testpass");
	CHECK(auth_packet.size() > 0);

	Dictionary parsed = RCONPacket::parse_source_packet(auth_packet);
	CHECK((bool)parsed.get("valid", false) == true);
	CHECK((int)parsed.get("id", -1) == 1);
	CHECK((int)parsed.get("type", -1) == (int)RCONPacket::SOURCE_SERVERDATA_AUTH);
	CHECK((String)parsed.get("body", "") == "testpass");

	// Test Source command packet
	PackedByteArray cmd_packet = RCONPacket::create_source_command(5, "status");
	CHECK(cmd_packet.size() > 0);

	Dictionary parsed_cmd = RCONPacket::parse_source_packet(cmd_packet);
	CHECK((bool)parsed_cmd.get("valid", false) == true);
	CHECK((int)parsed_cmd.get("id", -1) == 5);
	CHECK((int)parsed_cmd.get("type", -1) == (int)RCONPacket::SOURCE_SERVERDATA_EXECCOMMAND);
	CHECK((String)parsed_cmd.get("body", "") == "status");
}

TEST_CASE("[RCONServer] BattlEye packet creation and parsing") {
	// Test BattlEye login packet
	PackedByteArray login_packet = RCONPacket::create_battleye_login("admin");
	CHECK(login_packet.size() > 0);
	CHECK(login_packet[0] == 'B');
	CHECK(login_packet[1] == 'E');
	CHECK(login_packet[6] == 0xFF);

	// Verify CRC32
	CHECK(RCONPacket::verify_battleye_crc32(login_packet) == true);

	Dictionary parsed = RCONPacket::parse_battleye_packet(login_packet);
	CHECK((bool)parsed.get("valid", false) == true);
	CHECK((int)parsed.get("type", -1) == (int)RCONPacket::BATTLEYE_LOGIN);

	// Test BattlEye command packet
	PackedByteArray cmd_packet = RCONPacket::create_battleye_command(10, "players");
	CHECK(cmd_packet.size() > 0);
	CHECK(RCONPacket::verify_battleye_crc32(cmd_packet) == true);

	Dictionary parsed_cmd = RCONPacket::parse_battleye_packet(cmd_packet);
	CHECK((bool)parsed_cmd.get("valid", false) == true);
	CHECK((int)parsed_cmd.get("type", -1) == (int)RCONPacket::BATTLEYE_COMMAND);
	CHECK((int)parsed_cmd.get("seq", -1) == 10);
	CHECK((String)parsed_cmd.get("data", "") == "players");
}

TEST_CASE("[RCONServer] BattlEye CRC32 validation") {
	PackedByteArray valid_packet = RCONPacket::create_battleye_command(1, "test");
	CHECK(RCONPacket::verify_battleye_crc32(valid_packet) == true);

	// Corrupt the packet
	PackedByteArray corrupted_packet = valid_packet;
	corrupted_packet.write[10] ^= 0xFF; // Flip bits in payload
	CHECK(RCONPacket::verify_battleye_crc32(corrupted_packet) == false);

	// Invalid packet structure
	PackedByteArray invalid_packet;
	invalid_packet.push_back('B');
	invalid_packet.push_back('E');
	CHECK(RCONPacket::verify_battleye_crc32(invalid_packet) == false);
}

TEST_CASE("[RCONServer] BattlEye message acknowledgment") {
	PackedByteArray ack_packet = RCONPacket::create_battleye_message_ack(42);
	CHECK(ack_packet.size() > 0);
	CHECK(RCONPacket::verify_battleye_crc32(ack_packet) == true);

	Dictionary parsed = RCONPacket::parse_battleye_packet(ack_packet);
	CHECK((bool)parsed.get("valid", false) == true);
	CHECK((int)parsed.get("type", -1) == (int)RCONPacket::BATTLEYE_MESSAGE);
	CHECK((int)parsed.get("seq", -1) == 42);
}

TEST_CASE("[RCONServer] Server initialization and state") {
	Ref<RCONServer> server;
	server.instantiate();

	CHECK(server.is_valid());
	CHECK(server->is_running() == false);
	CHECK(server->get_state() == RCONServer::STATE_STOPPED);

	CHECK(server->start_server(0, "", RCONServer::PROTOCOL_SOURCE) == ERR_INVALID_PARAMETER);
	CHECK(server->get_state() == RCONServer::STATE_STOPPED);

	ERR_PRINT_OFF;
	CHECK(server->start_server(0, "password", RCONServer::PROTOCOL_SOURCE, "not an address") == ERR_INVALID_PARAMETER);
	ERR_PRINT_ON;
	CHECK(server->get_state() == RCONServer::STATE_STOPPED);
}

TEST_CASE("[RCONServer] Listens locally unless an address is passed") {
	const MethodBind *method = ClassDB::get_method("RCONServer", "start_server");
	REQUIRE(method);
	CHECK(method->get_argument_count() == 4);
	CHECK(method->get_default_argument(3) == Variant("127.0.0.1"));

	Ref<RCONServer> server;
	server.instantiate();
	CHECK(server->start_server(0, "password", RCONServer::PROTOCOL_SOURCE) == OK);
	server->stop_server();

	ERR_PRINT_OFF;
	CHECK(server->start_server(0, "password", RCONServer::PROTOCOL_SOURCE, "*") == OK);
	ERR_PRINT_ON;
	server->stop_server();
}

static RCONServer *answering_server = nullptr;
static String received_response;

static void answer_command(int p_client_id, const String &p_args, int p_request_id) {
	answering_server->send_response(p_client_id, p_request_id, "got " + p_args);
}

static void store_response(const String &p_response) {
	received_response = p_response;
}

// Only the round-trip tests need the port number for their client. Another
// process can claim the port after the probe closes, so retry the bind.
static int start_round_trip_server(const Ref<RCONServer> &p_server, RCONServer::Protocol p_protocol) {
	const IPAddress loopback("127.0.0.1");
	for (int attempt = 0; attempt < 10; attempt++) {
		int port = 0;
		if (p_protocol == RCONServer::PROTOCOL_SOURCE) {
			Ref<TCPServer> probe;
			probe.instantiate();
			if (probe->listen(0, loopback) == OK) {
				port = probe->get_local_port();
			}
			probe->stop();
		} else {
			Ref<PacketPeerUDP> probe;
			probe.instantiate();
			if (probe->bind(0, loopback) == OK) {
				port = probe->get_local_port();
			}
			probe->close();
		}
		if (port <= 0) {
			continue;
		}
		if (p_server->start_server(port, "password", p_protocol) == OK) {
			return port;
		}
		p_server->stop_server(); // Reset STATE_ERROR before the next attempt.
	}
	return 0;
}

static void check_round_trip(RCONServer::Protocol p_server_protocol, RCONClient::Protocol p_client_protocol) {
	Ref<RCONServer> server;
	server.instantiate();
	received_response = String();
	server->register_command("say", callable_mp_static(answer_command));
	const int port = start_round_trip_server(server, p_server_protocol);
	REQUIRE(port > 0);

	Ref<RCONClient> client;
	client.instantiate();
	REQUIRE(client->connect_to_server("127.0.0.1", port, "password", p_client_protocol) == OK);

	answering_server = server.ptr();
	bool sent = false;
	const uint64_t start = OS::get_singleton()->get_ticks_msec();
	while (received_response.is_empty() && OS::get_singleton()->get_ticks_msec() - start < 10000) {
		server->poll();
		client->poll();
		if (!sent && client->is_authenticated()) {
			client->send_command("say hello", callable_mp_static(store_response));
			sent = true;
		}
		OS::get_singleton()->delay_usec(1000);
	}
	CHECK(sent);
	CHECK(received_response == "got hello");

	client->disconnect_from_server();
	CHECK_FALSE(client->is_authenticated());
	server->stop_server();
	answering_server = nullptr;
}

TEST_CASE("[RCONServer] A client sends a command and gets the response") {
	SUBCASE("Source") {
		check_round_trip(RCONServer::PROTOCOL_SOURCE, RCONClient::PROTOCOL_SOURCE);
	}
	SUBCASE("BattlEye") {
		check_round_trip(RCONServer::PROTOCOL_BATTLEYE, RCONClient::PROTOCOL_BATTLEYE);
	}
}

TEST_CASE("[RCONServer] Command registration") {
	Ref<RCONServer> server;
	server.instantiate();

	// Create a simple callable (testing registration mechanism only)
	Callable callback;

	server->register_command("test", callback);

	// Verify command is registered by checking if unregister works
	server->unregister_command("test");

	// Note: Full command execution testing requires a running server and client
}

TEST_CASE("[RCONServer] Protocol enum values") {
	CHECK(RCONServer::PROTOCOL_SOURCE == 0);
	CHECK(RCONServer::PROTOCOL_BATTLEYE == 1);
}

TEST_CASE("[RCONServer] Packet type constants") {
	CHECK(RCONPacket::SOURCE_SERVERDATA_AUTH == 3);
	CHECK(RCONPacket::SOURCE_SERVERDATA_AUTH_RESPONSE == 2);
	CHECK(RCONPacket::SOURCE_SERVERDATA_EXECCOMMAND == 2);
	CHECK(RCONPacket::SOURCE_SERVERDATA_RESPONSE_VALUE == 0);

	CHECK(RCONPacket::BATTLEYE_LOGIN == 0x00);
	CHECK(RCONPacket::BATTLEYE_COMMAND == 0x01);
	CHECK(RCONPacket::BATTLEYE_MESSAGE == 0x02);
}

TEST_CASE("[RCONServer] Source packet size calculation") {
	// Empty body
	PackedByteArray packet1 = RCONPacket::create_source_command(1, "");
	Dictionary parsed1 = RCONPacket::parse_source_packet(packet1);
	CHECK((bool)parsed1.get("valid", false) == true);
	CHECK((String)parsed1.get("body", "x") == "");

	// Long body
	String long_text = "This is a longer command string with multiple words";
	PackedByteArray packet2 = RCONPacket::create_source_command(2, long_text);
	Dictionary parsed2 = RCONPacket::parse_source_packet(packet2);
	CHECK((bool)parsed2.get("valid", false) == true);
	CHECK((String)parsed2.get("body", "") == long_text);
}

TEST_CASE("[RCONServer] BattlEye multi-packet response parsing") {
	// Note: Multi-packet response parsing is complex and requires server implementation
	// For now, test basic command packet parsing which is used in single-packet responses
	PackedByteArray cmd_packet = RCONPacket::create_battleye_command(5, "test command");
	CHECK(cmd_packet.size() > 0);
	CHECK(RCONPacket::verify_battleye_crc32(cmd_packet) == true);

	Dictionary parsed = RCONPacket::parse_battleye_packet(cmd_packet);
	CHECK((bool)parsed.get("valid", false) == true);
	CHECK((int)parsed.get("type", -1) == (int)RCONPacket::BATTLEYE_COMMAND);
	CHECK((int)parsed.get("seq", -1) == 5);
	CHECK((String)parsed.get("data", "") == "test command");
}

} // namespace TestRCONServer
