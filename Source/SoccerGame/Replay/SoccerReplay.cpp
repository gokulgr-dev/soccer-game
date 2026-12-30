#include "Replay/SoccerReplay.h"
#include "AI/SoccerFormation.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "Camera/SoccerGoalShots.h"
#include "Components/DecalComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/GameplayStatics.h"
#include "Rules/SoccerSetPieceComponent.h"
#include "SoccerAnimInstance.h"
#include "SoccerBall.h"
#include "SoccerCharacter.h"
#include "SoccerGameMode.h"
#include "SoccerGameState.h"
#include "SoccerPlayerController.h"

static TAutoConsoleVariable<int32> CVarMomentReplays(TEXT("Soccer.MomentReplays"), 1,
	TEXT("Replays of dribbles, tackles, blocks and saves: 0 = off, 1 = now and then, 2 = every one (for a film)."));

namespace SoccerReplay
{
	constexpr float KeepSeconds = 5.5f, FrameSeconds = 1.f / 30.f, AfterGoal = 0.65f;
	constexpr float AfterMoment = 0.75f, CalmWithin = 1.6f; // s: shown this long after it happened at the earliest, and that much later at most
	constexpr float StoppedTime = 0.0001f; // the slowest the engine's clock goes
	constexpr float CloseUp = 430.f; // cm from his face
	constexpr float NearBall = 2000.f; // cm: further away nobody is in the picture

	FPass GetPass(int32 Pass, float Shot, float Goal, float First, float Last)
	{
		FPass Out;
		if (Pass == 0)
		{
			Out.From = FMath::Max(Shot - 1.3f, First);
			Out.To = FMath::Clamp(Goal + 0.3f, Out.From + 0.1f, FMath::Max(Last, Out.From + 0.1f));
			Out.Rate = FMath::Max(0.8f, (Out.To - Out.From) / 3.f);
		}
		else
		{
			Out.From = FMath::Max(Shot - 0.15f, First);
			Out.To = FMath::Clamp(Goal + 0.6f, Out.From + 0.1f, FMath::Max(Last, Out.From + 0.1f));
			Out.Rate = FMath::Max(0.4f, (Out.To - Out.From) / 2.8f);
		}
		return Out;
	}

	float FindShot(TConstArrayView<float> Times, TConstArrayView<bool> Carried, float Goal)
	{
		for (int32 i = FMath::Min(Times.Num(), Carried.Num()) - 1; i >= 0; --i)
		{
			if (Times[i] <= Goal && Carried[i])
			{
				return FMath::Max(Times[i], Goal - 2.f); // longer than that was a ball rolling in, not a shot
			}
		}
		return Goal - 1.2f;
	}

	int32 FindFrame(TConstArrayView<float> Times, float At, float& OutBlend)
	{
		OutBlend = 0.f;
		const int32 Next = Algo::UpperBound(Times, At);
		if (Next <= 0 || Next >= Times.Num())
		{
			return FMath::Clamp(Next - 1, 0, Times.Num() - 1);
		}
		OutBlend = (At - Times[Next - 1]) / FMath::Max(Times[Next] - Times[Next - 1], UE_KINDA_SMALL_NUMBER);
		return Next - 1;
	}

	FVector PlaceCamera(int32 Pass, const FVector& ShotFrom, const FVector& InNet, float Side)
	{
		const float End = InNet.X >= 0.f ? 1.f : -1.f;
		if (Pass == 0)
		{
			// Level with the pitch, outside the line of the shot, between the man and the goal: he runs on to it and shoots across the picture.
			const float Y = Side > 0.f ? FMath::Max(ShotFrom.Y, InNet.Y) : FMath::Min(ShotFrom.Y, InNet.Y);
			return FVector(FMath::Lerp(ShotFrom.X, InNet.X, 0.4f), FMath::Clamp(Y + Side * 900.f, -SoccerPitch::HalfWidth - 200.f, SoccerPitch::HalfWidth + 200.f), 150.f);
		}
		// Beside the post, in front of the net, on the side it does not go in: the shot comes at the viewer, past the keeper, and in.
		return FVector(End * (SoccerPitch::HalfLength - 190.f), (InNet.Y > 0.f ? -1.f : 1.f) * (SoccerPitch::GoalHalfWidth + 170.f), 105.f);
	}

	FPass GetMomentPass(EReplayMoment Kind, int32 Pass, float Moment, float First, float Last)
	{
		// The close-up of a save ends before he lies on the ground, and that of a slide before he gets up: there the Cat's jacket opens.
		const bool bSave = Kind == EReplayMoment::Save, bSlide = Kind == EReplayMoment::Tackle;
		const float Before = Pass == 0 ? 0.85f : (bSave ? 0.2f : 0.1f), After = Pass == 0 ? 0.5f : (bSave ? 0.25f : (bSlide ? 0.42f : 0.7f));
		FPass Out;
		Out.From = FMath::Max(Moment - Before, First);
		Out.To = FMath::Clamp(Moment + After, Out.From + 0.1f, FMath::Max(Last, Out.From + 0.1f));
		Out.Rate = Pass == 0 ? 0.5f : (bSave ? 0.25f : (bSlide ? 0.3f : 0.35f));
		return Out;
	}

