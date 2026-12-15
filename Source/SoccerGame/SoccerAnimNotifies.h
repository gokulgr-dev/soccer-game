#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimNotifies/AnimNotify.h"
#include "SoccerAnimNotifies.generated.h"

/**
 * Placed on the pass and shot montages at the frame the foot meets the ball (Tools/ue_kick_notifies.py).
 * ASoccerCharacter::Pass/Shoot queue the kick; this releases it, so the ball leaves the foot, not the button.
 */
UCLASS(meta = (DisplayName = "Soccer Kick Contact"))
class SOCCERGAME_API USoccerKickContactNotify : public UAnimNotify
{
	GENERATED_BODY()

public:
	virtual void Notify(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, const FAnimNotifyEventReference& EventReference) override;
	virtual FString GetNotifyName_Implementation() const override { return TEXT("KickContact"); }
};

/**
 * Placed on the referee's card montage at the frame the arm is up (Tools/ue_referee_setup.py, SEN-113).
 * ASoccerReferee::OnCardRaised attaches the card prop and tells the GameState; without this notify it fires at 40% of the clip.
 */
UCLASS(meta = (DisplayName = "Soccer Card Show"))
class SOCCERGAME_API USoccerCardShowNotify : public UAnimNotify
{
	GENERATED_BODY()

public:
	virtual void Notify(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, const FAnimNotifyEventReference& EventReference) override;
	virtual FString GetNotifyName_Implementation() const override { return TEXT("CardShow"); }
};

/**
 * Placed on the flying-kick / stomp montages at the frame the foot lands (Tools/ue_combat_setup.py, SEN-112).
 * USoccerCombatComponent::Impact then knocks the victim down. Without it the tackle's contact test does the same.
 */
UCLASS(meta = (DisplayName = "Soccer Impact"))
class SOCCERGAME_API USoccerImpactNotify : public UAnimNotify
{
	GENERATED_BODY()

public:
	virtual void Notify(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, const FAnimNotifyEventReference& EventReference) override;
	virtual FString GetNotifyName_Implementation() const override { return TEXT("Impact"); }
};
