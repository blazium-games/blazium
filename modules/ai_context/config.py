def can_build(env, platform):
    # Pure C++ plus optional SQLite3. Works everywhere, including Web (no native dependencies).
    return True


def configure(env):
    pass


def get_doc_classes():
    return [
        "AIVisionSerializer",
        "AIMemoryStore",
        "AIContext",
        "AIInteractionLog",
        "AIAgentBridge",
    ]


def get_doc_path():
    return "doc_classes"
