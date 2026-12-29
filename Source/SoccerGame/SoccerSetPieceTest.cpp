#include "AI/SoccerFormation.h"
#include "Referee/SoccerReferee.h"
#include "Rules/SoccerSetPieceComponent.h"
#include "SoccerBall.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	/** Spots all over the pitch: straight on, wide, by a corner, on the penalty spot, in the own half. */
	const FVector Spots[] = { FVector(1500.f, 0.f, 25.f), FVector(1300.f, 900.f, 25.f), FVector(2000.f, -1200.f, 25.f), FVector(3000.f, 1850.f, 25.f),
		FVector(3000.f, -1850.f, 25.f), FVector(2400.f, 100.f, 25.f), FVector(2950.f, 0.f, 25.f), FVector(-1800.f, 700.f, 25.f), FVector(0.f, 0.f, 25.f) };
	const FVector EastGoal(SoccerPitch::HalfLength, 0.f, 0.f);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSoccerSetPieceWallTest, "SoccerGame.SetPiece.Wall", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSoccerSetPieceWallTest::RunTest(const FString& Parameters)
{
	using SP = USoccerSetPieceComponent;
	TestEqual(TEXT("Close to goal: three men"), SP::WallSize(1200.f, 2600.f), 3);
	TestEqual(TEXT("Further out: two"), SP::WallSize(2200.f, 2600.f), 2);
	TestEqual(TEXT("Out of range: one man in front of the ball"), SP::WallSize(3500.f, 2600.f), 1);

	constexpr float Distance = 400.f;
	for (const FVector& Where : Spots)
	{
		const FVector Spot = USoccerFoulRules::ComputeFreeKickSpot(Where);
		const TArray<FVector> Wall = SP::ComputeWall(Spot, EastGoal, 3, Distance);
		const FString At = FString::Printf(TEXT(" (ball at %.0f, %.0f)"), Spot.X, Spot.Y);
		TestEqual(TEXT("Three men asked, three places") + At, Wall.Num(), 3);
		for (int32 i = 0; i < Wall.Num(); ++i)
		{
			TestTrue(TEXT("Inside the pitch") + At, FMath::Abs(Wall[i].X) < SoccerPitch::HalfLength && FMath::Abs(Wall[i].Y) < SoccerPitch::HalfWidth);
			TestTrue(TEXT("At least the wall distance from the ball") + At, FVector::Dist2D(Wall[i], Spot) >= Distance - 60.f);
			TestTrue(TEXT("Nearer the goal than the ball is") + At, FVector::Dist2D(Wall[i], EastGoal) < FVector::Dist2D(Spot, EastGoal));
			for (int32 j = i + 1; j < Wall.Num(); ++j)
			{
				TestTrue(TEXT("Side by side, not on top of each other") + At, FVector::Dist2D(Wall[i], Wall[j]) > 90.f);
			}
		}
	}

	// 15 m out, a little to the +Y side: the near post is covered and the far corner is open.
	const FVector Spot(1600.f, 300.f, 25.f);
	const TArray<FVector> Wall = SP::ComputeWall(Spot, EastGoal, 3, Distance);
	const float Reach = GetDefault<ASoccerBall>()->BodyRadius + SoccerPitch::BallRestZ; // how the ball meets a man: SoccerGame.Ball.Body
	auto Blocked = [&Wall, &Spot, Reach](float GoalY)
	{
		return Wall.ContainsByPredicate([&](const FVector& Man)
		{
			return FMath::PointDistToSegment(Man * FVector(1.f, 1.f, 0.f), Spot * FVector(1.f, 1.f, 0.f), FVector(SoccerPitch::HalfLength, GoalY, 0.f)) < Reach;
		});
	};
	for (int32 i = 1; i < Wall.Num(); ++i)
	{
		TestTrue(TEXT("No ball fits between two men of the wall"), FVector::Dist2D(Wall[i - 1], Wall[i]) < 2.f * Reach);
	}
	TestTrue(TEXT("The first man stands on the line to the goal"), FMath::PointDistToSegment(Wall[0], FVector(Spot.X, Spot.Y, 0.f), EastGoal) < 25.f);
	TestEqual(TEXT("...at the wall distance"), float(FVector::Dist2D(Wall[0], Spot)), FMath::Sqrt(400.f * 400.f + 20.f * 20.f), 1.f);
	TestTrue(TEXT("A low shot at the near corner hits the wall"), Blocked(300.f));
	TestFalse(TEXT("A shot at the far corner passes it"), Blocked(-300.f));
	TestTrue(TEXT("The keeper covers the far side"), SP::ComputeKeeperSpot(Spot, EastGoal).Y < 0.f);
	TestTrue(TEXT("...in front of his line"), SP::ComputeKeeperSpot(Spot, EastGoal).X < SoccerPitch::HalfLength);
	return true;
}

