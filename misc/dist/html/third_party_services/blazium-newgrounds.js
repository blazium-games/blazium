(function (root) {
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
