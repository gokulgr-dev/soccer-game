#include "AI/SoccerAIController.h"
#include "AI/SoccerFormation.h"
#include "AI/SoccerKeeper.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "EngineUtils.h"
#include "Misc/AutomationTest.h"
#include "SoccerBall.h"
#include "SoccerCharacter.h"
#include "SoccerGameMode.h"
#include "SoccerGameState.h"
#include "SoccerGoal.h"
#include "Tests/AutomationCommon.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSoccerKeeperRulesTest, "SoccerGame.Keeper.Rules",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSoccerKeeperRulesTest::RunTest(const FString& Parameters)
{
	using namespace SoccerKeeper;
	const float Goal = SoccerPitch::HalfLength;

	// He moves with the ball: never on one spot, on the line from the ball to the goal, and further out the further away it is.
	const FVector Far = Spot(FVector(-2000.f, 0.f, 25.f), Goal), Shooting = Spot(FVector(Goal - 1400.f, 0.f, 25.f), Goal), Near = Spot(FVector(Goal - 400.f, 0.f, 25.f), Goal);
	TestTrue(TEXT("well out with the ball far away"), Goal - Far.X > 600.f);
	TestTrue(TEXT("closer in for a shooting chance"), Goal - Shooting.X < 350.f && Goal - Shooting.X > 200.f);
	TestTrue(TEXT("on his line for a ball right in front"), Goal - Near.X < 150.f);
	const FVector Wide = Spot(FVector(Goal - 900.f, 900.f, 25.f), Goal);
	TestTrue(TEXT("shifts to the side the ball is on"), Wide.Y > 100.f && Wide.Y < SoccerPitch::GoalHalfWidth);
	TestTrue(TEXT("the same at the other end"), Spot(FVector(-Goal + 900.f, 900.f, 25.f), -Goal).Equals(FVector(-Wide.X, Wide.Y, 0.f), 1.f));
	const FVector Corner = Spot(FVector(Goal, 1900.f, 25.f), Goal);
	TestTrue(TEXT("a corner: at the near post, not outside it or behind the line"), Corner.X < Goal && Corner.Y > 0.f && Corner.Y < SoccerPitch::GoalHalfWidth);

	const FVector At(Goal - 300.f, 0.f, 92.f), Out(-1.f, 0.f, 0.f);
	const FCrossing Flat = PredictCrossing(FVector(Goal - 1500.f, 100.f, 25.f), FVector(1200.f, 0.f, 0.f), At, Out, 0.f, 980.f, 3.f);
	TestTrue(TEXT("a rolling ball passes after distance / speed"), Flat.bCrosses && FMath::IsNearlyEqual(Flat.Time, 1.f, 0.02f) && FMath::IsNearlyEqual(Flat.Point.Y, 100.0, 1.0));
	TestTrue(TEXT("it stays on the grass"), Flat.Point.Z < 30.f);
	TestFalse(TEXT("a ball going away never does"), PredictCrossing(FVector(Goal - 1500.f, 0.f, 25.f), FVector(-900.f, 0.f, 0.f), At, Out, 0.f, 980.f, 3.f).bCrosses);
	TestFalse(TEXT("nor one that has gone past him"), PredictCrossing(FVector(Goal - 100.f, 0.f, 25.f), FVector(900.f, 0.f, 0.f), At, Out, 0.f, 980.f, 3.f).bCrosses);

	TestTrue(TEXT("a shot inside the post"), IsShotOnGoal(FVector(Goal - 1500.f, 0.f, 25.f), FVector(2000.f, 400.f, 100.f), Goal, 0.4f, 980.f));
	TestFalse(TEXT("a shot wide of it"), IsShotOnGoal(FVector(Goal - 1500.f, 0.f, 25.f), FVector(2000.f, 900.f, 100.f), Goal, 0.4f, 980.f));
	TestFalse(TEXT("a shot over the bar"), IsShotOnGoal(FVector(Goal - 1500.f, 0.f, 25.f), FVector(2000.f, 0.f, 900.f), Goal, 0.4f, 980.f));

	TestEqual(TEXT("low and straight: picks it up"), ChooseSave(20.f, 30.f), ESave::Scoop);
	TestEqual(TEXT("chest high: catches"), ChooseSave(-20.f, 130.f), ESave::Catch);
	TestEqual(TEXT("wide right"), ChooseSave(200.f, 30.f), ESave::DiveRight);
	TestEqual(TEXT("wide left"), ChooseSave(-200.f, 150.f), ESave::DiveLeft);
	TestTrue(TEXT("holds a firm shot at his body"), CanHold(2200.f, 30.f));
	TestFalse(TEXT("cannot hold that at full stretch"), CanHold(2200.f, 280.f));
	for (const float Y : { -300.f, 0.f, 300.f })
	{
		const FVector Parry = ParryVelocity(FVector(2000.f, Y, 0.f), FVector(Goal - 200.f, Y, 60.f), Goal);
		TestTrue(TEXT("a parry goes away from the goal, and wide"), Parry.X < 0.f && FMath::Abs(Parry.Y) > FMath::Abs(Parry.X) && Parry.Y * Y >= 0.f);
	}
	return true;
}

