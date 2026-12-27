/**************************************************************************/
/*  portal_scripts.inc                                                    */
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

/* Embedded portal and host scripts. Generated from misc/dist. */
static const int portal_script_count = 24;
static const char *portal_script_names[] = {
	"blazium-betacade.js",
	"blazium-crazygames.js",
	"blazium-discord.js",
	"blazium-gamedistribution.js",
	"blazium-meta.js",
	"blazium-newgrounds.js",
	"blazium-playgama.js",
	"blazium-poki.js",
	"blazium-portals.js",
	"blazium-reddit.js",
	"blazium-telegram.js",
	"blazium-youtube.js",
	"discord-embed.js",
	"youtube-playables.js",
	"blazium_adapter.js",
	"blazium_audio.js",
	"blazium_fetch.js",
	"blazium_host.js",
	"blazium_keyboard.js",
	"blazium_loader.js",
	"blazium_network.js",
	"blazium_runtime.js",
	"blazium_storage.js",
	"tiktok_entry.js",
};
static const char *portal_script_bodies[] = {
	R"BLZ_EMBED_9f3a((function (root) {
	const P = root.BlaziumPortals;
	const state = {
		json: null,
		dirty: false,
		snapshot: false,
		replay: false,
	};

	function host() {
		try {
			const page = root.wt;
			return page && typeof page === 'object' ? page : null;
		} catch (err) {
			return null;
		}
	}

	function quiet(result) {
		if (result && typeof result.catch === 'function') {
			result.catch(function () {});
		}
	}

	function ensureSnapshot(page) {
		if (state.snapshot || typeof page.onSnapshot !== 'function') {
			return;
		}
		state.snapshot = true;
		page.onSnapshot(function () {
			if (!state.dirty) {
				return undefined;
			}
			state.dirty = false;
			try {
				return JSON.parse(state.json);
			} catch (err) {
				return undefined;
			}
		});
	}

	function ensureReplay(page) {
		if (state.replay || typeof page.onReplay !== 'function') {
			return;
		}
		state.replay = true;
		page.onReplay({
			enter: function () {
				P.emitSlot('replay_entered', '');
			},
			state: function (next) {
				P.emitSlot('replay_state', JSON.stringify(next === undefined ? null : next));
			},
			exit: function () {
				P.emitSlot('replay_exited', '');
			},
		});
	}

	if (typeof root.addEventListener === 'function') {
		root.addEventListener('wt:pause', function () {
			P.emitPaused();
		});
		root.addEventListener('wt:resume', function () {
			P.emitResumed();
		});
	}

	P.handlers.betacade = {
		available: function () {
			const page = host();
			return page && typeof page.track === 'function' ? 'true' : 'false';
		},
		replaying: function (args) {
			const page = host();
			if (page && args && args.replay) {
				ensureReplay(page);
			}
			try {
				return page && page.replaying ? 'true' : 'false';
			} catch (err) {
				return 'false';
			}
		},
		setState: function (args) {
			state.json = typeof args.json === 'string' ? args.json : JSON.stringify(args.json);
			state.dirty = true;
			const page = host();
			if (!page) {
				return '';
			}
			ensureSnapshot(page);
			if (args.replay) {
				ensureReplay(page);
			}
			return '';
		},
		track: function (args) {
			const page = host();
			if (!page || typeof page.track !== 'function') {
				return '';
			}
			page.track(args.name, args.fields || {});
			return '';
		},
		submitScore: function (args) {
			const page = host();
			if (!page || typeof page.submitScore !== 'function') {
				return '';
			}
			quiet(page.submitScore(args.score));
			return '';
		},
		achieve: function (args) {
			const page = host();
			if (!page || typeof page.achieve !== 'function') {
				return '';
			}
			quiet(page.achieve(args.key));
			return '';
		},
		storageSet: function (args) {
			try {
				root.localStorage.setItem(String(args.key), String(args.value));
				return 'true';
			} catch (err) {
				return 'false';
			}
		},
		storageGet: function (args) {
			try {
				const value = root.localStorage.getItem(String(args.key));
				if (value === null) {
					return { found: false };
				}
				return { found: true, value: value };
			} catch (err) {
				return { found: false };
			}
		},
		storageRemove: function (args) {
			try {
				root.localStorage.removeItem(String(args.key));
			} catch (err) {
				// Leave the game running.
			}
			return '';
		},
	};
	P._ready = true;
})(globalThis);
)BLZ_EMBED_9f3a",
	R"BLZ_EMBED_9f3a((function (root) {
	const P = root.BlaziumPortals;
	const state = { environment: '' };
	function sdk() {
		return root.CrazyGames && root.CrazyGames.SDK ? root.CrazyGames.SDK : null;
	}
	function requestAd(kind) {
		const current = sdk();
		if (!current || !current.ad || !current.ad.requestAd) {
			return '';
		}
		current.ad.requestAd(kind, {
			adFinished: function () {
				P.emitResult(kind, 'finished');
				P.emitResumed();
			},
			adError: function (err) {
				P.emitResult(kind, err && err.message ? err.message : 'error');
				P.emitResumed();
			},
			adStarted: function () {
				P.emitPaused();
			},
		});
		return '';
	}
	P.handlers.crazygames = {
		gameplayStart: function () {
			const current = sdk();
			if (current && current.game && current.game.gameplayStart) {
				current.game.gameplayStart();
			}
			return '';
		},
		gameplayStop: function () {
			const current = sdk();
			if (current && current.game && current.game.gameplayStop) {
				current.game.gameplayStop();
			}
			return '';
		},
		requestMidgameAd: function () {
			return requestAd('midgame');
		},
		requestRewardedAd: function () {
			return requestAd('rewarded');
		},
		getEnvironment: function () {
			if (state.environment) {
				return state.environment;
			}
			const current = sdk();
			return current && current.environment ? String(current.environment) : '';
		},
	};
	P.boot = function () {
		const current = sdk();
		if (!current || typeof current.init !== 'function') {
			return Promise.reject(new Error('CrazyGames SDK missing'));
		}
		return current.init().then(function () {
			state.environment = current.environment ? String(current.environment) : 'crazygames';
			P._ready = true;
		});
	};
})(globalThis);
)BLZ_EMBED_9f3a",
	R"BLZ_EMBED_9f3a((function (root) {
	const P = root.BlaziumPortals;
	// Discord blocks scripts from other sites, so its SDK can't be loaded from a CDN. These are the
	// same messages that the SDK sends to the Discord app around the game.
	const HANDSHAKE = 0;
	const FRAME = 1;
	const state = { user: null, onReady: null, calls: {}, count: 0 };
	function discord() {
		return root.parent.opener || root.parent;
	}
	function post(opcode, body) {
		discord().postMessage([opcode, body], root.document.referrer || '*');
	}
	function command(cmd, args) {
		state.count += 1;
		const nonce = `blazium-${state.count}`;
		return new Promise(function (resolve, reject) {
			state.calls[nonce] = { resolve: resolve, reject: reject };
			post(FRAME, { cmd: cmd, args: args, nonce: nonce });
		});
	}
	function onMessage(event) {
		if (event.source !== discord() || !Array.isArray(event.data) || event.data[0] !== FRAME) {
			return;
		}
		const message = event.data[1] || {};
		const data = message.data || {};
		if (message.cmd === 'DISPATCH' && message.evt === 'READY' && state.onReady) {
			state.onReady();
		}
		// DiscordEmbeddedAppClient signs the player in. Its answer also comes through here.
		if (message.cmd === 'AUTHENTICATE' && message.evt !== 'ERROR' && data.user) {
			state.user = data.user;
		}
		const call = state.calls[message.nonce];
		if (call) {
			delete state.calls[message.nonce];
			if (message.evt === 'ERROR') {
				call.reject(new Error(data.message || 'Discord refused the call'));
			} else {
				call.resolve(data);
			}
		}
	}
	function setActivity(activity) {
		command('SET_ACTIVITY', { activity: activity }).then(null, function (err) {
			P.emitResult('setActivity', { error: err.message });
		});
		return '';
	}
	P.handlers.discord = {
		ready: function () {
			return '';
		},
		getUserId: function () {
			return state.user && state.user.id ? String(state.user.id) : '';
		},
		getUsername: function () {
			return state.user && state.user.username ? String(state.user.username) : '';
		},
		setActivity: function (args) {
			return setActivity({ type: 0, details: args.details || '', state: args.state || '' });
		},
		clearActivity: function () {
			return setActivity({ type: 0, details: '', state: '' });
		},
	};
	P.boot = function () {
		const clientId = P.config().clientId;
		const frameId = new URLSearchParams(root.location.search).get('frame_id');
		if (!clientId) {
			return Promise.reject(new Error('Discord client id is required'));
		}
		if (!frameId) {
			return Promise.reject(new Error('The game was not opened in Discord'));
		}
		return new Promise(function (resolve) {
			state.onReady = function () {
				P._ready = true;
				resolve();
			};
			root.addEventListener('message', onMessage);
			root.document.addEventListener('visibilitychange', function () {
				if (root.document.hidden) {
					P.emitPaused();
				} else {
					P.emitResumed();
				}
			});
			post(HANDSHAKE, { v: 1, encoding: 'json', client_id: clientId, frame_id: frameId });
		});
	};
})(globalThis);
)BLZ_EMBED_9f3a",
	R"BLZ_EMBED_9f3a((function (root) {
	const P = root.BlaziumPortals;
	const config = P.config();
	const state = { kind: '', stopped: false, rewarded: false, timer: 0 };
	function resume() {
		if (state.stopped) {
			state.stopped = false;
			P.emitResumed();
		}
	}
	function finish(answer) {
		const kind = state.kind;
		clearTimeout(state.timer);
		state.kind = '';
		resume();
		if (kind) {
			P.emitResult(kind, answer);
		}
	}
	// The SDK does not always say that no ad came.
	function finishLater(milliseconds, answer) {
		clearTimeout(state.timer);
		state.timer = setTimeout(finish, milliseconds, answer);
	}
	root.GD_OPTIONS = {
		gameId: config.gameId || '',
		onEvent: function (event) {
			const name = event && event.name ? event.name : '';
			if (name === 'SDK_GAME_PAUSE') {
				clearTimeout(state.timer);
				if (!state.stopped) {
					state.stopped = true;
					P.emitPaused();
				}
			} else if (name === 'SDK_GAME_START') {
				if (state.stopped) {
					resume();
					// The event for the reward can come after this one.
					finishLater(500, 'closed');
				}
			} else if (name === 'SDK_REWARDED_WATCH_COMPLETE') {
				if (state.kind === 'rewarded' && !state.rewarded) {
					state.rewarded = true;
					P.emitResult('rewarded', 'rewarded');
				}
			}
		},
	};
	function show(kind, type) {
		if (state.kind) {
			return ''; // An ad is already on its way. It gives the answer.
		}
		state.kind = kind;
		state.rewarded = false;
		if (!root.gdsdk || typeof root.gdsdk.showAd !== 'function') {
			finishLater(0, 'failed'); // Not at once, so that the game can wait for it.
			return '';
		}
		finishLater(30000, 'failed');
		try {
			const shown = type ? root.gdsdk.showAd(type) : root.gdsdk.showAd();
			if (shown && typeof shown.then === 'function') {
				shown.then(function () {
					if (state.kind && !state.stopped) {
						finishLater(1000, 'closed');
					}
				}, function () {
					finish('failed');
				});
			}
		} catch (err) {
			finishLater(0, 'failed');
		}
		return '';
	}
	P.handlers.gamedistribution = {
		showAd: function () {
			return show('ad', '');
		},
		showRewarded: function () {
			return show('rewarded', 'rewarded');
		},
	};
	P._ready = true;
})(globalThis);
)BLZ_EMBED_9f3a",
	R"BLZ_EMBED_9f3a((function (root) {
	const P = root.BlaziumPortals;
	const state = { starting: false, started: false };
	function player() {
		return root.FBInstant && root.FBInstant.player ? root.FBInstant.player : null;
	}
	// Facebook hides its loading screen here, so this waits until the game is downloaded.
	function start() {
		if (state.starting || !root.FBInstant) {
			return;
		}
		state.starting = true;
		root.FBInstant.startGameAsync().then(function () {
			state.started = true;
		}, function (err) {
			P.emitResult('startGame', { error: err && err.message ? err.message : String(err) });
		});
	}
	P.handlers.meta = {
		getPlayerId: function () {
			const current = player();
			return current && current.getID ? String(current.getID() || '') : '';
		},
		getPlayerName: function () {
			const current = player();
			return current && current.getName ? String(current.getName() || '') : '';
		},
		getPlayerPhoto: function () {
			const current = player();
			return current && current.getPhoto ? String(current.getPhoto() || '') : '';
		},
		getLocale: function () {
			return root.FBInstant && root.FBInstant.getLocale ? String(root.FBInstant.getLocale() || '') : '';
		},
		getEntryPointData: function () {
			if (!root.FBInstant || !root.FBInstant.getEntryPointData) {
				return '';
			}
			return JSON.stringify(root.FBInstant.getEntryPointData() || {});
		},
		getContextId: function () {
			if (!state.started || !root.FBInstant.context || !root.FBInstant.context.getID) {
				return '';
			}
			return String(root.FBInstant.context.getID() || '');
		},
	};
	P.reportProgress = function (current, total) {
		if (!root.FBInstant || typeof root.FBInstant.setLoadingProgress !== 'function') {
			return;
		}
		const percent = total > 0 ? Math.round((current / total) * 100) : 0;
		root.FBInstant.setLoadingProgress(percent);
		if (total > 0 && current >= total) {
			start();
		}
	};
	P.boot = function () {
		if (!root.FBInstant || typeof root.FBInstant.initializeAsync !== 'function') {
			return Promise.reject(new Error('Meta instant runtime missing'));
		}
		return root.FBInstant.initializeAsync().then(function () {
			if (typeof root.FBInstant.onPause === 'function') {
				root.FBInstant.onPause(P.emitPaused);
			}
			if (typeof root.FBInstant.onResume === 'function') {
				root.FBInstant.onResume(P.emitResumed);
			}
			P._ready = true;
		});
	};
})(globalThis);
)BLZ_EMBED_9f3a",
	R"BLZ_EMBED_9f3a((function (root) {
	const P = root.BlaziumPortals;
	const GATEWAY = 'https://www.newgrounds.io/gateway_v3.php';
	// Newgrounds blocks an app that asks more often than every 5 seconds.
	const POLL_MS = 5000;
	const POLL_LIMIT = 120;
	const state = { sessionId: '', user: null, queue: [], polling: false };
	function config() {
		return P.config();
	}
	function readSession() {
		try {
			return new URLSearchParams(root.location.search).get('ngio_session_id') || '';
		} catch (err) {
			return '';
		}
	}
	function decodeBase64(text) {
		return Uint8Array.from(root.atob(text), function (c) {
			return c.charCodeAt(0);
		});
	}
	function encodeBase64(bytes) {
		let text = '';
		for (let i = 0; i < bytes.length; i++) {
			text += String.fromCharCode(bytes[i]);
		}
		return root.btoa(text);
	}
	async function encryptCall(payload, keyText) {
		const iv = root.crypto.getRandomValues(new Uint8Array(16));
		const key = await root.crypto.subtle.importKey('raw', decodeBase64(keyText.trim()), { name: 'AES-CBC' }, false, ['encrypt']);
		const cipher = new Uint8Array(await root.crypto.subtle.encrypt({ name: 'AES-CBC', iv: iv }, key, new TextEncoder().encode(JSON.stringify(payload))));
		const out = new Uint8Array(iv.length + cipher.length);
		out.set(iv, 0);
		out.set(cipher, iv.length);
		return encodeBase64(out);
	}
	// Returns the data of the call, or throws with the message of Newgrounds.
	async function gateway(component, parameters, encrypted) {
		const current = config();
		let execute = { component: component, parameters: parameters || {} };
		if (encrypted && current.encryptionKey) {
			execute = { secure: await encryptCall(execute, current.encryptionKey) };
		}
		const request = { app_id: current.appId || '', execute: execute };
		if (state.sessionId) {
			request.session_id = state.sessionId;
		}
		const response = await root.fetch(GATEWAY, {
			method: 'POST',
			body: new URLSearchParams({ request: JSON.stringify(request) }),
		});
		const reply = await response.json();
		const result = Array.isArray(reply.result) ? reply.result[0] : reply.result;
		const data = result && result.data;
		const refused = [reply, data].find(function (part) {
			return part && part.success === false;
		});
		const failed = refused && refused.error;
		if (refused || !data) {
			throw new Error((failed && failed.message) || 'Newgrounds sent no answer');
		}
		return data;
	}
	function report(method, action) {
		return action.then(function (payload) {
			P.emitResult(method, payload);
		}, function (err) {
			P.emitResult(method, { error: err && err.message ? err.message : String(err) });
		});
	}
	function run(item) {
		return report(item.method, Promise.resolve().then(item.action));
	}
	// Runs the action now, or after the player signed in.
	function whenSignedIn(method, action) {
		const item = { method: method, action: action };
		if (!state.user) {
			state.queue.push(item);
			return 'queued';
		}
		run(item);
		return '';
	}
	function useSession(session) {
		if (!session || session.expired) {
			state.sessionId = '';
			state.user = null;
			return false;
		}
		state.sessionId = session.id || state.sessionId;
		state.user = session.user || null;
		if (state.user) {
			state.queue.splice(0).reduce(function (chain, item) {
				return chain.then(function () {
					return run(item);
				});
			}, Promise.resolve());
		}
		return true;
	}
	function checkSession() {
		return gateway('App.checkSession').then(function (data) {
			return useSession(data.session);
		});
	}
	function wait(ms) {
		return new Promise(function (resolve) {
			root.setTimeout(resolve, ms);
		});
	}
	async function waitForPlayer(tries) {
		if (tries === 0) {
			throw new Error('The sign-in took too long');
		}
		await wait(POLL_MS);
		if (!(await checkSession())) {
			throw new Error('The sign-in was cancelled');
		}
		return state.user || waitForPlayer(tries - 1);
	}
	async function signIn(page) {
		const data = await gateway('App.startSession', { force: true });
		const url = data.session && data.session.passport_url;
		if (!useSession(data.session) || !/^https:\/\/(www\.)?newgrounds\.(com|io)\//.test(url || '')) {
			throw new Error('Newgrounds sent no sign-in page');
		}
		page.location = url;
		const user = state.user || await waitForPlayer(POLL_LIMIT);
		return { name: user.name };
	}
	function slotId(key) {
		const id = Number(key);
		if (!Number.isInteger(id) || id < 1) {
			throw new Error('The key of a cloud save is the number of its slot, such as "1"');
		}
		return id;
	}
	P.handlers.newgrounds = {
		logIn: function () {
			if (state.user) {
				P.emitResult('logIn', { name: state.user.name });
				return '';
			}
			if (state.polling) {
				return '';
			}
			// Open the window before anything else, or the browser blocks it.
			const page = root.open('', 'ngpassport', 'width=800,height=600');
			if (!page) {
				P.emitResult('logIn', { error: 'The browser blocked the sign-in window. Call log_in from a button.' });
				return '';
			}
			state.polling = true;
			report('logIn', signIn(page).catch(function (err) {
				page.close();
				throw err;
			})).then(function () {
				state.polling = false;
			});
			return '';
		},
		unlockMedal: function (args) {
			return whenSignedIn('unlockMedal', function () {
				return gateway('Medal.unlock', { id: Number(args.id) }, true);
			});
		},
		submitScore: function (args) {
			return whenSignedIn('submitScore', function () {
				return gateway('ScoreBoard.postScore', { id: Number(args.board), value: args.score }, true);
			});
		},
		cloudSave: function (args) {
			return whenSignedIn('cloudSave', function () {
				return gateway('CloudSave.setData', { id: slotId(args.key), data: args.value });
			});
		},
		cloudLoad: function (args) {
			whenSignedIn('cloudLoad', async function () {
				const data = await gateway('CloudSave.loadSlot', { id: slotId(args.key) });
				const url = data.slot && data.slot.url;
				if (!url) {
					return { key: args.key, value: null };
				}
				const response = await root.fetch(url);
				if (!response.ok) {
					throw new Error('The cloud save could not be read');
				}
				return { key: args.key, value: await response.text() };
			});
			return '';
		},
	};
	// This preset starts the game without waiting for the portal, so nothing calls boot here.
	state.sessionId = readSession();
	if (state.sessionId) {
		checkSession().catch(function () {});
	}
	P._ready = true;
})(globalThis);
)BLZ_EMBED_9f3a",
	R"BLZ_EMBED_9f3a((function (root) {
	const P = root.BlaziumPortals;
	const state = { ad: false, held: false, stopped: false };
	function sdk() {
		return P._ready && root.bridge ? root.bridge : null;
	}
	function quiet(result) {
		if (result && typeof result.catch === 'function') {
			result.catch(function () {});
		}
		return '';
	}
	// An ad and the portal can both stop the game. It goes on when neither does.
	function update() {
		const stopped = state.ad || state.held;
		if (stopped !== state.stopped) {
			state.stopped = stopped;
			if (stopped) {
				P.emitPaused();
			} else {
				P.emitResumed();
			}
		}
	}
	function message(name) {
		const current = sdk();
		return current ? quiet(current.platform.sendMessage(name)) : '';
	}
	function onAd(kind) {
		return function (next) {
			if (next === 'opened') {
				state.ad = true;
			} else if (next === 'closed' || next === 'failed') {
				state.ad = false;
			}
			update();
			if (next === 'closed' || next === 'failed' || next === 'rewarded') {
				P.emitResult(kind, next);
			}
		};
	}
	function showAd(kind, supported, show) {
		const current = sdk();
		if (!current || !current.advertisement[supported]) {
			P.emitResult(kind, 'failed');
			return '';
		}
		current.advertisement[show]();
		return '';
	}
	P.handlers.playgama = {
		gameReady: function () {
			return message('game_ready');
		},
		gameplayStart: function () {
			return message('gameplay_started');
		},
		gameplayStop: function () {
			return message('gameplay_stopped');
		},
		showInterstitial: function () {
			return showAd('interstitial', 'isInterstitialSupported', 'showInterstitial');
		},
		showRewarded: function () {
			return showAd('rewarded', 'isRewardedSupported', 'showRewarded');
		},
		isRewardedSupported: function () {
			const current = sdk();
			return !!current && current.advertisement.isRewardedSupported === true;
		},
		submitScore: function (args) {
			const current = sdk();
			if (!current || current.leaderboards.type === 'not_available') {
				return '';
			}
			return quiet(current.leaderboards.setScore(String(args.board || ''), Number(args.score || 0)));
		},
		saveData: function (args) {
			const current = sdk();
			const key = String(args.key || '');
			function done(ok) {
				P.emitResult('saveData', { key: key, ok: ok });
			}
			if (!current) {
				done(false);
				return '';
			}
			current.storage.set(key, String(args.value || '')).then(function () {
				done(true);
			}, function () {
				done(false);
			});
			return '';
		},
		loadData: function (args) {
			const current = sdk();
			const key = String(args.key || '');
			function done(value) {
				const found = value !== undefined && value !== null;
				P.emitResult('loadData', { key: key, found: found, value: found ? String(value) : '' });
			}
			if (!current) {
				done(null);
				return '';
			}
			current.storage.get(key, false).then(done, function () {
				done(null);
			});
			return '';
		},
		getPlatformId: function () {
			const current = sdk();
			return current ? String(current.platform.id || '') : '';
		},
		getLanguage: function () {
			const current = sdk();
			return current ? String(current.platform.language || '') : '';
		},
	};
	P.reportProgress = function (current, total) {
		if (sdk() && total > 0 && typeof root.bridge.setGameLoadingProgress === 'function') {
			root.bridge.setGameLoadingProgress(Math.min(100, Math.round((current / total) * 100)));
		}
	};
	// The game also starts when the SDK is blocked, fails or does not answer.
	P.boot = function () {
		const current = root.bridge;
		if (!current || typeof current.initialize !== 'function') {
			return Promise.resolve();
		}
		const started = current.initialize().then(function () {
			const events = current.EVENT_NAME;
			current.advertisement.on(events.INTERSTITIAL_STATE_CHANGED, onAd('interstitial'));
			current.advertisement.on(events.REWARDED_STATE_CHANGED, onAd('rewarded'));
			current.platform.on(events.PAUSE_STATE_CHANGED, function (held) {
				state.held = held === true;
				update();
			});
			P._ready = true;
		}).catch(function (err) {
			console.warn('Playgama Bridge did not start.', err); // eslint-disable-line no-console
		});
		const waited = new Promise(function (resolve) {
			setTimeout(resolve, 10000);
		});
		return Promise.race([started, waited]);
	};
})(globalThis);
)BLZ_EMBED_9f3a",
	R"BLZ_EMBED_9f3a((function (root) {
	const P = root.BlaziumPortals;
	const state = { shareableUrl: '', loaded: false };
	function finishLoading() {
		if (!state.loaded && root.PokiSDK && root.PokiSDK.gameLoadingFinished) {
			state.loaded = true;
			root.PokiSDK.gameLoadingFinished();
		}
	}
	function finish(kind) {
		P.emitSlot('break_done', kind);
		P.emitResumed();
	}
	P.handlers.poki = {
		gameplayStart: function () {
			finishLoading();
			if (root.PokiSDK && root.PokiSDK.gameplayStart) {
				root.PokiSDK.gameplayStart();
			}
			return '';
		},
		gameplayStop: function () {
			if (root.PokiSDK && root.PokiSDK.gameplayStop) {
				root.PokiSDK.gameplayStop();
			}
			return '';
		},
		commercialBreak: function () {
			if (!root.PokiSDK || !root.PokiSDK.commercialBreak) {
				return '';
			}
			P.emitPaused();
			root.PokiSDK.commercialBreak().then(function () {
				finish('commercial');
			}, function () {
				finish('commercial');
			});
			return '';
		},
		rewardedBreak: function () {
			if (!root.PokiSDK || !root.PokiSDK.rewardedBreak) {
				return '';
			}
			P.emitPaused();
			// Poki answers true only when the player earned the reward.
			root.PokiSDK.rewardedBreak().then(function (success) {
				P.emitResult('rewardedBreak', { rewarded: success === true });
				finish('rewarded');
			}, function () {
				P.emitResult('rewardedBreak', { rewarded: false });
				finish('rewarded');
			});
			return '';
		},
		getShareableUrl: function () {
			if (state.shareableUrl) {
				return state.shareableUrl;
			}
			if (root.PokiSDK && root.PokiSDK.shareableURL) {
				root.PokiSDK.shareableURL({}).then(function (url) {
					state.shareableUrl = String(url || '');
					P.emitResult('shareableUrl', state.shareableUrl);
				});
			}
			return state.shareableUrl;
		},
	};
	P.reportProgress = function (current, total) {
		if (total > 0 && current >= total) {
			finishLoading();
		}
	};
	P.boot = function () {
		if (!root.PokiSDK || typeof root.PokiSDK.init !== 'function') {
			return Promise.reject(new Error('Poki SDK missing'));
		}
		const host = root.location && root.location.hostname;
		if ((host === 'localhost' || host === '127.0.0.1') && typeof root.PokiSDK.setDebug === 'function') {
			root.PokiSDK.setDebug(true);
		}
		return root.PokiSDK.init().then(function () {
			P._ready = true;
		});
	};
})(globalThis);
)BLZ_EMBED_9f3a",
	R"BLZ_EMBED_9f3a((function (root) {
	const portals = {
		_ready: false,
		handlers: {},
		_slots: {},
		config: function () {
			return root.BlaziumPortalConfig || { host: '' };
		},
		available: function (host) {
			return portals.config().host === host && portals._ready === true;
		},
		bind: function (slot, callback) {
			portals._slots[slot] = callback;
		},
		emitPaused: function () {
			if (portals._slots.paused) {
				portals._slots.paused();
			}
		},
		emitResumed: function () {
			if (portals._slots.resumed) {
				portals._slots.resumed();
			}
		},
		emitResult: function (method, payload) {
			if (portals._slots.result) {
				portals._slots.result(JSON.stringify({ method: method, payload: payload }));
			}
		},
		emitSlot: function (slot, payload) {
			if (portals._slots[slot]) {
				portals._slots[slot](payload);
			}
		},
		call: function (host, method, arg) {
			if (portals.config().host !== host) {
				return '';
			}
			const table = portals.handlers[host];
			if (!table || typeof table[method] !== 'function') {
				return '';
			}
			let parsed = {};
			if (typeof arg === 'string' && arg.length) {
				try {
					parsed = JSON.parse(arg);
				} catch (err) {
					parsed = {};
				}
			}
			const result = table[method](parsed || {});
			if (result === undefined || result === null) {
				return '';
			}
			if (typeof result === 'string') {
				return result;
			}
			if (typeof result === 'number' || typeof result === 'boolean') {
				return String(result);
			}
			return JSON.stringify(result);
		},
		boot: function () {
			portals._ready = true;
			return Promise.resolve();
		},
		reportProgress: function () {},
	};
	root.BlaziumPortals = portals;
})(globalThis);
)BLZ_EMBED_9f3a",
	R"BLZ_EMBED_9f3a((function (root) {
	const P = root.BlaziumPortals;
	const state = { username: '' };
	root.addEventListener('message', function (event) {
		const data = event.data || {};
		const nested = data.data || {};
		const username = data.username || nested.username || '';
		if (username) {
			state.username = String(username);
		}
	});
	P.handlers.reddit = {
		getUsername: function () {
			// Devvit Web gives the page its context. Older apps answer through page messages.
			const context = (root.devvit && root.devvit.context) || {};
			if (context.username) {
				return String(context.username);
			}
			if (!state.username && root.parent && root.parent !== root) {
				root.parent.postMessage({ type: 'request-user' }, '*');
			}
			return state.username;
		},
		submitScore: function (args) {
			if (root.parent) {
				root.parent.postMessage({ type: 'score', score: Number(args.score || 0) }, '*');
			}
			return '';
		},
	};
	P._ready = true;
})(globalThis);
)BLZ_EMBED_9f3a",
	R"BLZ_EMBED_9f3a((function (root) {
	const P = root.BlaziumPortals;
	const state = { app: null };
	function app() {
		return state.app || (root.Telegram && root.Telegram.WebApp) || null;
	}
	P.handlers.telegram = {
		getInitData: function () {
			const current = app();
			return current && current.initData ? String(current.initData) : '';
		},
		getTheme: function () {
			const current = app();
			return current && current.themeParams ? current.themeParams : {};
		},
		getViewport: function () {
			const current = app();
			if (!current) {
				return {};
			}
			return {
				height: current.viewportHeight || 0,
				stableHeight: current.viewportStableHeight || 0,
				width: root.innerWidth || 0,
			};
		},
		getSafeArea: function () {
			const current = app();
			if (!current) {
				return {};
			}
			// The first keeps clear of the device, the second also of Telegram's own buttons.
			const device = current.safeAreaInset || {};
			const content = current.contentSafeAreaInset || {};
			const inset = {};
			['top', 'bottom', 'left', 'right'].forEach(function (side) {
				inset[side] = (device[side] || 0) + (content[side] || 0);
			});
			return inset;
		},
		requestFullscreen: function () {
			const current = app();
			// Older Telegram apps have the function, but it throws there.
			if (current && typeof current.requestFullscreen === 'function' && current.isVersionAtLeast('8.0')) {
				current.requestFullscreen();
			} else if (current && typeof current.expand === 'function') {
				current.expand();
			}
			return '';
		},
		sendData: function (args) {
			const current = app();
			if (current && typeof current.sendData === 'function') {
				try {
					current.sendData(String(args.data || ''));
				} catch (err) {
					P.emitResult('sendData', { error: err && err.message ? err.message : String(err) });
				}
			}
			return '';
		},
	};
	P.boot = function () {
		const current = root.Telegram && root.Telegram.WebApp;
		if (!current) {
			return Promise.reject(new Error('Telegram WebApp missing'));
		}
		state.app = current;
		if (typeof current.ready === 'function') {
			current.ready();
		}
		if (typeof current.expand === 'function') {
			current.expand();
		}
		if (typeof current.disableVerticalSwipes === 'function') {
			// A swipe down in the game would close it.
			current.disableVerticalSwipes();
		}
		if (typeof current.onEvent === 'function') {
			current.onEvent('deactivated', P.emitPaused);
			current.onEvent('activated', P.emitResumed);
		}
		P._ready = true;
		return Promise.resolve();
	};
})(globalThis);
)BLZ_EMBED_9f3a",
	R"BLZ_EMBED_9f3a((function (root) {
	const P = root.BlaziumPortals;
	const state = { language: '', firstFrame: false, ready: false };
	function api() {
		return root.ytgame || null;
	}
	function reportError(method, promise) {
		if (promise && promise.then) {
			promise.then(null, function (err) {
				P.emitResult(method, { error: err && err.message ? err.message : String(err) });
			});
		}
	}
	// YouTube refuses with a rejected promise or with an exception, and its error can be undefined.
	function requestAd(method, request, answer) {
		new Promise(function (resolve) {
			const game = api();
			if (!game || !game.ads || typeof game.ads[method] !== 'function') {
				throw new Error('Ads are not available');
			}
			resolve(request(game.ads));
		}).then(answer).catch(function (err) {
			return { error: String((err && err.message) || err || 'The request for an ad failed') };
		}).then(function (payload) {
			P.emitResult(method, payload);
		});
		return '';
	}
	// YouTube takes no file over 30 MiB, so the export packs the WebAssembly file and it is unpacked here.
	const load = root.fetch;
	root.fetch = function (url, options) {
		if (typeof url !== 'string' || !url.endsWith('.wasm')) {
			return load.call(root, url, options);
		}
		return load.call(root, `${url}.bin`, options).then(function (response) {
			if (!response.ok) {
				return load.call(root, url, options);
			}
			// Unpacked in one piece: the browser compiles many small pieces much slower.
			return new Response(response.body.pipeThrough(new DecompressionStream('gzip'))).arrayBuffer();
		}).then(function (result) {
			return result instanceof ArrayBuffer ? new Response(result, { headers: { 'content-type': 'application/wasm' } }) : result;
		});
	};
	P.handlers.youtube = {
		firstFrame: function () {
			const game = api();
			if (!state.firstFrame && game && game.game && game.game.firstFrameReady) {
				state.firstFrame = true;
				game.game.firstFrameReady();
			}
			return '';
		},
		gameReady: function () {
			const game = api();
			// YouTube wants the first frame before this. The page calls it when the game has started.
			P.handlers.youtube.firstFrame();
			if (!state.ready && game && game.game && game.game.gameReady) {
				state.ready = true;
				game.game.gameReady();
			}
			return '';
		},
		sendScore: function (args) {
			const game = api();
			if (game && game.engagement && game.engagement.sendScore) {
				reportError('sendScore', game.engagement.sendScore({ value: Number(args.score || 0) }));
			}
			return '';
		},
		saveData: function (args) {
			const game = api();
			if (game && game.game && game.game.saveData) {
				reportError('saveData', game.game.saveData(String(args.data || '')));
			}
			return '';
		},
		loadData: function () {
			const game = api();
			if (game && game.game && game.game.loadData) {
				const loading = game.game.loadData();
				// An empty text means a new player, so a failed load must not look like one.
				reportError('loadData', loading);
				loading.then(function (data) {
					P.emitResult('loadData', data || '');
				}, function () {});
			}
			return '';
		},
		getLanguage: function () {
			return state.language;
		},
		isAudioEnabled: function () {
			const game = api();
			if (game && game.system && typeof game.system.isAudioEnabled === 'function') {
				return game.system.isAudioEnabled() ? 'true' : 'false';
			}
			return 'true';
		},
		requestInterstitialAd: function () {
			return requestAd('requestInterstitialAd', function (ads) {
				return ads.requestInterstitialAd();
			}, function () {
				// YouTube does not tell whether it showed an ad.
				return {};
			});
		},
		requestRewardedAd: function (args) {
			const id = String(args.rewardId || '');
			return requestAd('requestRewardedAd', function (ads) {
				if (!id) {
					throw new Error('The reward needs an ID');
				}
				return ads.requestRewardedAd(id);
			}, function (rewarded) {
				return { rewarded: rewarded === true };
			});
		},
	};
	root.YoutubePlayables ||= {};
	root.YoutubePlayables.gameReady = function () {
		P.handlers.youtube.gameReady();
	};
	const game = api();
	if (game && game.system) {
		if (typeof game.system.getLanguage === 'function') {
			Promise.resolve(game.system.getLanguage()).then(function (language) {
				state.language = String(language || '');
			}, function () {});
		}
		if (typeof game.system.onAudioEnabledChange === 'function') {
			game.system.onAudioEnabledChange(function (enabled) {
				P.emitSlot('audio', enabled === true);
			});
		}
		if (typeof game.system.onPause === 'function') {
			game.system.onPause(function () {
				P.emitPaused();
			});
		}
		if (typeof game.system.onResume === 'function') {
			game.system.onResume(function () {
				P.emitResumed();
			});
		}
	}
	P._ready = !!game;
})(globalThis);
)BLZ_EMBED_9f3a",
	R"BLZ_EMBED_9f3a(const DISCORD_AUTODETECT = $BLAZIUM_DISCORD_AUTODETECT;
