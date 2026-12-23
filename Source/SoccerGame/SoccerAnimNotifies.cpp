#include "SoccerAnimNotifies.h"
#include "Animation/ActiveMontageInstanceScope.h"
#include "Components/SkeletalMeshComponent.h"
#include "SoccerCharacter.h"
#include "Referee/SoccerReferee.h"
#include "Combat/SoccerCombatComponent.h"

void USoccerCardShowNotify::Notify(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, const FAnimNotifyEventReference& EventReference)
{
	Super::Notify(MeshComp, Animation, EventReference);
	if (ASoccerReferee* Referee = MeshComp ? Cast<ASoccerReferee>(MeshComp->GetOwner()) : nullptr)
	{
		Referee->OnCardRaised();
	}
}

void USoccerKickContactNotify::Notify(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, const FAnimNotifyEventReference& EventReference)
{
	Super::Notify(MeshComp, Animation, EventReference);
	if (ASoccerCharacter* Kicker = MeshComp ? Cast<ASoccerCharacter>(MeshComp->GetOwner()) : nullptr)
	{
		const UE::Anim::FAnimNotifyMontageInstanceContext* Montage = EventReference.GetContextData<UE::Anim::FAnimNotifyMontageInstanceContext>();
		Kicker->OnKickContact(Montage ? Montage->MontageInstanceID : INDEX_NONE);
	}
}

void USoccerImpactNotify::Notify(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, const FAnimNotifyEventReference& EventReference)
{
	Super::Notify(MeshComp, Animation, EventReference);
	if (ASoccerCharacter* Attacker = MeshComp ? Cast<ASoccerCharacter>(MeshComp->GetOwner()) : nullptr)
	{
		Attacker->Combat->Impact();
	}
}
