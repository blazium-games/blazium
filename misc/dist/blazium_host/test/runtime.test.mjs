import assert from "node:assert/strict";
import fs from "node:fs";
import path from "node:path";
import vm from "node:vm";
import { fileURLToPath } from "node:url";

const here = path.dirname(fileURLToPath(import.meta.url));
const rootDir = path.resolve(here, "..");

function loadRuntime() {
	const context = vm.createContext({
		console,
		setTimeout,
		clearTimeout,
		Date,
		Promise,
		JSON,
		Uint8Array,
		ArrayBuffer,
		Float32Array,
		TextEncoder,
		btoa: (value) => Buffer.from(value, "binary").toString("base64"),
		atob: (value) => Buffer.from(value, "base64").toString("binary"),
	});
	context.globalThis = context;
	const files = [
		"blazium_adapter.js",
		"blazium_fetch.js",
		"blazium_runtime.js",
		"blazium_host.js",
		"blazium_loader.js",
	];
	for (const file of files) {
		const source = fs.readFileSync(path.join(rootDir, file), "utf8");
		vm.runInContext(source, context, { filename: file });
	}
	return context;
}

const runtimeFiles = [
	"blazium_adapter.js",
	"blazium_fetch.js",
	"blazium_runtime.js",
	"blazium_host.js",
	"blazium_loader.js",
	"tiktok_entry.js",
];
for (const file of runtimeFiles) {
	const source = fs.readFileSync(path.join(rootDir, file), "utf8");
	assert.equal(source.includes("eval("), false, `${file} contains eval(`);
}

const tiktokEntry = fs.readFileSync(path.join(rootDir, "tiktok_entry.js"), "utf8");
assert.ok(tiktokEntry.trim().length > 0);
assert.ok(tiktokEntry.includes("/*"));

const ctx = loadRuntime();
assert.equal(ctx.BlaziumHostAdapter.installed, true);
// There is no pretend canvas. The real one comes from the platform.
assert.equal(ctx.document.getElementById("canvas"), null);
// Without a sound context the engine uses its silent driver.
assert.equal(typeof ctx.AudioContext, "undefined");

const handshake = ctx.blaziumHostBridge.handshake();
assert.equal(handshake.abi, 1);
assert.equal(handshake.brand, "blazium-host-bridge");

assert.equal(ctx.BlaziumHostLoader.PATHS.executable, "engine/blazium");
assert.equal(ctx.BlaziumHostLoader.PATHS.wasm, "engine/blazium.wasm.br");
assert.equal(ctx.BlaziumHostLoader.PATHS.pack, "engine/blazium.zip");
assert.equal(ctx.BlaziumHostLoader.PATHS.js, "engine/blazium.js");

ctx.wx = { name: "wx" };
ctx.tt = { name: "tt" };
ctx.TTMinis = { game: { name: "ttminis" } };
assert.equal(ctx.BlaziumHostRuntime.select("tiktok").api.name, "ttminis");
assert.equal(ctx.BlaziumHostRuntime.select("douyin").api.name, "tt");
assert.equal(ctx.BlaziumHostRuntime.select("wechat").api.name, "wx");
assert.equal(ctx.blaziumHostBridge.useProvider("tiktok"), true);
assert.equal(ctx.blaziumHostBridge.provider, "tiktok");
assert.equal(ctx.blaziumHostBridge.api.name, "ttminis");

ctx.WXWebAssembly = {
	instantiate(filePath) {
		assert.equal(typeof filePath, "string");
		assert.equal(filePath, "engine/blazium.wasm.br");
		return Promise.resolve({ instance: { exports: {} }, module: { provider: "wechat" } });
	},
};
ctx.TTWebAssembly = {
	instantiate(filePath) {
		assert.equal(typeof filePath, "string");
		return Promise.resolve({ instance: { exports: {} }, module: { provider: "tt", path: filePath } });
	},
};
ctx.blaziumHostBridge.useProvider("wechat");
const wechatResult = await ctx.BlaziumHostLoader.instantiateWasm({}, () => {});
assert.equal(wechatResult.module.provider, "wechat");
assert.equal(ctx.BlaziumHostLoader.lastCall.provider, "wechat");
assert.equal(ctx.BlaziumHostLoader.lastCall.argument, "path");

ctx.blaziumHostBridge.useProvider("douyin");
const douyinResult = await ctx.BlaziumHostLoader.instantiateWasm({}, () => {});
assert.equal(douyinResult.module.provider, "tt");

ctx.blaziumHostBridge.useProvider("tiktok");
const tiktokResult = await ctx.BlaziumHostLoader.instantiateWasm({}, () => {});
assert.equal(tiktokResult.module.path, "engine/blazium.wasm.br");
assert.equal(ctx.BlaziumHostLoader.compilerFor("tiktok"), ctx.TTWebAssembly);
assert.equal(ctx.BlaziumHostLoader.compilerFor("wechat"), ctx.WXWebAssembly);

