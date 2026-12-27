#include "Rules/SoccerSetPieceComponent.h"
#include "AI/SoccerFormation.h"
#include "Algo/Count.h"
#include "Animation/AnimInstance.h"
#include "Camera/PlayerCameraManager.h"
#include "Combat/SoccerCombatComponent.h"
#include "Components/DecalComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Confrontation/SoccerConfrontationComponent.h"
#include "EngineUtils.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Kismet/GameplayStatics.h"
#include "Referee/SoccerReferee.h"
#include "Rules/SoccerFoulComponent.h"
#include "SoccerBall.h"
#include "SoccerCharacter.h"
#include "SoccerGameMode.h"
#include "SoccerGameState.h"
#include "SoccerGoal.h"
#include "SoccerPlayerController.h"
#include "UObject/ConstructorHelpers.h"

DEFINE_LOG_CATEGORY_STATIC(LogSoccerSetPiece, Log, All);

namespace
{
	constexpr float WalkSpeed = 160.f;        // cm/s
	constexpr float ManSpacing = 95.f;        // shoulder to shoulder in the wall; closer and ASoccerCharacter's soft separation pushes them apart
	constexpr float ManRadius = 60.f;         // half a body plus the ball's radius (25)
	constexpr float ManHeight = 185.f;
	constexpr float CloseUp = 150.f;          // inside this a player turns to face the ball and side-steps the rest of the way
	constexpr float RunUpTimeout = 3.f;       // s
	constexpr float FlightSeconds = 0.8f;
	constexpr int32 MarkerDots = 9;           // the last one is the ring under the receiver
	const FVector FlatXY(1.f, 1.f, 0.f);

	FVector ClampToPitch(FVector Spot, float Inset)
	{
		Spot.X = FMath::Clamp(Spot.X, -(SoccerPitch::HalfLength - Inset), SoccerPitch::HalfLength - Inset);
		Spot.Y = FMath::Clamp(Spot.Y, -(SoccerPitch::HalfWidth - Inset), SoccerPitch::HalfWidth - Inset);
		return Spot;
	}

	void TurnTo(ASoccerCharacter& Who, const FVector& Look, float DeltaTime, float DegreesPerSecond = 300.f)
	{
		const FVector To = (Look - Who.GetActorLocation()) * FlatXY;
		if (!To.IsNearlyZero(1.f))
		{
			Who.SetActorRotation(FMath::RInterpConstantTo(Who.GetActorRotation(), To.Rotation(), DeltaTime, DegreesPerSecond));
		}
	}

	UAnimInstance* AnimOf(const ASoccerCharacter& Who)
	{
		const USkeletalMeshComponent* Body = Who.GetBodyMesh();
		return Body ? Body->GetAnimInstance() : nullptr;
	}
}

USoccerSetPieceComponent::USoccerSetPieceComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> Ring(TEXT("/Game/Gameplay/M_PlayerRing.M_PlayerRing"));
	MarkerMaterial = Ring.Object;
}

// ---------------------------------------------------------------- pure rules

int32 USoccerSetPieceComponent::ChooseTaker(const FVector& Spot, const TArray<FTakerOption>& Options)
{
	int32 Best = INDEX_NONE;
	float BestScore = TNumericLimits<float>::Max();
	for (int32 i = 0; i < Options.Num(); ++i)
	{
		const float Score = FVector::Dist2D(Options[i].Location, Spot) + (Options[i].bDowned ? 1e5f : 0.f) + (Options[i].bKeeper ? 1e6f : 0.f);
		if (Score < BestScore)
		{
			BestScore = Score;
			Best = i;
		}
	}
	return Best;
}

int32 USoccerSetPieceComponent::WallSize(float GoalDistance, float Range)
{
	return GoalDistance > Range ? 1 : (GoalDistance > 1500.f ? 2 : 3);
}

TArray<FVector> USoccerSetPieceComponent::ComputeWall(const FVector& Spot, const FVector& Goal, int32 Count, float Distance)
{
	const FVector ToGoal = (Goal - Spot) * FlatXY;
	const FVector Dir = ToGoal.GetSafeNormal(UE_SMALL_NUMBER, FVector::ForwardVector);
	FVector Side(-Dir.Y, Dir.X, 0.f);
	const FVector NearPost = Goal + FVector(0.f, NearSide(Spot) * SoccerPitch::GoalHalfWidth, 0.f);
	if (FVector::DotProduct(Side, NearPost - Goal) < 0.f)
	{
		Side = -Side;
	}
	TArray<FVector> Men;
	for (int32 i = 0; i < Count; ++i)
	{
		Men.Add(Spot * FlatXY + Dir * Distance + Side * (20.f + ManSpacing * i));
	}
	// Near a line the whole wall shifts inside together: clamping man by man would stack them on one spot.
	const FVector Limit(SoccerPitch::HalfLength - 40.f, SoccerPitch::HalfWidth - 60.f, 0.f);
	for (int32 Axis = 0; Axis < 2; ++Axis)
	{
		double Over = 0.0, Under = 0.0;
		for (const FVector& Man : Men)
		{
			Over = FMath::Max(Over, Man[Axis] - Limit[Axis]);
			Under = FMath::Max(Under, -Limit[Axis] - Man[Axis]);
		}
		for (FVector& Man : Men)
		{
			Man[Axis] += Under - Over;
		}
	}
	return Men;
}

FVector USoccerSetPieceComponent::ComputeKeeperSpot(const FVector& Spot, const FVector& Goal)
{
	return FVector(Goal.X - FMath::Sign(Goal.X) * 150.f, -NearSide(Spot) * SoccerPitch::GoalHalfWidth * 0.35f, 0.f);
}

FVector USoccerSetPieceComponent::FindFree(const FVector& Want, const FVector& Spot, float FromBall, const TArray<FVector>& Taken)
{
	const FVector Centre = ClampToPitch(Want, 100.f) * FlatXY;
	for (int32 Ring = 0; Ring < 20; ++Ring)
	{
		for (int32 i = 0; i < (Ring ? 16 : 1); ++i)
		{
			const FVector Try = ClampToPitch(Centre + FVector(Ring * 50.f, 0.f, 0.f).RotateAngleAxis(i * 22.5f, FVector::UpVector), 100.f) * FlatXY;
			if (FVector::Dist2D(Try, Spot) >= FromBall && !Taken.ContainsByPredicate([&Try](const FVector& Other) { return FVector::Dist2D(Try, Other) < PlaceGap; }))
			{
				return Try;
			}
		}
	}
	return Centre;
}

