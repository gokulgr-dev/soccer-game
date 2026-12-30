#include "SoccerPlayerController.h"
#include "SoccerGameMode.h"
#include "SoccerGameState.h"
#include "SoccerGameInstance.h"
#include "SoccerSaveGame.h"
#include "Blueprint/UserWidget.h"
#include "Components/Button.h"
#include "Components/TextBlock.h"
#include "EnhancedInputSubsystems.h"
#include "InputMappingContext.h"
#include "Kismet/GameplayStatics.h"
#include "GameFramework/GameUserSettings.h"
#include "HAL/PlatformMisc.h"

namespace
{
	ASoccerGameMode* FindSoccerMode(const UWorld* World)
	{
		if (!World)
		{
			return nullptr;
		}
		if (ASoccerGameMode* Auth = World->GetAuthGameMode<ASoccerGameMode>())
		{
			return Auth;
		}
		return Cast<ASoccerGameMode>(UGameplayStatics::GetGameMode(const_cast<UWorld*>(World)));
	}

	const TCHAR* HalfLabels[] = { TEXT("1 MIN HALVES"), TEXT("3 MIN HALVES"), TEXT("6 MIN HALVES"), TEXT("45 MIN HALVES") };
	const float HalfSeconds[] = { 60.f, 180.f, 360.f, 2700.f };
	const TCHAR* DiffLabels[] = { TEXT("EASY"), TEXT("NORMAL"), TEXT("HARD") };

	bool BindingLine(const UInputMappingContext* Context, const UInputAction* Action, const TCHAR* Name, FString& Out)
	{
		if (!Action)
		{
			return false;
		}
		Out = FString::Printf(TEXT("%-12s  %s"), Name, *ASoccerPlayerController::GetPromptLabel(Context, Action, false).ToString());
		return true;
	}
}

void ASoccerPlayerController::EnsureMenuFlow()
{
	InitMenuFlow();
}

void ASoccerPlayerController::SetMenuInputBlocked(bool bBlocked)
{
	if (bMenuInputBlocked == bBlocked)
	{
		return;
	}
	bMenuInputBlocked = bBlocked;
	if (UEnhancedInputLocalPlayerSubsystem* Input = ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(GetLocalPlayer()))
	{
		if (bBlocked)
		{
			if (MappingContext)
			{
				Input->RemoveMappingContext(MappingContext);
			}
			if (USoccerGameInstance* GI = GetGameInstance<USoccerGameInstance>())
			{
				if (UInputMappingContext* Overrides = GI->GetOverrideContext())
				{
					Input->RemoveMappingContext(Overrides);
				}
			}
		}
		else if (MappingContext && !Input->HasMappingContext(MappingContext))
		{
			Input->AddMappingContext(MappingContext, 0);
			ApplyOverrideMapping();
		}
	}
	SetIgnoreMoveInput(bBlocked);
	SetIgnoreLookInput(bBlocked);
	if (bBlocked)
	{
		FInputModeGameAndUI Mode;
		Mode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
		Mode.SetHideCursorDuringCapture(false);
		if (StartWidget && StartWidget->IsInViewport())
		{
			Mode.SetWidgetToFocus(StartWidget->TakeWidget());
		}
		SetInputMode(Mode);
		SetShowMouseCursor(true);
	}
	else
	{
		SetInputMode(FInputModeGameOnly());
		SetShowMouseCursor(false);
	}
}

void ASoccerPlayerController::OnMenuInteractConfirm()
{
	if (!IsLocalController() || GetWorld()->GetTimeSeconds() < MenuNavigateCooldown)
	{
		return;
	}
	if (MenuScreen == ESoccerMenuScreen::PressStart)
	{
		OnPressStartClicked();
		StampMenuCooldown(0.15f);
		return;
	}
	if (MenuScreen != ESoccerMenuScreen::None)
	{
		MenuConfirm();
		StampMenuCooldown(0.15f);
		return;
	}
	OnRematch();
}

