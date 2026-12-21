# Changelog

## [Unreleased]

- Execute bundled Android portable images without requiring AOT native binding.

- Link the portable table operations when opening LÖVE from C, TypeScript or
  JavaScript. Callback assignments update the table read by the game loop.

- Use the JSON module's raw-data codec for audio service messages.

- Pin `audio ff9eb366`, `crypto 116a47f5`, `files a339c98d`, `host 14319703`, `lua 26408316`, `math 4039659b`, `zip c6beebd7`.

- Use `ziran/lua` module tables, result packs and exported language operations
  from native Love APIs. Keep registry values in traced Love native captures,
  independently for each runtime and guest.
- Run image-data pixel callbacks through the Lua module instead of the removed
  runtime byte-map specialization.

- Pin Audio, Files, Math and Zip to the latest committed sibling revisions.

- Restore linking for games using `love.ui` with Ziran’s input composition API.
