#pragma once

#include "CoreMinimal.h"
#include "GameFramework/HUD.h"
#include "SoccerTypes.h"
#include "SoccerHUD.generated.h"

class ASoccerCharacter;

/**
 * Placeholder HUD until SEN-110: a controls hint (bottom left) and a charge bar over the shot.
 * shortcut: Canvas text and boxes, no UMG; replace with the SEN-110 widgets and delete this class.
 */
UCLASS()
class SOCCERGAME_API ASoccerHUD : public AHUD
{
	GENERATED_BODY()

public:
	/** Seconds the controls hint stays fully visible after the match starts; it fades out over the next 2 s. 0 hides it. */
	UPROPERTY(EditDefaultsOnly, Category = "HUD", meta = (ClampMin = "0"))
	float HintSeconds = 20.f;

	/** How long the card popup stays up (s), SEN-113. shortcut: Canvas box until the SEN-110 card widget. */
	UPROPERTY(EditDefaultsOnly, Category = "HUD", meta = (ClampMin = "0"))
	float CardPopupSeconds = 2.5f;

	virtual void BeginPlay() override;
	virtual void DrawHUD() override;

private:
	UFUNCTION()
	void HandleCardShown(ASoccerCharacter* Player, ECardType Card);

	ECardType ShownCard = ECardType::None;
	FString ShownWho;
	float ShownUntil = 0.f;
};
