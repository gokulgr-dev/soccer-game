#pragma once

#include "CoreMinimal.h"
#include "SoccerTypes.h"

enum class ESoccerMenuScreen : uint8
{
	None,
	PressStart,
	Main,
	PlaySetup,
	Pause,
	PauseControls,
	PauseSettings,
	TutorialOverlay,
};

/** Read-only snapshot for the canvas menu renderer. */
struct FSoccerMenuView
{
	ESoccerMenuScreen Screen = ESoccerMenuScreen::None;
	int32 MenuIndex = 0;
	int32 SettingsRow = 0;
	bool bRebindWait = false;
	ETeam PendingTeam = ETeam::Cat;
	int32 PendingHalfIndex = 1;
	int32 PendingDifficulty = 1;
	bool bPractice = false;
	bool bTwoPlayer = false;
	bool bHighContrast = false;
	bool bLargeText = false;
	int32 GraphicsQuality = 2;
	float MasterVolume = 1.f;
	float MusicVolume = 0.75f;
	float SfxVolume = 1.f;
	int32 DefaultCamera = 0;
	FString RebindLabel;
	TArray<FString> ControlLines;
	int32 TutorialStep = 0;
};