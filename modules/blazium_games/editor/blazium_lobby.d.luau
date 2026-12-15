-- Type definitions for Blazium scripted lobby packs (games_slobby).
--
-- Read from blazium-games/games_slobby, branch master, commit c161dbbf9f339110c602d41c3eb74cd9b7116113
-- (src/scripting/ScriptApi.cpp, DataApi.cpp, SapiApi.cpp, HttpApi.cpp and src/loop/GameThread.cpp, LobbyPack.cpp).
--
-- Editors: point luau-lsp at this file with
--   "luau-lsp.types.definitionFiles": ["types/blazium_lobby.d.luau"]
-- The luau-analyze CLI cannot read `declare` syntax, so CI does not parse this file with it. scripts/validate.py checks its
-- structure instead. The CLI sees the same globals through .luaurc.
--
-- A callback is a GLOBAL function in one of the pack's .lua/.luau files. The engine calls it by name. The callback signatures
-- are exported as types at the end of this file so a script can annotate them.
--
-- Not in this file on purpose:
--   * begin_turn, on_turn_timeout and _can_peer_ready are NOT engine hooks. Turn changes happen through Lobby methods.
--   * on_connecting, on_authorized and on_connected belong to the server's own global scripts, not to a lobby pack.
--   * the `lobby` module of scripts/global/lobby.lua is not registered in a pack (its fields are TODO stubs there).

-- Raised (as the error value) by data.*, board, config, secrets, sapi and system.http_request when a call is refused.
-- Use pcall to catch it.
export type CallError = { ok: boolean, code: string, message: string, scope: string? }

-- The player the engine passes to a callback. It is a handle: the engine builds a fresh one for every callback, so the
-- per-handle data bag lives only until that callback returns. Use Lobby:set_data, data.* or boards for anything durable.
declare class User
	function get_id(self): string
	function set_data(self, key: string, value: any?): (boolean, string?)
	function get_data(self, key: string): any
end

-- The lobby handle. Methods that name a player by id take the string from User:get_id() or Lobby:get_members().
-- unlock_achievement, set_stat, record_event and set_presence take the User handle of the running callback instead.
declare class Lobby
	-- At most 32 events and 64 KiB queued per callback, at most 8 KiB per payload. Returns false when refused.
	function broadcast(self, event: string, payload: any?): (boolean, string?)
	function set_state(self, state: string): boolean -- "in_lobby" or "in_game"
	function get_members(self): { string }
	function kick(self, peer_id: string, reason: string?): boolean
	function ban(self, peer_id: string, reason: string?, duration_sec: number?): boolean
	function is_banned(self, peer_id: string): boolean
	function set_turn_order(self, peer_ids: { string }): boolean
	function rotate_turn_to(self, peer_id: string): boolean
	function skip_turn(self, peer_id: string?): boolean
	function end_turn(self): boolean
	-- In-lobby public data (also shown in lobby listings). At most 32 keys, 2 KiB per value, 8 KiB in total, keys up to 128
	-- characters. This is NOT the persistent `data` store.
	function get_data(self, key: string): any
	function set_data(self, key: string, value: any?): (boolean, string?)
	function set_max_players(self, count: number): boolean
	-- Calls the global function named `function_name` after the delay with { lobby_id = ... }. At most 32 timers per lobby.
	function start_timer(self, function_name: string, delay_seconds: number): boolean
	function unlock_achievement(self, user: User, slug: string): boolean
	function set_stat(self, user: User, slug: string, value: number): boolean
	function record_event(self, user: User, name: string, fields: { [string]: any }?): boolean
	function analytics(self, event: string, build: string?): ({ [string]: any }?, string?)
	function set_presence(self, user: User, status: string): boolean
end

-- Only the server's global hooks get a Connection. A lobby pack never does.
declare class Connection
	function get_id(self): number
	function get_ip(self): string
	function set_data(self, key: string, value: any?): boolean
	function get_data(self, key: string): any
	function send(self, event: string, payload: any?): boolean
end

export type HttpRequest = {
	url: string,
	method: string?, -- GET, POST, PUT, PATCH or DELETE
	headers: { [string]: string }?,
	body: (string | { [string]: any })?, -- a table is sent as JSON
	timeout_ms: number?,
}

-- error is one of: dns_failed, blocked_address, timeout, too_large, redirect, tls_failed, unavailable, bad_url.
export type HttpResult = {
	ok: boolean, -- true only for a 2xx answer with no error
	status: number,
	body: string,
	headers: { [string]: string },
	json: any?, -- present when the answer is JSON
	error: string?,
	message: string?,
}

declare system: {
	get_time_since_epoch: () -> number, -- milliseconds
	encode_json: (value: any) -> string?,
	decode_json: (text: string) -> any,
	-- Returns nil inside a lobby callback. Not useful in a pack.
	read_file_as_string: (name: string) -> string?,
	-- Asynchronous. Needs "http" in uses and the host in http.allow. A refused call raises a CallError with code
	-- http_disabled, not_declared, bad_value, over_plan_limit, rate_limited, feature_disabled, busy or not_available.
	http_request: (request: string | HttpRequest, callback: (HttpResult) -> ()) -> (),
}

export type SetOptions = { ttl: number? } -- seconds, 0 to 400 days
export type ListOptions = { prefix: string?, after: string?, limit: number? } -- limit 1 to 100
export type ListRow = { key: string, value: any }

