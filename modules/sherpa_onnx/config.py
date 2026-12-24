def can_build(env, platform):
    if platform == "web":
        return False
    return platform in ("windows", "linuxbsd", "macos", "android", "ios")


def configure(env):
    pass


def get_doc_classes():
    return [
        "SherpaOnnx",
        "SherpaOnnxTTS",
        "SherpaOnnxASR",
        "SherpaOnnxVAD",
        "SherpaOnnxExportPlugin",
    ]


def get_doc_path():
    return "doc_classes"
