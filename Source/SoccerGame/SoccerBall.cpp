#include "SoccerBall.h"
#include "Components/SphereComponent.h"
#include "Components/StaticMeshComponent.h"
#include "UObject/ConstructorHelpers.h"
#include "SoccerCharacter.h"

ASoccerBall::ASoccerBall()
{
	Mesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Mesh"));
	RootComponent = Mesh;
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Sphere(TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	if (Sphere.Succeeded())
	{
		Mesh->SetStaticMesh(Sphere.Object);
	}
	Mesh->SetWorldScale3D(FVector(0.22f)); // engine sphere is 100 cm; a size-5 ball is 22 cm
	Mesh->SetCollisionProfileName(UCollisionProfile::PhysicsActor_ProfileName);
	Mesh->SetSimulatePhysics(true);
	Mesh->BodyInstance.SetMassOverride(0.43f); // field only; SetMassOverrideInKg needs GEngine, which the CDO doesn't have
	Mesh->SetLinearDamping(0.4f);
	Mesh->SetAngularDamping(0.6f);
	Mesh->SetNotifyRigidBodyCollision(true);

	PickupSphere = CreateDefaultSubobject<USphereComponent>(TEXT("PickupSphere"));
	PickupSphere->SetupAttachment(Mesh);
	PickupSphere->SetAbsolute(false, false, true); // keep the radius in world cm, not scaled by the mesh
	PickupSphere->InitSphereRadius(45.f);
	PickupSphere->SetCollisionProfileName(UCollisionProfile::CustomCollisionProfileName);
	PickupSphere->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	PickupSphere->SetCollisionResponseToAllChannels(ECR_Ignore);
	PickupSphere->SetCollisionResponseToChannel(ECC_Pawn, ECR_Overlap);
}

void ASoccerBall::AttachToDribbler(ASoccerCharacter* Character)
{
	if (!Character)
	{
		return;
	}
	Mesh->SetSimulatePhysics(false);
	AttachToActor(Character, FAttachmentTransformRules::KeepWorldTransform);
	Mesh->SetRelativeLocation(DribbleOffset);
	Dribbler = Character;
}

void ASoccerBall::Release()
{
	if (!Dribbler)
	{
		return;
	}
	DetachFromActor(FDetachmentTransformRules::KeepWorldTransform);
	Mesh->SetSimulatePhysics(true);
	Dribbler = nullptr;
}

void ASoccerBall::Kick(FVector Impulse)
{
	Release();
	Mesh->AddImpulse(Impulse, NAME_None, true);
}
