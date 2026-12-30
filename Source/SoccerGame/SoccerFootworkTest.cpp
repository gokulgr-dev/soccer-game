#include "SoccerFootwork.h"
#include "SoccerAnimInstance.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMeshActor.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Misc/AutomationTest.h"
#include "SoccerCharacter.h"
#include "Tests/AutomationCommon.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSoccerFootworkRulesTest, "SoccerGame.Movement.FootworkRules",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSoccerFootworkRulesTest::RunTest(const FString& Parameters)
{
	const FVector Ahead = FVector::ForwardVector, Right = FVector::RightVector;
	TestEqual(TEXT("walking, he turns as he likes"), FSoccerFootwork::Steer(Ahead * 120.f, -Ahead), -Ahead);
	TestTrue(TEXT("standing, he sets off straight away"), FSoccerFootwork::Steer(FVector::ZeroVector, Right).Equals(Right, 0.001f));
	TestNearlyEqual(TEXT("sprinting, he can only bend his run to the right"), float(FSoccerFootwork::Steer(Ahead * 600.f, Right).Rotation().Yaw), 14.f, 0.1f);
	TestNearlyEqual(TEXT("and to the left"), float(FSoccerFootwork::Steer(Ahead * 600.f, -Right).Rotation().Yaw), -14.f, 0.1f);
	TestTrue(TEXT("a small correction is not limited"), FSoccerFootwork::Steer(Ahead * 600.f, FRotator(0.f, 10.f, 0.f).Vector()).Equals(FRotator(0.f, 10.f, 0.f).Vector(), 0.001f));
	TestTrue(TEXT("back the way he came at a run: plant"), FSoccerFootwork::NeedsPlant(Ahead * 380.f, -Ahead));
	TestFalse(TEXT("a quarter turn is run"), FSoccerFootwork::NeedsPlant(Ahead * 600.f, Right));
	TestFalse(TEXT("a walk just turns"), FSoccerFootwork::NeedsPlant(Ahead * 190.f, -Ahead));
	TestTrue(TEXT("he pushes hardest off the mark"), FSoccerFootwork::Acceleration(0.f, 600.f) > 3.f * FSoccerFootwork::Acceleration(600.f, 600.f));

	// The planted foot stays put from the moment it lands until he pushes off, and the body goes round the short way without a jump.
	for (const float Way : { 1.f, -1.f })
	{
		FSoccerFootwork Feet;
		const FVector To = FRotator(0.f, 170.f * Way, 0.f).Vector();
		Feet.BeginTurn(FVector::ZeroVector, Ahead * 600.f, To, 0.f);
		const FSoccerFootwork::FFoot& Outer = Way > 0.f ? Feet.Left : Feet.Right;
		constexpr float Dt = 1.f / 60.f;
		float LastYaw = 0.f, Slid = 0.f, Biggest = 0.f, Seconds = 0.f, Twist = 0.f;
		FVector Planted = FVector::ZeroVector, At = FVector::ZeroVector;
		while (Feet.IsTurning() && Seconds < 2.f)
		{
			const float Braked = FMath::Min(Seconds, FSoccerFootwork::BrakeSeconds(600.f));
			At.X = 600.f * Braked - 0.5f * 600.f / FSoccerFootwork::BrakeSeconds(600.f) * Braked * Braked;
			const float Was = Outer.Turned;
			Feet.Tick(Dt, At, Ahead * 600.f * (1.f - Braked / FSoccerFootwork::BrakeSeconds(600.f)), At + FVector(0.f, -10.f, 10.f), At + FVector(0.f, 10.f, 10.f));
			Twist = FMath::Max(Twist, FMath::Abs(Outer.Turned - Was));
			Seconds += Dt;
			if (Feet.IsTurning())
			{
				Biggest = FMath::Max(Biggest, FMath::Abs(Feet.BodyYaw() - LastYaw));
				LastYaw = Feet.BodyYaw();
			}
			if (Outer.bHeld && Outer.At.Equals(Outer.Land, 0.01f))
			{
				if (Planted.IsZero()) { Planted = Outer.At; }
				Slid = FMath::Max(Slid, float(FVector::Dist(Planted, Outer.At)));
			}
		}
		TestTrue(FString::Printf(TEXT("the outside foot is planted (%.1f cm of slide)"), Slid), !Planted.IsZero() && Slid < 0.5f);
		TestTrue(TEXT("it lands in front of where he stops"), Planted.X > FSoccerFootwork::BrakeSeconds(600.f) * 300.f);
		TestNearlyEqual(TEXT("he ends up facing the new way"), LastYaw, 170.f * Way, 1.f);
		TestTrue(FString::Printf(TEXT("no snap: %.1f degrees in a frame"), Biggest), Biggest < 13.f);
		TestTrue(FString::Printf(TEXT("the foot turns with the step, not at once (%.2f of it in a frame)"), Twist), Twist > 0.f && Twist < 0.3f);
		TestTrue(FString::Printf(TEXT("round in %.2f s"), Seconds), Seconds > 0.5f && Seconds < 0.8f);
	}

	// The stick sweeps round in the middle of a turn, at any moment and to any side: the body never snaps.
	for (int32 At = 0; At < 40; ++At)
	{
		for (const float New : { -90.f, -135.f, 90.f, 135.f, 225.f })
		{
			FSoccerFootwork Feet;
			Feet.BeginTurn(FVector::ZeroVector, Ahead * 600.f, -Ahead, 0.f);
			float LastYaw = 0.f, Biggest = 0.f;
			for (int32 Frame = 0; Frame < 60 && Feet.IsTurning(); ++Frame)
			{
				if (Frame == At) { Feet.Redirect(FRotator(0.f, New, 0.f).Vector()); }
				Feet.Tick(1.f / 60.f, FVector::ZeroVector, FVector::ZeroVector, FVector(0.f, -10.f, 10.f), FVector(0.f, 10.f, 10.f));
				if (Feet.IsTurning())
				{
					Biggest = FMath::Max(Biggest, FMath::Abs(FMath::FindDeltaAngleDegrees(LastYaw, Feet.BodyYaw())));
					LastYaw = Feet.BodyYaw();
				}
			}
			if (Biggest >= 13.f) { AddError(FString::Printf(TEXT("stick to %.0f in frame %d: the body jumps %.0f degrees"), New, At, Biggest)); }
		}
	}
	TestFalse(TEXT("a stick springing back is no turn"), FSoccerFootwork::NeedsPlant(Ahead * 600.f, -Ahead * 0.2f));

	// He stops, then thinks better of it and turns back: the hips do not pop up in between. And a foot does not reach for a place he is kept from.
	FSoccerFootwork Dip;
	Dip.BeginStop(FVector::ZeroVector, Ahead * 600.f, 0.f, true);
	auto Down = [&Dip]() { Dip.Tick(1.f / 60.f, FVector::ZeroVector, FVector::ZeroVector, FVector(0.f, -10.f, 10.f), FVector(0.f, 10.f, 10.f)); };
	for (int32 i = 0; i < 15; ++i) { Down(); }
	TestTrue(TEXT("a man held up while he brakes puts his foot down near him"), Dip.Left.bHeld || Dip.Right.bHeld ? FVector::Dist2D(Dip.Left.bHeld ? Dip.Left.Land : Dip.Right.Land, FVector::ZeroVector) < 0.5f * Dip.Leg : false);
	const float Deep = Dip.Crouch;
	Dip.BeginTurn(FVector::ZeroVector, Ahead * 400.f, -Ahead, 0.f);
	Down();
	TestTrue(FString::Printf(TEXT("hips from %.2f to %.2f in a frame"), Deep, Dip.Crouch), Deep > 0.3f && FMath::Abs(Dip.Crouch - Deep) < 0.15f);

	FSoccerFootwork Mind;
	Mind.BeginTurn(FVector::ZeroVector, Ahead * 600.f, -Ahead, 0.f);
	TestTrue(TEXT("still going back"), Mind.Redirect(-Ahead) && Mind.IsTurning());
	TestTrue(TEXT("changed his mind: he runs on"), !Mind.Redirect(Ahead) && !Mind.IsTurning());

	const FVector2f Max(60.f, 25.f);
	TestTrue(TEXT("he looks at a ball in front"), USoccerAnimInstance::ComputeLook(FVector(500.f, 0.f, 0.f), Max).IsNearlyZero(0.1f));
	TestNearlyEqual(TEXT("and to his right"), USoccerAnimInstance::ComputeLook(FVector(500.f, 500.f, 0.f), Max).X, 45.f, 0.1f);
	TestTrue(TEXT("never like an owl"), FMath::Abs(USoccerAnimInstance::ComputeLook(FVector(-10.f, 500.f, 0.f), Max).X) <= 60.f);
	TestTrue(TEXT("a ball behind him is let go"), USoccerAnimInstance::ComputeLook(FVector(-500.f, 5.f, 0.f), Max).IsNearlyZero(0.1f));
	return true;
}