bool ASoccerPlayerController::IsMenuNavigationActive() const
{
	return IsLocalController() && MenuScreen != ESoccerMenuScreen::None && MenuScreen != ESoccerMenuScreen::TutorialOverlay;
}

void ASoccerPlayerController::StampMenuCooldown(float Hold)
{
	MenuNavigateCooldown = GetWorld()->GetTimeSeconds() + Hold;
}

void ASoccerPlayerController::OnMenuInteractPause()
{
	if (!IsLocalController() || bMatchPaused || MenuScreen != ESoccerMenuScreen::None)
	{
		return;
	}
	OpenPauseMenu();
	StampMenuCooldown();
}

void ASoccerPlayerController::OnMenuInteractBack()
{
	if (!IsLocalController())
	{
		return;
	}
	if (GetWorld()->GetTimeSeconds() < MenuNavigateCooldown)
	{
		return;
	}
	if (bRebindWait)
	{
		bRebindWait = false;
	}
	if (MenuScreen == ESoccerMenuScreen::PauseSettings || MenuScreen == ESoccerMenuScreen::PauseControls)
	{
		MenuBack();
		StampMenuCooldown(0.15f);
		return;
	}
	// In play: ESC opens pause (bind does not compete with Enhanced Input).
	if (MenuScreen == ESoccerMenuScreen::None)
	{
		if (!bMatchPaused)
		{
			OpenPauseMenu();
		}
		StampMenuCooldown(0.15f);
		return;
	}
	if (MenuScreen == ESoccerMenuScreen::PressStart)
	{
		FPlatformMisc::RequestExit(false);
		StampMenuCooldown(0.15f);
		return;
	}
	if (MenuScreen == ESoccerMenuScreen::Pause)
	{
		if (MenuIndex == 4)
		{
			FPlatformMisc::RequestExit(false);
		}
		else
		{
			ClosePauseMenu();
		}
		StampMenuCooldown(0.15f);
		return;
	}
	if (MenuScreen == ESoccerMenuScreen::Main && MenuIndex == 3)
	{
		FPlatformMisc::RequestExit(false);
		StampMenuCooldown(0.15f);
		return;
	}
	MenuBack();
	StampMenuCooldown(0.15f);
}

void ASoccerPlayerController::OnMenuNavUp()
{
	if (!IsMenuNavigationActive() || GetWorld()->GetTimeSeconds() < MenuNavigateCooldown)
	{
		return;
	}
	if (MenuScreen == ESoccerMenuScreen::PressStart)
	{
		return;
	}
	MenuNavigate(-1);
	StampMenuCooldown();
}

void ASoccerPlayerController::OnMenuNavDown()
{
	if (!IsMenuNavigationActive() || GetWorld()->GetTimeSeconds() < MenuNavigateCooldown)
	{
		return;
	}
	if (MenuScreen == ESoccerMenuScreen::PressStart)
	{
		return;
	}
	MenuNavigate(1);
	StampMenuCooldown();
}

void ASoccerPlayerController::OnMenuNavLeft()
{
	if (!IsLocalController() || GetWorld()->GetTimeSeconds() < MenuNavigateCooldown)
	{
		return;
	}
	if (MenuScreen == ESoccerMenuScreen::PressStart)
	{
		PendingTeam = ETeam::Cat;
		RefreshStartWidgetTeamText();
		StampMenuCooldown();
		return;
	}
	if (!IsMenuNavigationActive())
	{
		return;
	}
	if (MenuScreen == ESoccerMenuScreen::PauseSettings)
	{
		MenuAdjustSetting(-1);
	}
	else if (MenuScreen == ESoccerMenuScreen::PlaySetup)
	{
		switch (MenuIndex)
		{
		case 0: PendingTeam = ETeam::Cat; RefreshStartWidgetTeamText(); break;
		case 1: PendingHalfIndex = (PendingHalfIndex + 3) % 4; break;
		case 2: PendingDifficulty = (PendingDifficulty + 2) % 3; break;
		case 3: bPendingTwoPlayer = !bPendingTwoPlayer; break;
		case 4: bPendingPractice = !bPendingPractice; break;
		default: break;
		}
	}
	StampMenuCooldown();
}

