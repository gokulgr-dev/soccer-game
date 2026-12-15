#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Rules/SoccerFoulRules.h"
#include "SoccerFoulComponent.generated.h"

class ASoccerCharacter;

/**
 * Foul judge, on the GameMode (SEN-113). Every tackle reports here; a foul stops play through
 * ASoccerGameMode::BeginFoulStoppage (whistle, referee, card, free kick). SEN-112's combat component and SEN-114 call it too.
 */
UCLASS(ClassGroup = "Soccer", meta = (BlueprintSpawnableComponent))
class SOCCERGAME_API USoccerFoulComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	USoccerFoulComponent();

	/** The thresholds (DA_FoulRules). Null uses the USoccerFoulRules defaults. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Soccer")
	TObjectPtr<USoccerFoulRules> Rules;

	const USoccerFoulRules& GetRules() const { return Rules ? *Rules : *GetDefault<USoccerFoulRules>(); }

	/**
	 * Reports a tackle. Judges it, and if it is a foul stops play. Ignored (and not a foul) unless the match is being played,
	 * so a tackle in the net after a goal costs nothing. Returns the verdict.
	 */
	FFoulVerdict ReportTackle(ASoccerCharacter* Attacker, ASoccerCharacter* Victim, bool bTouchedBallFirst, bool bFromBehind, bool bAggressive, bool bStomp = false);
};
