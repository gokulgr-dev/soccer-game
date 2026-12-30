#include "SoccerGameInstance.h"
#include "Kismet/GameplayStatics.h"
#include "GameFramework/GameUserSettings.h"
#include "EnhancedInputSubsystems.h"
#include "InputMappingContext.h"
#include "InputAction.h"
#include "Misc/AutomationTest.h"

void USoccerGameInstance::Init()
{
	Super::Init();
	LoadSettings();
	ApplyAVAndGraphics();
}

bool USoccerGameInstance::ShouldSkipMenus()
{
	return GIsAutomationTesting;
}

void USoccerGameInstance::LoadSettings()
{
	if (USaveGame* Loaded = UGameplayStatics::LoadGameFromSlot(USoccerSaveGame::SlotName, 0))
	{
		Save = Cast<USoccerSaveGame>(Loaded);
	}
	if (!Save)
	{
		Save = Cast<USoccerSaveGame>(UGameplayStatics::CreateSaveGameObject(USoccerSaveGame::StaticClass()));
	}
	if (Save)
	{
		Save->ClampValues();
	}
}

void USoccerGameInstance::SaveSettings() const
{
	if (Save)
	{
		UGameplayStatics::SaveGameToSlot(const_cast<USoccerSaveGame*>(Save.Get()), USoccerSaveGame::SlotName, 0);
	}
}

void USoccerGameInstance::ApplyAVAndGraphics() const
{
	if (!Save)
	{
		return;
	}
	if (UGameUserSettings* GUS = GEngine ? GEngine->GetGameUserSettings() : nullptr)
	{
		GUS->SetOverallScalabilityLevel(Save->GraphicsQuality);
		GUS->ApplySettings(false);
	}
}

UInputMappingContext* USoccerGameInstance::GetOrCreateOverrideContext(const UInputMappingContext* Base)
{
	if (!Base)
	{
		return nullptr;
	}
	OverrideContext = NewObject<UInputMappingContext>(this, NAME_None, RF_Transient);
	for (const FEnhancedActionKeyMapping& Mapping : Base->GetMappings())
	{
		OverrideContext->MapKey(Mapping.Action, Mapping.Key);
	}
	if (!Save)
	{
		return OverrideContext;
	}
	for (const TPair<FName, FString>& Pair : Save->KeyOverrides)
	{
		const FString Path = FString::Printf(TEXT("/Game/Input/%s.%s"), *Pair.Key.ToString(), *Pair.Key.ToString());
		if (const UInputAction* Action = LoadObject<UInputAction>(nullptr, *Path))
		{
			const FKey Key(*Pair.Value);
			if (Key.IsValid())
			{
				OverrideContext->UnmapAllKeysFromAction(Action);
				OverrideContext->MapKey(Action, Key);
			}
		}
	}
	return OverrideContext;
}