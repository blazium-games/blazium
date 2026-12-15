#pragma once

#include "blazium_api_flat.h"

class IBlaziumUser {
public:
	virtual bool BLoggedOn() = 0;
	virtual const char *GetUserUid() = 0;
	virtual const char *GetDisplayName() = 0;
	virtual const char *GetAvatarUrl() = 0;
	virtual const char *GetUsername() = 0;
	virtual const char *GetGameUid() = 0;
	virtual const char *RequestToken(const char *audience) = 0;
	virtual void ForgetTokens() = 0;
	virtual const char *SignInWithSteamTicket(const char *ticket) = 0;
	virtual const char *GetSteamId() = 0;
	virtual const char *GetSteamExpires() = 0;
	virtual const char *ReportBug(const char *message, const char *client_version, const char *os_name, const char *arch, const char *log_text) = 0;
	virtual const char *Ownership(const char *edition, const char *listing_uid) = 0;
	virtual const char *UnlockAchievement(const char *slug) = 0;
	virtual const char *SetStat(const char *slug, int64_t value) = 0;
	virtual const char *RecordEvent(const char *name) = 0;
	virtual const char *RecordStandardEvents(const char *build_id, const char *device_uid) = 0;
	virtual const char *Progress() = 0;
	virtual const char *SetPresence(const char *status) = 0;
	virtual const char *PatchNotices() = 0;
	virtual const char *AckPatchNotices(const char *uids_json) = 0;
	virtual const char *TransferItem(const char *item_ids_json, int64_t itemdef_id, int64_t count, const char *direction, const char *request_id) = 0;
	virtual const char *SocketItem(const char *parent_id, const char *child_id, int64_t index, const char *request_id) = 0;
	virtual const char *UnsocketItem(const char *child_id, const char *request_id) = 0;
	virtual const char *SetItemStats(const char *item_id, const char *stats_json, const char *request_id) = 0;
	virtual const char *UseItem(const char *item_id, const char *request_id) = 0;
	virtual ~IBlaziumUser() = default;
};

#ifndef BLAZIUM_API_EXPORTS
class CBlaziumUserInline final : public IBlaziumUser {
public:
	bool BLoggedOn() override { return BlaziumAPI_IBlaziumUser_BLoggedOn() != 0; }
	const char *GetUserUid() override { return BlaziumAPI_IBlaziumUser_GetUserUid(); }
	const char *GetDisplayName() override { return BlaziumAPI_IBlaziumUser_GetDisplayName(); }
	const char *GetAvatarUrl() override { return BlaziumAPI_IBlaziumUser_GetAvatarUrl(); }
	const char *GetUsername() override { return BlaziumAPI_IBlaziumUser_GetUsername(); }
	const char *GetGameUid() override { return BlaziumAPI_IBlaziumUser_GetGameUid(); }
	const char *RequestToken(const char *audience) override { return BlaziumAPI_RequestToken(audience); }
	void ForgetTokens() override { BlaziumAPI_ForgetTokens(); }
	const char *SignInWithSteamTicket(const char *ticket) override { return BlaziumAPI_SignInWithSteamTicket(ticket); }
	const char *GetSteamId() override { return BlaziumAPI_GetSteamId(); }
	const char *GetSteamExpires() override { return BlaziumAPI_GetSteamExpires(); }
	const char *ReportBug(const char *message, const char *client_version, const char *os_name, const char *arch, const char *log_text) override {
		return BlaziumAPI_ReportInGameBug(message, client_version, os_name, arch, log_text, "", "");
	}
	// Sign-in without a launcher (game.blaze mode "standalone"). See blazium_api_flat.h.
	const char *StartLogin() { return BlaziumAPI_StartLogin(); }
	const char *LoginState() { return BlaziumAPI_LoginState(); }
	const char *CancelLogin() { return BlaziumAPI_CancelLogin(); }
	const char *Logout() { return BlaziumAPI_Logout(); }
	const char *ExportSession() { return BlaziumAPI_ExportSession(); }
	const char *RestoreSession(const char *token) { return BlaziumAPI_RestoreSession(token); }
	const char *BugNotices() { return BlaziumAPI_BugNotices(); }
	const char *AckBugNotices(const char *uids_json) { return BlaziumAPI_AckBugNotices(uids_json); }
	const char *Ownership(const char *edition, const char *listing_uid) override { return BlaziumAPI_Ownership(edition, listing_uid); }
	const char *UnlockAchievement(const char *slug) override { return BlaziumAPI_UnlockAchievement(slug); }
	const char *SetStat(const char *slug, int64_t value) override { return BlaziumAPI_SetStat(slug, value); }
	const char *RecordEvent(const char *name) override { return BlaziumAPI_RecordEvent(name); }
	const char *RecordStandardEvents(const char *build_id, const char *device_uid) override { return BlaziumAPI_RecordStandardEvents(build_id, device_uid); }
	const char *Progress() override { return BlaziumAPI_Progress(); }
	const char *SetPresence(const char *status) override { return BlaziumAPI_SetPresence(status); }
	const char *PatchNotices() override { return BlaziumAPI_PatchNotices(); }
	const char *AckPatchNotices(const char *uids_json) override { return BlaziumAPI_AckPatchNotices(uids_json); }
	const char *TransferItem(const char *item_ids_json, int64_t itemdef_id, int64_t count, const char *direction, const char *request_id) override {
		return BlaziumAPI_TransferItem(item_ids_json, itemdef_id, count, direction, request_id);
	}
	const char *SocketItem(const char *parent_id, const char *child_id, int64_t index, const char *request_id) override {
		return BlaziumAPI_SocketItem(parent_id, child_id, index, request_id);
	}
	const char *UnsocketItem(const char *child_id, const char *request_id) override { return BlaziumAPI_UnsocketItem(child_id, request_id); }
	const char *SetItemStats(const char *item_id, const char *stats_json, const char *request_id) override {
		return BlaziumAPI_SetItemStats(item_id, stats_json, request_id);
	}
	const char *UseItem(const char *item_id, const char *request_id) override { return BlaziumAPI_UseItem(item_id, request_id); }
};

inline IBlaziumUser *BlaziumUser() {
	static CBlaziumUserInline user;
	return &user;
}
#endif
