#pragma once

#include "CoreMinimal.h"
#include "SoccerCharacter.h"
#include "SoccerReferee.generated.h"

class UStaticMeshComponent;
class UMaterialInstanceDynamic;

/**
 * The referee (SEN-113): an ASoccerCharacter so it reuses the MetaHuman, ABP and montage plumbing, but it plays for nobody
 * (bIsReferee: every team loop skips it, it never touches the ball and no AI controller drives it).
 * It trails the ball at the rules' 15-20 m band; on a foul it runs to the offender, shows the card and hands play back.
 */
UCLASS()
class SOCCERGAME_API ASoccerReferee : public ASoccerCharacter
{
	GENERATED_BODY()

public:
	ASoccerReferee();

	/** The Cheetah SH11 clip (SEN-111). Needs a SoccerCardShow notify at the raised-arm frame; without one the card is raised at 40% of the clip. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Referee")
	TObjectPtr<UAnimMontage> CardMontage;

	/** The card prop is attached here (MetaHuman right hand). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Referee")
	FName CardBone = TEXT("hand_r");

	/** Where the card sits in CardBone's space when it goes up (the bone axes differ per rig: MetaHuman hand_r vs the Cheetah's Wrist_R). SM_Card's pivot is the grip, its length runs along +Z. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Referee")
	FVector CardOffset = FVector::ZeroVector;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Referee")
	FRotator CardRotation = FRotator::ZeroRotator;

	/** Scale of SM_Card (19 x 35 cm at 1). Big enough to read from the broadcast camera. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Referee", meta = (ClampMin = "0.1"))
	float CardScale = 1.5f;

	/** The card stays up this long after it is raised (s): the camera cut and the HUD popup run for about this long. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Referee", meta = (ClampMin = "0"))
	float CardHoldSeconds = 2.5f;

	/** The referee stops this far from the offender (cm). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Referee", meta = (ClampMin = "0"))
	float ApproachDistance = 150.f;

	/** A run-in that takes longer than this (s) ends with a teleport, so the match cannot hang on a blocked referee. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Referee", meta = (ClampMin = "1"))
	float RunInTimeout = 8.f;

	/** Runs to the offender, shows Card, then calls OnFinished. At most one sequence at a time; a second call is ignored. */
	void StartCardSequence(ASoccerCharacter* Offender, ECardType Card, FSimpleDelegate OnFinished);

	/** Drops a running sequence without calling its OnFinished: the stoppage was ended from outside (failsafe), so a stale callback must not end a later one. */
	void AbortCardSequence();

	/** Called by the SoccerCardShow notify when the card is up (or by the timer if the clip has no notify). Raises the card prop and tells the GameState. */
	void OnCardRaised();

	bool IsCarding() const { return State != EState::Following; }

	/**
	 * Where the referee stands to show a card: Distance to the left of the card camera's shot at the offender (ASoccerPlayerController::CardCutOffset),
	 * at right angles to its view, so the shot holds both of them. Running in from the camera's side would put the referee against the lens.
	 */
	static FVector ComputeCardSpot(const FVector& OffenderLocation, float Distance);

	/**
	 * Where the referee should stand to trail the ball: Ball plus the referee's own bearing from the ball, at the middle of the
	 * distance band, kept inside the pitch. Returns false while the referee is already inside the band (or at the clamped target).
	 */
	static bool ComputeFollowTarget(const FVector& Referee, const FVector& Ball, const FVector2f& Band, FVector& OutTarget);

	virtual void Tick(float DeltaSeconds) override;

private:
	enum class EState : uint8 { Following, RunningIn, Showing };

	void MoveToward(const FVector& Target, bool bRun);
	void ArriveAndShow();
	void Finish();

	EState State = EState::Following;
	TWeakObjectPtr<ASoccerCharacter> Offender;
	ECardType PendingCard = ECardType::None;
	FSimpleDelegate Finished;
	float RunInStart = 0.f;
	float RaiseDeadline = 0.f;
	float ShowEnd = 0.f;
	float MontageEnd = 0.f;
	bool bRaised = false;

	UPROPERTY()
	TObjectPtr<UStaticMeshComponent> CardProp;
	UPROPERTY()
	TObjectPtr<UMaterialInterface> YellowCardMaterial;
	UPROPERTY()
	TObjectPtr<UMaterialInterface> RedCardMaterial;
};
