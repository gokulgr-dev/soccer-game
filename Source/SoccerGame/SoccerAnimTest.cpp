#include "SoccerAnimInstance.h"
#include "SoccerAnimNotifies.h"
#include "Animation/AnimMontage.h"
#include "Animation/AnimSequence.h"
#include "Animation/AnimNotifies/AnimNotify.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMeshActor.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Misc/AutomationTest.h"
#include "SoccerBall.h"
#include "SoccerCharacter.h"
#include "Tests/AutomationCommon.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSoccerAnimSpeedMappingTest, "SoccerGame.Anim.SpeedMapping",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSoccerAnimSpeedMappingTest::RunTest(const FString& Parameters)
{
	float AnimSpeed = 0.f, PlayRate = 0.f;

	// Duck: gameplay speeds are its natural clip speeds.
	USoccerAnimInstance::MapLocomotionSpeed(178.f, 1.f, AnimSpeed, PlayRate);
	TestEqual(TEXT("Duck jog maps to its clip jog"), AnimSpeed, 178.f);
	TestEqual(TEXT("Duck plays at 1x"), PlayRate, 1.f);

	// Cat (scale 1.5): gameplay jog 178 lands on its clip jog (~119) and the clip plays 1.5x, so stride x rate = capsule speed.
	USoccerAnimInstance::MapLocomotionSpeed(178.f, 1.5f, AnimSpeed, PlayRate);
	TestNearlyEqual(TEXT("Cat jog maps near its clip jog"), AnimSpeed, 118.67f, 0.1f);
	TestNearlyEqual(TEXT("Cat feet cover capsule speed"), AnimSpeed * PlayRate, 178.f, 0.01f);

	// Guard: a zero scale must not divide by zero.
	USoccerAnimInstance::MapLocomotionSpeed(0.f, 1.5f, AnimSpeed, PlayRate);
	TestEqual(TEXT("Standing Cat idles at 1x"), PlayRate, 1.f);

	USoccerAnimInstance::MapLocomotionSpeed(100.f, 0.f, AnimSpeed, PlayRate);
	TestTrue(TEXT("Zero scale stays finite"), FMath::IsFinite(AnimSpeed) && PlayRate > 0.f);
	return true;
}

