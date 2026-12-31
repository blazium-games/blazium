# Cocos Creator importer

Converts a Cocos Creator project into a new, native Blazium project: scenes,
prefabs, UI, animations, physics, particles, skinned characters and scripts.

## Usage

1. In the project manager, click **Import** and choose **Cocos Creator
   Project...** (next to **Blazium or Godot Project...**).
2. Pick the Cocos project folder, or a `.zip` of it. The project can be in a
   sub-folder of the zip.
3. Choose where the new project goes (an empty or new folder; it defaults to
   your projects folder, named after the Cocos project), and click **Convert**.
   A folder that already has files in it is refused.

The converter writes a clean Blazium project there and adds it to the list. The
Cocos project itself isn't touched.

| Cocos file | Creator version | Becomes |
|---|---|---|
| `.scene` | 3.x | `.tscn` |
| `.fire` | 2.x | `.tscn` |
| `.prefab` | 2.x and 3.x | `.tscn` (`.prefab.tscn` when a scene has the same name), instanced where scenes use it |
| `.ts` component | 3.x | `.gd`, attached in the scenes |
| `.anim` clip | 2.x and 3.x | an `Animation` in the scene's `AnimationPlayer`, and a `.tres` for scripts that load it |
| images, audio, fonts, models (glTF/FBX), JSON, Tiled maps (`.tmx`, `.tsx`) | | copied as they are and imported by Blazium |

The new project contains only Blazium files:

- `project.blazium`, with the name from `package.json`. The window size is the
  design resolution, with stretch mode `canvas_items`, and the main scene is
  picked by name (`main`, `start`, `launch`, `menu`, `game`… or else the first
  scene).
- The converted `.tscn` and `.gd` files and the media, at the same paths they
  had under Cocos' `assets/` folder.
- `cocos_runtime/cc.gd`, the runtime helper the generated scripts use.
- `cocos_conversion_report.txt`, listing what was converted, what wasn't, files
  that could not be copied or have no Blazium equivalent, and every note
  (missing assets, approximations).

No `.meta`, `.ts`, `.scene`, `.prefab` or other Cocos file is left in it.

### How it works

Converting runs in two steps, both inside Blazium:

1. **In the project manager:** the module writes `project.blazium` and copies
   the media. It stages the Cocos sources (scenes, prefabs, scripts, `.meta`
   files with their UUIDs) in the hidden `.godot/cocos_conversion` folder.
2. **Finishing pass:** the project manager opens the new project once, headless
   (`--headless --editor --path <project> -- --cocos-convert`). Blazium imports
   the media first. The module then builds the scenes on top of the imported
   textures and models, translates the scripts, sets the main scene, and
   deletes the staging folder. If that pass is interrupted, opening the project
   in the editor finishes it. A file that stops it twice is left out and listed
   in the report.

The same conversion can be scripted (for batches or CI):

```gdscript
# blazium --headless --script convert.gd -- <cocos project> <new folder>
extends SceneTree
func _init():
	var args := OS.get_cmdline_user_args()
	var error: String = CocosConversionPlugin.prepare_project(args[0], args[1])
	print(error if error else "ok")
	quit(1 if error else 0)
```

Then run `blazium --headless --editor --path <new folder> -- --cocos-convert`.
It exits when it is done, with exit code 1 if a file could not be converted or
copied. On a project with nothing left to convert it does nothing. The folder
must have a project in it, so stop if the first step reports an error.

Other engines can be added to the same Import menu: a module subclasses
`ProjectConverter` (`editor/project_manager/project_converter.h`) and registers
it with `ProjectConverter::add_converter()`.

## UI

Everything under a Cocos `Canvas` becomes native `Control` nodes, so layouts
adapt to the screen like they do in Cocos. Gameplay 2D nodes (physics bodies,
cameras, particles, tile maps) stay `Node2D`s.

