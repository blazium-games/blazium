// blazium_wire.h — length-prefixed pipe frames shared with games_module.
// Keep this header in sync with games_module/module/games/blazium_wire.h.
#pragma once

#include <cctype>
#include <cstdint>
#include <cstring>
#include <random>
#include <string>
#include <vector>

enum BlaziumMessageType : uint32_t {
	BLAZIUM_MSG_USER_STATUS = 1,
	BLAZIUM_MSG_START_LOGIN = 2,
	BLAZIUM_MSG_CANCEL_LOGIN = 3,
	BLAZIUM_MSG_LOGIN_STATE = 4,
	BLAZIUM_MSG_PUBLIC_GAMES = 5,
	BLAZIUM_MSG_GAME_OVERVIEW = 6,
	BLAZIUM_MSG_CHANGELOG = 7,
	BLAZIUM_MSG_CHANGELOG_DETAIL = 8,
	BLAZIUM_MSG_PUBLIC_USER = 9,
	BLAZIUM_MSG_USER_SETTINGS = 10,
	BLAZIUM_MSG_SERVER_LOGON = 11,
	BLAZIUM_MSG_SERVER_LOGOFF = 12,
	BLAZIUM_MSG_SERVER_STATUS = 13,
	BLAZIUM_MSG_PLAYTIME = 14,
	BLAZIUM_MSG_CREATE_LOBBY = 15,
	BLAZIUM_MSG_JOIN_LOBBY = 16,
	BLAZIUM_MSG_LOBBY_STATUS = 17,
	BLAZIUM_MSG_FETCH_ICE = 18,
	BLAZIUM_MSG_LOBBY_SEAT = 19,
	BLAZIUM_MSG_LEAVE_LOBBY = 20,
	BLAZIUM_MSG_STEAM_TICKET = 21,
	BLAZIUM_MSG_REPORT_BUG = 22,
	BLAZIUM_MSG_OWNERSHIP = 23,
	BLAZIUM_MSG_PROGRESS = 24,
	BLAZIUM_MSG_SERVER_PROGRESS = 25,
	BLAZIUM_MSG_PROGRESS_READ = 26,
	BLAZIUM_MSG_PATCH_NOTICES = 27,
	BLAZIUM_MSG_PATCH_NOTICE_ACK = 28,
	BLAZIUM_MSG_SERVER_PROGRESS_READ = 29,
	BLAZIUM_MSG_INVENTORY = 30,
	BLAZIUM_MSG_BUG_NOTICES = 31,
	BLAZIUM_MSG_BUG_NOTICE_ACK = 32,
	BLAZIUM_MSG_REQUEST_TOKEN = 33,
	BLAZIUM_MSG_ANALYTICS = 34,
	BLAZIUM_MSG_ERROR = 0xFFFFFFFFu,
};

#pragma pack(push, 1)
struct BlaziumWireHeader {
	uint32_t message_type;
	uint32_t payload_size;
	uint64_t request_id;
};
#pragma pack(pop)

static_assert(sizeof(BlaziumWireHeader) == 16, "BlaziumWireHeader must be 16 bytes");

inline std::vector<uint8_t> blazium_wire_pack(uint32_t type, uint64_t request_id, const std::string &payload) {
	BlaziumWireHeader header{};
	header.message_type = type;
	header.payload_size = static_cast<uint32_t>(payload.size());
	header.request_id = request_id;
	std::vector<uint8_t> out(sizeof(header) + payload.size());
	std::memcpy(out.data(), &header, sizeof(header));
	if (!payload.empty()) {
		std::memcpy(out.data() + sizeof(header), payload.data(), payload.size());
	}
	return out;
}

inline constexpr size_t kBlaziumLogCap = 256 * 1024;

inline std::string blazium_cap_log(std::string text) {
	if (text.size() > kBlaziumLogCap) {
		text.erase(0, text.size() - kBlaziumLogCap);
	}
	return text;
}

inline void blazium_mask_span(std::string &text, size_t begin, size_t end) {
	if (end < begin || begin > text.size()) {
		return;
	}
	if (end > text.size()) {
		end = text.size();
	}
	text.replace(begin, end - begin, "<redacted>");
}

inline bool blazium_b64url(char c) {
	return std::isalnum(static_cast<unsigned char>(c)) || c == '-' || c == '_';
}

inline void blazium_mask_keyed(std::string &text, const char *key) {
	const std::string marker(key);
	for (size_t i = 0; (i = text.find(marker, i)) != std::string::npos;) {
		size_t end = i + marker.size();
		while (end < text.size() && text[end] != ' ' && text[end] != ',' && text[end] != '&' && text[end] != '\n' && text[end] != '\r' && text[end] != '"' && text[end] != '}') {
			++end;
		}
		blazium_mask_span(text, i + marker.size(), end);
		i += marker.size() + std::string("<redacted>").size();
	}
}