// A cut from an acted shot once ran the Cat bent to one side and had the Duck swing one leg out and twice as high as the other. No foot slid and no
// timing was off, so only this sees it: both sides of a gait must do the same.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSoccerGaitBalanceTest, "SoccerGame.Anim.GaitBalance",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSoccerGaitBalanceTest::RunTest(const FString& Parameters)
{
	for (const TCHAR* Side : { TEXT("Cat"), TEXT("Duck") })
	{
		const float Scale = FCString::Strcmp(Side, TEXT("Cat")) == 0 ? 2.2f : 1.f; // how large the body is drawn
		for (const TCHAR* Gait : { TEXT("Walk"), TEXT("Run"), TEXT("Sprint") })
		{
			const FString Name = FString::Printf(TEXT("AS_%s_%s"), Side, Gait);
			const UAnimSequence* Clip = LoadObject<UAnimSequence>(nullptr, *FString::Printf(TEXT("/Game/Animations/Locomotion/%s.%s"), *Name, *Name));
			if (!TestNotNull(*Name, Clip)) { continue; }
			const FReferenceSkeleton& Bones = Clip->GetSkeleton()->GetReferenceSkeleton();
			for (const TCHAR* Bone : { TEXT("neck_01"), TEXT("pelvis"), TEXT("upperarm_l"), TEXT("upperarm_r"), TEXT("foot_l"), TEXT("foot_r"), TEXT("ball_l"), TEXT("ball_r") })
			{
				if (!TestTrue(Name + TEXT(" has ") + Bone, Bones.FindBoneIndex(Bone) != INDEX_NONE)) { return false; }
			}
			auto At = [&](const TCHAR* Bone, double Time)
			{
				FTransform Sum = FTransform::Identity;
				for (int32 i = Bones.FindBoneIndex(Bone); i != INDEX_NONE; i = Bones.GetParentIndex(i))
				{
					FTransform Local;
					Clip->GetBoneTransform(Local, FSkeletonPoseBoneIndex(i), FAnimExtractContext(Time), true);
					Sum = Sum * Local;
				}
				return Sum.GetLocation() * Scale;
			};
			// The mesh faces +Y and its left is +X.
			constexpr int32 Samples = 24;
			double Tilt = 0., Shoulders = 0., High[2] = { 0., 0. }, Wide[2] = { 0., 0. };
			for (int32 i = 0; i < Samples; ++i)
			{
				const double Time = Clip->GetPlayLength() * i / Samples;
				const FVector Up = At(TEXT("neck_01"), Time) - At(TEXT("pelvis"), Time), Across = At(TEXT("upperarm_l"), Time) - At(TEXT("upperarm_r"), Time);
				Tilt += FMath::RadiansToDegrees(FMath::Atan2(Up.X, Up.Z)) / Samples;
				Shoulders += FMath::RadiansToDegrees(FMath::Atan2(Across.Z, Across.X)) / Samples;
				for (int32 Foot = 0; Foot < 2; ++Foot)
				{
					High[Foot] = FMath::Max(High[Foot], At(Foot ? TEXT("foot_r") : TEXT("foot_l"), Time).Z);
					Wide[Foot] = FMath::Max(Wide[Foot], FMath::Abs(At(Foot ? TEXT("ball_r") : TEXT("ball_l"), Time).X));
				}
			}
			TestTrue(FString::Printf(TEXT("%s: upright, %.1f deg to one side, shoulders %.1f"), *Name, Tilt, Shoulders), FMath::Abs(Tilt) < 2. && FMath::Abs(Shoulders) < 3.);
			TestTrue(FString::Printf(TEXT("%s: both feet lift alike, %.0f and %.0f cm"), *Name, High[0], High[1]), High[0] > 8. && FMath::Abs(High[0] - High[1]) < 3.);
			TestTrue(FString::Printf(TEXT("%s: and neither leg swings out, %.0f and %.0f cm"), *Name, Wide[0], Wide[1]), FMath::Max(Wide[0], Wide[1]) < 22.);
		}
	}
	return true;
}

// SEN-208: the inertialized blend-out removes a montage as soon as it triggers, so a kick or fall montage that blends out
// early never reaches its notifies (no contact frame, no sound). These must play to the end and carry their sound.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSoccerAnimAudioNotifyTest, "SoccerGame.Anim.AudioNotifies",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSoccerAnimAudioNotifyTest::RunTest(const FString& Parameters)
{
	const TPair<const TCHAR*, const TCHAR*> Cases[] = {
		{ TEXT("Shot"), TEXT("Kick") }, { TEXT("Pass"), TEXT("Pass") },
		{ TEXT("HitFall"), TEXT("Fall") }, { TEXT("HitFromKickMaya"), TEXT("Fall") } };
	for (const TCHAR* Side : { TEXT("Cat"), TEXT("Duck") })
	{
		for (const TPair<const TCHAR*, const TCHAR*>& Case : Cases)
		{
			const FString Name = FString::Printf(TEXT("AM_%s_%s"), Side, Case.Key);
			const UAnimMontage* Montage = LoadObject<UAnimMontage>(nullptr,
				*FString::Printf(TEXT("/Game/Characters/Montages/%s.%s"), *Name, *Name));
			if (!TestNotNull(*Name, Montage))
			{
				continue;
			}
			TestEqual(*(Name + TEXT(" blends out only at its end")), Montage->BlendOutTriggerTime, 0.f);
			const FString Sound = FString::Printf(TEXT("AN_MS_%s_C"), Case.Value);
			const FAnimNotifyEvent* Audio = Montage->Notifies.FindByPredicate(
				[&Sound](const FAnimNotifyEvent& Event) { return Event.Notify && Event.Notify->GetClass()->GetName() == Sound; });
			TestNotNull(*(Name + TEXT(" has ") + Sound), Audio);
			// On a kick, the sound and the ball must leave together.
			const FAnimNotifyEvent* Contact = Montage->Notifies.FindByPredicate(
				[](const FAnimNotifyEvent& Event) { return Cast<USoccerKickContactNotify>(Event.Notify) != nullptr; });
			if (Audio && Contact)
			{
				TestEqual(*(Name + TEXT(" sound is on the contact frame")), Audio->GetTriggerTime(), Contact->GetTriggerTime(), 0.01f);
			}
		}
	}
	return true;
}