window.DiscordEmbed = {
	isDiscordEmbed: () => {
		if (DISCORD_AUTODETECT) {
			return ['discord.com', 'discordapp.com', 'discordsays.com', 'discordapp.net', 'discordsez.com'].some((s) => window.location.hostname.includes(s));
		}
		return true;
	},
};
)BLZ_EMBED_9f3a",
	R"BLZ_EMBED_9f3a(window.YoutubePlayables = undefined;
if ((typeof ytgame) !== 'undefined') {
	function returnError(c) {
		return (e) => {
			c(`{"error":"${e.toString()}"}`);
		};
	};
	function returnEmpty(c) {
		return () => {
			c('{}');
		};
	};
	window.YoutubePlayables = {
		isYoutubePlayables: () => ytgame?.IN_PLAYABLES_ENV ?? false,
		getSdkVersion: () => ytgame?.SDK_VERSION ?? 'unloaded',
		sendScore: (v, c) => {
			ytgame.engagement.sendScore({ value: v }).then(returnEmpty(c), returnError(c));
		},
		openYTContent: (v, c) => {
			ytgame.engagement.openYTContent({ id: v }).then(returnEmpty(c), returnError(c));
		},
		loadData: (c) => {
			ytgame.game.loadData().then((d) => c(`{"data":${d}}`), returnError(c));
		},
		saveData: (v, c) => {
			ytgame.game.saveData(v).then(returnEmpty(c), returnError(c));
		},
		logWarning: () => {
			ytgame.health.logWarning();
		},
		logError: () => {
			ytgame.health.logError();
		},
		onAudioEnabledChange: (c) => {
			ytgame.system.onAudioEnabledChange(c);
		},
		onPause: (c) => {
			ytgame.system.onPause(c);
		},
		onResume: (c) => {
			ytgame.system.onResume(c);
		},
		getLanguage: (c) => {
			ytgame.system.getLanguage().then((l) => c(`{"data":"${l}"}`), returnError(c));
		},
		gameReady: () => {
			ytgame.game.gameReady();
		},
	};
	ytgame.game.firstFrameReady();
}
)BLZ_EMBED_9f3a",
	R"BLZ_EMBED_9f3a(// The mini-game platforms run a game without a web page. The engine is written for one, so this
