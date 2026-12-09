#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "SoccerBall.generated.h"

class USphereComponent;
class UStaticMeshComponent;
class ASoccerCharacter;

UCLASS()
class SOCCERGAME_API ASoccerBall : public AActor
{
	GENERATED_BODY()

public:
	ASoccerBall();

	/** Chaos-simulated ball. Swap the mesh for SM_Ball in a Blueprint child. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Soccer")
	TObjectPtr<UStaticMeshComponent> Mesh;

	/** Overlap-only pickup radius for dribbling. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Soccer")
	TObjectPtr<USphereComponent> PickupSphere;

	/** Where the ball sits relative to the dribbler's root while attached. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer")
	FVector DribbleOffset = FVector(60.f, 0.f, -78.f);

	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category = "Soccer")
	TObjectPtr<ASoccerCharacter> Dribbler;

	/** Releases the ball from any dribbler and applies Impulse (velocity change, cm/s). */
	UFUNCTION(BlueprintCallable, Category = "Soccer")
	void Kick(FVector Impulse);

	UFUNCTION(BlueprintCallable, Category = "Soccer")
	void AttachToDribbler(ASoccerCharacter* Character);

	UFUNCTION(BlueprintCallable, Category = "Soccer")
	void Release();
};
