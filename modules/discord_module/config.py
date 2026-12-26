def can_build(env, platform):
    # On the Web, the class talks to Discord through the export target "Discord".
    return platform in ["windows", "linuxbsd", "web"]


def configure(env):
    env.module_add_dependencies("discord_module", ["jwttool"], True)


def get_doc_classes():
    return [
        "Discord",
        "DiscordAuthResult",
    ]


def get_doc_path():
    return "doc_classes"