void ASoccerPlayerController::OnMenuNavRight()
{
	if (!IsLocalController() || GetWorld()->GetTimeSeconds() < MenuNavigateCooldown)
	{
		return;
	}
	if (MenuScreen == ESoccerMenuScreen::PressStart)
	{
		PendingTeam = ETeam::Duck;
		RefreshStartWidgetTeamText();
		StampMenuCooldown();
		return;
	}
	if (!IsMenuNavigationActive())
	{
		return;
	}
	if (MenuScreen == ESoccerMenuScreen::PauseSettings)
	{
		MenuAdjustSetting(1);
	}
	else if (MenuScreen == ESoccerMenuScreen::PlaySetup)
	{
		switch (MenuIndex)
		{
		case 0: PendingTeam = ETeam::Duck; RefreshStartWidgetTeamText(); break;
		case 1: PendingHalfIndex = (PendingHalfIndex + 1) % 4; break;
		case 2: PendingDifficulty = (PendingDifficulty + 1) % 3; break;
		case 3: bPendingTwoPlayer = !bPendingTwoPlayer; break;
		case 4: bPendingPractice = !bPendingPractice; break;
		default: break;
		}
	}
	StampMenuCooldown();
}

void ASoccerPlayerController::InitMenuFlow()
{
	if (!IsLocalController() || USoccerGameInstance::ShouldSkipMenus())
	{
		return;
	}
	const ASoccerGameMode* Mode = FindSoccerMode(GetWorld());
	if (!Mode || !Mode->IsWaitingForMenu())
	{
		return;
	}
	// Past Press Start: never run full init again (HUD/Tick used to call this every frame and wiped Main).
	if (MenuScreen != ESoccerMenuScreen::None && MenuScreen != ESoccerMenuScreen::PressStart)
	{
		return;
	}
	if (MenuScreen == ESoccerMenuScreen::PressStart && StartWidget && StartWidget->IsInViewport())
	{
		return;
	}
	if (USoccerGameInstance* GI = GetGameInstance<USoccerGameInstance>())
	{
		if (const USoccerSaveGame* Save = GI->GetSoccerSave())
		{
			PendingTeam = Save->HumanTeam;
			PendingDifficulty = Save->Difficulty;
			bPendingPractice = Save->bPracticeMode;
			bPendingTwoPlayer = Save->bLocalTwoPlayer;
			for (int32 i = 0; i < UE_ARRAY_COUNT(HalfSeconds); ++i)
			{
				if (FMath::IsNearlyEqual(Save->HalfLengthSeconds, HalfSeconds[i]))
				{
					PendingHalfIndex = i;
					break;
				}
			}
		}
	}
	if (UClass* WidgetClass = LoadClass<UUserWidget>(nullptr, TEXT("/Game/UI/WBP_Start.WBP_Start_C")))
	{
		StartWidget = CreateWidget<UUserWidget>(this, WidgetClass);
		if (StartWidget)
		{
			StartWidget->AddToViewport(1000);
			StartWidget->SetVisibility(ESlateVisibility::Visible);
			RefreshStartWidgetTeamText();
			if (UButton* Btn = Cast<UButton>(StartWidget->GetWidgetFromName(TEXT("PressStartButton"))))
			{
				Btn->OnClicked.AddDynamic(this, &ASoccerPlayerController::OnPressStartClicked);
			}
			else
			{
				UE_LOG(LogTemp, Warning, TEXT("WBP_Start has no PressStartButton: using canvas Press Start."));
			}
		}
		else
		{
			UE_LOG(LogTemp, Warning, TEXT("WBP_Start failed to create: using canvas Press Start."));
		}
	}
	MenuScreen = ESoccerMenuScreen::PressStart;
	SetMenuInputBlocked(true);
}