// Every spot on the pitch, both goals, full and short-handed teams: room between ball and goal line, and nobody shares a place.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSoccerSetPiecePlacesTest, "SoccerGame.SetPiece.Places", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSoccerSetPiecePlacesTest::RunTest(const FString& Parameters)
{
	using SP = USoccerSetPieceComponent;
	constexpr float Distance = 400.f;
	int32 Layouts = 0, BadLayouts = 0;
	for (float X = -SoccerPitch::HalfLength; X <= SoccerPitch::HalfLength; X += 100.f)
	{
		for (float Y = -SoccerPitch::HalfWidth; Y <= SoccerPitch::HalfWidth; Y += 50.f)
		{
			for (const float Sign : { 1.f, -1.f })
			{
				for (const FIntPoint Men : { FIntPoint(3, 4), FIntPoint(2, 3), FIntPoint(1, 2), FIntPoint(3, 5), FIntPoint(0, 0) })
				{
					const FVector Spot = USoccerFoulRules::ComputeFreeKickSpot(FVector(X, Y, 90.f)), Goal(Sign * SoccerPitch::HalfLength, 0.f, 0.f);
					const FVector Aim = (Goal - Spot).GetSafeNormal2D();
					const FVector Mark = SP::ComputeMark(Spot - Aim * 75.f, Aim, 260.f, 25.f), Keeper = SP::ComputeKeeperSpot(Spot, Goal);
					TArray<FVector> Taken = { Keeper, ASoccerReferee::ComputeFreeKickStand(Spot, Goal), Mark };
					Taken.Add(SP::ComputeOwnKeeperSpot(FVector(-Goal.X * 0.95f, 0.f, 0.f), Taken));
					TArray<FVector> Attack, Defence;
					int32 Wall = 0;
					SP::ComputePlaces(Spot, Goal, Men.X, Men.Y, 2600.f, Distance, Taken, Attack, Defence, Wall);
					++Layouts;
					FString Bad;
					if (Attack.Num() != Men.X || Defence.Num() != Men.Y) { Bad += TEXT("wrong number of places; "); }
					if (FVector::Dist2D(Keeper, Spot) < 300.f) { Bad += FString::Printf(TEXT("keeper %.0f cm from the ball; "), FVector::Dist2D(Keeper, Spot)); }
					for (const FVector& Man : Defence)
					{
						if (FVector::Dist2D(Man, Spot) < Distance - 60.f) { Bad += FString::Printf(TEXT("a defender %.0f cm from the ball; "), FVector::Dist2D(Man, Spot)); }
					}
					TArray<FVector> All = Defence;
					All.Append(Attack);
					All.Append(Taken);
					for (int32 i = 0; i < All.Num(); ++i)
					{
						if (FMath::Abs(All[i].X) > SoccerPitch::HalfLength || (FMath::Abs(All[i].Y) > SoccerPitch::HalfWidth && !All[i].Equals(Mark))) { Bad += TEXT("a place off the pitch; "); }
						for (int32 j = FMath::Max(i + 1, Wall); j < All.Num() && i < Defence.Num() + Attack.Num(); ++j)
						{
							// The wall is where it is: only a body's width is asked of it towards the keeper and the referee.
							const float Gap = i < Wall && j >= Defence.Num() + Attack.Num() ? 90.f : SP::PlaceGap - 1.f;
							if (FVector::Dist2D(All[i], All[j]) < Gap) { Bad += FString::Printf(TEXT("places %d and %d are %.0f cm apart; "), i, j, FVector::Dist2D(All[i], All[j])); }
						}
					}
					for (int32 i = 0; i < Taken.Num(); ++i)
					{
						for (int32 j = i + 1; j < Taken.Num(); ++j)
						{
							// The taker starts closer to the referee or a keeper than a man in open play would, but never on top of him.
							if (FVector::Dist2D(Taken[i], Taken[j]) < 90.f) { Bad += FString::Printf(TEXT("taken places %d and %d are %.0f cm apart; "), i, j, FVector::Dist2D(Taken[i], Taken[j])); }
						}
					}
					const float Off = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector::DotProduct(SP::ComputePassAim(Spot, Goal, Attack, Defence), Aim), -1.0, 1.0)));
					if (Off > SP::MaxAimOff + 0.1f) { Bad += FString::Printf(TEXT("the aim offered is %.0f degrees off the goal; "), Off); }
					if (!Bad.IsEmpty())
					{
						AddError(FString::Printf(TEXT("Ball at (%.0f, %.0f), goal %+.0f, %d v %d, wall of %d: %s"), Spot.X, Spot.Y, Goal.X, Men.X, Men.Y, Wall, *Bad));
						if (++BadLayouts > 15) { return false; } // enough to see the pattern
					}
				}
			}
		}
	}
	AddInfo(FString::Printf(TEXT("%d layouts checked"), Layouts));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSoccerSetPieceTakerTest, "SoccerGame.SetPiece.Taker", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSoccerSetPieceTakerTest::RunTest(const FString& Parameters)
{
	using SP = USoccerSetPieceComponent;
	const FVector Spot(500.f, 0.f, 25.f);
	const SP::FTakerOption Keeper{ FVector(450.f, 0.f, 92.f), true, false }, Near{ FVector(700.f, 0.f, 92.f), false, false }, Far{ FVector(-900.f, 0.f, 92.f), false, false },
		Down{ FVector(500.f, 20.f, 92.f), false, true };
	TestEqual(TEXT("The nearest outfielder, not the nearer keeper"), SP::ChooseTaker(Spot, { Keeper, Far, Near }), 2);
	TestEqual(TEXT("Not the victim who is still on the ground"), SP::ChooseTaker(Spot, { Down, Far }), 1);
	TestEqual(TEXT("...unless he is the only outfielder"), SP::ChooseTaker(Spot, { Keeper, Down }), 1);
	TestEqual(TEXT("A keeper alone takes it"), SP::ChooseTaker(Spot, { Keeper }), 0);
	TestEqual(TEXT("Nobody left"), SP::ChooseTaker(Spot, {}), int32(INDEX_NONE));

	// Who may touch the dead ball. Class defaults stand in for two different players.
	const ASoccerCharacter* Taker = GetDefault<ASoccerCharacter>();
	const ASoccerCharacter* Other = GetDefault<ASoccerReferee>();
	TestTrue(TEXT("The taker may play the dead ball"), ASoccerBall::MayPlayDead(Taker, Taker));
	TestFalse(TEXT("Nobody else may"), ASoccerBall::MayPlayDead(Other, Taker));
	TestFalse(TEXT("Before there is a taker nobody may"), ASoccerBall::MayPlayDead(Taker, nullptr));
	TestFalse(TEXT("Nobody is not a player"), ASoccerBall::MayPlayDead(nullptr, nullptr));

	for (const FVector& Ball : Spots)
	{
		const FVector Mark = SP::ComputeMark(Ball, FVector(1.f, 0.f, 0.f), 260.f, 25.f);
		TestTrue(TEXT("The run-up starts behind the ball"), Mark.X < Ball.X);
		TestTrue(TEXT("...and not in the stands"), FMath::Abs(Mark.Y) < SoccerPitch::HalfWidth + 200.f);
	}
	const FVector OwnGoalLine = SP::ComputeMark(FVector(-2990.f, 0.f, 0.f), FVector(1.f, 0.f, 0.f), 260.f, 25.f);
	TestTrue(TEXT("A free kick on the own goal line has a short run-up, not one from inside the net"), OwnGoalLine.X >= -SoccerPitch::HalfLength);

	TestTrue(TEXT("Far away and little time: he sprints"), SP::ApproachSpeed(1800.f, 2.f, 600.f) >= 600.f);
	TestTrue(TEXT("Near and time enough: he walks"), SP::ApproachSpeed(300.f, 3.f, 600.f) <= 200.f);
	TestTrue(TEXT("He eases into his place"), SP::ApproachSpeed(10.f, 3.f, 600.f) < 110.f);

	const FVector Clear = SP::SteerAround(FVector::ZeroVector, FVector(1000.f, 0.f, 0.f), { FVector(100.f, 5.f, 0.f) });
	TestTrue(TEXT("Someone in the way: he goes round him"), FMath::Abs(Clear.Y) > 0.3f && Clear.X > 0.f);
	TestTrue(TEXT("Nobody in the way: straight on"), SP::SteerAround(FVector::ZeroVector, FVector(1000.f, 0.f, 0.f), { FVector(-100.f, 0.f, 0.f) }).Equals(FVector(1.f, 0.f, 0.f), 0.01f));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSoccerRefereeMovementTest, "SoccerGame.SetPiece.Referee", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSoccerRefereeMovementTest::RunTest(const FString& Parameters)
{
	const FVector Gaits(160.f, 340.f, 600.f);
	constexpr float Dt = 1.f / 30.f, Up = 450.f, Down = 550.f;
	for (const float Start : { 250.f, 800.f, 3000.f })
	{
		float Left = Start, Speed = 0.f, Top = 0.f, Biggest = 0.f, Seconds = 0.f;
		while (Left > 35.f && Seconds < 30.f)
		{
			const float Next = ASoccerReferee::StepSpeed(Speed, Left, Dt, Gaits, Up, Down);
			Biggest = FMath::Max(Biggest, FMath::Abs(Next - Speed));
			Speed = Next;
			Top = FMath::Max(Top, Speed);
			Left -= Speed * Dt;
			Seconds += Dt;
		}
		TestTrue(TEXT("He gets there"), Left <= 35.f);
		TestTrue(TEXT("His speed never jumps"), Biggest <= Down * Dt + 0.1f);
		TestTrue(TEXT("He has slowed down on arrival"), Speed <= 230.f);
		TestTrue(TEXT("A small move is a walk"), Start > 400.f || Top <= Gaits.X + 1.f);
		TestTrue(TEXT("A middling one is a jog"), Start != 800.f || (Top > Gaits.X && Top <= Gaits.Y + 1.f));
		TestTrue(TEXT("A long one is a sprint"), Start < 2000.f || Top > 550.f);
	}
	// Running past a spot beside him he turns in to it instead of circling it (seen in game: 3 s round the card spot).
	for (const FVector& Target : { FVector(120.f, 100.f, 0.f), FVector(-200.f, 60.f, 0.f), FVector(0.f, 300.f, 0.f) })
	{
		FVector At = FVector::ZeroVector, Dir(1.f, 0.f, 0.f);
		float Speed = 340.f, Seconds = 0.f;
		while (FVector::Dist2D(At, Target) > 35.f && Seconds < 10.f)
		{
			const float Dist = FVector::Dist2D(At, Target);
			Speed = ASoccerReferee::StepSpeed(Speed, Dist, Dt, FVector(340.f, 600.f, 600.f), Up, Down);
			Dir = ASoccerReferee::StepSteer(Dir, (Target - At).GetSafeNormal2D(), Speed, Dist, Dt);
			At += Dir * Speed * Dt;
			Seconds += Dt;
		}
		TestTrue(FString::Printf(TEXT("He reaches a spot beside or behind him without circling it (%.1f s)"), Seconds), Seconds < 2.5f);
	}
	TestTrue(TEXT("Told to stop, he slows down instead of freezing"), ASoccerReferee::StepSpeed(600.f, 0.f, Dt, Gaits, Up, Down) > 500.f);

	for (const FVector& Spot : Spots)
	{
		const FVector Stand = ASoccerReferee::ComputeFreeKickStand(Spot, EastGoal);
		TestTrue(TEXT("The referee stands on the pitch"), FMath::Abs(Stand.X) < SoccerPitch::HalfLength && FMath::Abs(Stand.Y) < SoccerPitch::HalfWidth);
		TestTrue(TEXT("...clear of the ball"), FVector::Dist2D(Stand, Spot) > 300.f);
		TestTrue(TEXT("...and off the line of the kick"), FMath::PointDistToSegment(FVector(Stand.X, Stand.Y, 0.f), FVector(Spot.X, Spot.Y, 0.f), EastGoal) > 150.f);
		for (const FVector& Man : USoccerSetPieceComponent::ComputeWall(Spot, EastGoal, 3, 400.f))
		{
			TestTrue(TEXT("...and not in the wall"), FVector::Dist2D(Man, Stand) > 150.f);
		}
	}

	const FVector A(0.f, 0.f, 0.f), B(1000.f, 0.f, 0.f);
	TestTrue(TEXT("In a passing lane he steps off it"), FMath::IsNearlyEqual(FMath::Abs(ASoccerReferee::StepOffLine(FVector(500.f, 40.f, 92.f), A, B, 200.f).Y), 200.0, 0.5));
	TestTrue(TEXT("...to the side he is already on"), ASoccerReferee::StepOffLine(FVector(500.f, 40.f, 92.f), A, B, 200.f).Y > 0.f);
	TestTrue(TEXT("...and also when exactly on it"), FMath::IsNearlyEqual(FMath::Abs(ASoccerReferee::StepOffLine(FVector(500.f, 0.f, 92.f), A, B, 200.f).Y), 200.0, 0.5));
	TestTrue(TEXT("Clear of it he stays"), ASoccerReferee::StepOffLine(FVector(500.f, 300.f, 92.f), A, B, 200.f).Equals(FVector(500.f, 300.f, 92.f)));
	return true;
}

#endif
