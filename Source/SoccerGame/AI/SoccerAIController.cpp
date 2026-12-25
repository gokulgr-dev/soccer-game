#include "SoccerAIController.h"
#include "SoccerFormation.h"
#include "SoccerBall.h"
#include "SoccerCharacter.h"
#include "SoccerGameState.h"
#include "SoccerGoal.h"
#include "SoccerGameMode.h"
#include "Rules/SoccerSetPieceComponent.h"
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

bool ASoccerAIController::WantsSprint(bool bSprinting, bool bAsked, float Distance, float HeldSeconds)
{
	if (HeldSeconds < (bSprinting ? 4.f : 3.f))
	{
		return bSprinting;
	}
	return bAsked && Distance > (bSprinting ? 150.f : 700.f);
}

void ASoccerAIController::OnPossess(APawn* InPawn)
{
	Super::OnPossess(InPawn);
	if (const ASoccerCharacter* Me = Cast<ASoccerCharacter>(InPawn))
	{
		Me->GetCharacterMovement()->RotationRate.Yaw = TurnRate;
	}
	ResetSteering();
}

void ASoccerAIController::ResetSteering()
{
	SteerDir = FVector::ZeroVector;
	SpotTime = SprintSince = -10.f;
	bSprint = bArrived = false;
	DecisionTimer = 0.f;
}

void ASoccerAIController::OnUnPossess()
{
	if (const ASoccerCharacter* Me = Cast<ASoccerCharacter>(GetPawn()))
	{
		Me->GetCharacterMovement()->RotationRate = GetDefault<ASoccerCharacter>(Me->GetClass())->GetCharacterMovement()->RotationRate;
		Me->GetCharacterMovement()->bOrientRotationToMovement = true; // off while facing a foe or diving; the player taking over needs it
	}
	Super::OnUnPossess();
}

