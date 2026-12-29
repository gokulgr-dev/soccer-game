#include "AI/SoccerAIController.h"
#include "AI/SoccerFormation.h"
#include "AI/SoccerKeeper.h"
#include "Misc/AutomationTest.h"
#include "SoccerCharacter.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSoccerFormationTest, "SoccerGame.AI.Formation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSoccerFormationTest::RunTest(const FString& Parameters)
{
	const USoccerFormation* F = GetDefault<USoccerFormation>();
	TestEqual(TEXT("5 slots"), F->Slots.Num(), 5);
	int32 Keepers = 0, Defenders = 0, Forwards = 0;
	for (const FFormationSlot& S : F->Slots)
	{
		Keepers += S.Role == EFormationRole::Keeper;
		Defenders += S.Role == EFormationRole::Defender;
		Forwards += S.Role == EFormationRole::Forward;
		const FVector Cat = USoccerFormation::SlotToWorld(S, ETeam::Cat, SoccerPitch::HalfLength, SoccerPitch::HalfWidth, 92.f);
		const FVector Duck = USoccerFormation::SlotToWorld(S, ETeam::Duck, SoccerPitch::HalfLength, SoccerPitch::HalfWidth, 92.f);
		TestTrue(TEXT("Cats start in the -X half"), Cat.X < 0.f);
		TestTrue(TEXT("Ducks are the mirror image"), Duck.Equals(FVector(-Cat.X, -Cat.Y, 92.f)));
	}
	TestEqual(TEXT("1 keeper"), Keepers, 1);
	TestEqual(TEXT("2 defenders"), Defenders, 2);
	TestEqual(TEXT("2 forwards"), Forwards, 2);
	TestTrue(TEXT("Keeper stands 155 cm off the line"), FMath::IsNearlyEqual(
		USoccerFormation::SlotToWorld(F->Slots[0], ETeam::Cat, SoccerPitch::HalfLength, SoccerPitch::HalfWidth, 0.f).X, -SoccerPitch::HalfLength + 0.025f * 2.f * SoccerPitch::HalfLength));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSoccerAIStateTest, "SoccerGame.AI.ChooseState",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSoccerAIStateTest::RunTest(const FString& Parameters)
{
	FAIContext C;
	C.bPlaying = true;
	C.Role = EFormationRole::Defender;
	TestEqual(TEXT("Not playing: everyone goes home"), ASoccerAIController::ChooseState(FAIContext()), EAIState::ReturnToPosition);
	C.bPlaying = false;
	C.Role = EFormationRole::Keeper;
	TestEqual(TEXT("Not playing: the keeper too"), ASoccerAIController::ChooseState(C), EAIState::ReturnToPosition);
	C.bPlaying = true;
	TestEqual(TEXT("Keeper keeps"), ASoccerAIController::ChooseState(C), EAIState::Keeper);

	C.Role = EFormationRole::Forward;
	C.bHasBall = true;
	TestEqual(TEXT("Dribbler carries"), ASoccerAIController::ChooseState(C), EAIState::Carry);
	C.bHasBall = false;
	C.bTeamHasBall = C.bReceiving = true;
	TestEqual(TEXT("A pass on its way to me: go and meet it"), ASoccerAIController::ChooseState(C), EAIState::ChaseBall);
	C.bTeamHasBall = C.bReceiving = false;
	C.bFoeCarrierInTackleRange = true;
	C.bNearestToBall = true;
	TestEqual(TEXT("Foe in range beats chasing"), ASoccerAIController::ChooseState(C), EAIState::Tackle);
	C.bFoeCarrierInTackleRange = false;
	TestEqual(TEXT("Nearest chases a loose ball"), ASoccerAIController::ChooseState(C), EAIState::ChaseBall);
	C.bNearestToBall = false;
	TestEqual(TEXT("Others without the ball: a forward holds"), ASoccerAIController::ChooseState(C), EAIState::ReturnToPosition);
	C.Role = EFormationRole::Defender;
	TestEqual(TEXT("Others without the ball: a defender marks"), ASoccerAIController::ChooseState(C), EAIState::Mark);
	C.bSecondNearest = true;
	TestEqual(TEXT("Second nearest covers behind the chaser, whatever its role"), ASoccerAIController::ChooseState(C), EAIState::Cover);
	C.bNearestToBall = true;
	TestEqual(TEXT("Nearest outranks second nearest"), ASoccerAIController::ChooseState(C), EAIState::ChaseBall);
	C.bNearestToBall = false;
	C.bFoeCarrierInTackleRange = true;
	TestEqual(TEXT("A foe in range beats covering"), ASoccerAIController::ChooseState(C), EAIState::Tackle);
	C.bFoeCarrierInTackleRange = false;
	C.bTeamHasBall = true;
	TestEqual(TEXT("Team has the ball: no cover, a defender holds"), ASoccerAIController::ChooseState(C), EAIState::ReturnToPosition);
	C.bSecondNearest = false;
	C.bNearestToBall = true;
	TestEqual(TEXT("Team has the ball: a defender holds, even the nearest"), ASoccerAIController::ChooseState(C), EAIState::ReturnToPosition);
	C.Role = EFormationRole::Forward;
	TestEqual(TEXT("Team has the ball: a forward supports"), ASoccerAIController::ChooseState(C), EAIState::Support);
	return true;
}

// SEN-184: the sprint must not flicker around one distance.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSoccerAISprintTest, "SoccerGame.AI.WantsSprint",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSoccerAISprintTest::RunTest(const FString& Parameters)
{
	auto Wants = [](bool bSprinting, bool bAsked, float Distance, float Held, bool bUrgent = false) { return ASoccerAIController::WantsSprint(bSprinting, bAsked, Distance, Held, bUrgent); };
	TestTrue(TEXT("Far away: sprints"), Wants(false, true, 1500.f, 10.f));
	TestFalse(TEXT("Not asked to: jogs"), Wants(false, false, 1500.f, 10.f));
	TestFalse(TEXT("In the gap, jogging: keeps jogging"), Wants(false, true, 400.f, 10.f));
	TestTrue(TEXT("In the gap, sprinting: keeps sprinting"), Wants(true, true, 400.f, 10.f));
	TestFalse(TEXT("There: stops sprinting"), Wants(true, true, 100.f, 10.f));
	TestTrue(TEXT("Just started: holds the sprint"), Wants(true, false, 100.f, 0.1f));
	TestFalse(TEXT("Just stopped: holds the jog"), Wants(false, true, 1500.f, 0.1f));

	TestTrue(TEXT("Going for the ball: off at once, over a short distance too"), Wants(false, true, 400.f, 0.1f, true));
	TestFalse(TEXT("...but not for a step or two"), Wants(false, true, 200.f, 10.f, true));

	// A target wobbling around any distance for 10 s changes the pace once at most, not every frame.
	for (float Middle = 100.f; Middle <= 900.f; Middle += 25.f)
	{
		const bool bUrgent = FMath::Fmod(Middle, 50.f) > 0.f; // both kinds of run
		bool bSprint = false;
		float Held = 10.f;
		int32 Changes = 0;
		for (int32 i = 0; i < 600; ++i, Held += 1.f / 60.f)
		{
			if (Wants(bSprint, true, Middle + (i % 2 ? 40.f : -40.f), Held, bUrgent) != bSprint)
			{
				bSprint = !bSprint;
				Held = 0.f;
				++Changes;
			}
		}
		TestTrue(FString::Printf(TEXT("Steady around %.0f cm"), Middle), Changes <= 1);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSoccerAIBodyWayTest, "SoccerGame.AI.BodyWay",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSoccerAIBodyWayTest::RunTest(const FString& Parameters)
{
	const FVector Ahead = FVector::ForwardVector, Right = FVector::RightVector;
	TestEqual(TEXT("Nothing to look at: the way he steers"), ASoccerAIController::BodyWay(Ahead * 100.f, Right, FVector::ZeroVector), Right);
	TestTrue(TEXT("...in a run no further than the legs follow"), FVector::DotProduct(ASoccerAIController::BodyWay(Ahead * 380.f, Right, FVector::ZeroVector), Ahead) > 0.8f);
	TestTrue(TEXT("...nor in a slow one, where he can turn sharply"), FVector::DotProduct(ASoccerAIController::BodyWay(Ahead * 300.f, Right, FVector::ZeroVector), Ahead) > 0.8f);
	TestEqual(TEXT("Side-stepping: eyes on the ball"), ASoccerAIController::BodyWay(Ahead * 190.f, Ahead, Right), Right);
	TestEqual(TEXT("Running across: chest with the run"), ASoccerAIController::BodyWay(Ahead * 380.f, Ahead, Right), Ahead);
	TestEqual(TEXT("Running at him: square to him"), ASoccerAIController::BodyWay(Ahead * 600.f, Ahead, FVector(10.f, 2.f, 0.f)), FVector(10.f, 2.f, 0.f));
	return true;
}

// SEN-184: a target that jumps from side to side must not whip the body round and back.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSoccerAITurnTest, "SoccerGame.AI.EaseTurn",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSoccerAITurnTest::RunTest(const FString& Parameters)
{
	for (const float Dt : { 1.f / 30.f, 1.f / 60.f })
	{
		auto Run = [Dt](TFunctionRef<float(float)> Target, float Seconds, float& Max)
		{
			float Yaw = 0.f, Rate = 0.f;
			Max = 0.f;
			for (float T = 0.f; T < Seconds; T += Dt)
			{
				Yaw += ASoccerAIController::EaseTurn(Target(T) - Yaw, Rate, GetDefault<ASoccerAIController>()->TurnRate, GetDefault<ASoccerAIController>()->TurnEase, Dt);
				Max = FMath::Max(Max, FMath::Abs(Yaw));
			}
			return Yaw;
		};
		float Max = 0.f;
		TestNearlyEqual(TEXT("A half turn is done in 1.5 s"), Run([](float) { return 180.f; }, 1.5f, Max), 180.f, 8.f);
		TestTrue(TEXT("...without swinging past"), Max < 184.f);
		Run([](float T) { return FMath::Fmod(T, 0.3f) < 0.15f ? 30.f : -30.f; }, 3.f, Max);
		TestTrue(FString::Printf(TEXT("A target that jumps 60 degrees every 0.15 s hardly shows (%.1f)"), Max), Max < 10.f);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSoccerAIChaseTest, "SoccerGame.AI.WinsChase",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSoccerAIChaseTest::RunTest(const FString& Parameters)
{
	TestTrue(TEXT("Closer wins"), ASoccerAIController::WinsChase(100.f, TEXT("B"), 200.f, TEXT("A")));
	TestFalse(TEXT("Further loses"), ASoccerAIController::WinsChase(200.f, TEXT("A"), 100.f, TEXT("B")));
	// A tie must have exactly one winner, whichever side asks.
	TestTrue(TEXT("Tie: lower name wins"), ASoccerAIController::WinsChase(100.f, TEXT("A"), 100.f, TEXT("B")));
	TestFalse(TEXT("Tie: higher name loses"), ASoccerAIController::WinsChase(100.f, TEXT("B"), 100.f, TEXT("A")));
	return true;
}

// Issue 24: the AI shot from 20 m, always at 0.8 and never with a look at the keeper.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSoccerAIChooseShotTest, "SoccerGame.AI.ChooseShot",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSoccerAIChooseShotTest::RunTest(const FString& Parameters)
{
	const ASoccerCharacter& Me = *GetDefault<ASoccerCharacter>();
	for (const float End : { 1.f, -1.f })
	{
		const FString Name = FString::Printf(TEXT("attacking %sX: "), End > 0.f ? TEXT("+") : TEXT("-"));
		const FVector Line(End * SoccerPitch::HalfLength, 0.f, 0.f), Ahead(End, 0.f, 0.f);
		auto From = [&](float Out, float Aside) { return FVector(End * (SoccerPitch::HalfLength - Out), Aside, SoccerPitch::BallRestZ); };
		// A jog at the goal, nobody near, the keeper where he would stand; KeeperAside moves him off it.
		auto Choose = [&](float Out, float Aside = 0.f, float KeeperAside = 0.f, const TArray<FVector>& Foes = {}, float RunShare = 0.6f, float FoeDist = 1000.f)
		{
			const FVector Keeper = SoccerKeeper::Spot(From(Out, Aside), Line.X) + FVector(0.f, KeeperAside, 0.f);
			return ASoccerAIController::ChooseShot(Me, From(Out, Aside), Line, &Keeper, Foes, Ahead, RunShare, FoeDist);
		};
		TestTrue(Name + TEXT("keeper off to +Y: the other corner"), Choose(1200.f, 0.f, 120.f).Aim.Y < -100.f);
		TestTrue(Name + TEXT("keeper off to -Y: the other corner"), Choose(1200.f, 0.f, -120.f).Aim.Y > 100.f);
		const FVector InLane = FMath::Lerp(From(1200.f, 0.f), Line + FVector(0.f, -300.f, 0.f), 0.5f);
		TestTrue(Name + TEXT("a man in that lane: not there"), Choose(1200.f, 0.f, 120.f, { InLane }).Aim.Y > 100.f);
		const FVector InOther = FMath::Lerp(From(1200.f, 0.f), Line + FVector(0.f, 300.f, 0.f), 0.5f);
		TestEqual(Name + TEXT("both lanes shut: no shot"), Choose(1200.f, 0.f, 0.f, { InLane, InOther }).Chance, 0.f);

		TSet<float> Powers;
		float Last = 1.f;
		for (float Out = 400.f; Out <= 2000.f; Out += 200.f)
		{
			const FShotChoice Shot = Choose(Out);
			AddInfo(FString::Printf(TEXT("%s%.0f m out: chance %.2f at power %.1f; sprinting with a man on him %.2f"), *Name, Out / 100.f, Shot.Chance, Shot.Charge, Choose(Out, 0.f, 0.f, {}, 1.f, 150.f).Chance));
			TestTrue(Name + FString::Printf(TEXT("%.0f m out is no better than nearer"), Out / 100.f), Shot.Chance > 0.f && Shot.Chance <= Last + 0.02f); // level right in front, where the keeper comes out to him
			Last = Shot.Chance;
			Powers.Add(Shot.Charge);
		}
		TestTrue(Name + TEXT("not one power for everything"), Powers.Num() > 1);
		// Nine matches with the keeper judged only where the ball passes him: 28 goals expected, 5 scored, nearly all at power 0.6.
		TestTrue(Name + TEXT("from 12 m only a hard shot gets there before the keeper"), Choose(1200.f).Charge > 0.7f);
		TestTrue(Name + TEXT("from 16 m he is hardly beaten"), Choose(1600.f).Chance < 0.25f);

		const float Calm = Choose(1200.f).Chance;
		TestTrue(Name + TEXT("a tight angle is worse"), Choose(300.f, 1160.f).Chance < 0.6f * Calm);
		TestTrue(Name + TEXT("at a sprint worse"), Choose(1200.f, 0.f, 0.f, {}, 1.f).Chance < Calm);
		TestTrue(Name + TEXT("with a man on him worse"), Choose(1200.f, 0.f, 0.f, {}, 0.6f, 100.f).Chance < Calm);
		const FVector Set = SoccerKeeper::Spot(From(1200.f, 0.f), Line.X);
		TestTrue(Name + TEXT("across his run worse"), ASoccerAIController::ChooseShot(Me, From(1200.f, 0.f), Line, &Set, {}, FVector::RightVector, 0.6f, 1000.f).Chance < Calm);
		// Cutting in, the ball is 3 m further on when the foot meets it: still the corner he looked at.
		const FVector Wide = From(900.f, 850.f), WideKeeper = SoccerKeeper::Spot(Wide, Line.X), Later = From(655.f, 678.f);
		for (const float Shut : { -300.f, 300.f })
		{
			const FShotChoice Cut = ASoccerAIController::ChooseShot(Me, Wide, Line, &WideKeeper, { FMath::Lerp(Wide, Line + FVector(0.f, Shut, 0.f), 0.5f) + FVector(0.f, Shut * 0.1f, 0.f) }, Ahead, 0.6f, 1000.f);
			const FVector Struck = ASoccerCharacter::ComputeShotVelocity(Later, Line, Cut.Aim, Cut.Charge, Me.ShotCornerOffset, Me.ShotSpeedRange, Me.ShotHeightRange, 980.f);
			const float Lands = Later.Y + Struck.Y * (Line.X - Later.X) / Struck.X;
			TestTrue(Name + FString::Printf(TEXT("%+.0f shut: struck at the corner he chose (%.0f, lands %.0f)"), Shut, Cut.Aim.Y, Lands), Cut.Chance > 0.f && Cut.Aim.Y * Shut < 0.f && Lands * Cut.Aim.Y > 0.f);
		}
		const FVector Beaten = From(1350.f, 0.f);
		TestEqual(Name + TEXT("a beaten keeper is no keeper"), ASoccerAIController::ChooseShot(Me, From(1200.f, 0.f), Line, &Beaten, {}, Ahead, 0.6f, 1000.f).Chance, ASoccerAIController::ChooseShot(Me, From(1200.f, 0.f), Line, nullptr, {}, Ahead, 0.6f, 1000.f).Chance);
		TestTrue(Name + TEXT("an empty goal is better"), ASoccerAIController::ChooseShot(Me, From(1200.f, 0.f), Line, nullptr, {}, Ahead, 0.6f, 1000.f).Chance > Calm);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSoccerAIPositionTest, "SoccerGame.AI.Positions",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSoccerAIPositionTest::RunTest(const FString& Parameters)
{
	using AI = ASoccerAIController;
	// The defensive line follows the ball, further off it without possession, and never leaves its limits.
	TestTrue(TEXT("The line drops when the ball is lost"), AI::DefensiveLine(500.f, false) < AI::DefensiveLine(500.f, true));
	TestTrue(TEXT("The line moves up with the ball"), AI::DefensiveLine(0.f, true) > AI::DefensiveLine(-800.f, true));
	TestTrue(TEXT("Defending, it stays in the own half"), AI::DefensiveLine(3000.f, false) < 0.f);
	TestTrue(TEXT("It never backs into the keeper"), AI::DefensiveLine(-3000.f, false) >= -SoccerPitch::HalfLength + 700.f);

	// Interception: a still ball is met where it lies, a crossing one ahead of where it is.
	const FVector Zero = FVector::ZeroVector;
	TestTrue(TEXT("A still ball"), AI::InterceptPoint(FVector(500, 0, 0), Zero, 0.4f, Zero, 400.f).Equals(FVector(500, 0, 0)));
	const FVector Meet = AI::InterceptPoint(FVector(500, -500, 0), FVector(0, 600, 0), 0.4f, Zero, 400.f);
	TestTrue(TEXT("A crossing ball is met further along its path"), Meet.Y > -200.f && Meet.Y < 600.f);

	// Passing: open and ahead, not through an opponent, and never to nobody.
	const TArray<FVector> Mates = { FVector(1000, 0, 0), FVector(800, 900, 0), FVector(-900, -300, 0) };
	TestEqual(TEXT("The man furthest up the pitch"), AI::ChoosePass(Zero, 1.f, Mates, {}, 300.f), 0);
	TestEqual(TEXT("An opponent in the lane: the other one"), AI::ChoosePass(Zero, 1.f, Mates, { FVector(500, 0, 0) }, 300.f), 1);
	TestEqual(TEXT("Attacking the other way: the man behind is ahead"), AI::ChoosePass(Zero, -1.f, Mates, {}, 300.f), 2);
	TestEqual(TEXT("All marked: no pass"), AI::ChoosePass(Zero, 1.f, { FVector(1000, 0, 0) }, { FVector(1100, 0, 0) }, 300.f), INDEX_NONE);

	// Marking: two defenders never take the same man while another is free.
	const FVector Left(-1500, -900, 0), Right(-1500, 900, 0);
	const TArray<FVector> Two = { FVector(-1000, -100, 0), FVector(1500, 0, 0) };
	TestEqual(TEXT("The closer defender takes the near man"), AI::ChooseMark(Left, { Right }, Two), 0);
	TestEqual(TEXT("...and the other one the man left over"), AI::ChooseMark(Right, { Left }, Two), 1);
	TestEqual(TEXT("On his own he takes the near man"), AI::ChooseMark(Right, {}, Two), 0);
	TestEqual(TEXT("One man, already marked"), AI::ChooseMark(Right, { Left }, { Two[0] }), INDEX_NONE);
	TestNotEqual(TEXT("A tie: one each"), AI::ChooseMark(Left, { Right }, { FVector(0, 0, 0), FVector(900, 0, 0) }), AI::ChooseMark(Right, { Left }, { FVector(0, 0, 0), FVector(900, 0, 0) }));

	// Support: away from opponents and team-mates, without dithering.
	const TArray<FVector> Spots = { FVector(1000, 300, 0), FVector(1000, 1000, 0) };
	TestEqual(TEXT("Runs into space"), AI::ChooseSupportSpot(Zero, Spots, { FVector(1000, 200, 0) }, {}, INDEX_NONE), 1);
	TestEqual(TEXT("Keeps his run when both are open"), AI::ChooseSupportSpot(Zero, Spots, {}, {}, 1), 1);
	return true;
}

#endif