	FShot FrameAction(EReplayMoment Kind, const FVector& Hero, const FVector& Way, const FVector& Other, const FVector& Ball, float Side)
	{
		const FVector Right = FVector(-Way.Y, Way.X, 0.f) * Side;
		const float Grass = Hero.Z - 92.f; // the middle of a standing man
		FShot Out;
		if (Kind == EReplayMoment::Dribble)
		{
			Out.Lens = Hero - Way * 230.f + Right * 150.f;
			Out.Lens.Z = Grass + 30.f;
			Out.Aim = Hero + Way * 140.f;
			Out.Aim.Z = Grass + 105.f;
			Out.Fov = 70.f;
			return Out;
		}
		if (Kind == EReplayMoment::Block)
		{
			Out.Lens = Hero + Way * 150.f + Right * 380.f; // across the line of the shot: it is seen coming, and going
			Out.Lens.Z = Grass + 45.f;
			Out.Aim = Hero + Way * 95.f;
			Out.Aim.Z = Grass + 95.f;
			Out.Fov = 62.f;
			return Out;
		}
		const bool bSave = Kind == EReplayMoment::Save, bTackle = Kind == EReplayMoment::Tackle;
		Out.Lens = Ball + Way * (bSave ? 330.f : (bTackle ? 290.f : 250.f)) + Right * (bSave ? 260.f : (bTackle ? 120.f : 190.f)); // a tackler slides at the lens
		Out.Lens.Z = Grass + (bTackle ? 38.f : 50.f);
		Out.Aim = FMath::Lerp(Hero, Ball, 0.45f);
		Out.Aim.Z = Grass + (bTackle ? 62.f : 88.f);
		Out.Fov = bSave ? 58.f : 52.f;
		return Out;
	}

	FVector PickCloseUp(TConstArrayView<FLook> Looks, const FVector& ToSun)
	{
		FVector Best = FVector::ForwardVector;
		float Least = TNumericLimits<float>::Max();
		for (int32 Step = 0; Step < 24; ++Step)
		{
			const FVector Out = FVector::ForwardVector.RotateAngleAxis(Step * 15.f, FVector::UpVector);
			float Cost = FVector::DotProduct(Out, ToSun.GetSafeNormal2D()) > 0.15f ? 0.f : 0.5f;
			for (const FLook& Look : Looks)
			{
				const FVector Lens = Look.At + Out * CloseUp + FVector(0.f, 0.f, 30.f);
				if (!SoccerGoalShots::IsInsideGround(Lens) || SoccerGoalShots::CrossesGoal(Lens, Look.At)) { Cost += 100.f; }
				const float Off = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(float(FVector::DotProduct(Out, Look.Facing.GetSafeNormal2D())), -1.f, 1.f)));
				Cost += FMath::Max(Off - 40.f, 0.f) / 25.f; // three quarters is a face, a profile is half of one, and then comes his back
				for (const FVector& Other : Look.Others)
				{
					if (FVector::Dist2D(Lens, Other) < 140.f) { Cost += 20.f; } // the lens would be inside him, or he fills the picture
					const float Near = FVector::DotProduct(Other - Look.At, Out);
					if (Near <= 0.f || Near > CloseUp) { continue; }
					const float Aside = FVector::Dist2D(Other, Look.At + Out * Near) * CloseUp / FMath::Max(CloseUp - Near, 40.f); // as wide as it looks beside him
					Cost += 4.f * FMath::Max(1.f - Aside / 130.f, 0.f);
				}
			}
			if (Cost < Least)
			{
				Least = Cost;
				Best = Out;
			}
		}
		return Best;
	}

	bool IsBeaten(float AheadBefore, float AheadNow, float Aside)
	{
		return AheadBefore > 0.f && AheadBefore < 120.f && AheadNow <= 0.f && FMath::Abs(Aside) < 150.f; // from further in front he did not get there in one frame: the runner has turned
	}

	float GetCooldown(EReplayMoment Next, EReplayMoment Last, float Cooldown)
	{
		// A blocked shot or a save is rarer than a tackle, and must not be missed because of one.
		return Next == Last ? 2.f * Cooldown : (Next == EReplayMoment::Block || Next == EReplayMoment::Save ? 0.4f * Cooldown : Cooldown);
	}
}

USoccerReplayComponent::USoccerReplayComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.TickGroup = TG_PrePhysics; // before the bodies pose themselves
}

void USoccerReplayComponent::BeginPlay()
{
	Super::BeginPlay();
	// After every tick group: actors and bones of the same frame.
	RecordHandle = FWorldDelegates::OnWorldPostActorTick.AddUObject(this, &USoccerReplayComponent::Record);
}

void USoccerReplayComponent::EndPlay(const EEndPlayReason::Type Reason)
{
	FWorldDelegates::OnWorldPostActorTick.Remove(RecordHandle);
	Super::EndPlay(Reason);
}

ASoccerGameMode* USoccerReplayComponent::GetMode() const { return Cast<ASoccerGameMode>(GetOwner()); }

ASoccerBall* USoccerReplayComponent::GetBall() const
{
	const TActorIterator<ASoccerBall> It(GetWorld());
	return It ? *It : nullptr;
}

void USoccerReplayComponent::Reset()
{
	Spare.Append(MoveTemp(Frames));
	Frames.Reset();
	GoalTime = -1.f;
}

void USoccerReplayComponent::MarkGoal()
{
	GoalTime = GetWorld()->GetTimeSeconds();
	MomentTime = -1.f; // the goal is the bigger one
}

void USoccerReplayComponent::MarkMoment(EReplayMoment What, ASoccerCharacter* Hero, ASoccerCharacter* Other)
{
	const float Now = GetWorld()->GetTimeSeconds();
	const ASoccerGameState* GS = GetWorld()->GetGameState<ASoccerGameState>();
	const int32 Wanted = CVarMomentReplays.GetValueOnGameThread();
	if (!bEnabled || !Wanted || !Hero || !Other || IsPlaying() || GoalTime >= 0.f || !GS || GS->MatchPhase != EMatchPhase::Playing
		|| (Wanted < 2 && Now - LastShown < SoccerReplay::GetCooldown(What, LastKind, MomentCooldown)))
	{
		return;
	}
	Kind = What; // the latest one counts: a dribble that ends in a tackle is a tackle
	Shooter = Hero;
	Victim = Other;
	MomentTime = Now;
}

