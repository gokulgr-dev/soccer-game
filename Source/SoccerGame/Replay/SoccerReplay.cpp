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
#include "SoccerAnimInstance.h"
#include "SoccerBall.h"
#include "SoccerCharacter.h"
#include "SoccerLighting.h"
#include "SoccerGameMode.h"
#include "SoccerGameState.h"
#include "SoccerPlayerController.h"

namespace SoccerReplay
{
	constexpr float KeepSeconds = 5.5f, FrameSeconds = 1.f / 30.f, AfterGoal = 0.65f;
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
			const bool bNear = FVector::DistSquared2D(It->GetActorLocation(), Ball->GetActorLocation()) < FMath::Square(SoccerReplay::NearBall);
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
	UE_LOG(LogTemp, Display, TEXT("Replay: %d frames (%.1f MB), shot %.2f s before the goal from (%.0f, %.0f)"), Frames.Num(), Bytes / 1048576.f, GoalTime - ShotTime, ShotFrom.X, ShotFrom.Y);
}

void USoccerReplayComponent::Show(float At, float DeltaTime, bool bCut)
{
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

	// Until he shoots, the man; then the ball.
	const FBody* Man = A.Bodies.FindByPredicate([this](const FBody& Body) { return Body.Who == Shooter; });
	const FVector Chest = Man ? FVector(Man->At) + FVector(0.f, 0.f, 10.f) : BallAt;
	FVector Want = At < ShotTime + 0.05f ? FMath::Lerp(Chest, BallAt, 0.35f) : BallAt + FVector(0.f, 0.f, 30.f);
	if (Pass == 1) { Want = FMath::Lerp(Want, FVector(InNet.X, InNet.Y, 90.f), 0.3f); } // the keeper stays in
	Aim = bCut ? Want : FMath::VInterpTo(Aim, Want, DeltaTime, 9.f);
	const FVector Lens = SoccerReplay::PlaceCamera(Pass, ShotFrom, InNet, Side);
	Camera->SetActorLocationAndRotation(Lens, (Aim - Lens).Rotation());
	UCameraComponent* View = Camera->GetCameraComponent();
	View->SetFieldOfView(Pass == 0 ? FMath::Clamp(FMath::RadiansToDegrees(2.f * FMath::Atan(520.f / FVector::Dist(Lens, Aim))), 28.f, 60.f) : 52.f);
	View->PostProcessBlendWeight = 1.f;
	View->PostProcessSettings = FPostProcessSettings();
	FSoccerLook().ApplyGradeTo(View->PostProcessSettings);
	View->PostProcessSettings.bOverride_DepthOfFieldFstop = View->PostProcessSettings.bOverride_DepthOfFieldFocalDistance = true;
	View->PostProcessSettings.DepthOfFieldFstop = 4.f;
	View->PostProcessSettings.DepthOfFieldFocalDistance = FVector::Dist(Lens, Aim);
	if (bCut)
	{
		if (APlayerController* PC = GetWorld()->GetFirstPlayerController(); PC && PC->PlayerCameraManager) { PC->PlayerCameraManager->SetGameCameraCutThisFrame(); }
	}
}

void USoccerReplayComponent::Stop()
{
	if (IsShowing())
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
	ASoccerGameMode* Mode = GetMode();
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
		Mode->EndGoalMoment();
		TakeOver();
		bCut = true;
	}
	else if (Stage == EStage::Leaving && Wipe >= 1.f)
	{
		Mode->KickoffAfterGoal(); // calls Stop
		return;
	}
	if (!IsShowing() || !Camera)
	{
		return;
	}
	SoccerReplay::FPass Run = SoccerReplay::GetPass(Pass, ShotTime, GoalTime, Frames[0].Time, Frames.Last().Time);
	PassTime += bCut ? 0.f : DeltaTime;
	if (Pass == 0 && PassTime >= Run.Length())
	{
		Pass = 1;
		PassTime = 0.f;
		bCut = true;
		Run = SoccerReplay::GetPass(Pass, ShotTime, GoalTime, Frames[0].Time, Frames.Last().Time);
	}
	Show(FMath::Min(Run.From + PassTime * Run.Rate, Run.To), DeltaTime, bCut);
	if (Pass == 1 && PassTime >= Run.Length() - WipeSeconds)
	{
		Finish(); // no more than once: Leaving ignores it
	}
}
