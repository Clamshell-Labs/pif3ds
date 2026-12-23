# Phase 0 audit scripts

Read-only helpers used to produce `docs/FINDINGS.md`. They load RPG Maker XP /
Essentials Marshal data with permissive class stubs (`mload.rb`). They never
write into the game directory.

```sh
ruby -Itools/audit -rmload tools/audit/mapscan.rb /path/to/game/Data/ build/audit/maps.json
ruby -Itools/audit -rmload tools/audit/closure.rb /path/to/game/Data/ build/audit/scope.json
```

`scope.json` is a JSON array of in-scope map ids (see FINDINGS §6).
