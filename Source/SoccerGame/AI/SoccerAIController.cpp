#include "SoccerAIController.h"
#include "SoccerFormation.h"
#include "SoccerBall.h"
#include "SoccerCharacter.h"
#include "SoccerGameState.h"
#include "SoccerGoal.h"
#include "Components/StaticMeshComponent.h"
#include "EngineUtils.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"

ASoccerAIController::ASoccerAIController()
{
	PrimaryActorTick.bCanEverTick = true;
}

EAIState ASoccerAIController::ChooseState(const FAIContext& C)
{
	if (!C.bPlaying)
	{
		return EAIState::ReturnToPosition;
	}
	if (C.Role == EFormationRole::Keeper)
	{
		return EAIState::Keeper;
	}
	if (C.bHasBall)
	{
		return EAIState::Carry;
	}
	if (C.bFoeCarrierInTackleRange)
	{
		return EAIState::Tackle;
	}
	if (C.bTeamHasBall)
	{
		return C.Role == EFormationRole::Forward ? EAIState::Support : EAIState::ReturnToPosition;
	}
	if (C.bNearestToBall)
	{
		return EAIState::ChaseBall;
	}
	if (C.bSecondNearest)
	{
		return EAIState::Cover;
	}
	return C.Role == EFormationRole::Defender ? EAIState::Mark : EAIState::ReturnToPosition;
}

bool ASoccerAIController::WinsChase(float MyDistSq, const FString& MyName, float OtherDistSq, const FString& OtherName)
{
	return MyDistSq < OtherDistSq || (MyDistSq == OtherDistSq && MyName < OtherName);
}

void ASoccerAIController::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	ASoccerCharacter* Me = Cast<ASoccerCharacter>(GetPawn());
	if (!Me || Me->IsDowned()) // a downed player lies still until the get-up (SEN-112)
	{
		return;
	}
	DecisionTimer -= DeltaSeconds;
	if (DecisionTimer <= 0.f)
	{
		DecisionTimer = DecisionInterval * FMath::FRandRange(0.8f, 1.2f); // desync, so ten AIs don't all decide on the same frame
		Decide(*Me);
	}
	bWantedMove = false;
	Act(*Me);

	// Stuck breaker: it wanted to move but stood still (pinned against a player, wedged at the ball). Sidestep for a moment.
	const float Now = GetWorld()->GetTimeSeconds();
	const bool bBusy = bDiveLocked || Me->IsTackling() || Me->GetVelocity().SizeSquared2D() > FMath::Square(40.f);
	StuckTime = bWantedMove && !bBusy ? StuckTime + DeltaSeconds : 0.f;
	if (StuckTime > 0.6f)
	{
		StuckTime = 0.f;
		NudgeUntil = Now + 0.5f;
		const FVector Fwd = Me->GetActorForwardVector();
		NudgeDir = FVector(-Fwd.Y, Fwd.X, 0.f) * (FMath::RandBool() ? 1.f : -1.f);
	}
	if (Now < NudgeUntil)
	{
		Me->AddMovementInput(NudgeDir, 1.f);
	}
}

float ASoccerAIController::AttackSign(const ASoccerCharacter& Me) const
{
	const ASoccerGameState* GS = GetWorld()->GetGameState<ASoccerGameState>();
	return GS ? GS->GetAttackSign(Me.Team) : (Me.Team == ETeam::Cat ? 1.f : -1.f); // the ends swap at half time
}