void USoccerReplayComponent::WatchDribble()
{
	const ASoccerBall* Ball = GetBall();
	ASoccerCharacter* Man = Ball && !Ball->IsHeld() ? Ball->Dribbler.Get() : nullptr;
	const FVector Run = Man ? Man->GetVelocity() * FVector(1.f, 1.f, 0.f) : FVector::ZeroVector;
	if (Runner != Man || Run.Size() < 300.f)
	{
		Runner = Man;
		AheadOf.Reset();
		if (Run.Size() < 300.f) { return; }
	}
	const FVector Along = Run.GetSafeNormal();
	for (TActorIterator<ASoccerCharacter> It(GetWorld()); It; ++It)
	{
		if (It->bIsReferee || It->Team == Man->Team || It->IsDowned() || It->FormationRole == EFormationRole::Keeper)
		{
			continue;
		}
		const FVector To = It->GetActorLocation() - Man->GetActorLocation();
		const float Ahead = FVector::DotProduct(To, Along), Gaining = FVector::DotProduct(Run - It->GetVelocity(), Along);
		const float* Was = AheadOf.Find(*It);
		if (Was && Gaining > 150.f && SoccerReplay::IsBeaten(*Was, Ahead, FVector::CrossProduct(Along, To).Z))
		{
			MarkMoment(EReplayMoment::Dribble, Man, *It);
		}
		AheadOf.Add(*It, Ahead);
	}
}

bool USoccerReplayComponent::IsCalm(const ASoccerPlayerController& PC) const
{
	const ASoccerGameMode* Mode = GetMode();
	if (PC.IsGoalViewOn() || PC.IsCardViewOn() || PC.IsShootHeld() || Mode->SetPiece->IsDriving() || Mode->IsCelebrating())
	{
		return false;
	}
	for (TActorIterator<ASoccerCharacter> It(GetWorld()); It; ++It)
	{
		if (It->IsKickPending() || It->IsTackling()) { return false; }
	}
	const ASoccerBall* Ball = GetBall();
	return Ball->Dribbler || Ball->Mesh->GetPhysicsLinearVelocity().Size() < 1200.f; // not across a shot
}

void USoccerReplayComponent::TickMoment()
{
	const ASoccerGameState* GS = GetWorld()->GetGameState<ASoccerGameState>();
	if (!GetBall() || !GS || GS->MatchPhase != EMatchPhase::Playing)
	{
		MomentTime = -1.f;
		Runner = nullptr;
		return;
	}
	WatchDribble();
	const float Age = GetWorld()->GetTimeSeconds() - MomentTime;
	if (MomentTime < 0.f || Age < SoccerReplay::AfterMoment)
	{
		return;
	}
	const ASoccerPlayerController* PC = Cast<ASoccerPlayerController>(GetWorld()->GetFirstPlayerController());
	const ASoccerCharacter* Holder = GetBall()->Dribbler;
	const bool bCounts = Shooter.IsValid() && Victim.IsValid() && PC && Frames.Num() > 20 && MomentTime - Frames[0].Time > 0.4f
		&& (Kind != EReplayMoment::Dribble || Holder == Shooter) && (Kind != EReplayMoment::Tackle || !Holder || Holder->Team == Shooter->Team);
	if (!bCounts || Age > SoccerReplay::CalmWithin || GS->MatchTime <= 1.f) // nor in the last second: the half could end in the frame it stops in
	{
		MomentTime = -1.f;
		return;
	}
	if (IsCalm(*PC))
	{
		LastShown = GetWorld()->GetTimeSeconds();
		LastKind = Kind;
		Freeze();
		Stage = EStage::Covering;
		Wipe = 0.f;
	}
}

void USoccerReplayComponent::Freeze()
{
	bFrozen = true;
	KeptMen.Reset();
	Sleeping.Reset();
	SleepingParts.Reset();
	// The clock all but stops, so timers, clips and the match time wait too. What works by the frame and not by the clock is switched off.
	UGameplayStatics::SetGlobalTimeDilation(this, SoccerReplay::StoppedTime);
	auto Sleep = [this](AActor* Actor)
	{
		if (Actor && Actor->IsActorTickEnabled())
		{
			Actor->SetActorTickEnabled(false);
			Sleeping.Add(Actor);
		}
	};
	for (TActorIterator<ASoccerCharacter> It(GetWorld()); It; ++It)
	{
		KeptMen.Add({ *It, It->GetActorTransform(), It->GetVelocity() });
		Sleep(*It);
		if (!It->IsPlayerControlled()) { Sleep(It->GetController()); }
		if (UCharacterMovementComponent* Move = It->GetCharacterMovement(); Move->IsComponentTickEnabled())
		{
			Move->SetComponentTickEnabled(false);
			SleepingParts.Add(Move);
		}
	}
	ASoccerBall* Ball = GetBall();
	Sleep(Ball);
	KeptBall = Ball->GetActorTransform();
	KeptBallSpeed = Ball->Mesh->GetPhysicsLinearVelocity();
	KeptBallSpin = Ball->Mesh->GetPhysicsAngularVelocityInDegrees();
	bKeptBallSimulates = Ball->Mesh->IsSimulatingPhysics();
	Ball->Mesh->SetSimulatePhysics(false);
	KeptView = GetWorld()->GetFirstPlayerController()->GetViewTarget();
}