FVector USoccerSetPieceComponent::ComputeOwnKeeperSpot(const FVector& Home, const TArray<FVector>& Taken)
{
	const bool bFree = !Taken.ContainsByPredicate([&Home](const FVector& Other) { return FVector::Dist2D(Home, Other) < PlaceGap; });
	return bFree ? Home * FlatXY : FindFree(Home, Home, 0.f, Taken);
}

FVector USoccerSetPieceComponent::ComputePassAim(const FVector& Spot, const FVector& Goal, const TArray<FVector>& Mates, const TArray<FVector>& Foes)
{
	const FVector Dir = ((Goal - Spot) * FlatXY).GetSafeNormal(UE_SMALL_NUMBER, FVector::ForwardVector);
	FVector Aim = Dir;
	float Best = -TNumericLimits<float>::Max();
	for (const FVector& Mate : Mates)
	{
		const FVector To = ((Mate - Spot) * FlatXY).GetSafeNormal(UE_SMALL_NUMBER, Dir);
		if (FVector::DotProduct(To, Dir) < FMath::Cos(FMath::DegreesToRadians(MaxAimOff)))
		{
			continue; // a kick back towards the own goal
		}
		float Room = 700.f;
		for (const FVector& Foe : Foes)
		{
			Room = FMath::Min(Room, FVector::Dist2D(Foe, Mate));
		}
		const float Score = Room + (Mate.X - Spot.X) * FMath::Sign(Goal.X) * 0.6f;
		if (Score > Best)
		{
			Best = Score;
			Aim = To;
		}
	}
	return Aim;
}

void USoccerSetPieceComponent::ComputePlaces(const FVector& Spot, const FVector& Goal, int32 Attackers, int32 Defenders, float WallRange, float WallDistance,
	TArray<FVector> Taken, TArray<FVector>& OutAttack, TArray<FVector>& OutDefence, int32& OutWall)
{
	const FVector ToGoal = (Goal - Spot) * FlatXY;
	const float Sign = FMath::Sign(Goal.X);
	const FVector Dir = ToGoal.GetSafeNormal(UE_SMALL_NUMBER, FVector(Sign, 0.f, 0.f));
	OutWall = FMath::Min(WallSize(ToGoal.Size(), WallRange), Defenders);
	OutDefence = ComputeWall(Spot, Goal, OutWall, WallDistance);
	Taken.Append(OutDefence);
	auto Add = [&Taken, &Spot](TArray<FVector>& Out, const FVector& Want, float FromBall)
	{
		const FVector At = FindFree(Want, Spot, FromBall, Taken);
		Taken.Add(At);
		Out.Add(At);
	};

	OutAttack.Reset();
	const float RunX = FMath::Min(Spot.X * Sign + 800.f, SoccerPitch::HalfLength - 550.f) * Sign;
	for (int32 i = 0; i < FMath::Min(Attackers, 2); ++i)
	{
		FVector Run(RunX, i ? 850.f : -850.f, 0.f);
		if (FVector::Dist2D(Run, Spot) < 650.f) // the ball is in this channel: move to the middle of the pitch
		{
			Run = Spot + FVector(Sign * -150.f, -FMath::Sign(Spot.Y) * 700.f, 0.f);
		}
		Add(OutAttack, Run, 250.f);
	}
	const int32 Runners = OutAttack.Num();
	for (int32 i = Runners; i < Attackers; ++i)
	{
		Add(OutAttack, Spot - Dir * 900.f + FVector(0.f, (i - Runners) % 2 ? 450.f : -450.f, 0.f), 250.f);
	}
	for (int32 i = 0; i < Runners && OutDefence.Num() < Defenders; ++i)
	{
		Add(OutDefence, OutAttack[i] + ((Goal - OutAttack[i]) * FlatXY).GetSafeNormal() * 160.f, WallDistance);
	}
	for (int32 i = 0; OutDefence.Num() < Defenders; ++i)
	{
		Add(OutDefence, Spot + Dir * 1100.f + FVector(0.f, i % 2 ? 350.f : -350.f, 0.f), WallDistance);
	}
}

FVector USoccerSetPieceComponent::ComputeMark(const FVector& Plant, const FVector& AimDir, float Distance, float Angle)
{
	const FVector Back = -AimDir.GetSafeNormal2D().RotateAngleAxis(Angle, FVector::UpVector);
	const FVector Limit(SoccerPitch::HalfLength - 30.f, SoccerPitch::HalfWidth + 130.f, 0.f); // the goal stands on the goal line; beside the touchline there is grass
	for (int32 Axis = 0; Axis < 2; ++Axis)
	{
		if (FMath::Abs(Back[Axis]) > UE_KINDA_SMALL_NUMBER)
		{
			Distance = FMath::Min(Distance, (Limit[Axis] - Plant[Axis] * FMath::Sign(Back[Axis])) / FMath::Abs(Back[Axis]));
		}
	}
	return Plant + Back * FMath::Max(Distance, 0.f);
}

bool USoccerSetPieceComponent::HitsMan(const FVector& From, const FVector& To, const FVector& Man)
{
	const FVector Flat = (To - From) * FlatXY;
	const double Length = Flat.SizeSquared();
	const double Alpha = Length > UE_SMALL_NUMBER ? FMath::Clamp(FVector::DotProduct((Man - From) * FlatXY, Flat) / Length, 0.0, 1.0) : 0.0;
	const FVector Closest = FMath::Lerp(From, To, Alpha);
	return FVector::Dist2D(Closest, Man) < ManRadius && Closest.Z < ManHeight;
}

float USoccerSetPieceComponent::ApproachSpeed(float Distance, float TimeLeft, float SprintSpeed)
{
	const float Needed = FMath::Clamp(Distance / FMath::Max(TimeLeft, 0.1f), WalkSpeed, SprintSpeed);
	return FMath::Min(Needed, FMath::Sqrt(2.f * 500.f * FMath::Max(Distance, 0.f))); // eases in: brakes at 500 cm/s2
}