| Cocos | Blazium |
|---|---|
| `Canvas` | full-rect `Control` (the scene root becomes a plain `Node`) |
| Node with `UITransform` | `Control`, anchored at the parent's anchor point, which is how Cocos keeps nodes in place when the parent resizes. `pivot_offset` is the Cocos anchor, and the grow direction follows it |
| `cc.Widget` | anchors and offsets: left/right/top/bottom, center, stretch, absolute or percentage, adjusted for node scale |
| `cc.Sprite` | `TextureRect` / `NinePatchRect` (sliced) / tiling `TextureRect` / `TextureProgressBar` (filled) |
| `cc.Label`, `cc.RichText` | `Label` (font, size, colour, alignment, wrap, outline, shadow, `SHRINK` baked to a fitting size) / `RichTextLabel` (tags converted to BBCode) |
| `cc.Button` | `Button` with `StyleBoxTexture` per state: color transitions → tinted styles, sprite transitions → per-state textures |
| `cc.Toggle` | toggle `Button`; the checkmark node is shown and hidden through a persistent `toggled → set_visible` connection |
| `cc.ToggleContainer` | a shared `ButtonGroup` (`allowSwitchOff` → `allow_unpress`) |
| `cc.Slider` | `HSlider` / `VSlider`; the track is the sprite style, the handle sprite is the grabber |
| `cc.ProgressBar` | `TextureProgressBar` (bar sprite, direction, reverse) |
| `cc.EditBox` | `LineEdit` (styles, font and placeholder taken from its labels) |
| `cc.ScrollView`, `cc.PageView` | `ScrollContainer` (the masked view node), scroll axes from the component |
| `cc.Layout` | `HBoxContainer` / `VBoxContainer` / `GridContainer` when the container reproduces Cocos' saved arrangement exactly. Otherwise the saved positions are kept (see below) |
| `cc.Mask` | `clip_contents` (rect), or `clip_children` for sprite stencils |
| `cc.BlockInputEvents`, `cc.SafeArea`, `cc.UIOpacity`, `cc.Sorting2D` | mouse filter STOP, full-rect anchors, `modulate.a`, `z_index` |

How layouts are converted: Cocos saves each child's position after the layout
has run. Before using a Blazium container, the importer predicts where the
container would put each child and compares that with the saved rectangles. If
any child would move by more than 1px, the exact saved positions are kept
instead, and the Layout stays as metadata. This happens, for example, when the
children are text whose Blazium font metrics differ, or when items overflow the
box.

## 2D and 3D

| Cocos | Blazium |
|---|---|
| `cc.Sprite` on a gameplay node | `Sprite2D` (anchor kept via `offset`; trimmed and atlas frames become `AtlasTexture`s, and frames that are turned inside of their atlas become textures in `<atlas>_frames/`) |
| `cc.RigidBody2D` / `cc.RigidBody` + colliders | `RigidBody2D/3D`, `StaticBody2D/3D`, `AnimatableBody2D/3D`, `Area2D/3D` and their shapes |
| 2D joints | Hinge/Fixed/Wheel → `PinJoint2D`, Spring/Distance → `DampedSpringJoint2D`, Slider → `GrooveJoint2D`; a joint to the world gets a static anchor body |
| 3D constraints | Hinge → `HingeJoint3D`, PointToPoint → `PinJoint3D`, Fixed/Configurable → `Generic6DOFJoint3D` |
| `cc.ParticleSystem2D` (inline or `.plist`, including embedded textures) | `CPUParticles2D`: rate, life, speed, angle/spread, gravity, radial/tangential acceleration, size, spin, colour ramp, additive blending |
| `cc.ParticleSystem` (3D) | `CPUParticles3D`: lifetime, rate, bursts, speed, size, rotation, gravity, shape, colour/size/force/rotation over lifetime, texture sheet animation, billboard material |
| Tiled maps (`cc.TiledMap`) | an instance of the map as Blazium's Tiled importer reads it. Orthogonal, isometric and hexagonal maps, compressed layers and external tilesets work; objects and tilesets made of single pictures may not show |
| Collision groups and the project's collision matrix | collision layers and masks |
| `cc.Camera`, lights, `cc.MeshRenderer`, `.mtl` materials | `Camera2D`/`Camera3D`, `DirectionalLight3D`/`OmniLight3D`/`SpotLight3D`, `MeshInstance3D` with `StandardMaterial3D` |
| Skinned characters (`SkinnedMeshRenderer` + joint nodes + `SkeletalAnimation`) | a `Skeleton3D` rebuilt from the joint nodes (a joint with a script, a collider or another component also stays as a node that follows its bone), skinned meshes, an `AnimationPlayer` with every clip retargeted onto the skeleton, and `BoneAttachment3D`s for anything parented to a joint |
| `dragonBones.ArmatureDisplay` (`_ske.json` or binary `.dbbin`, `_tex.json`, atlas image) | `DragonBonesArmature` from the [dragonbones module](../dragonbones/README.md): armature, animation, play times, time scale and debug bones are kept, and the files are copied unchanged |
| `cc.Animation` | `AnimationPlayer` with every clip in an `AnimationLibrary`; `defaultClip` + `playOnLoad` → autoplay |
| Built-in primitives, default sprites and default material | `PrimitiveMesh`es, generated placeholder sprites (the splash sprite is exact), Blazium's default material |
| Nested prefabs, `cc.PrefabLink`, dropped-in models | expanded with every override, mounted child/component and removed component; links and models are instanced from Blazium's imports |