void ASoccerPlayerController::RefreshStartWidgetTeamText()
{
	if (!StartWidget)
	{
		return;
	}
	auto SetTeam = [&](const TCHAR* Name, ETeam Team)
	{
		if (UTextBlock* Text = Cast<UTextBlock>(StartWidget->GetWidgetFromName(Name)))
		{
			const bool bPick = PendingTeam == Team;
			Text->SetColorAndOpacity(FSlateColor(bPick ? FLinearColor::White : FLinearColor(0.55f, 0.58f, 0.65f)));
		}
	};
	SetTeam(TEXT("CatBrandText"), ETeam::Cat);
	SetTeam(TEXT("DuckBrandText"), ETeam::Duck);
}

void ASoccerPlayerController::OnPressStartClicked()
{
	if (MenuScreen != ESoccerMenuScreen::PressStart)
	{
		return;
	}
	if (StartWidget)
	{
		StartWidget->RemoveFromParent();
		StartWidget = nullptr;
	}
	MenuScreen = ESoccerMenuScreen::Main;
	MenuIndex = 0;
	SetMenuInputBlocked(true);
}

void ASoccerPlayerController::ApplyOverrideMapping()
{
	if (USoccerGameInstance* GI = GetGameInstance<USoccerGameInstance>())
	{
		if (UEnhancedInputLocalPlayerSubsystem* Input = ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(GetLocalPlayer()))
		{
			if (UInputMappingContext* Overrides = GI->GetOrCreateOverrideContext(MappingContext))
			{
				Input->AddMappingContext(Overrides, 1);
			}
		}
	}
}

void ASoccerPlayerController::SaveMenuSettings() const
{
	if (USoccerGameInstance* GI = GetGameInstance<USoccerGameInstance>())
	{
		if (USoccerSaveGame* Save = GI->GetSoccerSave())
		{
			Save->ClampValues();
			GI->SaveSettings();
		}
		GI->ApplyAVAndGraphics();
	}
}

void ASoccerPlayerController::BeginMatchFromMenuUI()
{
	if (USoccerGameInstance* GI = GetGameInstance<USoccerGameInstance>())
	{
		if (USoccerSaveGame* Save = GI->GetSoccerSave())
		{
			Save->HumanTeam = PendingTeam;
			Save->HalfLengthSeconds = HalfSeconds[FMath::Clamp(PendingHalfIndex, 0, 3)];
			Save->Difficulty = PendingDifficulty;
			Save->bPracticeMode = bPendingPractice;
			Save->bLocalTwoPlayer = bPendingTwoPlayer;
			if (MenuScreen == ESoccerMenuScreen::TutorialOverlay || (Save->bTutorialPending && !bPendingPractice))
			{
				bTutorialActive = true;
				TutorialStep = 0;
				Save->bTutorialPending = false;
			}
			Save->ClampValues();
			GI->SaveSettings();
		}
	}
	ApplyOverrideMapping();
	MenuScreen = bTutorialActive ? ESoccerMenuScreen::TutorialOverlay : ESoccerMenuScreen::None;
	if (ASoccerGameMode* Mode = FindSoccerMode(GetWorld()))
	{
		Mode->BeginMatchFromMenu();
	}
	// Prompts were skipped while the front end was up.
	if (PromptsWidget && !PromptsWidget->IsInViewport())
	{
		PromptsWidget->AddToViewport(10);
	}
	SetPause(false);
	SetMenuInputBlocked(bTutorialActive || bMatchPaused);
}

void ASoccerPlayerController::OpenPauseMenu()
{
	if (!IsLocalController() || bMatchPaused)
	{
		return;
	}
	const ASoccerGameState* GS = GetWorld()->GetGameState<ASoccerGameState>();
	if (!GS || GS->MatchPhase != EMatchPhase::Playing)
	{
		return;
	}
	bMatchPaused = true;
	MenuScreen = ESoccerMenuScreen::Pause;
	MenuIndex = 0;
	UGameplayStatics::SetGamePaused(this, true);
	SetMenuInputBlocked(true);
}

