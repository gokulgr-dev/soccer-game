#include "SoccerAIController.h"
#include "SoccerFormation.h"
#include "SoccerKeeper.h"
#include "Replay/SoccerReplay.h"
#include "SoccerBall.h"
#include "SoccerCharacter.h"
#include "SoccerGameMode.h"
#include "SoccerGameState.h"
#include "SoccerGoal.h"
#include "Rules/SoccerSetPieceComponent.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "EngineUtils.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include <cmath>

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
	if (C.bReceiving)
	{
		return EAIState::ChaseBall; // come and meet the pass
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

bool ASoccerAIController::WantsSprint(bool bSprinting, bool bAsked, float Distance, float HeldSeconds, bool bUrgent)
{
	if (HeldSeconds < (bSprinting ? 6.f : (bUrgent ? 0.f : 8.f)))
	{
		return bSprinting;
	}
	return bAsked && Distance > (bSprinting ? 150.f : (bUrgent ? 300.f : 1200.f));
}

FVector ASoccerAIController::BodyWay(const FVector& Run, const FVector& Steer, const FVector& Eyes)
{
	// Nobody runs sideways: above a side-step the chest goes with the run, and only the head (USoccerAnimInstance::ComputeLook) stays on the ball.
	constexpr float SideStep = 230.f;
	FVector Way = FSoccerFootwork::Steer(Run, Steer); // in a curve no further ahead of the legs than they can follow
	if (Run.SizeSquared2D() > FMath::Square(SideStep) && !Way.IsNearlyZero())
	{
		const float Yaw = Run.Rotation().Yaw; // and never so far that the legs cross
		Way = FRotator(0.f, Yaw + FMath::Clamp(FMath::FindDeltaAngleDegrees(Yaw, float(Way.Rotation().Yaw)), -35.f, 35.f), 0.f).Vector();
	}
	if (Eyes.IsNearlyZero())
	{
		return Way;
	}
	const bool bWithRun = FVector::DotProduct(Run.GetSafeNormal2D(), Eyes.GetSafeNormal2D()) > 0.8f;
	return Run.SizeSquared2D() < FMath::Square(SideStep) || bWithRun ? Eyes : Way;
}

float ASoccerAIController::EaseTurn(float Delta, float& Rate, float MaxRate, float Ease, float DeltaSeconds)
{
	// Critically damped: the pull is Ease^2 / 4 per degree, against Ease times the speed.
	Rate += (Ease * Ease * 0.25f * Delta - Ease * Rate) * FMath::Min(DeltaSeconds, 1.f / Ease);
	Rate = FMath::Clamp(Rate, -MaxRate, MaxRate);
	return Rate * DeltaSeconds;
}

float ASoccerAIController::DefensiveLine(float BallProgress, bool bTeamHasBall)
{
	// Up behind the attack with the ball; without it, further off the ball and never past the own half.
	return FMath::Clamp(BallProgress - (bTeamHasBall ? 900.f : 1100.f), -SoccerPitch::HalfLength + 750.f, bTeamHasBall ? 300.f : -300.f);
}

FVector ASoccerAIController::InterceptPoint(const FVector& From, const FVector& Velocity, float Damping, const FVector& Runner, float Speed)
{
	FVector At = From;
	for (float T = 0.f; T <= 1.5f; T += 0.1f)
	{
		At = From + Velocity * FVector(1.f, 1.f, 0.f) * (Damping > 0.f ? (1.f - FMath::Exp(-Damping * T)) / Damping : T);
		if (FVector::Dist2D(Runner, At) <= Speed * T)
		{
			break;
		}
	}
	return At;
}

float ASoccerAIController::LaneGap(const FVector& From, const FVector& To, const TArray<FVector>& Foes)
{
	const FVector A(From.X, From.Y, 0.f), B(To.X, To.Y, 0.f);
	const FVector Start = A + (B - A).GetClampedToMaxSize(200.f);
	float Gap = TNumericLimits<float>::Max();
	for (const FVector& Foe : Foes)
	{
		Gap = FMath::Min(Gap, FMath::PointDistToSegment(FVector(Foe.X, Foe.Y, 0.f), Start, B));
	}
	return Gap;
}

static float NearestDist(const FVector& To, const TArray<FVector>& Places)
{
	float Best = TNumericLimits<float>::Max();
	for (const FVector& Place : Places)
	{
		Best = FMath::Min(Best, FVector::Dist2D(To, Place));
	}
	return Best;
}

bool ASoccerAIController::IsOpen(const FVector& From, const FVector& Mate, const TArray<FVector>& Foes)
{
	const float Dist = FVector::Dist2D(From, Mate);
	return Dist >= 400.f && Dist <= 2600.f && LaneGap(From, Mate, Foes) >= 170.f && NearestDist(Mate, Foes) >= 250.f;
}

FShotChoice ASoccerAIController::ChooseShot(const ASoccerCharacter& Shooter, const FVector& From, const FVector& GoalLine, const FVector* Keeper, const TArray<FVector>& Foes, const FVector& Run, float RunShare, float FoeDist)
{
	// How often an error of Sigma degrees (one standard deviation) stays within Room degrees.
	auto Within = [](float Room, float Sigma) { return 0.5f * (1.f + std::erf(Room / (FMath::Max(Sigma, 0.01f) * UE_SQRT_2))); };
	const ASoccerAIController* Usual = GetDefault<ASoccerAIController>(); // what a keeper can do, as everybody knows it
	FShotChoice Best;
	for (const float Side : { -1.f, 1.f })
	{
		const FVector Corner = GoalLine + FVector(0.f, Side * Shooter.ShotCornerOffset, 0.f), Way = (Corner - From) * FVector(1.f, 1.f, 0.f);
		const float Dist = FMath::Max(Way.Size(), 1.f);
		if (Dist > 800.f && LaneGap(From, Corner, Foes) < 100.f)
		{
			continue;
		}
		// Room beside the aim, to the near post and to the far one.
		auto Room = [&](float Post)
		{
			const FVector To = GoalLine + FVector(0.f, Post * (SoccerPitch::GoalHalfWidth - ASoccerGoal::BallRadius), 0.f) - From;
			return FMath::Abs(FMath::FindDeltaAngleDegrees(float(Way.Rotation().Yaw), float(To.Rotation().Yaw)));
		};
		const float Near = Room(Side), Far = Room(-Side);
		for (const float Charge : { 0.4f, 0.6f, 0.8f, 1.f })
		{
			const float Error = Shooter.ShotError.Degrees(Charge, RunShare, Run, Way, FoeDist);
			const float Above = SoccerPitch::GoalHeight - ASoccerGoal::BallRadius - FMath::Lerp(Shooter.ShotHeightRange.X, Shooter.ShotHeightRange.Y, Charge);
			float Chance = FMath::Max(Within(Near, Error) + Within(Far, Error) - 1.f, 0.f) * Within(FMath::RadiansToDegrees(FMath::Atan2(Above, Dist)), Error);
			const FVector Dir = Way / Dist, ToKeeper = Keeper ? (*Keeper - From) * FVector(1.f, 1.f, 0.f) : FVector::ZeroVector;
			if (const float Ahead = ToKeeper | Dir; Ahead > 0.f) // else there is none, or he is beaten
			{
				// How far the ball stays out of his reach: where it passes him, and at the line, for he dives back as far as that. A guess: at the edge of his reach it is one in two.
				const float Speed = FMath::Lerp(Shooter.ShotSpeedRange.X, Shooter.ShotSpeedRange.Y, Charge);
				auto Spare = [&](float Gap, float Flight) { return FMath::Abs(Gap) - Usual->ArmReach - Usual->MaxDivePace * FMath::Max(Flight / Speed - Usual->ReactionTime, 0.f); };
				const float Beats = FMath::Min(Spare(FVector::CrossProduct(Dir, ToKeeper).Z, Ahead), Spare(Corner.Y - Keeper->Y, Dist));
				Chance *= FMath::Clamp(0.5f + Beats / 400.f, 0.05f, 0.95f);
			}
			if (Chance > Best.Chance)
			{
				Best = { FVector(0.f, Side * Shooter.ShotCornerOffset, 0.f), Charge, Chance }; // straight across the goal: the same corner from wherever the foot meets the ball
			}
		}
	}
	return Best;
}

int32 ASoccerAIController::ChoosePass(const FVector& From, float AttackSign, const TArray<FVector>& Mates, const TArray<FVector>& Foes, float MinGain)
{
	int32 Best = INDEX_NONE;
	float BestScore = -TNumericLimits<float>::Max();
	for (int32 i = 0; i < Mates.Num(); ++i)
	{
		const float Gain = (Mates[i].X - From.X) * AttackSign;
		const float Gap = LaneGap(From, Mates[i], Foes);
		const float Room = NearestDist(Mates[i], Foes);
		if (Gain < MinGain || !IsOpen(From, Mates[i], Foes))
		{
			continue;
		}
		const float Score = FMath::Min(Gain, 1500.f) + 0.5f * FMath::Min(Room, 800.f) + 0.5f * FMath::Min(Gap, 400.f);
		if (Score > BestScore)
		{
			BestScore = Score;
			Best = i;
		}
	}
	return Best;
}

int32 ASoccerAIController::ChooseSupportSpot(const FVector& Carrier, const TArray<FVector>& Spots, const TArray<FVector>& Foes, const TArray<FVector>& Mates, int32 Current)
{
	int32 Best = INDEX_NONE;
	float BestScore = -TNumericLimits<float>::Max();
	for (int32 i = 0; i < Spots.Num(); ++i)
	{
		const float Score = FMath::Min(NearestDist(Spots[i], Foes), 600.f) + FMath::Min(LaneGap(Carrier, Spots[i], Foes), 400.f)
			+ FMath::Min(NearestDist(Spots[i], Mates), 900.f) + (i == Current ? 200.f : 0.f);
		if (Score > BestScore)
		{
			BestScore = Score;
			Best = i;
		}
	}
	return Best;
}

int32 ASoccerAIController::ChooseMark(const FVector& Slot, const TArray<FVector>& Others, const TArray<FVector>& Foes)
{
	auto Closest = [&Foes](const FVector& From, int32 Not)
	{
		int32 Best = INDEX_NONE;
		for (int32 i = 0; i < Foes.Num(); ++i)
		{
			if (i != Not && (Best == INDEX_NONE || FVector::DistSquared2D(From, Foes[i]) < FVector::DistSquared2D(From, Foes[Best]))) { Best = i; }
		}
		return Best;
	};
	const int32 Mine = Closest(Slot, INDEX_NONE);
	for (const FVector& Other : Others)
	{
		if (Mine != INDEX_NONE && Closest(Other, INDEX_NONE) == Mine)
		{
			const float D = FVector::DistSquared2D(Slot, Foes[Mine]), OtherD = FVector::DistSquared2D(Other, Foes[Mine]);
			if (OtherD < D || (OtherD == D && Other.Y < Slot.Y))
			{
				return Closest(Slot, Mine); // shortcut: right for two defenders; a back three needs a real assignment
			}
		}
	}
	return Mine;
}

TArray<FVector> ASoccerAIController::Places(const TArray<TWeakObjectPtr<ASoccerCharacter>>& Who, bool bKeepers)
{
	TArray<FVector> Out;
	for (const TWeakObjectPtr<ASoccerCharacter>& One : Who)
	{
		if (One.IsValid() && !One->IsDowned() && (bKeepers || One->FormationRole != EFormationRole::Keeper))
		{
			Out.Add(One->GetActorLocation());
		}
	}
	return Out;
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
	TurnSpeed = 0.f;
	SpotTime = SprintSince = -10.f;
	bSprint = bArrived = bFaceBall = bSaving = bKeeperMoving = false;
	SupportSpot = INDEX_NONE;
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
	if (const ASoccerGameMode* Mode = GetWorld()->GetAuthGameMode<ASoccerGameMode>(); Mode && Mode->SetPiece->Holds(*Me))
	{
		DropGuard();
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
	if (State != EAIState::Keeper && bPlaying)
	{
		TurnBody(*Me);
	}
	if (!bWantedMove)
	{
		SteerDir = FVector::ZeroVector;
	}

	// Stuck breaker: it wanted to move but stood still (pinned against a player, wedged at the ball). Sidestep for a moment.
	const float Now = GetWorld()->GetTimeSeconds();
	const bool bBusy = bSaving || Me->IsTackling() || Me->GetVelocity().SizeSquared2D() > FMath::Square(40.f);
	StuckTime = bWantedMove && !bBusy ? StuckTime + DeltaSeconds : 0.f;
	if (StuckTime > 0.6f)
	{
		StuckTime = 0.f;
		NudgeUntil = Now + 0.7f;
		const FVector Fwd = Me->GetActorForwardVector();
		NudgeDir = FVector(-Fwd.Y, Fwd.X, 0.f) * (FMath::RandBool() ? 1.f : -1.f);
	}
	if (Now < NudgeUntil && Me->GetVelocity().Size2D() < 150.f) // free again: no second push against his run
	{
		Me->AddMovementInput(NudgeDir, 0.5f); // a side-step, not a jump aside
	}
}

void ASoccerAIController::TurnBody(ASoccerCharacter& Me)
{
	UCharacterMovementComponent* Move = Me.GetCharacterMovement();
	if (Me.IsKickPending() || Me.IsTackling() || Me.IsTurning() || Me.IsPlayingRootMotion() || Move->MovementMode == MOVE_None)
	{
		TurnSpeed = 0.f; // a kick turns the player into the ball itself, and a slide keeps the way it set off
		return;
	}
	Move->bOrientRotationToMovement = false;
	FVector Eyes = FVector::ZeroVector;
	const FVector At = Me.GetActorLocation();
	if (State == EAIState::Tackle && Carrier.IsValid() && FVector::Dist2D(Carrier->GetActorLocation(), At) < TackleRange * 1.3f)
	{
		Eyes = Carrier->GetActorLocation() - At; // so the lunge goes at him and not wherever the last step pointed
	}
	else if ((bFaceBall || !bWantedMove) && Ball.IsValid() && FVector::Dist2D(Ball->GetActorLocation(), At) > 100.f)
	{
		Eyes = Ball->GetActorLocation() - At;
	}
	const FVector Look = BodyWay(Me.GetVelocity(), SteerDir, Eyes);
	const float Yaw = Me.GetActorRotation().Yaw;
	const float Delta = Look.IsNearlyZero() ? 0.f : FMath::FindDeltaAngleDegrees(Yaw, Look.Rotation().Yaw);
	Me.SetActorRotation(FRotator(0.f, Yaw + EaseTurn(Delta, TurnSpeed, TurnRate, TurnEase, GetWorld()->GetDeltaSeconds()), 0.f));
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
	Lead = Carrier.IsValid() && Carrier->Team == Me.Team ? Carrier : nullptr;
	if (ASoccerCharacter* To = Ball.IsValid() ? Ball->GetReceiver() : nullptr; To && To->Team == Me.Team)
	{
		Lead = To; // our pass is on its way: still our ball, so nobody drops his run to chase it but the man it is meant for
	}

	FAIContext C;
	C.bPlaying = bPlaying;
	C.Role = Me.FormationRole;
	C.bHasBall = Carrier.Get() == &Me;
	C.bTeamHasBall = Lead.IsValid();
	C.bReceiving = !Carrier.IsValid() && Lead.Get() == &Me;
	const bool bInHands = Ball.IsValid() && Ball->IsHeld(); // nobody to press: they fall back and wait for the throw
	C.bFoeCarrierInTackleRange = !bInHands && Carrier.IsValid() && Carrier->Team != Me.Team
		&& FVector::Dist2D(Carrier->GetActorLocation(), Me.GetActorLocation()) <= TackleRange * (State == EAIState::Tackle ? 1.3f : 1.f); // a gap here too: no flicker at the edge

	if (bPlaying && !bInHands && Me.FormationRole != EFormationRole::Keeper)
	{
		FVector BallLoc = Ball->GetActorLocation();
		if (Carrier.IsValid() && Carrier->Team != Me.Team)
		{
			// Rank by who can get in front of him, not by who is closest to his heels.
			BallLoc += (FVector(-AttackSign(Me) * SoccerPitch::HalfLength, 0.f, 0.f) - BallLoc).GetSafeNormal2D() * PressAhead;
		}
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

	if (C.bHasBall && State != EAIState::Carry)
	{
		CarrySince = GetWorld()->GetTimeSeconds();
		CarryAngle = 0.f;
	}
	State = ChooseState(C);
}

FVector ASoccerAIController::HoldTarget(const ASoccerCharacter& Me) const
{
	// While playing, slide the formation part of the way toward the ball so the team moves as one block, not onto the ball.
	if (bPlaying && Ball.IsValid())
	{
		// The block steps up further when its team has the ball. Y too (half as much): it shifts toward the ball side instead of standing in fixed lanes.
		const bool bAttacking = Lead.IsValid();
		const float Pull = HoldBallPull * (bAttacking ? 1.7f : 1.f);
		const FVector ToBall = Ball->GetActorLocation() - Me.HomeLocation;
		FVector Spot = Me.HomeLocation + FVector(ToBall.X * Pull, ToBall.Y * Pull * 0.5f, 0.f);
		// Both defenders on one line, behind the play: a safe pass back when attacking. Forwards stop short of the box.
		const float Sign = AttackSign(Me);
		Spot.X = Sign * (Me.FormationRole == EFormationRole::Defender ? DefensiveLine(Ball->GetActorLocation().X * Sign, bAttacking)
			: FMath::Min(Spot.X * Sign, SoccerPitch::HalfLength - 700.f));
		return Spot;
	}
	return Me.HomeLocation;
}

FVector ASoccerAIController::MarkTarget(const ASoccerCharacter& Me) const
{
	TArray<FVector> Markers;
	for (const TWeakObjectPtr<ASoccerCharacter>& Mate : Mates)
	{
		const ASoccerAIController* MateAI = Mate.IsValid() && !Mate->IsDowned() ? Cast<ASoccerAIController>(Mate->GetController()) : nullptr;
		if (MateAI && MateAI->State == EAIState::Mark)
		{
			Markers.Add(Mate->HomeLocation);
		}
	}
	const TArray<FVector> FoesAt = Places(Foes, false); // on their feet, keeper left out
	const int32 Man = ChooseMark(Me.HomeLocation, Markers, FoesAt);
	FVector Spot = HoldTarget(Me);
	if (FoesAt.IsValidIndex(Man))
	{
		const float Sign = AttackSign(Me);
		const FVector OwnGoal(-Sign * SoccerPitch::HalfLength, 0.f, 0.f);
		const FVector Pos = FoesAt[Man];
		const FVector GoalSide = Pos + (OwnGoal - Pos).GetSafeNormal2D() * MarkOffset;
		// Goal-side of him, but hold the line rather than follow him up the pitch.
		Spot = FVector(FMath::Min(GoalSide.X * Sign, Spot.X * Sign) * Sign, GoalSide.Y, 0.f);
	}
	return Spot;
}

FVector ASoccerAIController::SupportTarget(const ASoccerCharacter& Me)
{
	const FVector From = Lead->GetActorLocation();
	const float Sign = AttackSign(Me);
	const float Side = Me.HomeLocation.Y >= 0.f ? 1.f : -1.f;
	TArray<FVector> Spots;
	for (const float Ahead : { -500.f, 0.f, 500.f })
	{
		for (const float Wide : { 350.f, 800.f, 1300.f })
		{
			// Ahead of the carrier on my own side of the pitch, but never camped on the goal line.
			Spots.Add(FVector(FMath::Min(From.X * Sign + SupportAhead + Ahead, SoccerPitch::HalfLength - 900.f + Ahead * 0.5f) * Sign, Side * Wide, 0.f));
		}
	}
	const float Now = GetWorld()->GetTimeSeconds();
	if (!Spots.IsValidIndex(SupportSpot) || Now >= NextSupportLook)
	{
		NextSupportLook = Now + SupportRunSeconds * FMath::FRandRange(0.7f, 1.3f);
		SupportSpot = ChooseSupportSpot(From, Spots, Places(Foes, false), Places(Mates, false), SupportSpot);
	}
	return Spots[SupportSpot];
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
	// Save some breath: a player who runs himself empty drops to a jog and back every few seconds.
	const bool bUrgent = State == EAIState::ChaseBall; // going for the ball himself
	if (bSprint && !Me.IsSprinting())
	{
		bSprint = false; // out of breath, or a tackle ended it: he settles into a jog instead of starting again at the first breath
		SprintSince = Now;
	}
	bAskSprint &= Me.Stamina > Me.MaxStamina * (bSprint ? 0.1f : (State == EAIState::Keeper ? 0.3f : (bUrgent ? 0.7f : 0.9f))); // a keeper has to have it in him when the shot comes
	// A shot does not wait for the keeper: he starts at once, and nearer, as his whole goal is shorter than the outfielders' sprint distance.
	const bool bWants = (State == EAIState::Keeper && bAskSprint && Dist > 400.f) || WantsSprint(bSprint, bAskSprint, Dist, Now - SprintSince, bUrgent);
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
	Me.AddMovementInput(SteerDir, FMath::Clamp(Dist / 200.f, 0.3f, bFaceBall ? 0.5f : 1.f)); // ease in so it doesn't overshoot its spot; side-steps are slower than a run
}

void ASoccerAIController::SteerToSpot(ASoccerCharacter& Me, const FVector& Spot, bool bMayRun, float StopRadius)
{
	// Spots jump when possession, the marked man or a role changes. Slide to the new one instead, so the run bends rather than snaps.
	const FVector Wanted = SpreadFromMates(Me, Spot);
	const float Now = GetWorld()->GetTimeSeconds();
	// Nobody stands rooted to a spot: every couple of seconds he takes a few steps to another place round it.
	if (Now >= NextShuffle)
	{
		NextShuffle = Now + FMath::FRandRange(1.6f, 3.f);
		Shuffle = Shuffle.IsNearlyZero() ? FVector(ShuffleRadius, 0.f, 0.f).RotateAngleAxis(FMath::FRandRange(0.f, 360.f), FVector::UpVector)
			: Shuffle.RotateAngleAxis(FMath::FRandRange(100.f, 260.f), FVector::UpVector);
		bArrived = false;
	}
	// Not for a support run: its spot already moves smoothly with the carrier, and lagging behind it leaves nobody ahead to pass to.
	SmoothSpot = State == EAIState::Support || Now - SpotTime > 0.5f ? Wanted : FMath::VInterpTo(SmoothSpot, Wanted, GetWorld()->GetDeltaSeconds(), 3.f);
	SpotTime = Now;
	// Jog into position; only a long way out of it is worth a sprint, and a sprint under way is finished.
	const bool bRun = bMayRun && FVector::Dist2D(SmoothSpot, Me.GetActorLocation()) > 1600.f;
	const FVector Stand = SmoothSpot + Shuffle;
	// Near his place he keeps his eyes on the ball and side-steps; further off he turns and runs.
	const FVector ToBall = Ball.IsValid() ? Ball->GetActorLocation() - Me.GetActorLocation() : FVector::ZeroVector;
	bFaceBall = !bSprint && ToBall.Size2D() > 100.f && FVector::Dist2D(Stand, Me.GetActorLocation()) < (bFaceBall ? 450.f : 300.f);
	SteerTo(Me, Stand, bSprint || bRun, StopRadius);
}

void ASoccerAIController::ChaseBall(ASoccerCharacter& Me)
{
	if (!Ball.IsValid())
	{
		return;
	}
	// Chase the man, not the ball bouncing between his feet. Just won it myself: keep running at the ball until the next decision.
	const ASoccerCharacter* Dribbler = Ball->Dribbler != &Me ? Ball->Dribbler.Get() : nullptr;
	// Run to where he, or the ball, will be: not after it.
	const FVector At = Me.GetActorLocation();
	const float Speed = Me.IsSprinting() ? Me.SprintSpeed : Me.RunSpeed; // what he does now, so he does not aim at a point he cannot reach in time
	FVector Target = Dribbler ? InterceptPoint(Dribbler->GetActorLocation(), Dribbler->GetVelocity(), 0.f, At, Speed)
		: InterceptPoint(Ball->GetActorLocation(), Ball->Mesh ? Ball->Mesh->GetPhysicsLinearVelocity() : FVector::ZeroVector, Ball->Mesh ? Ball->Mesh->GetLinearDamping() : 0.f, At, Speed);
	if (Dribbler && Dribbler->Team != Me.Team)
	{
		Target += (FVector(-AttackSign(Me) * SoccerPitch::HalfLength, 0.f, 0.f) - Target).GetSafeNormal2D() * 110.f; // get in front of him
	}
	SteerTo(Me, Target, true, 0.f, -300.f);
}

void ASoccerAIController::Act(ASoccerCharacter& Me)
{
	bSaving &= GetWorld()->GetTimeSeconds() < SaveEnds; // here and not in ActKeeper, so a keeper who left the Keeper state in mid-dive is free again too
	// Only between plays does he turn with his movement: the keeper watches the ball (FaceTo), and TurnBody sees to everyone else.
	Me.GetCharacterMovement()->bOrientRotationToMovement = State != EAIState::Keeper && !bSaving;
	if (State != EAIState::Keeper && ReadyMontage.IsValid())
	{
		SetReady(Me, false);
	}
	if (const FVector Wrong = Me.GetWrongWay(); !Wrong.IsZero() && State != EAIState::Keeper && !Me.HasBall())
	{
		SteerTo(Me, Me.GetActorLocation() + Wrong * 250.f, false, 0.f); // sold a dummy
		return;
	}
	bFaceBall &= State == EAIState::ReturnToPosition || State == EAIState::Support || State == EAIState::Mark || State == EAIState::Cover;
	switch (State)
	{
	case EAIState::ReturnToPosition:
		SteerToSpot(Me, HoldTarget(Me), false, 60.f);
		break;
	case EAIState::ChaseBall:
		ChaseBall(Me);
		break;
	case EAIState::Support:
		if (Lead.IsValid())
		{
			SteerToSpot(Me, SupportTarget(Me), true, 100.f);
		}
		break;
	case EAIState::Mark:
		SteerToSpot(Me, MarkTarget(Me), false, 60.f);
		break;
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

	const FVector At = Me.GetActorLocation();
	const TArray<FVector> FoesAt = Places(Foes, false);
	const float FoeDist = NearestDist(At, FoesAt);
	const float Now = GetWorld()->GetTimeSeconds();
	ASoccerGameMode* Mode = GetWorld()->GetAuthGameMode<ASoccerGameMode>();
	const float SinceKickoff = Mode ? Now - Mode->LastKickoffTime : BuildUpSeconds;
	const float Sign = AttackSign(Me);
	const bool bThrough = !FoesAt.ContainsByPredicate([&](const FVector& Foe) { return Foe.X * Sign > At.X * Sign; }); // only the keeper left
	const bool bBuildUp = Mode && Mode->bBuildUp && SinceKickoff < BuildUpSeconds && !bThrough && At.X * Sign < SoccerPitch::HalfLength / 3.f;

	if (Mode && Mode->KickoffTaker == &Me)
	{
		// The first touch of a kickoff is a pass to the man beside the ball.
		const TArray<FVector> MatesAt = Places(Mates, false);
		int32 Partner = INDEX_NONE;
		for (int32 i = 0; i < MatesAt.Num(); ++i)
		{
			Partner = Partner == INDEX_NONE || FVector::DistSquared2D(At, MatesAt[i]) < FVector::DistSquared2D(At, MatesAt[Partner]) ? i : Partner;
		}
		if (SinceKickoff < 0.3f || Me.IsKickPending() || !MatesAt.IsValidIndex(Partner) || Me.Pass(MatesAt[Partner] - At))
		{
			return;
		}
	}

	// A shot needs room to swing: not with an opponent at his feet, unless the goal is right there.
	// It is judged to the goal line. He runs at the actor, a metre behind it, so he carries on into the goal.
	const FVector GoalLine = Goal->GetGoalTransform().GetLocation(), ShotDir = (GoalLine - At).GetSafeNormal2D();
	const float ShotDist = FVector::Dist2D(GoalLine, At);
	const bool bPressed = FoeDist <= PressRadius, bLongOnBall = Now - CarrySince > MaxCarrySeconds;
	if (!bBuildUp && ShotDist <= ShootRange && (FoeDist > 120.f || ShotDist < 600.f) && FVector::DotProduct(Me.GetActorForwardVector(), ShotDir) > 0.7f && !Me.IsKickPending())
	{
		const TWeakObjectPtr<ASoccerCharacter>* InGoal = Foes.FindByPredicate([](const TWeakObjectPtr<ASoccerCharacter>& Foe) { return Foe.IsValid() && Foe->FormationRole == EFormationRole::Keeper && !Foe->IsDowned(); });
		const FVector KeeperAt = InGoal ? (*InGoal)->GetActorLocation() : FVector::ZeroVector, Run = Me.GetVelocity();
		const FShotChoice Shot = ChooseShot(Me, Ball->GetActorLocation(), GoalLine, InGoal ? &KeeperAt : nullptr, FoesAt, Run.Size2D() > 150.f ? Run : Me.GetActorForwardVector(),
			Run.Size2D() / FMath::Max(Me.SprintSpeed, 1.f), NearestDist(At, Places(Foes, true)));
		if (Shot.Chance > 0.f && Shot.Chance >= (bPressed || bLongOnBall || ShotDist < 600.f ? PressedShotChance : ShotChance) && Me.Shoot(Shot.Charge, Shot.Aim))
		{
			UE_LOG(LogTemp, Display, TEXT("AI shot: %s gives it %.2f at power %.1f from %.0f cm, %s"), *Me.GetName(), Shot.Chance, Shot.Charge, ShotDist, bPressed ? TEXT("pressed") : bLongOnBall ? TEXT("long on the ball") : TEXT("free"));
			return;
		}
	}

	// A man in front of him: now and then he takes him on.
	if (!bBuildUp && Now >= NextSkill && !Me.IsKickPending())
	{
		for (const FVector& Foe : FoesAt)
		{
			if (SoccerSkill::Fools(At, Me.GetActorForwardVector(), Foe) && FVector::Dist2D(Foe, At) < 300.f)
			{
				NextSkill = Now + FMath::FRandRange(3.f, 7.f);
				if (FMath::FRand() < SkillChance)
				{
					// Past him on the side he is not on; with no room that way, back out of it.
					const float Side = FVector::CrossProduct(Me.GetActorForwardVector(), Foe - At).Z > 0.f ? -1.f : 1.f;
					const FVector End = At + Me.GetActorForwardVector().RotateAngleAxis(42.f * Side, FVector::UpVector) * 500.f;
					const bool bRoom = FMath::Abs(End.Y) < SoccerPitch::HalfWidth - 120.f && FMath::Abs(End.X) < SoccerPitch::HalfLength - 60.f;
					if (Me.TrySkill(!bRoom ? ESoccerSkill::DragBack : (FMath::RandBool() ? ESoccerSkill::StepOver : ESoccerSkill::BallRoll), Side)) { return; }
				}
				break;
			}
		}
	}

	// Closed down: any open man, a little behind if need be. Free but on the ball for a while: only a pass that gains ground.
	if (bPressed || bLongOnBall)
	{
		const TArray<FVector> MatesAt = Places(Mates, false);
		const int32 To = ChoosePass(At, Sign, MatesAt, FoesAt, bPressed || bBuildUp ? -900.f : 400.f);
		if (MatesAt.IsValidIndex(To) && Me.Pass(MatesAt[To] - At))
		{
			return;
		}
	}

	SteerTo(Me, At + CarryDirection(Me, Dir, bBuildUp) * FMath::Max(GoalDist, 300.f), !bBuildUp && (bThrough || FoeDist > (bSprint ? 200.f : 700.f)), 0.f);
}

FVector ASoccerAIController::CarryDirection(const ASoccerCharacter& Me, const FVector& ToGoal, bool bBuildUp)
{
	const float Now = GetWorld()->GetTimeSeconds();
	if (Now >= NextCarryLook)
	{
		NextCarryLook = Now + 0.4f;
		const TArray<FVector> FoesAt = Places(Foes, false);
		const FVector At = Me.GetActorLocation();
		// Building up, stay round halfway: past it, only across the pitch or back.
		const bool bHold = bBuildUp && At.X * AttackSign(Me) > 200.f;
		float Best = -TNumericLimits<float>::Max(), BestAngle = 0.f;
		for (const float Angle : { 0.f, -35.f, 35.f, -70.f, 70.f, -110.f, 110.f })
		{
			const FVector End = At + ToGoal.RotateAngleAxis(Angle, FVector::UpVector) * 700.f;
			const bool bOut = FMath::Abs(End.Y) > SoccerPitch::HalfWidth - 200.f;
			const float Score = FMath::Min(LaneGap(At, End, FoesAt), 350.f) - FMath::Abs(FMath::Abs(Angle) - (bHold ? 100.f : 0.f)) * 3.f
				- (bOut ? 500.f : 0.f) + (Angle == CarryAngle ? 60.f : 0.f);
			if (Score > Best)
			{
				Best = Score;
				BestAngle = Angle;
			}
		}
		CarryAngle = BestAngle;
	}
	return ToGoal.RotateAngleAxis(CarryAngle, FVector::UpVector);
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
	// A lunge carries on the way he is already running; one thrown sideways out of a run snaps.
	const FVector Run = Me.GetVelocity();
	const bool bRunningAtHim = Run.Size2D() < 200.f || FVector::DotProduct(Run.GetSafeNormal2D(), Me.GetActorForwardVector()) > 0.75f;
	FVector Way;
	bool bClean = false; // through his legs it is a foul or a bad tackle: wait for the ball to come free
	if (bRunningAtHim && ToFoe.Size() <= TackleRange && Me.AimTackle(Way, &bClean) && bClean && FVector::DotProduct(Me.GetActorForwardVector(), Way) > 0.77f) // 40 degrees: as far as a slide turns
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
	// A man standing still shields the ball with his body: go round to the side it is on, or no lunge ever reaches it.
	const FVector Side = Carrier->GetVelocity().Size2D() < 100.f ? Ball->GetActorLocation() : OwnGoal;
	const FVector Stand = CarrierLoc + (Side - CarrierLoc).GetSafeNormal2D() * 110.f;
	SteerTo(Me, Stand, true, 40.f, 150.f, Carrier.Get());
}

void ASoccerAIController::ActKeeper(ASoccerCharacter& Me)
{
	if (!Ball.IsValid())
	{
		return;
	}
	const float Now = GetWorld()->GetTimeSeconds();
	const float GoalX = -AttackSign(Me) * SoccerPitch::HalfLength;
	const FVector At = Me.GetActorLocation(), BallLoc = Ball->GetActorLocation();
	const FVector BallVel = Ball->IsHeld() ? FVector::ZeroVector : Ball->Mesh->GetPhysicsLinearVelocity();
	const FVector BallFrom = FVector::Dist(LastBall, BallLoc) < 300.f ? LastBall : BallLoc; // further is a restart, not a flight
	LastBall = BallLoc;

	if (bSaving)
	{
		if (Now < SaveContact)
		{
			FaceTo(Me, SaveFacing, 30.f); // round before the clip has taken him anywhere: his way across was reckoned from there
		}
		else
		{
			TurnSpeed = 0.f;
		}
		ReachForSave(Me, BallFrom, BallLoc, BallVel);
		return; // the clip carries him: no steps until he is back on his feet
	}
	if (Me.HasBall())
	{
		KeeperOnBall(Me, GoalX);
		return;
	}
	HoldUntil = -1.f;

	const bool bFree = !Ball->Dribbler && !Ball->IsLockedOut(&Me);
	const float Damping = Ball->Mesh->GetLinearDamping(), Gravity = -GetWorld()->GetGravityZ();
	const FVector Facing = (BallLoc - At).GetSafeNormal2D(UE_SMALL_NUMBER, Me.GetActorForwardVector());
	const bool bShot = bFree && SoccerKeeper::IsShotOnGoal(BallLoc, BallVel, GoalX, Damping, Gravity, Ball->GetCurl());
	if (!bShot)
	{
		ShotSince = -1.f;
	}
	else if (ShotSince < 0.f)
	{
		ShotSince = Now;
	}

	// 1. A shot, once he has seen it: get across while there is time, then the save.
	if (bShot && Now - ShotSince >= ReactionTime)
	{
		SoccerKeeper::FCrossing Pass = SoccerKeeper::PredictCrossing(BallLoc, BallVel, At, Facing, Damping, Gravity, 2.5f, Ball->GetCurl());
		if (Pass.bCrosses)
		{
			// A dive goes forward too: there the ball comes sooner than where he stands now.
			const float Wide = FMath::Abs(FVector::DotProduct(Pass.Point - At, FVector::CrossProduct(FVector::UpVector, Facing))) - ArmReach;
			const SoccerKeeper::FCrossing Ahead = SoccerKeeper::PredictCrossing(BallLoc, BallVel, At + Facing * SoccerKeeper::DiveAhead(FMath::Max(Wide, 0.f)), Facing, Damping, Gravity, 2.5f, Ball->GetCurl());
			Pass = Ahead.bCrosses ? Ahead : Pass;
			const FVector Aside = (Pass.Point - At) * FVector(1.f, 1.f, 0.f);
			if (StartSave(Me, Pass.Point, Pass.Time))
			{
				return;
			}
			if (Aside.Size() > 15.f)
			{
				SetReady(Me, false);
				SteerTo(Me, At + Aside, true, 10.f, 60.f);
			}
			FaceTo(Me, Facing);
			return;
		}
	}

	// Bending down reaches a step in front of him; only a dive goes further.
	auto InReach = [&](const FVector& Point)
	{
		return FMath::Abs(FVector::DotProduct(Point - At, FVector::CrossProduct(FVector::UpVector, Facing))) > 85.f || FVector::DotProduct(Point - At, Facing) < 100.f;
	};

	// 2. A loose ball that is his: out, and on to it.
	const bool bInBox = SoccerKeeper::IsInBox(BallLoc, GoalX);
	if (bFree && !bShot && bInBox)
	{
		const FVector Meet = InterceptPoint(BallLoc, BallVel, Damping, At, Me.SprintSpeed);
		if (FVector::Dist2D(Meet, At) < NearestDist(Meet, Places(Foes, false)) * 0.9f + 60.f && SoccerKeeper::IsInBox(Meet, GoalX))
		{
			SetReady(Me, false);
			const float Gap = FVector::Dist2D(BallLoc, At);
			const FVector Meets = BallLoc + BallVel * 0.25f;
			if (Gap < 190.f && BallLoc.Z < 200.f && InReach(Meets) && StartSave(Me, Meets, 0.3f))
			{
				return;
			}
			SteerTo(Me, Meet, true, 30.f, 40.f);
			FaceTo(Me, Gap > 500.f ? SteerDir : Facing);
			return;
		}
	}

	// 3. A man through on goal with the ball a step ahead of him: down at his feet.
	const bool bTheirs = Carrier.IsValid() && Carrier->Team != Me.Team && Ball->Dribbler == Carrier.Get();
	const FVector Feet = BallLoc + (bTheirs ? Carrier->GetVelocity() * 0.25f : FVector::ZeroVector);
	if (bTheirs && bInBox && Now >= NextSmother && FVector::Dist2D(BallLoc, At) < 170.f && InReach(Feet))
	{
		NextSmother = Now + 2.f;
		if (StartSave(Me, Feet, 0.3f))
		{
			return;
		}
	}

	// 4. Otherwise he keeps his angle: on the line from the ball to the goal, set when they can shoot, easy when the ball is far away.
	FVector Spot = SoccerKeeper::Spot(BallLoc, GoalX);
	const float BallDist = FVector::Dist2D(BallLoc, FVector(GoalX, 0.f, 0.f));
	if (bTheirs && BallDist < 1300.f && NearestDist(BallLoc, Places(Mates, false)) > 350.f)
	{
		Spot += (BallLoc - Spot) * FVector(0.35f, 0.35f, 0.f); // nobody but him: come out and make the goal small
	}
	const bool bDanger = BallDist < DangerRange && !Lead.IsValid();
	const float Off = FVector::Dist2D(Spot, At);
	bKeeperMoving = Off > (bKeeperMoving ? 25.f : (bDanger ? 45.f : 140.f)); // with the ball far off he does not follow every touch
	SetReady(Me, bDanger && !bKeeperMoving);
	if (bKeeperMoving)
	{
		SteerTo(Me, Spot, bTheirs && Off > 400.f, 15.f, 60.f);
	}
	FaceTo(Me, bKeeperMoving && Off > 600.f && BallDist > 2500.f ? SteerDir : Facing); // a long way back up the pitch: turn and run
}

void ASoccerAIController::FaceTo(ASoccerCharacter& Me, const FVector& Look, float Ease)
{
	const float Yaw = Me.GetActorRotation().Yaw;
	const float Delta = Look.IsNearlyZero() ? 0.f : FMath::FindDeltaAngleDegrees(Yaw, Look.Rotation().Yaw);
	Me.SetActorRotation(FRotator(0.f, Yaw + EaseTurn(Delta, TurnSpeed, TurnRate, Ease > 0.f ? Ease : TurnEase, GetWorld()->GetDeltaSeconds()), 0.f));
}

void ASoccerAIController::SetReady(ASoccerCharacter& Me, bool bWanted)
{
	static const FName Slot(TEXT("DefaultSlot")); // under every full-body clip, over the legs of the walk
	UAnimInstance* Anim = Me.GetBodyMesh()->GetAnimInstance();
	if (!Anim || !Me.KeeperReadyAnim)
	{
		return;
	}
	const UAnimMontage* Active = ReadyMontage.Get();
	const bool bOn = Active && Anim->Montage_IsPlaying(Active);
	if (bWanted && !bOn && !Anim->IsAnyMontagePlaying())
	{
		ReadyMontage = Anim->PlaySlotAnimationAsDynamicMontage(Me.KeeperReadyAnim, Slot, 0.25f, 0.25f, 1.f, 50);
	}
	else if (!bWanted && bOn)
	{
		Anim->Montage_Stop(0.25f, Active);
	}
}

void ASoccerAIController::DropGuard()
{
	if (ASoccerCharacter* Me = ReadyMontage.IsValid() ? Cast<ASoccerCharacter>(GetPawn()) : nullptr)
	{
		SetReady(*Me, false);
	}
}

bool ASoccerAIController::StartSave(ASoccerCharacter& Me, const FVector& Point, float Time)
{
	const float Now = GetWorld()->GetTimeSeconds();
	const FVector Off = Point - Me.GetActorLocation();
	// Left and right as seen by a man looking at the ball, which is where he turns to.
	const FVector Facing = (Ball->GetActorLocation() - Me.GetActorLocation()).GetSafeNormal2D(UE_SMALL_NUMBER, Me.GetActorForwardVector());
	if (Time > 0.35f && FVector::DotProduct(Facing, Me.GetActorForwardVector()) < 0.7f)
	{
		return false; // his back or shoulder is to it, and there is time to turn first
	}
	const float Lateral = FVector::DotProduct(Off, FVector::CrossProduct(FVector::UpVector, Facing));
	const SoccerKeeper::ESave Save = SoccerKeeper::ChooseSave(Lateral, Point.Z);
	const bool bDive = Save == SoccerKeeper::ESave::DiveLeft || Save == SoccerKeeper::ESave::DiveRight;
	UAnimMontage* Clip = bDive ? (Save == SoccerKeeper::ESave::DiveRight ? Me.DiveRightMontage : Me.DiveLeftMontage)
		: (Save == SoccerKeeper::ESave::Scoop ? Me.ScoopMontage : (Save == SoccerKeeper::ESave::HighCatch && Me.HighCatchMontage ? Me.HighCatchMontage : Me.CatchMontage));
	const float Contact = ASoccerCharacter::GetContactTime(Clip);
	if (Contact <= 0.f || Time > Contact + 0.05f)
	{
		return false; // no clip, or too early: he can still move
	}
	float Rate = 1.f, Start = 0.f;
	ASoccerCharacter::ComputeKickTiming(Contact, FMath::Max(Time, 0.12f), MaxSaveRate, Rate, Start);
	float Travel = ASoccerCharacter::HoldStill;
	SaveFacing = Facing;
	if (bDive)
	{
		// The clip's own travel takes his hands to the ball: stretched or shortened, but no faster than a body can go.
		const float Need = FMath::Clamp(FMath::Abs(Lateral) - ArmReach, 0.f, MaxDivePace * FMath::Max(Time, 0.12f));
		const SoccerKeeper::FDive Dive = SoccerKeeper::AimDive(Me.GetMontageTravel(Clip, Start) - Me.GetMontageTravel(Clip, Contact), Need, MaxDiveStretch);
		Travel = Dive.Scale;
		SaveFacing = Facing.RotateAngleAxis(Dive.Yaw, FVector::UpVector);
	}
	SetReady(Me, false);
	const float Length = Me.PlaySoccerMontage(Clip, Rate, NAME_None, Start, Travel);
	if (Length <= 0.f)
	{
		return false;
	}
	bSaving = true;
	bDived = bDive;
	bTouched = false;
	SaveMiss = 1000.f;
	bMissTold = false;
	SavePoint = Point;
	SaveContact = Now + Time;
	SaveEnds = Now + (Length - Start) / Rate;
	SaveLift = FMath::Clamp(Point.Z - (bDive ? 120.f : 150.f), 0.f, 70.f); // up off his feet for a high one
	TurnSpeed = 0.f;
	UE_LOG(LogTemp, Display, TEXT("Keeper: %s goes for it with %s, %.0f cm aside, %.0f high, in %.2fs (rate %.2f, travel x%.2f)"), *Me.GetName(), *Clip->GetName(), Lateral, Point.Z, Time, Rate, Travel);
	return true;
}

void ASoccerAIController::ReachForSave(ASoccerCharacter& Me, const FVector& BallFrom, const FVector& BallLoc, const FVector& BallVel)
{
	const float Now = GetWorld()->GetTimeSeconds();
	if (bTouched || Ball->IsHeld() || Ball->IsLockedOut(&Me) || Now > SaveContact + 0.3f)
	{
		return;
	}
	// The ball itself once it is near, the place it will come to before that.
	const float Left = SaveContact - Now;
	if (Left > 0.05f && !Ball->Dribbler)
	{
		const SoccerKeeper::FCrossing Pass = SoccerKeeper::PredictCrossing(BallLoc, BallVel, Me.GetActorLocation(), BallLoc - Me.GetActorLocation(), Ball->Mesh->GetLinearDamping(), -GetWorld()->GetGravityZ(), 1.5f, Ball->GetCurl());
		if (Pass.bCrosses)
		{
			SavePoint = Pass.Point;
		}
	}
	const float In = 1.f - FMath::SmoothStep(0.f, 0.3f, Left);
	Me.ReachFor(Left > 0.05f ? SavePoint : BallLoc, In, SaveLift * In);

	// No dice: he has it if the ball comes past his hands, and it bounces off him if it hits his body.
	const USkeletalMeshComponent* Body = Me.GetBodyMesh();
	auto Touches = [&](std::initializer_list<const TCHAR*> Bones, float Size)
	{
		for (const TCHAR* Bone : Bones)
		{
			if (SoccerKeeper::DistanceToPath(Body->GetBoneLocation(Bone), BallFrom, BallLoc) < SoccerPitch::BallRestZ + Size) { return true; }
		}
		return false;
	};
	for (const TCHAR* Bone : { TEXT("hand_l"), TEXT("hand_r") })
	{
		SaveMiss = FMath::Min(SaveMiss, SoccerKeeper::DistanceToPath(Body->GetBoneLocation(Bone), BallFrom, BallLoc) - SoccerPitch::BallRestZ);
	}
	if (Left < -0.08f && !bMissTold)
	{
		bMissTold = true;
		UE_LOG(LogTemp, Display, TEXT("Keeper: %s is late or short, his hands %.0f cm from the ball"), *Me.GetName(), SaveMiss);
	}
	// A ball he can hold only has to come between his hands; to push one away he must touch it.
	const float Aside = FVector::DotProduct(BallLoc - Me.GetActorLocation(), Me.GetActorRightVector());
	const bool bCanHold = SoccerKeeper::CanHold(BallVel.Size(), Aside);
	bool bHands = Touches({ TEXT("hand_l"), TEXT("hand_r") }, bCanHold ? 38.f : 20.f);
	if (!bHands)
	{
		if (!Touches({ TEXT("head"), TEXT("spine_03"), TEXT("pelvis"), TEXT("calf_l"), TEXT("calf_r"), TEXT("foot_l"), TEXT("foot_r") }, 14.f))
		{
			return;
		}
		bHands = bCanHold && FMath::Abs(Aside) < 60.f; // straight into his body, with both arms coming round it: he gathers it
	}
	bTouched = true;
	const float GoalX = -AttackSign(Me) * SoccerPitch::HalfLength;
	const float Lateral = FVector::DotProduct(BallLoc - Me.GetActorLocation(), Me.GetActorRightVector());
	const bool bHeld = bHands && SoccerKeeper::IsInBox(BallLoc, GoalX) && SoccerKeeper::CanHold(BallVel.Size(), Lateral);
	UE_LOG(LogTemp, Display, TEXT("Keeper: %s %s it, %.0f cm/s, %.0f cm aside, %.0f high"), *Me.GetName(), bHeld ? TEXT("holds") : (bHands ? TEXT("parries") : TEXT("blocks")), BallVel.Size(), Lateral, BallLoc.Z);
	if (const ASoccerGameMode* Mode = GetWorld()->GetAuthGameMode<ASoccerGameMode>(); Mode && BallVel.Size() > (bDived ? 700.f : ASoccerBall::ShotSpeed) && Ball->GetLastKicker() && Ball->GetLastKicker()->Team != Me.Team)
	{
		Mode->Replay->MarkMoment(EReplayMoment::Save, &Me, Ball->GetLastKicker()); // before he has it: then nobody has shot it any more
	}
	if (bHeld)
	{
		Ball->HoldBy(&Me);
	}
	else
	{
		Ball->Kick(SoccerKeeper::ParryVelocity(BallVel, BallLoc, GoalX), &Me);
	}
}

void ASoccerAIController::KeeperOnBall(ASoccerCharacter& Me, float GoalX)
{
	const float Now = GetWorld()->GetTimeSeconds();
	const float Sign = AttackSign(Me);
	const FVector At = Me.GetActorLocation(), Upfield(Sign, 0.f, 0.f);
	SetReady(Me, false);
	if (Me.IsKickPending())
	{
		return;
	}
	if (!Ball->IsHeld())
	{
		Me.Pass(Upfield); // at his feet, outside the box: clear it; Pass looks for a team-mate in the way
		return;
	}
	if (HoldUntil < 0.f)
	{
		HoldUntil = Now + FMath::FRandRange(1.3f, 2.2f);
	}
	// Up, a few steps out with his head up, then to a free man.
	const TArray<FVector> MatesAt = Places(Mates, false), FoesAt = Places(Foes, false);
	const int32 Free = ChoosePass(At, Sign, MatesAt, FoesAt, 150.f);
	const FVector Look = MatesAt.IsValidIndex(Free) ? (MatesAt[Free] - At).GetSafeNormal2D() : Upfield;
	if (Now < HoldUntil || (Free == INDEX_NONE && Now < HoldUntil + 2.f))
	{
		const FVector Walk(GoalX + Sign * 480.f, FMath::Clamp(At.Y, -250.f, 250.f), 0.f);
		SteerTo(Me, Walk, false, 60.f);
		FaceTo(Me, Look);
		return;
	}
	Me.Pass(Look);
}
