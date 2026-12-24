def can_build(env, platform):
    return True


def configure(env):
    pass


def get_doc_classes():
    return [
        "DragonBonesArmature",
        "DragonBonesResource",
        "DragonBonesFactory",
        "DragonBonesArmatureRef",
        "DragonBonesAnimationRef",
        "DragonBonesAnimationStateRef",
        "DragonBonesSlotRef",
        "DragonBonesBoneRef",
        "DragonBonesTransformRef",
        "DragonBonesEvent",
        "DragonBonesSkinRef",
        "DragonBonesArmatureDataRef",
    ]


def get_doc_path():
    return "doc_classes"
