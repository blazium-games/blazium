def can_build(env, platform):
    # Breakpad client is Windows/Linux/macOS/iOS only. Android templates use the system's
    # record of past exits instead. Never build this module for web (editor or
    # templates), the Android editor, or other platforms.
    if platform == "android":
        return not env.editor_build and bool(env.get("crash_reporter", False))
    if platform not in ("windows", "linuxbsd", "macos", "ios"):
        return False
    if env.editor_build:
        return True  # settings UI + console sink; Breakpad only if editor_crash_reporter=yes
    return bool(env.get("crash_reporter", False))


def configure(env):
    pass


def get_doc_classes():
    return [
        "CrashReporter",
    ]


def get_doc_path():
    return "doc_classes"
