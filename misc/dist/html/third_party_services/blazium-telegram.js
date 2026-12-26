(function (root) {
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
