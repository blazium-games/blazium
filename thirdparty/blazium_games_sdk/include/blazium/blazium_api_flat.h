// blazium_api_flat.h — C exports implemented by blazium_api64.dll / libblazium_api.so.
#pragma once

#include "blazium_api_common.h"

S_API EBlaziumAPIInitResult S_CALLTYPE BlaziumAPI_InitFlat(BlaziumErrMsg *p_out_err_msg);
S_API void S_CALLTYPE BlaziumAPI_Shutdown();
S_API void S_CALLTYPE BlaziumAPI_RunCallbacks();
// 1 when the host is reached again, 0 when a call drops the pipe. Pointers from the flat API stay valid across the last eight calls on the same thread.
S_API void S_CALLTYPE BlaziumAPI_SetConnectionCallback(void (*fn)(int connected));
// 0 when the signed-in user is gone, 1 when a different user is signed in after a host restart.
S_API void S_CALLTYPE BlaziumAPI_SetUserChangedCallback(void (*fn)(int logged_on));

S_API int S_CALLTYPE BlaziumAPI_IBlaziumUser_BLoggedOn();
S_API const char *S_CALLTYPE BlaziumAPI_IBlaziumUser_GetUserUid();
S_API const char *S_CALLTYPE BlaziumAPI_IBlaziumUser_GetDisplayName();
S_API const char *S_CALLTYPE BlaziumAPI_IBlaziumUser_GetAvatarUrl();
S_API const char *S_CALLTYPE BlaziumAPI_IBlaziumUser_GetUsername();
S_API const char *S_CALLTYPE BlaziumAPI_IBlaziumUser_GetGameUid();

S_API EBlaziumAPIInitResult S_CALLTYPE BlaziumGameServer_InitFlat(uint16_t game_port, const char *version, BlaziumErrMsg *p_out_err_msg);
S_API void S_CALLTYPE BlaziumGameServer_Shutdown();
S_API void S_CALLTYPE BlaziumGameServer_RunCallbacks();
S_API int S_CALLTYPE BlaziumGameServer_LogOn();
S_API void S_CALLTYPE BlaziumGameServer_LogOff();
S_API int S_CALLTYPE BlaziumGameServer_BLoggedOn();
S_API const char *S_CALLTYPE BlaziumGameServer_GetServerId();

