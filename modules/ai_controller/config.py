def can_build(env, platform):
    # Pure C++ plus optional WebSocket/AI module hooks. Works on all platforms including Web.
    return True


def configure(env):
    pass


def get_doc_classes():
    return [
        "AIControllerRegistry",
        "AIControllerProtocol",
        "AIActionResult",
        "AIAction",
        "AIActionWindow",
        "AIControllerClient",
        "NeuroController",
        "AIControllerBackend",
        "AIControllerRandyBackend",
        "AIControllerLocalLLMBackend",
        "AIControllerServer",
        "AIControllerVoiceChannel",
        "AIControllerVoiceBridge",
    ]


def get_doc_path():
    return "doc_classes"
