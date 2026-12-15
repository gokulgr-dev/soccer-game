#pragma once

#include "CoreMinimal.h"
#include "GameFramework/HUD.h"
#include "SoccerHUD.generated.h"

/**
 * Canvas HUD, now only the shot charge bar over the player. The score, clock, card popup, button prompts and match screens
 * are the UMG widgets in Content/UI (SEN-110), created by ASoccerPlayerController::BeginPlay.
 * shortcut: Canvas bar, no UMG; fold it into WBP_HUD if the shot gets a proper meter.
 */
UCLASS()
class SOCCERGAME_API ASoccerHUD : public AHUD
{
	GENERATED_BODY()

public:
	virtual void DrawHUD() override;
};