FVector USoccerSetPieceComponent::SteerAround(const FVector& From, const FVector& Target, const TArray<FVector>& Others)
{
	constexpr float Radius = 190.f;
	const FVector Delta = (Target - From) * FlatXY;
	const FVector Dir = Delta.GetSafeNormal();
	const FVector Right(-Dir.Y, Dir.X, 0.f);
	FVector Avoid = FVector::ZeroVector;
	for (const FVector& Other : Others)
	{
		const FVector Away = (From - Other) * FlatXY;
		const float Dist = Away.Size();
		// Not for someone behind, nor for someone standing beyond the target: there is no need to go round him.
		if (Dist < 1.f || Dist >= Radius || FVector::DotProduct(-Away, Dir) < 0.f || Dist > Delta.Size() + 40.f)
		{
			continue;
		}
		const float Side = FVector::DotProduct(Away, Right) >= 0.f ? 1.f : -1.f;
		Avoid += (Away / Dist * 0.4f + Right * Side) * (1.f - Dist / Radius);
	}
	return (Dir + Avoid * 1.5f).GetSafeNormal2D(UE_SMALL_NUMBER, Dir);
}

// ---------------------------------------------------------------- helpers

ASoccerPlayerController* USoccerSetPieceComponent::GetHuman() const
{
	return Cast<ASoccerPlayerController>(GetWorld()->GetFirstPlayerController());
}

bool USoccerSetPieceComponent::IsHumanTaker() const
{
	const ASoccerPlayerController* PC = GetHuman();
	return PC && Taker.IsValid() && PC->GetPawn() == Taker.Get();
}

bool USoccerSetPieceComponent::Holds(const ASoccerCharacter& Who) const
{
	return IsDriving() || (Stage == EStage::Flight && StageTime < 0.5f && Wall.Contains(&Who));
}

bool USoccerSetPieceComponent::IsHumanAiming() const
{
	return Stage == EStage::Aiming && bWhistled && IsHumanTaker();
}

bool USoccerSetPieceComponent::TurnAim(float Degrees)
{
	if (!IsHumanAiming())
	{
		return false;
	}
	if (ShotWaits >= 0.f)
	{
		return true; // the shot is on its way
	}
	const float GoalYaw = (Goal - Foul.Spot).Rotation().Yaw;
	const float Off = FMath::Clamp(FMath::FindDeltaAngleDegrees(GoalYaw, float(AimDir.Rotation().Yaw)) + Degrees, -MaxAimOff, MaxAimOff);
	const FVector Was = AimDir;
	AimDir = FRotator(0.f, GoalYaw + Off, 0.f).Vector();
	if (GetHuman()->GetShootCharge() > 0.f && IsAimOffGoal())
	{
		AimDir = Was; // TickAiming brings the aim to the corner while Shoot is held: pushing against it would shake the camera
	}
	return true;
}

bool USoccerSetPieceComponent::RequestKick(bool bShoot, float Charge)
{
	if (!IsHumanAiming())
	{
		return false;
	}
	if (ShotWaits >= 0.f)
	{
		return true; // one kick is enough
	}
	if (bShoot)
	{
		KickCharge = Charge;
		ShotWaits = 0.f;
	}
	else
	{
		StartRunUp(false, 0.f);
	}
	return true;
}

bool USoccerSetPieceComponent::TurnAimToShot(float DeltaTime)
{
	const float Yaw = AimDir.Rotation().Yaw, Off = FMath::FindDeltaAngleDegrees(Yaw, float(GetMarkerDirection(1.f).Rotation().Yaw));
	const float Step = ShotTurnSpeed * DeltaTime;
	AimDir = FRotator(0.f, Yaw + FMath::Clamp(Off, -Step, Step), 0.f).Vector();
	return FMath::Abs(Off) <= Step;
}

bool USoccerSetPieceComponent::GetCameraView(FVector& OutPivot, float& OutYaw) const
{
	const bool bWatchAIKick = Stage == EStage::Flight && !IsHumanTaker(); // hold the shot for a moment, then back to the human's player
	if (!IsTaking() && !bWatchAIKick)
	{
		return false;
	}
	const FVector View = IsHumanTaker() ? AimDir : ((Goal - Foul.Spot) * FlatXY).GetSafeNormal(); // the human's camera turns with his aim
	OutPivot = Foul.Spot - View * 110.f;
	OutPivot.Z = 0.f;
	OutYaw = View.Rotation().Yaw;
	return true;
}

float USoccerSetPieceComponent::MaxSeconds() const
{
	return SetupSeconds + DipSeconds + WhistleDelay + FMath::Max(HumanSeconds, AIDecisionSeconds.Y) + ShotWaitSeconds + RunUpTimeout + 1.f;
}

FVector USoccerSetPieceComponent::Plant() const
{
	// The ball ends up in front of the right foot, on the same bearing a dribbler carries it.
	const ASoccerBall* Ball = Taker.IsValid() ? Taker->GetBall() : nullptr;
	return Foul.Spot - AimDir.RotateAngleAxis(Ball ? Ball->DribbleAngle : 0.f, FVector::UpVector) * StrikeDistance;
}

// ---------------------------------------------------------------- flow

void USoccerSetPieceComponent::Begin(const FFoulCall& Call, ASoccerReferee* InReferee, FSimpleDelegate OnDone)
{
	Stop(); // a foul while the last kick is still in flight
	Foul = Call;
	Referee = InReferee;
	Done = OnDone;
	Stage = EStage::Setup;
	StageTime = 0.f;
	bReady = bWhistled = false;
	ShotWaits = -1.f;
	DipTime = -1.f;
	Taker.Reset();
	Wall.Reset();
	const ASoccerGameState* GS = GetWorld()->GetGameState<ASoccerGameState>();
	Goal = FVector((GS ? GS->GetAttackSign(Foul.FouledTeam) : 1.f) * SoccerPitch::HalfLength, 0.f, 0.f);
	AimDir = ((Goal - Foul.Spot) * FlatXY).GetSafeNormal(UE_SMALL_NUMBER, FVector::ForwardVector);
	for (TActorIterator<ASoccerCharacter> It(GetWorld()); It; ++It)
	{
		if (!It->bIsReferee)
		{
			It->SetSprinting(false);
			It->CancelKick(); // no kick after the whistle
		}
	}
	for (TActorIterator<ASoccerBall> It(GetWorld()); It; ++It)
	{
		It->SetDead(nullptr);
		It->Mesh->SetPhysicsLinearVelocity(It->Mesh->GetPhysicsLinearVelocity() * 0.3f); // it runs out instead of rolling away
	}
	AssignPlaces();
#if !UE_BUILD_SHIPPING
	bProbing = true;
	ProbeLast.Reset();
	ProbeJumps = ProbePlaced = ProbeUnseen = 0;
	ProbeStart = GetWorld()->GetTimeSeconds();
	if (!ProbeHandle.IsValid())
	{
		ProbeHandle = FWorldDelegates::OnWorldPostActorTick.AddUObject(this, &USoccerSetPieceComponent::Probe);
	}
#endif
}