Skinned characters: Cocos often splits a character across several glTF files:
meshes without a skin, a skeleton file, and one file per clip. The importer
builds the `Skin` from the skeleton file's joints and inverse bind matrices and
binds it to the meshes' own bone weights. Tested: at rest pose, the skinned
vertices land on their original positions to within 0.0001.

### Animations

Clips are converted inside the scene that uses them, where the real target
nodes are known. Supported:
- **Formats:** the 3.3+ track format, the 3.0–3.2 `_keys`/`_curves` format, and the 2.x `curveData` format.
- **Properties:** node position, scale, rotation, euler angles and active state; `UIOpacity` and 2.x opacity; sprite and label colors; sprite-frame flipbooks; label text and font size; content size.
- **Timing:** linear, constant and cubic interpolation (tangents and weights included), easings, clip speed, and loop and ping-pong wrap modes. Curves that Blazium's keys can't express are sampled at 30 keys per second.
- **Events:** each clip event becomes a method track that calls the event's function on the animated node.

Every clip is also saved as a `.tres` at its old path, for scripts that load
clips. This happens during the conversion only: a Cocos `.anim` file that is
copied into a project later isn't imported, because `.anim` is also the
extension of Blazium's own animation files.

### Coordinates

Cocos 2D is Y-up, with the Canvas origin at the bottom-left. Blazium 2D is
Y-down from the top-left. Positions, rotations, anchors, collider offsets,
particle directions and animation tracks are all flipped to match. Cocos 3D
uses the same axes as Blazium, so 3D is copied unchanged.

Creator 2.x also draws 2D nodes that are outside of the Canvas. They are moved
down by the Canvas' height, because the origin is at the top left in Blazium.

## Scripts (TypeScript → GDScript)

Each Cocos TypeScript component gets a generated `<Name>.gd` next to its `.ts`,
and the scenes attach it with the values stored in the scene:

- **Fields:** `@property` fields become typed `@export var`s. Types come from the
  TypeScript and from the values scenes actually store: node and component
  references become `Node`s, prefabs `PackedScene`s, sprite frames
  `Texture2D`s, and so on. The scene's values are assigned on import.
- **Lifecycle:** `onLoad`, `onEnable`, `start`, `onDisable` and `onDestroy` run
  when they do in Cocos: a node that starts inactive only gets its `onLoad` and
  `start` once it is activated, `node.active` and `enabled` call
  `onEnable`/`onDisable`, and moving a node to another parent destroys nothing.
  `update`/`lateUpdate` → `_process`.
- **Classes:** `class Enemy extends Actor` becomes `extends "Actor.gd"`, with
  the base class' fields and lifecycle. The component is the script itself;
  other classes of the file are inner classes. Plain data classes stored in a
  scene are restored with their values.