void USoccerReplayComponent::PutBack()
{
	for (const FKept& One : KeptMen)
	{
		ASoccerCharacter* Who = One.Who.Get();
		if (!Who) { continue; }
		Who->SetActorTransform(One.At, false, nullptr, ETeleportType::TeleportPhysics);
		Who->GetCharacterMovement()->Velocity = One.Velocity;
		if (USoccerAnimInstance* Anim = Cast<USoccerAnimInstance>(Who->GetBodyMesh()->GetAnimInstance())) { Anim->ReplayPose.Reset(); }
		Who->GetBodyMesh()->RemoveTickPrerequisiteComponent(this);
		Who->SelectionRing->SetVisibility(!Who->bIsReferee && Who->IsPlayerControlled());
		Who->ApplyPerformanceTier(Who->IsPlayerControlled());
	}
	if (ASoccerBall* Ball = GetBall()) { Ball->SetActorTransform(KeptBall, false, nullptr, ETeleportType::TeleportPhysics); }
	if (APlayerController* PC = GetWorld()->GetFirstPlayerController(); PC && KeptView.IsValid())
	{
		PC->SetViewTarget(KeptView.Get());
		if (PC->PlayerCameraManager) { PC->PlayerCameraManager->SetGameCameraCutThisFrame(); }
	}
}

void USoccerReplayComponent::Thaw()
{
	if (ASoccerBall* Ball = GetBall(); Ball && bKeptBallSimulates)
	{
		Ball->Mesh->SetSimulatePhysics(true);
		Ball->Mesh->SetPhysicsLinearVelocity(KeptBallSpeed);
		Ball->Mesh->SetPhysicsAngularVelocityInDegrees(KeptBallSpin);
	}
	for (const TWeakObjectPtr<AActor>& Actor : Sleeping) { if (Actor.IsValid()) { Actor->SetActorTickEnabled(true); } }
	for (const TWeakObjectPtr<UActorComponent>& Part : SleepingParts) { if (Part.IsValid()) { Part->SetComponentTickEnabled(true); } }
	UGameplayStatics::SetGlobalTimeDilation(this, 1.f);
	MomentTime = -1.f;
	bFrozen = false;
}

void USoccerReplayComponent::Record(UWorld* World, ELevelTick TickType, float DeltaTime)
{
	if (World != GetWorld() || TickType == LEVELTICK_ViewportsOnly || !bEnabled || IsPlaying())
	{
		return;
	}
	const ASoccerGameState* GS = World->GetGameState<ASoccerGameState>();
	const ASoccerBall* Ball = GetBall();
	const float Now = World->GetTimeSeconds();
	const bool bWanted = GS && Ball && (GoalTime >= 0.f ? Now - GoalTime < SoccerReplay::AfterGoal : GS->MatchPhase == EMatchPhase::Playing);
	// Half a frame early rather than a whole one late: the match runs near 30 fps itself.
	if (!bWanted || (Frames.Num() && Now - Frames.Last().Time < SoccerReplay::FrameSeconds * 0.6f))
	{
		return;
	}
	FFrame Frame;
	while (Frames.Num() && Now - Frames[0].Time > SoccerReplay::KeepSeconds)
	{
		Spare.Add(MoveTemp(Frames[0]));
		Frames.RemoveAt(0, 1, EAllowShrinking::No);
	}
	if (Spare.Num())
	{
		Frame = Spare.Pop(EAllowShrinking::No);
	}
	Frame.Time = Now;
	Frame.bCarried = Ball->Dribbler != nullptr;
	Frame.Ball = FVector3f(Ball->GetActorLocation());
	Frame.BallTurn = FQuat4f(Ball->GetActorQuat());
	int32 Count = 0;
	for (TActorIterator<ASoccerCharacter> It(World); It; ++It)
	{
		USkeletalMeshComponent* Body = It->GetBodyMesh();
		if (!Body || It->IsHidden())
		{
			continue;
		}
		if (Frame.Bodies.Num() <= Count) { Frame.Bodies.AddDefaulted(); }
		FBody& Kept = Frame.Bodies[Count++];
		Kept.Who = *It;
		Kept.At = FVector3f(It->GetActorLocation());
		Kept.Facing = FQuat4f(It->GetActorQuat());
		const TArrayView<const FTransform> Bones = Body->GetBoneSpaceTransformsView();
		Kept.Bones.SetNumUninitialized(Bones.Num(), EAllowShrinking::No);
		for (int32 i = 0; i < Bones.Num(); ++i) { Kept.Bones[i] = FTransform3f(Bones[i]); }
		// Behind the camera a body stands still in its last pose; the replay may look at it from the other side.
		if (It->FormationRole != EFormationRole::Keeper || It->bIsReferee)
		{
			const bool bNear = It->IsTackling() || FVector::DistSquared2D(It->GetActorLocation(), Ball->GetActorLocation()) < FMath::Square(SoccerReplay::NearBall); // a tackler's leg decides, wherever he is
			Body->VisibilityBasedAnimTickOption = bNear ? EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones : EVisibilityBasedAnimTickOption::AlwaysTickPose;
		}
	}
	Frame.Bodies.SetNum(Count, EAllowShrinking::No);
	Frames.Add(MoveTemp(Frame));
}

