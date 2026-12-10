#include "SoccerAnimInstance.h"
#include "SoccerCharacter.h"
#include "KismetAnimationLibrary.h"
#include "GameFramework/CharacterMovementComponent.h"

void USoccerAnimInstance::MapLocomotionSpeed(float InGroundSpeed, float AnimSpeedScale, float& OutAnimSpeed, float& OutPlayRate)
{
	const float Scale = FMath::Max(AnimSpeedScale, 0.1f);
	OutAnimSpeed = InGroundSpeed / Scale;
	OutPlayRate = Scale;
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