// Bank into the turn, tip into a start, sit back in a stop, never past the limits.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSoccerLeanTest, "SoccerGame.Anim.Lean",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSoccerLeanTest::RunTest(const FString& Parameters)
{
	auto Lean = [](float Forward, float Right) { return USoccerAnimInstance::ComputeLean(FVector2f(Forward, Right), 2000.f, 16.f, 12.f); };
	TestEqual(TEXT("steady running does not lean"), Lean(0.f, 0.f), FVector2f::ZeroVector);
	TestEqual(TEXT("half a turn to the right banks right"), Lean(0.f, 1000.f), FVector2f(8.f, 0.f));
	TestEqual(TEXT("a hard left turn stops at the limit"), Lean(0.f, -9000.f), FVector2f(-16.f, 0.f));
	TestEqual(TEXT("a start tips forward"), Lean(2000.f, 0.f), FVector2f(0.f, 12.f));
	TestEqual(TEXT("a stop sits back"), Lean(-9000.f, 0.f), FVector2f(0.f, -12.f));
	return true;
}

// Client feedback "slides and dives look wrong": the clip's root motion must carry the capsule, so the body never leaves it and
// nothing snaps back when the clip ends. 20 cm covers the hips' own sway in the idle and run clips.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSoccerRootMotionTest, "SoccerGame.Anim.RootMotion",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSoccerRootMotionTest::RunTest(const FString& Parameters)
{
	constexpr float Step = 1.f / 60.f;
	for (const TCHAR* Side : { TEXT("Cat"), TEXT("Duck") })
	{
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
		Floor->SetActorScale3D(FVector(100.f, 100.f, 1.f));
		ASoccerCharacter* Player = World.GetTestWorld()->SpawnActor<ASoccerCharacter>(Class, FTransform(FVector(0.f, 0.f, 92.f)));
		if (!TestNotNull(TEXT("player"), Player))
		{
			continue;
		}
		Player->SpawnDefaultController();
		USkeletalMeshComponent* Body = Player->GetBodyMesh();
		TestTrue(TEXT("CharacterMovement reads the animated body"), Player->GetMesh() == Body);
		const TPair<const TCHAR*, UAnimMontage*> Moves[] = {
			{ TEXT("slide"), Player->SlideTackleMontage }, { TEXT("dive left"), Player->DiveLeftMontage }, { TEXT("dive right"), Player->DiveRightMontage },
			{ TEXT("flying kick"), Player->FlyingKickMontage }, { TEXT("get-up"), Player->GetUpMontage }, { TEXT("celebration run"), Player->CelebrationRunMontage } };
		for (const TPair<const TCHAR*, UAnimMontage*>& Move : Moves)
		{
			Player->SetActorLocationAndRotation(FVector(0.f, 0.f, 92.f), FRotator::ZeroRotator);
			for (int32 i = 0; i < 30; ++i) { World.TickTestWorld(Step); }
			const FVector Start = Player->GetActorLocation();
			const FVector Wanted = Player->GetMontageTravel(Move.Value);
			const float Length = Player->PlaySoccerMontage(Move.Value);
			float Apart = 0.f, Snap = 0.f;
			FVector LastPelvis = FVector::ZeroVector;
			const int32 Frames = FMath::CeilToInt(Length / Step) + 30; // and half a second of idle after it
			for (int32 i = 0; i < Frames; ++i)
			{
				World.TickTestWorld(Step);
				Body->TickAnimation(0.f, false);
				Body->RefreshBoneTransforms();
				const FVector Pelvis = Body->GetBoneLocation(TEXT("pelvis"));
				Apart = FMath::Max(Apart, FVector::Dist2D(Pelvis, Player->GetActorLocation()));
				if (i * Step > Length - 0.05f)
				{
					Snap = FMath::Max(Snap, FVector::Dist2D(Pelvis, LastPelvis));
				}
				LastPelvis = Pelvis;
			}
			const float Travel = FVector::Dist2D(Player->GetActorLocation(), Start);
			AddInfo(FString::Printf(TEXT("RootMotionTest %s %s: pelvis at most %.1f cm from the capsule, travelled %.0f of %.0f cm, biggest step at the end %.1f cm a frame"),
				Side, Move.Key, Apart, Travel, Wanted.Size2D(), Snap));
			TestTrue(*FString::Printf(TEXT("%s %s: pelvis stays within 20 cm of the capsule (%.1f)"), Side, Move.Key, Apart), Length > 0.f && Apart <= 20.f);
			TestTrue(*FString::Printf(TEXT("%s %s: the capsule makes the clip's travel (%.0f of %.0f cm)"), Side, Move.Key, Travel, Wanted.Size2D()), FMath::Abs(Travel - Wanted.Size2D()) < 25.f);
			TestTrue(*FString::Printf(TEXT("%s %s: no snap at the end (%.1f cm in a frame)"), Side, Move.Key, Snap), Snap <= 6.f);
		}

		// The same through the game's own calls: a slide of the set length, and a flying kick that ends at its man instead of in him or past him.
		for (const bool bFlying : { false, true })
		{
			const FString Name = FString::Printf(TEXT("%s %s: "), Side, bFlying ? TEXT("flying kick at a man") : TEXT("slide tackle"));
			Player->SetActorLocationAndRotation(FVector(0.f, 0.f, 92.f), FRotator::ZeroRotator);
			ASoccerCharacter* Victim = bFlying ? World.GetTestWorld()->SpawnActor<ASoccerCharacter>(Class, FTransform(FVector(280.f, 0.f, 92.f))) : nullptr;
			if (Victim) { Victim->Team = Player->Team == ETeam::Cat ? ETeam::Duck : ETeam::Cat; }
			for (const ASoccerCharacter* Who : { Player, Victim }) { if (Who && Who->GetController()) { Who->GetController()->SetActorTickEnabled(false); } } // the clip moves them, not the AI
			Player->GetBodyMesh()->bEnableUpdateRateOptimizations = false; // unseen, he poses every fourth frame, and the first step holds the travel of four
			for (int32 i = 0; i < 30; ++i) { World.TickTestWorld(Step); }
			const FVector Start = Player->GetActorLocation();
			const FVector VictimAt = Victim ? Victim->GetActorLocation() : FVector::ZeroVector;
			TestTrue(Name + TEXT("starts"), Player->Tackle(bFlying));
			float Closest = 10000.f, Fastest = 0.f, HitAt = -1.f;
			for (int32 i = 0; i < 240; ++i)
			{
				const FVector Before = Player->GetActorLocation();
				World.TickTestWorld(Step);
				Fastest = FMath::Max(Fastest, float(FVector::Dist2D(Before, Player->GetActorLocation())) / Step);
				if (Victim && HitAt < 0.f && Victim->IsDowned()) { HitAt = (Player->GetActorLocation() - Start).X; } // after the hit he follows through beside the man on the ground
				if (Victim) { Closest = FMath::Min(Closest, float(FVector::Dist2D(Player->GetActorLocation(), Victim->GetActorLocation()))); }
			}
			const float Travel = (Player->GetActorLocation() - Start).X;
			TestTrue(FString::Printf(TEXT("%snever faster than a body can go (%.0f cm/s)"), *Name, Fastest), Fastest < 1600.f);
			if (bFlying)
			{
				const float Touching = Player->GetCapsuleComponent()->GetScaledCapsuleRadius() + Victim->GetCapsuleComponent()->GetScaledCapsuleRadius();
				TestTrue(FString::Printf(TEXT("%she gets there (%.0f cm apart) and not past him (hits after %.0f cm of %.0f)"), *Name, Closest, HitAt, (VictimAt - Start).X), Closest < Touching + 15.f && Closest > Touching - 5.f && HitAt > 0.f && HitAt < (VictimAt - Start).X);
				Victim->Destroy();
			}
			else { TestTrue(FString::Printf(TEXT("%sgoes %.0f of %.0f cm"), *Name, Travel, Player->SlideDistance), FMath::Abs(Travel - Player->SlideDistance) < 30.f); }
		}

		// The Cat's body starts the leap turned away from its man; the ball he loses still flies the way of the kick.
		Player->SetActorLocationAndRotation(FVector(0.f, 0.f, 92.f), FRotator::ZeroRotator);
		ASoccerCharacter* Victim = World.GetTestWorld()->SpawnActor<ASoccerCharacter>(Class, FTransform(FRotator(0.f, 180.f, 0.f), FVector(280.f, 0.f, 92.f))); // face to face, the ball between them
		Victim->Team = Player->Team == ETeam::Cat ? ETeam::Duck : ETeam::Cat;
		if (Victim->GetController()) { Victim->GetController()->SetActorTickEnabled(false); }
		ASoccerBall* Ball = World.GetTestWorld()->SpawnActor<ASoccerBall>(ASoccerBall::StaticClass(), FTransform(FVector(200.f, 0.f, 30.f)));
		Ball->AttachToDribbler(Victim);
		World.TickTestWorld(Step);
		TestTrue(FString::Printf(TEXT("%s kicks the man on the ball"), Side), Player->Tackle(true) && Ball->Dribbler == Victim);
		for (int32 i = 0; i < 120 && Ball->Dribbler; ++i) { World.TickTestWorld(Step); }
		const FVector Loose = Ball->Mesh->GetPhysicsLinearVelocity();
		TestTrue(FString::Printf(TEXT("%s wins the ball, and it flies the way of the kick (%.0f degrees off, %.0f cm/s)"), Side, Loose.Rotation().Yaw, Loose.Size2D()),
			!Ball->Dribbler && Loose.Size2D() > 100.f && FMath::Abs(Loose.Rotation().Yaw) < 15.f);
	}
	return true;
}