// Issues 4 to 6 of the revision list: FIFA takes about 1.1 s to turn back out of a sprint, 0.75 to 1 s for a quarter turn and 0.45 s to stop.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSoccerFootworkTest, "SoccerGame.Movement.Footwork",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSoccerFootworkTest::RunTest(const FString& Parameters)
{
	for (const TCHAR* Side : { TEXT("Cat"), TEXT("Duck") })
	{
		for (const float Fps : { 60.f, 30.f })
		{
			const float Dt = 1.f / Fps;
			const FString Name = FString::Printf(TEXT("%s at %.0f fps: "), Side, Fps);
			UClass* Class = LoadClass<ASoccerCharacter>(nullptr, *FString::Printf(TEXT("/Game/Characters/Player/BP_%s_Player.BP_%s_Player_C"), Side, Side));
			FTestWorldWrapper World;
			if (!TestNotNull(Side, Class) || !TestTrue(TEXT("world starts"), World.CreateTestWorld(EWorldType::Game) && World.BeginPlayInTestWorld()))
			{
				World.ForwardErrorMessages(this);
				continue;
			}
			AStaticMeshActor* Floor = World.GetTestWorld()->SpawnActor<AStaticMeshActor>(AStaticMeshActor::StaticClass(), FTransform(FRotator::ZeroRotator, FVector(0.f, 0.f, -50.f)));
			Floor->SetMobility(EComponentMobility::Movable);
			Floor->GetStaticMeshComponent()->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")));
			Floor->SetActorScale3D(FVector(200.f, 200.f, 1.f));
			ASoccerCharacter* Me = World.GetTestWorld()->SpawnActor<ASoccerCharacter>(Class, FTransform(FVector(0.f, 0.f, 92.f)));
			if (!TestNotNull(TEXT("player"), Me)) { continue; }
			Me->SpawnDefaultController();
			if (Me->GetController()) { Me->GetController()->SetActorTickEnabled(false); } // the test moves him, not the AI
			USkeletalMeshComponent* Body = Me->GetBodyMesh();
			Body->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones; // nothing is drawn in a test
			Body->bEnableUpdateRateOptimizations = false;
			AddInfo(FString::Printf(TEXT("%sankle %.1f cm, leg %.1f cm"), *Name, Me->GetFootwork().Ankle, Me->GetFootwork().Leg));

			int32 HeldTurn = 0, HeldStop = 0; // frames with a foot down in each
			float Slid = 0.f, Miss = 0.f, Sideways = 0.f; // worst: a planted ankle's step in a frame, how far the drawn ankle is off its plant, body off the run
			FVector Front = FVector(0.f, 1e6f, 0.f); // the furthest a foot came down in the last stop, which goes to -Y
			FString Worst;
			FVector Last[2] = { FVector::ZeroVector, FVector::ZeroVector };
			auto Frame = [&](const FVector& Way)
			{
				if (!Way.IsZero()) { Me->AddMovementInput(Way, 1.f); }
				World.TickTestWorld(Dt);
				const FSoccerFootwork& Feet = Me->GetFootwork();
				const FSoccerFootwork::FFoot* Both[] = { &Feet.Left, &Feet.Right };
				for (int32 i = 0; i < 2; ++i)
				{
					const bool bDown = Both[i]->bHeld && Both[i]->At.Equals(Both[i]->Land, 0.1f);
					const FVector Ankle = Body->GetBoneLocation(i ? TEXT("foot_r") : TEXT("foot_l"));
					if (bDown && !Last[i].IsZero())
					{
						Slid = FMath::Max(Slid, float(FVector::Dist2D(Ankle, Last[i])));
						if (const float Off = FVector::Dist(Ankle, Both[i]->Land); Off > Miss)
						{
							Miss = Off;
							Worst = FString::Printf(TEXT("%s in a %s at %.0f cm/s, %.0f cm from the hips"), i ? TEXT("right") : TEXT("left"), Feet.IsTurning() ? TEXT("turn") : TEXT("stop"),
								Me->GetVelocity().Size2D(), FVector::Dist2D(Both[i]->Land, Me->GetActorLocation()));
						}
					}
					if (bDown && !Feet.IsTurning() && Both[i]->Land.Y < Front.Y) { Front = Both[i]->Land; }
					HeldTurn += bDown && Feet.IsTurning();
					HeldStop += bDown && !Feet.IsTurning();
					Last[i] = bDown ? Ankle : FVector::ZeroVector;
				}
				const FVector Run = Me->GetVelocity();
				if (Run.Size2D() > 300.f && !Me->IsTurning())
				{
					Sideways = FMath::Max(Sideways, FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(float(FVector::DotProduct(Run.GetSafeNormal2D(), Me->GetActorForwardVector())), -1.f, 1.f))));
				}
			};
			auto Until = [&](const FVector& Way, TFunctionRef<bool()> Done)
			{
				float T = 0.f;
				while (!Done() && T < 4.f) { Frame(Way); T += Dt; }
				return T;
			};
			for (int32 i = 0; i < 30; ++i) { Frame(FVector::ZeroVector); }
			Me->SetSprinting(true);
			const FVector East = FVector::ForwardVector, South = FVector::RightVector;
			const float Start = Until(East, [&]() { return Me->GetVelocity().X > 540.f; });
			for (int32 i = 0; i < Fps; ++i) { Frame(East); }
			const float Quarter = Until(South, [&]() { return Me->GetVelocity().Y > 540.f; });
			for (int32 i = 0; i < Fps; ++i) { Frame(South); }
			const float Back = Until(-South, [&]() { return Me->GetVelocity().Y < -540.f; });
			for (int32 i = 0; i < Fps; ++i) { Frame(-South); }
			const FVector From = Me->GetActorLocation();
			Front.Y = 1e6f;
			const float Stop = Until(FVector::ZeroVector, [&]() { return Me->GetVelocity().Size2D() < 5.f; });
			const float Way = FVector::Dist2D(From, Me->GetActorLocation());
			for (int32 i = 0; i < Fps; ++i) { Frame(FVector::ZeroVector); }
			const float Lead = Me->GetActorLocation().Y - Front.Y;
			TestTrue(FString::Printf(TEXT("%sin a stop a foot is out in front of him (%.0f cm)"), *Name, Lead), Lead > 8.f && Lead < 60.f);
			AddInfo(FString::Printf(TEXT("%sfront foot %.0f cm ahead of the stop"), *Name, Lead));
			AddInfo(FString::Printf(TEXT("%sstart %.2f s, quarter turn %.2f, back %.2f, stop %.2f s in %.0f cm; planted ankle slides %.1f cm a frame, %.1f cm off its place (%s), body at most %.0f degrees off the run"),
				*Name, Start, Quarter, Back, Stop, Way, Slid, Miss, *Worst, Sideways));
			TestTrue(FString::Printf(TEXT("%sbuilds up to a sprint (%.2f s)"), *Name, Start), Start >= 0.5f && Start <= 0.9f);
			TestTrue(FString::Printf(TEXT("%sruns a quarter turn (%.2f s)"), *Name, Quarter), Quarter >= 0.5f && Quarter <= 1.f);
			TestTrue(FString::Printf(TEXT("%splants and comes back (%.2f s)"), *Name, Back), Back >= 0.9f && Back <= 1.3f);
			TestTrue(FString::Printf(TEXT("%sbrakes to a stand (%.2f s)"), *Name, Stop), Stop >= 0.4f && Stop <= 0.56f);
			TestTrue(FString::Printf(TEXT("%sthe planted foot stays put (%.1f cm a frame, %.1f cm off)"), *Name, Slid, Miss), Miss > 0.f && Miss < 5.f && Slid < 5.f);
			TestTrue(FString::Printf(TEXT("%shis body faces the way he runs (%.0f degrees)"), *Name, Sideways), Sideways < 35.f);
			TestTrue(FString::Printf(TEXT("%sa foot is down in the turn (%d frames) and in the stop (%d)"), *Name, HeldTurn, HeldStop), HeldTurn >= 0.2f * Fps && HeldStop >= 0.2f * Fps);

			// Changes of mind: the stick let go just after a turn began, and a restart that moves him in the middle of one.
			Me->SetSprinting(true);
			Until(East, [&]() { return Me->GetVelocity().X > 540.f; });
			Frame(-East);
			for (int32 i = 0; i < Fps * 1.5f; ++i) { Frame(FVector::ZeroVector); }
			TestTrue(Name + TEXT("a flick back and nothing more: he stops, and does not turn round"), Me->GetActorForwardVector().X > 0.8f && Me->GetVelocity().Size2D() < 5.f);
			Until(East, [&]() { return Me->GetVelocity().X > 540.f; });
			for (int32 i = 0; i < Fps * 0.3f; ++i) { Frame(-East); }
			TestTrue(Name + TEXT("in the middle of a turn"), Me->IsTurning());
			Me->SetActorLocationAndRotation(FVector(0.f, 1000.f, Me->GetActorLocation().Z), FRotator(0.f, 90.f, 0.f), false, nullptr, ETeleportType::TeleportPhysics);
			Frame(FVector::ZeroVector);
			TestTrue(Name + TEXT("put down at a restart: he faces the way he was put, on his own feet"), Me->GetActorForwardVector().Y > 0.95f && !Me->IsTurning() && Me->GetFootwork().Left.Weight < 0.01f);
			for (int32 i = 0; i < 2; ++i) { Frame(FVector::ZeroVector); }
			float Reach = 0.f; // a foot held at the old place would pull the leg out from under him
			for (const TCHAR* Bone : { TEXT("foot_l"), TEXT("foot_r") }) { Reach = FMath::Max(Reach, float(FVector::Dist2D(Body->GetBoneLocation(Bone), Me->GetActorLocation()))); }
			TestTrue(FString::Printf(TEXT("%sand they are under him (%.0f cm off)"), *Name, Reach), Reach < 30.f);
			for (int32 i = 0; i < Fps; ++i) { Frame(FVector::ZeroVector); }
			TestTrue(Name + TEXT("and he is free again"), Me->GetFootwork().GetMove() == FSoccerFootwork::EMove::Run && Me->GetFootwork().Left.Weight < 0.01f);
		}
	}
	return true;
}

