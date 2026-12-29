# love

The [LÖVE](https://love2d.org) 11 game API for Ziran, written in C. Every
function is a native named `love.<module>.<function>`, so Lua and
TypeScript programs call the same code. This is Ziran's own implementation of
the API, not LÖVE itself.

A Lua program that uses the global `love` gets this module automatically, as
in LÖVE. `conf.lua` beside the entry runs first, then `main.lua`, then the
game loop:

```lua
function love.load()
  ball = love.graphics.newImage("ball.png")
end

function love.update(dt)
  x = (x or 0) + 60 * dt
end

function love.draw()
  love.graphics.setColor(1, 1, 1)
  love.graphics.draw(ball, x, 100)
  love.graphics.print("Hello", 10, 10)
end
```

```sh
./ziran run game/main.lua
./ziran build game/main.lua --target native -o build/game
```

TypeScript, JavaScript, Python, C and Java programs import `love.ts`, assign
callbacks on `open()` and call `run()`. `Data:clone` preserves the concrete data type.
`Data:getFFIPointer` returns no pointer on ZX because it has no LuaJIT FFI.
Pass ordinary lists and records where Lua
passes tables. `tests/coverage/love/languages/` holds the same game in all six
languages.

## Browser host

Build the same Lua entry with `./ziran build game/main.lua --target web`.
The browser package executes its ZX image in the C/Wasm core. The C game loop
uses animation frames; coroutine stacks and protected errors remain in that core.
The WebGL2 window supports keyboard, mouse, multitouch, Unicode text input,
resize and close/reopen. One finger also sends mouse callbacks with `istouch`
set. A cancelled touch releases that button with `presses` set to zero. Closing
a window retains its graphics context for existing images and fonts. Runtime
disposal cancels the loop and releases the context.

The provider bundles Bitstream Vera Sans and Vera Sans Mono with their
redistribution terms. The browser's `love/ui` uses those fonts and the same C
layout, rasterizer and atlas as the native host. WebP decoding and clipboard
operations await browser APIs. Clipboard permission or focus failures raise
protected Lua errors.

Set `ZIRAN_WEB_WAITS=0` for a game that needs no coroutines and none of the calls that
wait, such as `love.timer.sleep`, message boxes and the clipboard. Its engine is smaller
and faster. The Ziran documentation, `docs/web.md`, lists what changes.

`love.ui.open(view, fontPath)` accepts an optional game font path. When supplied,
the view uses this face at each requested size for both layout and painting,
including controls with explicit CSS font families. Closing the view releases
the face. The game's graphics font is unchanged.

Fullscreen and clipboard access are subject to browser permissions and user gestures.

## API highlights

| Module | Functions |
| --- | --- |
| `love` | `load`, `update`, `draw`, `quit`, `keypressed`, `keyreleased`, `textinput`, `mousepressed`, `mousereleased`, `mousemoved`, `wheelmoved`, `resize`, `focus`, `mousefocus` callbacks; `love.conf`; custom `love.run`; `getVersion` |
| `graphics` | `setColor`, `setBackgroundColor`, `clear`, `present`, `origin`, `translate`, `rotate`, `scale`, `shear`, `push`, `pop`, `transformPoint`, `inverseTransformPoint`, `setLineWidth`, `setPointSize`, `setBlendMode`, `setScissor`, `intersectScissor`, `getWidth`, `getHeight`, `getDimensions`, `setDefaultFilter`, `rectangle` (rounded), `circle`, `ellipse`, `arc`, `line`, `polygon`, `points`, `applyTransform`, `replaceTransform`, `getColorMask`, `setColorMask`, `getRendererInfo`, `getSystemLimits`, `newParticleSystem`, `draw` with particles and quads, `newImage`, `newQuad`, `newCanvas`, `setCanvas`, `newMesh` (editable vertices, maps, ranges, points, fan, strip and triangles), `newSpriteBatch`, `newText`, stencil actions, depth tests, winding and cull modes, `newFont` (without a file, the system sans-serif with missing glyphs from other system fonts), `setFont`, `setNewFont`, `getFont`, `print` and `printf` (coloredtext, wrapping, alignment) |
| `image` | `newImageData` (RGBA8 and RGBA16, including native-endian raw byte strings) with `getPixel`, `setPixel`, `getFormat`, `getSize`, `getString`, independent `clone`, callback-based `mapPixel` and clipped `paste` |
| `window` | Modes, displays and orientation, title and icon, focus, safe area, position, minimization, maximization, attention and message boxes |
| `data` | Byte buffers, views, hashing, compression, encoding and binary packing |
| `video` | Ogg Theora playback, indexed seeking and texture drawing on Linux and the browser |
| `thread` | Compiled Lua workers, named and anonymous channels, acknowledgements, atomic operations and error events |
| `touch` | Active contacts, positions, pressure and touch events |
| `event` | `push`, `quit`, `poll`, `pump`, `wait`, `clear` |
| `keyboard`, `mouse` | `isDown` and `isScancodeDown` validate the complete LÖVE 11.5 vocabularies, accept variadic names or one flat table, and track held keys by physical scancode; `setKeyRepeat`, `hasKeyRepeat`, `setTextInput`, `hasTextInput`; `getPosition`, `getX`, `getY`, `setVisible`, Linux system cursors through `isCursorSupported`, `getSystemCursor`, `setCursor`, and `getCursor`; `hasScreenKeyboard`, `showScreenKeyboard`, `hideScreenKeyboard` on Android and the browser; `setGrabbed`, `getGrabbed`, `isGrabSupported`, `setRelativeMode`, `getRelativeMode`, `isRelativeSupported` (the desktop keeps the pointer recentered, the browser uses pointer lock) |
| `timer` | `getTime`, `getDelta`, `getFPS`, `getAverageDelta`, `step`, `sleep` |
| `filesystem` | `newFile`, `newFileData`, `read`, `write`, `append`, `getInfo`, `exists`, `isDirectory`, `isFile`, `getRealDirectory`, `createDirectory`, `remove`, `getDirectoryItems`, `lines`, `setIdentity`, `getIdentity`, `getSaveDirectory`, `getSource`, `getSourceBaseDirectory`, `getWorkingDirectory`, `getUserDirectory`, `getAppdataDirectory`, `isFused`, `flush`, `isReady` |
| `math` | `random`, `randomNormal`, `setRandomSeed`, `getRandomSeed`, `getRandomState`, `setRandomState`, `newTransform` (composition, inverse and matrix layouts), `newBezierCurve` (editable controls, evaluation, derivatives, segments and render subdivision), `noise`, `colorFromBytes`, `colorToBytes`, `isConvex`, `triangulate` (flattened triangle components), `gammaToLinear`, `linearToGamma` (with an optional base), `newRandom` returning a `Random` object with `random`, `randomNormal`, `setSeed`, `getSeed`, `getState` and `setState` |
| `font` | TrueType rasterizers, hinting, BMFont and image fonts, glyph metrics, fallbacks and independent glyph bitmaps |
| `joystick` | SDL and browser controller input, SDL-style mappings, virtual controllers, input events and vibration where supported |
| `physics` | Worlds, rigid bodies, fixtures, contact callbacks, queries, eleven joint types, meter scale and circle, convex polygon, rectangle, edge and chain shapes. Query vertices, neighboring edges, transformed bounds, mass, inertia, point containment and ray intersections. |
| `sound` | `newSoundData` and `newDecoder` for interleaved 8-bit and 16-bit PCM WAV. Supports channel access, block decoding, seeking and independent decoder copies. |
| `audio` | Static, streaming and queued sources, playback control, positional sound, distance models, filters, effect buses and recording |
| `system` | OS, processor count, locales, URLs, clipboard, vibration and power information |

The renderer also supports shaders, multiple render targets, layered textures,
instanced draws and screenshot callbacks. RGBA16 images preserve channel precision
through PNG encoding and decoding. WebGL 2 stores RGBA16 images in RGBA32F
textures and requires `EXT_color_buffer_float` and `OES_texture_float_linear`
for mipmaps and filtering. For RGBA8, `ImageData:encode` writes PNG, BMP
and TGA images, plus JPEG on Linux and the browser. ZIP archives and directories
can be mounted on the virtual search path.

`love.system.getPowerInfo()` queries the local host. Ziran also accepts a Linux
power-supply uevent string as an optional argument to decode a separate device's
power state, percentage and remaining time without changing the host reading.

Files are read from the save directory (`~/.local/share/love/<identity>`)
first and then from the game's folder; writes go to the save directory.
`File` supports closed, read, write and append modes, byte offsets, line
iteration and unbuffered, line-buffered or fully buffered writes. `File:flush`
drains that handle's write buffer. Use `love.filesystem.flush` to commit the
save tree to browser storage. `FileData` owns the filename and bytes.
`newFileData` ignores legacy decoder arguments. Use `love.data.decode` to decode
Base64 before creating the file. Reads
accept `"string"` or `"data"` as the first argument and return the byte count
alongside the result. `getRealDirectory` reports the search root for a virtual
path, including files in subdirectories.

On X11 and the web, `love.filedropped(file)` receives a closed, read-only
`DroppedFile`. The X11 provider accepts local regular files over Xdnd and
reports the absolute filename. The browser provides the transferred bytes and
basename. The file can be read, closed and reopened after the callback returns.
`release()` frees the retained stream or browser buffer. The drop grants no
additional filesystem search paths.

`mountFullPath` and `unmountFullPath` accept absolute directory paths for
read-only mounts. These functions use the LÖVE 12 API.

`love.image.isCompressed` recognizes KTX 1.1 headers. `newCompressedData`
reads single-face 2D KTX files or FileData, validates the block sizes and exposes
individual mip dimensions and the concatenated compressed bytes. To draw, pass a
filename, FileData or CompressedImageData to `love.graphics.newImage`. Supply a
single level or a complete mip chain. `love.graphics.getImageFormats()` reports
which formats the renderer accepts on the current device. The renderer uses
linear OpenGL formats with gamma correction disabled.

Images decode with stb_image (PNG, JPEG, BMP, TGA, GIF) and libwebp (WebP).

`love.filesystem.load` and `love.thread.newThread` run Lua files of the project
and code written as text in the source. The compiler builds them into the
program: the named file, or every Lua file of the project when the name is not
known. Text that is made or changed while the program runs cannot be loaded.

`love.graphics.newImage` also accepts an image resource imported by a Ziran
module. `love.graphics.newFont(resource, size)` reads an imported TrueType or
OpenType font, including the first face of a font collection. A guest can load
fonts registered in its own image. The default font is a system sans-serif at
12 pixels.

For an embedded guest with `love-draw` and `love-audio`,
`love.audio.newSource(resource, "static")` plays a WAV or Ogg resource imported
into that guest's own image. The source controls its own one-shot voices.

## Ziran views in a game

`love/ui` shows one Ziran view inside the game window: an element, or a
function that returns one, from any TSX, Lua or C module. The UI core lays it
out with its stylesheets and love's renderer paints it, so the same view works
wherever the game runs. The game decides where it appears and passes its
input on; each handler returns true when the view used the event.

```lua
local ui = require("love.ui")
ui.open(entity.profileView({ app = "shovey", language = "en", ... }))

function love.draw()
  ui.draw(16, 64, 448, 640)
end

function love.mousepressed(x, y, button, istouch)
  ui.mousepressed(x, y, button, istouch)
end
```

The handlers are `mousepressed`, `mousemoved`, `mousereleased` (touch taps
click, touch drags scroll with momentum), `wheelmoved`, `keypressed`,
`textinput` and `back`, which closes the view's own menus and dialogs first.
Pass the `presses` argument through to `mousereleased` for touch cancellation.
`close` and `isOpen` end and query the view. Native builds use system fonts
named in the view's CSS. Browser builds support `system-ui`, `sans-serif` and
`monospace` with the bundled fonts.
SVG images and 3D scenes are not painted in games yet.

## Platforms

Linux opens an X11 window with an OpenGL ES 3.0 context through EGL. Android
runs the game in a NativeActivity with an OpenGL ES 3.0 surface, touch,
the on-screen keyboard and the clipboard. The browser runs the same C core
compiled to WebAssembly against a WebGL 2 canvas: the ZX image and module
hosts are fetched once, pointer grab and relative mode use pointer lock
(after a user gesture), and the save directory lives on IndexedDB. Writes
stay in memory until `love.filesystem.flush()` returns true (the browser
IndexedDB commit or native fsync of the save tree); `isReady()` reports
whether persisted storage is loaded and safe to read (desktops are always
ready; a blocked browser database never hydrates), and `isMissing(path)`
answers true only in that ready state so callers can tell an absent
record apart from unloaded storage.

Desktop games that require one writer for a save directory can set
`exclusiveSave = true` in `love.conf`. LÖVE locks the selected directory
before opening the window and keeps the lock until the process exits.

As in LÖVE's high-DPI mode, games draw in density-independent units.
`love.graphics.getDPIScale()` is the display density on Android (160 dpi per
unit, as with Android's dp) and 1 on desktops. Window and graphics sizes,
touch and mouse positions are in units; fonts and `love/ui` shapes are
rasterized at the device's pixel density. On Android the game fills the
area between the status and navigation bars; the bars' own pixels stay
black.

## Reusable C interfaces

`ziran/math` owns geometry, dynamics, collision detection, constraints and affine
batch primitives. `ziran/host` owns controller mapping, input sampling,
power-supply parsing and channel queues. `ziran/raster` handles font and image
codecs and Theora streams. Binary layouts, compression and hashing live in
`ziran/bytes`, `ziran/zip` and `ziran/crypto`. `ziran/audio` owns the mixer,
listener, filters, effects and recording buffers.
The compatibility layer handles pixel-to-metre conversion, runtime objects,
callbacks and GPU submission. Include `raster.h` to extract glyphs from a
TrueType face without initializing the window or a Lua runtime.

The solver resolves one contact point per convex pair. Bullet motion uses
bounded substeps. Dense stacks and high-speed impacts can differ from Box2D.

## Scope

The [coverage report](https://ziran-lang.org/coverage#love) tracks the pinned
11.5 API inventory. An exercised entry can have additional variants. The
measured hosts are Linux and Chromium. Canvas targets are 2D, editable image
pixels use RGBA8, and screenshot destinations accept callbacks or filenames.
Lua workers use cooperative fibers with separate environments and share the
runtime. They do not execute CPU-intensive Lua code in parallel. Browser audio
requires trusted activation and microphone permission for recording. The
recording API currently exposes the default input. Each source can route a
single filtered send to one of the shared effect buses.