// A kick on the run slows the player down and lets him go again without a jolt.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSoccerKickPaceTest, "SoccerGame.Anim.KickPace",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSoccerKickPaceTest::RunTest(const FString& Parameters)
{
	constexpr float Step = 1.f / 60.f;
	UClass* Class = LoadClass<ASoccerCharacter>(nullptr, TEXT("/Game/Characters/Player/BP_Cat_Player.BP_Cat_Player_C"));
	FTestWorldWrapper World;
	if (!TestNotNull(TEXT("Cat"), Class) || !TestTrue(TEXT("world starts"), World.CreateTestWorld(EWorldType::Game) && World.BeginPlayInTestWorld()))
	{
		World.ForwardErrorMessages(this);
		return false;
	}
	AStaticMeshActor* Floor = World.GetTestWorld()->SpawnActor<AStaticMeshActor>(AStaticMeshActor::StaticClass(), FTransform(FRotator::ZeroRotator, FVector(0.f, 0.f, -50.f)));
	Floor->SetMobility(EComponentMobility::Movable);
	Floor->GetStaticMeshComponent()->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")));
	Floor->SetActorScale3D(FVector(100.f, 100.f, 1.f));
	ASoccerCharacter* Player = World.GetTestWorld()->SpawnActor<ASoccerCharacter>(Class, FTransform(FVector(0.f, 0.f, 92.f)));
	ASoccerBall* Ball = World.GetTestWorld()->SpawnActor<ASoccerBall>(ASoccerBall::StaticClass(), FTransform(FVector(80.f, 0.f, 30.f)));
	if (!TestTrue(TEXT("player and ball"), Player && Ball))
	{
		return false;
	}
	Player->SpawnDefaultController();
	Player->SetSprinting(true);
	auto Tick = [&]()
	{
		Player->AddMovementInput(FVector::ForwardVector, 1.f);
		World.TickTestWorld(Step);
		return float(Player->GetVelocity().Size2D());
	};
	Ball->AttachToDribbler(Player);
	float Speed = 0.f;
	for (int32 i = 0; i < 60; ++i) { Speed = Tick(); }
	const float Before = Speed;
	TestTrue(TEXT("the pass starts"), Player->Pass(FVector::ForwardVector));
	float Slowest = Speed, Brake = 0.f, Push = 0.f;
	for (int32 i = 0; i < 90; ++i)
	{
		const float Last = Speed;
		Speed = Tick();
		Slowest = FMath::Min(Slowest, Speed);
		Brake = FMath::Max(Brake, (Last - Speed) / Step);
		Push = FMath::Max(Push, (Speed - Last) / Step);
	}
	AddInfo(FString::Printf(TEXT("KickPaceTest: %.0f cm/s, slowest %.0f in the swing, %.0f after; hardest slow-down %.0f, hardest speed-up %.0f cm/s2"), Before, Slowest, Speed, Brake, Push));
	TestTrue(TEXT("the player plants for the swing"), Slowest < Before * 0.7f);
	TestTrue(TEXT("and runs on at full speed"), Speed > Before - 5.f);
	TestTrue(*FString::Printf(TEXT("no jolt: %.0f and %.0f cm/s2"), Brake, Push), Brake < 1400.f && Push < 1400.f);
	return true;
}