// file provides the parts that the engine uses and connects them to the platform.
(function (root) {
	function noop() {}
	function define(name, value) {
		try {
			root[name] = value;
		} catch (err) {
			// Read-only on this platform.
		}
		if (root[name] !== value) {
			try {
				Object.defineProperty(root, name, { value: value, writable: true, configurable: true });
			} catch (err) {
				// The value of the platform stays.
			}
		}
	}
	function defineMissing(name, value) {
		if (typeof root[name] === "undefined" || root[name] === null) {
			define(name, value);
		}
	}
	// Adds the event functions of a web page to an object.
	function makeTarget(target) {
		const listeners = {};
		target.addEventListener = function (type, listener) {
			if (!listeners[type]) {
				listeners[type] = [];
			}
			if (listeners[type].indexOf(listener) < 0) {
				listeners[type].push(listener);
			}
		};
		target.removeEventListener = function (type, listener) {
			listeners[type] = (listeners[type] || []).filter(function (item) {
				return item !== listener;
			});
		};
		target.dispatchEvent = function (event) {
			(listeners[event.type] || []).slice().forEach(function (listener) {
				listener.call(target, event);
			});
			return true;
		};
		return target;
	}
	function element() {
		return makeTarget({
			style: {},
			value: "",
			textContent: "",
			parentElement: null,
			getBoundingClientRect: function () {
				return { x: 0, y: 0, left: 0, top: 0, right: 0, bottom: 0, width: 0, height: 0 };
			},
			appendChild: noop,
			removeChild: noop,
			insertAdjacentElement: noop,
			remove: noop,
			setAttribute: noop,
			removeAttribute: noop,
			focus: noop,
			blur: noop,
			click: noop,
		});
	}

	let canvas = null;
	const page = makeTarget({
		getElementById: function (id) {
			return id === "canvas" ? canvas : null;
		},
		getElementsByTagName: function (tag) {
			return tag === "canvas" && canvas ? [canvas] : [];
		},
		querySelector: function (selector) {
			return selector === "#canvas" || selector === "canvas" ? canvas : null;
		},
		querySelectorAll: function (selector) {
			const found = page.querySelector(selector);
			return found ? [found] : [];
		},
		// The engine creates a second canvas only to ask for WebGL 2. The platforms may not offer
		// WebGL 2 for a second canvas, so the answer comes from the screen.
		createElement: function (tag) {
			return tag === "canvas" && canvas ? canvas : element();
		},
		createElementNS: element,
		createTextNode: function () {
			return {};
		},
		hasFocus: function () {
			return !page.hidden;
		},
		body: element(),
		head: element(),
		documentElement: element(),
		activeElement: null,
		hidden: false,
		visibilityState: "visible",
		title: "",
	});

	function readWindow(api) {
		let info = null;
		["getWindowInfo", "getSystemInfoSync"].forEach(function (method) {
			if (!info && typeof api[method] === "function") {
				info = api[method]();
			}
		});
		info = info || {};
		const width = info.windowWidth || info.screenWidth || canvas.width;
		const height = info.windowHeight || info.screenHeight || canvas.height;
		define("innerWidth", width);
		define("innerHeight", height);
		define("devicePixelRatio", info.pixelRatio || 1);
		define("screen", { width: info.screenWidth || width, height: info.screenHeight || height });
	}

	function prepareCanvas() {
		const getContext = canvas.getContext;
		const contexts = {};
		canvas.id = "canvas";
		canvas.tabIndex = 0;
		canvas.style = {};
		canvas.parentElement = page.body;
		canvas.parentNode = page.body;
		canvas.insertAdjacentElement = noop;
		canvas.focus = function () {
			page.activeElement = canvas;
		};
		canvas.getBoundingClientRect = function () {
			return { x: 0, y: 0, left: 0, top: 0, right: root.innerWidth, bottom: root.innerHeight, width: root.innerWidth, height: root.innerHeight };
		};
		// The first call decides how the picture is drawn. The engine first only asks if WebGL 2
		// exists, without options, so that call gets the options of the real one.
		canvas.getContext = function (type, options) {
			if (!contexts[type]) {
				contexts[type] = getContext.call(canvas, type, options || { alpha: false, antialias: false });
			}
			return contexts[type];
		};
		makeTarget(canvas);
		// "canvas instanceof HTMLCanvasElement" is how the engine recognizes its canvas.
		const type = function HTMLCanvasElement() {};
		Object.defineProperty(type, Symbol.hasInstance, {
			value: function (value) {
				return value === canvas;
			},
		});
		define("HTMLCanvasElement", type);
	}

	function connectTouch(api) {
		const events = { onTouchStart: "touchstart", onTouchMove: "touchmove", onTouchEnd: "touchend", onTouchCancel: "touchcancel" };
		Object.keys(events).forEach(function (method) {
			if (typeof api[method] !== "function") {
				return;
			}
			api[method](function (event) {
				canvas.dispatchEvent({
					type: events[method],
					target: canvas,
					touches: event.touches || [],
					changedTouches: event.changedTouches || [],
					cancelable: false,
					preventDefault: noop,
					stopPropagation: noop,
				});
			});
		});
		// The engine asks for this name to find out if the device has a touch screen.
		define("ontouchstart", null);
	}

	function connectVisibility(api) {
		function change(hidden) {
			page.hidden = hidden;
			page.visibilityState = hidden ? "hidden" : "visible";
			page.dispatchEvent({ type: "visibilitychange", target: page });
		}
		if (typeof api.onShow === "function") {
			api.onShow(change.bind(null, false));
		}
		if (typeof api.onHide === "function") {
			api.onHide(change.bind(null, true));
		}
		if (typeof api.onWindowResize === "function") {
			api.onWindowResize(readWindow.bind(null, api));
		}
	}

	// The platforms have no "crypto". Their own random numbers arrive later, so some are stored.
	function prepareRandom(api) {
		if (root.crypto && typeof root.crypto.getRandomValues === "function") {
			return Promise.resolve();
		}
		const POOL_SIZE = 65536;
		let pool = new Uint8Array(0);
		let asking = null;
		let warned = false;
		function refill() {
			if (typeof api.getRandomValues !== "function") {
				return Promise.resolve();
			}
			if (!asking) {
				asking = new Promise(function (resolve) {
					function done(res) {
						if (res && res.randomValues) {
							pool = new Uint8Array(res.randomValues);
						}
						asking = null;
						resolve();
					}
					api.getRandomValues({ length: POOL_SIZE, success: done, fail: function () {
						done(null);
					} });
				});
			}
			return asking;
		}
		define("crypto", {
			getRandomValues: function (view) {
				const bytes = new Uint8Array(view.buffer, view.byteOffset, view.byteLength);
				const stored = Math.min(bytes.length, pool.length);
				bytes.set(pool.subarray(0, stored));
				pool = pool.subarray(stored);
				if (stored < bytes.length && !warned) {
					warned = true;
					console.warn("This platform gave no secure random numbers. Do not use Crypto for secrets here.");
				}
				for (let i = stored; i < bytes.length; i++) {
					bytes[i] = Math.floor(Math.random() * 256);
				}
				if (pool.length < POOL_SIZE / 2) {
					refill();
				}
				return view;
			},
		});
		return refill();
	}

	define("window", root);
	define("document", page);
	if (typeof root.addEventListener !== "function") {
		makeTarget(root);
	}
	if (typeof root.requestAnimationFrame !== "function") {
		define("requestAnimationFrame", function (callback) {
			return setTimeout(function () {
				callback(Date.now());
			}, 16);
		});
		define("cancelAnimationFrame", function (id) {
			clearTimeout(id);
		});
	}
	defineMissing("devicePixelRatio", 1);
	defineMissing("navigator", { userAgent: "BlaziumHost", language: "en", languages: ["en"] });
	defineMissing("location", { href: "", hostname: "", protocol: "https:", search: "" });
	defineMissing("performance", {
		now: function () {
			return Date.now();
		},
	});
	defineMissing("alert", function (message) {
		console.error(message);
	});
	// Only used for the icons of a browser tab and of the mouse pointer. A mini game has neither.
	defineMissing("Blob", function () {});
	const address = function () {
		throw new TypeError("URL is not available on this platform.");
	};
	address.createObjectURL = function () {
		return "";
	};
	address.revokeObjectURL = noop;
	defineMissing("URL", address);
	if (typeof root.btoa !== "function") {
		root.btoa = function (value) {
			const chars = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
			let output = "";
			for (let i = 0; i < value.length; i += 3) {
				const a = value.charCodeAt(i);
				const b = i + 1 < value.length ? value.charCodeAt(i + 1) : 0;
				const c = i + 2 < value.length ? value.charCodeAt(i + 2) : 0;
				const triple = (a << 16) | (b << 8) | c;
				output += chars[(triple >> 18) & 63];
				output += chars[(triple >> 12) & 63];
				output += i + 1 < value.length ? chars[(triple >> 6) & 63] : "=";
				output += i + 2 < value.length ? chars[triple & 63] : "=";
			}
			return output;
		};
	}
	if (typeof root.atob !== "function") {
		root.atob = function (value) {
			const chars = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
			const clean = value.replace(/=+$/, "");
			let output = "";
			for (let i = 0; i < clean.length; i += 4) {
				const a = chars.indexOf(clean[i]);
				const b = chars.indexOf(clean[i + 1]);
				const c = chars.indexOf(clean[i + 2]);
				const d = chars.indexOf(clean[i + 3]);
				const triple = (a << 18) | (b << 12) | ((c & 63) << 6) | (d & 63);
				output += String.fromCharCode((triple >> 16) & 255);
				if (clean[i + 2]) {
					output += String.fromCharCode((triple >> 8) & 255);
				}
				if (clean[i + 3]) {
					output += String.fromCharCode(triple & 255);
				}
			}
			return output;
		};
	}
	defineMissing("Response", function (body) {
		this.body = body;
		this.ok = true;
		this.status = 200;
		this.clone = function () {
			return this;
		};
		this.arrayBuffer = function () {
			return Promise.resolve(body && body.buffer ? body.buffer : body);
		};
	});

	root.BlaziumHostAdapter = {
		installed: true,
		// Connects the page to the platform. Has to run before the engine script is loaded.
		install: function (api) {
			if (typeof api.createCanvas !== "function") {
				return Promise.reject(new Error("The platform gives no canvas."));
			}
			// The first canvas that a game asks for is the screen.
			canvas = api.createCanvas();
			prepareCanvas();
			readWindow(api);
			connectTouch(api);
			connectVisibility(api);
			return prepareRandom(api);
		},
	};
})(typeof globalThis !== "undefined" ? globalThis : this);
)BLZ_EMBED_9f3a",
	R"BLZ_EMBED_9f3a(// Gives the engine the sound of the platform.