// Real shots at a real keeper of each team, with nobody else near. What he saves, he touches; what he holds, he carries and throws.
IMPLEMENT_COMPLEX_AUTOMATION_TEST(FSoccerKeeperSavesTest, "SoccerGame.Keeper.Saves",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

void FSoccerKeeperSavesTest::GetTests(TArray<FString>& OutNames, TArray<FString>& OutCommands) const
{
	for (const TCHAR* Side : { TEXT("Cat"), TEXT("Duck") }) { OutNames.Add(Side); OutCommands.Add(Side); }
}

bool FSoccerKeeperSavesTest::RunTest(const FString& Side)
{
	constexpr float Dt = 1.f / 60.f;
	FTestWorldWrapper Wrapper;
	if (!TestTrue(TEXT("world is created"), Wrapper.CreateTestWorld(EWorldType::Game))) { return false; }
	UWorld* World = Wrapper.GetTestWorld();
	AStaticMeshActor* Floor = World->SpawnActor<AStaticMeshActor>();
	Floor->SetMobility(EComponentMobility::Movable);
	Floor->GetStaticMeshComponent()->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")));
	Floor->SetActorTransform(FTransform(FQuat::Identity, FVector(0.f, 0.f, -50.f), FVector(120.f, 100.f, 1.f)));
	ASoccerBall* Ball = World->SpawnActor<ASoccerBall>(ASoccerBall::StaticClass(), FTransform(FVector(0.f, 0.f, SoccerPitch::BallRestZ)));
	for (const float End : { 1.f, -1.f })
	{
		World->SpawnActor<ASoccerGoal>(ASoccerGoal::StaticClass(), FTransform(FVector(End * SoccerPitch::HalfLength, 0.f, 0.f)))->ScoringTeam = End > 0.f ? ETeam::Cat : ETeam::Duck;
	}
	ASoccerGameMode* Mode = Wrapper.BeginPlayInTestWorld() ? World->GetAuthGameMode<ASoccerGameMode>() : nullptr;
	ASoccerGameState* GS = World->GetGameState<ASoccerGameState>();
	const ETeam Team = Side == TEXT("Cat") ? ETeam::Cat : ETeam::Duck;
	ASoccerCharacter* Keeper = nullptr;
	for (TActorIterator<ASoccerCharacter> It(World); It; ++It) { if (!It->bIsReferee && It->Team == Team && It->FormationRole == EFormationRole::Keeper) { Keeper = *It; } }
	if (!TestTrue(TEXT("a match starts"), Mode && GS && Keeper))
	{
		Wrapper.ForwardErrorMessages(this);
		return false;
	}
	auto Run = [&Wrapper](float Seconds, TFunctionRef<bool()> Until) { for (float T = 0.f; T < Seconds; T += Dt) { if (Until()) { return true; } Wrapper.TickTestWorld(Dt); } return Until(); };
	if (!TestTrue(TEXT("kickoff"), Run(12.f, [GS]() { return GS->MatchPhase == EMatchPhase::Playing; }))) { return false; }
	for (TActorIterator<ASoccerCharacter> It(World); It; ++It)
	{
		if (*It != Keeper && !It->bIsReferee)
		{
			if (It->GetController()) { It->GetController()->SetActorTickEnabled(false); }
			It->SetActorLocation(FVector(Keeper->HomeLocation.X > 0.f ? -1500.f : 1500.f, It->GetActorLocation().Y, It->GetActorLocation().Z), false, nullptr, ETeleportType::TeleportPhysics);
		}
	}

	const float End = Keeper->HomeLocation.X > 0.f ? 1.f : -1.f, Gravity = -World->GetGravityZ();
	struct FShot { float From, Y, Height, Speed; };
	const FShot Shots[] = { { 1300.f, 0.f, 40.f, 1300.f }, { 1300.f, 40.f, 130.f, 1800.f }, { 1500.f, 150.f, 40.f, 1500.f }, { 1500.f, -150.f, 100.f, 1500.f }, { 1500.f, 240.f, 60.f, 1700.f },
		{ 1500.f, -240.f, 60.f, 1700.f }, { 1700.f, 300.f, 180.f, 2000.f }, { 1700.f, -300.f, 180.f, 2000.f }, { 1080.f, 330.f, 60.f, 3000.f }, { 1080.f, -330.f, 60.f, 3000.f } };
	int32 Saved = 0, Held = 0;
	for (int32 i = 0; i < UE_ARRAY_COUNT(Shots); ++i)
	{
		const FShot& Shot = Shots[i];
		const FString Name = FString::Printf(TEXT("%s shot %d (%.0f aside, %.0f high, %.0f cm/s): "), *Side, i, Shot.Y, Shot.Height, Shot.Speed);
		if (GS->MatchPhase != EMatchPhase::Playing && !Run(25.f, [GS]() { return GS->MatchPhase == EMatchPhase::Playing; })) { AddError(Name + TEXT("play did not go on")); break; }
		Ball->Release();
		const FVector From(End * (SoccerPitch::HalfLength - Shot.From), 0.f, SoccerPitch::BallRestZ), To(End * SoccerPitch::HalfLength, Shot.Y, Shot.Height);
		// He takes up his place for a ball there, then it comes.
		for (float T = 0.f; T < 2.5f; T += Dt)
		{
			Ball->SetActorLocation(From, false, nullptr, ETeleportType::TeleportPhysics);
			Ball->Mesh->SetPhysicsLinearVelocity(FVector::ZeroVector);
			Wrapper.TickTestWorld(Dt);
		}
		const FVector Stand = Keeper->GetActorLocation();
		TestTrue(Name + FString::Printf(TEXT("he stands between ball and goal, facing it (%s)"), *Stand.ToCompactString()), FMath::Abs(Stand.Y) < 80.f
			&& FVector::DotProduct(Keeper->GetActorForwardVector(), (From - Stand).GetSafeNormal2D()) > 0.95f);
		const float Flight = FVector::Dist2D(From, To) / Shot.Speed;
		Ball->Kick((To - From).GetSafeNormal2D() * Shot.Speed + FVector(0.f, 0.f, (Shot.Height - From.Z) / Flight + 0.5f * Gravity * Flight), nullptr);
		const int32 Goals = GS->CatsScore + GS->DucksScore;
		Run(2.5f, [&]() { return Ball->LastToucher == Keeper || GS->CatsScore + GS->DucksScore != Goals; });
		const bool bSave = Ball->LastToucher == Keeper;
		if (bSave)
		{
			++Saved;
			const USkeletalMeshComponent* Body = Keeper->GetBodyMesh();
			float Gap = 1000.f;
			for (const TCHAR* Bone : { TEXT("hand_l"), TEXT("hand_r"), TEXT("head"), TEXT("spine_03"), TEXT("pelvis"), TEXT("calf_l"), TEXT("calf_r"), TEXT("foot_l"), TEXT("foot_r") })
			{
				Gap = FMath::Min(Gap, float(FVector::Dist(Body->GetBoneLocation(Bone), Ball->GetActorLocation())));
			}
			TestTrue(Name + FString::Printf(TEXT("he touches it (%.0f cm from ball to body)"), Gap), Gap < 90.f); // up to a frame of flight later
		}
		AddInfo(Name + (Ball->IsHeld() ? TEXT("held") : (bSave ? TEXT("parried") : TEXT("not saved"))));
		if (Ball->IsHeld())
		{
			++Held;
			Run(0.6f, []() { return false; });
			const USkeletalMeshComponent* Body = Keeper->GetBodyMesh();
			for (const TCHAR* Bone : { TEXT("hand_l"), TEXT("hand_r") })
			{
				const float Gap = FVector::Dist(Body->GetBoneLocation(Bone), Ball->GetActorLocation());
				TestTrue(Name + FString::Printf(TEXT("%s is on the ball he holds (%.0f cm)"), Bone, Gap), Gap < 42.f);
			}
			TestTrue(Name + TEXT("he throws it out"), Run(9.f, [Ball]() { return !Ball->IsHeld(); }) && Ball->Mesh->IsSimulatingPhysics()
				&& Ball->Mesh->GetPhysicsLinearVelocity().X * End < -300.f);
		}
	}
	AddInfo(FString::Printf(TEXT("%s keeper: %d of %d saved, %d held"), *Side, Saved, int32(UE_ARRAY_COUNT(Shots)), Held));
	TestTrue(TEXT("he saves most of the shots he can reach"), Saved >= 6);
	TestTrue(TEXT("he holds some"), Held >= 2);
	TestTrue(TEXT("a rocket into the corner from close in still goes in"), Saved <= 9);
	return true;
}

#endif