void USoccerSetPieceComponent::Ready()
{
	if (Stage != EStage::Setup || bReady)
	{
		return;
	}
	bReady = true;
	AssignPlaces(); // the offender is free again, or gone
	if (ASoccerReferee* R = Referee.Get())
	{
		R->StandAt(ASoccerReferee::ComputeFreeKickStand(Foul.Spot, Goal), Foul.Spot);
	}
}

void USoccerSetPieceComponent::AssignPlaces()
{
	Places.Reset();
	Wall.Reset();
	TArray<ASoccerCharacter*> Mates, Foes;
	for (TActorIterator<ASoccerCharacter> It(GetWorld()); It; ++It)
	{
		// The carded offender waits for the referee, and after a red the confrontation walks him off.
		const bool bAwaitsCard = !bReady && Foul.Card != ECardType::None && *It == Foul.Offender.Get();
		if (!It->bIsReferee && !It->IsActorBeingDestroyed() && !bAwaitsCard)
		{
			(It->Team == Foul.FouledTeam ? Mates : Foes).Add(*It);
		}
	}

	TArray<FTakerOption> Options;
	for (const ASoccerCharacter* Mate : Mates)
	{
		Options.Add({ Mate->GetActorLocation(), Mate->FormationRole == EFormationRole::Keeper, Mate->IsDowned() });
	}
	if (!Mates.Contains(Taker.Get()) || Taker->IsDowned()) // keep the one already on his way
	{
		const int32 Pick = ChooseTaker(Foul.Spot, Options);
		Taker = Mates.IsValidIndex(Pick) ? Mates[Pick] : nullptr;
	}
	Mates.Remove(Taker.Get());

	auto Place = [this](ASoccerCharacter* Who, const FVector& Spot, bool bKey) { Places.Add({ Who, Spot, bKey }); };
	/** The nearest free outfielder takes the spot; null when nobody is left. */
	auto Fill = [&Place](TArray<ASoccerCharacter*>& From, const FVector& Spot, bool bKey) -> ASoccerCharacter*
	{
		ASoccerCharacter* Best = nullptr;
		for (ASoccerCharacter* Who : From)
		{
			if (Who->FormationRole != EFormationRole::Keeper && (!Best
				|| FVector::DistSquared2D(Who->GetActorLocation(), Spot) < FVector::DistSquared2D(Best->GetActorLocation(), Spot)))
			{
				Best = Who;
			}
		}
		if (Best)
		{
			Place(Best, Spot, bKey);
			From.Remove(Best);
		}
		return Best;
	};

	// What is gone before the others choose: the taker's run-up, both keepers and the referee.
	TArray<FVector> Taken = { ComputeKeeperSpot(Foul.Spot, Goal), ASoccerReferee::ComputeFreeKickStand(Foul.Spot, Goal) };
	if (Taker.IsValid())
	{
		const FVector Mark = ComputeMark(Plant(), AimDir, RunUpDistance, RunUpAngle);
		Place(Taker.Get(), Mark, true);
		Taken.Add(Mark);
	}
	FVector OwnKeeper = FVector::ZeroVector;
	auto Outfielders = [](const TArray<ASoccerCharacter*>& From)
	{
		return Algo::CountIf(From, [](const ASoccerCharacter* Who) { return Who->FormationRole != EFormationRole::Keeper; });
	};
	for (const ASoccerCharacter* Mate : Mates)
	{
		if (Mate->FormationRole == EFormationRole::Keeper) { Taken.Add(OwnKeeper = ComputeOwnKeeperSpot(Mate->HomeLocation, Taken)); }
	}
	const USoccerFoulRules* Rules = GetDefault<USoccerFoulRules>();
	if (const ASoccerGameMode* Mode = Cast<ASoccerGameMode>(GetOwner()); Mode && Mode->Fouls)
	{
		Rules = &Mode->Fouls->GetRules();
	}
	TArray<FVector> Attack, Defence;
	int32 WallMen = 0;
	ComputePlaces(Foul.Spot, Goal, Outfielders(Mates), Outfielders(Foes), WallRange, Rules->FreeKickWallDistance, Taken, Attack, Defence, WallMen);
	for (const FVector& At : Attack)
	{
		Fill(Mates, At, false);
	}
	for (int32 i = 0; i < Defence.Num(); ++i)
	{
		ASoccerCharacter* Who = Fill(Foes, Defence[i], i < WallMen);
		if (Who && i < WallMen)
		{
			Wall.Add(Who);
		}
	}

	for (ASoccerCharacter* Keeper : Mates) // only keepers are left
	{
		Place(Keeper, OwnKeeper, false);
	}
	for (ASoccerCharacter* Keeper : Foes)
	{
		Place(Keeper, ComputeKeeperSpot(Foul.Spot, Goal), true);
	}
}

void USoccerSetPieceComponent::Drive(ASoccerCharacter& Who, FPlace& Place, const FVector& Look, float TimeLeft, float DeltaTime) const
{
	const UAnimInstance* Anim = AnimOf(Who);
	if (Who.IsDowned() || Who.IsTackling() || (Anim && Anim->IsAnyMontagePlaying()))
	{
		Place.bThere = false;
		return; // lying, getting up, or still in the tackle that caused it
	}
	const float Dist = FVector::Dist2D(Who.GetActorLocation(), Place.Spot);
	Place.bThere = Dist < (Place.bThere ? 60.f : 18.f);
	const bool bClose = Dist < CloseUp;
	Who.GetCharacterMovement()->bOrientRotationToMovement = !bClose;
	if (bClose)
	{
		TurnTo(Who, Look, DeltaTime);
	}
	if (Place.bThere)
	{
		Who.SetSprinting(false);
		return;
	}
	const float Speed = ApproachSpeed(Dist, TimeLeft, Who.SprintSpeed);
	Who.SetSprinting(Speed > Who.RunSpeed);
	TArray<FVector> Others;
	for (const FPlace& Other : Places)
	{
		if (Other.Who.IsValid() && Other.Who.Get() != &Who)
		{
			Others.Add(Other.Who->GetActorLocation());
		}
	}
	if (Referee.IsValid())
	{
		Others.Add(Referee->GetActorLocation());
	}
	Who.AddMovementInput(SteerAround(Who.GetActorLocation(), Place.Spot, Others), Speed / FMath::Max(Who.GetCharacterMovement()->MaxWalkSpeed, 1.f));
}