// Client playblast: the Cat's tail streams out behind the hips in a sprint. It hung straight down in its rest pose.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSoccerTailTest, "SoccerGame.Anim.Tail",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSoccerTailTest::RunTest(const FString& Parameters)
{
	UClass* Class = LoadClass<ASoccerCharacter>(nullptr, TEXT("/Game/Characters/Player/BP_Cat_Player.BP_Cat_Player_C"));
	FTestWorldWrapper World;
	if (!TestNotNull(TEXT("Cat"), Class) || !TestTrue(TEXT("world starts"), World.CreateTestWorld(EWorldType::Game) && World.BeginPlayInTestWorld()))
	{
		World.ForwardErrorMessages(this);
		return false;
	}
	AStaticMeshActor* Floor = World.GetTestWorld()->SpawnActor<AStaticMeshActor>(AStaticMeshActor::StaticClass(), FTransform(FRotator::ZeroRotator, FVector(0.f, 0.f, -50.f)));
	Floor->SetMobility(EComponentMobility::Movable);
	Floor->GetStaticMeshComponent()->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")));
	Floor->SetActorScale3D(FVector(100.f, 100.f, 1.f));
	ASoccerCharacter* Player = World.GetTestWorld()->SpawnActor<ASoccerCharacter>(Class, FTransform(FVector(0.f, 0.f, 92.f)));
	if (!TestNotNull(TEXT("player"), Player))
	{
		return false;
	}
	Player->SpawnDefaultController();
	USkeletalMeshComponent* Tail = nullptr;
	TInlineComponentArray<USkeletalMeshComponent*> Parts(Player);
	for (USkeletalMeshComponent* Part : Parts)
	{
		Tail = Part->DoesSocketExist(TEXT("Taol_Joint13")) ? Part : Tail;
	}
	if (!TestNotNull(TEXT("tail part"), Tail))
	{
		return false;
	}
	Player->GetBodyMesh()->VisibilityBasedAnimTickOption = Tail->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones; // nothing is drawn in a test
	// Root of the tail to its tip, in the player's axes.
	auto Reach = [&](float Drive)
	{
		for (int32 i = 0; i < 60; ++i)
		{
			Player->AddMovementInput(FVector::ForwardVector, Drive);
			World.TickTestWorld(1.f / 60.f);
		}
		return Player->GetActorTransform().InverseTransformVectorNoScale(Tail->GetSocketLocation(TEXT("Taol_Joint13")) - Tail->GetSocketLocation(TEXT("Taol_Joint1")));
	};
	const FVector Standing = Reach(0.f);
	Player->SetSprinting(true);
	const FVector Running = Reach(1.f);
	AddInfo(FString::Printf(TEXT("TailTest: root to tip standing %s, sprinting %s cm, anim %s"), *Standing.ToCompactString(), *Running.ToCompactString(), *GetNameSafe(Tail->GetAnimInstance())));
	TestTrue(*FString::Printf(TEXT("standing, it hangs (%s)"), *Standing.ToCompactString()), Standing.Z < -20.f);
	TestTrue(*FString::Printf(TEXT("sprinting, it streams level behind the hips (%s)"), *Running.ToCompactString()), Running.X < -35.f && FMath::Abs(Running.Z) < 0.4f * -Running.X);
	return true;
}

