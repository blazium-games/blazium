(function (root) {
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
