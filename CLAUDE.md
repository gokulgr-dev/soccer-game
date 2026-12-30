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

### 2026-12-30: feet that grip, real starts, turning on the spot

Film: `SoccerDebugMoves cat` and `duck` (new: on the spot, starts, changes of pace, curves, stops out of every kind of step), and an AI match.

| What was wrong | What changed | What the film shows now |
|---|---|---|
| A standing man who was turned spun like a statue | He steps round, one foot at a time (`FSoccerFootwork`, Shuffle) | Right for the Duck, both ways |
| He glided out of a stand | One foot pushes off, the other takes the first step, and the run joins in on the right foot (Start) | Right for both teams |
| Feet dragged while the speed changed | A foot that is down stays where it came down (`FSoccerAnimInstanceProxy::Grip`) | Right |
| After a stop the feet slid together | He gathers them in small steps | Right |
| Head, shoulders and hips turned as one | The shoulders go first | Right |
| First version: out of side-steps and steps back his legs twisted up to 150 degrees (found in review, not on film) | He only brakes in one long step when he runs the way he faces; else his feet stay down and he gathers them | Right for both teams |
| Curves run upright | Bank 22 degrees, was 16 | Right for both teams |
| At 30 fps a slide went blind for its last 33 ms of aiming and missed a ball just touched on | The last frame counts too (`TickTackle`) | Not filmed; tested |

`SoccerGame.Movement.FeetGrip`, 20 moves, both teams, 60 and 30 fps, same rule for both: the old code is over the limit in 53 of 80, the new code in none; the worst slip was 45 cm and is 8 cm (starting backwards).
The body's pose is made every frame for everybody now: thinning it out by distance saved nothing (24 pose tasks a frame, 15.1 ms of worker time, both ways).
Lesson: with all numbers good the Duck stood with his feet pulled up for a second after he was put somewhere else. Only the film showed it.
Still to look at: starting backwards, walking keepers in their ready stance close up, a human at the controls.

### 2026-12-30: slide tackles by the leg, and falls that fit together

Film: `SoccerDebugTackles cat` with `Soccer.MomentReplays 0` (the Duck follows by itself), slides from both sides at a man on the run, at 15 frames a second.

| What was wrong | What changed | What the film shows now |
|---|---|---|
| The ball jumped away with the tackler still a metre off, even from behind his back | Each leg is swept against the ball (`Combat/SoccerTackle`); the ball leaves from that contact; the slide turns up to 40 degrees to meet it | Right for both teams: the ball stays with the runner until the leg is there |
| A foul or a hit without a touch | The leg or the sliding body has to meet the man; ball first is fair | Right |
| Slides went past the ball: he went in at the last moment his leg could get there, and by then it was on its way back (the Cat won 3 of 16 in a test) | He goes in only if his leg is there within 0.35 s, and he watches the ball for the first 0.2 s of the slide | Right: all 11 filmed slides win the ball. A film before this change showed 4 of 10 |
| A tackled man never went down | Hit hard enough he falls, front or back, with the speed he had; less and he stumbles | Both falls seen, the Cat only. The one onto the front was in a match, from behind and partly out of the picture. **Not seen on film:** the Duck going down |
| He flipped over on the ground before he got up | Fall, lying and getting up made as one chain for each side (`Tools/loco_loops.py falls`), and he needs 0.6 s to find his balance | Right |

AI matches, 20 minutes: 5 slides a minute, 69% win the ball, 24% take the man without it, 2 men a minute go down.
What the referee would not whistle brings nobody down: he only stumbles.
Lesson: 94 tests passed while most staged slides missed. `SoccerGame.Combat.TackleSweep` now starts the slide at every point of the stride.
**Not perfect:** the tackler's body goes through a man lying on the ground; the brim of the Cat's hat goes through the grass for a few frames in the roll and in getting up off his front.
Still to look at: the flying kick still goes by distance; an AI slide that takes only the man is not whistled (`bAIPlainContactIsFoul`).

### 2026-12-30: key moments shown again at once (dribble, slide, block, save)

Film: `SoccerDebugMoments cat` and `duck` with `Soccer.MomentReplays 2` (dribble, slide, block, each to both sides), `SoccerDebugKeeper cat` for saves. First camera and close-up of each, frame by frame.