S_API const char *S_CALLTYPE BlaziumAPI_CreateLobby(const char *lobby_type);
S_API const char *S_CALLTYPE BlaziumAPI_JoinLobby(const char *lobby_id);
S_API const char *S_CALLTYPE BlaziumAPI_LobbyStatus(const char *lobby_id);
S_API const char *S_CALLTYPE BlaziumAPI_FetchIce(const char *session_id);
S_API const char *S_CALLTYPE BlaziumAPI_LobbySeat();
S_API const char *S_CALLTYPE BlaziumAPI_LeaveLobby();
// Asks the host for a short-lived token for this game. audience is "sapi" (Scripted API), "lobby",
// "events" (analytics and settings) or "server" (your dedicated server checks it).
// A launcher older than 0.2.71 refuses "server" with bad_audience. Standalone mode does not need the launcher.
// Returns {"ok":true,"token":"...","audience":"sapi","game_uid":"...","expires_at":"<RFC3339>","expires_in":<seconds>}
// or {"ok":false,"code":"...","error":"..."}. The SDK never mints a token; the host asks blazium.games. A token is
// reused until a minute before it expires; only a "server" token is new each time, because it works once. Send it as "Authorization: Bearer <token>" and treat it as a secret.
// Codes: bad_audience, not_logged_on, no_host, host_too_old, server_mode, user_changed, or the host's own refusal.
S_API const char *S_CALLTYPE BlaziumAPI_RequestToken(const char *audience);
// Drops every cached token, so the next BlaziumAPI_RequestToken asks again (use it after a 401).
S_API void S_CALLTYPE BlaziumAPI_ForgetTokens();
// ---- Sign-in without a launcher -----------------------------------------------------------------
// For a game whose game.blaze says "mode": "standalone": a phone, a console, a web or desktop game
// with the SDK but no Blazium launcher on the machine. BlaziumAPI_InitFlat succeeds with nobody signed
// in; sign the player in, then BlaziumAPI_RunCallbacks keeps the session fresh.
//
//   BlaziumAPI_StartLogin()  -> {"ok":true,"state":"starting"}  (again while waiting: same answer)
//   BlaziumAPI_LoginState()  -> poll once a frame or twice a second:
//       {"ok":true,"state":"waiting","logged_on":false,"login_url":"...","user_code":"ABCD-EFGH",
//        "verification_url":"https://blazium.games/connect","expires_in":1800}
//     Show login_url as a link or a QR code. On a console or TV show user_code and verification_url.
//     state is idle, starting, waiting, pending (signed in; the account has a step left on the website,
//     named by "gate"), complete (logged_on is true), failed ("error" says why) or cancelled.
//   BlaziumAPI_CancelLogin() ends a sign-in in progress.
//   BlaziumAPI_Logout()      ends the session and forgets the saved copy.
// A launcher-run game gets {"ok":false,"code":"host_too_old"} or the launcher's own answer, so call
// these only when the game runs standalone.
S_API const char *S_CALLTYPE BlaziumAPI_StartLogin();
S_API const char *S_CALLTYPE BlaziumAPI_LoginState();
S_API const char *S_CALLTYPE BlaziumAPI_CancelLogin();
S_API const char *S_CALLTYPE BlaziumAPI_Logout();
// The session token, for a platform secure store. Treat it as a password. Empty when nobody is signed in.
S_API const char *S_CALLTYPE BlaziumAPI_ExportSession();
// Puts back a session from BlaziumAPI_ExportSession once the Blazium service accepts it (this call waits
// for that answer). {"ok":true} or {"ok":false,"code":"unusable"}, also when the service cannot be reached.
S_API const char *S_CALLTYPE BlaziumAPI_RestoreSession(const char *token);
// A dedicated server or game backend asks who a player is, from the "server" token the player's game
// sent it (BlaziumAPI_RequestToken("server")). Needs the game's server key and no host. A token works once.
// Returns {"ok":true,"user_uid":"...","game_uid":"..."} or {"ok":false,"code":"...","error":"..."}.
S_API const char *S_CALLTYPE BlaziumGameServer_VerifyPlayer(const char *server_key, const char *token);
S_API const char *S_CALLTYPE BlaziumAPI_SignInWithSteamTicket(const char *ticket);
S_API const char *S_CALLTYPE BlaziumAPI_GetSteamId();
S_API const char *S_CALLTYPE BlaziumAPI_GetSteamExpires();
S_API const char *S_CALLTYPE BlaziumAPI_ReportBug(const char *message, const char *client_version, const char *os_name, const char *arch, const char *log_text);
S_API const char *S_CALLTYPE BlaziumAPI_ReportInGameBug(const char *message, const char *client_version, const char *os_name, const char *arch, const char *log_text, const char *build_id, const char *screenshot_path);
// Standalone games only. Keeps a report that BlaziumAPI_ReportInGameBug could not send
// ("service_unavailable"), so the player does not have to write it again. Up to five reports wait for up to
// seven days, with a picture of up to 2 MiB, and BlaziumAPI_RunCallbacks sends them: at the next start, after
// a sign-in and after a report that arrived. A report goes only with the account that wrote it.
// {"ok":true,"saved":true,"waiting":1,"screenshot_saved":true} or {"ok":false,"code":"too_many_saved",...}.
S_API const char *S_CALLTYPE BlaziumAPI_SaveBugReport(const char *message, const char *client_version, const char *os_name, const char *arch, const char *log_text, const char *build_id, const char *screenshot_path);
// {"ok":true,"waiting":1}
S_API const char *S_CALLTYPE BlaziumAPI_SavedBugReports();
S_API const char *S_CALLTYPE BlaziumAPI_ClearSavedBugReports();
S_API const char *S_CALLTYPE BlaziumAPI_BugNotices();
S_API const char *S_CALLTYPE BlaziumAPI_AckBugNotices(const char *uids_json);
// Edition and DLC ownership come from blazium_ownership_verify's statement fields
// after it accepts user, game, expiry, and sig under the game server key.
S_API const char *S_CALLTYPE BlaziumAPI_Ownership(const char *edition, const char *listing_uid);
S_API const char *S_CALLTYPE BlaziumAPI_UnlockAchievement(const char *slug);
S_API const char *S_CALLTYPE BlaziumAPI_SetStat(const char *slug, int64_t value);
S_API const char *S_CALLTYPE BlaziumAPI_RecordEvent(const char *name);
S_API const char *S_CALLTYPE BlaziumAPI_RecordStandardEvents(const char *build_id, const char *device_uid);
S_API const char *S_CALLTYPE BlaziumAPI_Progress();
S_API const char *S_CALLTYPE BlaziumAPI_SetPresence(const char *status);
S_API const char *S_CALLTYPE BlaziumAPI_PatchNotices();
S_API const char *S_CALLTYPE BlaziumAPI_AckPatchNotices(const char *uids_json);
S_API const char *S_CALLTYPE BlaziumAPI_TransferItem(const char *item_ids_json, int64_t itemdef_id, int64_t count, const char *direction, const char *request_id);
S_API const char *S_CALLTYPE BlaziumAPI_SocketItem(const char *parent_id, const char *child_id, int64_t index, const char *request_id);
S_API const char *S_CALLTYPE BlaziumAPI_UnsocketItem(const char *child_id, const char *request_id);
S_API const char *S_CALLTYPE BlaziumAPI_SetItemStats(const char *item_id, const char *stats_json, const char *request_id);
S_API const char *S_CALLTYPE BlaziumAPI_UseItem(const char *item_id, const char *request_id);
S_API const char *S_CALLTYPE BlaziumGameServer_UnlockAchievement(const char *server_key, const char *user_uid, const char *slug);
S_API const char *S_CALLTYPE BlaziumGameServer_SetStat(const char *server_key, const char *user_uid, const char *slug, int64_t value);
S_API const char *S_CALLTYPE BlaziumGameServer_RecordEvent(const char *server_key, const char *user_uid, const char *name);
S_API const char *S_CALLTYPE BlaziumAPI_ServerProgressRead(const char *server_key, const char *user_uid);

