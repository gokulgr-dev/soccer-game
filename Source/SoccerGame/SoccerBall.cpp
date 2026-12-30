#include "SoccerBall.h"
#include "Replay/SoccerReplay.h"
#include "Components/StaticMeshComponent.h"
#include "Components/CapsuleComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "EngineUtils.h"
#include "AI/SoccerFormation.h"
#include "AI/SoccerKeeper.h"
#include "Materials/MaterialInterface.h"
#include "UObject/ConstructorHelpers.h"
#include "SoccerCharacter.h"
#include "SoccerGameMode.h"
#include "SoccerGameState.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"

ASoccerBall::ASoccerBall()
{
	PrimaryActorTick.bCanEverTick = true;
	// After physics, so the ball steers from this frame's simulated position (and after the dribbler moved).
	PrimaryActorTick.TickGroup = TG_PostPhysics;

	Mesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Mesh"));
	RootComponent = Mesh;
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Sphere(TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	if (Sphere.Succeeded())
	{
		Mesh->SetStaticMesh(Sphere.Object);
	}
	Mesh->SetWorldScale3D(FVector(0.5f)); // engine sphere is 100 cm; arcade ball is 50 cm so it reads at broadcast distance
	// Panel-line ball material from Tools/ue_build_match_art.py; the engine sphere has none and renders black in shade.
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> BallMat(TEXT("/Game/Props/Ball/MI_Ball.MI_Ball"));
	if (BallMat.Succeeded())
	{
		Mesh->SetMaterial(0, BallMat.Object);
	}
	Mesh->SetCollisionProfileName(UCollisionProfile::PhysicsActor_ProfileName);
	// Players don't block the ball: the dribble steers it, and a capsule shove would fight that. Tackles use reach checks.
	Mesh->SetCollisionResponseToChannel(ECC_Pawn, ECR_Ignore);
	Mesh->SetSimulatePhysics(true);
	Mesh->BodyInstance.SetMassOverride(0.43f); // field only; SetMassOverrideInKg needs GEngine, which the CDO doesn't have
	Mesh->SetLinearDamping(0.4f);
	Mesh->SetAngularDamping(SoccerPitch::BallSpinDamping);
	Mesh->BodyInstance.bOverrideMaxAngularVelocity = true;
	Mesh->BodyInstance.MaxAngularVelocity = 7200.f; // deg/s: rolls along up to 3100 cm/s; the engine's 3600 made a faster ball slide
	Mesh->SetNotifyRigidBodyCollision(true);
}

void ASoccerBall::AttachToDribbler(ASoccerCharacter* Character)
{
	EndHold();
	bDead = false;
	if (Dribbler != Character) { ToeReach = GetClass()->GetDefaultObject<ASoccerBall>()->ToeReach; } // other legs
	Dribbler = Character;
	Shooter = nullptr;
	ForgetRun();
	LastToucher = Character;
	PassTarget = nullptr;
}

void ASoccerBall::ForgetRun()
{
	bRolling = false;
	Nudge = FVector::ZeroVector;
	Touch.Time = GetWorld()->GetTimeSeconds();
	TurnRate = 0.f;
	LastWay = Dribbler ? Dribbler->GetVelocity().Rotation().Yaw : 0.f;
	LastStep = -10.f;
	LastToe[0] = LastToe[1] = 1000.f; // no foot is on its way yet
}

void ASoccerBall::HoldBy(ASoccerCharacter* Keeper)
{
	AttachToDribbler(Keeper);
	bHeld = true;
	HeldSince = GetWorld()->GetTimeSeconds();
	HeldFrom = GetActorLocation();
	Mesh->SetSimulatePhysics(false);
}

void ASoccerBall::EndHold()
{
	if (bHeld)
	{
		bHeld = false;
		Mesh->SetSimulatePhysics(true);
		Mesh->SetPhysicsLinearVelocity(FVector::ZeroVector);
		Mesh->SetPhysicsAngularVelocityInDegrees(FVector::ZeroVector);
	}
}

FVector ASoccerBall::ComputeTouchVelocity(const FVector& Ball, const FVector& Meet, float Gap, float Drag)
{
	const FVector Way = (Meet - Ball) * FVector(1.f, 1.f, 0.f);
	return Way.GetSafeNormal() * (Way.Size() / FMath::Max(Gap, 0.05f) + 0.5f * Drag * Gap);
}

FVector ASoccerBall::MeetPoint(float Seconds, bool bRight) const
{
	const FVector Run = Dribbler->GetVelocity() * FVector(1.f, 1.f, 0.f);
	const float Bend = FMath::Clamp(TurnRate * Seconds, -120.f, 120.f);
	const FVector Ahead = Dribbler->GetActorForwardVector().RotateAngleAxis(Bend, FVector::UpVector);
	// Off the mark he gets faster on the way there: without that he runs over the ball. Too far is no harm, the grass can slow it.
	const UCharacterMovementComponent* Move = Dribbler->GetCharacterMovement();
	const float Gain = FMath::Clamp(float(Move->GetCurrentAcceleration().Size2D()) * Seconds, 0.f, FMath::Max(Move->GetMaxSpeed() - float(Run.Size()), 0.f));
	return Dribbler->GetActorLocation() + (Run + Run.GetSafeNormal() * Gain * 0.7f).RotateAngleAxis(0.5f * Bend, FVector::UpVector) * Seconds
		+ Ahead * (ToeReach + 15.f) + FVector(-Ahead.Y, Ahead.X, 0.f) * (bRight ? 7.f : -7.f); // the toe a little under the ball, on the foot's own side
}

void ASoccerBall::TickDribble(float DeltaSeconds)
{
	const float Now = GetWorld()->GetTimeSeconds(), Dt = FMath::Max(DeltaSeconds, UE_KINDA_SMALL_NUMBER);
	const FVector At = Dribbler->GetActorLocation(), Ahead = Dribbler->GetActorForwardVector(), BallAt = GetActorLocation();
	const FVector Run = Dribbler->GetVelocity() * FVector(1.f, 1.f, 0.f);
	const float Speed = Run.Size(), Way = Run.Rotation().Yaw;
	TurnRate = FMath::Lerp(TurnRate, Speed > 100.f ? FMath::FindDeltaAngleDegrees(LastWay, Way) / Dt : 0.f, FMath::Min(1.f, 10.f * Dt));
	LastWay = Way;

	// The feet: when each comes through, how far it gets, and whether one reaches the ball.
	FVector Now3 = Mesh->GetPhysicsLinearVelocity();
	if (FVector::DotProduct(Now3, Nudge) > 0.f) { Now3 -= Nudge; } // not if it has come back off a post since
	const USkeletalMeshComponent* Body = Dribbler->GetBodyMesh();
	int32 Foot = INDEX_NONE;
	float Nearest = SoccerPitch::BallRestZ + TouchReach, Inside = 0.f; // Inside: how deep a toe would be in the ball by the next frame, cm, and 2 more: off the mark he gets faster within the frame
	for (int32 i = 0; Body && i < 2; ++i)
	{
		const FVector Toe = Body->GetBoneLocation(i ? TEXT("ball_r") : TEXT("ball_l"));
		const float Forward = FVector::DotProduct(Toe - At, Ahead), Gap = FVector::Dist(Toe, BallAt);
		if (Forward > LastToe[i] && Gap < Nearest) { Foot = i; Nearest = Gap; }
		if (FVector::DotProduct(BallAt - Toe, Ahead) > 0.f)
		{
			const FVector ToeNext = Toe + Run * Dt + Ahead * FMath::Clamp(Forward - LastToe[i], 0.f, 15.f);
			Inside = FMath::Max(Inside, SoccerPitch::BallRestZ + 2.f - float(FVector::Dist(ToeNext, BallAt + Now3 * Dt)));
		}
		if (LastToe[i] < 0.f && Forward >= 0.f)
		{
			if (Now - LastStep > 0.15f && Now - LastStep < 0.5f) { StepTime = FMath::Lerp(StepTime, Now - LastStep, 0.5f); }
			LastStep = Now;
		}
		if (bToeRises[i] && Forward < LastToe[i] && LastToe[i] > 12.f && LastToe[i] < 45.f) { ToeReach = FMath::Lerp(ToeReach, LastToe[i], 0.5f); } // it has just been furthest out
		bToeRises[i] = Forward > LastToe[i];
		LastToe[i] = Forward;
	}

	// A foot shoves the ball out of its way instead of going through it. Only for this frame: the speed of the touch stays what it was.
	Nudge = Ahead * FMath::Min(Inside / Dt, 300.f);
	auto Send = [&](FVector Velocity)
	{
		Velocity.Z = Now3.Z; // gravity and bounces stay physical
		Push(Velocity + Nudge);
	};
	const bool bRuns = Speed > 150.f && Dribbler->GetFootwork().GetMove() == FSoccerFootwork::EMove::Run && !Dribbler->IsKickPending();
	if (!bRuns)
	{
		bRolling = false;
		Touch.Time = Now; // the next run starts with a new touch
		Send(ComputeDribbleVelocity(BallAt, At, Ahead.RotateAngleAxis(DribbleAngle, FVector::UpVector), Run, Dribbler->IsKickPending() ? KickLead : DribbleLead, DribbleStiffness));
		return;
	}

	const float Since = Now - Touch.Time;
	const bool bPlays = Foot != INDEX_NONE && Since > 0.15f;
	// Unseen players have no moving feet, and a bouncing ball can miss them: then the clock does it.
	const bool bOverdue = bRolling ? Now > NextTouch + 0.6f * StepTime : Since > 0.6f;
	const bool bUnderHim = bRolling && Since > 0.15f && FVector::DotProduct(BallAt - At, Ahead) < 20.f;
	if (bPlays || bOverdue || bUnderHim)
	{
		Touch = { Now, bPlays ? Foot == 1 : !Touch.bRight, bPlays };
		// The third step on is the other foot's again; in a curve he keeps it close and plays it every step.
		const float Gap = StepTime * (FMath::Abs(TurnRate) > 50.f ? 1.f : 3.f);
		NextTouch = Now + Gap;
		bRolling = true;
		Send(ComputeTouchVelocity(BallAt, MeetPoint(Gap, !Touch.bRight), Gap, TouchDrag + Mesh->GetLinearDamping() * Speed).GetClampedToMaxSize(1400.f));
		return;
	}
	const FVector Flat = Now3 * FVector(1.f, 1.f, 0.f);
	if (bRolling)
	{
		// He ran another way than he meant when he played it: if no foot will get there, he goes and fetches it.
		// The grass only ever slows it, on its own line: just so much that it is there on the right step.
		const float Left = FMath::Max(NextTouch - Now, 0.f), Roll = Flat.Size() * Left, Most = 0.5f * MaxTouchDrag * Left * Left;
		const FVector Line = Flat.GetSafeNormal(), Meet = MeetPoint(Left, !Touch.bRight);
		const float Travel = FMath::Clamp(float(FVector::DotProduct(Meet - BallAt, Line)), Roll - Most, Roll);
		if (FVector::Dist2D(BallAt + Line * Travel, Meet) < 60.f)
		{
			const float Drag = Left > 0.06f ? 2.f * (Roll - Travel) / (Left * Left) - Mesh->GetLinearDamping() * Flat.Size() : TouchDrag;
			Send(Line * FMath::Max(Flat.Size() - FMath::Max(Drag, 0.f) * Dt, 0.f));
			return;
		}
		bRolling = false;
	}
	Send(Run + ((MeetPoint(0.f, !Touch.bRight) - BallAt) * FVector(1.f, 1.f, 0.f)) * DribbleStiffness);
}

void ASoccerBall::Push(const FVector& Velocity)
{
	Mesh->SetPhysicsLinearVelocity(Velocity);
	Mesh->SetPhysicsAngularVelocityInRadians(FVector::CrossProduct(FVector::UpVector, Velocity) / SoccerPitch::BallRestZ);
}

bool ASoccerBall::IsAtFeetOf(const ASoccerCharacter& Player) const
{
	return GetActorLocation().Z - (Player.GetActorLocation().Z - Player.GetCapsuleComponent()->GetScaledCapsuleHalfHeight()) < PickupMaxHeight;
}

ASoccerCharacter* ASoccerBall::GetReceiver() const
{
	ASoccerCharacter* To = PassTarget.Get();
	const FVector Velocity = Mesh->GetPhysicsLinearVelocity();
	return To && !To->IsDowned() && Velocity.Size2D() > 200.f
		&& FVector::DotProduct(Velocity.GetSafeNormal2D(), (To->GetActorLocation() - GetActorLocation()).GetSafeNormal2D()) > 0.3f ? To : nullptr;
}

void ASoccerBall::Release()
{
	EndHold();
	bDead = false;
	Dribbler = nullptr;
	PassTarget = nullptr;
	if (ASoccerGameMode* Mode = GetWorld()->GetAuthGameMode<ASoccerGameMode>())
	{
		Mode->KickoffTaker = nullptr; // the ball has left him, whoever he was and however it went
	}
}

void ASoccerBall::SetDead(ASoccerCharacter* Taker)
{
	Release();
	bDead = true;
	DeadBallTaker = Taker;
}

float ASoccerBall::GetCurl() const
{
	return FMath::Clamp(float(Mesh->GetPhysicsAngularVelocityInRadians().Z) * CurlPerSpin, -MaxCurl, MaxCurl);
}

void ASoccerBall::Kick(FVector Velocity, ASoccerCharacter* Kicker, float Curl)
{
	Release();
	LastToucher = Shooter = Kicker;
	IgnoredKicker = Kicker;
	IgnoreKickerUntil = GetWorld()->GetTimeSeconds() + KickerIgnoreTime;
	// It keeps the roll it had in the direction it now goes. Roll in any other direction would bend a square pass out of a sprint.
	const FVector Way = Velocity.GetSafeNormal2D();
	Push(Way * FMath::Max(FVector::DotProduct(Mesh->GetPhysicsLinearVelocity(), Way), 0.f));
	Mesh->SetPhysicsLinearVelocity(Velocity);
	Mesh->SetPhysicsAngularVelocityInRadians(FVector(0.f, 0.f, Curl / CurlPerSpin), true);
}

bool ASoccerBall::IsLockedOut(const ASoccerCharacter* Player) const
{
	if (bDead)
	{
		return !MayPlayDead(Player, DeadBallTaker.Get());
	}
	if (const ASoccerGameMode* GM = GetWorld()->GetAuthGameMode<ASoccerGameMode>(); GM && GM->IsWaitingForRestart())
	{
		return true;
	}
	return Player == IgnoredKicker.Get() && GetWorld()->GetTimeSeconds() < IgnoreKickerUntil;
}

FVector ASoccerBall::ComputeDribbleVelocity(const FVector& BallLocation, const FVector& DribblerLocation, const FVector& DribblerForward,
	const FVector& DribblerVelocity, float Lead, float Stiffness)
{
	const FVector Target = DribblerLocation + DribblerForward.GetSafeNormal2D() * Lead;
	const FVector Error = (Target - BallLocation) * FVector(1.f, 1.f, 0.f);
	return DribblerVelocity * FVector(1.f, 1.f, 0.f) + Error * Stiffness;
}

bool ASoccerBall::IsKeepersBall(const ASoccerCharacter& Player, const FVector& At)
{
	return Player.FormationRole == EFormationRole::Keeper && !Player.IsPlayerControlled()
		&& SoccerKeeper::IsInBox(At, Player.HomeLocation.X >= 0.f ? SoccerPitch::HalfLength : -SoccerPitch::HalfLength);
}

bool ASoccerBall::ComeOffBody(float DeltaSeconds)
{
	const FVector Flat(1.f, 1.f, 0.f), From = LastAt, Now = GetActorLocation(), Velocity = Mesh->GetPhysicsLinearVelocity();
	LastAt = Now;
	if (Dribbler || bDead || Velocity.Size() < 300.f || FVector::Dist(From, Now) > FMath::Max(6000.f * DeltaSeconds, 150.f)) // further in a frame is a restart, not a flight
	{
		return false;
	}
	const float Reach = BodyRadius + SoccerPitch::BallRestZ;
	ASoccerCharacter* Man = nullptr;
	float First = 1.f; // how far along this frame's way it meets him
	for (TActorIterator<ASoccerCharacter> It(GetWorld()); It; ++It)
	{
		// Low and not too fast is a ball for his feet (first touch). A tackler's leg and a keeper's hands have their own rules.
		if (It->IsDowned() || It->IsTackling() || IsLockedOut(*It) || IsKeepersBall(**It, From) || (IsAtFeetOf(**It) && Velocity.Size2D() <= PickupMaxBallSpeed))
		{
			continue;
		}
		const FVector Start = (From - It->GetActorLocation()) * Flat, Way = (Now - From) * Flat;
		const float A = Way.SizeSquared(), B = FVector::DotProduct(Start, Way), Root = B * B - A * (Start.SizeSquared() - Reach * Reach);
		if (B >= 0.f || Root < 0.f || FVector::DotProduct(Velocity - It->GetVelocity(), Start) >= 0.f)
		{
			continue; // away from him, past him, or no faster than he runs himself
		}
		const float When = FMath::Max((-B - FMath::Sqrt(Root)) / A, 0.f);
		const float Height = FMath::Lerp(From.Z, Now.Z, When) - (It->GetActorLocation().Z - It->GetCapsuleComponent()->GetScaledCapsuleHalfHeight());
		if (When < First && Height < BodyHeight)
		{
			First = When;
			Man = *It;
		}
	}
	if (!Man)
	{
		return false;
	}
	const FVector At = FMath::Lerp(From, Now, First), Out = ((At - Man->GetActorLocation()) * Flat).GetSafeNormal(), Run = Man->GetVelocity() * Flat;
	const FVector Meets = Velocity - Run;
	const float Into = FMath::Max(-float(FVector::DotProduct(Meets, Out)), 0.f);
	const FVector Along = Meets + Out * Into;
	UE_LOG(LogTemp, Display, TEXT("Block: it comes off %s at %.0f cm/s, %.0f high"), *Man->GetName(), Meets.Size(), At.Z);
	const float Shot = Velocity.Size(); // not how hard it meets him: running into a slow ball blocks nothing
	SetActorLocation(At, false, nullptr, ETeleportType::TeleportPhysics);
	LastAt = At;
	Push(Run + Along * 0.8f + Out * Into * BodyBounce);
	if (!Man->bIsReferee)
	{
		LastToucher = Man; // not Shooter: a deflected shot is still his
		const ASoccerGameMode* Mode = GetWorld()->GetAuthGameMode<ASoccerGameMode>();
		if (Mode && Shooter.IsValid() && Shooter->Team != Man->Team && !PassTarget.IsValid() && Shot > ShotSpeed)
		{
			Mode->Replay->MarkMoment(EReplayMoment::Block, Man, Shooter.Get());
		}
	}
	PassTarget = nullptr;
	const bool bHard = Into > ShotSpeed && !Man->IsDowned() && !Man->IsTackling() && !Man->GetCurrentMontage();
	Man->Stagger(-Out * FMath::Min(Into * 0.08f, 200.f), bHard && !Man->HitByBallMontage); // the one or the other: both move the arms
	if (bHard && Man->PlaySoccerMontage(Man->HitByBallMontage, 1.f, NAME_None, 0.f, 0.f) > 0.f)
	{
		Man->GetCharacterMovement()->Velocity *= FVector(0.55f, 0.55f, 1.f); // it costs him what the stumble costs the others
	}
	return true;
}

void ASoccerBall::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	const FVector BallLocation = GetActorLocation();
	if (ComeOffBody(DeltaSeconds))
	{
		return;
	}
	if (Dribbler && !IsValid(Dribbler))
	{
		Release(); // destroyed (red card, respawn) but not yet garbage collected
	}
	if (Dribbler && Dribbler->IsDowned())
	{
		Release(); // knocked over with it, in his hands or at his feet: anybody's ball
		return;
	}
	if (Dribbler && bHeld)
	{
		// Hands are for his own box, and not for ever: after that it is a ball at his feet, which can be won.
		if (!SoccerKeeper::IsInBox(Dribbler->GetActorLocation(), Dribbler->HomeLocation.X)
			|| (Dribbler->IsPlayerControlled() && !Dribbler->IsKickPending() && GetWorld()->GetTimeSeconds() - HeldSince > MaxHumanHold))
		{
			AttachToDribbler(Dribbler);
			return;
		}
		// From where he met it into his arms, in a moment and not in one frame.
		const float In = FMath::SmoothStep(0.f, 0.25f, float(GetWorld()->GetTimeSeconds()) - HeldSince);
		SetActorLocation(FMath::Lerp(HeldFrom, Dribbler->GetHoldPoint(), In), false, nullptr, ETeleportType::TeleportPhysics);
		return;
	}
	if (Dribbler)
	{
		if (FVector::Dist2D(BallLocation, Dribbler->GetActorLocation()) > DribbleBreakDistance)
		{
			Release(); // ran away from it, bounced off something, or the dribbler was launched
			return;
		}
		float SkillT = 0.f;
		FRotator SkillFrame;
		if (const ESoccerSkill Skill = Dribbler->GetSkill(SkillT, SkillFrame); Skill != ESoccerSkill::None)
		{
			// His foot leads it: straight to where the move has it, but never faster than a ball can be pushed.
			const FVector Want = Dribbler->GetActorLocation() + SkillFrame.RotateVector(SoccerSkill::Pose(Skill, SkillT, Dribbler->GetSkillSide()).Ball);
			FVector Velocity = ((Want - BallLocation) * FVector(1.f, 1.f, 0.f) * FMath::Min(18.f, 1.f / FMath::Max(DeltaSeconds, UE_KINDA_SMALL_NUMBER)) + Dribbler->GetVelocity() * FVector(1.f, 1.f, 0.f)).GetClampedToMaxSize(1100.f);
			Velocity.Z = Mesh->GetPhysicsLinearVelocity().Z;
			Push(Velocity);
			ForgetRun();
			return;
		}
		TickDribble(DeltaSeconds);
		return;
	}

	if (bDead)
	{
		return; // it lies still until the free kick is struck; not even the taker dribbles it
	}
	if (const float Curl = GetCurl(); FMath::Abs(Curl) > 0.01f)
	{
		const FVector Velocity = Mesh->GetPhysicsLinearVelocity();
		Mesh->AddForce(FVector(-Velocity.Y, Velocity.X, 0.f) * Curl, NAME_None, true); // the air pushes a spinning ball aside
	}

	// After a goal the ball lies in the net: nobody walking past picks it up.
	if (const ASoccerGameState* GS = GetWorld()->GetGameState<ASoccerGameState>(); GS && GS->MatchPhase == EMatchPhase::Kickoff)
	{
		return;
	}
	// Free ball: the nearest running player within reach takes it, unless it's travelling too fast to control.
	if (Mesh->GetPhysicsLinearVelocity().Size2D() > PickupMaxBallSpeed)
	{
		return;
	}
	ASoccerCharacter* Best = nullptr;
	float BestDist = PickupRadius;
	for (TActorIterator<ASoccerCharacter> It(GetWorld()); It; ++It)
	{
		if (It->bIsReferee || IsLockedOut(*It) || It->IsDowned())
		{
			continue;
		}
		if (IsKeepersBall(**It, BallLocation))
		{
			continue; // in his box he picks it up with his hands (ASoccerAIController::ActKeeper)
		}
		const float Dist = FVector::Dist2D(BallLocation, It->GetActorLocation());
		if (It->GetVelocity().Size2D() < PickupMinSpeed && Dist > StandingPickupRadius)
		{
			continue;
		}
		// Only at the feet: a shot or lofted pass flying past at head height is not controlled.
		if (Dist <= BestDist && IsAtFeetOf(**It))
		{
			BestDist = Dist;
			Best = *It;
		}
	}
	if (!Best)
	{
		return;
	}
	// It rolls on until it is at his feet, or as near as it will get. Near and When: the closest it comes to him on its way in this frame.
	const FVector Run = Best->GetVelocity() * FVector(1.f, 1.f, 0.f), Meets = Mesh->GetPhysicsLinearVelocity() * FVector(1.f, 1.f, 0.f) - Run;
	const FVector ToHim = (Best->GetActorLocation() - BallLocation) * FVector(1.f, 1.f, 0.f);
	const float Speed = Meets.Size(), Closest = FVector::DotProduct(Meets, ToHim) / FMath::Max(Speed * Speed, 1.f), When = FMath::Clamp(Closest, 0.f, DeltaSeconds);
	const float Near = (Meets * When - ToHim).Size();
	const bool bHeavy = Speed > HeavyTouchSpeed, bAtFeet = Near < FirstTouchReach;
	if (Speed > 300.f && (Closest < 0.f || (!bAtFeet && (bHeavy || Closest > DeltaSeconds || Near > StandingPickupRadius))))
	{
		return; // on its way to him, away from him, or past him out of reach. A slow one he just collects.
	}
	if (Speed > 500.f)
	{
		UE_LOG(LogTemp, Display, TEXT("FirstTouch: %s takes it at %.0f cm/s, %.0f cm away%s"), *Best->GetName(), Speed, Near, bHeavy ? TEXT(", heavy") : TEXT(""));
	}
	if (bHeavy)
	{
		Kick(Run - Meets * HeavyTouchBounce, Best); // too hard to kill: it comes off him, and anybody can have it
		return;
	}
	AttachToDribbler(Best);
	if (Speed > 300.f || bAtFeet)
	{
		Touch.Time -= 1.f; // on the run this is a touch, straight into his stride
	}
	else
	{
		bRolling = true; // his, but it rolls on until a foot gets there
		NextTouch = GetWorld()->GetTimeSeconds() + 2.f * StepTime;
	}
}