const reads = [];
const screen = { width: 1, height: 1, getContext: (type, options) => ({ type, options }) };
let touch = null;
ctx.wx = {
	name: "wx",
	createCanvas() {
		return screen;
	},
	getSystemInfoSync() {
		return { windowWidth: 400, windowHeight: 200, pixelRatio: 2 };
	},
	onTouchStart(callback) {
		touch = callback;
	},
	getFileSystemManager() {
		return {
			readFile(options) {
				reads.push(options.filePath);
				options.success({ data: new Uint8Array([1, 2, 3]) });
			},
			readFileSync() {
				return new Uint8Array([4]);
			},
		};
	},
	loadSubpackage(options) {
		assert.equal(options.name, "engine");
		options.success();
	},
};
ctx.tt = null;
ctx.TTMinis = null;
const dirs = [];
const preloaded = [];
let startOptions = null;
ctx.BlaziumEngine = function BlaziumEngine(config) {
	this.config = config;
	this.init = async () => {};
	this.preloadFile = async (file, target) => {
		preloaded.push([file, target]);
	};
	this.start = async (options) => {
		startOptions = options;
	};
	this.ensureFSDirectory = (dir) => {
		dirs.push(dir);
	};
	this.copyToFS = () => {};
};
await ctx.BlaziumHostLoader.start({ provider: "wechat" });
assert.equal(ctx.blaziumHostBridge.engine.config.executable, "engine/blazium");
assert.equal(ctx.blaziumHostBridge.engine.config.mainPack, "engine/blazium.zip");
assert.deepEqual(dirs, ["/userfs"]);
assert.equal(ctx.BlaziumHostFetch.installed, true);
// The engine gets the game, and the canvas of the platform.
assert.deepEqual(preloaded, [["engine/blazium.zip", "engine/blazium.zip"]]);
assert.deepEqual(Array.from(startOptions.args), ["--main-pack", "engine/blazium.zip"]);
assert.equal(ctx.document.getElementById("canvas"), screen);
assert.equal(ctx.document.getElementsByTagName("canvas")[0], screen);
assert.equal(vm.runInContext("document.querySelector('#canvas') instanceof HTMLCanvasElement", ctx), true);
assert.equal(vm.runInContext("({}) instanceof HTMLCanvasElement", ctx), false);
assert.deepEqual([ctx.innerWidth, ctx.innerHeight, ctx.devicePixelRatio], [400, 200, 2]);
assert.equal(screen.getContext("webgl2").options.antialias, false);
const touched = [];
screen.addEventListener("touchstart", (event) => touched.push(event.changedTouches[0].clientX));
touch({ touches: [], changedTouches: [{ identifier: 0, clientX: 12, clientY: 3 }] });
assert.deepEqual(touched, [12]);
const random = ctx.crypto.getRandomValues(new Uint8Array(32));
assert.ok(random.some((value) => value !== 0));

// The platform reads the WebAssembly file itself. Other files come from the package.
assert.equal((await (await ctx.fetch("engine/blazium.wasm")).arrayBuffer()).byteLength, 0);
assert.deepEqual(reads, []);
const response = await ctx.fetch("engine/blazium.zip");
assert.deepEqual(reads, ["engine/blazium.zip"]);
const bytes = new Uint8Array(await response.arrayBuffer());
assert.deepEqual(Array.from(bytes), [1, 2, 3]);

const settle = () => new Promise((resolve) => setTimeout(resolve, 5));
// A rewarded ad. WeChat and Douyin return the same object for the same ad unit.
function makeAd(shows) {
	const close = [];
	return {
		close,
		loads: 0,
		show() {
			return shows.shift() ? Promise.resolve() : Promise.reject(new Error("no ad"));
		},
		load() {
			this.loads++;
			return Promise.resolve();
		},
		onClose(callback) {
			close.push(callback);
		},
		onError() {},
	};
}
async function playAd(provider, ads) {
	const page = loadRuntime();
	const results = [];
	const api = { createRewardedVideoAd: () => ads.length > 1 ? ads.shift() : ads[0] };
	page.wx = provider === "wechat" ? api : null;
	page.TTMinis = provider === "tiktok" ? { game: api } : null;
	page.blaziumHostBridge.useProvider(provider);
	page.blaziumHostBridge.bind("result", (json) => results.push(JSON.parse(json)));
	return { results, show: () => page.blaziumHostBridge.call(provider, "showRewardedAd", '{"adUnitId":"a"}') };
}

const shared = makeAd([true, true]);
const twice = await playAd("wechat", [shared]);
twice.show();
await settle();
twice.show();
await settle();
shared.close.forEach((callback) => callback({ isEnded: true }));
assert.equal(twice.results.length, 1, "one watched ad gives one reward");

