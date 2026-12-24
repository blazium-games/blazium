# DragonBones

Plays [DragonBones](https://github.com/DragonBones) skeletal animations in
Blazium. It runs the official DragonBones C++ runtime (MIT, in
`thirdparty/dragonbones`) and draws through the RenderingServer, so armatures
behave as they do in DragonBones Pro and the other official runtimes.

## Usage

1. Copy a DragonBones export into the project: the skeleton
   (`Name_ske.json`, or binary `Name_ske.dbbin`), the atlas description
   (`Name_tex.json`) and the atlas image (`Name_tex.png`).
2. Add a **DragonBonesArmature** node and drop the `_ske.json` or `.dbbin`
   file on its **Resource** property. Opening that file gives a
   `DragonBonesResource` with the atlas and image next to it filled in.
3. Pick the **Armature Name** and **Animation** from the lists. The animation
   plays in the editor too.

```gdscript
@onready var hero: DragonBonesArmature = $Hero

func _ready():
	hero.play("walk")                        # loop "walk"
	hero.animation_finished.connect(_on_finished)
	hero.frame_event.connect(func(e): print("event ", e.name))

func attack():
	# Blend "attack" on its own group, over 0.1 s, once.
	var state = hero.fade_in("attack", 0.1, 1, 1, "attack")
	state.time_scale = 1.5

func _on_finished(event: DragonBonesEvent):
	print(event.animation_state.name, " finished")
```

Files with other names (for example `texture.json` next to `Dragon.json`) work
too: JSON files are recognized as skeletons by their content, and
`DragonBonesResource` lets you set `skeleton_file`, `atlas_file` and `texture`
by hand.

## What's supported

- **Formats:** JSON (`_ske.json` + `_tex.json`) and binary (`.dbbin`), DragonBones 4.0 to 5.5 data (runtime 5.6).
- **Display:** image slots, meshes with weights (skinning) and free-form
  deformation, rotated and trimmed atlas frames, nested armatures, display
  swapping, slot order (z-order) animation, tint and alpha, Add / Multiply /
  Subtract blend modes.
- **Animation:** play, fade in and blend by layer and group, bone masks,
  play counts, time scale, seek by time, frame or progress,
  IK constraints.
- **Events:** start, loop, complete, fade in/out, frame and sound events, as
  signals (`animation_started`, `animation_looped`, `animation_finished`,
  `fade_in_started`, `fade_in_finished`, `fade_out_started`,
  `fade_out_finished`, `frame_event`, `sound_event`) and as listeners
  (`add_event_listener(type, callable)`).
- **Runtime API:** `get_armature()` returns a handle to the live armature with
  the DragonBones API: `animation`, `get_slot()`, `get_bone()`, `child_armature`,
  `display_index`, `bone.offset`, `invalidate_update()`, and so on. The
  `DragonBonesFactory` singleton builds free armatures (to put in a slot) and
  swaps skins, slot displays and animations.
- **Editor:** inspector lists of armatures and animations, live preview,
  selection rectangle from the visible slots, optional bone overlay
  (`debug_bones`).

Handles never keep a freed object alive: once an armature or animation state
is gone, its handle reads as empty (`is_valid()` returns `false`).

## Porting code from other runtimes

Methods and properties also answer to their DragonBones names
(`armature.animation.fadeIn(...)`, `slot.displayIndex`, `state.resetToPose`,
`DragonBonesFactory.getInstance().buildArmature(...)`), and
`DragonBonesArmature` answers to the Cocos Creator `ArmatureDisplay` ones
(`playAnimation`, `armature()`, `addEventListener`, `armatureName`...). The
Cocos Creator converter (`modules/cocos_importer`) relies on this.

## Limitations

- Blend modes other than Normal, Add, Multiply and Subtract (and their close
  relatives Screen/Lighten, Darken, Difference) draw as Normal.
- `additive_blending` has no effect: the DragonBones runtimes don't implement it.
- 2D lights don't affect slots with the Multiply blend mode.
- `self_modulate`, `material` and `light_mask` of the node don't reach the slots.
- Main thread only. Scenes can be loaded and instantiated on a thread, but
  armatures must be built, played and freed on the main thread.
- A `DragonBonesResource` made by hand refers to its files by path, so an export
  of selected scenes only includes them if they are also listed in the preset.
- Animation cache modes don't exist: armatures always animate in real time.
- Each armature is drawn as one canvas item per slot. Images that share an
  atlas batch into one draw call, but every mesh is a draw call of its own and
  splits the batch around it.

## How it works

- `dragonbones_adapter.*`: the DragonBones factory, slot, texture atlas and
  armature proxy for Blazium. Each slot owns a canvas item (draw index = slot
  order, modulate = slot colour, material = blend mode): images are textured
  rectangles, meshes are triangle arrays.
- `dragonbones_data_check.*`: checks every offset and index in the parsed data, as
  the runtime follows them blindly. Damaged files are refused with an error.
- `dragonbones_resource.*`: `DragonBonesResource` and its loader. Data is parsed
  once into the shared factory and released when the resource goes and no
  armature uses it anymore.
- `dragonbones_armature.*`: the node. Each node advances its own clock; events
  and pooled objects are flushed once per frame.
- `dragonbones_refs.*`: the script handles and the `DragonBonesFactory`
  singleton.

The runtime is vendored unchanged except for the small patches in
`thirdparty/dragonbones/patches`, described in `thirdparty/README.md`.
