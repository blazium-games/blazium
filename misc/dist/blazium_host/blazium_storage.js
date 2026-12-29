// Keeps the files of "user://" in the storage of the platform, so they are there again at the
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
