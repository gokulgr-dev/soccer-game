# SoccerGame

Catstanbul (Cat) vs Dublin Ducks (Duck): a playable 5v5 match in Unreal Engine 5.8 with C++.
Tasks live in the Linear project **Soccer Game**.

## Getting started

1. Install Git LFS, then clone and run `git lfs pull`.
2. Open `SoccerGame.uproject`. If Visual Studio asks to install missing components, accept: `.vsconfig` lists them.
3. The editor opens `Content/Maps/L_Match`. It streams the art sublevel `L_Match_Art` (Always Loaded).

## Branches

- `main`: the stable build. It only gets a merge at the end of each phase, tagged `phase-1`, `phase-2`, `phase-3`.
- `dev`: the integration branch. Cut every feature branch from `dev` and merge it back through a PR.
- Feature branches: `feature/<phase>-<topic>`. Each Linear issue names its branch.
- Before you open a PR, pull `dev` and fix any conflicts on your own branch.

## Who owns which folder

`.uasset` and `.umap` files are binary and **cannot be merged**. Only the owner edits a file.
Anyone can read or reference it. Adding new files in your own folder is always safe.

| Gokul owns | Asmita owns |
| -- | -- |
| `Source/**`, `Config/**`, `*.uproject` | `Content/Environments/**` |
| `Content/Characters/**` (character BPs, ABP, montages) | `Content/Props/**` (ball mesh, card) |
| `Content/Gameplay/**`, `Content/Input/**` | `Content/UI/**` |
| `Content/Animations/Mixamo/**`, `Content/Retarget/Mixamo/**` | `Content/Animations/Maya/**`, `Content/Imported/Maya/**`, `Content/Retarget/*AS*` |
| `Content/Maps/L_Match.umap` (persistent level, gameplay actors) | `Content/Maps/L_Match_Art.umap` (art sublevel) |
| `Tools/ue_mixamo_*.py`, `Tools/ue_setup_levels.py`, `Tools/ue_anim_bp_setup.py` | `Tools/maya_export.py`, `Tools/ue_import_maya.py`, `Tools/ue_retarget_setup.py`, `Exports/**` |
| | `Content/Audio/**`, `Content/Crowd/**` |

### Editing someone else's file

Lock it first, tell the owner, and unlock it after your merge:

```
git lfs lock Content/Maps/L_Match.umap
git lfs unlock Content/Maps/L_Match.umap
```

`.gitattributes` marks every `.uasset` and `.umap` as lockable, so they stay read-only until you lock them.