bool USoccerReplayComponent::Start(ASoccerCharacter* Scorer)
{
	const ASoccerPlayerController* PC = Cast<ASoccerPlayerController>(GetWorld()->GetFirstPlayerController());
	if (!bEnabled || IsPlaying() || GoalTime < 0.f || !PC || !PC->IsGoalViewOn() || !GetBall()
		|| Frames.Num() < 20 || GoalTime - Frames[0].Time < 0.5f || Frames.Last().Time < GoalTime)
	{
		return false;
	}
	Kind = EReplayMoment::Goal;
	Shooter = Scorer;
	Stage = EStage::Covering;
	Wipe = 0.f;
	return true;
}

void USoccerReplayComponent::Finish()
{
	if (Stage == EStage::Covering || Stage == EStage::Showing)
	{
		Wipe = Stage == EStage::Covering ? Wipe : (Wipe > 1.f ? 1.f : 0.f); // still clearing the first one: close it again
		Stage = EStage::Leaving;
	}
}

void USoccerReplayComponent::SpawnCamera()
{
	if (!Camera)
	{
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		Camera = GetWorld()->SpawnActor<ACameraActor>(Params);
		Camera->GetCameraComponent()->bConstrainAspectRatio = false;
	}
	GetWorld()->GetFirstPlayerController()->SetViewTarget(Camera);
	Pass = 0;
	PassTime = 0.f;
	Stage = EStage::Showing;
}

void USoccerReplayComponent::TakeOverMoment()
{
	TArray<float> Times;
	for (const FFrame& Frame : Frames) { Times.Add(Frame.Time); }
	auto FrameAt = [&](float Time) -> const FFrame& { float Blend; return Frames[SoccerReplay::FindFrame(Times, Time, Blend)]; };
	auto Find = [](const FFrame& Frame, const TWeakObjectPtr<ASoccerCharacter>& Who) { return Frame.Bodies.FindByPredicate([&Who](const FBody& Body) { return Body.Who == Who; }); };
	const FFrame &Then = FrameAt(MomentTime), &Early = FrameAt(MomentTime - 0.2f);
	const FBody *Man = Find(Then, Shooter), *Earlier = Find(Early, Shooter), *Other = Find(Then, Victim);
	const FVector Now = Shooter.IsValid() ? Shooter->GetActorLocation() : FVector(Then.Ball);
	HeroThen = Man ? FVector(Man->At) : Now;
	OtherThen = Other ? FVector(Other->At) : HeroThen + FVector(100.f, 0.f, 0.f);
	ShotFrom = FVector(Then.Ball);
	// Where he was going. A man who blocks or saves faces what comes at him.
	Way = Kind == EReplayMoment::Save ? FVector(Early.Ball - Then.Ball) : (Kind == EReplayMoment::Block ? OtherThen - HeroThen : HeroThen - (Earlier ? FVector(Earlier->At) : HeroThen));
	Way.Z = 0.f;
	if (Way.Size() < 20.f) { Way = (OtherThen - HeroThen) * FVector(1.f, 1.f, 0.f); }
	Way = Way.GetSafeNormal(UE_SMALL_NUMBER, FVector::ForwardVector);

	for (const FKept& One : KeptMen)
	{
		ASoccerCharacter* Who = One.Who.Get();
		if (!Who) { continue; }
		if (Who == Shooter || Who == Victim) { Who->ApplyPerformanceTier(true); } // the camera is close to them
		Who->GetBodyMesh()->bEnableUpdateRateOptimizations = false;
		Who->GetBodyMesh()->AddTickPrerequisiteComponent(this);
		Who->SelectionRing->SetVisibility(false);
	}

	// The sunny side, unless somebody is in the way, or the camera would stand in the seats or behind a goal.
	const FVector Sun = SoccerGoalShots::FindSun(GetWorld());
	TArray<FVector> Others;
	for (const FBody& Body : Then.Bodies) { if (Body.Who != Shooter && Body.Who != Victim) { Others.Add(FVector(Body.At)); } }
	TArray<SoccerReplay::FLook> Looks; // all the way through the close-up
	for (const float Time : { 0.f, 0.2f, 0.4f, 0.65f })
	{
		const FFrame& Frame = FrameAt(MomentTime + Time);
		if (const FBody* Me = Find(Frame, Shooter))
		{
			SoccerReplay::FLook& Look = Looks.Add_GetRef({ FVector(Me->At), FVector(FQuat(Me->Facing).GetForwardVector()), {} });
			for (const FBody& Body : Frame.Bodies) { if (Body.Who != Shooter) { Look.Others.Add(FVector(Body.At)); } }
		}
	}
	// A duel needs two: just before it the opponent must not stand behind the man.
	const FBody* OtherEarly = Find(Early, Victim);
	auto HidesOther = [&](float Try)
	{
		if (!Earlier || !OtherEarly) { return false; }
		const FVector ManAt = FVector(Earlier->At), Foe = FVector(OtherEarly->At);
		const FVector Lens = SoccerReplay::FrameAction(Kind, Kind == EReplayMoment::Dribble ? ManAt : HeroThen, Way, Foe, ShotFrom, Try).Lens;
		return SoccerGoalShots::IsBlockedByPlayer(Lens, Foe, TArray<FVector> { ManAt });
	};
	auto Score = [&](float Try)
	{
		const FVector Lens = SoccerReplay::FrameAction(Kind, HeroThen, Way, OtherThen, ShotFrom, Try).Lens;
		return (SoccerGoalShots::IsInsideGround(Lens) && !SoccerGoalShots::CrossesGoal(Lens, HeroThen) ? 4 : 0) + (FVector::Dist2D(Lens, OtherThen) > 130.f ? 2 : 0)
			+ (SoccerGoalShots::IsBlockedByPlayer(Lens, HeroThen, Others) ? 0 : 2) + (HidesOther(Try) ? 0 : 3) + (FVector::DotProduct(Lens - HeroThen, Sun) > 0.f ? 1 : 0);
	};
	Side = Score(1.f) >= Score(-1.f) ? 1.f : -1.f;
	CloseFrom = SoccerReplay::PickCloseUp(Looks, Sun);
	SpawnCamera();
	UE_LOG(LogTemp, Display, TEXT("Replay: %s by %s against %s, %.2f s ago, at (%.0f, %.0f)"), *GetTitle(), *GetNameSafe(Shooter.Get()), *GetNameSafe(Victim.Get()), GetWorld()->GetTimeSeconds() - MomentTime, HeroThen.X, HeroThen.Y);
}

