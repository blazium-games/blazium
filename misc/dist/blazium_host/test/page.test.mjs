// Exports a small game with its own HTML page and starts it in Chrome. The page uses the same names
// as a page for Godot: $GODOT_CONFIG, $GODOT_THREADS_ENABLED and so on.
//
//   npm install --no-save playwright-core
//   node page.test.mjs <editor> <web template without threads .zip>
//
// Needs Google Chrome.
import assert from "node:assert/strict";
import { spawnSync } from "node:child_process";
import fs from "node:fs";
import http from "node:http";
import os from "node:os";
import path from "node:path";
import { chromium } from "playwright-core";

const [editor, template] = process.argv.slice(2).map((file) => path.resolve(file));
const work = fs.mkdtempSync(path.join(os.tmpdir(), "own-page-"));
const project = path.join(work, "game");
const out = path.join(work, "out");
fs.mkdirSync(project);
fs.mkdirSync(out);

fs.writeFileSync(path.join(project, "project.godot"), `config_version=5

[application]

config/name="Page test"
run/main_scene="res://main.tscn"

[rendering]

renderer/rendering_method="gl_compatibility"
`);
fs.writeFileSync(path.join(project, "main.tscn"), `[gd_scene load_steps=2 format=3]

[ext_resource type="Script" path="res://main.gd" id="1"]

[node name="Main" type="Node"]
script = ExtResource("1")
`);
fs.writeFileSync(path.join(project, "main.gd"), `extends Node


func _ready() -> void:
	print("PAGE game started")
`);
fs.writeFileSync(path.join(project, "page.html"), `<!DOCTYPE html>
<html lang="en">
	<head>
		<meta charset="utf-8">
		<title>$GODOT_PROJECT_NAME</title>
		<style>body { background-color: $GODOT_SPLASH_COLOR; }</style>
		$GODOT_HEAD_INCLUDE
	</head>
	<body>
		<canvas id="canvas"></canvas>
		<img class="$GODOT_SPLASH_CLASSES" src="$GODOT_SPLASH" alt="">
		<script src="$GODOT_URL"></script>
		<script>
			const config = $GODOT_CONFIG;
			window.page = { config, threads: $GODOT_THREADS_ENABLED };
			new Engine(config).startGame().catch((err) => console.error(err));
		</script>
	</body>
</html>
`);
fs.writeFileSync(path.join(project, "export_presets.cfg"), `[preset.0]

name="Web"
platform="Web"
runnable=true
dedicated_server=false
custom_features=""
export_filter="all_resources"
include_filter=""
exclude_filter=""
export_path=""
script_export_mode=2

[preset.0.options]

custom_template/release="${template.replaceAll("\\", "/")}"
variant/extensions_support=false
variant/thread_support=false
html/custom_html_shell="res://page.html"
`);

spawnSync(editor, ["--headless", "--path", project, "--import"], { timeout: 300000 });
const result = spawnSync(editor, ["--headless", "--path", project, "--export-release", "Web", path.join(out, "index.html")], { encoding: "utf8", timeout: 600000 });
assert.equal(result.status, 0, `the export ended with ${result.status}:\n${result.stdout}\n${result.stderr}`);

const page = fs.readFileSync(path.join(out, "index.html"), "utf8");
assert.deepEqual(page.match(/\$(GODOT|BLAZIUM)_\w+/g) || [], [], "names in the page that the export did not fill in");

const types = { ".html": "text/html", ".js": "text/javascript", ".wasm": "application/wasm", ".png": "image/png" };
const server = http.createServer((request, response) => {
	const file = path.join(out, new URL(request.url, "http://x").pathname);
	if (!fs.existsSync(file) || fs.statSync(file).isDirectory()) {
		response.writeHead(404);
		response.end();
		return;
	}
	response.writeHead(200, { "content-type": types[path.extname(file)] || "application/octet-stream" });
	fs.createReadStream(file).pipe(response);
}).listen(0, "127.0.0.1");
await new Promise((resolve) => server.once("listening", resolve));

const browser = await chromium.launch({
	channel: "chrome",
	args: ["--use-gl=angle", "--use-angle=swiftshader", "--enable-unsafe-swiftshader", "--ignore-gpu-blocklist"],
});
let failure = null;
try {
	const tab = await browser.newPage();
	const log = [];
	tab.on("console", (message) => log.push(message.text()));
	tab.on("pageerror", (err) => log.push(`error: ${err.message}`));
	await tab.goto(`http://127.0.0.1:${server.address().port}/index.html`);
	for (let i = 0; i < 240 && !log.some((line) => line.includes("PAGE game started")); i++) {
		await new Promise((resolve) => setTimeout(resolve, 250));
	}
	assert.ok(log.some((line) => line.includes("PAGE game started")), `the game did not start:\n${log.join("\n")}`);

	const { config, threads } = await tab.evaluate(() => window.page);
	assert.equal(threads, false);
	assert.equal(config.executable, "index");
	// The loading bar looks up the sizes by file name. A path would also show the folder of the developer.
	const size = (name) => fs.statSync(path.join(out, name)).size;
	assert.deepEqual(config.fileSizes, { "index.pck": size("index.pck"), "index.wasm": size("index.wasm") });
	console.log("ok: a game with its own page exports and starts");
} catch (err) {
	failure = err;
	console.log(`FAILED: ${err.message}`);
}
await browser.close();
server.close();
fs.rmSync(work, { recursive: true, force: true });
process.exit(failure ? 1 : 0);