void ASoccerPlayerController::ClosePauseMenu()
{
	if (!bMatchPaused)
	{
		return;
	}
	bMatchPaused = false;
	MenuScreen = ESoccerMenuScreen::None;
	UGameplayStatics::SetGamePaused(this, false);
	SetMenuInputBlocked(false);
}

bool ASoccerPlayerController::ShouldDrawMenuOverlay() const
{
	if (!IsLocalController())
	{
		return false;
	}
	return MenuScreen == ESoccerMenuScreen::PressStart || MenuScreen == ESoccerMenuScreen::Main || MenuScreen == ESoccerMenuScreen::PlaySetup
		|| MenuScreen == ESoccerMenuScreen::Pause || MenuScreen == ESoccerMenuScreen::PauseControls || MenuScreen == ESoccerMenuScreen::PauseSettings
		|| MenuScreen == ESoccerMenuScreen::TutorialOverlay;
}

void ASoccerPlayerController::BuildMenuView(FSoccerMenuView& Out) const
{
	Out.Screen = MenuScreen;
	Out.MenuIndex = MenuIndex;
	Out.SettingsRow = SettingsRow;
	Out.bRebindWait = bRebindWait;
	Out.PendingTeam = PendingTeam;
	Out.PendingHalfIndex = PendingHalfIndex;
	Out.PendingDifficulty = PendingDifficulty;
	Out.bPractice = bPendingPractice;
	Out.bTwoPlayer = bPendingTwoPlayer;
	Out.TutorialStep = TutorialStep;
	if (const USoccerGameInstance* GI = GetGameInstance<USoccerGameInstance>())
	{
		if (const USoccerSaveGame* Save = GI->GetSoccerSave())
		{
			Out.bHighContrast = Save->bHighContrastUI;
			Out.bLargeText = Save->bLargeUIText;
			Out.GraphicsQuality = Save->GraphicsQuality;
			Out.MasterVolume = Save->MasterVolume;
			Out.MusicVolume = Save->MusicVolume;
			Out.SfxVolume = Save->SfxVolume;
			Out.DefaultCamera = Save->DefaultCamera;
		}
	}
	Out.ControlLines.Reset();
	FString Line;
	if (BindingLine(MappingContext, MoveAction, TEXT("MOVE"), Line)) { Out.ControlLines.Add(Line); }
	if (BindingLine(MappingContext, PassAction, TEXT("PASS"), Line)) { Out.ControlLines.Add(Line); }
	if (BindingLine(MappingContext, ShootAction, TEXT("SHOOT"), Line)) { Out.ControlLines.Add(Line); }
	if (BindingLine(MappingContext, SprintAction, TEXT("SPRINT"), Line)) { Out.ControlLines.Add(Line); }
	if (BindingLine(MappingContext, TackleAction, TEXT("TACKLE"), Line)) { Out.ControlLines.Add(Line); }
	if (BindingLine(MappingContext, SwitchAction, TEXT("SWITCH"), Line)) { Out.ControlLines.Add(Line); }
	if (BindingLine(MappingContext, CameraAction, TEXT("CAMERA"), Line)) { Out.ControlLines.Add(Line); }
	if (bRebindWait && RebindAction != NAME_None)
	{
		Out.RebindLabel = FString::Printf(TEXT("PRESS A KEY FOR %s"), *RebindAction.ToString());
	}
}

void ASoccerPlayerController::MenuNavigate(int32 Delta)
{
	if (MenuScreen == ESoccerMenuScreen::None || MenuScreen == ESoccerMenuScreen::PressStart)
	{
		return;
	}
	if (MenuScreen == ESoccerMenuScreen::PlaySetup)
	{
		MenuIndex = FMath::Clamp(MenuIndex + Delta, 0, 4);
		return;
	}
	if (MenuScreen == ESoccerMenuScreen::PauseSettings)
	{
		SettingsRow = FMath::Clamp(SettingsRow + Delta, 0, 7);
		return;
	}
	const int32 Count = MenuScreen == ESoccerMenuScreen::Main ? 4 : MenuScreen == ESoccerMenuScreen::Pause ? 5 : 1;
	MenuIndex = (MenuIndex + Delta + Count) % Count;
}