| What was wrong | What changed | What the film shows now |
|---|---|---|
| Dribbles, tackles, blocks and saves were over before you saw them | The match stops, the moment is shown twice: a low camera as in the client's pictures, then a slow close-up of the face; one press skips it | Right for both teams |
| The Cat's head went into the grass in a slide | Slide made again from the capture: feet first, chest up (`Tools/loco_loops.py`) | Right |
| Nobody reacted to a hard ball | The Duck's hands come up, the Cat stumbles with his arms out | Right. **Not perfect:** nobody throws himself in front of the ball |
| Pink skin came through the Cat's jacket in dives, slides and blocks | It was the bust of his MetaHuman head; inside the collar it is white now (`Tools/ue_cat_under.py`) | Right, face unchanged |
| No grass in a slide | `ASoccerTurf` throws up blades, the same ones in the replay | Right. First tries were too thin to see, then looked like confetti |
| Full dives got no replay: the ball was a little too slow | A dive counts by itself | Right |

Films were made small (640x360) with little texture memory: do not judge sharpness from them.
Still to look at: the Duck keeper's save replay, 1080p speed, a packaged build. The crowd stands still while a key moment is shown. The Duck's leg pokes through the raincoat in a slide.

### 2026-12-30: a full house of different people

Film: `Soccer.CrowdReel 23 7` (Cat goal, camera in the stand), `Soccer.CrowdReel 22 -6` (Duck goal), `Soccer.CrowdShots`, `Soccer.CrowdLook` from three metres. Both ends, North close up, all stands from afar.

| What was wrong | What changed | What the film shows now |
|---|---|---|
| Every fan was the same man, with a bodybuilder's back, a bent left arm and holes for eyes | Twelve people built in Blender from him (`Tools/crowd_people.py`): men and women, hair, beards, caps, scarves, five skin tones | Right: no two neighbours alike |
| Skin and dark specks through the shirts | The hidden body is deleted instead of tucked in | Right, also with arms up |
| Seats 2 m apart, blocks for chairs | Gaps closed to 67 cm, a moulded seat, 5% left empty: 2,358 fans | Right: full stands |
| Cat and Duck shirts mixed everywhere, seats in four colours | Cats fill the East end, Ducks the West, the touchlines fade from one to the other; seats red or green | Right |
| Football shirts were plain | Stripes, hoops, sleeves, bands, a badge; one in three wears everyday clothes | Right. **Not perfect:** the badge and chest hoops bend when the arms go up |

Speed (AMD 860M laptop on a low battery, 1066x666, fixed cameras, back to back; GPU time of the crowd alone): match camera 1.4 ms, the map's old crowd 2.4 ms. Zoomed in on the stands (lens 38) about 3.9 ms, the old crowd 0.5 ms.
Do not compare fps from SoccerDebugAIMatch runs: every match is another one, and the same build gave 29 to 40 fps.
The first start after the material changes shows black fans for some seconds while the shaders compile; later starts do not.
Still to look at: 1080p speed, a packaged build, aisles and stairs between the blocks.

### 2026-12-29: one fan to a seat, and a crowd that moves

Film: `Soccer.CrowdReel 23 7` (goal reaction until they sit again), plus `Soccer.CrowdShots` and `Soccer.CrowdLook` stills. North stand close up, all four stands from afar.

| What was wrong | What changed | What the film shows now |
|---|---|---|
| Two overlapping fans and two chairs on every seat | `ASoccerCrowdManager::FillBowl` keeps one of each at match start (960 of 1,984 fans); the locked art map is not edited | Right: one man, one chair |
| Chairs stood sideways with the seat on the floor, feet hung over the next row | Chairs face the pitch at sitting height, fans sit back on their own step | Right |
| Fans sat like statues and tilted their heads together | 15 new motions baked in Blender, a different one for each man, heads follow the ball | Right |
| Fans snapped from sitting to cheering | They stand up, cheer, and sit down again, each at his own moment | Right, both ways |
| First version: arms stretched while two motions mixed | The shader puts the arms together joint by joint | Right |
| Skin and dark spots on the shirts | Sleeves follow the arms, body tucked in, dents in the shirt lifted | **Not perfect:** very close up, a dark speck or a thin line of skin on the left sleeve of some cheering fans, and a sliver behind the shoulder of a leaning one |

Speed (AMD 860M laptop on battery, 1066x666): 38.6 fps, was 35.5 with the old crowd. Tests: `SoccerGame.Camera.CrowdOnePerSeat`, `CrowdSwitch`, `CrowdMood`, `CrowdSeats`.
Still to look at: 1080p speed, and whether seats 2 m apart look too empty. All fans still share one face and body.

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
