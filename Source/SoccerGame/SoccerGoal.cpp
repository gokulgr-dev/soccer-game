#include "SoccerGoal.h"
#include "Components/BoxComponent.h"
#include "Engine/World.h"
#include "SoccerBall.h"
#include "SoccerGameMode.h"

ASoccerGoal::ASoccerGoal()
{
	Trigger = CreateDefaultSubobject<UBoxComponent>(TEXT("Trigger"));
	RootComponent = Trigger;
	Trigger->InitBoxExtent(FVector(50.f, 366.f, 122.f)); // 7.32 m x 2.44 m mouth, 1 m deep
	Trigger->SetCollisionProfileName(UCollisionProfile::CustomCollisionProfileName);
	Trigger->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	Trigger->SetCollisionResponseToAllChannels(ECR_Ignore);
	Trigger->SetCollisionResponseToChannel(ECC_PhysicsBody, ECR_Overlap);
	Trigger->SetCollisionResponseToChannel(ECC_WorldDynamic, ECR_Overlap);
	Trigger->OnComponentBeginOverlap.AddDynamic(this, &ASoccerGoal::OnTriggerOverlap);
}

void ASoccerGoal::OnTriggerOverlap(UPrimitiveComponent*, AActor* Other, UPrimitiveComponent*, int32, bool, const FHitResult&)
{
	if (!Cast<ASoccerBall>(Other))
	{
		return;
	}
	if (ASoccerGameMode* GM = GetWorld()->GetAuthGameMode<ASoccerGameMode>())
	{
		GM->OnGoalScored(ScoringTeam, Other->GetActorLocation());
	}
}
