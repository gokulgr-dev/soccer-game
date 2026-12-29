#include "SoccerBall.h"
#include "SoccerCharacter.h"
#include "SoccerGoal.h"
#include "AI/SoccerFormation.h"
#include "SoccerPlayerController.h"
#include "InputAction.h"
#include "InputMappingContext.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSoccerPassTargetTest, "SoccerGame.Controls.PassTarget",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSoccerPassTargetTest::RunTest(const FString& Parameters)
{
	const FVector From = FVector::ZeroVector;
	// Ahead (+X), ahead-left at ~27 deg (dot 0.89), straight left (dot 0), behind (dot -1).
	const TArray<FVector> Mates = { FVector(1000.f, 0.f, 90.f), FVector(1000.f, 500.f, 90.f), FVector(0.f, 1000.f, 90.f), FVector(-1000.f, 0.f, 90.f) };

	TestEqual(TEXT("Aim straight ahead picks the mate ahead"), ASoccerCharacter::ChoosePassTarget(From, FVector(1, 0, 0), Mates, 0.7f), 0);
	TestEqual(TEXT("Aim between picks the closer angle"), ASoccerCharacter::ChoosePassTarget(From, FVector(1, 0.6f, 0), Mates, 0.7f), 1);
	TestEqual(TEXT("Aim left picks the mate on the left"), ASoccerCharacter::ChoosePassTarget(From, FVector(0, 1, 0), Mates, 0.7f), 2);
	TestEqual(TEXT("Nobody within the cone (dot 0.7) means a blind pass"),
		ASoccerCharacter::ChoosePassTarget(From, FVector(0, -1, 0), Mates, 0.7f), INDEX_NONE);
	TestEqual(TEXT("Height difference doesn't change the pick"),
		ASoccerCharacter::ChoosePassTarget(FVector(0, 0, 500), FVector(1, 0, 0), Mates, 0.7f), 0);
	TestEqual(TEXT("No candidates"), ASoccerCharacter::ChoosePassTarget(From, FVector(1, 0, 0), {}, 0.7f), INDEX_NONE);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSoccerPromptLabelsTest, "SoccerGame.Controls.PromptLabels",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSoccerPromptLabelsTest::RunTest(const FString& Parameters)
{
	const UInputMappingContext* IMC = LoadObject<UInputMappingContext>(nullptr, TEXT("/Game/Input/IMC_Soccer.IMC_Soccer"));
	const UInputAction* Pass = LoadObject<UInputAction>(nullptr, TEXT("/Game/Input/IA_Pass.IA_Pass"));
	const UInputAction* Aggressive = LoadObject<UInputAction>(nullptr, TEXT("/Game/Input/IA_AggressiveTackle.IA_AggressiveTackle"));
	if (!TestNotNull(TEXT("IMC_Soccer"), IMC) || !TestNotNull(TEXT("IA_Pass"), Pass) || !TestNotNull(TEXT("IA_AggressiveTackle"), Aggressive))
	{
		return false;
	}

	for (const FEnhancedActionKeyMapping& Mapping : IMC->GetMappings())
	{
		TestTrue(TEXT("The help key does nothing else: ") + Mapping.Key.ToString(), Mapping.Key != ASoccerPlayerController::ControlsHelpKey() && Mapping.Key != EKeys::Gamepad_Special_Left);
	}
	TestTrue(TEXT("The controls show in the first minute"), ASoccerPlayerController::ShowsPrompts(false, false, 10.f));
	TestFalse(TEXT("and are gone after it"), ASoccerPlayerController::ShowsPrompts(false, false, 61.f));
	TestTrue(TEXT("A red card's choices show even then"), ASoccerPlayerController::ShowsPrompts(true, false, 61.f));
	auto Label = [IMC](const UInputAction* Action, bool bGamepad) { return ASoccerPlayerController::GetPromptLabel(IMC, Action, bGamepad).ToString(); };
	TestEqual(TEXT("Argue, keyboard"), Label(Pass, false), TEXT("E"));
	TestEqual(TEXT("Argue, gamepad"), Label(Pass, true), TEXT("A"));
	TestEqual(TEXT("Shove ref, keyboard"), Label(Aggressive, false), TEXT("F"));
	TestEqual(TEXT("Shove ref, gamepad"), Label(Aggressive, true), TEXT("Y"));
	const UInputAction* Walk = LoadObject<UInputAction>(nullptr, TEXT("/Game/Input/IA_Walk.IA_Walk"));
	TestTrue(TEXT("Walk is on a key"), Walk && Label(Walk, false).Contains(TEXT("Ctrl")));
	TestTrue(TEXT("...and the controller knows it"), Walk && GetDefault<ASoccerPlayerController>()->WalkAction == Walk);
	TestEqual(TEXT("An unbound action is visibly unknown"), Label(NewObject<UInputAction>(), false), TEXT("?"));
	TestEqual(TEXT("No mapping context is visibly unknown"), ASoccerPlayerController::GetPromptLabel(nullptr, Pass, false).ToString(), TEXT("?"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSoccerPassSpeedTest, "SoccerGame.Controls.PassSpeed",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSoccerPassSpeedTest::RunTest(const FString& Parameters)
{
	const FVector2f Range(700.f, 2600.f);
	TestEqual(TEXT("Short pass is clamped to the minimum"), ASoccerCharacter::ComputePassSpeed(0.f, 450.f, 0.85f, Range), 700.f);
	TestEqual(TEXT("Mid pass is linear"), ASoccerCharacter::ComputePassSpeed(1000.f, 450.f, 0.85f, Range), 1300.f);
	TestEqual(TEXT("Long pass is clamped to the maximum"), ASoccerCharacter::ComputePassSpeed(10000.f, 450.f, 0.85f, Range), 2600.f);
	TestTrue(TEXT("Longer passes are harder"),
		ASoccerCharacter::ComputePassSpeed(1500.f, 450.f, 0.85f, Range) > ASoccerCharacter::ComputePassSpeed(1000.f, 450.f, 0.85f, Range));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSoccerShotVelocityTest, "SoccerGame.Controls.ShotVelocity",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSoccerShotVelocityTest::RunTest(const FString& Parameters)
{
	const FVector Ball(3250.f, 0.f, 11.f);   // 20 m out, central
	const FVector Goal(5250.f, 0.f, 0.f);    // +X goal line
	const FVector2f Speed(1400.f, 3200.f), Height(20.f, 190.f);
	const float G = 980.f;

	const FVector Weak = ASoccerCharacter::ComputeShotVelocity(Ball, Goal, FVector(1, 0.3f, 0), 0.f, 300.f, Speed, Height, G);
	const FVector Hard = ASoccerCharacter::ComputeShotVelocity(Ball, Goal, FVector(1, 0.3f, 0), 1.f, 300.f, Speed, Height, G);
	TestNearlyEqual(TEXT("No charge = minimum horizontal speed"), (float)Weak.Size2D(), 1400.f, 1.f);
	TestNearlyEqual(TEXT("Full charge = maximum horizontal speed"), (float)Hard.Size2D(), 3200.f, 1.f);
	TestTrue(TEXT("Shot goes toward the goal"), Hard.X > 0.f);
	TestTrue(TEXT("Stick toward +Y picks the +Y corner"), Hard.Y > 0.f);
	TestTrue(TEXT("Stick toward -Y picks the -Y corner"),
		ASoccerCharacter::ComputeShotVelocity(Ball, Goal, FVector(1, -0.3f, 0), 1.f, 300.f, Speed, Height, G).Y < 0.f);
	TestTrue(TEXT("Loft is capped (no lobs)"), Weak.Z <= 0.35f * 1400.f + 0.01f && Hard.Z <= 0.35f * 3200.f + 0.01f);
	TestTrue(TEXT("Over-range charge is clamped"),
		ASoccerCharacter::ComputeShotVelocity(Ball, Goal, FVector(1, 0, 0), 5.f, 300.f, Speed, Height, G).Size2D() <= 3200.f + 1.f);

	// Ignoring drag, a full-power shot should arrive under the bar (244 cm) at the goal line.
	const float T = (5250.f - 3250.f) / Hard.X;
	const float ZAtLine = 11.f + Hard.Z * T - 0.5f * G * T * T;
	TestTrue(FString::Printf(TEXT("Full-power shot is under the bar at the line (%.0f cm)"), ZAtLine), ZAtLine > 0.f && ZAtLine < 244.f);

	// From everywhere near the goal, point-blank and tight angles too, the whole ball passes between the posts (12 cm deep, from the line back).
	constexpr float Post = SoccerPitch::GoalHalfWidth, Radius = ASoccerGoal::BallRadius;
	for (const float End : { 1.f, -1.f })
	{
		for (const float Out : { -20.f, 0.f, 20.f, 60.f, 120.f, 200.f, 350.f, 600.f, 1000.f })
		{
			for (float Y = -1400.f; Y <= 1400.f; Y += 100.f)
			{
				if (FMath::Abs(Y) > Post && Post * Out < 40.f * FMath::Abs(Y)) { continue; } // beside the goal: there is no way in
				for (const float Corner : { -300.f, 300.f })
				{
					const FVector From(End * (SoccerPitch::HalfLength - Out), Y, Radius), Line(End * SoccerPitch::HalfLength, 0.f, 0.f);
					const FVector V = ASoccerCharacter::ComputeShotVelocity(From, Line, Line + FVector(End * 25.f, Corner, 0.f) - From, 0.8f, 300.f, Speed, Height, G);
					const FString At = FString::Printf(TEXT("%.0f cm out, Y %.0f, corner %.0f, end %.0f"), Out, Y, Corner, End);
					if (!TestTrue(TEXT("The shot goes at the goal: ") + At, V.X * End > 0.f)) { continue; }
					const FVector2D Start(-Out, Y), Way = FVector2D(V.X * End, V.Y).GetSafeNormal(); // X = 0 on the line, + behind it
					double Room = Post - FMath::Abs(Y + Way.Y / Way.X * (Out + Radius)); // wholly over the line
					for (const FVector2D& Edge : { FVector2D(0.f, Post), FVector2D(12.f, Post), FVector2D(0.f, -Post), FVector2D(12.f, -Post) })
					{
						Room = FMath::Min(Room, FVector2D::Distance(Edge, Start + Way * FMath::Clamp((Edge - Start) | Way, 0.0, (Out + Radius) / Way.X)) - Radius); // up to the goal
					}
					TestTrue(FString::Printf(TEXT("The ball passes inside the posts (%.0f cm to spare): %s"), Room, *At), Room > 0.f);
				}
			}
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSoccerDribbleTest, "SoccerGame.Controls.Dribble",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSoccerDribbleTest::RunTest(const FString& Parameters)
{
	const FVector Player(0.f, 0.f, 90.f), Forward(1.f, 0.f, 0.f), Run(300.f, 0.f, 0.f);
	// Ball already at the lead point: it just matches the dribbler's speed.
	const FVector AtLead = ASoccerBall::ComputeDribbleVelocity(FVector(60.f, 0.f, 11.f), Player, Forward, Run, 60.f, 6.f);
	TestNearlyEqual(TEXT("At the lead point the ball moves with the player"), (float)AtLead.X, 300.f, 0.01f);
	TestNearlyEqual(TEXT("No sideways drift"), (float)AtLead.Y, 0.f, 0.01f);
	TestEqual(TEXT("Never pushes vertically"), (float)AtLead.Z, 0.f);
	// Ball lagging behind the lead point gets pushed ahead faster than the player.
	const FVector Behind = ASoccerBall::ComputeDribbleVelocity(FVector(20.f, 0.f, 11.f), Player, Forward, Run, 60.f, 6.f);
	TestTrue(TEXT("A lagging ball is pushed ahead"), Behind.X > 300.f);
	// Ball off to the side is pulled back in.
	const FVector Side = ASoccerBall::ComputeDribbleVelocity(FVector(60.f, 40.f, 11.f), Player, Forward, Run, 60.f, 6.f);
	TestTrue(TEXT("A ball off to the side is pulled back"), Side.Y < 0.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSoccerSwitchTest, "SoccerGame.Controls.Switch",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSoccerSwitchTest::RunTest(const FString& Parameters)
{
	const TArray<FVector> Row = { FVector(0, 0, 0), FVector(500, 0, 0), FVector(2000, 0, 0) };
	TestEqual(TEXT("Nearest to the ball"), ASoccerPlayerController::ChooseNearest(FVector(600, 0, 0), Row, INDEX_NONE), 1);
	TestEqual(TEXT("Current player is skipped"), ASoccerPlayerController::ChooseNearest(FVector(600, 0, 0), Row, 1), 0);
	TestEqual(TEXT("Only the current player: nobody"), ASoccerPlayerController::ChooseNearest(FVector::ZeroVector, { FVector::ZeroVector }, 0), INDEX_NONE);

	// Own goal at -X. Four men besides mine, who stands at the origin.
	const FVector Me(0, 0, 0), OwnGoal(-3100, 0, 0), None(0, 0, 0);
	auto Choose = [&](const FVector& Stick, const FVector& Ball, bool bTeamHasBall, const TArray<FVector>& Mates, const TArray<bool>& Visited = {})
	{
		return ASoccerPlayerController::ChooseSwitch(Me, Stick, Ball, OwnGoal, bTeamHasBall, Mates, Visited, INDEX_NONE);
	};

	// Stick held: that direction wins, whoever is nearest the ball.
	const TArray<FVector> Around = { FVector(900, 0, 0), FVector(0, 900, 0), FVector(-900, 0, 0), FVector(0, -900, 0) };
	const FVector FarBall(2500, 0, 0);
	TestEqual(TEXT("Stick up the pitch"), Choose(FVector(1, 0, 0), FarBall, false, Around), 0);
	TestEqual(TEXT("Stick to the right"), Choose(FVector(0, 1, 0), FarBall, false, Around), 1);
	TestEqual(TEXT("Stick back"), Choose(FVector(-1, 0.2f, 0), FarBall, false, Around), 2);
	TestEqual(TEXT("Stick to the left"), Choose(FVector(0, -0.3f, 0), FarBall, false, Around), 3);
	TestEqual(TEXT("Two in line: the closer one"), Choose(FVector(1, 0, 0), FVector(0, 1500, 0), false, { FVector(2000, 50, 0), FVector(800, 0, 0) }), 1);
	TestEqual(TEXT("Nobody that way: as if the stick were at rest"), Choose(FVector(0, 1, 0), FVector(-1000, 0, 0), false, { FVector(1000, 0, 0), FVector(-1200, 0, 0) }), 1);

	// Stick at rest.
	TestEqual(TEXT("Defending: goal-side of the ball beats a closer man it has gone past"), Choose(None, FVector(0, 1000, 0), false, { FVector(300, 1000, 0), FVector(-600, 1000, 0) }), 1);
	TestEqual(TEXT("Attacking: the man ahead of the ball"), Choose(None, Me, true, { FVector(-900, 0, 0), FVector(900, 0, 0) }), 1);
	TestEqual(TEXT("Nobody to switch to"), Choose(None, Me, false, {}), INDEX_NONE);
	TestEqual(TEXT("The shown man stays shown when another is as good"),
		ASoccerPlayerController::ChooseSwitch(Me, None, FVector(500, 0, 0), OwnGoal, false, { FVector(0, 400, 0), FVector(0, -390, 0) }, {}, 0), 0);

	// Repeated presses, as SwitchPlayer does them: all five men come up before anyone does twice.
	const FVector Ball(-300, 200, 0);
	TArray<FVector> Men = Around;
	Men.Add(Me);
	int32 Mine = 4;
	TSet<int32> Walk = { Mine };
	for (int32 Press = 0; Press < 4; ++Press)
	{
		TArray<FVector> Mates;
		TArray<bool> Visited;
		TArray<int32> Who;
		for (int32 i = 0; i < Men.Num(); ++i)
		{
			if (i != Mine) { Mates.Add(Men[i]); Visited.Add(Walk.Contains(i)); Who.Add(i); }
		}
		Mine = Who[ASoccerPlayerController::ChooseSwitch(Men[Mine], None, Ball, OwnGoal, false, Mates, Visited, INDEX_NONE)];
		TestFalse(FString::Printf(TEXT("Press %d goes to a new man"), Press + 1), Walk.Contains(Mine));
		Walk.Add(Mine);
	}
	TestTrue(TEXT("All visited: still somebody"), Choose(None, Ball, false, Around, { true, true, true, true }) != INDEX_NONE);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSoccerAutoSwitchTest, "SoccerGame.Controls.AutoSwitch",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSoccerAutoSwitchTest::RunTest(const FString& Parameters)
{
	using FView = ASoccerPlayerController::FSwitchView;
	auto Wants = [](TFunctionRef<void(FView&)> Set)
	{
		FView V;
		V.MyDistance = 1200.f; // out of the play, and a team-mate is on the spot
		V.MateDistance = 300.f;
		Set(V);
		return ASoccerPlayerController::WantsAutoSwitch(V, 0.65f, 2.f, 4.f);
	};
	TestTrue(TEXT("Your man is out of the play"), Wants([](FView&) {}));
	TestFalse(TEXT("Your man has the ball, is winning it or is tackling"), Wants([](FView& V) { V.bBusy = true; }));
	TestFalse(TEXT("...even when a pass is on"), Wants([](FView& V) { V.bBusy = V.bPassedToMate = true; }));
	TestFalse(TEXT("Within 2 s of the last switch"), Wants([](FView& V) { V.SinceSwitch = 1.9f; }));
	TestFalse(TEXT("...a pass too"), Wants([](FView& V) { V.SinceSwitch = 1.9f; V.bPassedToMate = true; }));
	TestFalse(TEXT("Your man is near enough to help"), Wants([](FView& V) { V.MyDistance = 600.f; V.MateDistance = 100.f; }));
	TestFalse(TEXT("The team-mate is hardly closer"), Wants([](FView& V) { V.MateDistance = 1000.f; }));
	TestFalse(TEXT("You are steering at the ball"), Wants([](FView& V) { V.bRunningAtBall = true; }));
	TestTrue(TEXT("Steering at it from the other end of the pitch"), Wants([](FView& V) { V.bRunningAtBall = true; V.MyDistance = 2500.f; }));
	TestFalse(TEXT("The opponents pass it round: no hopping after every ball"), Wants([](FView& V) { V.bJustLost = false; V.SinceSwitch = 3.f; }));
	TestTrue(TEXT("...but not left behind for good"), Wants([](FView& V) { V.bJustLost = false; V.SinceSwitch = 6.f; }));
	TestFalse(TEXT("Your man is goal-side of the ball, or running back"), Wants([](FView& V) { V.bGoalSide = true; }));
	TestTrue(TEXT("A team-mate wins the ball"), Wants([](FView& V) { V.bOurBall = V.bMateHasBall = true; V.MyDistance = 500.f; }));
	TestFalse(TEXT("You switched away from him, or he has it from another team-mate"), Wants([](FView& V) { V.bOurBall = V.bMateHasBall = true; V.bFollowBall = false; }));
	TestFalse(TEXT("...and being far from the ball is no reason either"), Wants([](FView& V) { V.bOurBall = V.bMateHasBall = true; V.bFollowBall = false; V.MyDistance = 3000.f; }));
	TestFalse(TEXT("A pass between team-mates, or the keeper has it"), Wants([](FView& V) { V.bOurBall = true; }));
	TestFalse(TEXT("Just after a kickoff control stays put"), Wants([](FView& V) { V.SinceKickoff = 2.f; }));
	TestFalse(TEXT("...whoever has the ball"), Wants([](FView& V) { V.SinceKickoff = 2.f; V.bOurBall = V.bMateHasBall = true; }));
	TestTrue(TEXT("...unless you pass from it"), Wants([](FView& V) { V.SinceKickoff = 2.f; V.bPassedToMate = true; }));
	return true;
}

#endif