void ASoccerPlayerController::MenuAdjustSetting(int32 Delta)
{
	if (USoccerGameInstance* GI = GetGameInstance<USoccerGameInstance>())
	{
		USoccerSaveGame* Save = GI->GetSoccerSave();
		if (!Save)
		{
			return;
		}
		switch (SettingsRow)
		{
		case 0: Save->MasterVolume = FMath::Clamp(Save->MasterVolume + Delta * 0.05f, 0.f, 1.f); break;
		case 1: Save->MusicVolume = FMath::Clamp(Save->MusicVolume + Delta * 0.05f, 0.f, 1.f); break;
		case 2: Save->SfxVolume = FMath::Clamp(Save->SfxVolume + Delta * 0.05f, 0.f, 1.f); break;
		case 3: Save->GraphicsQuality = FMath::Clamp(Save->GraphicsQuality + Delta, 0, 3); break;
		case 4: Save->DefaultCamera = Save->DefaultCamera == 0 ? 1 : 0; break;
		case 5: Save->bHighContrastUI = !Save->bHighContrastUI; break;
		case 6: Save->bLargeUIText = !Save->bLargeUIText; break;
		case 7: break;
		default: break;
		}
		if (SettingsRow == 7 && Delta != 0)
		{
			SettingsRow = 7;
		}
		Save->ClampValues();
		GI->SaveSettings();
		GI->ApplyAVAndGraphics();
	}
}

void ASoccerPlayerController::MenuConfirm()
{
	if (MenuScreen == ESoccerMenuScreen::Main)
	{
		switch (MenuIndex)
		{
		case 0: MenuScreen = ESoccerMenuScreen::PlaySetup; MenuIndex = 0; SetMenuInputBlocked(true); break;
		case 1:
			if (USoccerGameInstance* GI = GetGameInstance<USoccerGameInstance>())
			{
				if (USoccerSaveGame* Save = GI->GetSoccerSave())
				{
					bTutorialActive = true;
					TutorialStep = 0;
					Save->bTutorialPending = false;
					PendingTeam = Save->HumanTeam;
					PendingHalfIndex = 1;
					PendingDifficulty = 0;
					bPendingPractice = true;
				}
			}
			BeginMatchFromMenuUI();
			break;
		case 2:
			MenuReturnScreen = ESoccerMenuScreen::Main;
			MenuScreen = ESoccerMenuScreen::PauseSettings;
			SettingsRow = 0;
			SetMenuInputBlocked(true);
			break;
		case 3: FPlatformMisc::RequestExit(false); break;
		default: break;
		}
		return;
	}
	if (MenuScreen == ESoccerMenuScreen::PlaySetup)
	{
		if (MenuIndex < 4)
		{
			MenuIndex++;
			return;
		}
		BeginMatchFromMenuUI();
		return;
	}
	if (MenuScreen == ESoccerMenuScreen::Pause)
	{
		switch (MenuIndex)
		{
		case 0: ClosePauseMenu(); break;
		case 1:
			ClosePauseMenu();
			if (ASoccerGameMode* Mode = GetWorld()->GetAuthGameMode<ASoccerGameMode>()) { Mode->RestartMatch(); }
			break;
		case 2:
			MenuReturnScreen = ESoccerMenuScreen::Pause;
			MenuScreen = ESoccerMenuScreen::PauseControls;
			MenuIndex = 0;
			SettingsRow = 0;
			break;
		case 3:
			MenuReturnScreen = ESoccerMenuScreen::Pause;
			MenuScreen = ESoccerMenuScreen::PauseSettings;
			SettingsRow = 0;
			break;
		case 4: FPlatformMisc::RequestExit(false); break;
		default: break;
		}
		return;
	}
	if (MenuScreen == ESoccerMenuScreen::PauseSettings)
	{
		if (SettingsRow == 7 && !bRebindWait)
		{
			bRebindWait = true;
			RebindAction = TEXT("IA_Pass");
			return;
		}
		return;
	}
	if (MenuScreen == ESoccerMenuScreen::PauseControls)
	{
		MenuScreen = ESoccerMenuScreen::Pause;
		MenuIndex = 2;
		return;
	}
}

