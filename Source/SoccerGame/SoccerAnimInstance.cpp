#include "SoccerAnimInstance.h"
#include "SoccerCharacter.h"
#include "KismetAnimationLibrary.h"
#include "GameFramework/CharacterMovementComponent.h"

void USoccerAnimInstance::MapLocomotionSpeed(float InGroundSpeed, float AnimSpeedScale, float& OutAnimSpeed, float& OutPlayRate)
{
	const float Scale = FMath::Max(AnimSpeedScale, 0.1f);
	OutAnimSpeed = InGroundSpeed / Scale;
	// Full rate from a walk up; standing still stays at 1x so an idle Cat doesn't fidget 1.5x fast.
	OutPlayRate = FMath::GetMappedRangeValueClamped(FVector2f(0.f, 50.f), FVector2f(1.f, Scale), OutAnimSpeed);
}

void USoccerAnimInstance::NativeInitializeAnimation()
{
	Super::NativeInitializeAnimation();
	OwnerCharacter = Cast<ASoccerCharacter>(TryGetPawnOwner());
	if (OwnerCharacter)
	{
		LocomotionBlendSpace = OwnerCharacter->LocomotionBlendSpace;
	}
}

void USoccerAnimInstance::NativeUpdateAnimation(float DeltaSeconds)
{
	Super::NativeUpdateAnimation(DeltaSeconds);
	if (!OwnerCharacter)
	{
		return; // animation preview, or a mesh not on a SoccerCharacter
	}

	const FVector Velocity = OwnerCharacter->GetVelocity();
	GroundSpeed = Velocity.Size2D();
	Direction = UKismetAnimationLibrary::CalculateDirection(Velocity, OwnerCharacter->GetActorRotation());
	bIsInAir = OwnerCharacter->GetCharacterMovement()->IsFalling();
	MapLocomotionSpeed(GroundSpeed, OwnerCharacter->AnimSpeedScale, AnimSpeed, LocomotionPlayRate);
}