-- Call every method with a colon: data.lobby:get("key"). Keys: 1 to 128 of A-Z a-z 0-9 _ . : -
-- Writes of one callback apply together when it returns and are dropped if it raises.
export type DataScope = {
	get: (self: DataScope, key: string) -> any,
	get_versioned: (self: DataScope, key: string) -> (any, number),
	get_many: (self: DataScope, keys: { string }) -> { [string]: any }, -- at most 100 keys
	set: (self: DataScope, key: string, value: any, options: SetOptions?) -> (), -- a nil value deletes
	delete: (self: DataScope, key: string) -> (),
	incr: (self: DataScope, key: string, delta: number?) -> number,
	cas: (self: DataScope, key: string, version: number, value: any, options: SetOptions?) -> boolean,
	list: (self: DataScope, options: ListOptions?) -> ({ ListRow }, string?),
}

-- data.user:get(key) acts for the calling player; data.user(id):get(key) names a player who is in the lobby.
-- data.channel(name) only accepts the lobby's own channel.
export type CallableScope = DataScope & ((id: string?) -> DataScope)

declare data: {
	global: DataScope,
	game: DataScope, -- the same store as global
	channel: CallableScope,
	user: CallableScope,
	lobby: DataScope,
}

export type BoardEntry = { rank: number, user: string, score: number }

export type Board = {
	submit: (self: Board, score: number, options: { user: string?, mode: string? }?) -> (), -- mode: best, lowest, latest or sum
	top: (self: Board, n: number?, options: { offset: number?, ascending: boolean? }?) -> { BoardEntry },
	rank: (self: Board, user: string?, options: { ascending: boolean? }?) -> (number?, number?), -- rank, score
	around: (self: Board, user: string?, n: number?) -> { BoardEntry },
	count: (self: Board) -> number,
	reset: (self: Board) -> (),
}

-- The name must be listed in "boards" in blazium.json.
declare function board(name: string, options: { channel: string? }?): Board

-- Both need "config" / "secrets" in uses.
declare config: { get: (name: string, default: any?) -> any }
declare secrets: { get: (name: string) -> string? }

export type SapiCallOptions = {
	action: string?, -- "claim" or "custom/craft"
	body: any?,
	user: string?, -- a player in the lobby; defaults to the calling player
	idempotency_key: string?,
}

-- ok is true for a 2xx status. body is the parsed JSON answer. found, value and version are copied up from body when present
-- (sapi.read). code is set from body.error.code when the call failed.
export type SapiResult = {
	ok: boolean,
	status: number,
	error: string?,
	body: any?,
	found: boolean?,
	value: any?,
	version: number?,
	code: string?,
}

-- Needs "sapi" in uses. Both are asynchronous: the callback runs later with a 20 ms budget and without a calling player.
declare sapi: {
	call: (logic: string, options: SapiCallOptions?, callback: (SapiResult) -> ()) -> (),
	-- sapi.read(scope, key, callback) or sapi.read(scope, key, user_id, callback)
	read: (scope: string, key: string, user_or_callback: any, callback: ((SapiResult) -> ())?) -> (),
}

-- Registers a handler that the Scripted API reaches with lobby.call(lobby_id, name, body).
-- Names: a-z 0-9 _ - up to 64 characters, at most 64 names per pack. The handler gets the body table and returns JSON.
declare function _lobby_rpc_register(name: string, handler: (body: any) -> any): ()

-- Engine helper that the engine's own lobby.get() uses. Inside any callback (including timers) it returns the running
-- lobby, or nil outside one.
declare function _lobby_get_current(): Lobby?

-- Callback signatures. Return false or { error = "...", code = "..." } to refuse where a callback can refuse.
export type ErrorReply = { error: string, code: string? }
export type ActionArgs = { action_id: string, params: { [string]: any } }
export type TimerArgs = { lobby_id: string }

-- Budgets are wall-clock limits per call (and 1,000,000 instructions): 1000 ms unless noted.
-- Nested tables in ActionArgs.params arrive as JSON strings (decode them with system.decode_json), and nested values in
-- the chat meta arrive as nil.
-- A script error: in _on_lobby_created / _can_peer_join it refuses; in _can_peer_chat it ALLOWS the message;
-- in _can_peer_action it falls back to the engine's own short list of registered action ids; in on_action it answers SCRIPT_ERROR.
export type OnLobbyCreated = (peer: User, lobby: Lobby) -> (boolean | ErrorReply | nil) -- false or { error } refuses; nil allows
export type CanPeerJoin = (peer: User, lobby: Lobby) -> (boolean | ErrorReply | nil) -- false or { error } refuses; nil allows
export type OnPeerJoined = (peer: User, lobby: Lobby) -> () -- result ignored
export type OnPeerLeave = (peer: User, lobby: Lobby) -> () -- result ignored; the player is already out of the member list
export type OnHostChanged = (peer: User, lobby: Lobby) -> () -- peer is the NEW host; result ignored
export type CanPeerChat = (peer: User, lobby: Lobby, msg: string, meta: { [string]: any }) -> boolean -- only true allows
export type CanPeerAction = (peer: User, lobby: Lobby, action_id: string) -> (boolean | ErrorReply) -- nil or false refuses. Return only true, false or an ErrorReply: any other value type counts as approval.
export type OnAction = (peer: User, lobby: Lobby, args: ActionArgs) -> any -- { error, code? } becomes a protocol error
export type OnLobbyTick = (lobby: Lobby, dt_ms: number) -> () -- budget 20 ms
export type OnBackendResult = (body: string) -> () -- budget 20 ms
export type TimerCallback = (args: TimerArgs) -> ()
