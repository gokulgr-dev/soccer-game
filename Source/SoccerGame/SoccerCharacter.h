#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Character.h"
#include "SoccerTypes.h"
#include "SoccerCharacter.generated.h"

class UAnimMontage;

UCLASS()
class SOCCERGAME_API ASoccerCharacter : public ACharacter
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer")
	ETeam Team = ETeam::Cat;

	UPROPERTY(VisibleAnywhere, BlueprintReadWrite, Category = "Soccer")
	ECardType CardState = ECardType::None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer", meta = (ClampMin = "0"))
	float MaxStamina = 100.f;

	UPROPERTY(VisibleAnywhere, BlueprintReadWrite, Category = "Soccer")
	float Stamina = 100.f;

	/** Plays a montage on the body mesh; the MetaHuman parts follow through Leader Pose. Returns the length, 0 on failure. */
	UFUNCTION(BlueprintCallable, Category = "Soccer")
	float PlaySoccerMontage(UAnimMontage* Montage, float PlayRate = 1.f, FName Section = NAME_None);
};
