import json
import os
import re
import shutil
import subprocess

from SCons.Util import WhereIs

from methods import print_error
from platform_methods import get_build_version


def run_closure_compiler(target, source, env, for_signature):
    # The package's own entry point: node_modules/.bin/google-closure-compiler links to it on Linux and macOS, but on
    # Windows it is a shell script, which node cannot run.
    closure_bin = os.path.join(
        os.path.dirname(WhereIs("emcc")),
        "node_modules",
        "google-closure-compiler",
        "cli.js",
    )
    cmd = [WhereIs("node"), closure_bin]
    cmd.extend(["--compilation_level", "ADVANCED_OPTIMIZATIONS"])
    for allow in ["header", "callback"]:
        cmd.extend(["--extra_annotation_name", allow])
    if env["warnings"] != "none":
        if env["werror"]:
            cmd.append("--jscomp_error='*'")
        else:
            cmd.append("--jscomp_warning='*'")
    for f in env["JSEXTERNS"]:
        cmd.extend(["--externs", f.get_abspath()])
    for f in source:
        cmd.extend(["--js", f.get_abspath()])
    cmd.extend(["--js_output_file", target[0].get_abspath()])
    return " ".join(cmd)


def create_engine_file(env, target, source, externs, threads_enabled):
    if env["use_closure_compiler"]:
        return env.BuildJS(target, source, JSEXTERNS=externs)
    subst_dict = {"___GODOT_THREADS_ENABLED": "true" if threads_enabled else "false"}
    return env.Substfile(target=target, source=[env.File(s) for s in source], SUBST_DICT=subst_dict)


def check_module_name(target, source, env):
    # The support code comes from emcc and the engine code from our files. When they disagree on the name of the
    # module, everything still builds, but no exported project starts.
    with open(target[0].get_abspath(), encoding="utf-8") as file:
        code = file.read()
    if not re.search(r"\bvar Blazium\s*=", code) or not re.search(r"\bBlazium\(\w", code):
        print_error(f"{target[0]} has to define `Blazium` (EXPORT_NAME in platform/web/SCsub) and call it (engine.js).")
        return 1
    return 0