FString USoccerReplayComponent::GetTitle() const
{
	switch (Kind)
	{
	case EReplayMoment::Dribble: return TEXT("SKILL");
	case EReplayMoment::Tackle:  return TEXT("TACKLE");
	case EReplayMoment::Block:   return TEXT("BLOCK");
	case EReplayMoment::Save:    return TEXT("SAVE");
	default:                     return TEXT("GOAL");
	}
}

void USoccerReplayComponent::TakeOver()
{
	TArray<float> Times;
	TArray<bool> Carried;
	SIZE_T Bytes = 0;
	for (const FFrame& Frame : Frames)
	{
		Times.Add(Frame.Time);
		Carried.Add(Frame.bCarried);
		for (const FBody& Body : Frame.Bodies) { Bytes += Body.Bones.GetAllocatedSize(); }
	}
	ShotTime = SoccerReplay::FindShot(Times, Carried, GoalTime);
	float Blend;
	const FFrame& Shot = Frames[SoccerReplay::FindFrame(Times, ShotTime, Blend)];
	ShotFrom = FVector(Shot.Ball);
	InNet = FVector(Frames[SoccerReplay::FindFrame(Times, GoalTime, Blend)].Ball);

	Before.Reset();
	if (Shooter.IsValid()) { Shooter->ApplyPerformanceTier(true); } // the camera is close to him
	for (TActorIterator<ASoccerCharacter> It(GetWorld()); It; ++It)
	{
		Before.Add(*It, It->GetActorTransform());
		if (UAnimInstance* Anim = It->GetBodyMesh()->GetAnimInstance()) { Anim->Montage_Stop(0.f); }
		It->GetCharacterMovement()->StopMovementImmediately();
		It->GetCharacterMovement()->SetMovementMode(MOVE_None);
		It->GetBodyMesh()->bEnableUpdateRateOptimizations = false;
		It->GetBodyMesh()->AddTickPrerequisiteComponent(this);
		It->SelectionRing->SetVisibility(false);
		if (It->bIsReferee) { It->SetActorTickEnabled(false); }
	}
	ASoccerBall* Ball = GetBall();
	Ball->Release();
	Ball->SetActorTickEnabled(false);
	Ball->Mesh->SetSimulatePhysics(false);

	// The sunny touchline, unless somebody stood in that picture as he shot.
	Side = SoccerGoalShots::FindSun(GetWorld()).Y >= 0.f ? 1.f : -1.f;
	TArray<FVector> Others;
	for (const FBody& Body : Shot.Bodies) { if (Body.Who != Shooter) { Others.Add(FVector(Body.At)); } }
	const FVector Man(ShotFrom.X, ShotFrom.Y, 92.f);
	if (SoccerGoalShots::IsBlockedByPlayer(SoccerReplay::PlaceCamera(0, ShotFrom, InNet, Side), Man, Others)
		&& !SoccerGoalShots::IsBlockedByPlayer(SoccerReplay::PlaceCamera(0, ShotFrom, InNet, -Side), Man, Others))
	{
		Side = -Side;
	}
	SpawnCamera();
	UE_LOG(LogTemp, Display, TEXT("Replay: %d frames (%.1f MB), shot %.2f s before the goal from (%.0f, %.0f)"), Frames.Num(), Bytes / 1048576.f, GoalTime - ShotTime, ShotFrom.X, ShotFrom.Y);
}