void ASoccerPlayerController::MenuBack()
{
	if (bRebindWait)
	{
		bRebindWait = false;
		return;
	}
	if (MenuScreen == ESoccerMenuScreen::PlaySetup)
	{
		if (MenuIndex > 0) { MenuIndex--; return; }
		MenuScreen = ESoccerMenuScreen::Main;
		return;
	}
	if (MenuScreen == ESoccerMenuScreen::PauseSettings || MenuScreen == ESoccerMenuScreen::PauseControls)
	{
		MenuScreen = MenuReturnScreen;
		if (MenuReturnScreen == ESoccerMenuScreen::Main)
		{
			MenuIndex = 2;
		}
		else if (MenuReturnScreen == ESoccerMenuScreen::Pause)
		{
			MenuIndex = 3;
		}
		return;
	}
	if (MenuScreen == ESoccerMenuScreen::Main)
	{
		MenuScreen = ESoccerMenuScreen::PressStart;
		InitMenuFlow();
		SetMenuInputBlocked(true);
	}
}

void ASoccerPlayerController::TickMenuInput()
{
	if (!IsLocalController())
	{
		return;
	}
	if (!USoccerGameInstance::ShouldSkipMenus())
	{
		if (const ASoccerGameMode* Mode = FindSoccerMode(GetWorld()))
		{
			if (Mode->IsWaitingForMenu() && MenuScreen == ESoccerMenuScreen::None)
			{
				InitMenuFlow();
			}
		}
	}
	// Tutorial progress: advance when the player moves or passes.
	if (bTutorialActive && MenuScreen == ESoccerMenuScreen::TutorialOverlay)
	{
		if (TutorialStep == 0 && MoveInput.SizeSquared() > 0.1f) { TutorialStep = 1; }
		if (TutorialStep == 1 && WasInputKeyJustPressed(EKeys::E)) { TutorialStep = 2; }
		if (TutorialStep == 2 && WasInputKeyJustPressed(EKeys::SpaceBar)) { TutorialStep = 3; bTutorialActive = false; MenuScreen = ESoccerMenuScreen::None; }
	}
	if (bRebindWait)
	{
		static const FKey RebKeys[] = { EKeys::A, EKeys::B, EKeys::C, EKeys::D, EKeys::E, EKeys::F, EKeys::G, EKeys::H, EKeys::I, EKeys::J, EKeys::K, EKeys::L,
			EKeys::M, EKeys::N, EKeys::O, EKeys::P, EKeys::Q, EKeys::R, EKeys::S, EKeys::T, EKeys::U, EKeys::V, EKeys::W, EKeys::X, EKeys::Y, EKeys::Z,
			EKeys::SpaceBar, EKeys::Tab, EKeys::LeftShift, EKeys::LeftControl };
		for (const FKey& Key : RebKeys)
		{
			if (WasInputKeyJustPressed(Key))
			{
				OnMenuKeyPressed(Key);
				break;
			}
		}
	}
}

void ASoccerPlayerController::OnMenuKeyPressed(FKey Key)
{
	if (!bRebindWait || !Key.IsValid() || Key.IsGamepadKey())
	{
		return;
	}
	if (USoccerGameInstance* GI = GetGameInstance<USoccerGameInstance>())
	{
		if (USoccerSaveGame* Save = GI->GetSoccerSave())
		{
			Save->KeyOverrides.FindOrAdd(RebindAction) = Key.ToString();
			Save->ClampValues();
			GI->SaveSettings();
			ApplyOverrideMapping();
		}
	}
	bRebindWait = false;
}