#pragma once

#include "blazium_api_flat.h"

class IBlaziumGameServer {
public:
	virtual bool LogOn() = 0;
	virtual void LogOff() = 0;
	virtual bool BLoggedOn() = 0;
	virtual const char *GetServerId() = 0;
	virtual const char *UnlockAchievement(const char *server_key, const char *user_uid, const char *slug) = 0;
	virtual const char *SetStat(const char *server_key, const char *user_uid, const char *slug, int64_t value) = 0;
	virtual const char *RecordEvent(const char *server_key, const char *user_uid, const char *name) = 0;
	virtual const char *Progress(const char *server_key, const char *user_uid) = 0;
	virtual ~IBlaziumGameServer() = default;
};

#ifndef BLAZIUM_API_EXPORTS
class CBlaziumGameServerInline final : public IBlaziumGameServer {
public:
	bool LogOn() override { return BlaziumGameServer_LogOn() != 0; }
	void LogOff() override { BlaziumGameServer_LogOff(); }
	bool BLoggedOn() override { return BlaziumGameServer_BLoggedOn() != 0; }
	const char *GetServerId() override { return BlaziumGameServer_GetServerId(); }
	const char *UnlockAchievement(const char *server_key, const char *user_uid, const char *slug) override {
		return BlaziumGameServer_UnlockAchievement(server_key, user_uid, slug);
	}
	const char *SetStat(const char *server_key, const char *user_uid, const char *slug, int64_t value) override {
		return BlaziumGameServer_SetStat(server_key, user_uid, slug, value);
	}
	const char *RecordEvent(const char *server_key, const char *user_uid, const char *name) override {
		return BlaziumGameServer_RecordEvent(server_key, user_uid, name);
	}
	const char *Progress(const char *server_key, const char *user_uid) override {
		return BlaziumAPI_ServerProgressRead(server_key, user_uid);
	}
};

inline IBlaziumGameServer *BlaziumGameServer() {
	static CBlaziumGameServerInline server;
	return &server;
}
#endif