def create_template_zip(env, js, wasm, side):
    env.AddPostAction(js, env.Action(check_module_name, "Checking the module name in $TARGET"))
    binary_name = "blazium.editor" if env.editor_build else "blazium"
    zip_dir = env.Dir(env.GetTemplateZipPath())
    in_files = [
        js,
        wasm,
        "#platform/web/js/libs/audio.worklet.js",
        "#platform/web/js/libs/audio.position.worklet.js",
    ]
    out_files = [
        zip_dir.File(binary_name + ".js"),
        zip_dir.File(binary_name + ".wasm"),
        zip_dir.File(binary_name + ".audio.worklet.js"),
        zip_dir.File(binary_name + ".audio.position.worklet.js"),
    ]
    # Dynamic linking (extensions) specific.
    if env["dlink_enabled"]:
        in_files.append(side)  # Side wasm (contains the actual Godot code).
        out_files.append(zip_dir.File(binary_name + ".side.wasm"))

    service_worker = "#misc/dist/html/service-worker.js"
    if env.editor_build:
        # HTML
        html = "#misc/dist/html/editor.html"
        cache = [
            "blazium.editor.html",
            "blazium.editor.iframe.html",
            "offline.html",
            "blazium.editor.js",
            "blazium.editor.audio.worklet.js",
            "blazium.editor.audio.position.worklet.js",
            "logo.svg",
            "favicon.png",
            "inter-regular.woff2",
            "inter-bold.woff2",
        ]
        opt_cache = ["blazium.editor.wasm"]

        env["GODOT_WEB_FILESIZES"] = lambda: json.dumps({"blazium.editor.wasm": wasm.get_size()})
        subst_dict = {
            "___GODOT_VERSION___": get_build_version(False),
            "___GODOT_NAME___": "BlaziumEngine",
            "___GODOT_CACHE___": json.dumps(cache),
            "___GODOT_OPT_CACHE___": json.dumps(opt_cache),
            "___GODOT_OFFLINE_PAGE___": "offline.html",
            "___GODOT_THREADS_ENABLED___": "true" if env["threads"] else "false",
            "___GODOT_ENSURE_CROSSORIGIN_ISOLATION_HEADERS___": "true",
        }
        subst_dict_sizes = dict(subst_dict)
        subst_dict_sizes["___GODOT_EDITOR_FILESIZES___"] = "${GODOT_WEB_FILESIZES()}"
        html = env.Substfile(target="#bin/blazium${PROGSUFFIX}.html", source=html, SUBST_DICT=subst_dict_sizes)
        env.Depends(html, wasm)
        in_files.append(html)
        out_files.append(zip_dir.File(binary_name + ".html"))
        iframe = env.Textfile(
            target="#bin/blazium${PROGSUFFIX}.iframe.html",
            source='<!DOCTYPE html>\n<html lang="en"><head><title></title></head></html>',
        )
        in_files.append(iframe)
        out_files.append(zip_dir.File(binary_name + ".iframe.html"))
        # And logo/favicon
        in_files.append("#misc/dist/html/logo.svg")
        out_files.append(zip_dir.File("logo.svg"))
        in_files.append("#misc/logo/icon.png")
        out_files.append(zip_dir.File("favicon.png"))
        # PWA
        service_worker = env.Substfile(
            target="#bin/blazium${PROGSUFFIX}.service.worker.js",
            source=service_worker,
            SUBST_DICT=subst_dict,
        )
        in_files.append(service_worker)
        out_files.append(zip_dir.File("service.worker.js"))
        in_files.append("#misc/dist/html/manifest.json")
        out_files.append(zip_dir.File("manifest.json"))
        in_files.append("#misc/dist/html/offline.html")
        out_files.append(zip_dir.File("offline.html"))
        in_files.append("#thirdparty/fonts/Inter_Regular.woff2")
        out_files.append(zip_dir.File("inter-regular.woff2"))
        in_files.append("#thirdparty/fonts/Inter_Bold.woff2")
        out_files.append(zip_dir.File("inter-bold.woff2"))
    else:
        # HTML
        in_files.append("#misc/dist/html/full-size.html")
        out_files.append(zip_dir.File(binary_name + ".html"))
        in_files.append(service_worker)
        out_files.append(zip_dir.File(binary_name + ".service.worker.js"))
        in_files.append("#misc/dist/html/offline-export.html")
        out_files.append(zip_dir.File("blazium.offline.html"))
        in_files.append("#misc/dist/html/engine-starter.js")
        out_files.append(zip_dir.File(binary_name + ".engine.starter.js"))
        in_files.append("#misc/dist/html/third_party_services/discord-embed.js")
        out_files.append(zip_dir.File(binary_name + ".discord.embed.js"))
        in_files.append("#misc/dist/html/third_party_services/youtube-playables.js")
        out_files.append(zip_dir.File(binary_name + ".youtube.playables.js"))

    if env["blazium_host"]:
        host_files = [
            ("#misc/dist/blazium_host/blazium_adapter.js", "js/blazium_adapter.js"),
            ("#misc/dist/blazium_host/blazium_audio.js", "js/blazium_audio.js"),
            ("#misc/dist/blazium_host/blazium_fetch.js", "js/blazium_fetch.js"),
            ("#misc/dist/blazium_host/blazium_keyboard.js", "js/blazium_keyboard.js"),
            ("#misc/dist/blazium_host/blazium_network.js", "js/blazium_network.js"),
            ("#misc/dist/blazium_host/blazium_storage.js", "js/blazium_storage.js"),
            ("#misc/dist/blazium_host/blazium_runtime.js", "js/blazium_runtime.js"),
            ("#misc/dist/blazium_host/blazium_loader.js", "js/blazium_loader.js"),
            ("#misc/dist/blazium_host/blazium_host.js", "js/libs/blazium_host.js"),
            ("#misc/dist/blazium_host/tiktok_entry.js", "tiktok_entry.js"),
        ]
        for src, dest in host_files:
            in_files.append(src)
            out_files.append(zip_dir.File(dest))

    zip_files = env.NoCache(env.InstallAs(out_files, in_files))

    # Prefer 7z-created ZIP (better DEFLATE) over SCons Zip / Info-ZIP; keep .zip format.
    zip_root_path = zip_dir.get_abspath()

    def zip_with_7z(target, source, env):
        sevenz = shutil.which("7z") or shutil.which("7za")
        if not sevenz:
            raise RuntimeError(
                "7z/7za is required to create web template ZIP archives. "
                "Install p7zip-full (Linux) or sevenzip (Homebrew)."
            )
        if env.get("blazium_host"):
            eval_call = re.compile(r"(?<![\w$.])eval\(")
            saw_instantiate = False
            for dirpath, _, filenames in os.walk(zip_root_path):
                for filename in filenames:
                    if not filename.endswith(".js"):
                        continue
                    file_path = os.path.join(dirpath, filename)
                    with open(file_path, "r", encoding="utf-8", errors="replace") as handle:
                        contents = handle.read()
                    contents = eval_call.sub('(globalThis["eval"])(', contents)
                    if "instantiateWasm" in contents:
                        saw_instantiate = True
                    if eval_call.search(contents):
                        raise RuntimeError(f"host template JavaScript contains eval(: {file_path}")
                    with open(file_path, "w", encoding="utf-8", newline="\n") as handle:
                        handle.write(contents)
            if not saw_instantiate:
                raise RuntimeError("host template JavaScript is missing instantiateWasm")
        archive = target[0].get_abspath()
        if os.path.isfile(archive):
            os.remove(archive)
        subprocess.check_call(
            [sevenz, "a", "-tzip", "-bso0", "-bd", "-mx=9", archive, "."],
            cwd=zip_root_path,
        )

    if "ZIPSUFFIX" not in env:
        env["ZIPSUFFIX"] = ".zip"
    if env["blazium_host"]:
        kind = "debug" if str(env["target"]).endswith("debug") else "release"
        zip_target = f"#bin/blazium_host_{kind}.zip"
    else:
        zip_target = "#bin/blazium${PROGSUFFIX}${ZIPSUFFIX}"
    env.NoCache(env.Command(zip_target, zip_files, env.Action(zip_with_7z, "Compressing $TARGET with 7z...")))


def get_template_zip_path(env):
    return "#bin/.web_zip"


def add_js_libraries(env, libraries):
    env.Append(JS_LIBS=env.File(libraries))


def add_js_pre(env, js_pre):
    env.Append(JS_PRE=env.File(js_pre))


def add_js_post(env, js_post):
    env.Append(JS_POST=env.File(js_post))


def add_js_externs(env, externs):
    env.Append(JS_EXTERNS=env.File(externs))
