#include "SoccerCharacter.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "GameFramework/CharacterMovementComponent.h"

ASoccerCharacter::ASoccerCharacter()
{
	PrimaryActorTick.bCanEverTick = true;

	// Same capsule and speeds for both teams; only the look differs (SEN-98 audit).
	GetCapsuleComponent()->InitCapsuleSize(34.f, 90.f);
	GetMesh()->SetRelativeLocationAndRotation(FVector(0.f, 0.f, -90.f), FRotator(0.f, -90.f, 0.f));

	bUseControllerRotationYaw = false;
	UCharacterMovementComponent* Move = GetCharacterMovement();
	Move->bOrientRotationToMovement = true;
	Move->RotationRate = FRotator(0.f, 720.f, 0.f);
	Move->MaxWalkSpeed = 408.f; // Duck's natural sprint; jog/sprint gating is SEN-106
	Move->MaxAcceleration = 1500.f;
}

void ASoccerCharacter::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);

	USkeletalMeshComponent* Body = GetMesh();
	TArray<USkeletalMeshComponent*> Parts;
	GetComponents(Parts);
	for (USkeletalMeshComponent* Part : Parts)
	{
		if (Part == Body || Part->GetAnimClass() || Part->ComponentHasTag(TEXT("NoLeaderPose")))
		{
			continue;
		}
		Part->SetLeaderPoseComponent(Body);
	}
}

void ASoccerCharacter::BeginPlay()
{
	Super::BeginPlay();
	Stamina = MaxStamina;
}

void ASoccerCharacter::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	if (!bDebugRun)
	{
		return;
	}
	DebugRunTime += DeltaSeconds;
	// A slow turn (~25 deg/s) keeps the run mostly straight; 4 s jog, then 4 s sprint.
	const float Yaw = FMath::DegreesToRadians(DebugRunTime * 25.f);
	const float Scale = FMath::Fmod(DebugRunTime, 8.f) < 4.f ? 0.44f : 1.f; // 0.44 * 408 ~ Duck jog 178
	AddMovementInput(FVector(FMath::Cos(Yaw), FMath::Sin(Yaw), 0.f), Scale);
}

float ASoccerCharacter::PlaySoccerMontage(UAnimMontage* Montage, float PlayRate, FName Section)
{
	// shortcut: no queueing or priority; a new montage interrupts the current one. Upgrade when combat (SEN-112) needs layering.
	return Montage ? PlayAnimMontage(Montage, PlayRate, Section) : 0.f;
}
