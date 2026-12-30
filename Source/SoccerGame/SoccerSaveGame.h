#pragma once

#include "CoreMinimal.h"
#include "GameFramework/SaveGame.h"
#include "SoccerTypes.h"
#include "SoccerSaveGame.generated.h"

/** Persisted match and settings (SEN-204). */
UCLASS()
class SOCCERGAME_API USoccerSaveGame : public USaveGame
{
	GENERATED_BODY()

public:
	static constexpr const TCHAR* SlotName = TEXT("SoccerSettings");

	UPROPERTY()
	ETeam HumanTeam = ETeam::Cat;

	/** One half length in seconds (default 3 min). */
	UPROPERTY()
	float HalfLengthSeconds = 180.f;

	/** 0 = easy, 1 = normal, 2 = hard. */
	UPROPERTY()
	int32 Difficulty = 1;

	/** Matches Soccer.Camera: 0 behind, 1 broadcast. */
	UPROPERTY()
	int32 DefaultCamera = 0;

	UPROPERTY()
	float MasterVolume = 1.f;

	UPROPERTY()
	float MusicVolume = 0.75f;

	UPROPERTY()
	float SfxVolume = 1.f;

	/** 0..3 scalability tier applied on boot. */
	UPROPERTY()
	int32 GraphicsQuality = 2;

	UPROPERTY()
	bool bHighContrastUI = false;

	UPROPERTY()
	bool bLargeUIText = false;

	UPROPERTY()
	bool bLocalTwoPlayer = false;

	/** Long halves, softer AI; clock still runs. */
	UPROPERTY()
	bool bPracticeMode = false;

	/** Show the first-match tutorial prompts until cleared. */
	UPROPERTY()
	bool bTutorialPending = true;

	/** Optional keyboard overrides (action asset name -> key name). */
	UPROPERTY()
	TMap<FName, FString> KeyOverrides;

	void ClampValues();
};