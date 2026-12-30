#include "Combat/SoccerTackle.h"
#include "Combat/SoccerCombatComponent.h"
#include "AI/SoccerFormation.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMeshActor.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Misc/AutomationTest.h"
#include "SoccerBall.h"
#include "SoccerCharacter.h"
#include "SoccerGameMode.h"
#include "SoccerGameState.h"
#include "Rules/SoccerFoulComponent.h"
#include "Tests/AutomationCommon.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	/** Grass, a tackler, a man on the ball and the ball. */
	struct FTackleScene
	{
		FTestWorldWrapper World;
		ASoccerCharacter* Me = nullptr;
		ASoccerCharacter* Foe = nullptr;
		ASoccerBall* Ball = nullptr;

		bool Make(FAutomationTestBase& Test, const TCHAR* Side, const FVector& FoeAt, float FoeYaw)
		{
			auto Class = [](const TCHAR* Who) { return LoadClass<ASoccerCharacter>(nullptr, *FString::Printf(TEXT("/Game/Characters/Player/BP_%s_Player.BP_%s_Player_C"), Who, Who)); };
			if (!Test.TestTrue(TEXT("world starts"), World.CreateTestWorld(EWorldType::Game) && World.BeginPlayInTestWorld()))
			{
				World.ForwardErrorMessages(&Test);
				return false;
			}
			UWorld* W = World.GetTestWorld();
			if (ASoccerGameState* GS = W->GetGameState<ASoccerGameState>()) { GS->SetMatchPhase(EMatchPhase::Playing); } // a tackle counts only while play is on
			AStaticMeshActor* Floor = W->SpawnActor<AStaticMeshActor>(AStaticMeshActor::StaticClass(), FTransform(FRotator::ZeroRotator, FVector(0.f, 0.f, -50.f)));
			Floor->SetMobility(EComponentMobility::Movable);
			Floor->GetStaticMeshComponent()->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")));
			Floor->SetActorScale3D(FVector(100.f, 100.f, 1.f));
			const bool bCat = FCString::Strcmp(Side, TEXT("Cat")) == 0;
			Me = W->SpawnActor<ASoccerCharacter>(Class(Side), FTransform(FVector(0.f, 0.f, 92.f)));
			Foe = W->SpawnActor<ASoccerCharacter>(Class(bCat ? TEXT("Duck") : TEXT("Cat")), FTransform(FRotator(0.f, FoeYaw, 0.f), FoeAt + FVector(0.f, 0.f, 92.f)));
			Ball = W->SpawnActor<ASoccerBall>(ASoccerBall::StaticClass(), FTransform(FoeAt + FRotator(0.f, FoeYaw, 0.f).Vector() * 60.f + FVector(0.f, 0.f, 25.f)));
			if (!Test.TestTrue(TEXT("two men and a ball"), Me && Foe && Ball)) { return false; }
			Me->Team = bCat ? ETeam::Cat : ETeam::Duck;
			Foe->Team = bCat ? ETeam::Duck : ETeam::Cat;
			for (ASoccerCharacter* Who : { Me, Foe })
			{
				Who->SpawnDefaultController();
				if (Who->GetController()) { Who->GetController()->SetActorTickEnabled(false); }
			}
			Ball->AttachToDribbler(Foe);
			return true;
		}
		SoccerTackle::FLeg Legs[2];
		void Remember() { for (const bool bRight : { false, true }) { Legs[bRight] = SoccerTackle::GetLeg(*Me->GetBodyMesh(), bRight); } }
		/** Surface to surface (cm): the least between his legs and the ball in the frame since Remember, had nobody touched it. */
		float LegToBall(const FVector& From, const FVector& Velocity, float Step) const
		{
			float Best = 10000.f;
			for (const bool bRight : { false, true })
			{
				const SoccerTackle::FLeg Is = SoccerTackle::GetLeg(*Me->GetBodyMesh(), bRight), Was = Legs[bRight];
				for (float T = 0.f; T <= 1.f; T += 0.05f)
				{
					const SoccerTackle::FLeg Leg = { FMath::Lerp(Was.Knee, Is.Knee, T), FMath::Lerp(Was.Ankle, Is.Ankle, T), FMath::Lerp(Was.Toe, Is.Toe, T) };
					Best = FMath::Min(Best, SoccerTackle::Distance(Leg, From + Velocity * Step * T));
				}
			}
			return Best - SoccerPitch::BallRestZ - SoccerTackle::LegRadius;
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSoccerTackleContactTest, "SoccerGame.Combat.TackleContact", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

// The ball leaves the dribbler when a leg gets to it: not before, not from behind, seen or not, at any frame rate.
bool FSoccerTackleContactTest::RunTest(const FString& Parameters)
{
	const FVector Reached(200.f, 0.f, 0.f);
	TestFalse(TEXT("through the man is not clean"), SoccerTackle::IsClean(FVector::ZeroVector, Reached, FVector(140.f, 10.f, 0.f), 30.f));
	TestTrue(TEXT("the ball in front of the man is"), SoccerTackle::IsClean(FVector::ZeroVector, Reached, FVector(262.f, 0.f, 0.f), 30.f));
	TestTrue(TEXT("and so is one beside him"), SoccerTackle::IsClean(FVector::ZeroVector, Reached, FVector(200.f, 60.f, 0.f), 30.f));

	struct FCase { const TCHAR* Name; FVector FoeAt; float FoeYaw; bool bFoeRuns; };
	const FCase Cases[] = {
		{ TEXT("he comes at him"), FVector(430.f, 0.f, 0.f), 180.f, true }, { TEXT("he stands in front"), FVector(270.f, 0.f, 0.f), 180.f, false },
		{ TEXT("across from the left"), FVector(230.f, -170.f, 0.f), 90.f, true }, { TEXT("across from the right"), FVector(230.f, 170.f, 0.f), -90.f, true } };
	for (const TCHAR* Side : { TEXT("Cat"), TEXT("Duck") })
	{
		for (const FCase& Case : Cases)
		{
			for (const float Fps : { 60.f, 30.f })
			{
				const FString Name = FString::Printf(TEXT("%s, %s, %.0f fps: "), Side, Case.Name, Fps);
				FTackleScene S;
				const float Step = 1.f / Fps;
				const FVector Way = FRotator(0.f, Case.FoeYaw, 0.f).Vector();
				if (!S.Make(*this, Side, Case.FoeAt - Way * (Case.bFoeRuns ? 100.f : 0.f), Case.FoeYaw)) { return false; }
				for (float T = 0.f; T < 2.f && (T < 0.2f || (Case.bFoeRuns && FVector::DotProduct(Case.FoeAt - S.Foe->GetActorLocation(), Way) > 0.f)); T += Step)
				{
					if (Case.bFoeRuns) { S.Foe->AddMovementInput(Way, 0.8f); } // he is on the run when the slide starts
					S.World.TickTestWorld(Step);
				}
				TestTrue(Name + TEXT("he goes in"), S.Me->Tackle(false));
				float WonAt = -1.f, Gap = 1000.f;
				FVector Before = FVector::ZeroVector, After = FVector::ZeroVector, From = FVector::ZeroVector;
				for (float T = 0.f; T < 0.9f && WonAt < 0.f; T += Step)
				{
					if (Case.bFoeRuns) { S.Foe->AddMovementInput(Way, 0.8f); }
					Before = S.Ball->Mesh->GetPhysicsLinearVelocity();
					From = S.Ball->GetActorLocation();
					S.Remember();
					S.World.TickTestWorld(Step);
					if (S.Ball->Dribbler != S.Foe)
					{
						WonAt = T + Step;
						Gap = S.LegToBall(From, Before, Step);
						After = S.Ball->Mesh->GetPhysicsLinearVelocity();
					}
				}
				AddInfo(FString::Printf(TEXT("TackleContact %swon after %.2f s, leg %.0f cm from the ball, it goes %.0f cm/s at %.0f deg"), *Name, WonAt, Gap, After.Size2D(), After.Rotation().Yaw));
				TestTrue(Name + TEXT("he wins it"), WonAt > 0.f);
				const float HalfFrame = 600.f * Step * 0.5f; // the leg is taken half a frame ahead, and goes about 600 cm/s
				TestTrue(FString::Printf(TEXT("%sthe leg is on the ball (%.0f cm away)"), *Name, Gap), Gap < HalfFrame + 1.f);
				TestTrue(FString::Printf(TEXT("%sit goes away from him (%.0f cm/s)"), *Name, After.X), After.Size2D() > 250.f && After.X > 0.f);
			}
		}

		// A ball behind his back is not his, however near.
		FTackleScene S;
		if (!S.Make(*this, Side, FVector(-150.f, 0.f, 0.f), 0.f)) { return false; }
		for (int32 i = 0; i < 10; ++i) { S.World.TickTestWorld(1.f / 60.f); }
		S.Me->Tackle(false);
		for (int32 i = 0; i < 50; ++i) { S.World.TickTestWorld(1.f / 60.f); }
		TestTrue(FString::Printf(TEXT("%s: nobody wins a ball behind his back"), Side), S.Ball->Dribbler == S.Foe);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSoccerFallsTest, "SoccerGame.Combat.Falls", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

// Tripped, he goes down the way his run and the blow send him, lies on that side, gets up and finds his balance. His body never jumps on the way.
bool FSoccerFallsTest::RunTest(const FString& Parameters)
{
	const FVector Ahead = FVector::ForwardVector;
	TestTrue(TEXT("tripped at a run he falls forward"), USoccerCombatComponent::FallsForward(Ahead, Ahead * 380.f, Ahead * 500.f));
	TestTrue(TEXT("a leg from in front brings him down forward"), USoccerCombatComponent::FallsForward(Ahead, Ahead * 100.f, Ahead * -500.f));
	TestFalse(TEXT("his feet swept away ahead of him, he sits down backwards"), USoccerCombatComponent::FallsForward(Ahead, FVector::ZeroVector, Ahead * 500.f));

	constexpr float Step = 1.f / 60.f;
	for (const TCHAR* Side : { TEXT("Cat"), TEXT("Duck") })
	{
		for (const bool bFront : { true, false })
		{
			const FString Name = FString::Printf(TEXT("%s on his %s: "), Side, bFront ? TEXT("front") : TEXT("back"));
			FTackleScene S;
			if (!S.Make(*this, Side, FVector(1500.f, 1500.f, 0.f), 180.f)) { return false; }
			ASoccerCharacter* Man = S.Me;
			USkeletalMeshComponent* Body = Man->GetBodyMesh();
			Body->bEnableUpdateRateOptimizations = false; // unseen he poses every fourth frame, and that is no jump
			Body->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
			for (int32 i = 0; i < 60; ++i) { if (bFront) { Man->AddMovementInput(Ahead, 1.f); } S.World.TickTestWorld(Step); }
			const float RunSpeed = Man->GetVelocity().Size2D();
			const FVector From = Man->GetActorLocation();
			Man->Combat->Trip(bFront ? FVector(0.f, 450.f, 0.f) : Ahead * 450.f);
			const float Down = FVector::Dist2D(Man->GetActorLocation(), From);
			TestTrue(Name + TEXT("he is not moved by the blow itself"), Down < 1.f);
			TestTrue(Name + TEXT("he is down, on the side it should be"), Man->IsDowned() && Man->Combat->IsOnFront() == bFront);
			ERecovery Stage = ERecovery::None;
			TArray<ERecovery> Stages;
			float Seconds = 0.f, Lowest = 1000.f, Jump = 0.f, HeadJump = 0.f, JumpAt = 0.f, First = 0.f, ChestLying = 0.f;
			FVector Pelvis = Body->GetBoneLocation(TEXT("pelvis")), Head = Body->GetBoneLocation(TEXT("head"));
			for (; Seconds < 8.f; Seconds += Step)
			{
				Body->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones; // the replay recorder rests the bones of whoever is far from the ball
				S.World.TickTestWorld(Step);
				if (Man->Combat->GetRecovery() != Stage) { Stage = Man->Combat->GetRecovery(); Stages.Add(Stage); }
				const FVector P = Body->GetBoneLocation(TEXT("pelvis")), H = Body->GetBoneLocation(TEXT("head"));
				if (Seconds > 0.1f)
				{
					if (FVector::Dist(P, Pelvis) > Jump) { Jump = FVector::Dist(P, Pelvis); JumpAt = Seconds; }
					HeadJump = FMath::Max(HeadJump, float(FVector::Dist(H, Head)));
				}
				if (Seconds < 0.2f) { First = FVector::Dist2D(Man->GetActorLocation(), From) / (Seconds + Step); }
				if (Stage == ERecovery::Lying)
				{
					Lowest = FMath::Min(Lowest, float(P.Z));
					const FVector Up = FVector::CrossProduct(Body->GetBoneLocation(TEXT("upperarm_r")) - Body->GetBoneLocation(TEXT("upperarm_l")), Body->GetBoneLocation(TEXT("neck_01")) - P).GetSafeNormal();
					ChestLying = Up.Z;
				}
				Pelvis = P;
				Head = H;
				if (Stage == ERecovery::None) { break; }
			}
			AddInfo(FString::Printf(TEXT("Falls %sran %.0f, goes on at %.0f cm/s, %.0f cm in all; lies at %.0f cm, chest up %.2f; biggest step of the hips %.1f cm (at %.2f s), of the head %.1f; up after %.1f s"),
				*Name, RunSpeed, First, FVector::Dist2D(Man->GetActorLocation(), From), Lowest, ChestLying, Jump, JumpAt, HeadJump, Seconds));
			TestTrue(Name + TEXT("falls, lies, gets up, finds his balance, runs"), Stages == TArray<ERecovery>({ ERecovery::Falling, ERecovery::Lying, ERecovery::GettingUp, ERecovery::Balancing, ERecovery::None }));
			TestTrue(Name + TEXT("he lies on the grass"), Lowest < 40.f);
			TestTrue(Name + TEXT("on that side"), bFront ? ChestLying < -0.2f : ChestLying > 0.5f);
			TestTrue(Name + TEXT("his hips never jump"), Jump < 14.f);
			TestTrue(Name + TEXT("he can act again"), !Man->IsDowned());
			if (bFront) { TestTrue(Name + TEXT("he keeps the speed he had"), First > RunSpeed * 0.6f && First < RunSpeed * 1.4f); }
		}
	}

	// The whole of it: a slide from the side that meets the man and not the ball. If the referee would not whistle it, he only stumbles.
	for (const TCHAR* Side : { TEXT("Cat"), TEXT("Duck") })
	for (const bool bWhistled : { true, false })
	{
		FTackleScene S;
		if (!S.Make(*this, Side, FVector(165.f, -75.f, 0.f), 90.f)) { return false; }
		S.Ball->Release();
		S.Ball->SetActorLocation(FVector(-2000.f, 0.f, 25.f), false, nullptr, ETeleportType::TeleportPhysics);
		for (int32 i = 0; i < 6; ++i) { S.World.TickTestWorld(Step); }
		const ASoccerGameMode* Mode = S.World.GetTestWorld()->GetAuthGameMode<ASoccerGameMode>();
		if (!TestTrue(TEXT("there is a referee"), Mode && Mode->Fouls)) { return false; }
		TGuardValue<bool> Rule(const_cast<USoccerFoulRules&>(Mode->Fouls->GetRules()).bAIPlainContactIsFoul, bWhistled);
		S.Me->Tackle(false);
		float Apart = 1000.f;
		for (int32 i = 0; i < 50 && !S.Foe->IsDowned(); ++i)
		{
			S.Foe->AddMovementInput(FVector::RightVector, 1.f);
			S.World.TickTestWorld(Step);
			Apart = FVector::Dist2D(S.Me->GetActorLocation(), S.Foe->GetActorLocation());
		}
		AddInfo(FString::Printf(TEXT("Falls %s: a slide takes the man, whistled %d, %.0f cm between them"), Side, bWhistled, Apart));
		TestEqual(FString::Printf(TEXT("%s: his leg brings the man down, if it is a foul"), Side), S.Foe->IsDowned(), bWhistled);
	}

	// Brought down, he loses the ball; and a man who runs into the slider's back is not the slider's doing.
	{
		FTackleScene S;
		if (!S.Make(*this, TEXT("Cat"), FVector(600.f, 0.f, 0.f), 180.f)) { return false; }
		const float Upright = S.Me->GetCapsuleComponent()->GetUnscaledCapsuleRadius();
		const EVisibilityBasedAnimTickOption Ticks = S.Me->GetBodyMesh()->VisibilityBasedAnimTickOption;
		for (int32 i = 0; i < 10; ++i) { S.World.TickTestWorld(Step); }
		TestTrue(TEXT("he has the ball"), S.Ball->Dribbler == S.Foe);
		S.Foe->Combat->Trip(FVector(0.f, 450.f, 0.f));
		S.World.TickTestWorld(Step);
		S.World.TickTestWorld(Step);
		TestTrue(TEXT("on the ground he has it no more"), S.Foe->IsDowned() && !S.Ball->Dribbler);
		S.Foe->Combat->StandUp();
		TestTrue(TEXT("put back on his feet for a restart he is ready at once"), S.Foe->Combat->GetRecovery() == ERecovery::None && S.Foe->Tackle(false));

		S.Ball->SetActorLocation(FVector(-2000.f, 0.f, 25.f), false, nullptr, ETeleportType::TeleportPhysics);
		for (int32 i = 0; i < 90; ++i) { S.World.TickTestWorld(Step); }
		S.Me->SetActorLocationAndRotation(FVector(0.f, 0.f, 92.f), FRotator::ZeroRotator, false, nullptr, ETeleportType::TeleportPhysics);
		S.Foe->SetActorLocationAndRotation(FVector(-90.f, 0.f, 92.f), FRotator::ZeroRotator, false, nullptr, ETeleportType::TeleportPhysics);
		S.Foe->SetSprinting(true);
		TestTrue(TEXT("he slides"), S.Me->Tackle(false));
		for (int32 i = 0; i < 50; ++i) { S.Foe->AddMovementInput(Ahead, 1.f); S.World.TickTestWorld(Step); }
		TestFalse(TEXT("a man behind him is not brought down"), S.Foe->IsDowned());
		for (int32 i = 0; i < 120; ++i) { S.World.TickTestWorld(Step); }
		TestEqual(TEXT("after the slide he is as wide as before"), S.Me->GetCapsuleComponent()->GetUnscaledCapsuleRadius(), Upright);
		TestTrue(TEXT("and his bones rest again when unseen"), S.Me->GetBodyMesh()->VisibilityBasedAnimTickOption == Ticks);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSoccerTackleSweepTest, "SoccerGame.Combat.TackleSweep", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

// The same slide at a man on the run, begun at every point of his stride and from both sides, as the AI judges it: nearly all of them win the ball.
bool FSoccerTackleSweepTest::RunTest(const FString& Parameters)
{
	constexpr int32 Slides = 8;
	for (const TCHAR* Side : { TEXT("Cat"), TEXT("Duck") })
	for (const float Fps : { 60.f, 30.f })
	{
		int32 Won = 0;
		for (int32 k = 0; k < Slides; ++k)
		{
			const float Aside = k % 2 ? 1.f : -1.f, Step = 1.f / Fps;
			FTackleScene S;
			if (!S.Make(*this, Side, FVector::ZeroVector, 0.f)) { return false; }
			S.Me->SetActorLocationAndRotation(FVector(900.f + 25.f * (k / 2), Aside * 380.f, 92.f), FRotator(0.f, 180.f, 0.f), false, nullptr, ETeleportType::TeleportPhysics);
			bool bIn = false, bSure = false;
			for (float T = 0.f; T < 4.f && S.Ball->Dribbler == S.Foe && (!bIn || S.Me->IsTackling()); T += Step)
			{
				S.Foe->AddMovementInput(FVector::ForwardVector, 1.f);
				if (!bIn) { S.Me->AddMovementInput(((S.Ball->GetActorLocation() - S.Me->GetActorLocation()) * FVector(1.f, 1.f, 0.f) + S.Foe->GetVelocity() * 0.35f).GetSafeNormal2D(), 1.f); }
				FVector Way;
				if (!bIn && T > 0.3f && S.Me->AimTackle(Way, &bSure) && bSure) { bIn = S.Me->Tackle(false); }
				S.World.TickTestWorld(Step);
			}
			Won += bIn && S.Ball->Dribbler != S.Foe;
		}
		TestTrue(FString::Printf(TEXT("%s, %.0f fps: %d of %d slides win the ball"), Side, Fps, Won, Slides), Won >= Slides - 1);
	}
	return true;
}

#endif