void ASoccerAIController::Decide(ASoccerCharacter& Me)
{
	Ball = Me.GetBall();
	const ASoccerGameState* GS = GetWorld()->GetGameState<ASoccerGameState>();
	bPlaying = Ball.IsValid() && GS && GS->MatchPhase == EMatchPhase::Playing;

	Mates.Reset();
	Foes.Reset();
	for (TActorIterator<ASoccerCharacter> It(GetWorld()); It; ++It)
	{
		if (*It != &Me && !It->bIsReferee)
		{
			(It->Team == Me.Team ? Mates : Foes).Add(*It);
		}
	}

	Carrier = Ball.IsValid() ? Ball->Dribbler.Get() : nullptr;

	FAIContext C;
	C.bPlaying = bPlaying;
	C.Role = Me.FormationRole;
	C.bHasBall = Carrier.Get() == &Me;
	C.bTeamHasBall = Carrier.IsValid() && Carrier->Team == Me.Team;
	C.bFoeCarrierInTackleRange = Carrier.IsValid() && Carrier->Team != Me.Team
		&& FVector::Dist2D(Carrier->GetActorLocation(), Me.GetActorLocation()) <= TackleRange;

	if (bPlaying && Me.FormationRole != EFormationRole::Keeper)
	{
		const FVector BallLoc = Ball->GetActorLocation();
		const float MyDist = FVector::DistSquared2D(Me.GetActorLocation(), BallLoc);
		int32 Ahead = 0; // team-mates who rank closer to the ball than me
		for (const TWeakObjectPtr<ASoccerCharacter>& Mate : Mates)
		{
			// Only AI-run outfielders compete: the keeper stays home and a player-run mate chases by hand.
			if (Mate.IsValid() && Mate->FormationRole != EFormationRole::Keeper && Cast<ASoccerAIController>(Mate->GetController())
				&& !WinsChase(MyDist, Me.GetName(), FVector::DistSquared2D(Mate->GetActorLocation(), BallLoc), Mate->GetName()))
			{
				++Ahead;
			}
		}
		C.bNearestToBall = Ahead == 0;
		C.bSecondNearest = Ahead == 1;
		// Only the closest man goes in for the tackle; a second one a metre behind him just crowds the carrier.
		C.bFoeCarrierInTackleRange &= C.bNearestToBall;
	}

	State = ChooseState(C);
}

FVector ASoccerAIController::HoldTarget(const ASoccerCharacter& Me) const
{
	// While playing, slide the formation part of the way toward the ball so the team moves as one block, not onto the ball.
	if (bPlaying && Ball.IsValid())
	{
		// The block steps up further when its team has the ball. Y too (half as much): it shifts toward the ball side instead of standing in fixed lanes.
		const bool bAttacking = Carrier.IsValid() && Carrier->Team == Me.Team;
		const float Pull = HoldBallPull * (bAttacking ? 1.7f : 1.f);
		const FVector ToBall = Ball->GetActorLocation() - Me.HomeLocation;
		FVector Spot = Me.HomeLocation + FVector(ToBall.X * Pull, ToBall.Y * Pull * 0.5f, 0.f);
		// Lines: defenders stay on their own side of halfway (+3 m), forwards stop short of the box.
		const float Sign = AttackSign(Me);
		const float MaxProgress = Me.FormationRole == EFormationRole::Defender ? 300.f : SoccerPitch::HalfLength - 700.f;
		Spot.X = FMath::Min(Spot.X * Sign, MaxProgress) * Sign;
		return Spot;
	}
	return Me.HomeLocation;
}

FVector ASoccerAIController::SpreadFromMates(const ASoccerCharacter& Me, FVector Target) const
{
	// Push the spot away from every team-mate standing near it, so two players never take the same patch of grass.
	FVector Push = FVector::ZeroVector;
	for (const TWeakObjectPtr<ASoccerCharacter>& Mate : Mates)
	{
		if (!Mate.IsValid() || Mate->FormationRole == EFormationRole::Keeper)
		{
			continue;
		}
		FVector Away = Target - Mate->GetActorLocation();
		Away.Z = 0.f;
		const float D = Away.Size();
		if (D >= SpacingRadius)
		{
			continue;
		}
		// Dead on top of each other: split along the pitch width, toward my own side.
		Away = D > 1.f ? Away / D : FVector(0.f, Me.HomeLocation.Y >= 0.f ? 1.f : -1.f, 0.f);
		Push += Away * (SpacingRadius - D);
	}
	return Target + Push.GetClampedToMaxSize2D(SpacingRadius);
}

