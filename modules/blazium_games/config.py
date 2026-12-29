def can_build(env, platform):
    # Same skip as luau_module: mold plus a sanitizer cannot link that module.
    if platform == "linuxbsd" and env.get("linker") == "mold":
        if env.get("use_asan") or env.get("use_ubsan"):
            return False
    env.module_add_dependencies("blazium_games", ["luau_module"], False)
    return True


def configure(env):
    pass


def get_doc_classes():
    return [
        "BlaziumBugReportForm",
        "BlaziumGames",
        "BlaziumGamesPackHost",
    ]


def get_doc_path():
    return "doc_classes"