void ASoccerAIController::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	ASoccerCharacter* Me = Cast<ASoccerCharacter>(GetPawn());
	if (!Me)
	{
		return;
	}
	// Teleported (kickoff), knocked down or frozen for a foul: forget the old run, or it sets off the wrong way afterwards and turns back.
	if (Me->IsDowned() || Me->GetCharacterMovement()->MovementMode == MOVE_None
		|| FVector::DistSquared2D(Me->GetActorLocation(), LastLocation) > FMath::Square(200.f))
	{
		ResetSteering();
	}
	LastLocation = Me->GetActorLocation();
	// Free kick: USoccerSetPieceComponent walks everyone to his place and keeps him there until the kick.
	if (const ASoccerGameMode* Mode = GetWorld()->GetAuthGameMode<ASoccerGameMode>(); Mode && Mode->SetPiece->IsDriving())
	{
		ResetSteering();
		return;
	}
	if (Me->IsDowned()) // a downed player lies still until the get-up (SEN-112)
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
	if (!bWantedMove)
	{
		SteerDir = FVector::ZeroVector;
	}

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
		&& FVector::Dist2D(Carrier->GetActorLocation(), Me.GetActorLocation()) <= TackleRange * (State == EAIState::Tackle ? 1.3f : 1.f); // a gap here too: no flicker at the edge

	if (bPlaying && Me.FormationRole != EFormationRole::Keeper)
	{
		const FVector BallLoc = Ball->GetActorLocation();
		// SEN-184: whoever is already on the ball counts as 30% closer (its cover 10%), so two men at the same distance don't swap roles every decision.
		auto ChaseDist = [&BallLoc](const ASoccerCharacter& Who, EAIState Now)
		{
			const float Edge = Now == EAIState::ChaseBall || Now == EAIState::Tackle ? 0.5f : (Now == EAIState::Cover ? 0.8f : 1.f); // squared
			return FVector::DistSquared2D(Who.GetActorLocation(), BallLoc) * Edge;
		};
		const float MyDist = ChaseDist(Me, State);
		int32 Ahead = 0; // team-mates who rank closer to the ball than me
		for (const TWeakObjectPtr<ASoccerCharacter>& Mate : Mates)
		{
			// Only AI-run outfielders compete: the keeper stays home and a player-run mate chases by hand.
			const ASoccerAIController* MateAI = Mate.IsValid() ? Cast<ASoccerAIController>(Mate->GetController()) : nullptr;
			if (MateAI && !Mate->IsDowned() && Mate->FormationRole != EFormationRole::Keeper
				&& !WinsChase(MyDist, Me.GetName(), ChaseDist(*Mate, MateAI->State), Mate->GetName()))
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

void ASoccerAIController::SteerTo(ASoccerCharacter& Me, FVector Target, bool bAskSprint, float StopRadius, float EdgeMargin, const ASoccerCharacter* Ignore)
{
	// Stay EdgeMargin inside the lines (not in the net); a chaser uses a negative margin to reach a ball that left the pitch.
	Target.X = FMath::Clamp(Target.X, -SoccerPitch::HalfLength + EdgeMargin, SoccerPitch::HalfLength - EdgeMargin);
	Target.Y = FMath::Clamp(Target.Y, -SoccerPitch::HalfWidth + EdgeMargin, SoccerPitch::HalfWidth - EdgeMargin);
	FVector Delta = Target - Me.GetActorLocation();
	Delta.Z = 0.f;
	const float Dist = Delta.Size();
	const float Now = GetWorld()->GetTimeSeconds();
	// A shot does not wait for the keeper: he starts at once, and nearer, as his whole goal is shorter than the outfielders' sprint distance.
	const bool bWants = (State == EAIState::Keeper && bAskSprint && Dist > 400.f) || WantsSprint(bSprint, bAskSprint, Dist, Now - SprintSince);
	if (bWants != bSprint)
	{
		bSprint = !bSprint;
		SprintSince = Now;
	}
	Me.SetSprinting(bSprint);
	bArrived = Dist <= StopRadius * (!bArrived ? 1.f : (State == EAIState::Keeper ? 2.f : 3.5f)); // the keeper has to stay in line with the ball
	if (bArrived || Dist < KINDA_SMALL_NUMBER)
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
	// SEN-184: ease into a new direction, so an avoidance side or a role that changes its mind does not whip the body round and back.
	SteerDir = SteerDir.IsNearlyZero() || SteerSmoothing <= 0.f || State == EAIState::Keeper ? Dir
		: FMath::Lerp(SteerDir, Dir, 1.f - FMath::Exp(-SteerSmoothing * GetWorld()->GetDeltaSeconds()));
	Me.AddMovementInput(SteerDir, FMath::Clamp(Dist / 200.f, 0.3f, 1.f)); // ease in so it doesn't overshoot its spot
}

void ASoccerAIController::SteerToSpot(ASoccerCharacter& Me, const FVector& Spot, bool bMayRun, float StopRadius)
{
	// Spots jump when possession, the marked man or a role changes. Slide to the new one instead, so the run bends rather than snaps.
	const FVector Wanted = SpreadFromMates(Me, Spot);
	const float Now = GetWorld()->GetTimeSeconds();
	// Not for a support run: its spot already moves smoothly with the carrier, and lagging behind it leaves nobody ahead to pass to.
	SmoothSpot = State == EAIState::Support || Now - SpotTime > 0.5f ? Wanted : FMath::VInterpTo(SmoothSpot, Wanted, GetWorld()->GetDeltaSeconds(), 3.f);
	SpotTime = Now;
	// Jog into position; only a long way out of it is worth a sprint, and a sprint under way is finished.
	// A support run always sprints: the carrier only passes to someone ahead of him.
	const bool bRun = bMayRun && (State == EAIState::Support || FVector::Dist2D(SmoothSpot, Me.GetActorLocation()) > 1600.f);
	SteerTo(Me, SmoothSpot, bSprint || bRun, StopRadius);
}

void ASoccerAIController::ChaseBall(ASoccerCharacter& Me)
{
	if (!Ball.IsValid())
	{
		return;
	}
	// Chase the man, not the ball bouncing between his feet. Just won it myself: keep running at the ball until the next decision.
	const ASoccerCharacter* Dribbler = Ball->Dribbler != &Me ? Ball->Dribbler.Get() : nullptr;
	const FVector From = Dribbler ? Dribbler->GetActorLocation() : Ball->GetActorLocation();
	const FVector Velocity = Dribbler ? Dribbler->GetVelocity() : (Ball->Mesh ? Ball->Mesh->GetPhysicsLinearVelocity() : FVector::ZeroVector);
	SteerTo(Me, From + Velocity * FVector(0.25f, 0.25f, 0.f), true, 0.f, -300.f);
}

void ASoccerAIController::Act(ASoccerCharacter& Me)
{
	if (bDiveLocked && GetWorld()->GetTimeSeconds() >= DiveBusyUntil)
	{
		bDiveLocked = false; // here and not in ActKeeper, so a keeper that left the Keeper state mid-dive still turns freely again
	}
	// ActTackle turns the body itself; everywhere else it follows the movement. Never both, or they fight over it every frame.
	Me.GetCharacterMovement()->bOrientRotationToMovement = !bDiveLocked;
	switch (State)
	{
	case EAIState::ReturnToPosition:
		SteerToSpot(Me, HoldTarget(Me), false, 60.f);
		break;
	case EAIState::ChaseBall:
		ChaseBall(Me);
		break;
	case EAIState::Support:
		if (Carrier.IsValid())
		{
			// Ahead of the carrier in my own lane, but never camped on the goal line.
			const float Ahead = FMath::Min((Carrier->GetActorLocation().X + AttackSign(Me) * SupportAhead) * AttackSign(Me), SoccerPitch::HalfLength - 700.f) * AttackSign(Me);
			SteerToSpot(Me, FVector(Ahead, Me.HomeLocation.Y, 0.f), true, 100.f);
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
			SteerToSpot(Me, Pos + (OwnGoal - Pos).GetSafeNormal2D() * MarkOffset, false, 60.f);
		}
		else
		{
			SteerToSpot(Me, HoldTarget(Me), false, 60.f);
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
			SteerToSpot(Me, Spot, true, 100.f);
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
		ChaseBall(Me); // keep running after it: a frame without input stops the player dead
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

	SteerTo(Me, Goal->GetActorLocation(), FoeDist > (bSprint ? 200.f : 1000.f), 0.f);
}

void ASoccerAIController::ActTackle(ASoccerCharacter& Me)
{
	if (!Carrier.IsValid() || !Ball.IsValid() || Ball->Dribbler != Carrier.Get()) // Carrier can be 0.2 s old: no lunge at a ball already passed away
	{
		DecisionTimer = 0.f;
		ChaseBall(Me);
		return;
	}
	FVector ToFoe = Carrier->GetActorLocation() - Me.GetActorLocation();
	ToFoe.Z = 0.f;
	if (ToFoe.Size() < TackleRange * 1.3f && !ToFoe.IsNearlyZero())
	{
		// Turn to face the man being closed down, so the lunge goes at him and not wherever the last step pointed.
		Me.GetCharacterMovement()->bOrientRotationToMovement = false;
		Me.SetActorRotation(FMath::RInterpTo(Me.GetActorRotation(), ToFoe.Rotation(), GetWorld()->GetDeltaSeconds(), 4.f));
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
