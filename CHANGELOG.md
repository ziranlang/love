# Changelog

## [Unreleased]

- A web game that leaves fullscreen right after asking for it no longer stays in fullscreen.
- The error screen shows the message of a Python or JavaScript error.
- Windows games with interface views build again and follow the light, dark and reduced motion settings.
- Installed games now build with the X11 file drop and Lua range headers.
- Tapping a web game on Android no longer tints the whole game blue.
- Web games build without Asyncify with `ZIRAN_WEB_WAITS=0`: frames need about a third less time on a slow phone.
- Reading a saved or missing file on the web takes far less time.
- Drawing calls no longer make a new empty result each time, which saves about a tenth of a busy frame on a slow phone.
- Linux games use the hardware GPU in nested X11 sessions with `ZIRAN_X11_GPU=device`.
- Linux games open on NVIDIA's own driver again.
- Clipped lists and views keep partial redraws on displays without a graphics card.
- Games with a Ziran view open again on Linux with the current SDK.
- Clone sound samples and font glyphs independently through `Data:clone`.
- Receive dropped files on X11 and browser canvases as read-only `DroppedFile` objects.
- `newFileData` keeps raw bytes unchanged when passed an obsolete decoder argument, matching LÖVE 11.5.
- Preserve 16-bit RGBA channels in ImageData, PNG files and textures, including WebGL 2 uploads and clipped pastes between 8-bit and 16-bit images.
- Mesh vertex maps accept packed indices from LÖVE Data objects.
- LÖVE objects expose their concrete type and inherited types through `type()` and `typeOf()`. Releasing an image, image data or quad twice returns false.
- Linux keeps compatible sprite batches in partial redraws. Reading a canvas preserves the current draw target.
- Image pastes share whole images until edited and expand complete tile grids one band at a time.
- Physics batches position and velocity checks, skips separated paths and preserves stationary sensor contacts.
- Lua games pass binary strings directly to data, image and file operations and avoid extra copies for data options and hash results.
- The next Lua compiler can batch table operations, record loops, scrolling sprites, sample and pixel loops, transforms, color callbacks, drawing, event pushes, polls and packet checks.
- Android keyboard events now report single letters and digits correctly.
- Linux game windows show their packaged icon and identify their launcher.
- Texts and fields of a Ziran view in a game order Arabic and Hebrew beside Latin words and numbers; this needs the next Ziran.
- Ziran views tell the layout how far a font goes above and below its line; this needs the next Ziran.
- Shadows of round boxes in a game's views have no gap to their box and follow all four corners; this needs the next Ziran.
- A field in a game's view gets the phone keyboard it asks for, such as digits for a PIN; this needs the next Ziran.
- The wheel scrolls a Ziran view in a game at once, also when the mouse hasn't moved since the view opened.
- Ziran views in a game show `inset` box shadows; this needs the next Ziran.
- Ziran views in a game keep fractional font sizes; this needs the next Ziran.
- Large games start faster on Android: a function is checked and unpacked when it is first called. Shovey takes 2.5 s instead of 3.0 s on a Moto e6 play.
- Games that show Ziran views link with the next Ziran, which names the fonts before it measures text.
- Android keeps its start picture until a game shows its first one, instead of a black window.
- Games run in browsers from every language, also without promises of their own.
- An Android game in the background waits without using the processor; its sound pauses and `love.visible` tells the game.
- Android sends all batches of a picture through one buffer, so phones no longer stutter in their graphics driver.
- Games that show Ziran views link again on Android, Linux and Windows.
- Ziran views inside a game draw their CSS borders, single sides, dashes and gradients, and keep to the game's window on Linux.
- Translucent parts of Ziran views show inside a game again.
- `love.filesystem.load` and `love.thread.newThread` run the project's own Lua files again.
- `Channel:performAtomic` returns every result of its function again.
- `love.ts` declares the whole official 11.5 API: 139 functions and the object methods it lacked.
- Every function takes ordinary lists and records, so games in TypeScript, JavaScript, Python, C and Java pass them as they are.
- Optional arguments a caller leaves out no longer count, so `math.random(6)` works outside Lua.
- Execute bundled Android portable images without requiring AOT native binding.
- Link the portable table operations when opening LÖVE from C, TypeScript or JavaScript. Callback assignments update the table read by the game loop.
- Use the JSON module's raw-data codec for audio service messages.
- Pin `audio ff9eb366`, `crypto 116a47f5`, `files a339c98d`, `host 14319703`, `lua 26408316`, `math 4039659b`, `zip c6beebd7`.
- Use `ziran/lua` module tables, result packs and exported language operations
  from native Love APIs. Keep registry values in traced Love native captures,
  independently for each runtime and guest.
- Run image-data pixel callbacks through the Lua module instead of the removed runtime byte-map specialization.
- Pin Audio, Files, Math and Zip to the latest committed sibling revisions.
- Restore linking for games using `love.ui` with Ziran’s input composition API.
