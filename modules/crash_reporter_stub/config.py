import importlib.util
import os

HERE = os.path.dirname(os.path.abspath(__file__))


def can_build(env, platform):
    # Scripts that name CrashReporter only load when the class exists. This one does
    # nothing and takes its place in every build without the crash reporter module.
    config = os.path.join(HERE, "..", "crash_reporter", "config.py")
    if not os.path.isfile(config):
        return False
    if not env["module_crash_reporter_enabled"]:
        return True
    spec = importlib.util.spec_from_file_location("crash_reporter_config", config)
    crash_reporter = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(crash_reporter)
    return not crash_reporter.can_build(env, platform)


def configure(env):
    pass
