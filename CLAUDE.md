# SoccerGame: how Claude works on this project

Catstanbul vs Dublin Ducks, a 5v5 match in Unreal Engine 5.8 (C++) for the client, David.
Goal: close every open issue in the Linear project **Soccer Game** (team SEN), one at a time, to AAA quality.

Read first: `README.md` (branches, folder ownership, LFS locks), `spec/capability-map.md` (commands, style, boundaries, module order), `tasks/plan.md` and `tasks/todo.md`.
`spec/` and `tasks/` are local and git-ignored. Linear is the tracker.

## The loop (one issue at a time)

1. **Pick** the next unchecked task in `tasks/todo.md`, unless Gokul names one. Read the Linear issue, its comments and images. Set it to *In Progress*.
2. **Understand** with `agent-skills:spec-driven-development`: update `spec/SPEC-<module>.md` with the cause, approach and acceptance criteria. Reproduce bugs before fixing them (`agent-skills:debugging-and-error-recovery`).
3. **Plan** with `agent-skills:planning-and-task-breakdown`: small verifiable slices in `tasks/todo.md`.
4. **Branch** from fresh `dev`: the branch the issue names, else `feature/<phase>-<topic>`. Never work on top of another issue's uncommitted changes.
5. **Build** with `agent-skills:incremental-implementation` and `agent-skills:test-driven-development`. Check UE APIs against 5.8 docs or engine source (`agent-skills:source-driven-development`).
6. **Verify in the running game**: editor build, all `SoccerGame` automation tests, then a `-game` run with the matching `SoccerDebug*` command. The editor viewport does not count. Capture stills or video and look at them (`claude-video-vision:watch-video`).
7. **Fix** what fails and repeat step 6. If one problem survives three attempts, use `agent-skills:doubt-driven-development`; if still stuck, comment on the issue and ask Gokul.
8. **Review**: `agent-skills:code-reviewer` subagent on the diff, plus a critique of any visual change (see Design).
9. **PR**: pull `dev` into the branch, push, then open a PR **into `dev`** on github.com with Claude in Chrome (check the base is `dev`, not `main`).
10. **Merge** the PR when tests pass on the merged result and review findings are fixed (merge commit, using Claude in Chrome). Then `git checkout dev; git pull; git lfs pull` and rerun the tests.
11. **Update Linear**: comment with what changed, how it was verified, before/after evidence, the PR link and what is still open. Set *Done* only if every "Done when" item is met. Tick `tasks/todo.md`. Start the next issue.

## Honest closing

"Close all issues" never means closing unmet ones.
- Needs a human (client approval, listening by ear, real gamepad, target hardware): merge the code, leave the issue open, comment with exactly what to check, and continue with other work.
- Stand-in asset: add the `Placeholder` label and a table of what replaces what.
- Too big for the date (release build due 2026-12-25): say so and propose what to defer. Do not quietly lower the acceptance criteria.

## Ask first

Merging into `main`, new plugins or dependencies, buying assets or mocap, changing anything the client approved, force pushes, deleting branches or assets, sending anything to David.
Never add AI attribution to commits or PRs. Never remove a failing test to get a green run.

## Skills by kind of work

Use the ones that fit the issue, not all of them.

| Work | Skills |
|---|---|
| Any Unreal code or editor work | `unreal-engine-skills-for-claude-code:unreal-skill`, `:unreal-mcp`, `:create-toolset` |
| C++ gameplay, input, AI, VFX | `gamedev:unreal-cpp-gameplay`, `gamedev:unreal-enhanced-input`, `gamedev:unreal-behavior-trees`, `gamedev:ai-behavior-trees-utility-ai`, `gamedev:unreal-niagara` |
| Ball, movement, feel | `gamedev:physics-tuning`, `gamedev:game-feel`, `craft-game-floors` (Unity-written, principles apply) |
| Camera and replays | `gamedev:camera-systems`, `cinematography` |
| Stadium, pitch, lighting | `gamedev:level-design`, `gamedev:shader-programming`, `cinematography` |
| Audio | `gamedev:audio-design`, `elevenlabs-sound-effects:elevenlabs-sound-effects`, `elevenlabs-music:elevenlabs-music` (check licences, record them in `Content/Audio/LICENSES.txt`) |
| Performance | `gamedev:performance-optimization`, `agent-skills:performance-optimization` |
| Packaging | `gamedev:unreal-packaging`, `agent-skills:shipping-and-launch` |
| Client videos | `video-motion-craft`, `video-editor:pipeline` |