//
// The engine plays sound through the web audio interface of a browser. The three platforms have
// the same interface under another name, and without the parts that need a separate thread. The
// engine then mixes the sound in the same thread as the game.
(function (root) {
	const CREATORS = {
		wechat: ["createWebAudioContext"],
		douyin: ["getAudioContext", "createWebAudioContext"],
		tiktok: ["createWebAudioContext"],
	};
	const NODES = ["createGain", "createBufferSource", "createChannelSplitter", "createChannelMerger", "createScriptProcessor"];

	function override(target, name, value) {
		try {
			Object.defineProperty(target, name, { value: value, writable: true, configurable: true });
		} catch (err) {
			// The value of the platform stays.
		}
	}
	// A browser returns the target of connect(), and the engine writes a.connect(b).connect(c).
	function repairNode(node) {
		const connect = node.connect;
		override(node, "connect", function (target) {
			connect.apply(node, arguments);
			return target;
		});
		// The documents of the platforms name only "onended" for the end of a sound.
		if (typeof node.addEventListener !== "function") {
			override(node, "addEventListener", function (name, callback) {
				node[`on${name}`] = callback;
			});
			override(node, "removeEventListener", function (name, callback) {
				if (node[`on${name}`] === callback) {
					node[`on${name}`] = null;
				}
			});
		}
		return node;
	}
	function repairBuffer(buffer) {
		if (typeof buffer.copyToChannel !== "function") {
			override(buffer, "copyToChannel", function (source, channel, start) {
				buffer.getChannelData(channel).set(source, start || 0);
			});
		}
		return buffer;
	}
	function repair(context) {
		NODES.forEach(function (name) {
			const create = context[name];
			if (typeof create === "function") {
				override(context, name, function () {
					return repairNode(create.apply(context, arguments));
				});
			}
		});
		const createBuffer = context.createBuffer;
		override(context, "createBuffer", function () {
			return repairBuffer(createBuffer.apply(context, arguments));
		});
		// The files for a separate sound thread are not in the package.
		if (context.audioWorklet) {
			override(context, "audioWorklet", undefined);
		}
		if (!context.destination.channelCount) {
			override(context.destination, "channelCount", 2);
		}
		if (!context.sampleRate) {
			override(context, "sampleRate", 44100);
		}
	}

	const audio = {
		context: null,
		_stopped: {},

		// Without a sound context the engine uses its silent driver, and the game still runs.
		install: async function (api, provider) {
			const creator = (CREATORS[provider] || []).find(function (name) {
				return typeof api[name] === "function";
			});
			if (!creator) {
				return false;
			}
			try {
				const context = await api[creator]();
				if (!context || typeof context.createScriptProcessor !== "function") {
					return false;
				}
				repair(context);
				audio.context = context;
			} catch (err) {
				console.warn("This platform gave no sound.", err);
				return false;
			}
			// The platforms allow only a few contexts, so every request gets the same one.
			root.AudioContext = function AudioContext() {
				return audio.context;
			};
			audio._listen(api, "onHide", "onShow", "background");
			audio._listen(api, "onAudioInterruptionBegin", "onAudioInterruptionEnd", "interruption");
			return true;
		},
		_listen: function (api, begin, end, reason) {
			if (typeof api[begin] !== "function" || typeof api[end] !== "function") {
				return;
			}
			api[begin](function () {
				audio._stopped[reason] = true;
				audio._call("suspend");
			});
			api[end](function () {
				delete audio._stopped[reason];
				if (Object.keys(audio._stopped).length === 0) {
					audio._call("resume");
				}
			});
		},
		_call: function (method) {
			const context = audio.context;
			if (!context || typeof context[method] !== "function") {
				return;
			}
			try {
				Promise.resolve(context[method]()).catch(function () {
					// The engine asks again at the next touch.
				});
			} catch (err) {
				// The engine closed the context.
			}
		},
	};
	root.BlaziumHostAudio = audio;
})(typeof globalThis !== "undefined" ? globalThis : this);
)BLZ_EMBED_9f3a",
	R"BLZ_EMBED_9f3a((function (root) {
	function toBuffer(data) {
		if (!data) {
			return new ArrayBuffer(0);
		}
		if (data instanceof ArrayBuffer) {
			return data;
		}
		if (data.buffer) {
			return data.buffer;
		}
		return data;
	}
	const fetchApi = {
		installed: false,
		install: function (api) {
			const fs = api && typeof api.getFileSystemManager === "function" ? api.getFileSystemManager() : null;
			if (!fs) {
				return false;
			}
			root.fetch = function (url) {
				const filePath = String(url);
				if (filePath.endsWith(".wasm")) {
					// The platform reads and compiles this file itself, see blazium_loader.js.
					return Promise.resolve(new root.Response(new ArrayBuffer(0)));
				}
				return new Promise(function (resolve, reject) {
					fs.readFile({
						filePath: filePath,
						success: function (res) {
							const data = res.data;
							resolve({
								ok: true,
								status: 200,
								body: data,
								clone: function () {
									return this;
								},
								arrayBuffer: function () {
									return Promise.resolve(toBuffer(data));
								},
							});
						},
						fail: function (err) {
							reject(err || new Error("host file read failed"));
						},
					});
				});
			};
			fetchApi.installed = true;
			return true;
		},
	};
	root.BlaziumHostFetch = fetchApi;
})(typeof globalThis !== "undefined" ? globalThis : this);
)BLZ_EMBED_9f3a",
	R"BLZ_EMBED_9f3a((function (root) {
	function text(value) {
		if (value === undefined || value === null) {
			return "";
		}
		return String(value);
	}
	function failMessage(err) {
		if (!err) {
			return "host call failed";
		}
		return text(err.errMsg || err.message || err);
	}
	function bytesToBase64(data) {
		const bytes = data instanceof Uint8Array ? data : new Uint8Array(data || []);
		let binary = "";
		for (let i = 0; i < bytes.length; i++) {
			binary += String.fromCharCode(bytes[i]);
		}
		return root.btoa(binary);
	}
	function base64ToBytes(value) {
		const binary = root.atob(value || "");
		const bytes = new Uint8Array(binary.length);
		for (let i = 0; i < binary.length; i++) {
			bytes[i] = binary.charCodeAt(i);
		}
		return bytes;
	}
	const bridge = {
		abi: 1,
		brand: "blazium-host-bridge",
		provider: "",
		api: null,
		engine: null,
		_slots: {},
		_ads: {},
		_attached: false,
		handshake: function () {
			return { abi: bridge.abi, brand: bridge.brand, provider: bridge.provider };
		},
		available: function (host) {
			return bridge.provider === host && bridge.api !== null;
		},
		bind: function (slot, callback) {
			bridge._slots[slot] = callback;
		},
		emitResult: function (method, payload) {
			if (bridge._slots.result) {
				bridge._slots.result(JSON.stringify({ method: method, payload: payload }));
			}
		},
		useProvider: function (name) {
			const selected = root.BlaziumHostRuntime.select(name);
			bridge.provider = selected.name;
			bridge.api = selected.api;
			bridge.attach();
			return bridge.api !== null;
		},
		attach: function () {
			const api = bridge.api;
			if (!api || bridge._attached) {
				return;
			}
			bridge._attached = true;
			if (typeof api.onShow === "function") {
				api.onShow(function () {
					if (bridge._slots.shown) {
						bridge._slots.shown();
					}
				});
			}
			if (typeof api.onHide === "function") {
				api.onHide(function () {
					if (bridge._slots.hidden) {
						bridge._slots.hidden();
					}
					// Again after the other listeners, because the game may save when it loses the focus.
					bridge.flushUser();
					setTimeout(bridge.flushUser, 0);
				});
			}
			if (typeof api.onError === "function") {
				api.onError(function (err) {
					if (bridge._slots.error) {
						bridge._slots.error(failMessage(err));
					}
				});
			}
		},
		flushUser: function () {
			if (root.BlaziumHostStorage) {
				root.BlaziumHostStorage.flush();
			}
		},
		writeHostFile: function (path, data) {
			const fs = bridge.api && typeof bridge.api.getFileSystemManager === "function" ? bridge.api.getFileSystemManager() : null;
			if (!fs || typeof fs.writeFileSync !== "function") {
				return;
			}
			const payload = typeof data === "string" ? base64ToBytes(data) : data;
			fs.writeFileSync(path, payload);
		},
		canUse: function (method) {
			return typeof bridge.api[method] === "function" && (typeof bridge.api.canIUse !== "function" || bridge.api.canIUse(method));
		},
		pay: function (method, args) {
			bridge.api[method](Object.assign({}, args, {
				success: function () {
					bridge.emitResult("payment", { ok: true });
				},
				fail: function (err) {
					bridge.emitResult("payment", { ok: false, error: failMessage(err), code: err && err.errCode !== undefined ? err.errCode : 0 });
				},
			}));
		},
		call: function (host, method, arg) {
			if (bridge.provider !== host || !bridge.api || typeof bridge.methods[method] !== "function") {
				return "";
			}
			let parsed = {};
			if (typeof arg === "string" && arg.length) {
				try {
					parsed = JSON.parse(arg);
				} catch (err) {
					parsed = {};
				}
			}
			const result = bridge.methods[method](parsed || {});
			if (result === undefined || result === null) {
				return "";
			}
			if (typeof result === "string") {
				return result;
			}
			return JSON.stringify(result);
		},
		methods: {
			login: function () {
				bridge.api.login({
					success: function (res) {
						bridge.emitResult("login", { ok: true, code: res && res.code ? res.code : "" });
					},
					fail: function (err) {
						bridge.emitResult("login", { ok: false, error: failMessage(err) });
					},
				});
				return "";
			},
			checkSession: function () {
				bridge.api.checkSession({
					success: function () {
						bridge.emitResult("checkSession", { ok: true });
					},
					fail: function () {
						bridge.emitResult("checkSession", { ok: false });
					},
				});
				return "";
			},
			getProfile: function () {
				bridge.api.getUserInfo({
					success: function (res) {
						bridge.emitResult("profile", res && res.userInfo ? res.userInfo : {});
					},
					fail: function (err) {
						bridge.emitResult("profile", { error: failMessage(err) });
					},
				});
				return "";
			},
			setStorage: function (args) {
				bridge.api.setStorageSync(args.key, args.value);
				return "";
			},
			getStorage: function (args) {
				const value = bridge.api.getStorageSync(args.key);
				return value == null ? "" : text(value);
			},
			removeStorage: function (args) {
				bridge.api.removeStorageSync(args.key);
				return "";
			},
			clearStorage: function () {
				bridge.api.clearStorageSync();
				return "";
			},
			showRewardedAd: function (args) {
				const adUnitId = args.adUnitId || "";
				// WeChat and Douyin return the same ad again, so a second listener would reward twice.
				// TikTok needs a new ad each time.
				let ad = bridge._ads[adUnitId];
				if (!ad || bridge.provider === "tiktok") {
					ad = bridge.api.createRewardedVideoAd({ adUnitId: adUnitId });
					bridge._ads[adUnitId] = ad;
					if (ad.onClose) {
						ad.onClose(function (res) {
							bridge.emitResult("rewarded", { isEnded: !res || res.isEnded !== false });
						});
					}
					if (ad.onError) {
						// The failed show() below tells the game. Without a listener, some hosts report an error.
						ad.onError(function () {});
					}
				}
				const show = function () {
					return Promise.resolve(ad.show());
				};
				show().catch(function (err) {
					if (typeof ad.load !== "function") {
						throw err;
					}
					return Promise.resolve(ad.load()).then(show);
				}).catch(function (err) {
					bridge.emitResult("rewarded", { isEnded: false, error: failMessage(err) });
				});
				return "";
			},
			share: function (args) {
				bridge.api.shareAppMessage({
					title: args.title || "",
					imageUrl: args.imageUrl || "",
					query: args.query || "",
				});
				return "";
			},
			setClipboard: function (args) {
				bridge.api.setClipboardData({ data: args.text || "" });
				return "";
			},
			getClipboard: function () {
				if (typeof bridge.api.getClipboardData !== "function") {
					return "";
				}
				bridge.api.getClipboardData({
					success: function (res) {
						bridge.emitResult("clipboard", res && res.data ? res.data : "");
					},
					fail: function () {
						bridge.emitResult("clipboard", "");
					},
				});
				return "";
			},
			showToast: function (args) {
				bridge.api.showToast({ title: args.message || "", icon: "none" });
				return "";
			},
			showModal: function (args) {
				bridge.api.showModal({ title: args.title || "", content: args.content || "" });
				return "";
			},
			getSystemInfo: function () {
				const info = typeof bridge.api.getSystemInfoSync === "function" ? bridge.api.getSystemInfoSync() : {};
				return JSON.stringify(info || {});
			},
			getLaunchInfo: function () {
				const info = typeof bridge.api.getLaunchOptionsSync === "function" ? bridge.api.getLaunchOptionsSync() : {};
				return JSON.stringify(info || {});
			},
			loadSubpackage: function (args) {
				const name = args.name || "engine";
				bridge.api.loadSubpackage({
					name: name,
					success: function () {
						bridge.emitResult("subpackage", { name: name, ok: true });
					},
					fail: function (err) {
						bridge.emitResult("subpackage", { name: name, ok: false, error: failMessage(err) });
					},
				});
				return "";
			},
			readHostFile: function (args) {
				const fs = bridge.api.getFileSystemManager();
				const data = fs.readFileSync(args.path);
				return bytesToBase64(data);
			},
			writeHostFile: function (args) {
				bridge.writeHostFile(args.path, args.data || "");
				return "";
			},
			playInnerAudio: function (args) {
				const audio = bridge.api.createInnerAudioContext();
				audio.src = args.path || "";
				audio.play();
				return "";
			},
			requestMidasPayment: function (args) {
				if (bridge.provider !== "wechat" || typeof bridge.api.requestMidasPayment !== "function") {
					return JSON.stringify({ ok: false, error: "Not on this host" });
				}
				bridge.pay("requestMidasPayment", args);
				return "";
			},
			requestGamePayment: function (args) {
				// Douyin has one call for Android and another one for iOS.
				const info = typeof bridge.api.getSystemInfoSync === "function" ? bridge.api.getSystemInfoSync() : {};
				const method = info && info.platform === "ios" ? "openAwemeCustomerService" : "requestGamePayment";
				if (bridge.provider !== "douyin" || typeof bridge.api[method] !== "function") {
					return JSON.stringify({ ok: false, error: "Not on this host" });
				}
				bridge.pay(method, args);
				return "";
			},
			checkRevisitReward: function () {
				if (!bridge.canUse("getRevisitMissionReward")) {
					bridge.emitResult("revisitReward", { canReceiveReward: false, rewardScene: "" });
					return "";
				}
				bridge.api.getRevisitMissionReward({
					success: function (res) {
						bridge.emitResult("revisitReward", {
							canReceiveReward: !!res && res.canReceiveReward === true,
							rewardScene: res && res.rewardScene ? res.rewardScene : "",
						});
					},
					fail: function (err) {
						bridge.emitResult("revisitReward", { canReceiveReward: false, rewardScene: "", error: failMessage(err) });
					},
				});
				return "";
			},
			reportRevisitReward: function () {
				if (bridge.canUse("reportMissionRewardGranted")) {
					bridge.api.reportMissionRewardGranted();
				}
				return "";
			},
		},
	};
	root.blaziumHostBridge = bridge;
})(typeof globalThis !== "undefined" ? globalThis : this);
)BLZ_EMBED_9f3a",
	R"BLZ_EMBED_9f3a(// Opens the keyboard of the platform for a text field of the game.