void ASoccerAIController::SteerTo(ASoccerCharacter& Me, FVector Target, bool bSprint, float StopRadius, float EdgeMargin, const ASoccerCharacter* Ignore)
{
	// Stay EdgeMargin inside the lines (not in the net); a chaser uses a negative margin to reach a ball that left the pitch.
	Target.X = FMath::Clamp(Target.X, -SoccerPitch::HalfLength + EdgeMargin, SoccerPitch::HalfLength - EdgeMargin);
	Target.Y = FMath::Clamp(Target.Y, -SoccerPitch::HalfWidth + EdgeMargin, SoccerPitch::HalfWidth - EdgeMargin);
	FVector Delta = Target - Me.GetActorLocation();
	Delta.Z = 0.f;
	const float Dist = Delta.Size();
	Me.SetSprinting(bSprint && Dist > 400.f);
	if (Dist <= StopRadius || Dist < KINDA_SMALL_NUMBER)
	{
		return;
	}
	bWantedMove = true;
	// Steer around everyone in the way (not the man being closed down) instead of walking into them.
	constexpr float AvoidRadius = 170.f;
	FVector Dir = Delta / Dist;
	FVector Avoid = FVector::ZeroVector;
	for (const TArray<TWeakObjectPtr<ASoccerCharacter>>* Group : { &Mates, &Foes })
	{
		for (const TWeakObjectPtr<ASoccerCharacter>& Other : *Group)
		{
			if (!Other.IsValid() || Other.Get() == Ignore)
			{
				continue;
			}
			FVector Away = Me.GetActorLocation() - Other->GetActorLocation();
			Away.Z = 0.f;
			const float D = Away.Size();
			if (D < AvoidRadius && D > 1.f)
			{
				// Slide past on the side we are already leaning to: push along the perpendicular of the way to the target, away from them.
				const FVector Side = FVector(-Dir.Y, Dir.X, 0.f) * FMath::Sign(FVector::DotProduct(Away, FVector(-Dir.Y, Dir.X, 0.f)) + 0.01f);
				Avoid += (Away / D * 0.5f + Side) * (1.f - D / AvoidRadius);
			}
		}
	}
	Dir = (Dir + Avoid * 1.5f).GetSafeNormal2D();
	Me.AddMovementInput(Dir, FMath::Clamp(Dist / 200.f, 0.3f, 1.f)); // ease in so it doesn't overshoot its spot
}

void ASoccerAIController::Act(ASoccerCharacter& Me)
{
	if (bDiveLocked && GetWorld()->GetTimeSeconds() >= DiveBusyUntil)
	{
		bDiveLocked = false; // here and not in ActKeeper, so a keeper that left the Keeper state mid-dive still turns freely again
		Me.GetCharacterMovement()->bOrientRotationToMovement = true;
	}
	switch (State)
	{
	case EAIState::ReturnToPosition:
		SteerTo(Me, SpreadFromMates(Me, HoldTarget(Me)), false, 60.f);
		break;
	case EAIState::ChaseBall:
		if (Ball.IsValid())
		{
			const FVector Velocity = Ball->Mesh ? Ball->Mesh->GetPhysicsLinearVelocity() : FVector::ZeroVector;
			SteerTo(Me, Ball->GetActorLocation() + Velocity * FVector(0.25f, 0.25f, 0.f), true, 0.f, -300.f);
		}
		break;
	case EAIState::Support:
		if (Carrier.IsValid())
		{
			// Ahead of the carrier in my own lane, but never camped on the goal line.
			const float Ahead = FMath::Min((Carrier->GetActorLocation().X + AttackSign(Me) * SupportAhead) * AttackSign(Me), SoccerPitch::HalfLength - 700.f) * AttackSign(Me);
			SteerTo(Me, SpreadFromMates(Me, FVector(Ahead, Me.HomeLocation.Y, 0.f)), true, 100.f);
		}
		break;
	case EAIState::Mark:
	{
		// The opponent closest to my own slot, so two defenders pick different men.
		const ASoccerCharacter* Man = nullptr;
		float Best = TNumericLimits<float>::Max();
		for (const TWeakObjectPtr<ASoccerCharacter>& Foe : Foes)
		{
			const float D = Foe.IsValid() && Foe->FormationRole != EFormationRole::Keeper ? FVector::DistSquared2D(Foe->GetActorLocation(), Me.HomeLocation) : Best;
			if (D < Best)
			{
				Best = D;
				Man = Foe.Get();
			}
		}
		if (Man)
		{
			const FVector OwnGoal(-AttackSign(Me) * SoccerPitch::HalfLength, 0.f, 0.f);
			const FVector Pos = Man->GetActorLocation();
			SteerTo(Me, SpreadFromMates(Me, Pos + (OwnGoal - Pos).GetSafeNormal2D() * MarkOffset), false, 60.f);
		}
		else
		{
			SteerTo(Me, SpreadFromMates(Me, HoldTarget(Me)), false, 60.f);
		}
		break;
	}
	case EAIState::Cover:
		if (Ball.IsValid())
		{
			// Ball-side of my own goal, CoverBehind back from the ball: a second line the chaser can lose the ball to.
			const FVector BallLoc = Ball->GetActorLocation();
			const FVector OwnGoal(-AttackSign(Me) * SoccerPitch::HalfLength, 0.f, 0.f);
			// ...and off to my own side of the chaser, so the two of them don't queue up behind each other.
			FVector Spot = BallLoc + (OwnGoal - BallLoc).GetSafeNormal2D() * CoverBehind;
			Spot.Y += (Me.HomeLocation.Y >= 0.f ? 1.f : -1.f) * 450.f;
			SteerTo(Me, SpreadFromMates(Me, Spot), true, 100.f);
		}
		break;
	case EAIState::Carry:
		ActCarry(Me);
		break;
	case EAIState::Tackle:
		ActTackle(Me);
		break;
	case EAIState::Keeper:
		ActKeeper(Me);
		break;
	}
}