void USoccerReplayComponent::Show(float At, float DeltaTime, bool bCut)
{
	ShownTime = At;
	TArray<float> Times;
	Times.Reserve(Frames.Num());
	for (const FFrame& Frame : Frames) { Times.Add(Frame.Time); }
	float Blend;
	const int32 Index = SoccerReplay::FindFrame(Times, At, Blend);
	const FFrame& A = Frames[Index];
	const FFrame& B = Frames[FMath::Min(Index + 1, Frames.Num() - 1)];
	for (const FBody& From : A.Bodies)
	{
		ASoccerCharacter* Who = From.Who.Get();
		const FBody* To = B.Bodies.FindByPredicate([&From](const FBody& Body) { return Body.Who == From.Who; });
		if (!Who || !To)
		{
			continue;
		}
		const float Mix = FVector3f::DistSquared(From.At, To->At) > FMath::Square(200.f) ? 0.f : Blend; // put somewhere else in between
		Who->SetActorLocationAndRotation(FVector(FMath::Lerp(From.At, To->At, Mix)), FQuat(FQuat4f::Slerp(From.Facing, To->Facing, Mix)), false, nullptr, ETeleportType::TeleportPhysics);
		// His speed then, for the Cat's tail; nothing moves on it (MOVE_None).
		Who->GetCharacterMovement()->Velocity = Mix > 0.f || B.Time - A.Time > UE_KINDA_SMALL_NUMBER ? FVector(To->At - From.At).GetClampedToMaxSize(900.f * (B.Time - A.Time)) / FMath::Max(B.Time - A.Time, 0.01f) : FVector::ZeroVector;
		if (USoccerAnimInstance* Anim = Cast<USoccerAnimInstance>(Who->GetBodyMesh()->GetAnimInstance()); Anim && From.Bones.Num() == To->Bones.Num())
		{
			Anim->ReplayPose.SetNumUninitialized(From.Bones.Num(), EAllowShrinking::No);
			for (int32 i = 0; i < From.Bones.Num(); ++i)
			{
				FTransform3f Bone;
				Bone.Blend(From.Bones[i], To->Bones[i], Mix);
				Anim->ReplayPose[i] = FTransform(Bone);
			}
		}
	}
	const FVector BallAt(FMath::Lerp(A.Ball, B.Ball, FVector3f::DistSquared(A.Ball, B.Ball) > FMath::Square(400.f) ? 0.f : Blend));
	if (ASoccerBall* Ball = GetBall())
	{
		Ball->SetActorLocationAndRotation(BallAt, FQuat(FQuat4f::Slerp(A.BallTurn, B.BallTurn, Blend)), false, nullptr, ETeleportType::TeleportPhysics);
	}

	const FBody* Man = A.Bodies.FindByPredicate([this](const FBody& Body) { return Body.Who == Shooter; });
	if (Kind == EReplayMoment::Goal) { GoalCamera(At, BallAt, Man, DeltaTime, bCut); }
	else { MomentCamera(At, BallAt, DeltaTime, bCut); }
	Camera->GetCameraComponent()->PostProcessBlendWeight = 1.f;
	if (bCut)
	{
		if (APlayerController* PC = GetWorld()->GetFirstPlayerController(); PC && PC->PlayerCameraManager) { PC->PlayerCameraManager->SetGameCameraCutThisFrame(); }
	}
}

FVector USoccerReplayComponent::HeadOf(const ASoccerCharacter& Who) const
{
	// From the pose he is about to be given: the bones themselves are one picture behind, which on a cut is another moment.
	const USkeletalMeshComponent* Body = Who.GetBodyMesh();
	const USoccerAnimInstance* Anim = Cast<USoccerAnimInstance>(Body->GetAnimInstance());
	const FReferenceSkeleton* Bones = Body->GetSkeletalMeshAsset() ? &Body->GetSkeletalMeshAsset()->GetRefSkeleton() : nullptr;
	const int32 Head = Bones ? Bones->FindBoneIndex(TEXT("head")) : INDEX_NONE;
	if (!Anim || !Anim->ReplayPose.IsValidIndex(Head))
	{
		return Who.GetActorLocation() + FVector(0.f, 0.f, 65.f);
	}
	FTransform At = Anim->ReplayPose[Head];
	for (int32 Bone = Bones->GetParentIndex(Head); Bone != INDEX_NONE; Bone = Bones->GetParentIndex(Bone)) { At *= Anim->ReplayPose[Bone]; }
	return (At * Body->GetComponentTransform()).GetLocation();
}

void USoccerReplayComponent::MomentCamera(float At, const FVector& BallAt, float DeltaTime, bool bCut)
{
	const FVector Hero = Shooter.IsValid() ? Shooter->GetActorLocation() : HeroThen;
	HeroAt = bCut ? Hero : FMath::VInterpTo(HeroAt, Hero, DeltaTime, 10.f);
	FVector Lens, Want;
	float Fov, FStop, Focus;
	if (Pass == 0)
	{
		const bool bFollow = Kind == EReplayMoment::Dribble;
		const SoccerReplay::FShot Shot = SoccerReplay::FrameAction(Kind, bFollow ? HeroAt : HeroThen, Way, OtherThen, ShotFrom, Side);
		Lens = Shot.Lens;
		// The camera stands, and turns a little with the ball and the man.
		Want = Shot.Aim + (bFollow ? FVector::ZeroVector : ((FMath::Lerp(Hero, BallAt, 0.5f) - FMath::Lerp(HeroThen, ShotFrom, 0.5f)) * FVector(1.f, 1.f, 0.f) * 0.5f).GetClampedToMaxSize(130.f));
		Fov = Shot.Fov;
		FStop = 2.8f;
		Focus = FVector::Dist(Lens, Hero);
	}
	else
	{
		FVector Head = Shooter.IsValid() ? HeadOf(*Shooter) : Hero + FVector(0.f, 0.f, 65.f);
		if (Shooter.IsValid() && Shooter->Team == ETeam::Duck) { Head.Z += 38.f; } // his bone ends at the neck, his eyes are this far above it
		Want = Head - FVector(0.f, 0.f, 24.f);
		Lens = SoccerGoalShots::PlaceSubjectCamera(HeroAt, CloseFrom, SoccerReplay::CloseUp, FMath::Clamp(Head.Z - 12.f, 45.f, 150.f), 0.f);
		Fov = 26.f;
		FStop = 1.6f;
		Focus = FVector::Dist(Lens, Head);
	}
	Aim = bCut ? Want : FMath::VInterpTo(Aim, Want, DeltaTime, 7.f);
	const float Through = PassTime / FMath::Max(SoccerReplay::GetMomentPass(Kind, Pass, MomentTime, Frames[0].Time, Frames.Last().Time).Length(), 0.1f);
	Camera->SetActorLocationAndRotation(Lens, (Aim - Lens).Rotation());
	UCameraComponent* View = Camera->GetCameraComponent();
	View->SetFieldOfView(Fov * FMath::Lerp(1.06f, 0.96f, FMath::Clamp(Through, 0.f, 1.f))); // it slowly goes in
	View->PostProcessSettings.bOverride_DepthOfFieldFstop = View->PostProcessSettings.bOverride_DepthOfFieldFocalDistance = true;
	View->PostProcessSettings.DepthOfFieldFstop = FStop;
	View->PostProcessSettings.DepthOfFieldFocalDistance = Focus;
}

