// Exports a small game for the browser and checks the performance data that it sends.
// Everything goes to a receiver on this computer.
// It also presses the Back button of an LG and of a Samsung TV remote.
//
//   npm install --no-save playwright-core
//   node start.test.mjs <editor> <web template .zip, built with analytics=yes threads=no>
//
// Needs Google Chrome. It takes about three minutes, because the engine
// sends its measurements only every two minutes.
import assert from "node:assert/strict";
import { spawnSync } from "node:child_process";
import fs from "node:fs";
import http from "node:http";
import os from "node:os";
import path from "node:path";
import { fileURLToPath } from "node:url";
import { chromium } from "playwright-core";

const here = path.dirname(fileURLToPath(import.meta.url));
const [editor, template] = process.argv.slice(2).map((file) => path.resolve(file));
const work = fs.mkdtempSync(path.join(os.tmpdir(), "web-analytics-"));
const page = path.join(work, "page");
const types = { ".html": "text/html", ".js": "text/javascript", ".wasm": "application/wasm" };

// Every request that is not for the page itself comes from the engine.
const received = [];
const log = [];
let stage = "before the choice";
let declinedAt = Infinity;
const server = http.createServer((request, response) => {
	const { pathname } = new URL(request.url, "http://x");
	if (request.method === "GET" && !pathname.startsWith("/api/")) {
		const file = path.join(page, pathname === "/" ? "index.html" : path.basename(pathname));
		if (!fs.existsSync(file)) {
			response.writeHead(404);
			response.end();
			return;
		}
		response.writeHead(200, { "content-type": types[path.extname(file)] || "application/octet-stream" });
		fs.createReadStream(file).pipe(response);
		return;
	}
	let text = "";
	request.on("data", (part) => {
		text += part;
	});
	request.on("end", () => {
		const body = JSON.parse(text || "{}");
		received.push({ pathname, stage, at: Date.now(), body });
		const count = (body.events || body.windows || body.errors || []).length;
		response.writeHead(202, { "content-type": "application/json" });
		response.end(JSON.stringify({ ok: true, count, inserted: count, rejected: [] }));
	});
}).listen(0, "127.0.0.1");
await new Promise((resolve) => {
	server.once("listening", resolve);
});
const address = `http://127.0.0.1:${server.address().port}`;

const project = path.join(work, "game");
fs.cpSync(path.join(here, "game"), project, { recursive: true });
for (const [file, from, to] of [["export_presets.cfg", "TEMPLATE", template.replaceAll("\\", "/")], ["project.godot", "ADDRESS", address]]) {
	const target = path.join(project, file);
	fs.writeFileSync(target, fs.readFileSync(target, "utf8").replaceAll(from, to));
}
fs.mkdirSync(page);

// Values of the engine's own monitors, printed by the game.
const drawn = {};
// Keys that reached the game: whether it is the Back key, and whether it is pressed.
const keys = [];
let browser = null;
let failed = false;
try {
	spawnSync(editor, ["--headless", "--path", project, "--import"], { timeout: 300000 });
	const result = spawnSync(editor, ["--headless", "--path", project, "--export-release", "Web", path.join(page, "index.html")], { encoding: "utf8", timeout: 600000 });
	assert.equal(result.status, 0, `the export ended with ${result.status}:\n${result.stdout}\n${result.stderr}`);

	browser = await chromium.launch({
		channel: "chrome",
		args: ["--use-gl=angle", "--use-angle=swiftshader", "--enable-unsafe-swiftshader", "--ignore-gpu-blocklist"],
	});
	const tab = await browser.newPage({ viewport: { width: 640, height: 360 } });
	const remote = await tab.context().newCDPSession(tab);
	const pressBack = async () => {
		await tab.focus("canvas");
		for (const windowsVirtualKeyCode of [461, 10009]) {
			await remote.send("Input.dispatchKeyEvent", { type: "rawKeyDown", windowsVirtualKeyCode });
			await remote.send("Input.dispatchKeyEvent", { type: "keyUp", windowsVirtualKeyCode });
		}
	};
	const end = new Promise((resolve) => {
		tab.on("pageerror", (error) => log.push(`error: ${error.message}`));
		tab.on("console", (message) => {
			const line = message.text();
			log.push(`${message.type()}: ${line}`);
			if (line.includes("WEB-TEST drawn ")) {
				Object.assign(drawn, JSON.parse(line.split("WEB-TEST drawn ")[1]));
			} else if (line.includes("WEB-TEST started")) {
				pressBack().catch((error) => log.push(`error: ${error.message}`));
			} else if (line.includes("WEB-TEST key ")) {
				keys.push(line.split("WEB-TEST key ")[1].trim());
			} else if (line.includes("WEB-TEST agreed")) {
				stage = "after a yes";
			} else if (line.includes("WEB-TEST declined")) {
				stage = "after a no";
				declinedAt = Date.now();
			} else if (line.includes("WEB-TEST end")) {
				resolve("end");
			}
		});
	});
	await tab.goto(`${address}/`);
	const outcome = await Promise.race([end, new Promise((resolve) => {
		setTimeout(resolve, 400000, "the game did not reach its end");
	})]);
	assert.equal(outcome, "end");
	assert.deepEqual(keys, ["true true", "true false", "true true", "true false"], "Back on a TV remote did not reach the game");

	const of = (when) => received.filter((item) => item.stage === when);
	assert.deepEqual(of("before the choice"), [], "something was sent before the player chose");
	// A request can be on its way while the player says no.
	assert.deepEqual(of("after a no").filter((item) => item.at > declinedAt + 1000), [], "something was sent after a no");
	const windows = of("after a yes").filter((item) => item.pathname.endsWith("/metrics")).flatMap((item) => item.body.windows);
	const values = (name) => {
		const found = windows.filter((row) => row.name === name);
		assert.ok(found.length > 0, `${name} did not arrive`);
		return found;
	};
	for (const name of ["frame_time", "process_time", "render_cpu_time", "video_memory", "object_count"]) {
		assert.ok(values(name).some((row) => row.max > 0), `${name} is always 0`);
	}
	for (const name of ["draw_calls", "objects_drawn", "primitives"]) {
		assert.ok(drawn[name] > 0, `the engine drew nothing: ${JSON.stringify(drawn)}`);
		assert.ok(values(name).some((row) => row.max === drawn[name]), `${name} is not ${drawn[name]}: ${JSON.stringify(values(name))}`);
	}
	const long = values("frame_hitch_100ms").reduce((sum, row) => sum + row.sum, 0);
	assert.ok(long >= 10, `only ${long} of 10 long frames were reported`);
	// Emscripten 3.1 says this when the engine asks for the size of the stack. The engine goes on without it.
	const known = "error: warning: unsupported syscall: __syscall_prlimit64";
	assert.deepEqual(log.filter((line) => /^error|ERROR/.test(line) && line.trim() !== known), [], "errors while the game ran");
	console.log(`ok: ${windows.length} values arrived after a yes and none before it or after a no, ${long} long frames, ${JSON.stringify(drawn)}`);
} catch (error) {
	failed = true;
	const seen = received.map((item) => `${item.stage}: ${item.pathname}`);
	console.log(`FAILED: ${error.message}\nReceived:\n${seen.join("\n")}\nMessages of the game:\n${log.join("\n")}`);
}
if (browser) {
	await browser.close();
}
server.close();
fs.rmSync(work, { recursive: true, force: true });
process.exit(failed ? 1 : 0);