- **Code:** method bodies are translated statement by statement:
  - **Language:** control flow (including `switch`, `for…of`, `for…in` and
    `do…while`), locals, `get`/`set` accessors (as GDScript properties), arrow
    and `function` expressions (as lambdas, multi-line included),
    `async`/`await`, optional chaining, `??`, template strings, object
    literals (as dictionaries), chained assignments and bitwise compound
    operators.
  - **Built-ins:** JavaScript `%` on floats, array methods (`forEach`, `map`,
    `filter`, `find`, `splice`, `sort`, `join`…), string methods (`substring`,
    `startsWith`, `toUpperCase`, `padStart`…), and `JSON`, `Object.keys`,
    `Date.now`, and regular expressions.
  - **JavaScript's rules:** `||` and `&&` give their operands, empty arrays and
    objects are true, `5 / 2` is 2.5, whole numbers print without `.0`, reading
    past the end of an array gives `null`, and loops may change their variable
    or their list. A loop that would never end, because part of it couldn't be
    translated, is left out as a whole.
  - **`try`/`catch`:** the `try` body runs as written and a `finally` body
    follows it. The `catch` body is kept as comments, since GDScript has no
    exceptions, and `throw` becomes `push_error` plus `return`.
  - **Cocos APIs:**
    - Node position, scale, rotation (euler and quaternion), world
      transforms, `lookAt`, `rotate`, `translate`, parent and children.
    - `find('Canvas/Button')`, `getComponent(s)`, `addComponent`,
      `instantiate`.
    - `Vec2`/`Vec3`/`Vec4`/`Quat`/`Mat4` math, including the
      `out`-parameter forms, plus `Color`, `math.*` and `KeyCode.*`. `Mat4`
      becomes `Transform3D`, and `node.worldMatrix` the global transform.
    - `schedule`, `setTimeout` and `setInterval`; `director.loadScene`,
      `resources.load`, `sys`, `view`, `game` and `sys.localStorage`.
    - Playing animations, including `getState(clip).speed`.
  - **Component properties by type:** examples are `ProgressBar.progress`,
    `Toggle.isChecked`, `Button.interactable`, `Label.fontSize`,
    `UITransform.contentSize`, `UIOpacity.opacity`, `ScrollView.content`,
    `AudioSource.currentTime`, and `enabled` on renderers. `this.enabled`
    turns the component's processing on and off.
  - **Tweens:** `tween(target).to(t, {position: …}, {easing: 'sineOut'})`
    with `.by`, `.delay`, `.call`, `.repeat`, `.repeatForever`, `.sequence`,
    `.parallel` and `.start()` runs on a Blazium `Tween`.
  - **Physics:** rigid-body forces, impulses and velocities (2D converted to
    Blazium's Y-down axes), and collision callbacks (`onCollisionEnter`,
    `onTriggerEnter`, `onBeginContact`, `Contact2DType.BEGIN_CONTACT`…) via
    the bodies' signals.
  - **Engine systems:** the runtime helper stands in for Cocos' engine
    singletons:
    - `PhysicsSystem.instance`: `gravity`, `fixedTimeStep`, `maxSubSteps`,
      `enable`, `allowSleep`, `raycast`/`raycastClosest` with their results,
      box/sphere/capsule sweeps and `lineStripCast`, on Blazium's physics
      server. `PHYSICS_BULLET`/`PHYSICS_PHYSX` read as true (Blazium's
      physics has the full backends' features), `PHYSICS_BUILTIN` and
      `PHYSICS_CANNON` as false.
    - `PhysicsSystem2D.instance`: gravity, step settings, `raycast` (every
      `ERaycast2DType`), `testPoint` and world-wide contact listeners
      (`on(Contact2DType.BEGIN_CONTACT, …)`).
    - Materials: `new Material()`, `initialize({ effectName, defines,
      states })`, `setProperty`/`getProperty`, `passes[i].getHandle/setUniform`,
      `overridePipelineStates`, `renderer.material` (a copy of its own, as in
      Cocos), `sharedMaterial(s)`, `getMaterial`/`setMaterial`, and
      `gfx.*` state constants. Cocos uniforms map to `StandardMaterial3D`
      (`mainColor`/`albedo`, `mainTexture`/`albedoMap`, `metallic`,
      `roughness`, `emissive`, `normalMap`, `tilingOffset`, `alphaThreshold`)
      or to shader parameters on a `ShaderMaterial`.
    - Cameras: `screenPointToRay`, `worldToScreen`, `screenToWorld` and
      `convertToUINode`, with `geometry.Ray`.
    - `cc.Graphics`: `moveTo`, `lineTo`, `bezierCurveTo`,
      `quadraticCurveTo`, `arc`, `circle`, `ellipse`, `rect`, `roundRect`,
      `fillRect`, `close`, `stroke`, `fill` and `clear`, with line width,
      colors, caps and joins. The drawing is a `Node2D` child made on first
      use, in Cocos' Y-up space.
    - `macro`, `director.on/off(Director.EVENT_…)`, asset bundles
      (`assetManager.getBundle/loadBundle`, `bundle.load/loadDir`, 2.x
      `loader.loadRes`), `geometry.intersect.rayAABB/raySphere/rayPlane/rayModel`,
      `Quat.rotationTo/rotateAround`, rigid-body `type`, `useCCD`, collision
      groups and masks, PageView pages, `ScrollView` offsets, sprite
      `grayscale`, `priority`, light `size`/`range`/`luminance`, JS `Map`
      (as a `Dictionary`) and `schedule` callbacks with their `dt`.
    - Render textures: `.rt` assets, `camera.targetTexture`,
      `new RenderTexture()`/`reset`/`resize`, sprites and materials showing
      one, `readPixels`, and `new Texture2D()` with `uploadData`. A render
      texture is a `SubViewport` sharing the scene's 3D world; a copy of the
      camera follows the original into it, and the screen goes to a camera
      without a target. Converted `.rt` files are placeholders of the right
      size (`*.rendertexture.tres`) that `cocos_runtime/cc_render_textures.gd`
      swaps for the live texture when a scene loads.
    - `primitives.box/sphere/plane/quad/cylinder/cone/capsule/torus` and
      `utils.createMesh`, `builtinResMgr.get` textures and materials, typed
      arrays (`Float32Array`…), `sys.platform`/`os`/`isMobile`…,
      `screen.windowSize`/`requestFullScreen`, `game.canvas` and
      `profiler.showStats()` (an FPS, frame time and draw call overlay).
- **Imports and modules:** top-level `const`/`let` and functions become
  `static var`/`static func`. `import { X } from './file'` preloads the other
  script, and TypeScript `module X {}` namespaces are flattened. Imported
  files are generated first, so cross-file references compile.
- **Events and input:** `node.on/once/off` with custom events works together
  with `node.emit`. On UI nodes, the touch and mouse events map to the
  Control's input. `input.on/off` (mouse, touch and keyboard) listens
  window-wide. Listeners receive a Cocos-style event object with
  `getButton()`, `getLocation()`, `getDelta()`, `keyCode` and so on.
  `button.clickEvents[0].emit()` fires the button's own signal.
- **Runtime helper:** Cocos API calls go through `res://cocos_runtime/cc.gd`, which
  converts between Cocos and Blazium coordinates so the translated code keeps
  its meaning.
- **Untranslated code:** anything not understood is kept as a `# TODO(cocos):`
  comment with the original line. Mostly that's `new Promise`, `typeof`,
  `instanceof`, Spine, DragonBones sockets, the render pipeline
  (`director.root.pipeline`, custom effect shaders), web APIs (`window`,
  `XMLHttpRequest`), and Cocos' test-automation framework. Set the
  `COCOS_TS_DEBUG` environment variable to add the reason to each TODO line.
- **DragonBones:** `getComponent(dragonBones.ArmatureDisplay)`, typed
  `@property` fields, `dragonBones.EventObject.*`, `AnimationFadeOutMode`,
  `CCFactory.getInstance()` and the armature API (`armature().animation.fadeIn()`,
  `getSlot()`, `childArmature`, `bone.offset`, `replaceSkin()`...) keep their
  names: the dragonbones module binds them as aliases.
- **Event handlers:** handlers set in the editor (Button `clickEvents`, Toggle
  `checkEvents`, Slider `slideEvents`, EditBox events) become persistent signal
  connections to the generated methods.
- **Always compiles:** every generated file is checked with Blazium's GDScript
  parser and analyzer, and any line it rejects is turned into a TODO. Scripts
  are only attached if they compile. Compiling doesn't mean that a line behaves
  as in Cocos: check the scripts that matter.

## Metadata

Every component without a Blazium equivalent is stored on its node in a
`cocos_components` metadata array. Components that become Blazium nodes are not
stored again: settings of theirs that have no equivalent are lost, with a
warning for the known ones.

```gdscript
{
  "type": "Coin",                       # script class (file name) or cc.* type
  "script": "res://scripts/Coin.gd",
  "script_uuid": "5555...",
  "enabled": true,
  "properties": { "value": 10, "target": ^"Coin" }   # node refs -> NodePath
}
```

Values are converted to Blazium types (vectors, colors, rects, quaternions,
`res://` paths for asset UUIDs, `NodePath`s for node and component references)
and kept in Cocos' coordinate convention. The root node carries `cocos_source`
and, if anything couldn't be converted, `cocos_import_warnings`. The same
warnings are printed in the editor's Output panel.

## Test results

Results on official Cocos samples, each converted into a new project. Every
scene and prefab converts, and nothing crashes.

| Project | Scenes and prefabs | Statements translated | Assets copied | Scenes and prefabs running with no script error |
|---|---|---|---|---|
| cocos-test-projects (v3.8.4) | 329 / 329 | 86 % (4384 / 5079) | 1011 | 304 / 329 |
| cocos-example-physics (3D) | 78 / 78 | 92 % (2823 / 3044) | 163 | 73 / 78 |
| cocos-example-physics (2D box2d) | 35 / 35 | 91 % (366 / 398) | 22 | 35 / 35 |
| cocos-example-ui | 9 / 9 | 94 % (289 / 307) | 312 | 9 / 9 |
| tutorial-mind-your-step-3d | 3 / 3 | 100 % (88 / 88) | 34 | 3 / 3 |
| example-projects (Creator 2.4.3) | 179 / 179 | 65 % (390 / 594), and 144 JavaScript files that aren't converted | 227 | 176 / 179 |

Every generated script compiles: lines that Blazium's GDScript compiler rejects
are turned into TODO comments. The last column plays each scene and prefab on
its own for 30 frames. It counts script errors only: it doesn't compare the
result with Cocos. Most of the remaining errors come from Spine, the render
pipeline, raw mesh data, components a sample never assigns, and code that
follows a statement that was left as a TODO. No converted project contains any
`.scene`, `.fire`, `.prefab`, `.ts` or `.meta` file.

**Test harness, not applicable.** cocos-test-projects includes
`assets/auto-test-case`: 250 scripts of Cocos' own automated screenshot tests.
249 of them import `automation-framework` (`db://automation-framework`), which
isn't part of the project; the version they need (0.4.6) has no public
download, and the older 1.0.0 in the v3.6 branch of cocos-test-projects lacks
functions they call (`waitForFrames`, `beforeClass`, `srandom`…). They are
converted, but the importer reports them separately and leaves them out of
the percentage (with them: 6081 / 7799, 78 %).

UI layout was checked, with the first version of the importer, by rendering each scene at its design resolution and
comparing every Control's rectangle with the one Cocos would produce:

| Project | Within 1 px | Within 1 px, outside scroll views |
|---|---|---|
| cocos-test-projects | 95.4 % (2444 / 2562) | 98.1 % (2313 / 2359) |
| cocos-example-ui | 96.5 % (164 / 170) | 98.1 % (152 / 155) |

The remaining misses are mostly scroll-view content, which opens at scroll
position 0 rather than the scrolled position it was saved in. Text metrics and
Layouts the importer keeps as fixed positions account for most of the rest.

DragonBones: the five DragonBones scenes of cocos-test-projects (and their
prefab) convert to `DragonBonesArmature` nodes, with JSON and binary `.dbbin`
skeletons, meshes and nested weapon armatures. All five run with no script
error.

Skinned characters: the Mind Your Step character imports with 52 bones and all
922 animation tracks. The rest-pose skinning error is about 0.0001 units.

The converted Mind Your Step project runs as a game from its translated scripts
alone, with the OpenGL renderer: Play hides the menu and builds the road, and
clicks make the character jump and update the score. Falling into a gap resets
the game.

Damaged projects: nodes and prefabs that contain themselves are converted once,
absurd numbers are limited, and code that is nested too deeply stays as a TODO.
Unit tests are in `tests/`; run them on a build with `tests=yes`:
`blazium --headless --test --test-case="*CocosImporter*"`. Whole projects are
tested by
[cocos_importer_module_tests](https://github.com/blazium-games/cocos_importer_module_tests).

## Known limitations

- **Scripts are best effort:** what the translator doesn't understand is
  left as TODOs to port by hand (see Scripts). Some translated code behaves
  differently from TypeScript:
  - Lambdas capture outer local variables by value, so an arrow function that
    changes a local of the enclosing method won't change it in GDScript.
  - `a()?.b` on a computed value is read as a plain access, without the null
    check.
  - Vectors are values, so `const v = this.pos; v.x = 1` changes the copy
    only.
  - Touch events on 2D and 3D game nodes (not UI) aren't supported.
  - Indexing a class by name (`(Manager as any)[name]`) and functions used as
    objects are kept as TODOs or fail at runtime.
  - Code that relies on other components having run first, or on engine
    internals, can still raise runtime errors in Blazium.
- **Spine:** Blazium has no Spine runtime, so Spine skeletons are kept as
  metadata.
- **DragonBones:** needs the `dragonbones` module (without it, armatures are
  empty nodes). Animation cache modes are ignored (always real time), sockets
  are plain children that don't follow their bones, and assets loaded by
  script (`resources.load(..., dragonBones.DragonBonesAsset)`) aren't
  translated. A component tint also tints the node's Cocos children.
- **Engine systems are approximations:** custom `.effect` shaders aren't
  converted, so `setProperty` on a uniform that has no `StandardMaterial3D`
  equivalent is only stored (`getProperty` returns it). Sweeps that should
  return every hit (`sweepBox`…) return the closest one. `debugDrawFlags`,
  `resolutionScale` and the profiler's Cocos-specific counters are kept but
  have no effect. `director.root` only provides device information
  (`device.hasFeature`, `capabilities`, `numDrawCalls`) and
  `batcher2D.getFirstRenderCamera`; its render pipeline has no equivalent.
  UI cameras that render into a render texture keep drawing to the screen
  (only 3D cameras are redirected), and Cocos' texture formats and
  clamp/repeat settings of render textures are not applied. A `Graphics` used as a mask stencil is kept hidden and the mask
  clips to its rectangle. Filled sprites (`fillRange`) and changing a
  sprite's `type` at runtime aren't converted.
- **Scroll views:** content starts at scroll position 0. Cocos scenes saved in a
  scrolled state open unscrolled.
- **Layouts:** a Layout whose saved arrangement a container can't reproduce
  keeps its exact positions, which won't re-flow when children change.
- **Missing editor assets:** built-in Cocos editor assets other than the
  primitives, default sprites and default material (`db://internal`) are
  reported as missing.
- **Masks:** inverted, ellipse-on-UI and graphics-stencil masks become rectangle
  masks.
- **Approximations:** joints (wheel suspension, distance ropes, spring
  frequency), particle velocity-over-lifetime and trails, and 2D particle
  radius mode are approximated or skipped. A warning is printed for each.
- **Physics:** gravity is taken from the project's settings (10 m/s², which is
  320 px/s² in 2D), and 3D uses Jolt. It is still a different physics engine, so
  bodies won't move identically.
- **JavaScript projects:** only TypeScript is translated. Creator 2.x projects
  written in JavaScript convert without their code (the values stay as
  metadata), and the report says how many files that is.
- **Button scale transitions, PageView snapping, ellipse and inverted masks,
  additive blending of single sprites:** not converted.
- **Audio looping:** this is a setting on the audio file in Blazium. Looping
  sources are marked with `cocos_loop` metadata.

## Engine change

Outside the module, the project manager and the Tiled importer changed:

- `editor/project_manager/project_converter.{h,cpp}` (new) is the registry of
  importable project types.
- `editor/project_manager/project_manager.{h,cpp}`: the Import button opens a
  menu when converters are registered. It also has the source picker, the
  destination dialog, the progress dialog (with Cancel) and the headless
  finishing pass.
  With no converter registered, Import behaves as before.

- `modules/tiled_importer` and `thirdparty/tileson`: maps saved by older Tiled
  versions crashed or didn't load, compressed layers came out empty, layers
  without a tint were drawn black, tiles that are larger than the grid were cut,
  and maps with external tilesets failed.

DragonBones armatures use the `dragonbones` module, see its README.