// SEN-191: on a straight line the feet should carry the capsule, not skate (see SoccerAnimProbe). Turns and stops are SoccerGame.Movement.Footwork.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSoccerLocomotionStrideTest, "SoccerGame.Anim.LocomotionStride",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSoccerLocomotionStrideTest::RunTest(const FString& Parameters)
{
	constexpr float Step = 1.f / 60.f;
	constexpr float Warmup = 1.2f;
	constexpr float Sample = 2.f;
	for (const TCHAR* Side : { TEXT("Cat"), TEXT("Duck") })
	{
		for (const bool bSprint : { false, true })
		{
			const FString Name = FString::Printf(TEXT("%s %s: "), Side, bSprint ? TEXT("sprint") : TEXT("run"));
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
			ASoccerCharacter* Player = World.GetTestWorld()->SpawnActor<ASoccerCharacter>(Class, FTransform(FVector(0.f, 0.f, 92.f)));
			if (!TestNotNull(TEXT("player"), Player)) { continue; }
			Player->SpawnDefaultController();
			if (Player->GetController()) { Player->GetController()->SetActorTickEnabled(false); }
			USkeletalMeshComponent* Body = Player->GetBodyMesh();
			Body->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
			Body->bEnableUpdateRateOptimizations = false;
			Player->SetSprinting(bSprint);
			TMap<FName, FVector> PrevFoot;
			TArray<float> BackSpeeds;
			float Ground = 0.f;
			int32 Frames = 0;
			float FootTravelMin = FLT_MAX, FootTravelMax = -FLT_MAX;
			float Seconds = 0.f;
			while (Seconds < Warmup + Sample)
			{
				Player->AddMovementInput(FVector::ForwardVector, 1.f);
				World.TickTestWorld(Step);
				Seconds += Step;
				if (Seconds < Warmup)
				{
					continue;
				}
				const FTransform ActorT = Player->GetActorTransform();
				const FVector Fwd = Player->GetVelocity().GetSafeNormal2D();
				for (const FName Bone : { FName(TEXT("ball_l")), FName(TEXT("ball_r")) })
				{
					const FVector Local = ActorT.InverseTransformPositionNoScale(Body->GetBoneLocation(Bone));
					if (const FVector* Prev = PrevFoot.Find(Bone))
					{
						BackSpeeds.Add(-FVector::DotProduct(ActorT.GetRotation().RotateVector((Local - *Prev) / Step), Fwd));
					}
					PrevFoot.Add(Bone, Local);
				}
				const FVector Foot = Body->GetSocketTransform(FName(TEXT("ball_l")), RTS_Component).GetLocation();
				FootTravelMin = FMath::Min(FootTravelMin, Foot.X + Foot.Z);
				FootTravelMax = FMath::Max(FootTravelMax, Foot.X + Foot.Z);
				Ground += Player->GetVelocity().Size2D();
				++Frames;
			}
			BackSpeeds.Sort();
			const float AvgGround = Ground / FMath::Max(Frames, 1);
			const float Stance = BackSpeeds.Num() ? BackSpeeds[FMath::Min(BackSpeeds.Num() - 1, int32(BackSpeeds.Num() * 0.9f))] : 0.f;
			const float Ratio = Stance / FMath::Max(AvgGround, 1.f);
			const float Travel = FootTravelMax - FootTravelMin;
			AddInfo(FString::Printf(TEXT("%sground %.0f cm/s, foot %.0f cm/s, ratio %.2f, travel %.1f cm"), *Name, AvgGround, Stance, Ratio, Travel));
			TestTrue(Name + TEXT("the clip is not frozen"), Travel > 1.f);
			TestTrue(FString::Printf(TEXT("%sfoot matches ground (ratio %.2f)"), *Name, Ratio), Ratio >= 0.85f && Ratio <= 1.15f);
			TestTrue(FString::Printf(TEXT("%sat a steady pace (%.0f cm/s)"), *Name, AvgGround), AvgGround > (bSprint ? 420.f : 140.f));
		}
	}
	return true;
}

#endif