const retried = makeAd([false, true]);
const retry = await playAd("wechat", [retried]);
retry.show();
await settle();
assert.equal(retried.loads, 1);
assert.deepEqual(retry.results, []);

const empty = await playAd("wechat", [makeAd([false, false])]);
empty.show();
await settle();
assert.deepEqual(empty.results, [{ method: "rewarded", payload: { isEnded: false, error: "no ad" } }]);

const first = makeAd([true]);
const second = makeAd([true]);
const tiktokAds = await playAd("tiktok", [first, second]);
tiktokAds.show();
tiktokAds.show();
await settle();
assert.equal(first.close.length + second.close.length, 2, "TikTok gets a new ad each time");

for (const [platform, method] of [["android", "requestGamePayment"], ["ios", "openAwemeCustomerService"]]) {
	const page = loadRuntime();
	const results = [];
	const paid = [];
	page.tt = { getSystemInfoSync: () => ({ platform }) };
	page.tt[method] = (options) => {
		paid.push(options.orderAmount);
		options.success();
		options.fail({ errMsg: "cancelled", errCode: -2 });
	};
	page.blaziumHostBridge.useProvider("douyin");
	page.blaziumHostBridge.bind("result", (json) => results.push(JSON.parse(json).payload));
	page.blaziumHostBridge.call("douyin", "requestGamePayment", '{"orderAmount":10}');
	assert.deepEqual(paid, [10]);
	assert.deepEqual(results, [{ ok: true }, { ok: false, error: "cancelled", code: -2 }]);
}

for (const supported of [true, false]) {
	const page = loadRuntime();
	const results = [];
	let reported = 0;
	page.TTMinis = {
		game: {
			canIUse: () => supported,
			getRevisitMissionReward: (options) => options.success({ canReceiveReward: true, rewardScene: "ADD_TO_DESKTOP" }),
			reportMissionRewardGranted: () => reported++,
		},
	};
	page.blaziumHostBridge.useProvider("tiktok");
	page.blaziumHostBridge.bind("result", (json) => results.push(JSON.parse(json).payload));
	page.blaziumHostBridge.call("tiktok", "checkRevisitReward", "");
	page.blaziumHostBridge.call("tiktok", "reportRevisitReward", "");
	assert.deepEqual(results, [{ canReceiveReward: supported, rewardScene: supported ? "ADD_TO_DESKTOP" : "" }]);
	assert.equal(reported, supported ? 1 : 0);
}

// A host runs game.js of the package folder. The exported folder must reach the engine that way,
// so this part uses the file that the exporter writes and no engine from the test itself.
const exporter = fs.readFileSync(path.resolve(rootDir, "../../../platform/web/export/export_platform_host.cpp"), "utf8");
const entryMatch = exporter.match(/root\.path_join\("engine\/game\.js"\), "((?:[^"\\]|\\.)*)"/);
assert.ok(entryMatch, "the exporter writes no engine/game.js");
const packageFiles = {
	"engine/game.js": JSON.parse(`"${entryMatch[1]}"`),
	"engine/blazium.js": `const Engine = function (config) { this.config = config; };
Engine.prototype = { init: async () => {}, preloadFile: async () => {}, start: async () => {}, ensureFSDirectory: () => {}, copyToFS: () => {} };
if (typeof window !== "undefined") { window["BlaziumEngine"] = Engine; }`,
};
const host = loadRuntime();
host.window = host.window || host;
function runPackageFile(name) {
	assert.ok(name in packageFiles, `missing package file ${name}`);
	const wrapped = vm.runInContext(`(function (require) {${packageFiles[name]}\n})`, host, { filename: name });
	wrapped((target) => runPackageFile(path.posix.join(path.posix.dirname(name), target)));
}
host.wx = {
	createCanvas: () => ({ getContext: () => null }),
	getFileSystemManager: ctx.wx.getFileSystemManager,
	loadSubpackage(options) {
		runPackageFile(`${options.name}/game.js`);
		options.success();
	},
};
await host.BlaziumHostLoader.start({ provider: "wechat" });
assert.equal(host.blaziumHostBridge.engine.config.executable, "engine/blazium");

// The username comes from the Devvit Web context, without a message to the parent page.
const reddit = vm.createContext({ addEventListener() {}, devvit: { context: { username: "tester" } } });
reddit.globalThis = reddit;
reddit.BlaziumPortals = { handlers: {} };
vm.runInContext(fs.readFileSync(path.resolve(rootDir, "../html/third_party_services/blazium-reddit.js"), "utf8"), reddit);
assert.equal(reddit.BlaziumPortals.handlers.reddit.getUsername(), "tester");
reddit.devvit = undefined;
assert.equal(reddit.BlaziumPortals.handlers.reddit.getUsername(), "");

console.log("blazium host runtime tests passed");
