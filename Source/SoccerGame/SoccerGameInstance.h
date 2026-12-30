#pragma once

#include "CoreMinimal.h"
#include "Engine/GameInstance.h"
#include "SoccerSaveGame.h"
#include "SoccerGameInstance.generated.h"

class UInputMappingContext;

/** Loads settings on boot and hands them to the match flow (SEN-204). */
UCLASS()
class SOCCERGAME_API USoccerGameInstance : public UGameInstance
{
	GENERATED_BODY()

public:
	virtual void Init() override;

	USoccerSaveGame* GetSoccerSave() { return Save.Get(); }
	const USoccerSaveGame* GetSoccerSave() const { return Save.Get(); }

	void LoadSettings();
	void SaveSettings() const;
	void ApplyAVAndGraphics() const;

	/** Runtime keyboard overrides applied on top of IMC_Soccer for the local player. */
	UInputMappingContext* GetOrCreateOverrideContext(const UInputMappingContext* Base);
	UInputMappingContext* GetOverrideContext() const { return OverrideContext; }

	static bool ShouldSkipMenus();

private:
	UPROPERTY()
	TObjectPtr<USoccerSaveGame> Save;

	UPROPERTY()
	TObjectPtr<UInputMappingContext> OverrideContext;
};