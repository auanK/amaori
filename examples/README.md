# Offline library

Run `build/Release/amaori.exe --library examples` from the project root to
browse the sample folders. Add `--pt-BR` for Portuguese controls. The sample
titles use artwork and captions to demonstrate the layout. They contain no games.

## Add a title

Create one folder per title under `local/novels` or `local/games`. For example,

```text
local/novels/My novel/
    game/
    cover.jpg
    metadata.json
```

The folder alone is enough for the title to appear. Reopen the collection
to pick up changes. Keep any installed files in `game/`. This version only
browses the library. Launching and session tracking are still pending.

Use a portrait cover with a 2:3 aspect ratio. Amaori checks `cover.jpg`,
`cover.png` and `cover.jpeg` in that order and crops from the center. A missing
or unreadable image displays the title and a category icon.

All fields in [metadata.json](novels/asakusa/metadata.json) are optional.
Use UTF-8 strings for `title`, `developer`, `genre`, `edition` and `description`,
and an integer for `year`. Missing or invalid metadata falls back to the folder
name. Keep descriptions short enough for four lines on the handheld.

Use the arrows or D-pad to move, Enter or A to open details and Esc or B to
go back. X toggles a favorite. Amaori saves favorites by folder path in
`local/favorites.json`. The launcher works offline.

## Image credits

The three sample covers are prints by Utagawa Hiroshige from *One Hundred
Famous Views of Edo*, 1857. The Metropolitan Museum of Art provides the
images through [Open Access (CC0)](https://www.metmuseum.org/hubs/open-access).

| Folder | Museum record |
| --- | --- |
| `novels/asakusa` | [Asakusa rice fields and festival](https://www.metmuseum.org/art/collection/search/36539) |
| `novels/kamata` | [Plum Garden at Kamata](https://www.metmuseum.org/art/collection/search/53681) |
| `games/ohashi` | [Sudden Shower over Shin-Ōhashi Bridge](https://www.metmuseum.org/art/collection/search/36461) |

The other two folders demonstrate the [Lucide icons](../assets/icons/lucide/LICENSE)
used when a cover is missing.
