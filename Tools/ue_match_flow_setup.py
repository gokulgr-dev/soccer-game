"""SEN-108: set the two ASoccerGoal triggers in /Game/Maps/L_Match so a goal needs the WHOLE ball over the line.

The trigger box is 100 cm deep (extent X 50). Its front face used to sit exactly on the goal line (centre at +-5300), so the
goal fired when the ball's edge reached the line, before it was over. The ball radius is 11 cm, so the front face goes 22 cm
behind the line: the ball's trailing edge has crossed the line when its leading edge touches the box.

Run: UnrealEditor-Cmd.exe SoccerGame.uproject -run=pythonscript -script=Tools/ue_match_flow_setup.py
Safe to run twice (it sets absolute positions).
"""
import unreal

GOAL_LINE_X = 5250.0
BALL_DIAMETER = 22.0
BOX_HALF_DEPTH = 50.0
CENTRE_X = GOAL_LINE_X + BALL_DIAMETER + BOX_HALF_DEPTH  # 5322

les = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
eas = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
les.load_level("/Game/Maps/L_Match")

found = 0
for actor in eas.get_all_level_actors():
    if actor.get_class().get_name() != "SoccerGoal":
        continue
    loc = actor.get_actor_location()
    sign = 1.0 if loc.x > 0 else -1.0
    actor.set_actor_location(unreal.Vector(sign * CENTRE_X, loc.y, loc.z), False, True)
    unreal.log("SEN108 %s -> x=%.0f (was %.0f)" % (actor.get_actor_label(), sign * CENTRE_X, loc.x))
    found += 1

assert found == 2, "expected 2 SoccerGoal actors in L_Match, found %d" % found
les.save_current_level()
unreal.log("SEN108 L_Match saved")
