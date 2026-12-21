# Changelog

## [Unreleased]

- Use `ziran/lua` module tables, result packs and exported language operations
  from native Love APIs. Keep registry values in traced Love native captures,
  independently for each runtime and guest.
- Run image-data pixel callbacks through the Lua module instead of the removed
  runtime byte-map specialization.

- Pin Audio, Files, Math and Zip to the latest committed sibling revisions.

- Restore linking for games using `love.ui` with Ziran’s input composition API.