inline std::string blazium_redact_log(std::string text, const std::string &user_uid = {}) {
	text = blazium_cap_log(std::move(text));
	const std::string marker = "7656119";
	for (size_t i = 0; (i = text.find(marker, i)) != std::string::npos;) {
		size_t end = i + marker.size();
		int digits = 0;
		while (end < text.size() && text[end] >= '0' && text[end] <= '9' && digits < 10) {
			++end;
			++digits;
		}
		const bool left = i == 0 || !std::isalnum(static_cast<unsigned char>(text[i - 1]));
		const bool right = end >= text.size() || !std::isalnum(static_cast<unsigned char>(text[end]));
		if (digits == 10 && left && right && (end >= text.size() || text[end] < '0' || text[end] > '9')) {
			text.replace(i, end - i, "<steam_id>");
			i += std::string("<steam_id>").size();
		} else {
			i += marker.size();
		}
	}
	blazium_mask_keyed(text, "discord_id=");
	blazium_mask_keyed(text, "token=");
	blazium_mask_keyed(text, "ticket=");
	blazium_mask_keyed(text, "key=");
	blazium_mask_keyed(text, "password=");
	blazium_mask_keyed(text, "Authorization:");
	blazium_mask_keyed(text, "authorization:");
	for (size_t i = 0; (i = text.find("eyJ", i)) != std::string::npos;) {
		size_t end = i;
		int dots = 0;
		while (end < text.size()) {
			const char c = text[end];
			if (blazium_b64url(c)) {
				++end;
				continue;
			}
			if (c == '.' && dots < 2) {
				++dots;
				++end;
				continue;
			}
			break;
		}
		if (dots == 2 && end - i > 20) {
			text.replace(i, end - i, "<redacted>");
			i += std::string("<redacted>").size();
		} else {
			i += 3;
		}
	}
	for (size_t i = 0; i < text.size(); ++i) {
		if (text[i] != '@') {
			continue;
		}
		size_t begin = i;
		while (begin > 0 && (std::isalnum(static_cast<unsigned char>(text[begin - 1])) || text[begin - 1] == '.' || text[begin - 1] == '_' || text[begin - 1] == '+' || text[begin - 1] == '-')) {
			--begin;
		}
		size_t end = i + 1;
		int dots = 0;
		while (end < text.size() && (std::isalnum(static_cast<unsigned char>(text[end])) || text[end] == '.' || text[end] == '-')) {
			if (text[end] == '.') {
				++dots;
			}
			++end;
		}
		if (begin < i && end > i + 1 && dots >= 1) {
			text.replace(begin, end - begin, "<redacted>");
			i = begin + std::string("<redacted>").size();
		}
	}
	for (size_t i = 0; i < text.size(); ++i) {
		if (text[i] < '0' || text[i] > '9') {
			continue;
		}
		if (i > 0 && std::isalnum(static_cast<unsigned char>(text[i - 1]))) {
			continue;
		}
		size_t end = i;
		int octets = 0;
		size_t p = i;
		bool ok = true;
		while (octets < 4) {
			if (p >= text.size() || text[p] < '0' || text[p] > '9') {
				ok = false;
				break;
			}
			int value = 0;
			int digits = 0;
			while (p < text.size() && text[p] >= '0' && text[p] <= '9' && digits < 3) {
				value = value * 10 + (text[p] - '0');
				++p;
				++digits;
			}
			if (digits == 0 || value > 255) {
				ok = false;
				break;
			}
			++octets;
			if (octets == 4) {
				end = p;
				break;
			}
			if (p >= text.size() || text[p] != '.') {
				ok = false;
				break;
			}
			++p;
		}
		if (ok && octets == 4 && (end >= text.size() || !std::isalnum(static_cast<unsigned char>(text[end])))) {
			text.replace(i, end - i, "<redacted>");
			i += std::string("<redacted>").size();
		}
	}
	if (user_uid.size() >= 8) {
		for (size_t i = 0; (i = text.find(user_uid, i)) != std::string::npos;) {
			text.replace(i, user_uid.size(), "<redacted>");
			i += std::string("<redacted>").size();
		}
	}
	return text;
}

inline void blazium_bug_part(std::string &body, const std::string &boundary, const std::string &name, const std::string &value) {
	body += "--" + boundary + "\r\nContent-Disposition: form-data; name=\"" + name + "\"\r\n\r\n" + value + "\r\n";
}

struct BlaziumBugMultipart {
	std::string boundary;
	std::string body;
};

inline std::string blazium_bug_boundary() {
	std::random_device device;
	std::uniform_int_distribution<int> dist(0, 15);
	std::string boundary = "blazium-";
	for (int i = 0; i < 32; ++i) {
		boundary.push_back("0123456789abcdef"[dist(device)]);
	}
	return boundary;
}

inline BlaziumBugMultipart blazium_bug_multipart(const std::string &message, const std::string &client_version, const std::string &os_name, const std::string &arch, const std::string &build_id, const std::string &log_text, const std::string &screenshot_name, const std::string &screenshot_bytes) {
	const std::string boundary = blazium_bug_boundary();
	std::string body;
	blazium_bug_part(body, boundary, "message", message);
	if (!client_version.empty()) {
		blazium_bug_part(body, boundary, "client_version", client_version);
	}
	if (!os_name.empty()) {
		blazium_bug_part(body, boundary, "os", os_name);
	}
	if (!arch.empty()) {
		blazium_bug_part(body, boundary, "arch", arch);
	}
	if (!build_id.empty()) {
		blazium_bug_part(body, boundary, "build_id", build_id);
	}
	if (!log_text.empty()) {
		blazium_bug_part(body, boundary, "log", blazium_redact_log(log_text));
	}
	if (!screenshot_bytes.empty()) {
		const std::string name = screenshot_name.empty() ? "screenshot.png" : screenshot_name;
		body += "--" + boundary + "\r\nContent-Disposition: form-data; name=\"screenshot\"; filename=\"" + name + "\"\r\nContent-Type: application/octet-stream\r\n\r\n";
		body += screenshot_bytes;
		body += "\r\n";
	}
	body += "--" + boundary + "--\r\n";
	return BlaziumBugMultipart{boundary, body};
}

inline bool blazium_wire_read_header(const uint8_t *bytes, size_t count, BlaziumWireHeader *out) {
	if (bytes == nullptr || out == nullptr || count < sizeof(BlaziumWireHeader)) {
		return false;
	}
	std::memcpy(out, bytes, sizeof(BlaziumWireHeader));
	return true;
}
