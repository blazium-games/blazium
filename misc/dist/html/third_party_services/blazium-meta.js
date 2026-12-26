(function (root) {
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
