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

	USkeletalMeshComponent* Body = GetBodyMesh();
	// MetaHuman parts default to OnlyTickPoseWhenRendered. The body drives gameplay (root-motion montages must
	// finish off-screen), so it always ticks its pose; bones still refresh only when rendered.
	Body->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPose;
	TArray<USkeletalMeshComponent*> Parts;
	GetComponents(Parts);
	for (USkeletalMeshComponent* Part : Parts)
	{
		if (Part != Body && Part->GetAnimClass() && Part->GetAttachParent() == Body)
		{
			// The Face copies Body's pose in its own ABP. With its own bounds it can go stale off-screen and then never
			// count as rendered again (a faceless player once it runs back into view); Body's bounds keep it in step.
			Part->bUseAttachParentBound = true;
		}
		// Only parts skinned to Body's skeleton hang directly off Body; the Cat's face fur hangs off HeadAnchor instead.
		if (Part == Body || Part->GetAttachParent() != Body || Part->LeaderPoseComponent.IsValid()
			|| Part->GetAnimClass() || Part->ComponentHasTag(TEXT("NoLeaderPose")))
		{
			continue;
		}
		Part->SetLeaderPoseComponent(Body);
	}
}

USkeletalMeshComponent* ASoccerCharacter::GetBodyMesh() const
{
	TArray<USkeletalMeshComponent*> Parts;
	GetComponents(Parts);
	for (USkeletalMeshComponent* Part : Parts)
	{
		if (Part->GetFName() == TEXT("Body"))
		{
			return Part;
		}
	}
	return GetMesh();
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
	const float Before = FMath::Fmod(DebugRunTime, 16.f);
	DebugRunTime += DeltaSeconds;
	const float Phase = FMath::Fmod(DebugRunTime, 16.f);
	if (bDebugMontages && Phase >= 8.f)
	{
		// Stand still for the montages: barge at 8 s, celebration at 11 s.
		if (Before < 8.f) { PlaySoccerMontage(BargeMontage); }
		if (Before < 11.f && Phase >= 11.f) { PlaySoccerMontage(CelebrationMontage); }
		return;
	}
	// Tight circles at 90 deg/s (radius ~1 m jogging, ~2.6 m sprinting) so a fixed camera keeps them in frame; 4 s jog, then 4 s sprint.
	const float Yaw = FMath::DegreesToRadians(90.f + DebugRunTime * 90.f);
	const float Scale = FMath::Fmod(DebugRunTime, 8.f) < 4.f ? 0.44f : 1.f; // 0.44 * 408 ~ Duck jog 178
	AddMovementInput(FVector(FMath::Cos(Yaw), FMath::Sin(Yaw), 0.f), Scale);
}

float ASoccerCharacter::PlaySoccerMontage(UAnimMontage* Montage, float PlayRate, FName Section)
{
	// shortcut: no queueing or priority; a new montage interrupts the current one. Upgrade when combat (SEN-112) needs layering.
	// shortcut: montage root motion is extracted on Body but CharacterMovement reads CharacterMesh0, so it never moves the
	// capsule (moves play in place). Fix for SEN-112: move the MetaHuman parts under CharacterMesh0 and animate that.
	USkeletalMeshComponent* Body = GetBodyMesh();
	UAnimInstance* Anim = Body ? Body->GetAnimInstance() : nullptr;
	if (!Montage || !Anim)
	{
		return 0.f;
	}
	const float Length = Anim->Montage_Play(Montage, PlayRate);
	if (Length > 0.f && Section != NAME_None)
	{
		Anim->Montage_JumpToSection(Section, Montage);
	}
	return Length;
}