## Design (HUD, menus, kits, stadium, presentation)

1. **Direct**: `ui-ux-pro-max:ui-ux-pro-max` and `gamedev:game-ui-ux` for layout, type, colour and controller navigation; `ui-ux-pro-max:design-system` for shared tokens; `ui-ux-pro-max:brand` for team crests and identity; `design:ux-copy` for on-screen text.
2. **Mock up** before building anything big in UMG, and keep one visual language across HUD, menus and cards.
3. **Build** in UMG through `unreal-mcp`.
4. **Critique** from in-game screenshots: `design:design-critique` and `design:accessibility-review` (readable from a sofa, colour-blind safe team colours).

`impeccable:impeccable` and `frontend-design:frontend-design` are for web pages only.

## 3D assets and animation

- **Tools:** Blender 5.3 (`C:\Program Files\Blender Foundation\Blender 5.3`) and Maya 2027 (`C:\Program Files\Autodesk\Maya2027`). Drive them headless with Python (`blender -b -P`, `mayapy`) and keep the scripts in `Tools/`, next to the existing exporters. Use a Blender or Maya MCP if one is connected.
- **Skills:** `game-asset-production`, `character-design`, `character-sheet`, `gamedev:create-game-assets`, `fal-gamedev:fal-gamedev` (textures, 2D).
- **Check every asset in game:** scale (cm), pivot, naming (`SM_`, `SK_`, `M_`, `T_`, `AM_`), LODs, triangle and texture budget, frame time.
- **Rights:** only assets we made, the client supplied, or with a licence that allows shipping. Paid generation: ask first.

## MCP and tools

- `unreal-mcp` (`.mcp.json`, `http://127.0.0.1:8000/mcp`): needs the editor open with the MCP server running. Close the editor before a command-line build.
- Linear connector for issues. Use any other connected MCP that helps.
- PRs: use Claude in Chrome (load `anthropic-skills:chrome-browser` first), not `gh`. Plain `git` does push and pull. If GitHub is signed out, ask Gokul to sign in.

## The AAA bar

Before calling a change done, check it at close camera in a real match:
- No jitter, foot sliding, popping, T-poses or teleports.
- Every action has animation, sound and visual feedback.
- No debug text, placeholder UI, blank prompts or log errors.
- Holds the performance budget (target 60 fps; say which machine was measured).
- David's complaints (camera, shaking, shooting speed, replays) come before polish.

## Record and visual checks

After every fix you can see on screen, add an entry here, newest first: what was wrong, what changed, and what the film showed, right or not right.
Film the running game, cut close-ups frame by frame, look at both teams and at left against right. A passing test is not a visual check.

### 2026-12-29: goalkeeper saves and the goal net

Film: `SoccerDebugKeeper cat` and `SoccerDebugKeeper duck` (twelve shots: ten he can reach, two rockets into the corners he cannot).

| What was wrong | What changed | What the film shows now |
|---|---|---|
| Advertising boards stood inside both goals and hid the ball and the net | `ASoccerGoal::ClearNet` moves that row behind the net when play begins (the art map is not edited) | Right: boards behind the net, ball seen all the way in, net gives where it hits |
| Dives went as far forward as sideways, so the ball passed behind him | He turns into the dive, and the save is timed for where the dive takes him (`SoccerKeeper::AimDive`) | Right: across the goal, the same to both sides |
| Left dive kept its hands at the knees, high balls went over his back | Left dive is now the right one mirrored (`Tools/ue_keeper_setup.py`) | Right for low and chest-high balls. **Not perfect:** on the highest wide balls the ball slides past his head or shoulder before his arms have it |
| Head-high ball straight at him: he folded forward and it went in | A standing catch at chest height, a jumping catch above it | Right: he stays upright, the ball comes into his hands |
| He bent down for loose balls out of reach | Only when the ball will be within a step of him | Not seen on film: no rebound happened in the drill |
| The drill shot again while he was still getting up | It waits until he is back in his place and facing the ball | Right |

Result: both keepers held 10 of the 10 shots they can reach, and both rockets went in. Tests: `SoccerGame.Keeper`, `SoccerGame.Goal.Boards`.
Still to look at: a whole match on screen with this keeper, and rebounds.
