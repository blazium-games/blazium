// Opens the keyboard of the platform for a text field of the game.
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