void USoccerSetPieceComponent::DrivePlaces(float DeltaTime, float TimeLeft)
{
	for (FPlace& Place : Places)
	{
		if (ASoccerCharacter* Who = Place.Who.Get())
		{
			Drive(*Who, Place, Foul.Spot, TimeLeft, DeltaTime);
		}
	}
}

void USoccerSetPieceComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	if (Stage == EStage::Idle)
	{
		return;
	}
	const ASoccerGameState* GS = GetWorld()->GetGameState<ASoccerGameState>();
	if (!GS || GS->MatchPhase != (Stage == EStage::Flight ? EMatchPhase::Playing : EMatchPhase::Stoppage))
	{
		Stop(); // the match moved on without us: half time, a restart, or a goal straight from the kick
		return;
	}
	StageTime += DeltaTime;
	switch (Stage)
	{
	case EStage::Setup:  TickSetup(DeltaTime); break;
	case EStage::Aiming: TickAiming(DeltaTime); break;
	case EStage::RunUp:  TickRunUp(DeltaTime); break;
	case EStage::Flight: TickFlight(); break;
	default: break;
	}
}

void USoccerSetPieceComponent::TickSetup(float DeltaTime)
{
	if (StageTime < ReactionSeconds)
	{
		for (const FPlace& Place : Places) // everyone stops and turns to the foul
		{
			ASoccerCharacter* Who = Place.Who.Get();
			if (Who && !Who->IsDowned() && !Who->IsTackling() && Who->GetVelocity().Size2D() < 100.f)
			{
				Who->GetCharacterMovement()->bOrientRotationToMovement = false;
				TurnTo(*Who, Foul.Spot, DeltaTime, 200.f);
			}
		}
		return;
	}
	// While the referee is busy with a card there is time to walk.
	DrivePlaces(DeltaTime, FMath::Max(SetupSeconds - 0.3f - StageTime, bReady ? 0.3f : 3.f));
	const ASoccerGameMode* Mode = Cast<ASoccerGameMode>(GetOwner());
	ASoccerCharacter* Offender = Foul.Offender.Get();
	if (!bReady)
	{
		if (Offender && Foul.Card != ECardType::None && Referee.IsValid() && !Offender->IsDowned() && !(Mode && Mode->Confrontation && Mode->Confrontation->IsActive()))
		{
			Offender->GetCharacterMovement()->bOrientRotationToMovement = false;
			TurnTo(*Offender, Referee->GetActorLocation(), DeltaTime, 200.f);
		}
		return;
	}
	bool bSet = true;
	for (const FPlace& Place : Places)
	{
		bSet &= !Place.bKey || Place.bThere || !Place.Who.IsValid();
	}
	const float Pause = Mode && Mode->Fouls ? Mode->Fouls->GetRules().NoCardPauseSeconds : 0.f;
	const ASoccerPlayerController* PC = GetHuman();
	if (DipTime >= 0.f)
	{
		DipTime += DeltaTime;
		if (DipTime > DipSeconds)
		{
			CutToKick();
		}
	}
	else if (StageTime >= SetupSeconds || (bSet && StageTime >= Pause))
	{
		DipTime = 0.f;
		if (PC && PC->PlayerCameraManager)
		{
			PC->PlayerCameraManager->StartCameraFade(0.f, 1.f, DipSeconds, FLinearColor::Black, false, true);
		}
	}
}

void USoccerSetPieceComponent::CutToKick()
{
	if (!Taker.IsValid() || Taker->IsDowned())
	{
		AssignPlaces();
	}
	ASoccerCharacter* Kicker = Taker.Get();
	ASoccerBall* Ball = Kicker ? Kicker->GetBall() : nullptr;
	if (!Ball)
	{
		UE_LOG(LogSoccerSetPiece, Warning, TEXT("Free kick: nobody to take it, play goes on"));
		OnKicked();
		return;
	}
	ASoccerPlayerController* PC = GetHuman();
	const ASoccerCharacter* Human = PC ? Cast<ASoccerCharacter>(PC->GetPawn()) : nullptr;
	const bool bHuman = Human && Human->Team == Foul.FouledTeam;
	ChooseKick(true);
	// The aim is chosen now, so the run-up is final: whoever stands in it makes way.
	const FVector Mark = ComputeMark(Plant(), AimDir, RunUpDistance, RunUpAngle);
	for (FPlace& Place : Places)
	{
		if (Place.Who == Kicker || Wall.Contains(Place.Who) || FVector::Dist2D(Place.Spot, Mark) >= PlaceGap)
		{
			continue;
		}
		TArray<FVector> Taken = { Mark, ASoccerReferee::ComputeFreeKickStand(Foul.Spot, Goal) };
		for (const FPlace& Other : Places)
		{
			if (&Other != &Place && Other.Who != Kicker) { Taken.Add(Other.Spot); }
		}
		Place.Spot = FindFree(Place.Spot, Foul.Spot, FMath::Min(float(FVector::Dist2D(Place.Spot, Foul.Spot)), 400.f), Taken);
	}
	int32 Late = 0;
	for (FPlace& Place : Places)
	{
		ASoccerCharacter* Who = Place.Who.Get();
		if (!Who)
		{
			continue;
		}
		if (Who == Kicker)
		{
			Place.Spot = Mark;
		}
		if (Who->IsDowned() || FVector::Dist2D(Who->GetActorLocation(), Place.Spot) > 40.f)
		{
			// The cut below hides this, like a cut in a broadcast.
			++Late;
			Who->Combat->StandUp();
			if (UAnimInstance* Anim = AnimOf(*Who))
			{
				Anim->Montage_Stop(0.f);
			}
			const FVector Look = (Foul.Spot - Place.Spot) * FlatXY;
			Who->SetActorLocationAndRotation(FVector(Place.Spot.X, Place.Spot.Y, Who->GetActorLocation().Z), Look.Rotation(), false, nullptr, ETeleportType::TeleportPhysics);
			Who->GetCharacterMovement()->StopMovementImmediately();
		}
		Who->SetSprinting(false);
		Place.bThere = true;
	}
	Ball->SetActorLocation(Foul.Spot, false, nullptr, ETeleportType::TeleportPhysics);
	Ball->Mesh->SetPhysicsLinearVelocity(FVector::ZeroVector);
	Ball->Mesh->SetPhysicsAngularVelocityInDegrees(FVector::ZeroVector);
	Ball->SetDead(Kicker);
	if (ASoccerReferee* R = Referee.Get())
	{
		R->PlaceAtStand();
	}
	Stage = EStage::Aiming;
	StageTime = 0.f;
	DecideAt = WhistleDelay + (bHuman ? HumanSeconds : FMath::FRandRange(AIDecisionSeconds.X, AIDecisionSeconds.Y));
	if (PC)
	{
		if (PC->PlayerCameraManager)
		{
			PC->PlayerCameraManager->SetManualCameraFade(1.f, FLinearColor::Black, false); // this frame is black; TickAiming opens it again
		}
		PC->CutToFreeKick(bHuman ? Kicker : nullptr);
	}
	UE_LOG(LogSoccerSetPiece, Display, TEXT("Free kick: %s on the ball at (%.0f, %.0f), %.0f cm from goal, wall of %d, %d placed on the cut, %s"), *Kicker->GetName(),
		Foul.Spot.X, Foul.Spot.Y, FVector::Dist2D(Foul.Spot, Goal), Wall.Num(), Late, bHuman ? TEXT("human") : TEXT("AI"));
}

