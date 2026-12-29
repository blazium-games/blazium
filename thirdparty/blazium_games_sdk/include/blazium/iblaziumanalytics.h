#pragma once

#include "blazium_api_flat.h"

class IBlaziumAnalytics {
public:
	virtual const char *Track(const char *name, const char *fields_json = nullptr) = 0;
	virtual const char *LevelStart(const char *level, const char *fields_json = nullptr) = 0;
	virtual const char *LevelComplete(const char *level, const char *fields_json = nullptr) = 0;
	virtual const char *LevelFail(const char *level, const char *fields_json = nullptr) = 0;
	virtual const char *CurrencyEarned(const char *currency, double amount, const char *fields_json = nullptr) = 0;
	virtual const char *CurrencySpent(const char *currency, double amount, const char *fields_json = nullptr) = 0;
	virtual const char *ItemAcquired(const char *item_id, const char *fields_json = nullptr) = 0;
	virtual const char *ItemUsed(const char *item_id, const char *fields_json = nullptr) = 0;
	virtual const char *Purchase(const char *currency, int64_t amount_cents, const char *item_id, const char *fields_json = nullptr) = 0;
	virtual const char *Ad(const char *action, const char *ad_type, const char *fields_json = nullptr) = 0;
	virtual const char *Error(const char *severity, const char *message, const char *fields_json = nullptr) = 0;
	virtual const char *Screen(const char *screen_name, const char *fields_json = nullptr) = 0;
	virtual const char *SetGlobalFields(const char *fields_json) = 0;
	virtual const char *SetPlayerGroup(const char *group, const char *value) = 0;
	virtual const char *StartSession() = 0;
	virtual const char *EndSession() = 0;
	virtual const char *SetConsent(const char *choices_json) = 0;
	virtual const char *Flush() = 0;
	virtual const char *ResetInstallId() = 0;
	virtual const char *DeleteMyData() = 0;
	virtual const char *FetchRemoteConfig() = 0;
	virtual const char *RemoteConfig() = 0;
	virtual const char *SetConsentForText(const char *choices_json, int32_t text) = 0;
	virtual const char *SetScene(const char *scene_name) = 0;
	virtual ~IBlaziumAnalytics() = default;
};

#ifndef BLAZIUM_API_EXPORTS
class CBlaziumAnalyticsInline final : public IBlaziumAnalytics {
public:
	const char *Track(const char *name, const char *fields_json = nullptr) override { return BlaziumAPI_TrackEvent(name, fields_json); }
	const char *LevelStart(const char *level, const char *fields_json = nullptr) override { return BlaziumAPI_LevelStart(level, fields_json); }
	const char *LevelComplete(const char *level, const char *fields_json = nullptr) override { return BlaziumAPI_LevelComplete(level, fields_json); }
	const char *LevelFail(const char *level, const char *fields_json = nullptr) override { return BlaziumAPI_LevelFail(level, fields_json); }
	const char *CurrencyEarned(const char *currency, double amount, const char *fields_json = nullptr) override { return BlaziumAPI_CurrencyEarned(currency, amount, fields_json); }
	const char *CurrencySpent(const char *currency, double amount, const char *fields_json = nullptr) override { return BlaziumAPI_CurrencySpent(currency, amount, fields_json); }
	const char *ItemAcquired(const char *item_id, const char *fields_json = nullptr) override { return BlaziumAPI_ItemAcquired(item_id, fields_json); }
	const char *ItemUsed(const char *item_id, const char *fields_json = nullptr) override { return BlaziumAPI_ItemUsed(item_id, fields_json); }
	const char *Purchase(const char *currency, int64_t amount_cents, const char *item_id, const char *fields_json = nullptr) override { return BlaziumAPI_Purchase(currency, amount_cents, item_id, fields_json); }
	const char *Ad(const char *action, const char *ad_type, const char *fields_json = nullptr) override { return BlaziumAPI_AdEvent(action, ad_type, fields_json); }
	const char *Error(const char *severity, const char *message, const char *fields_json = nullptr) override { return BlaziumAPI_ErrorEvent(severity, message, fields_json); }
	const char *Screen(const char *screen_name, const char *fields_json = nullptr) override { return BlaziumAPI_Screen(screen_name, fields_json); }
	const char *SetGlobalFields(const char *fields_json) override { return BlaziumAPI_SetGlobalFields(fields_json); }
	const char *SetPlayerGroup(const char *group, const char *value) override { return BlaziumAPI_SetPlayerGroup(group, value); }
	const char *StartSession() override { return BlaziumAPI_StartSession(); }
	const char *EndSession() override { return BlaziumAPI_EndSession(); }
	const char *SetConsent(const char *choices_json) override { return BlaziumAPI_SetConsent(choices_json); }
	const char *Flush() override { return BlaziumAPI_FlushEvents(); }
	const char *ResetInstallId() override { return BlaziumAPI_ResetInstallId(); }
	const char *DeleteMyData() override { return BlaziumAPI_DeleteMyData(); }
	const char *FetchRemoteConfig() override { return BlaziumAPI_FetchRemoteConfig(); }
	const char *RemoteConfig() override { return BlaziumAPI_RemoteConfig(); }
	const char *SetConsentForText(const char *choices_json, int32_t text) override { return BlaziumAPI_SetConsentForText(choices_json, text); }
	const char *SetScene(const char *scene_name) override { return BlaziumAPI_SetScene(scene_name); }
};

inline IBlaziumAnalytics *BlaziumAnalytics() {
	static CBlaziumAnalyticsInline analytics;
	return &analytics;
}
#endif