// Issue 10: a collision moves both bodies, and they come back up.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSoccerBumpTest, "SoccerGame.Movement.Bump",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSoccerBumpTest::RunTest(const FString& Parameters)
{
	for (const float Fps : { 60.f, 30.f }) // a jog, and a sprint where one frame is half a metre
	{
		const bool bSprint = Fps < 60.f;
		UClass* Class = LoadClass<ASoccerCharacter>(nullptr, TEXT("/Game/Characters/Player/BP_Duck_Player.BP_Duck_Player_C"));
		FTestWorldWrapper World;
		if (!TestNotNull(TEXT("Duck"), Class) || !TestTrue(TEXT("world starts"), World.CreateTestWorld(EWorldType::Game) && World.BeginPlayInTestWorld()))
		{
			World.ForwardErrorMessages(this);
			return false;
		}
		AStaticMeshActor* Floor = World.GetTestWorld()->SpawnActor<AStaticMeshActor>(AStaticMeshActor::StaticClass(), FTransform(FRotator::ZeroRotator, FVector(0.f, 0.f, -50.f)));
		Floor->SetMobility(EComponentMobility::Movable);
		Floor->GetStaticMeshComponent()->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")));
		Floor->SetActorScale3D(FVector(100.f, 100.f, 1.f));
		ASoccerCharacter* Men[2];
		for (int32 i = 0; i < 2; ++i)
		{
			Men[i] = World.GetTestWorld()->SpawnActor<ASoccerCharacter>(Class, FTransform(FVector(i ? 400.f : -400.f, i ? 15.f : -15.f, 92.f)));
			if (!TestNotNull(TEXT("player"), Men[i])) { return false; }
			Men[i]->SpawnDefaultController();
			if (Men[i]->GetController()) { Men[i]->GetController()->SetActorTickEnabled(false); }
			Men[i]->SetSprinting(bSprint);
		}
		float Most[2] = { 0.f, 0.f };
		FVector First[2] = { FVector::ZeroVector, FVector::ZeroVector };
		for (int32 Frame = 0; Frame < 3 * Fps; ++Frame)
		{
			for (int32 i = 0; i < 2 && Frame < 1.5f * Fps; ++i) { Men[i]->AddMovementInput(FVector(i ? -1.f : 1.f, 0.f, 0.f), 1.f); }
			World.TickTestWorld(1.f / Fps);
			for (int32 i = 0; i < 2; ++i)
			{
				Most[i] = FMath::Max(Most[i], float(Men[i]->GetSway().Size()));
				if (First[i].IsZero()) { First[i] = Men[i]->GetSway(); }
			}
		}
		TestTrue(FString::Printf(TEXT("both feel it at %.0f fps (%.1f and %.1f degrees)"), Fps, Most[0], Most[1]), Most[0] > 4.f && Most[1] > 4.f && Most[0] < 25.f && Most[1] < 25.f);
		TestTrue(TEXT("each is knocked back the way he came"), First[0].X < 0.f && First[1].X > 0.f);
		TestTrue(TEXT("and stands straight again"), Men[0]->GetSway().Size() < 0.5f && Men[1]->GetSway().Size() < 0.5f);

		// Robbed by a slide in full stride: he loses speed, tips the way he is hit, and recovers.
		Men[0]->SetActorLocation(FVector(-800.f, 800.f, Men[0]->GetActorLocation().Z));
		for (int32 Frame = 0; Frame < Fps; ++Frame) { Men[0]->AddMovementInput(FVector::ForwardVector, 1.f); World.TickTestWorld(1.f / Fps); }
		const float Before = Men[0]->GetVelocity().Size2D();
		Men[0]->Stagger(FVector(0.f, 300.f, 0.f), true);
		Men[0]->AddMovementInput(FVector::ForwardVector, 1.f);
		World.TickTestWorld(1.f / Fps);
		const float After = Men[0]->GetVelocity().Size2D();
		float Tip = 0.f;
		for (int32 Frame = 0; Frame < 1.5f * Fps; ++Frame) { Tip = FMath::Max(Tip, float(Men[0]->GetSway().Y)); Men[0]->AddMovementInput(FVector::ForwardVector, 1.f); World.TickTestWorld(1.f / Fps); }
		TestTrue(FString::Printf(TEXT("a tackled man stumbles: %.0f to %.0f cm/s, %.0f degrees over"), Before, After, Tip), After < 0.75f * Before && Tip > 12.f && Tip < 35.f);
		TestTrue(TEXT("...and runs on"), Men[0]->GetVelocity().Size2D() > 0.9f * Before && Men[0]->GetSway().Size() < 0.5f);
	}
	return true;
}