void USoccerSetPieceComponent::ChooseKick(bool bSetAim)
{
	const FVector ToGoal = (Goal - Foul.Spot) * FlatXY;
	const FVector Dir = ToGoal.GetSafeNormal(UE_SMALL_NUMBER, FVector::ForwardVector);
	bKickIsShot = ToGoal.Size() <= ShootRange && FMath::Abs(Dir.X) > 0.5f; // not from a tight angle on the goal line
	KickCharge = 0.7f;
	if (!bSetAim)
	{
		return;
	}
	if (bKickIsShot)
	{
		// The far corner: the wall covers the near one.
		AimDir = ((Goal + FVector(0.f, -NearSide(Foul.Spot) * SoccerPitch::GoalHalfWidth * 0.8f, 0.f) - Foul.Spot) * FlatXY).GetSafeNormal();
		return;
	}
	TArray<FVector> Mates, Foes;
	for (const FPlace& Place : Places)
	{
		if (!Place.Who.IsValid() || Place.Who == Taker)
		{
			continue;
		}
		if (Place.Who->Team != Foul.FouledTeam) { Foes.Add(Place.Spot); }
		else if (Place.Who->FormationRole != EFormationRole::Keeper) { Mates.Add(Place.Spot); }
	}
	AimDir = ComputePassAim(Foul.Spot, Goal, Mates, Foes);
}

void USoccerSetPieceComponent::OpenDip()
{
	const ASoccerPlayerController* PC = GetHuman();
	if (DipTime >= 0.f && PC && PC->PlayerCameraManager)
	{
		PC->PlayerCameraManager->StartCameraFade(1.f, 0.f, DipSeconds, FLinearColor::Black, false, false);
	}
	DipTime = -1.f;
}

void USoccerSetPieceComponent::TickAiming(float DeltaTime)
{
	OpenDip();
	ASoccerCharacter* Kicker = Taker.Get();
	if (!Kicker)
	{
		OnKicked(); // the taker is gone: play goes on with a free ball
		return;
	}
	ASoccerPlayerController* PC = IsHumanAiming() ? GetHuman() : nullptr;
	bool bFacesShot = false;
	if (ShotWaits >= 0.f)
	{
		ShotWaits += DeltaTime;
		bFacesShot = TurnAimToShot(DeltaTime);
	}
	else if (PC && PC->GetShootCharge() > 0.f && IsAimOffGoal())
	{
		TurnAimToShot(DeltaTime);
	}
	for (FPlace& Place : Places)
	{
		if (Place.Who == Taker)
		{
			const FVector Mark = ComputeMark(Plant(), AimDir, RunUpDistance, RunUpAngle); // he walks round the ball as the aim turns
			Place.bThere &= FVector::Dist2D(Mark, Place.Spot) < 5.f || FVector::Dist2D(Mark, Kicker->GetActorLocation()) < 25.f;
			Place.Spot = Mark;
			bFacesShot &= FVector::Dist2D(Mark, Kicker->GetActorLocation()) < 120.f;
		}
	}
	DrivePlaces(DeltaTime, 0.8f);
	if (!bWhistled && StageTime >= WhistleDelay)
	{
		bWhistled = true;
		if (ASoccerGameState* GS = GetWorld()->GetGameState<ASoccerGameState>())
		{
			GS->BroadcastMatchEvent(EMatchEvent::Whistle, Foul.Spot);
		}
	}
	UpdateMarker(IsHumanAiming());
	if (ShotWaits >= 0.f)
	{
		if (bFacesShot || ShotWaits > ShotWaitSeconds)
		{
			StartRunUp(true, KickCharge);
		}
	}
	else if (StageTime >= DecideAt)
	{
		if (PC)
		{
			UE_LOG(LogSoccerSetPiece, Display, TEXT("Free kick: the human waited %.0f s, the kick is taken for him"), HumanSeconds);
			ChooseKick(false); // his aim stays
			const float Held = PC->GetShootCharge(); // still holding Shoot: then a shot it is, with the power he has
			PC->DropShootCharge(); // letting go later must not shoot again
			RequestKick(Held > 0.f || (bKickIsShot && !IsAimOffGoal()), Held > 0.f ? Held : KickCharge); // aimed past the goal: a pass that way
			return;
		}
		StartRunUp(bKickIsShot, KickCharge);
	}
}

void USoccerSetPieceComponent::StartRunUp(bool bShoot, float Charge)
{
	bKickIsShot = bShoot;
	KickCharge = Charge;
	Stage = EStage::RunUp;
	StageTime = 0.f;
	SwingTime = -1.f;
	UpdateMarker(false);
}

