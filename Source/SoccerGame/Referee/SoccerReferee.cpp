#include "Referee/SoccerReferee.h"
#include "AI/SoccerFormation.h"
#include "Animation/AnimMontage.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Rules/SoccerFoulComponent.h"
#include "SoccerBall.h"
#include "SoccerGameMode.h"
#include "SoccerGameState.h"
#include "SoccerPlayerController.h"
#include "Rules/SoccerSetPieceComponent.h"
#include "EngineUtils.h"
#include "UObject/ConstructorHelpers.h"

DEFINE_LOG_CATEGORY_STATIC(LogSoccerReferee, Log, All);

#if !UE_BUILD_SHIPPING
static TAutoConsoleVariable<int32> CVarRefereeCam(TEXT("Soccer.RefereeCam"), 0, TEXT("QA: 1 = the camera stays beside the referee and his speed is logged ten times a second."));
#endif

ASoccerReferee::ASoccerReferee()
{
	bIsReferee = true;
	AutoPossessAI = EAutoPossessAI::Disabled; // driven from Tick, never by an AI controller
	GetCharacterMovement()->bRunPhysicsWithNoController = true; // otherwise AddMovementInput does nothing without a controller
	GetCharacterMovement()->bOrientRotationToMovement = false; // MoveTo turns him: he backs off and side-steps with his eyes on the ball
	AIForcedLOD = 1; // the card cut gets close; the referee is the one character that must not drop to the far LOD
	bHideGroomOnAI = false;

	CardProp = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("CardProp"));
	CardProp->SetupAttachment(GetMesh());
	CardProp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	CardProp->SetCastShadow(false);
	CardProp->SetVisibility(false);
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Card(TEXT("/Game/Props/Card/SM_Card.SM_Card")); // SEN-111; pivot at the grip
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> Yellow(TEXT("/Game/Props/Card/MI_Card_Yellow.MI_Card_Yellow"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> Red(TEXT("/Game/Props/Card/MI_Card_Red.MI_Card_Red"));
	if (Card.Succeeded())
	{
		CardProp->SetStaticMesh(Card.Object);
	}
	YellowCardMaterial = Yellow.Object;
	RedCardMaterial = Red.Object;
}

void ASoccerReferee::BeginPlay()
{
	RunSpeed = GaitSpeeds.Z; // his top speed: MoveTo asks for a share of it. Here, not in the constructor: a Blueprint may change the gaits
	Super::BeginPlay();
}

bool ASoccerReferee::ComputeFollowTarget(const FVector& Referee, const FVector& Ball, const FVector2f& Band, FVector& OutTarget)
{
	constexpr float Inset = 150.f;
	constexpr float Deadzone = 150.f;
	FVector Away = (Referee - Ball).GetSafeNormal2D();
	if (Away.IsNearlyZero())
	{
		Away = FVector(0.f, -1.f, 0.f); // on top of the ball: step out to the -Y touchline
	}
	const float Dist = FVector::Dist2D(Referee, Ball);
	OutTarget = Ball + Away * (0.5f * (Band.X + Band.Y));
	OutTarget.X = FMath::Clamp(OutTarget.X, -(SoccerPitch::HalfLength - Inset), SoccerPitch::HalfLength - Inset);
	OutTarget.Y = FMath::Clamp(OutTarget.Y, -(SoccerPitch::HalfWidth - Inset), SoccerPitch::HalfWidth - Inset);
	OutTarget.Z = Referee.Z;
	return (Dist < Band.X || Dist > Band.Y) && FVector::Dist2D(Referee, OutTarget) > Deadzone;
}

FVector ASoccerReferee::ComputeCardSpot(const FVector& OffenderLocation, float Distance)
{
	const FVector Forward = (-ASoccerPlayerController::CardCutOffset * FVector(1.f, 1.f, 0.f)).GetSafeNormal(); // camera to offender, on the ground
	const FVector Left = FVector::CrossProduct(Forward, FVector::UpVector); // UE is left-handed: Up x Forward is the right-hand side
	return OffenderLocation + Left * Distance;
}

FVector ASoccerReferee::ComputeFreeKickStand(const FVector& Spot, const FVector& Goal)
{
	const FVector Dir = ((Goal - Spot) * FVector(1.f, 1.f, 0.f)).GetSafeNormal(UE_SMALL_NUMBER, FVector::ForwardVector);
	FVector Side(-Dir.Y, Dir.X, 0.f);
	if (Side.Y * Spot.Y > 0.f)
	{
		Side = -Side; // towards the middle of the pitch, away from the wall
	}
	FVector Stand = Spot + Dir * 300.f + Side * 520.f;
	Stand.X = FMath::Clamp(Stand.X, -(SoccerPitch::HalfLength - 150.f), SoccerPitch::HalfLength - 150.f);
	Stand.Y = FMath::Clamp(Stand.Y, -(SoccerPitch::HalfWidth - 150.f), SoccerPitch::HalfWidth - 150.f);
	return Stand;
}

float ASoccerReferee::StepSpeed(float Speed, float Distance, float DeltaSeconds, const FVector& Gaits, float SpeedUp, float SlowDown)
{
	float Want = Distance <= 0.f ? 0.f : (Distance < 400.f ? Gaits.X : (Distance < 1200.f ? Gaits.Y : Gaits.Z));
	Want = FMath::Min(Want, FMath::Sqrt(2.f * SlowDown * FMath::Max(Distance, 0.f)));
	return FMath::FInterpConstantTo(Speed, Want, DeltaSeconds, Want > Speed ? SpeedUp : SlowDown);
}

FVector ASoccerReferee::StepSteer(const FVector& Current, const FVector& Wanted, float Speed, float Distance, float DeltaSeconds)
{
	if (Current.IsNearlyZero())
	{
		return Wanted;
	}
	// The closer the target for his speed, the tighter the turn: with a fixed rate he would circle a spot he cannot turn in to.
	const float Rate = 5.f + 4.f * Speed / FMath::Max(Distance, 10.f);
	return FMath::Lerp(Current, Wanted, 1.f - FMath::Exp(-Rate * DeltaSeconds)).GetSafeNormal2D(UE_SMALL_NUMBER, Wanted);
}

FVector ASoccerReferee::StepOffLine(const FVector& Spot, const FVector& A, const FVector& B, float Clearance)
{
	const FVector Flat(1.f, 1.f, 0.f);
	const FVector Closest = FMath::ClosestPointOnSegment(Spot * Flat, A * Flat, B * Flat);
	FVector Away = Spot * Flat - Closest;
	const float Dist = Away.Size();
	if (Dist >= Clearance)
	{
		return Spot;
	}
	if (Dist < 1.f) // right on it: step to the side
	{
		const FVector Along = ((B - A) * Flat).GetSafeNormal(UE_SMALL_NUMBER, FVector::ForwardVector);
		Away = FVector(-Along.Y, Along.X, 0.f);
	}
	const FVector Out = Closest + Away.GetSafeNormal() * Clearance;
	return FVector(Out.X, Out.Y, Spot.Z);
}

FVector ASoccerReferee::FollowSpot(const ASoccerBall& Ball, const FVector2f& Band) const
{
	const FVector BallAt = Ball.GetActorLocation();
	FVector Spot;
	ComputeFollowTarget(GetActorLocation(), BallAt, Band, Spot); // always the middle of the band: he adjusts with small steps instead of waiting to be left behind
	if (!Ball.Dribbler)
	{
		Spot = StepOffLine(Spot, BallAt, BallAt + Ball.GetVelocity() * 1.2f, 300.f);
	}
	for (TActorIterator<ASoccerCharacter> It(GetWorld()); It; ++It)
	{
		if (It->bIsReferee)
		{
			continue;
		}
		if (Ball.Dribbler && *It != Ball.Dribbler && It->Team == Ball.Dribbler->Team)
		{
			Spot = StepOffLine(Spot, BallAt, It->GetActorLocation(), 200.f);
		}
		Spot = StepOffLine(Spot, It->GetActorLocation(), It->GetActorLocation() + It->GetVelocity() * 0.7f, 250.f); // where he is running, too
	}
	Spot.X = FMath::Clamp(Spot.X, -(SoccerPitch::HalfLength - 150.f), SoccerPitch::HalfLength - 150.f);
	Spot.Y = FMath::Clamp(Spot.Y, -(SoccerPitch::HalfWidth - 150.f), SoccerPitch::HalfWidth - 150.f);
	return Spot;
}

#if !UE_BUILD_SHIPPING
void ASoccerReferee::TickDebugCamera()
{
	APlayerController* PC = GetWorld()->GetFirstPlayerController();
	if (!PC || !CVarRefereeCam.GetValueOnGameThread())
	{
		if (PC && DebugCamera)
		{
			PC->SetViewTarget(DebugReturnTo.Get()); // none: the engine picks the pawn
			DebugCamera->Destroy();
			DebugCamera = nullptr;
		}
		return;
	}
	if (!DebugCamera)
	{
		DebugReturnTo = PC->GetViewTarget();
		DebugCamera = GetWorld()->SpawnActor<ACameraActor>();
		DebugCamera->GetCameraComponent()->SetFieldOfView(50.f);
	}
	const FVector At = GetActorLocation() + FVector(0.f, -620.f, 130.f);
	DebugCamera->SetActorLocationAndRotation(At, (GetActorLocation() - At).Rotation());
	if (PC->GetViewTarget() != DebugCamera)
	{
		PC->SetViewTarget(DebugCamera);
	}
	const float Now = GetWorld()->GetTimeSeconds();
	if (Now >= NextDebugLog)
	{
		NextDebugLog = Now + 0.1f;
		UE_LOG(LogSoccerReferee, Display, TEXT("RefereeCam: %.1f s, %.0f cm/s, asked %.0f, moving %.0f deg off his facing"), Now, GetVelocity().Size2D(), Speed,
			GetVelocity().Size2D() > 5.f ? FMath::Abs(FMath::FindDeltaAngleDegrees(GetActorRotation().Yaw, GetVelocity().Rotation().Yaw)) : 0.0);
	}
}
#endif

void ASoccerReferee::StandAt(const FVector& Spot, const FVector& Look)
{
	bHasStand = true;
	StandSpot = Spot;
	StandLook = Look;
}

void ASoccerReferee::PlaceAtStand()
{
	if (!bHasStand || State != EState::Following)
	{
		return;
	}
	if (FVector::Dist2D(GetActorLocation(), StandSpot) > 40.f)
	{
		StopAnimMontage();
		SetActorLocation(FVector(StandSpot.X, StandSpot.Y, GetActorLocation().Z), false, nullptr, ETeleportType::TeleportPhysics);
		GetCharacterMovement()->StopMovementImmediately();
		Speed = 0.f;
		bMoving = bFacingRun = false;
	}
	SetActorRotation(FRotator(0.f, (StandLook - GetActorLocation()).Rotation().Yaw, 0.f));
}

void ASoccerReferee::MoveTo(const FVector& Target, const FVector& Look, float StartDistance, float DeltaSeconds)
{
	const FVector To = (Target - GetActorLocation()) * FVector(1.f, 1.f, 0.f);
	const float Dist = To.Size();
	Speed = FMath::Min(Speed, GetVelocity().Size2D() + SpeedUp * 0.2f); // blocked by someone: pick up speed again from what he really does
	bMoving = Dist > (bMoving ? 35.f : StartDistance);
	bFacingRun = bMoving && Dist > (bFacingRun ? 450.f : 900.f);

	if (bMoving)
	{
		TArray<FVector> Players;
		for (TActorIterator<ASoccerCharacter> It(GetWorld()); It; ++It)
		{
			if (*It != this && FVector::Dist2D(It->GetActorLocation(), Target) > 90.f) // someone on the spot itself cannot be avoided: walk up to him, not round him
			{
				Players.Add(It->GetActorLocation());
			}
		}
		const FVector Wanted = USoccerSetPieceComponent::SteerAround(GetActorLocation(), Target, Players);
		SteerDir = StepSteer(SteerDir, Wanted, Speed, Dist, DeltaSeconds);
	}
	// A new target behind him: slow to a walk through the turn instead of skidding round at full speed.
	const bool bTurning = Speed > GaitSpeeds.X && FVector::DotProduct(GetVelocity().GetSafeNormal2D(), To.GetSafeNormal()) < 0.2f;
	// To a card he hurries: he runs until the last few metres and jogs those.
	const FVector Gaits = State == EState::RunningIn ? FVector(GaitSpeeds.Y, GaitSpeeds.Z, GaitSpeeds.Z) : GaitSpeeds;
	Speed = StepSpeed(Speed, !bMoving ? 0.f : (bTurning ? FMath::Min(Dist, 300.f) : Dist), DeltaSeconds, Gaits, SpeedUp, SlowDown);
	if (Speed > 1.f)
	{
		AddMovementInput(SteerDir, Speed / FMath::Max(GetCharacterMovement()->MaxWalkSpeed, 1.f));
	}
	else
	{
		SteerDir = FVector::ZeroVector;
	}
	const FVector Facing = bFacingRun ? SteerDir : (Look - GetActorLocation()) * FVector(1.f, 1.f, 0.f);
	if (!Facing.IsNearlyZero(0.1f))
	{
		SetActorRotation(FMath::RInterpConstantTo(GetActorRotation(), FRotator(0.f, Facing.Rotation().Yaw, 0.f), DeltaSeconds, TurnSpeed));
	}
}

void ASoccerReferee::StartCardSequence(ASoccerCharacter* InOffender, ECardType Card, FSimpleDelegate OnFinished)
{
	if (State != EState::Following || !InOffender)
	{
		OnFinished.ExecuteIfBound(); // nothing to show: hand play back rather than hang the stoppage
		return;
	}
	Offender = InOffender;
	PendingCard = Card;
	Finished = OnFinished;
	State = EState::RunningIn;
	RunInStart = GetWorld()->GetTimeSeconds();
	bRaised = bReacted = false;
	UE_LOG(LogSoccerReferee, Display, TEXT("Referee: running %.0f cm to %s for a %s card"), FVector::Dist2D(GetActorLocation(), InOffender->GetActorLocation()),
		*InOffender->GetName(), Card == ECardType::Red ? TEXT("red") : TEXT("yellow"));
}

void ASoccerReferee::ArriveAndShow()
{
	State = EState::Showing;
	const float Now = GetWorld()->GetTimeSeconds();
	const float Length = PlaySoccerMontage(CardMontage, 1.f, NAME_None, 0.f, 0.f);
	UE_LOG(LogSoccerReferee, Display, TEXT("Referee: arrived after %.1fs, card montage %.2fs"), Now - RunInStart, Length);
	// No notify in the clip (or no clip): raise the card at 40% of it, or almost at once, so the sequence always ends.
	RaiseDeadline = Now + (Length > 0.f ? Length * 0.4f : 0.3f);
	MontageEnd = Now + FMath::Max(Length, 0.3f);
	ShowEnd = TNumericLimits<float>::Max();
	if (ASoccerPlayerController* PC = Cast<ASoccerPlayerController>(GetWorld()->GetFirstPlayerController()); PC && Offender.IsValid())
	{
		PC->StartCardShots(this, Offender.Get()); // from here, so that the picture has him reach for the card and not only the card in the air
	}
}

float ASoccerReferee::GetCardUpSeconds() const
{
	return State == EState::Showing && bRaised ? float(GetWorld()->GetTimeSeconds()) - RaisedAt : -1.f;
}

void ASoccerReferee::OnCardRaised()
{
	if (State != EState::Showing || bRaised)
	{
		return;
	}
	bRaised = true;
	const float Now = GetWorld()->GetTimeSeconds();
	RaisedAt = Now;
	ShowEnd = FMath::Max(MontageEnd, Now + CardHoldSeconds);
	if (USkeletalMeshComponent* Body = GetBodyMesh())
	{
		CardProp->AttachToComponent(Body, FAttachmentTransformRules::SnapToTargetNotIncludingScale, CardBone);
	}
	CardProp->SetRelativeLocationAndRotation(CardOffset, CardRotation.Quaternion() * FQuat(FVector::UpVector, HALF_PI)); // CardRotation stands it up side-on to him; the player he shows it to must see its face
	CardProp->SetRelativeScale3D(FVector(CardScale));
	// SM_Card holds both colours in two slots; show the one asked for by putting its material on both.
	UMaterialInterface* Mat = PendingCard == ECardType::Red ? RedCardMaterial.Get() : YellowCardMaterial.Get();
	for (int32 Slot = 0; Mat && Slot < CardProp->GetNumMaterials(); ++Slot)
	{
		CardProp->SetMaterial(Slot, Mat);
	}
	CardProp->SetVisibility(true);
	if (ASoccerGameState* GS = GetWorld()->GetGameState<ASoccerGameState>())
	{
		GS->ShowCard(Offender.Get(), PendingCard);
	}
	UE_LOG(LogSoccerReferee, Display, TEXT("Referee: card up (%s)"), PendingCard == ECardType::Red ? TEXT("red") : TEXT("yellow"));
}

void ASoccerReferee::AbortCardSequence()
{
	if (State == EState::Following)
	{
		return;
	}
	Finished.Unbind();
	CardProp->SetVisibility(false);
	if (ASoccerCharacter* O = Offender.Get(); O && bReacted && O->GetBodyMesh()->GetAnimInstance())
	{
		O->GetBodyMesh()->GetAnimInstance()->Montage_Stop(0.3f, O->ArgueMontage);
	}
	State = EState::Following;
}

void ASoccerReferee::Finish()
{
	CardProp->SetVisibility(false); // stays on the hand bone, hidden; the next card re-attaches it
	if (ASoccerCharacter* O = Offender.Get(); O && bReacted && O->GetBodyMesh()->GetAnimInstance())
	{
		O->GetBodyMesh()->GetAnimInstance()->Montage_Stop(0.3f, O->ArgueMontage); // he has to walk now
	}
	State = EState::Following;
	FSimpleDelegate Done = MoveTemp(Finished);
	Finished.Unbind();
	Done.ExecuteIfBound();
}

void ASoccerReferee::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
#if !UE_BUILD_SHIPPING
	TickDebugCamera();
#endif
	const float Now = GetWorld()->GetTimeSeconds();
	switch (State)
	{
	case EState::Following:
	{
		const ASoccerGameState* GS = GetWorld()->GetGameState<ASoccerGameState>();
		const ASoccerGameMode* Mode = GetWorld()->GetAuthGameMode<ASoccerGameMode>();
		const ASoccerBall* Ball = GetBall();
		if (bHasStand)
		{
			MoveTo(StandSpot, StandLook, 60.f, DeltaSeconds);
		}
		else if (Ball && Mode && Mode->Fouls && GS && GS->MatchPhase == EMatchPhase::Playing)
		{
			MoveTo(FollowSpot(*Ball, Mode->Fouls->GetRules().RefereeDistance), Ball->GetActorLocation(), 250.f, DeltaSeconds);
		}
		else
		{
			// Slows down and watches: the player he has just carded while they argue, otherwise the ball.
			const AActor* Watch = GS && GS->MatchPhase == EMatchPhase::Stoppage && Offender.IsValid() ? static_cast<const AActor*>(Offender.Get()) : Ball;
			MoveTo(GetActorLocation(), Watch ? Watch->GetActorLocation() : GetActorLocation(), 250.f, DeltaSeconds);
		}
		break;
	}
	case EState::RunningIn:
	{
		const ASoccerCharacter* O = Offender.Get();
		if (!O)
		{
			Finish();
			break;
		}
		const FVector Target = ComputeCardSpot(O->GetActorLocation(), ApproachDistance);
		MoveTo(Target, O->GetActorLocation(), 60.f, DeltaSeconds);
		const bool bFacing = FVector::DotProduct(GetActorForwardVector(), (O->GetActorLocation() - GetActorLocation()).GetSafeNormal2D()) > 0.95f;
		// Two bodies touch at 68 cm: if someone is on the spot, next to him is there.
		const bool bThere = (!bMoving && Speed < 20.f) || (FVector::Dist2D(GetActorLocation(), Target) < 90.f && GetVelocity().Size2D() < 20.f);
		if (bThere && bFacing)
		{
			Speed = 0.f;
			ArriveAndShow();
		}
		else if (Now - RunInStart > RunInTimeout)
		{
			UE_LOG(LogSoccerReferee, Warning, TEXT("Referee: run-in timed out %.0f cm short, showing the card from there"), FVector::Dist2D(GetActorLocation(), Target));
			ArriveAndShow();
		}
		break;
	}
	case EState::Showing:
		if (const ASoccerCharacter* O = Offender.Get())
		{
			MoveTo(GetActorLocation(), O->GetActorLocation(), 60.f, DeltaSeconds); // stands, and keeps facing the offender
		}
		if (!bRaised && Now >= RaiseDeadline)
		{
			OnCardRaised();
		}
		if (ASoccerCharacter* O = Offender.Get(); O && !bReacted && PendingCard == ECardType::Yellow && GetCardUpSeconds() > 0.7f && !O->IsDowned())
		{
			bReacted = true; // "me?" After a red one USoccerConfrontationComponent has him argue or shove
			O->PlaySoccerMontage(O->ArgueMontage, 1.f, NAME_None, 0.f, 0.f);
		}
		if (bRaised && Now >= ShowEnd)
		{
			Finish();
		}
		break;
	}
}