void USoccerReplayComponent::GoalCamera(float At, const FVector& BallAt, const FBody* Man, float DeltaTime, bool bCut)
{
	// Until he shoots, the man; then the ball.
	const FVector Chest = Man ? FVector(Man->At) + FVector(0.f, 0.f, 10.f) : BallAt;
	FVector Want = At < ShotTime + 0.05f ? FMath::Lerp(Chest, BallAt, 0.35f) : BallAt + FVector(0.f, 0.f, 30.f);
	if (Pass == 1) { Want = FMath::Lerp(Want, FVector(InNet.X, InNet.Y, 90.f), 0.3f); } // the keeper stays in
	Aim = bCut ? Want : FMath::VInterpTo(Aim, Want, DeltaTime, 9.f);
	const FVector Lens = SoccerReplay::PlaceCamera(Pass, ShotFrom, InNet, Side);
	Camera->SetActorLocationAndRotation(Lens, (Aim - Lens).Rotation());
	UCameraComponent* View = Camera->GetCameraComponent();
	View->SetFieldOfView(Pass == 0 ? FMath::Clamp(FMath::RadiansToDegrees(2.f * FMath::Atan(520.f / FVector::Dist(Lens, Aim))), 28.f, 60.f) : 52.f);
	View->PostProcessSettings.bOverride_DepthOfFieldFstop = View->PostProcessSettings.bOverride_DepthOfFieldFocalDistance = true;
	View->PostProcessSettings.DepthOfFieldFstop = 4.f;
	View->PostProcessSettings.DepthOfFieldFocalDistance = FVector::Dist(Lens, Aim);
}

void USoccerReplayComponent::Stop()
{
	if (bFrozen)
	{
		if (IsShowing()) { PutBack(); }
		Thaw();
	}
	else if (IsShowing())
	{
		for (TActorIterator<ASoccerCharacter> It(GetWorld()); It; ++It)
		{
			if (USoccerAnimInstance* Anim = Cast<USoccerAnimInstance>(It->GetBodyMesh()->GetAnimInstance())) { Anim->ReplayPose.Reset(); }
			It->GetBodyMesh()->RemoveTickPrerequisiteComponent(this);
			It->GetCharacterMovement()->StopMovementImmediately();
			It->GetCharacterMovement()->SetDefaultMovementMode();
			It->SelectionRing->SetVisibility(!It->bIsReferee && It->IsPlayerControlled());
			if (It->bIsReferee)
			{
				if (const FTransform* Stood = Before.Find(*It)) { It->SetActorTransform(*Stood, false, nullptr, ETeleportType::TeleportPhysics); }
				It->SetActorTickEnabled(true);
			}
			It->ApplyPerformanceTier(It->IsPlayerControlled());
		}
		if (ASoccerBall* Ball = GetBall())
		{
			Ball->SetActorTickEnabled(true);
			Ball->Mesh->SetSimulatePhysics(true);
		}
	}
	Stage = EStage::Off;
	Reset();
}

void USoccerReplayComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	DeltaTime = FMath::Min(float(GetWorld()->DeltaRealTimeSeconds), 0.1f); // the match may stand still
	ASoccerGameMode* Mode = GetMode();
	if (Stage == EStage::Off) { TickMoment(); }
	if (Wipe > 0.f || Stage == EStage::Covering || Stage == EStage::Leaving)
	{
		// It waits while it covers the picture, for whatever is behind it to be ready.
		const float Next = Wipe + DeltaTime / WipeSeconds;
		Wipe = Wipe < 1.f ? FMath::Min(Next, 1.f) : Next;
		if (Wipe >= 2.f) { Wipe = 0.f; }
	}
	bool bCut = false;
	if (Stage == EStage::Covering && Wipe >= 1.f)
	{
		if (Kind == EReplayMoment::Goal)
		{
			Mode->EndGoalMoment();
			TakeOver();
		}
		else
		{
			TakeOverMoment();
		}
		bCut = true;
	}
	else if (Stage == EStage::Leaving && Wipe >= 1.f)
	{
		if (Kind == EReplayMoment::Goal)
		{
			Mode->KickoffAfterGoal(); // calls Stop
			return;
		}
		PutBack();
		Stage = EStage::Clearing;
	}
	else if (Stage == EStage::Clearing && Wipe <= 0.f)
	{
		Thaw();
		Stage = EStage::Off;
	}
	if (!IsShowing() || !Camera)
	{
		return;
	}
	auto GetRun = [this]()
	{
		return Kind == EReplayMoment::Goal ? SoccerReplay::GetPass(Pass, ShotTime, GoalTime, Frames[0].Time, Frames.Last().Time)
			: SoccerReplay::GetMomentPass(Kind, Pass, MomentTime, Frames[0].Time, Frames.Last().Time);
	};
	SoccerReplay::FPass Run = GetRun();
	PassTime += bCut ? 0.f : DeltaTime;
	if (Pass == 0 && PassTime >= Run.Length())
	{
		Pass = 1;
		PassTime = 0.f;
		bCut = true;
		Run = GetRun();
	}
	Show(FMath::Min(Run.From + PassTime * Run.Rate, Run.To), DeltaTime, bCut);
	if (Pass == 1 && PassTime >= Run.Length() - WipeSeconds)
	{
		Finish(); // no more than once: Leaving ignores it
	}
}