void USoccerSetPieceComponent::TickRunUp(float DeltaTime)
{
	ASoccerCharacter* Kicker = Taker.Get();
	const ASoccerBall* Ball = Kicker ? Kicker->GetBall() : nullptr;
	if (!Ball || !Ball->IsDead())
	{
		if (Kicker && Ball)
		{
			UE_LOG(LogSoccerSetPiece, Display, TEXT("Free kick: struck %.2f s after the run-up began, %.0f cm from the ball's spot, ball %.0f cm/s"), StageTime,
				FVector::Dist2D(Kicker->GetActorLocation(), Foul.Spot), Ball->GetVelocity().Size());
		}
		OnKicked();
		return;
	}
	for (FPlace& Place : Places)
	{
		if (Place.Who.IsValid() && Place.Who != Taker)
		{
			Drive(*Place.Who, Place, Foul.Spot, 0.8f, DeltaTime);
		}
	}
	if (StageTime > RunUpTimeout)
	{
		UE_LOG(LogSoccerSetPiece, Warning, TEXT("Free kick: %s never struck the ball, play goes on"), *Kicker->GetName());
		OnKicked();
		return;
	}
	const FVector ToPlant = (Plant() - Kicker->GetActorLocation()) * FlatXY;
	const float Left = ToPlant.Size();
	UCharacterMovementComponent* Move = Kicker->GetCharacterMovement();
	Move->bOrientRotationToMovement = false;
	TurnTo(*Kicker, Kicker->GetActorLocation() + AimDir * 100.f, DeltaTime, 360.f);
	if (SwingTime < 0.f)
	{
		Kicker->SetSprinting(false);
		Kicker->AddMovementInput(ToPlant.GetSafeNormal(), 1.f);
		// The swing starts where the wind-up covers the last steps, so the foot arrives with the body.
		const float Delay = bKickIsShot ? Kicker->ShotContactDelay : Kicker->PassContactDelay;
		if (Left <= FMath::Max(Kicker->RunSpeed * Kicker->KickMoveScale * Delay, 40.f)
			&& (bKickIsShot ? Kicker->Shoot(KickCharge, AimDir) : Kicker->Pass(AimDir)))
		{
			SwingTime = 0.f;
		}
		return;
	}
	SwingTime += DeltaTime;
	if (Left > 5.f)
	{
		const float TimeLeft = FMath::Max((bKickIsShot ? Kicker->ShotContactDelay : Kicker->PassContactDelay) - SwingTime, 0.05f);
		Kicker->ACharacter::AddMovementInput(ToPlant.GetSafeNormal(), FMath::Min(Left / TimeLeft / FMath::Max(Move->MaxWalkSpeed, 1.f), 1.f));
	}
}

void USoccerSetPieceComponent::OnKicked()
{
	OpenDip(); // nobody to take it: the cut never came
	ReleasePlayers();
	UpdateMarker(false);
	const ASoccerBall* Ball = Taker.IsValid() ? Taker->GetBall() : nullptr;
	LastBall = Ball ? Ball->GetActorLocation() : Foul.Spot;
	Stage = EStage::Flight;
	StageTime = 0.f;
	if (ASoccerReferee* R = Referee.Get())
	{
		R->FollowPlay();
	}
#if !UE_BUILD_SHIPPING
	ReportProbe(TEXT("kick"));
#endif
	FSimpleDelegate Callback = MoveTemp(Done);
	Done.Unbind();
	Callback.ExecuteIfBound(); // the game mode sets the phase back to Playing
}

void USoccerSetPieceComponent::TickFlight()
{
	ASoccerCharacter* Kicker = Taker.Get();
	ASoccerBall* Ball = Kicker ? Kicker->GetBall() : nullptr;
	if (!Ball || StageTime > FlightSeconds || Ball->Dribbler || Ball->LastToucher != Kicker)
	{
		Stop();
		return;
	}
	const FVector Now = Ball->GetActorLocation();
	for (const TWeakObjectPtr<ASoccerCharacter>& Man : Wall)
	{
		if (Man.IsValid() && HitsMan(LastBall, Now, Man->GetActorLocation()))
		{
			const FVector In = Ball->Mesh->GetPhysicsLinearVelocity();
			FVector Out = -In * 0.3f + FVector(0.f, FMath::FRandRange(-250.f, 250.f), 0.f);
			Out.Z = FMath::Abs(In.Z) * 0.3f + 150.f;
			UE_LOG(LogSoccerSetPiece, Display, TEXT("Free kick: %s blocks it in the wall"), *Man->GetName());
			Ball->Kick(Out, Man.Get());
			Stop();
			return;
		}
	}
	LastBall = Now;
}

void USoccerSetPieceComponent::ReleasePlayers() const
{
	for (const FPlace& Place : Places)
	{
		if (ASoccerCharacter* Who = Place.Who.Get())
		{
			Who->GetCharacterMovement()->bOrientRotationToMovement = true;
			Who->SetSprinting(false);
		}
	}
	if (ASoccerCharacter* Offender = Foul.Offender.Get())
	{
		Offender->GetCharacterMovement()->bOrientRotationToMovement = true;
	}
	for (TActorIterator<ASoccerBall> It(GetWorld()); It; ++It)
	{
		if (It->IsDead())
		{
			It->Release();
		}
	}
}

void USoccerSetPieceComponent::Stop()
{
	if (Stage == EStage::Idle)
	{
		return;
	}
	if (Stage != EStage::Flight)
	{
		ReleasePlayers();
		if (ASoccerReferee* R = Referee.Get())
		{
			R->FollowPlay();
		}
#if !UE_BUILD_SHIPPING
		ReportProbe(TEXT("stopped early"));
#endif
	}
	OpenDip(); // never leave the screen black
	UpdateMarker(false);
	Done.Unbind();
	Stage = EStage::Idle;
}

void USoccerSetPieceComponent::EndPlay(const EEndPlayReason::Type Reason)
{
	Done.Unbind();
#if !UE_BUILD_SHIPPING
	FWorldDelegates::OnWorldPostActorTick.Remove(ProbeHandle);
#endif
	Super::EndPlay(Reason);
}

// ---------------------------------------------------------------- aim marker

FVector USoccerSetPieceComponent::GetMarkerDirection(float Charge) const
{
	const ASoccerGoal* Attacked = Charge > 0.f && Taker.IsValid() ? Taker->GetAttackedGoal() : nullptr;
	return Attacked ? ASoccerCharacter::ComputeShotVelocity(Foul.Spot, Attacked->GetActorLocation(), AimDir, Charge,
		Taker->ShotCornerOffset, Taker->ShotSpeedRange, Taker->ShotHeightRange, -GetWorld()->GetGravityZ()).GetSafeNormal2D() : AimDir;
}