// Feet on the grass in every move, both teams. Slip = how far a toe that is down gets from where it came down (cm), until it lifts or comes forward under him to the next step.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSoccerFeetGripTest, "SoccerGame.Movement.FeetGrip",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSoccerFeetGripTest::RunTest(const FString& Parameters)
{
	// Up to four parts: seconds, which way he runs (deg, the world), how hard (0 = stands), sprinting; Face: he is turned to look that way (deg), else he turns into his run.
	struct FPart { float Seconds; float Way; float Push; bool bSprint; float Face = NAN; };
	struct FMove { const TCHAR* Name; TArray<FPart> Before, Watched; float Limit; };
	const FMove Moves[] = {
		{ TEXT("start to a run"), { { 0.5f, 0.f, 0.f, false } }, { { 0.7f, 0.f, 1.f, false } }, 5.f },
		{ TEXT("start to a sprint"), { { 0.5f, 0.f, 0.f, false } }, { { 0.8f, 0.f, 1.f, true } }, 5.f },
		{ TEXT("start to the side"), { { 0.5f, 0.f, 0.f, false } }, { { 0.8f, 90.f, 1.f, false } }, 5.f },
		{ TEXT("start backwards"), { { 0.5f, 0.f, 0.f, false } }, { { 0.9f, 180.f, 1.f, false } }, 10.f },
		{ TEXT("walk"), { { 1.f, 0.f, 0.4f, false } }, { { 1.5f, 0.f, 0.4f, false } }, 5.f },
		{ TEXT("run"), { { 1.f, 0.f, 1.f, false } }, { { 1.5f, 0.f, 1.f, false } }, 5.f },
		{ TEXT("sprint"), { { 1.2f, 0.f, 1.f, true } }, { { 1.f, 0.f, 1.f, true } }, 5.f },
		{ TEXT("sprint to run"), { { 1.2f, 0.f, 1.f, true } }, { { 0.8f, 0.f, 1.f, false } }, 5.f },
		{ TEXT("run to walk"), { { 1.f, 0.f, 1.f, false } }, { { 0.8f, 0.f, 0.4f, false } }, 5.f },
		{ TEXT("quarter turn at a run"), { { 1.f, 0.f, 1.f, false } }, { { 0.8f, 90.f, 1.f, false } }, 5.f },
		{ TEXT("quarter turn at a sprint"), { { 1.2f, 0.f, 1.f, true } }, { { 0.9f, 90.f, 1.f, true } }, 5.f },
		{ TEXT("back out of a sprint"), { { 1.2f, 0.f, 1.f, true } }, { { 1.2f, 180.f, 1.f, true } }, 5.f },
		{ TEXT("stop out of a sprint"), { { 1.2f, 0.f, 1.f, true } }, { { 1.2f, 0.f, 0.f, false } }, 5.f },
		{ TEXT("stop out of a walk"), { { 1.f, 0.f, 0.4f, false } }, { { 0.8f, 0.f, 0.f, false } }, 5.f },
		{ TEXT("side-steps"), { { 0.6f, 90.f, 0.45f, false, 0.f } }, { { 1.2f, 90.f, 0.45f, false, 0.f } }, 5.f },
		{ TEXT("backwards"), { { 0.6f, 180.f, 0.45f, false, 0.f } }, { { 1.2f, 180.f, 0.45f, false, 0.f } }, 5.f },
		{ TEXT("stop out of side-steps"), { { 0.8f, 90.f, 0.5f, false, 0.f } }, { { 1.f, 0.f, 0.f, false, 0.f } }, 5.f },
		{ TEXT("stop out of steps back"), { { 0.8f, 180.f, 0.5f, false, 0.f } }, { { 1.f, 0.f, 0.f, false, 0.f } }, 5.f },
		{ TEXT("round on the spot, 60"), { { 0.6f, 0.f, 0.f, false, 0.f } }, { { 1.f, 0.f, 0.f, false, 60.f } }, 5.f },
		{ TEXT("round on the spot, 150"), { { 0.6f, 0.f, 0.f, false, 0.f } }, { { 1.4f, 0.f, 0.f, false, -150.f } }, 5.f },
	};
	for (const TCHAR* Side : { TEXT("Cat"), TEXT("Duck") })
	{
		UClass* Class = LoadClass<ASoccerCharacter>(nullptr, *FString::Printf(TEXT("/Game/Characters/Player/BP_%s_Player.BP_%s_Player_C"), Side, Side));
		for (int32 Run = 0; Run < 2 * UE_ARRAY_COUNT(Moves); ++Run)
		{
			const FMove& Move = Moves[Run / 2];
			const float Fps = Run % 2 ? 30.f : 60.f, Dt = 1.f / Fps;
			const FString Name = FString::Printf(TEXT("%s, %s, %.0f fps"), Side, Move.Name, Fps);
			FTestWorldWrapper World;
			if (!TestNotNull(Side, Class) || !TestTrue(TEXT("world starts"), World.CreateTestWorld(EWorldType::Game) && World.BeginPlayInTestWorld()))
			{
				World.ForwardErrorMessages(this);
				return false;
			}
			AStaticMeshActor* Floor = World.GetTestWorld()->SpawnActor<AStaticMeshActor>(AStaticMeshActor::StaticClass(), FTransform(FRotator::ZeroRotator, FVector(0.f, 0.f, -50.f)));
			Floor->SetMobility(EComponentMobility::Movable);
			Floor->GetStaticMeshComponent()->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")));
			Floor->SetActorScale3D(FVector(200.f, 200.f, 1.f));
			ASoccerCharacter* Me = World.GetTestWorld()->SpawnActor<ASoccerCharacter>(Class, FTransform(FVector(0.f, 0.f, 92.f)));
			if (!TestNotNull(TEXT("player"), Me)) { return false; }
			Me->SpawnDefaultController();
			if (Me->GetController()) { Me->GetController()->SetActorTickEnabled(false); }
			USkeletalMeshComponent* Body = Me->GetBodyMesh();
			Body->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
			Body->bEnableUpdateRateOptimizations = false;
			const TCHAR* Toes[] = { TEXT("ball_l"), TEXT("ball_r") };
			for (int32 i = 0; i < Fps / 3; ++i) { World.TickTestWorld(Dt); }
			const float Rest[] = { float(Body->GetBoneLocation(Toes[0]).Z), float(Body->GetBoneLocation(Toes[1]).Z) };
			FVector Down[2] = { FVector::ZeroVector, FVector::ZeroVector }, Under[2] = { FVector::ZeroVector, FVector::ZeroVector }; // where it came down; the toe seen from the body in the last frame
			float Slip[2] = { 0.f, 0.f }, Worst = 0.f, Total = 0.f;
			int32 Contacts = 0;
			float Twist = 0.f, Skate = 0.f; // deg: toes off the way the body faces; cm a toe goes in one frame while it all but touches the grass, whichever way
			FVector LastToe[2] = { FVector::ZeroVector, FVector::ZeroVector };
			auto Play = [&](const TArray<FPart>& Parts, bool bWatch)
			{
				for (const FPart& Part : Parts)
				{
					Me->SetSprinting(Part.bSprint);
					Me->GetCharacterMovement()->bOrientRotationToMovement = FMath::IsNaN(Part.Face);
					for (float T = 0.f; T < Part.Seconds; T += Dt)
					{
						if (Part.Push > 0.f) { Me->AddMovementInput(FRotator(0.f, Part.Way, 0.f).Vector(), Part.Push); }
						if (!FMath::IsNaN(Part.Face) && !Me->IsTurning()) // as the AI turns a man (TurnTo)
						{
							Me->SetActorRotation(FMath::RInterpConstantTo(Me->GetActorRotation(), FRotator(0.f, Part.Face, 0.f), Dt, 300.f));
						}
						World.TickTestWorld(Dt);
						for (int32 i = 0; i < 2 && bWatch; ++i)
						{
							const FVector Toe = Body->GetBoneLocation(Toes[i]);
							const FVector Seen = Toe - Me->GetActorLocation(), Way = Me->GetVelocity().Size2D() > 20.f ? Me->GetVelocity().GetSafeNormal2D() : FVector::ZeroVector;
							const bool bSwings = !Under[i].IsZero() && FVector::DotProduct(Seen - Under[i], Way) > 30.f * Dt;
							Under[i] = Seen;
							const FVector Points = Toe - Body->GetBoneLocation(i ? TEXT("foot_r") : TEXT("foot_l"));
							if (Toe.Z < Rest[i] + 1.5f && Points.Size2D() > 5.f) Twist = FMath::Max(Twist, FMath::Abs(FMath::FindDeltaAngleDegrees(float(Me->GetActorRotation().Yaw), float(Points.Rotation().Yaw))));
							if (Toe.Z < Rest[i] + 1.f && !LastToe[i].IsZero()) { Skate += FVector::Dist2D(Toe, LastToe[i]); }
							LastToe[i] = Toe;
							if (Toe.Z < Rest[i] + 1.5f && !bSwings)
							{
								if (Down[i].IsZero()) { Down[i] = Toe; Slip[i] = 0.f; ++Contacts; }
								Total -= Slip[i];
								Slip[i] = FMath::Max(Slip[i], float(FVector::Dist2D(Toe, Down[i])));
								Total += Slip[i];
								Worst = FMath::Max(Worst, Slip[i]);
							}
							else if (Toe.Z > Rest[i] + 2.5f || bSwings) { Down[i] = FVector::ZeroVector; Slip[i] = 0.f; }
						}
					}
				}
			};
			Play(Move.Before, false);
			Play(Move.Watched, true);
			const float Mean = Contacts ? Total / Contacts : 0.f;
			AddInfo(FString::Printf(TEXT("FeetGrip %s: %d steps, a toe slips %.0f cm at worst, %.1f on average; skates %.0f cm a step; toes %.0f deg off the body"), *Name, Contacts, Worst, Mean, Skate / FMath::Max(Contacts, 1), Twist));
			TestTrue(FString::Printf(TEXT("%s: the feet grip (%.0f cm at worst, limit %.0f)"), *Name, Worst, Move.Limit), Worst <= Move.Limit);
			TestTrue(FString::Printf(TEXT("%s: his feet do come down (%d steps)"), *Name, Contacts), Contacts >= 2);
			if (FCString::Strstr(Move.Name, TEXT("stop"))) { TestTrue(FString::Printf(TEXT("%s: his legs are not twisted (%.0f deg)"), *Name, Twist), Twist < 60.f); }
		}
	}
	return true;
}

#endif
