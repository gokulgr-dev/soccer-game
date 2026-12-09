#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "SoccerTypes.h"
#include "SoccerGoal.generated.h"

class UBoxComponent;

UCLASS()
class SOCCERGAME_API ASoccerGoal : public AActor
{
	GENERATED_BODY()

public:
	ASoccerGoal();

	/** The team that scores when the ball enters this goal (the attackers, not the defenders). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer")
	ETeam ScoringTeam = ETeam::Cat;

	/** Covers the area behind the goal line. Size it to SM_Goal in L_Match. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Soccer")
	TObjectPtr<UBoxComponent> Trigger;

protected:
	UFUNCTION()
	void OnTriggerOverlap(UPrimitiveComponent* OverlappedComp, AActor* Other, UPrimitiveComponent* OtherComp,
		int32 OtherBodyIndex, bool bFromSweep, const FHitResult& Sweep);
};