//
// The platform shows its own line above the keyboard, where the player sees and edits the text.
// The game gets the whole text after every change.
(function (root) {
	const MULTILINE = 1;
	const NUMBER = 2;
	// The platforms need a limit. This one stands for "no limit".
	const LONGEST = 65535;
	// How long the news about a closed keyboard can take, in milliseconds.
	const LATE = 1000;

	const keyboard = {
		_api: null,
		_isOpen: false,
		_isMultiline: false,
		_text: "",
		_closing: 0,
		_onText: null,
		_onEnter: null,

		open: function (api) {
			if (["showKeyboard", "hideKeyboard", "onKeyboardInput", "onKeyboardConfirm", "onKeyboardComplete"].every(function (name) {
				return typeof api[name] === "function";
			})) {
				keyboard._api = api;
			}
		},
		available: function () {
			return !!keyboard._api;
		},
		init: function (textCallback, enterCallback) {
			keyboard._onText = textCallback;
			keyboard._onEnter = enterCallback;
			keyboard._api.onKeyboardInput(function (event) {
				keyboard._change(event.value);
			});
			keyboard._api.onKeyboardConfirm(function (event) {
				keyboard._change(event.value);
				if (!keyboard._isMultiline) {
					// The game may empty the field now, so later news about the old text is not used.
					keyboard._close();
					keyboard._onEnter();
				}
			});
			// Douyin checks the text for forbidden words and gives the result at the end.
			keyboard._api.onKeyboardComplete(function (event) {
				const isOld = Date.now() < keyboard._closing;
				keyboard._closing = 0;
				if (isOld) {
					// This is about the field before.
					return;
				}
				keyboard._change(event.value);
				keyboard._isOpen = false;
			});
		},
		_close: function () {
			if (keyboard._isOpen) {
				keyboard._isOpen = false;
				keyboard._closing = Date.now() + LATE;
			}
		},
		_change: function (value) {
			const text = String(value === undefined || value === null ? "" : value);
			if (keyboard._isOpen && text !== keyboard._text) {
				keyboard._text = text;
				keyboard._onText(text, Array.from(text).length);
			}
		},
		show: function (text, type, maxLength) {
			keyboard._text = text;
			keyboard._isMultiline = type === MULTILINE;
			if (keyboard._isOpen) {
				if (typeof keyboard._api.updateKeyboard === "function") {
					keyboard._api.updateKeyboard({ value: text });
				}
				return;
			}
			keyboard._isOpen = true;
			keyboard._api.showKeyboard({
				defaultValue: text,
				maxLength: maxLength > 0 ? maxLength : LONGEST,
				multiple: keyboard._isMultiline,
				confirmHold: false,
				confirmType: "done",
				keyboardType: type === NUMBER ? "number" : "text",
				fail: function (err) {
					keyboard._isOpen = false;
					console.warn("The keyboard did not open.", String((err && err.errMsg) || err));
				},
			});
		},
		hide: function () {
			if (!keyboard._isOpen) {
				return;
			}
			keyboard._close();
			keyboard._api.hideKeyboard({ fail: function () {
				keyboard._closing = 0;
			} });
		},
	};
	root.BlaziumHostKeyboard = keyboard;
})(typeof globalThis !== "undefined" ? globalThis : this);
)BLZ_EMBED_9f3a",
	R"BLZ_EMBED_9f3a((function (root) {
	const loader = {
		PATHS: {
			js: "engine/blazium.js",
			wasm: "engine/blazium.wasm.br",
			pack: "engine/blazium.zip",
			executable: "engine/blazium",
		},
		lastCall: null,
		compilerFor: function (provider) {
			if (provider === "wechat") {
				return root.WXWebAssembly || null;
			}
			if (provider === "douyin" || provider === "tiktok") {
				return root.TTWebAssembly || null;
			}
			return null;
		},
		instantiateWasm: function (imports, onSuccess) {
			const provider = root.blaziumHostBridge ? root.blaziumHostBridge.provider : "";
			const compiler = loader.compilerFor(provider);
			const path = loader.PATHS.wasm;
			loader.lastCall = { provider: provider, path: path, argument: "path" };
			if (!compiler || typeof compiler.instantiate !== "function") {
				return Promise.reject(new Error("wasm compiler missing"));
			}
			if (typeof path !== "string") {
				return Promise.reject(new Error("wasm path must be a package path"));
			}
			return compiler.instantiate(path, imports || {}).then(function (result) {
				if (typeof onSuccess === "function") {
					onSuccess(result.instance, result.module);
				}
				return result;
			}, function (err) {
				return Promise.reject(err);
			});
		},
		loadSubpackage: function (api, name) {
			if (!api || typeof api.loadSubpackage !== "function") {
				return Promise.resolve();
			}
			return new Promise(function (resolve, reject) {
				api.loadSubpackage({
					name: name,
					success: function () {
						resolve();
					},
					fail: function (err) {
						reject(err || new Error("subpackage failed"));
					},
				});
			});
		},
		start: async function (options) {
			options = options || {};
			const selected = root.BlaziumHostRuntime.select(options.provider || "");
			if (!selected.api) {
				throw new Error("host api missing");
			}
			root.blaziumHostBridge.useProvider(selected.name);
			await root.BlaziumHostAdapter.install(selected.api);
			if (root.BlaziumHostFetch) {
				root.BlaziumHostFetch.install(selected.api);
			}
			if (root.BlaziumHostNetwork) {
				root.BlaziumHostNetwork.install(selected.api);
			}
			if (root.BlaziumHostAudio) {
				await root.BlaziumHostAudio.install(selected.api, selected.name);
			}
			if (root.BlaziumHostKeyboard) {
				root.BlaziumHostKeyboard.open(selected.api);
			}
			if (root.BlaziumHostStorage) {
				root.BlaziumHostStorage.open(selected.api);
			}
			// The engine script expects the usual name. The platforms only have their own.
			const compiler = loader.compilerFor(selected.name);
			if (typeof root.WebAssembly === "undefined" && compiler) {
				root.WebAssembly = compiler;
			}
			await loader.loadSubpackage(selected.api, "engine");
			if (typeof root.BlaziumEngine === "undefined") {
				throw new Error("BlaziumEngine missing");
			}
			const engine = new root.BlaziumEngine({
				executable: loader.PATHS.executable,
				mainPack: loader.PATHS.pack,
				canvasResizePolicy: 2,
				focusCanvas: false,
			});
			root.blaziumHostBridge.engine = engine;
			await Promise.all([
				engine.init(loader.PATHS.executable),
				engine.preloadFile(loader.PATHS.pack, loader.PATHS.pack),
			]);
			await engine.start({ args: ["--main-pack", loader.PATHS.pack] });
			return engine;
		},
	};
	root.BlaziumHostLoader = loader;
})(typeof globalThis !== "undefined" ? globalThis : this);
)BLZ_EMBED_9f3a",
	R"BLZ_EMBED_9f3a(// Connects the engine's HTTPRequest and WebSocket to the network of the platform.