void ASoccerAIController::ActCarry(ASoccerCharacter& Me)
{
	const ASoccerGoal* Goal = Me.GetAttackedGoal();
	if (!Goal)
	{
		return;
	}
	if (!Me.HasBall())
	{
		// The state is up to DecisionInterval old: after a pass or shot the ball is free but still in reach, so a stale Carry would kick it again.
		DecisionTimer = 0.f;
		return;
	}
	FVector ToGoal = Goal->GetActorLocation() - Me.GetActorLocation();
	ToGoal.Z = 0.f;
	const float GoalDist = ToGoal.Size();
	const FVector Dir = ToGoal / FMath::Max(GoalDist, 1.f);

	float FoeDist = TNumericLimits<float>::Max();
	for (const TWeakObjectPtr<ASoccerCharacter>& Foe : Foes)
	{
		if (Foe.IsValid())
		{
			FoeDist = FMath::Min(FoeDist, FVector::Dist2D(Foe->GetActorLocation(), Me.GetActorLocation()));
		}
	}

	if (GoalDist <= ShootRange && FVector::DotProduct(Me.GetActorForwardVector(), Dir) > 0.7f && Me.Shoot(0.8f, Dir))
	{
		return;
	}

	if (FoeDist <= PressRadius)
	{
		// Pass to the team-mate furthest up the pitch who has room: at least 5 m away and no opponent within 3 m of them. No one ahead means dribble on.
		const ASoccerCharacter* Target = nullptr;
		float BestProgress = Me.GetActorLocation().X * AttackSign(Me) + 300.f; // only pass when it gains at least 3 m
		for (const TWeakObjectPtr<ASoccerCharacter>& Mate : Mates)
		{
			if (!Mate.IsValid() || Mate->FormationRole == EFormationRole::Keeper
				|| FVector::Dist2D(Mate->GetActorLocation(), Me.GetActorLocation()) < 500.f)
			{
				continue;
			}
			bool bCovered = false;
			for (const TWeakObjectPtr<ASoccerCharacter>& Foe : Foes)
			{
				bCovered |= Foe.IsValid() && FVector::Dist2D(Foe->GetActorLocation(), Mate->GetActorLocation()) < 300.f;
			}
			const float Progress = Mate->GetActorLocation().X * AttackSign(Me);
			if (!bCovered && Progress > BestProgress)
			{
				BestProgress = Progress;
				Target = Mate.Get();
			}
		}
		if (Target && Me.Pass(Target->GetActorLocation() - Me.GetActorLocation()))
		{
			return;
		}
	}

	SteerTo(Me, Goal->GetActorLocation(), FoeDist > 400.f, 0.f);
}

void ASoccerAIController::ActTackle(ASoccerCharacter& Me)
{
	if (!Carrier.IsValid() || !Ball.IsValid() || Ball->Dribbler != Carrier.Get()) // Carrier can be 0.2 s old: no lunge at a ball already passed away
	{
		return;
	}
	FVector ToFoe = Carrier->GetActorLocation() - Me.GetActorLocation();
	ToFoe.Z = 0.f;
	if (ToFoe.Size() < TackleRange * 1.3f && !ToFoe.IsNearlyZero())
	{
		// Turn to face the man being closed down, so the lunge goes at him and not wherever the last step pointed.
		Me.SetActorRotation(FMath::RInterpConstantTo(Me.GetActorRotation(), ToFoe.Rotation(), GetWorld()->GetDeltaSeconds(), 720.f));
	}
	if (ToFoe.Size() <= TackleRange && FVector::DotProduct(Me.GetActorForwardVector(), ToFoe.GetSafeNormal()) > 0.5f)
	{
		const float Now = GetWorld()->GetTimeSeconds();
		if (Now >= NextTackleTime)
		{
			NextTackleTime = Now + 1.2f; // roll once per 1.2 s, so a carrier gets a chance to get away
			if (FMath::FRand() < TackleChance)
			{
				Me.Tackle(FMath::FRand() < AggressiveTackleChance);
			}
		}
	}
	// Close the man down from the goal side and jockey at lunge distance: don't shove into him (that pinned two players for seconds).
	const FVector OwnGoal(-AttackSign(Me) * SoccerPitch::HalfLength, 0.f, 0.f);
	const FVector CarrierLoc = Carrier->GetActorLocation();
	const FVector Stand = CarrierLoc + (OwnGoal - CarrierLoc).GetSafeNormal2D() * 110.f;
	SteerTo(Me, Stand, true, 40.f, 150.f, Carrier.Get());
}

