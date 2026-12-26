#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "SoccerTypes.h"
#include "SoccerFoulRules.generated.h"

class ASoccerCharacter;

/** What a tackle looked like at the moment of contact. Filled in by ASoccerCharacter (and by SEN-112's combat component). */
struct FTackleReport
{
	bool bTouchedBallFirst = true;
	bool bFromBehind = false;
	bool bAggressive = false;
	bool bStomp = false;
};

struct FFoulVerdict
{
	bool bFoul = false;
	ECardType Card = ECardType::None;
};

/** A foul that stops play: who, where, and who gets the free kick. */
struct FFoulCall
{
	TWeakObjectPtr<ASoccerCharacter> Offender;
	TWeakObjectPtr<ASoccerCharacter> Victim;
	FVector Spot = FVector::ZeroVector;
	ETeam FouledTeam = ETeam::Cat;
	ECardType Card = ECardType::None;
};

/**
 * Foul and card thresholds (SEN-113), kept in a data asset (DA_FoulRules) so they can be tuned without recompiling.
 * With no asset assigned the class defaults below apply, which are the rules from the issue.
 */
UCLASS(BlueprintType)
class SOCCERGAME_API USoccerFoulRules : public UPrimaryDataAsset
{
	GENERATED_BODY()

public:
	/** Card for an aggressive (slide / flying kick) tackle. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Cards")
	ECardType AggressiveCard = ECardType::Yellow;

	/** Card for an aggressive tackle from behind. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Cards")
	ECardType AggressiveFromBehindCard = ECardType::Red;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Cards")
	ECardType StompCard = ECardType::Red;

	/** A yellow for a player who already has a yellow becomes a red. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Cards")
	bool bSecondYellowIsRed = true;

	/** The victim counts as tackled from behind when dot(victim forward, attacker to victim) is above this (1 = squarely from behind). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Foul", meta = (ClampMin = "-1", ClampMax = "1"))
	float FromBehindMinDot = 0.5f;

	/** During a tackle window, an opponent within this distance (cm, plus the tackle's reach bonus) is hit. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Foul", meta = (ClampMin = "0"))
	float ContactReach = 110.f;

	/** The referee trails the ball at this distance band (cm), 15 to 20 m. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Referee")
	FVector2f RefereeDistance = FVector2f(1500.f, 2000.f);

	/** After a foul with no card the camera cuts to the free kick no sooner than this (s), even if everyone is in place. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Flow", meta = (ClampMin = "0"))
	float NoCardPauseSeconds = 1.5f;

	/** The wall, and every other opponent, stands this far (cm) from the free-kick spot until the kick; beside a line, where the wall shifts inside, up to 60 cm less. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Flow", meta = (ClampMin = "0"))
	float FreeKickWallDistance = 400.f;

	/**
	 * An AI plain tackle that bumps a player without winning the ball counts as a foul. Off by default: the AI chases carriers from
	 * behind all the time, which gave a free kick every ~7 s. AI aggressive tackles (SEN-112) are always called, and so are the human's.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Foul")
	bool bAIPlainContactIsFoul = false;

	/**
	 * After a free kick, a plain tackle that hits the player without the ball is not called for this long (s), so play can
	 * open up again. Without it, opponents standing 4 m off lunge at once and the match loops foul, free kick, foul.
	 * Aggressive tackles and stomps are always called.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Flow", meta = (ClampMin = "0"))
	float RestartGraceSeconds = 3.f;

	/** A foul stoppage that has not ended after this long (s) is ended anyway, so a stuck referee cannot hang the match. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Flow", meta = (ClampMin = "1"))
	float MaxStoppageSeconds = 20.f; // run-in timeout 9 + card montage ~3 + hold 2.5, with room to spare

	/** Foul and card for a tackle. PriorCard is the offender's card before this tackle. Pure, so the tests can run it without a world. */
	FFoulVerdict Judge(const FTackleReport& Report, ECardType PriorCard) const;

	/** True if the victim, facing VictimForward at VictimLocation, was hit from behind by someone at AttackerLocation. */
	bool IsFromBehind(const FVector& AttackerLocation, const FVector& VictimLocation, const FVector& VictimForward) const;

	/** Free-kick spot for a foul at Location: on the pitch, 1 m inside the lines, ball height. */
	static FVector ComputeFreeKickSpot(const FVector& Location);
};