//
// The platforms only reach servers whose address is registered with them first, and only with
// https:// and wss://. Without that they answer with an error, which the game gets as usual.
(function (root) {
	// The platform has already unpacked and joined the data that these describe.
	const TRANSFER_HEADERS = ["content-encoding", "content-length", "transfer-encoding"];

	// WebSocketPeer needs both for text. The rules are the ones of the web standard.
	function defineText() {
		if (typeof root.TextEncoder === "undefined") {
			root.TextEncoder = function TextEncoder() {};
			root.TextEncoder.prototype.encode = function (value) {
				const bytes = [];
				for (const letter of String(value === undefined ? "" : value)) {
					let code = letter.codePointAt(0);
					if (code >= 0xd800 && code <= 0xdfff) {
						code = 0xfffd;
					}
					if (code < 0x80) {
						bytes.push(code);
					} else if (code < 0x800) {
						bytes.push(0xc0 | (code >> 6), 0x80 | (code & 63));
					} else if (code < 0x10000) {
						bytes.push(0xe0 | (code >> 12), 0x80 | ((code >> 6) & 63), 0x80 | (code & 63));
					} else {
						bytes.push(0xf0 | (code >> 18), 0x80 | ((code >> 12) & 63), 0x80 | ((code >> 6) & 63), 0x80 | (code & 63));
					}
				}
				return new Uint8Array(bytes);
			};
		}
		if (typeof root.TextDecoder === "undefined") {
			root.TextDecoder = function TextDecoder(label, options) {
				const name = String(label || "utf-8").toLowerCase();
				if (["utf-8", "utf8", "utf-16le", "utf-16"].indexOf(name) < 0) {
					throw new RangeError(`The encoding ${label} is not supported.`);
				}
				this.wide = name.indexOf("16") >= 0;
				this.ignoreBOM = !!(options && options.ignoreBOM);
			};
			root.TextDecoder.prototype.decode = function (data) {
				const bytes = toBytes(data);
				const codes = this.wide ? readWide(bytes) : readBytes(bytes);
				let text = "";
				for (let i = !this.ignoreBOM && codes[0] === 0xfeff ? 1 : 0; i < codes.length; i += 4096) {
					text += String.fromCodePoint.apply(null, codes.slice(i, i + 4096));
				}
				return text;
			};
		}
	}
	function readWide(bytes) {
		const codes = [];
		for (let i = 0; i + 1 < bytes.length; i += 2) {
			codes.push(bytes[i] | (bytes[i + 1] << 8));
		}
		return codes;
	}
	function readBytes(bytes) {
		const codes = [];
		let code = 0;
		let needed = 0;
		let lower = 0x80;
		let upper = 0xbf;
		for (let i = 0; i < bytes.length; i++) {
			const byte = bytes[i];
			if (needed > 0) {
				if (byte < lower || byte > upper) {
					// The letter before is not complete. This byte starts a new one.
					codes.push(0xfffd);
					needed = 0;
					i -= 1;
				} else {
					code = (code << 6) | (byte & 63);
					needed -= 1;
					if (needed === 0) {
						codes.push(code);
					}
				}
				lower = 0x80;
				upper = 0xbf;
			} else if (byte < 0x80) {
				codes.push(byte);
			} else if (byte >= 0xc2 && byte <= 0xdf) {
				needed = 1;
				code = byte & 31;
			} else if (byte >= 0xe0 && byte <= 0xef) {
				needed = 2;
				code = byte & 15;
				lower = byte === 0xe0 ? 0xa0 : 0x80;
				upper = byte === 0xed ? 0x9f : 0xbf;
			} else if (byte >= 0xf0 && byte <= 0xf4) {
				needed = 3;
				code = byte & 7;
				lower = byte === 0xf0 ? 0x90 : 0x80;
				upper = byte === 0xf4 ? 0x8f : 0xbf;
			} else {
				codes.push(0xfffd);
			}
		}
		if (needed > 0) {
			codes.push(0xfffd);
		}
		return codes;
	}

	function toBytes(data) {
		if (!data) {
			return new Uint8Array(0);
		}
		return ArrayBuffer.isView(data) ? new Uint8Array(data.buffer, data.byteOffset, data.byteLength) : new Uint8Array(data);
	}
	function toBuffer(data) {
		const bytes = toBytes(data);
		return bytes.buffer.slice(bytes.byteOffset, bytes.byteOffset + bytes.byteLength);
	}
	// The engine always writes the port. WeChat refuses an address with ":443", because the
	// registered address has none.
	function shortAddress(url) {
		return String(url).replace(/^(https|wss)(:\/\/[^/?#]*):443(?=[/?#]|$)/i, "$1$2").replace(/^(http|ws)(:\/\/[^/?#]*):80(?=[/?#]|$)/i, "$1$2");
	}
	function message(err, otherwise) {
		return String((err && (err.errMsg || err.message)) || otherwise);
	}
	// Text is sent as text, because not every platform documents binary data in a request.
	function toData(body) {
		const bytes = toBytes(body);
		const text = new root.TextDecoder("utf-8", { ignoreBOM: true }).decode(bytes);
		const again = new root.TextEncoder().encode(text);
		const same = again.length === bytes.length && again.every(function (value, i) {
			return value === bytes[i];
		});
		return same ? text : toBuffer(bytes);
	}

	function createResponse(result) {
		const headers = [];
		const given = result.header || result.headers || {};
		Object.keys(given).forEach(function (name) {
			if (TRANSFER_HEADERS.indexOf(name.toLowerCase()) < 0) {
				[].concat(given[name]).forEach(function (value) {
					headers.push([name.toLowerCase(), String(value)]);
				});
			}
		});
		let rest = typeof result.data === "string" ? new root.TextEncoder().encode(result.data) : toBytes(result.data);
		const data = rest;
		return {
			ok: result.statusCode >= 200 && result.statusCode < 300,
			status: result.statusCode,
			headers: {
				forEach: function (callback) {
					headers.forEach(function (header) {
						callback(header[1], header[0]);
					});
				},
			},
			body: {
				getReader: function () {
					return {
						read: function () {
							const value = rest;
							rest = null;
							return Promise.resolve(value && value.length ? { value: value, done: false } : { value: undefined, done: true });
						},
					};
				},
			},
			arrayBuffer: function () {
				return Promise.resolve(toBuffer(data));
			},
			abort: function () {},
		};
	}

	function request(api, url, options) {
		return new Promise(function (resolve, reject) {
			const header = {};
			[].concat(options.headers || []).forEach(function (pair) {
				header[pair[0]] = pair[1];
			});
			const call = {
				url: shortAddress(url),
				method: options.method || "GET",
				header: header,
				dataType: "text",
				responseType: "arraybuffer",
				success: function (result) {
					resolve(createResponse(result));
				},
				fail: function (err) {
					reject(new Error(message(err, "The request failed.")));
				},
			};
			if (options.body && options.body.byteLength) {
				call.data = toData(options.body);
			}
			api.request(call);
		});
	}

	function defineSocket(api) {
		const CONNECTING = 0;
		const OPEN = 1;
		const CLOSING = 2;
		const CLOSED = 3;
		function Socket(url, protocols) {
			const socket = this;
			const wanted = [].concat(protocols || []);
			socket.url = shortAddress(url);
			socket.protocol = "";
			socket.readyState = CONNECTING;
			socket.bufferedAmount = 0;
			socket.binaryType = "arraybuffer";
			socket.onopen = null;
			socket.onmessage = null;
			socket.onerror = null;
			socket.onclose = null;

			function emit(name, event) {
				if (socket[name]) {
					socket[name](Object.assign({ type: name.slice(2), target: socket }, event));
				}
			}
			function finish(code, reason) {
				if (socket.readyState !== CLOSED) {
					socket.readyState = CLOSED;
					emit("onclose", { code: code, reason: reason, wasClean: code !== 1006 });
				}
			}
			// A browser always reports the end after an error.
			function failed(err) {
				if (socket.readyState === CLOSED) {
					return;
				}
				console.error(message(err, "The connection failed."));
				emit("onerror", {});
				if (socket.readyState === OPEN) {
					setTimeout(finish, 1000, 1006, "");
				} else {
					finish(1006, "");
				}
			}
			const call = { url: socket.url, fail: function (err) {
				// Not before the engine has set its callbacks.
				setTimeout(failed, 0, err);
			} };
			if (wanted.length) {
				call.protocols = wanted;
			}
			const task = api.connectSocket(call);
			if (!task) {
				throw new Error("The platform gave no connection.");
			}
			task.onOpen(function (result) {
				const header = result && result.header;
				const name = Object.keys(header || {}).find(function (key) {
					return key.toLowerCase() === "sec-websocket-protocol";
				});
				if (name) {
					socket.protocol = String(header[name]);
				} else if (!header && wanted.length === 1) {
					socket.protocol = wanted[0];
				}
				if (socket.readyState === CONNECTING) {
					socket.readyState = OPEN;
					emit("onopen", {});
				}
			});
			task.onMessage(function (result) {
				const data = result.data;
				emit("onmessage", { data: typeof data === "string" ? data : toBuffer(data) });
			});
			task.onError(failed);
			task.onClose(function (result) {
				const code = result && result.code;
				finish(code === undefined ? 1006 : code, String((result && result.reason) || ""));
			});

			socket.send = function (data) {
				const isText = typeof data === "string";
				const size = isText ? data.length : data.byteLength;
				socket.bufferedAmount += size;
				task.send({
					data: isText ? data : toBuffer(data),
					complete: function () {
						socket.bufferedAmount -= size;
					},
				});
			};
			socket.close = function (code, reason) {
				if (socket.readyState >= CLOSING) {
					return;
				}
				socket.readyState = CLOSING;
				const options = { code: code === undefined ? 1000 : code, fail: function () {
					finish(1006, "");
				} };
				if (reason) {
					options.reason = reason;
				}
				task.close(options);
			};
		}
		[Socket, Socket.prototype].forEach(function (target) {
			Object.assign(target, { CONNECTING: CONNECTING, OPEN: OPEN, CLOSING: CLOSING, CLOSED: CLOSED });
		});
		root.WebSocket = Socket;
	}

	defineText();
	root.BlaziumHostNetwork = {
		// Has to run after the file functions, because it passes other addresses on to them.
		install: function (api) {
			const readFile = root.fetch;
			if (typeof api.request === "function") {
				root.fetch = function (url, options) {
					return /^https?:\/\//i.test(String(url)) ? request(api, url, options || {}) : readFile(url, options);
				};
			}
			if (typeof api.connectSocket === "function") {
				defineSocket(api);
			}
		},
	};
})(typeof globalThis !== "undefined" ? globalThis : this);
)BLZ_EMBED_9f3a",
	R"BLZ_EMBED_9f3a((function (root) {
	function present(value) {
		return typeof value !== "undefined" && value !== null;
	}
	const providers = {
		wechat: function () {
			return present(root.wx) ? root.wx : null;
		},
		douyin: function () {
			return present(root.tt) ? root.tt : null;
		},
		tiktok: function () {
			return root.TTMinis && root.TTMinis.game ? root.TTMinis.game : null;
		},
	};
	function select(name) {
		if (name && providers[name]) {
			return { name: name, api: providers[name]() };
		}
		const order = ["wechat", "douyin", "tiktok"];
		for (let i = 0; i < order.length; i++) {
			const api = providers[order[i]]();
			if (api) {
				return { name: order[i], api: api };
			}
		}
		return { name: "", api: null };
	}
	root.BlaziumHostRuntime = {
		providers: providers,
		select: select,
	};
})(typeof globalThis !== "undefined" ? globalThis : this);
)BLZ_EMBED_9f3a",
	R"BLZ_EMBED_9f3a(// Keeps the files of "user://" in the storage of the platform, so they are there again at the