void ASoccerAIController::ActKeeper(ASoccerCharacter& Me)
{
	if (Me.HasBall())
	{
		Me.Pass(FVector(AttackSign(Me), 0.f, 0.f)); // clear it upfield; Pass looks for a team-mate in the way
		return;
	}
	if (!Ball.IsValid())
	{
		return;
	}
	const float Now = GetWorld()->GetTimeSeconds();
	const float Side = -AttackSign(Me); // +1 when the goal I defend is at +X
	const float LineX = Side * (SoccerPitch::HalfLength - 150.f);
	const FVector BallLoc = Ball->GetActorLocation();
	const FVector BallVel = Ball->Mesh ? Ball->Mesh->GetPhysicsLinearVelocity() : FVector::ZeroVector;

	// A free ball heading for my goal, and the Y where it will cross my line.
	float TargetY = FMath::Clamp(BallLoc.Y, -300.f, 300.f);
	bool bShot = !Ball->Dribbler && BallVel.X * Side > 300.f;
	if (bShot)
	{
		const float T = (LineX - BallLoc.X) / BallVel.X;
		const float CrossY = BallLoc.Y + BallVel.Y * T;
		bShot = T > 0.f && T < 2.f && FMath::Abs(CrossY) < 500.f;
		TargetY = bShot ? FMath::Clamp(CrossY, -330.f, 330.f) : TargetY;
	}

	const float Gap = TargetY - Me.GetActorLocation().Y;
	if (bDiveLocked)
	{
		// Mid-dive: the clip plays in place, so don't walk off while the keeper is on the ground.
	}
	else if (bShot && FMath::Abs(Gap) > 120.f && Now >= DiveReadyTime)
	{
		// shortcut: the clip plays in place (montage root motion doesn't move the capsule, SEN-112), so the sideways move is still a launch.
		const FVector DiveDir(0.f, FMath::Sign(Gap), 0.f);
		// The keeper turns to face its movement, so "left/right of the body" is only defined once it faces the pitch. Face it, and stay that way until the clip ends.
		Me.SetActorRotation(FRotator(0.f, AttackSign(Me) > 0.f ? 0.f : 180.f, 0.f));
		const bool bRight = DiveDir.Y * AttackSign(Me) > 0.f; // facing +X, right is +Y; facing -X, right is -Y
		Me.LaunchCharacter(DiveDir * DiveSpeed, true, false);
		const float Length = Me.PlaySoccerMontage(bRight ? Me.DiveRightMontage : Me.DiveLeftMontage, DiveMontageRate) / DiveMontageRate; // Montage_Play returns the unscaled length
		DiveReadyTime = Now + FMath::Max(Length, 1.5f); // no montage set: the old 1.5 s cooldown
		if (Length > 0.f)
		{
			bDiveLocked = true;
			DiveBusyUntil = Now + Length;
			Me.GetCharacterMovement()->bOrientRotationToMovement = false;
		}
		UE_LOG(LogTemp, Display, TEXT("AIMatch: %s dives %s, clip %.2fs"), *Me.GetName(), bRight ? TEXT("right") : TEXT("left"), Length);
	}
	else
	{
		SteerTo(Me, FVector(LineX, TargetY, 0.f), bShot, 20.f);
	}

	// The ball ignores the Pawn channel, so a save is a code deflection: one roll per shot.
	if (!bShot)
	{
		bSaveRolled = false;
	}
	else if (!bSaveRolled && FVector::Dist2D(Me.GetActorLocation(), BallLoc) <= SaveReach && BallLoc.Z < 260.f)
	{
		bSaveRolled = true;
		if (FMath::FRand() < SaveChance)
		{
			Ball->Kick(FVector(-Side, FMath::FRandRange(-0.6f, 0.6f), 0.f).GetSafeNormal() * 1400.f, &Me);
		}
	}
}
