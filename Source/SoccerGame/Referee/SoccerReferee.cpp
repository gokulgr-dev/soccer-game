#include "Referee/SoccerReferee.h"
#include "AI/SoccerFormation.h"
#include "Animation/AnimMontage.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Rules/SoccerFoulComponent.h"
#include "SoccerBall.h"
#include "SoccerGameMode.h"
#include "SoccerGameState.h"
#include "SoccerPlayerController.h"
#include "UObject/ConstructorHelpers.h"

DEFINE_LOG_CATEGORY_STATIC(LogSoccerReferee, Log, All);

ASoccerReferee::ASoccerReferee()
{
	bIsReferee = true;
	AutoPossessAI = EAutoPossessAI::Disabled; // driven from Tick, never by an AI controller
	GetCharacterMovement()->bRunPhysicsWithNoController = true; // otherwise AddMovementInput does nothing without a controller
	RunSpeed = 450.f;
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

void ASoccerReferee::MoveToward(const FVector& Target, bool bRun)
{
	SetSprinting(bRun);
	AddMovementInput((Target - GetActorLocation()).GetSafeNormal2D(), 1.f);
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
	bRaised = false;
	UE_LOG(LogSoccerReferee, Display, TEXT("Referee: running %.0f cm to %s for a %s card"), FVector::Dist2D(GetActorLocation(), InOffender->GetActorLocation()),
		*InOffender->GetName(), Card == ECardType::Red ? TEXT("red") : TEXT("yellow"));
}

void ASoccerReferee::ArriveAndShow()
{
	SetSprinting(false);
	GetCharacterMovement()->StopMovementImmediately();
	if (const ASoccerCharacter* O = Offender.Get())
	{
		const FVector To = O->GetActorLocation() - GetActorLocation();
		SetActorRotation(FRotator(0.f, To.Rotation().Yaw, 0.f));
	}
	State = EState::Showing;
	const float Now = GetWorld()->GetTimeSeconds();
	const float Length = PlaySoccerMontage(CardMontage, 1.f, NAME_None, 0.f, 0.f);
	UE_LOG(LogSoccerReferee, Display, TEXT("Referee: arrived after %.1fs, card montage %.2fs"), Now - RunInStart, Length);
	// No notify in the clip (or no clip): raise the card at 40% of it, or almost at once, so the sequence always ends.
	RaiseDeadline = Now + (Length > 0.f ? Length * 0.4f : 0.3f);
	MontageEnd = Now + FMath::Max(Length, 0.3f);
	ShowEnd = TNumericLimits<float>::Max();
}

void ASoccerReferee::OnCardRaised()
{
	if (State != EState::Showing || bRaised)
	{
		return;
	}
	bRaised = true;
	const float Now = GetWorld()->GetTimeSeconds();
	ShowEnd = FMath::Max(MontageEnd, Now + CardHoldSeconds);
	if (USkeletalMeshComponent* Body = GetBodyMesh())
	{
		CardProp->AttachToComponent(Body, FAttachmentTransformRules::SnapToTargetNotIncludingScale, CardBone);
	}
	CardProp->SetRelativeLocationAndRotation(CardOffset, CardRotation);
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
	State = EState::Following;
}

void ASoccerReferee::Finish()
{
	CardProp->SetVisibility(false); // stays on the hand bone, hidden; the next card re-attaches it
	State = EState::Following;
	FSimpleDelegate Done = MoveTemp(Finished);
	Finished.Unbind();
	Done.ExecuteIfBound();
}

void ASoccerReferee::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	const float Now = GetWorld()->GetTimeSeconds();
	switch (State)
	{
	case EState::Following:
	{
		const ASoccerGameState* GS = GetWorld()->GetGameState<ASoccerGameState>();
		const ASoccerGameMode* Mode = GetWorld()->GetAuthGameMode<ASoccerGameMode>();
		const ASoccerBall* Ball = GetBall();
		FVector Target;
		if (Ball && Mode && Mode->Fouls && GS && GS->MatchPhase == EMatchPhase::Playing
			&& ComputeFollowTarget(GetActorLocation(), Ball->GetActorLocation(), Mode->Fouls->GetRules().RefereeDistance, Target))
		{
			MoveToward(Target, FVector::Dist2D(GetActorLocation(), Target) > 600.f);
		}
		else
		{
			SetSprinting(false);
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
		FVector Target = ComputeCardSpot(O->GetActorLocation(), ApproachDistance);
		Target.Z = GetActorLocation().Z;
		const float ToTarget = FVector::Dist2D(GetActorLocation(), Target);
		if (ToTarget < 80.f)
		{
			ArriveAndShow();
		}
		else if (Now - RunInStart > RunInTimeout)
		{
			UE_LOG(LogSoccerReferee, Warning, TEXT("Referee: run-in timed out, teleporting to the offender"));
			SetActorLocation(Target, false, nullptr, ETeleportType::TeleportPhysics);
			ArriveAndShow();
		}
		else
		{
			MoveToward(Target, ToTarget > 500.f);
		}
		break;
	}
	case EState::Showing:
		if (!bRaised && Now >= RaiseDeadline)
		{
			OnCardRaised();
		}
		if (bRaised && Now >= ShowEnd)
		{
			Finish();
		}
		break;
	}
}
