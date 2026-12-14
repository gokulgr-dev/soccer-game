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
