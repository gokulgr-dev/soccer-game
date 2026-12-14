#include "SoccerAnimNotifies.h"
#include "Components/SkeletalMeshComponent.h"
#include "SoccerCharacter.h"

void USoccerKickContactNotify::Notify(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, const FAnimNotifyEventReference& EventReference)
{
	Super::Notify(MeshComp, Animation, EventReference);
	if (ASoccerCharacter* Kicker = MeshComp ? Cast<ASoccerCharacter>(MeshComp->GetOwner()) : nullptr)
	{
		Kicker->OnKickContact();
	}
}
