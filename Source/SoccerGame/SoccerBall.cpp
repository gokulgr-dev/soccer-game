#include "SoccerBall.h"
#include "Components/StaticMeshComponent.h"
#include "Components/CapsuleComponent.h"
#include "EngineUtils.h"
#include "Materials/MaterialInterface.h"
#include "UObject/ConstructorHelpers.h"
#include "SoccerCharacter.h"
#include "SoccerGameMode.h"
#include "SoccerGameState.h"

ASoccerBall::ASoccerBall()
{
	PrimaryActorTick.bCanEverTick = true;
	// After physics, so the ball steers from this frame's simulated position (and after the dribbler moved).
	PrimaryActorTick.TickGroup = TG_PostPhysics;

	Mesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Mesh"));
	RootComponent = Mesh;
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Sphere(TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	if (Sphere.Succeeded())
	{
		Mesh->SetStaticMesh(Sphere.Object);
	}
	Mesh->SetWorldScale3D(FVector(0.5f)); // engine sphere is 100 cm; arcade ball is 50 cm so it reads at broadcast distance
	// Panel-line ball material from Tools/ue_build_match_art.py; the engine sphere has none and renders black in shade.
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> BallMat(TEXT("/Game/Props/Ball/MI_Ball.MI_Ball"));
	if (BallMat.Succeeded())
	{
		Mesh->SetMaterial(0, BallMat.Object);
	}
	Mesh->SetCollisionProfileName(UCollisionProfile::PhysicsActor_ProfileName);
	// Players don't block the ball: the dribble steers it, and a capsule shove would fight that. Tackles use reach checks.
	Mesh->SetCollisionResponseToChannel(ECC_Pawn, ECR_Ignore);
	Mesh->SetSimulatePhysics(true);
	Mesh->BodyInstance.SetMassOverride(0.43f); // field only; SetMassOverrideInKg needs GEngine, which the CDO doesn't have
	Mesh->SetLinearDamping(0.4f);
	Mesh->SetAngularDamping(0.6f);
	Mesh->SetNotifyRigidBodyCollision(true);
}

void ASoccerBall::AttachToDribbler(ASoccerCharacter* Character)
{
	bDead = false;
	Dribbler = Character;
	LastToucher = Character;
	PassTarget = nullptr;
}

ASoccerCharacter* ASoccerBall::GetReceiver() const
{
	ASoccerCharacter* To = PassTarget.Get();
	const FVector Velocity = Mesh->GetPhysicsLinearVelocity();
	return To && !To->IsDowned() && Velocity.Size2D() > 200.f
		&& FVector::DotProduct(Velocity.GetSafeNormal2D(), (To->GetActorLocation() - GetActorLocation()).GetSafeNormal2D()) > 0.3f ? To : nullptr;
}

void ASoccerBall::Release()
{
	bDead = false;
	Dribbler = nullptr;
	PassTarget = nullptr;
	if (ASoccerGameMode* Mode = GetWorld()->GetAuthGameMode<ASoccerGameMode>())
	{
		Mode->KickoffTaker = nullptr; // the ball has left him, whoever he was and however it went
	}
}

void ASoccerBall::SetDead(ASoccerCharacter* Taker)
{
	Release();
	bDead = true;
	DeadBallTaker = Taker;
}

void ASoccerBall::Kick(FVector Velocity, ASoccerCharacter* Kicker)
{
	Release();
	LastToucher = Kicker;
	IgnoredKicker = Kicker;
	IgnoreKickerUntil = GetWorld()->GetTimeSeconds() + KickerIgnoreTime;
	Mesh->SetPhysicsLinearVelocity(Velocity);
}

bool ASoccerBall::IsLockedOut(const ASoccerCharacter* Player) const
{
	if (bDead)
	{
		return !MayPlayDead(Player, DeadBallTaker.Get());
	}
	if (const ASoccerGameMode* GM = GetWorld()->GetAuthGameMode<ASoccerGameMode>(); GM && GM->IsWaitingForRestart())
	{
		return true;
	}
	return Player == IgnoredKicker.Get() && GetWorld()->GetTimeSeconds() < IgnoreKickerUntil;
}

FVector ASoccerBall::ComputeDribbleVelocity(const FVector& BallLocation, const FVector& DribblerLocation, const FVector& DribblerForward,
	const FVector& DribblerVelocity, float Lead, float Stiffness)
{
	const FVector Target = DribblerLocation + DribblerForward.GetSafeNormal2D() * Lead;
	const FVector Error = (Target - BallLocation) * FVector(1.f, 1.f, 0.f);
	return DribblerVelocity * FVector(1.f, 1.f, 0.f) + Error * Stiffness;
}

void ASoccerBall::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	const FVector BallLocation = GetActorLocation();
	if (Dribbler && !IsValid(Dribbler))
	{
		Release(); // destroyed (red card, respawn) but not yet garbage collected
	}
	if (Dribbler)
	{
		if (FVector::Dist2D(BallLocation, Dribbler->GetActorLocation()) > DribbleBreakDistance)
		{
			Release(); // ran away from it, bounced off something, or the dribbler was launched
			return;
		}
		const float Lead = Dribbler->IsSprinting() ? SprintDribbleLead : DribbleLead;
		FVector Velocity = ComputeDribbleVelocity(BallLocation, Dribbler->GetActorLocation(),
			Dribbler->GetActorForwardVector().RotateAngleAxis(DribbleAngle, FVector::UpVector),
			Dribbler->GetVelocity(), Lead, DribbleStiffness);
		Velocity.Z = Mesh->GetPhysicsLinearVelocity().Z; // gravity and bounces stay physical
		Mesh->SetPhysicsLinearVelocity(Velocity);
		return;
	}

	if (bDead)
	{
		return; // it lies still until the free kick is struck; not even the taker dribbles it
	}

	// After a goal the ball lies in the net: nobody walking past picks it up.
	if (const ASoccerGameState* GS = GetWorld()->GetGameState<ASoccerGameState>(); GS && GS->MatchPhase == EMatchPhase::Kickoff)
	{
		return;
	}
	// Free ball: the nearest running player within reach takes it, unless it's travelling too fast to control.
	if (Mesh->GetPhysicsLinearVelocity().Size2D() > PickupMaxBallSpeed)
	{
		return;
	}
	ASoccerCharacter* Best = nullptr;
	float BestDist = PickupRadius;
	for (TActorIterator<ASoccerCharacter> It(GetWorld()); It; ++It)
	{
		if (It->bIsReferee || IsLockedOut(*It) || It->IsDowned())
		{
			continue;
		}
		const float Dist = FVector::Dist2D(BallLocation, It->GetActorLocation());
		if (It->GetVelocity().Size2D() < PickupMinSpeed && Dist > StandingPickupRadius)
		{
			continue;
		}
		// Only at the feet: a shot or lofted pass flying past at head height is not controlled.
		const float AboveFeet = BallLocation.Z - (It->GetActorLocation().Z - It->GetCapsuleComponent()->GetScaledCapsuleHalfHeight());
		if (Dist <= BestDist && AboveFeet < PickupMaxHeight)
		{
			BestDist = Dist;
			Best = *It;
		}
	}
	if (Best)
	{
		AttachToDribbler(Best);
	}
}