bool USoccerSetPieceComponent::IsAimOffGoal() const
{
	const ASoccerGoal* Attacked = Taker.IsValid() ? Taker->GetAttackedGoal() : nullptr;
	if (!Attacked)
	{
		return false;
	}
	auto OffCorner = [this, Attacked](float Side)
	{
		const FVector Corner = Attacked->GetActorLocation() + FVector(0.f, Side * Taker->ShotCornerOffset, 0.f);
		return FMath::FindDeltaAngleDegrees(AimDir.Rotation().Yaw, (Corner - Foul.Spot).Rotation().Yaw);
	};
	return OffCorner(-1.f) * OffCorner(1.f) > 0.0; // both corners on the same side of the aim
}

void USoccerSetPieceComponent::UpdateMarker(bool bShow)
{
	if (bShow && Marker.IsEmpty() && MarkerMaterial)
	{
		for (int32 i = 0; i < MarkerDots; ++i)
		{
			const float Size = i == MarkerDots - 1 ? 75.f : 30.f + 4.f * i; // further away they are drawn smaller: make up for it
			Marker.Add(UGameplayStatics::SpawnDecalAtLocation(this, MarkerMaterial, FVector(40.f, Size, Size), Foul.Spot));
		}
	}
	const ASoccerPlayerController* PC = bShow ? GetHuman() : nullptr;
	const float Charge = ShotWaits >= 0.f ? KickCharge : (PC ? PC->GetShootCharge() : 0.f);
	const FVector Direction = GetMarkerDirection(Charge);
	const int32 Shown = PC ? 5 + FMath::RoundToInt(Charge * (MarkerDots - 6)) : 0;
	for (int32 i = 0; i < Marker.Num(); ++i)
	{
		if (!Marker[i])
		{
			continue;
		}
		bool bOn = i < Shown;
		FVector At = Foul.Spot + Direction * (120.f + 110.f * i);
		if (i == MarkerDots - 1)
		{
			// The ring: the team-mate a pass would go to.
			TArray<FVector> Mates;
			for (const FPlace& Place : Places)
			{
				if (bShow && Place.Who.IsValid() && Place.Who != Taker && Place.Who->Team == Foul.FouledTeam)
				{
					Mates.Add(Place.Who->GetActorLocation());
				}
			}
			const int32 Pick = Taker.IsValid() ? ASoccerCharacter::ChoosePassTarget(Foul.Spot, AimDir, Mates, Taker->PassAssistMinDot) : INDEX_NONE;
			bOn = Mates.IsValidIndex(Pick) && Charge <= 0.f; // a shot has no receiver
			At = bOn ? Mates[Pick] : At;
		}
		At.Z = 0.f;
		Marker[i]->SetVisibility(bOn);
		Marker[i]->SetWorldLocation(At);
	}
}

// ---------------------------------------------------------------- QA probe

#if !UE_BUILD_SHIPPING
void USoccerSetPieceComponent::Probe(UWorld* World, ELevelTick TickType, float DeltaSeconds)
{
	const APlayerController* PC = World == GetWorld() ? World->GetFirstPlayerController() : nullptr;
	if (!bProbing || !PC || !PC->PlayerCameraManager)
	{
		return;
	}
	const FVector Camera = PC->PlayerCameraManager->GetCameraLocation();
	const FRotator View = PC->PlayerCameraManager->GetCameraRotation();
	const float Tan = FMath::Tan(FMath::DegreesToRadians(PC->PlayerCameraManager->GetFOVAngle() * 0.5f));
	auto InView = [Tan](const FVector& At, const FVector& From, const FRotator& Rotation)
	{
		const FVector Local = Rotation.UnrotateVector(At - From);
		return Local.X > 0.f && FMath::Abs(Local.Y) < Local.X * Tan + 60.f && FMath::Abs(Local.Z) < Local.X * Tan * 0.6f + 100.f;
	};
	// Only a real cut hides a move: the flag alone does not count if the picture stayed the same (a parked QA camera).
	const bool bBlack = PC->PlayerCameraManager->bEnableFading && PC->PlayerCameraManager->FadeAmount > 0.99f;
	const bool bCut = bBlack || (PC->PlayerCameraManager->bGameCameraCutThisFrame
		&& (FVector::Dist(Camera, ProbeCamera) > 200.f || FMath::Abs(FMath::FindDeltaAngleDegrees(View.Yaw, ProbeView.Yaw)) > 20.f));
	auto Check = [&](AActor* Actor)
	{
		const FVector Now = Actor->GetActorLocation();
		if (const FVector* Last = ProbeLast.Find(Actor); Last && FVector::Dist(Now, *Last) > 100.f)
		{
			const bool bSeen = InView(*Last, ProbeCamera, ProbeView) || InView(Now, Camera, View);
			(bCut ? ProbePlaced : (bSeen ? ProbeJumps : ProbeUnseen))++;
			if (!bCut)
			{
				UE_LOG(LogSoccerSetPiece, Warning, TEXT("FreeKickProbe: %s moved %.0f cm in one %.0f ms frame, %s"), *Actor->GetName(), FVector::Dist(Now, *Last),
					DeltaSeconds * 1000.f, bSeen ? TEXT("ON SCREEN") : TEXT("off screen"));
			}
		}
		ProbeLast.Add(Actor, Now);
	};
	for (TActorIterator<ASoccerCharacter> It(World); It; ++It)
	{
		Check(*It);
	}
	for (TActorIterator<ASoccerBall> It(World); It; ++It)
	{
		if (It->IsDead()) // the frame it is struck it may well fly a metre
		{
			Check(*It);
		}
	}
	ProbeCamera = Camera;
	ProbeView = View;
}

void USoccerSetPieceComponent::ReportProbe(const TCHAR* How)
{
	if (bProbing)
	{
		bProbing = false;
		UE_LOG(LogSoccerSetPiece, Display, TEXT("FreeKickProbe RESULT (%s): %d jumps over 100 cm on screen, %d off screen, %d hidden while the screen was black or cut, %.1f s from whistle to kick, card %d"),
			How, ProbeJumps, ProbeUnseen, ProbePlaced, GetWorld()->GetTimeSeconds() - ProbeStart, static_cast<int32>(Foul.Card));
	}
}
#endif