// ---- Analytics: typed events, persistent queue, sessions, and consent ----------------------------
// Appended at the end of the flat export table to preserve binary compatibility with earlier SDKs.
// Works both with and without the Blazium launcher. fields_json and choices_json accept a JSON
// object (or NULL/empty for none). Each call returns JSON valid across the last eight calls on the
// calling thread.
S_API const char *S_CALLTYPE BlaziumAPI_TrackEvent(const char *name, const char *fields_json);
S_API const char *S_CALLTYPE BlaziumAPI_LevelStart(const char *level, const char *fields_json);
S_API const char *S_CALLTYPE BlaziumAPI_LevelComplete(const char *level, const char *fields_json);
S_API const char *S_CALLTYPE BlaziumAPI_LevelFail(const char *level, const char *fields_json);
S_API const char *S_CALLTYPE BlaziumAPI_CurrencyEarned(const char *currency, double amount, const char *fields_json);
S_API const char *S_CALLTYPE BlaziumAPI_CurrencySpent(const char *currency, double amount, const char *fields_json);
S_API const char *S_CALLTYPE BlaziumAPI_ItemAcquired(const char *item_id, const char *fields_json);
S_API const char *S_CALLTYPE BlaziumAPI_ItemUsed(const char *item_id, const char *fields_json);
S_API const char *S_CALLTYPE BlaziumAPI_Purchase(const char *currency, int64_t amount_cents, const char *item_id, const char *fields_json);
S_API const char *S_CALLTYPE BlaziumAPI_AdEvent(const char *action, const char *ad_type, const char *fields_json);
S_API const char *S_CALLTYPE BlaziumAPI_ErrorEvent(const char *severity, const char *message, const char *fields_json);
S_API const char *S_CALLTYPE BlaziumAPI_Screen(const char *screen_name, const char *fields_json);
S_API const char *S_CALLTYPE BlaziumAPI_SetGlobalFields(const char *fields_json);
S_API const char *S_CALLTYPE BlaziumAPI_SetPlayerGroup(const char *group, const char *value);
S_API const char *S_CALLTYPE BlaziumAPI_StartSession();
S_API const char *S_CALLTYPE BlaziumAPI_EndSession();
S_API const char *S_CALLTYPE BlaziumAPI_SetConsent(const char *choices_json);
S_API const char *S_CALLTYPE BlaziumAPI_FlushEvents();
S_API const char *S_CALLTYPE BlaziumAPI_ResetInstallId();
S_API const char *S_CALLTYPE BlaziumAPI_DeleteMyData();