// next start.
//
// Each file of the game is one file of the platform. An index says which is which. There are two
// indexes, written in turn, and a changed file gets a new name first. So a write that is cut off,
// for example because the player closes the app, leaves the last complete state readable.
//
// Only readFileSync() and writeFileSync() are required. Old versions of TikTok have no more.
(function (root) {
	const VERSION = 1;
	const PREFIX = "blazium-user-";
	const INDEXES = ["index-a.json", "index-b.json"];

	function userFolder(api) {
		let env = api.env;
		if ((!env || !env.USER_DATA_PATH) && typeof api.getEnvInfoSync === "function") {
			// Douyin replaces "env" with this call.
			const info = api.getEnvInfoSync() || {};
			env = info.USER_DATA_PATH ? info : info.common;
		}
		return env && env.USER_DATA_PATH ? String(env.USER_DATA_PATH).replace(/\/+$/, "") : "";
	}
	function toBytes(data) {
		return data instanceof Uint8Array ? data : new Uint8Array(data);
	}
	function sameList(a, b) {
		return a.length === b.length && a.every(function (item, i) {
			return item === b[i];
		});
	}
	function emptyState() {
		return { generation: 0, slot: 1, folders: [], files: {} };
	}

	const storage = {
		ready: false,
		_fs: null,
		_folder: "",
		_state: emptyState(),
		_save: null,

		// Returns false if the platform has no place for files.
		open: function (api) {
			storage.ready = false;
			storage._state = emptyState();
			const fs = api && typeof api.getFileSystemManager === "function" ? api.getFileSystemManager() : null;
			if (!fs || typeof fs.readFileSync !== "function" || typeof fs.writeFileSync !== "function") {
				return false;
			}
			storage._folder = userFolder(api);
			storage._fs = fs;
			storage.ready = storage._folder !== "";
			return storage.ready;
		},
		_path: function (name) {
			return `${storage._folder}/${PREFIX}${name}`;
		},
		_exists: function (name) {
			try {
				storage._fs.accessSync(storage._path(name));
				return true;
			} catch (err) {
				return false;
			}
		},
		_readIndex: function (slot) {
			let text = "";
			try {
				text = storage._fs.readFileSync(storage._path(INDEXES[slot]), "utf8");
			} catch (err) {
				if (typeof storage._fs.accessSync === "function" && storage._exists(INDEXES[slot])) {
					// Starting empty would overwrite what the player has.
					throw err;
				}
				return null;
			}
			try {
				const index = JSON.parse(text);
				if (index.version !== VERSION) {
					return null;
				}
				const state = { generation: index.generation, slot: slot, folders: index.folders, files: {} };
				index.files.forEach(function (file) {
					state.files[file.path] = file;
				});
				return state;
			} catch (err) {
				// Cut off while it was written. The other index is complete.
				return null;
			}
		},
		// Returns the folders and files of the last complete state.
		load: function () {
			const found = [storage._readIndex(0), storage._readIndex(1)].filter(Boolean);
			found.sort(function (a, b) {
				return b.generation - a.generation;
			});
			storage._state = found[0] || emptyState();
			const files = [];
			Object.keys(storage._state.files).forEach(function (path) {
				const file = storage._state.files[path];
				let data = new Uint8Array(0);
				if (file.size > 0) {
					try {
						data = toBytes(storage._fs.readFileSync(storage._path(file.name)));
					} catch (err) {
						data = null;
					}
				}
				if (!data || data.length !== file.size) {
					// It stays in the index, so a later start can still find it.
					file.unread = true;
					console.error(`The saved file ${path} could not be read.`);
					return;
				}
				files.push({ path: path, time: file.time, data: data });
			});
			return { folders: storage._state.folders, files: files };
		},
		// Writes what changed. "tree" has folders, and files with path, size, time and read().
		save: function (tree) {
			const old = storage._state;
			const next = {};
			const used = {};
			const retired = [];
			let changed = !sameList(tree.folders, old.folders);
			Object.keys(old.files).forEach(function (path) {
				used[old.files[path].name] = true;
			});
			function freeName() {
				let number = 0;
				while (used[`${number}.bin`]) {
					number += 1;
				}
				used[`${number}.bin`] = true;
				return `${number}.bin`;
			}
			tree.files.forEach(function (file) {
				const before = old.files[file.path];
				if (before && !before.unread && before.size === file.size && before.time === file.time) {
					next[file.path] = before;
					return;
				}
				changed = true;
				const data = file.read();
				// The platforms refuse to write an empty file.
				const name = data.length ? freeName() : "";
				if (name) {
					storage._fs.writeFileSync(storage._path(name), data.buffer.slice(data.byteOffset, data.byteOffset + data.byteLength));
				}
				next[file.path] = { path: file.path, name: name, size: data.length, time: file.time };
				if (before && before.name) {
					retired.push(before.name);
				}
			});
			Object.keys(old.files).forEach(function (path) {
				const before = old.files[path];
				if (next[path]) {
					return;
				}
				if (before.unread) {
					next[path] = before;
					return;
				}
				changed = true;
				if (before.name) {
					retired.push(before.name);
				}
			});
			if (!changed) {
				return;
			}
			const state = { generation: old.generation + 1, slot: 1 - old.slot, folders: tree.folders, files: next };
			storage._fs.writeFileSync(storage._path(INDEXES[state.slot]), JSON.stringify({
				version: VERSION,
				generation: state.generation,
				folders: state.folders,
				files: Object.keys(next).map(function (path) {
					const file = next[path];
					return { path: path, name: file.name, size: file.size, time: file.time };
				}),
			}), "utf8");
			storage._state = state;
			if (typeof storage._fs.unlinkSync === "function") {
				retired.forEach(function (name) {
					try {
						storage._fs.unlinkSync(storage._path(name));
					} catch (err) {
						// The name is free, so the next changed file replaces it.
					}
				});
			}
		},
		// The engine gives the function that saves everything now.
		connect: function (save) {
			storage._save = save;
		},
		// The platform may stop the game right after it goes to the background.
		flush: function () {
			if (storage.ready && storage._save) {
				storage._save();
			}
		},
	};
	root.BlaziumHostStorage = storage;
})(typeof globalThis !== "undefined" ? globalThis : this);
)BLZ_EMBED_9f3a",
	R"BLZ_EMBED_9f3a(/* Blazium host entry. */
)BLZ_EMBED_9f3a",
};