// ---- Remote config and A/B tests -----------------------------------------------------------------
// FetchRemoteConfig asks for the settings in the background and returns at once. After the first
// call the SDK asks again every five minutes. RemoteConfig returns what is known now:
//   {"ok":true,"source":"none|stored|server","revision":1,"fetching":false,"error":"","version":"3",
//    "channel":"stable","updated_at":1798070400,"experiments":{"test":"version"},"values":{...}}
// "revision" goes up when something changed. The last answer is kept for a start without network.
// It works without analytics consent, but then the player is in no A/B test. With consent, each
// event names the test and the version by itself.
// A developer can give a group of players other settings. When the game has such settings, the SDK asks
// with a short-lived "events" token of the signed-in player, but only after consent to usage events.
// These values are never saved. They end when the player signs out or says no.
S_API const char *S_CALLTYPE BlaziumAPI_FetchRemoteConfig();
S_API const char *S_CALLTYPE BlaziumAPI_RemoteConfig();

// ---- Play sessions and the picture of a bug report --------------------------------------------------
// Appended at the end. An older library does not have these three functions.
// SetConsentForText is SetConsent for a window that shows words approved by Blazium. text is the number of
// those words, and choices_json must name "usage". Only a yes to text 2 or a later one lets the service keep
// a record of each play session. SetConsent never does that, because nobody knows which words the player read.
// A new yes ends the running session and starts another one. When no session runs, call StartSession.
S_API const char *S_CALLTYPE BlaziumAPI_SetConsentForText(const char *choices_json, int32_t text);
// The scene or level the player is in, up to 255 bytes. NULL or "" clears it. An agreed play session tells it
// to the service once a minute. Call it after Init and whenever the scene changes. It sends no event.
S_API const char *S_CALLTYPE BlaziumAPI_SetScene(const char *scene_name);
// The folder where this game keeps the player's files, as an absolute path. A launcher takes the picture of
// ReportInGameBug only from this folder or from the temporary folder. A standalone game does not need it.
S_API const char *S_CALLTYPE BlaziumAPI_SetUserDir(const char *path);

// ---- Reports that wait, in a session where nothing may be sent --------------------------------------
// Appended at the end. An older library does not have this function and sends the reports that wait.
// 1 holds the reports that BlaziumAPI_SaveBugReport kept, for example while a school class plays. 0 sends them
// again, each with its old id. Call it before Init, so that the start sends nothing. It stays as it is until
// the next call, also after Shutdown. A request that has begun still ends. A held report keeps its seven days.
// It does not hold a new report: BlaziumAPI_ReportInGameBug sends that one. Always {"ok":true}.
S_API const char *S_CALLTYPE BlaziumAPI_HoldSavedBugReports(int32_t hold);
