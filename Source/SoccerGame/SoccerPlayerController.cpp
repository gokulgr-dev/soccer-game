#include "SoccerPlayerController.h"
#include "Referee/SoccerReferee.h"
#include "Replay/SoccerReplay.h"
#include "Blueprint/UserWidget.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Components/Border.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "EngineUtils.h"
#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "InputAction.h"
#include "InputMappingContext.h"
#include "UnrealClient.h"
#include "UObject/ConstructorHelpers.h"
#include "AI/SoccerAIController.h"
#include "AI/SoccerFormation.h"
#include "AI/SoccerKeeper.h"
#include "TimerManager.h"
#include "SoccerBall.h"
#include "Components/StaticMeshComponent.h"
#include "SoccerCharacter.h"
#include "Combat/SoccerCombatComponent.h"
#include "Confrontation/SoccerConfrontationComponent.h"
#include "Rules/SoccerSetPieceComponent.h"
#include "SoccerGameState.h"
#include "SoccerGoal.h"
#include "SoccerGameMode.h"
#include "Kismet/GameplayStatics.h"
#include "SoccerHUD.h"

DEFINE_LOG_CATEGORY_STATIC(LogSoccerInput, Log, All);

// A console variable so the choice survives a rematch, which reloads the level.
#if !UE_BUILD_SHIPPING
static TAutoConsoleVariable<int32> CVarFreeKickTest(TEXT("Soccer.FreeKickTest"), 0, TEXT("QA: presses the real keys at the human's free kicks. 1 = aim and shoot, 2 = pass, 0 = off."));
#endif
static TAutoConsoleVariable<int32> CVarSoccerCamera(TEXT("Soccer.Camera"), 0, TEXT("0 = behind the player, 1 = broadcast (side-on)."));

namespace
{
	template <typename T>
	T* LoadInputAsset(const TCHAR* Path)
	{
		// Made by Tools/ue_controls_setup.py. Missing assets leave the control unbound (logged in BeginPlay), not a crash.
		ConstructorHelpers::FObjectFinder<T> Finder(Path);
		return Finder.Succeeded() ? Finder.Object : nullptr;
	}
}

ASoccerPlayerController::ASoccerPlayerController()
{
	// Statics: ConstructorHelpers lookups must run once, in the CDO constructor.
	static UInputMappingContext* IMC = LoadInputAsset<UInputMappingContext>(TEXT("/Game/Input/IMC_Soccer.IMC_Soccer"));
	static UInputAction* Move = LoadInputAsset<UInputAction>(TEXT("/Game/Input/IA_Move.IA_Move"));
	static UInputAction* Sprint = LoadInputAsset<UInputAction>(TEXT("/Game/Input/IA_Sprint.IA_Sprint"));
	static UInputAction* Walk = LoadInputAsset<UInputAction>(TEXT("/Game/Input/IA_Walk.IA_Walk"));
	static UInputAction* PassIA = LoadInputAsset<UInputAction>(TEXT("/Game/Input/IA_Pass.IA_Pass"));
	static UInputAction* Shoot = LoadInputAsset<UInputAction>(TEXT("/Game/Input/IA_Shoot.IA_Shoot"));
	static UInputAction* TackleIA = LoadInputAsset<UInputAction>(TEXT("/Game/Input/IA_Tackle.IA_Tackle"));
	static UInputAction* Aggressive = LoadInputAsset<UInputAction>(TEXT("/Game/Input/IA_AggressiveTackle.IA_AggressiveTackle"));
	static UInputAction* Switch = LoadInputAsset<UInputAction>(TEXT("/Game/Input/IA_Switch.IA_Switch"));
	static UInputAction* TauntIA = LoadInputAsset<UInputAction>(TEXT("/Game/Input/IA_Taunt.IA_Taunt"));
	static UInputAction* Look = LoadInputAsset<UInputAction>(TEXT("/Game/Input/IA_Look.IA_Look"));
	static UInputAction* LookStick = LoadInputAsset<UInputAction>(TEXT("/Game/Input/IA_LookStick.IA_LookStick"));
	static UInputAction* CameraIA = LoadInputAsset<UInputAction>(TEXT("/Game/Input/IA_Camera.IA_Camera"));
	MappingContext = IMC;
	MoveAction = Move;
	SprintAction = Sprint;
	WalkAction = Walk;
	PassAction = PassIA;
	ShootAction = Shoot;
	TackleAction = TackleIA;
	AggressiveTackleAction = Aggressive;
	SwitchAction = Switch;
	TauntAction = TauntIA;
	LookAction = Look;
	LookStickAction = LookStick;
	CameraAction = CameraIA;
}

void ASoccerPlayerController::SetConfrontationPrompts(bool bShow)
{
	bConfrontationPromptsShown = bShow;
	UFunction* Function = PromptsWidget ? PromptsWidget->FindFunction(TEXT("SetConfrontationPrompts")) : nullptr;
	if (!Function)
	{
		return; // WBP_Prompts missing: already logged in BeginPlay
	}
	struct { bool bShow; } Params{ bShow };
	PromptsWidget->ProcessEvent(Function, &Params);
	if (PaceRows) { PaceRows->SetVisibility(bShow ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible); }
	if (!bShow) { UpdateControlsPrompts(); }
}

void ASoccerPlayerController::AddPaceRows()
{
	// WBP_Prompts has no row for sprint and walk. Built here after its PassRow, so the widget itself stays as its artist made it.
	auto Model = [this](const FString& Name) { return PromptsWidget->GetWidgetFromName(FName(Name)); };
	const UWidget* PassRow = Model(TEXT("PassRow"));
	const UTextBlock* PassLabel = Cast<UTextBlock>(Model(TEXT("PassLabel")));
	UPanelWidget* List = PassRow ? PassRow->GetParent() : nullptr;
	if (!PassLabel || !List)
	{
		UE_LOG(LogSoccerInput, Error, TEXT("WBP_Prompts has no PassRow or PassLabel: sprint and walk are not listed."));
		return;
	}
	auto CopySlot = [](const UWidget* From, UPanelSlot* To)
	{
		auto Copy = [](const auto* A, auto* B)
		{
			if (A && B) { B->SetPadding(A->GetPadding()); B->SetSize(A->GetSize()); B->SetHorizontalAlignment(A->GetHorizontalAlignment()); B->SetVerticalAlignment(A->GetVerticalAlignment()); }
		};
		Copy(Cast<UHorizontalBoxSlot>(From->Slot), Cast<UHorizontalBoxSlot>(To));
		Copy(Cast<UVerticalBoxSlot>(From->Slot), Cast<UVerticalBoxSlot>(To));
	};
	auto CopyText = [this](const UTextBlock* From, const FString& Text)
	{
		UTextBlock* To = NewObject<UTextBlock>(PromptsWidget);
		To->SetFont(From->GetFont());
		To->SetColorAndOpacity(From->GetColorAndOpacity());
		To->SetText(FText::FromString(Text));
		return To;
	};
	UVerticalBox* Rows = NewObject<UVerticalBox>(PromptsWidget);
	auto AddRow = [&](const FString& Key, const FString& Pad, const FString& Name)
	{
		UHorizontalBox* Row = NewObject<UHorizontalBox>(PromptsWidget);
		CopySlot(PassRow, Rows->AddChild(Row));
		for (const TPair<FString, FString>& Part : { TPair<FString, FString>(TEXT("PassKey"), Key), TPair<FString, FString>(TEXT("PassPad"), Pad) })
		{
			const USizeBox* Size = Cast<USizeBox>(Model(Part.Key + TEXT("Size")));
			const UBorder* Box = Cast<UBorder>(Model(Part.Key));
			const UTextBlock* Text = Cast<UTextBlock>(Model(Part.Key + TEXT("Text")));
			if (!Size || !Box || !Text) { continue; }
			UBorder* NewBox = NewObject<UBorder>(PromptsWidget);
			NewBox->SetBrush(Box->Background);
			NewBox->SetBrushColor(Box->GetBrushColor());
			NewBox->SetPadding(Box->GetPadding());
			NewBox->SetHorizontalAlignment(Box->GetHorizontalAlignment());
			NewBox->SetVerticalAlignment(Box->GetVerticalAlignment());
			UTextBlock* NewText = CopyText(Text, Part.Value);
			NewText->SetJustification(ETextJustify::Center);
			NewBox->AddChild(NewText);
			if (Part.Value.IsEmpty()) { NewBox->SetVisibility(ESlateVisibility::Hidden); } // its place stays, so the names line up
			USizeBox* NewSize = NewObject<USizeBox>(PromptsWidget);
			if (Size->GetWidthOverride() > 0.f) { NewSize->SetWidthOverride(Size->GetWidthOverride()); }
			if (Size->GetHeightOverride() > 0.f) { NewSize->SetHeightOverride(Size->GetHeightOverride()); }
			if (Size->GetMinDesiredWidth() > 0.f) { NewSize->SetMinDesiredWidth(Size->GetMinDesiredWidth()); }
			if (Size->GetMinDesiredHeight() > 0.f) { NewSize->SetMinDesiredHeight(Size->GetMinDesiredHeight()); }
			NewSize->AddChild(NewBox);
			CopySlot(Size, Row->AddChild(NewSize));
		}
		CopySlot(PassLabel, Row->AddChild(CopyText(PassLabel, Name)));
	};
	auto Key = [this](const UInputAction* Action) { return GetPromptLabel(MappingContext, Action, false).ToString().ToUpper().Replace(TEXT("LEFT "), TEXT("L ")); };
	AddRow(Key(SprintAction), TEXT("RT"), TEXT("SPRINT"));
	AddRow(Key(WalkAction), FString(), TEXT("WALK")); // on a gamepad the stick does it
	List->AddChild(Rows);
	PaceRows = Rows;
}

FText ASoccerPlayerController::GetPromptLabel(const UInputMappingContext* Context, const UInputAction* Action, bool bGamepad)
{
	if (Context && Action)
	{
		for (const FEnhancedActionKeyMapping& Mapping : Context->GetMappings())
		{
			if (Mapping.Action != Action || Mapping.Key.IsGamepadKey() != bGamepad) { continue; }
			// The engine's names for these ("Gamepad Face Button Bottom") don't fit a key box.
			// shortcut: Xbox letters on every pad, add a PlayStation set with the device icons (SEN-203)
			if (Mapping.Key == EKeys::Gamepad_FaceButton_Bottom) { return INVTEXT("A"); }
			if (Mapping.Key == EKeys::Gamepad_FaceButton_Right)  { return INVTEXT("B"); }
			if (Mapping.Key == EKeys::Gamepad_FaceButton_Left)   { return INVTEXT("X"); }
			if (Mapping.Key == EKeys::Gamepad_FaceButton_Top)    { return INVTEXT("Y"); }
			return Mapping.Key.GetDisplayName(false);
		}
	}
	return INVTEXT("?");
}

void ASoccerPlayerController::FillConfrontationLabels()
{
	const TTuple<const TCHAR*, const UInputAction*, bool> Labels[] = {
		{ TEXT("ArgueKeyText"), PassAction, false }, { TEXT("ArguePadText"), PassAction, true },
		{ TEXT("ShoveKeyText"), AggressiveTackleAction, false }, { TEXT("ShovePadText"), AggressiveTackleAction, true } };
	for (const auto& [Name, Action, bGamepad] : Labels)
	{
		if (UTextBlock* Text = Cast<UTextBlock>(PromptsWidget->GetWidgetFromName(Name)))
		{
			Text->SetText(GetPromptLabel(MappingContext, Action, bGamepad));
		}
		else
		{
			UE_LOG(LogSoccerInput, Error, TEXT("WBP_Prompts has no text block %s: its button name will not show."), Name);
		}
	}
}

void ASoccerPlayerController::BeginPlay()
{
	Super::BeginPlay();
	// SEN-110: Asmita's UMG screens. WBP_Start is not added here: nothing gates kickoff on "Press Start" yet.
	if (IsLocalController())
	{
		// The match HUD and the full-time screen are drawn by ASoccerHUD now (WBP_HUD / WBP_FullTime are retired).
		for (const TCHAR* Name : { TEXT("Prompts"), TEXT("CardPopup") })
		{
			const FString Path = FString::Printf(TEXT("/Game/UI/WBP_%s.WBP_%s_C"), Name, Name);
			UClass* WidgetClass = LoadClass<UUserWidget>(nullptr, *Path);
			UUserWidget* Widget = WidgetClass ? CreateWidget<UUserWidget>(this, WidgetClass) : nullptr;
			if (!Widget)
			{
				UE_LOG(LogSoccerInput, Error, TEXT("%s missing or failed to create: the %s screen will not show."), *Path, Name);
				continue;
			}
			Widget->AddToViewport(10);
			if (FCString::Strcmp(Name, TEXT("Prompts")) == 0)
			{
				PromptsWidget = Widget;
				FillConfrontationLabels();
				AddPaceRows();
			}
			else
			{
				CardWidget = Widget;
			}
		}
		UpdateControlsPrompts();
	}

	if (!MappingContext)
	{
		UE_LOG(LogSoccerInput, Error, TEXT("IMC_Soccer missing: run Tools/ue_controls_setup.py. Controls are unbound."));
	}
	if (ASoccerGameState* GS = GetWorld()->GetGameState<ASoccerGameState>())
	{
		GS->OnMatchEvent.AddDynamic(this, &ASoccerPlayerController::OnCutEvent);
	}
}

void ASoccerPlayerController::SetupInputComponent()
{
	Super::SetupInputComponent();

	UEnhancedInputComponent* Input = Cast<UEnhancedInputComponent>(InputComponent);
	if (!Input)
	{
		UE_LOG(LogSoccerInput, Error, TEXT("InputComponent is not an EnhancedInputComponent; check DefaultInput.ini."));
		return;
	}
	auto Bind = [Input, this](UInputAction* Action, ETriggerEvent Event, void (ASoccerPlayerController::*Handler)(const FInputActionValue&))
	{
		if (Action)
		{
			Input->BindAction(Action, Event, this, Handler);
		}
	};
	Bind(MoveAction, ETriggerEvent::Triggered, &ASoccerPlayerController::OnMove);
	Bind(MoveAction, ETriggerEvent::Completed, &ASoccerPlayerController::OnMoveStopped);
	// Triggered (every frame while held), not Started: holding Shift through a player switch keeps the new player sprinting.
	Bind(SprintAction, ETriggerEvent::Triggered, &ASoccerPlayerController::OnSprintStarted);
	Bind(SprintAction, ETriggerEvent::Completed, &ASoccerPlayerController::OnSprintStopped);
	Bind(WalkAction, ETriggerEvent::Triggered, &ASoccerPlayerController::OnWalk);
	Bind(WalkAction, ETriggerEvent::Completed, &ASoccerPlayerController::OnWalk);
	Bind(PassAction, ETriggerEvent::Started, &ASoccerPlayerController::OnPass);
	Bind(ShootAction, ETriggerEvent::Started, &ASoccerPlayerController::OnShootStarted);
	Bind(ShootAction, ETriggerEvent::Completed, &ASoccerPlayerController::OnShootReleased);
	Bind(TackleAction, ETriggerEvent::Started, &ASoccerPlayerController::OnTackle);
	Bind(AggressiveTackleAction, ETriggerEvent::Started, &ASoccerPlayerController::OnAggressiveTackle);
	Bind(SwitchAction, ETriggerEvent::Started, &ASoccerPlayerController::OnSwitch);
	Bind(TauntAction, ETriggerEvent::Started, &ASoccerPlayerController::OnTaunt);
	Bind(LookAction, ETriggerEvent::Triggered, &ASoccerPlayerController::OnLook);
	Bind(LookStickAction, ETriggerEvent::Triggered, &ASoccerPlayerController::OnLookStick);
	Bind(CameraAction, ETriggerEvent::Started, &ASoccerPlayerController::OnCamera);
	// Full-time screen: Enter or the gamepad's bottom face button plays again.
	InputComponent->BindKey(EKeys::Enter, IE_Pressed, this, &ASoccerPlayerController::OnRematch);
	InputComponent->BindKey(EKeys::Gamepad_FaceButton_Bottom, IE_Pressed, this, &ASoccerPlayerController::OnRematch);
	InputComponent->BindKey(ControlsHelpKey(), IE_Pressed, this, &ASoccerPlayerController::OnToggleControlsHelp);
	InputComponent->BindKey(EKeys::Gamepad_Special_Left, IE_Pressed, this, &ASoccerPlayerController::OnToggleControlsHelp);
}

void ASoccerPlayerController::OnRematch()
{
	if (TrySkipGoal()) { return; }
	const ASoccerGameState* GS = GetWorld()->GetGameState<ASoccerGameState>();
	ASoccerGameMode* Mode = GetWorld()->GetAuthGameMode<ASoccerGameMode>();
	if (GS && Mode && GS->MatchPhase == EMatchPhase::FullTime)
	{
		Mode->RestartMatch();
	}
}

void ASoccerPlayerController::OnPossess(APawn* InPawn)
{
	// Soccer players get the shared broadcast camera; anything else (a spectator in a test map) keeps the engine's
	// default view handling. Must be set before Super, which reads it.
	const bool bSoccer = Cast<ASoccerCharacter>(InPawn) != nullptr;
	bAutoManageActiveCameraTarget = !bSoccer;
	Super::OnPossess(InPawn);
	// Soccer controls only on a soccer player: on a test map's spectator pawn they would fight its own WASD flying.
	UEnhancedInputLocalPlayerSubsystem* Input = ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(GetLocalPlayer());
	if (Input && MappingContext)
	{
		if (bSoccer && !Input->HasMappingContext(MappingContext))
		{
			Input->AddMappingContext(MappingContext, 0);
		}
		else if (!bSoccer)
		{
			Input->RemoveMappingContext(MappingContext);
		}
	}
	if (!bSoccer)
	{
		return;
	}
	if (!FollowCamera)
	{
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		FollowCamera = GetWorld()->SpawnActor<ACameraActor>(Params);
		FollowCamera->GetCameraComponent()->SetFieldOfView(CameraFOV);
		FollowCamera->GetCameraComponent()->bConstrainAspectRatio = false;
		UpdateCamera(0.f, true);
		SetViewTarget(FollowCamera);
	}
	ShootPressTime = -1.f; // a charge started on the old player doesn't carry over
	for (float& Until : BufferedUntil) { Until = -1.f; } // nor does a buffered pass, shot or tackle
}

ASoccerCharacter* ASoccerPlayerController::GetSoccerPawn() const
{
	return Cast<ASoccerCharacter>(GetPawn());
}

FVector ASoccerPlayerController::GetAimDirection() const
{
	const APawn* P = GetPawn();
	if (MoveInput.SizeSquared() < 0.04f && IsBehindCamera())
	{
		return FRotator(0.f, LookView.Yaw, 0.f).Vector(); // standing still, you aim where you look
	}
	if (MoveInput.SizeSquared() < 0.04f || !FollowCamera)
	{
		return P ? P->GetActorForwardVector() : FVector::ForwardVector;
	}
	const FRotator Yaw(0.f, FollowCamera->GetActorRotation().Yaw, 0.f);
	const FRotationMatrix M(Yaw);
	return (M.GetUnitAxis(EAxis::X) * MoveInput.Y + M.GetUnitAxis(EAxis::Y) * MoveInput.X).GetSafeNormal2D();
}

bool ASoccerPlayerController::IsPlayAllowed() const
{
	// Test maps without a soccer game state keep their controls.
	const ASoccerGameState* GS = GetWorld()->GetGameState<ASoccerGameState>();
	return (!GS || GS->MatchPhase == EMatchPhase::Playing) && !IsMatchFrozen();
}

bool ASoccerPlayerController::IsMatchFrozen() const
{
	const ASoccerGameMode* Mode = GetWorld()->GetAuthGameMode<ASoccerGameMode>();
	return Mode && Mode->Replay && Mode->Replay->IsFrozen();
}

void ASoccerPlayerController::OnMove(const FInputActionValue& Value)
{
	MoveInput = Value.Get<FVector2D>();
	if (APawn* P = IsPlayAllowed() ? GetPawn() : nullptr) // frozen for kickoff, goal celebration, half time and full time
	{
		// Keys are all or nothing: Walk gives them the slow end of a stick. Sprint wins if both are held.
		P->AddMovementInput(GetAimDirection(), FMath::Min(MoveInput.Size(), bWalkHeld && !bSprintHeld ? 0.4f : 1.f));
	}
}

void ASoccerPlayerController::AddLook(const FVector2D& Degrees)
{
	if (USoccerSetPieceComponent* SetPiece = GetSetPiece(); SetPiece && SetPiece->TurnAim(Degrees.X))
	{
		return; // at a free kick looking and aiming are the same thing
	}
	if (!IsBehindCamera() || Degrees.IsNearlyZero() || IsMatchFrozen())
	{
		return;
	}
	LookView.Yaw = FRotator::NormalizeAxis(LookView.Yaw + Degrees.X);
	LookView.Pitch = FMath::Clamp(LookView.Pitch + Degrees.Y, BehindPitchRange.X, BehindPitchRange.Y);
	LastLookTime = GetWorld()->GetTimeSeconds();
}

void ASoccerPlayerController::OnLook(const FInputActionValue& Value)
{
	AddLook(Value.Get<FVector2D>() * MouseLookSpeed); // travel since the last frame, so no delta time
}

void ASoccerPlayerController::OnLookStick(const FInputActionValue& Value)
{
	AddLook(Value.Get<FVector2D>() * StickLookSpeed * GetWorld()->GetDeltaSeconds());
}

void ASoccerPlayerController::OnCamera(const FInputActionValue&)
{
	CVarSoccerCamera->Set(CVarSoccerCamera.GetValueOnGameThread() == 0 ? 1 : 0, ECVF_SetByConsole);
}

bool ASoccerPlayerController::ShouldShowControlsHelp() const
{
	return ShowsPrompts(bConfrontationPromptsShown, bControlsHelpPinned, ControlsPlaySeconds);
}

void ASoccerPlayerController::OnToggleControlsHelp()
{
	bControlsHelpPinned = !ShowsPrompts(false, bControlsHelpPinned, ControlsPlaySeconds);
	ControlsPlaySeconds = 60.f; // the player has chosen, so the first minute's rule is over
	UpdateControlsPrompts();
}

void ASoccerPlayerController::UpdateControlsPrompts()
{
	if (!PromptsWidget || GoalShot != EGoalShot::None || CardReferee.IsValid())
	{
		return;
	}
	PromptsWidget->SetRenderOpacity(ShouldShowControlsHelp() ? 1.f : 0.f);
}

void ASoccerPlayerController::OnMoveStopped(const FInputActionValue&)
{
	MoveInput = FVector2D::ZeroVector;
}

void ASoccerPlayerController::OnWalk(const FInputActionValue& Value)
{
	bWalkHeld = Value.Get<bool>();
}

void ASoccerPlayerController::OnSprintStarted(const FInputActionValue&)
{
	bSprintHeld = true;
	if (ASoccerCharacter* C = IsPlayAllowed() ? GetSoccerPawn() : nullptr) { C->SetSprinting(true); }
}

void ASoccerPlayerController::OnSprintStopped(const FInputActionValue&)
{
	bSprintHeld = false;
	if (ASoccerCharacter* C = GetSoccerPawn()) { C->SetSprinting(false); }
}

bool ASoccerPlayerController::TryBuffered(EBufferedAction Action)
{
	ASoccerCharacter* C = IsPlayAllowed() ? GetSoccerPawn() : nullptr;
	if (!C)
	{
		return false;
	}
	switch (Action)
	{
	case EBufferedAction::Pass:       return C->Pass(GetAimDirection());
	case EBufferedAction::Tackle:     return C->Tackle(false);
	case EBufferedAction::Aggressive: return C->Combat->TryStomp() || C->Tackle(true); // near a downed opponent the button is the stomp
	case EBufferedAction::Shoot:      return C->Shoot(BufferedCharge, GetAimDirection());
	}
	return false;
}

void ASoccerPlayerController::PressBuffered(EBufferedAction Action)
{
	// A press that fails (ball not reached yet, still cooling down) is retried for InputBufferTime, so a slightly early press isn't lost.
	if (!TryBuffered(Action))
	{
		BufferedUntil[static_cast<int32>(Action)] = GetWorld()->GetTimeSeconds() + InputBufferTime;
	}
}

void ASoccerPlayerController::OnPass(const FInputActionValue&)
{
	if (TrySkipGoal() || TryConfront(EConfrontationChoice::Argue)) { return; } // after a red card E is "argue"
	if (USoccerSetPieceComponent* SetPiece = GetSetPiece(); SetPiece && SetPiece->RequestKick(false, 0.f)) { return; }
	PressBuffered(EBufferedAction::Pass);
}

void ASoccerPlayerController::OnShootStarted(const FInputActionValue&)
{
	if (TrySkipGoal()) { return; }
	ShootPressTime = GetWorld()->GetTimeSeconds();
}

void ASoccerPlayerController::OnShootReleased(const FInputActionValue&)
{
	ASoccerCharacter* C = GetSoccerPawn();
	if (!C || ShootPressTime < 0.f)
	{
		return;
	}
	const float Charge = FMath::Clamp((GetWorld()->GetTimeSeconds() - ShootPressTime) / ShootChargeTime, 0.f, 1.f);
	ShootPressTime = -1.f;
	if (USoccerSetPieceComponent* SetPiece = GetSetPiece(); (SetPiece && SetPiece->RequestKick(true, Charge)) || !IsPlayAllowed())
	{
		return;
	}
	ShootBuffered(Charge);
}

void ASoccerPlayerController::ShootBuffered(float Charge)
{
	BufferedCharge = Charge;
	PressBuffered(EBufferedAction::Shoot);
}

bool ASoccerPlayerController::TrySkill(bool bSecondButton)
{
	ASoccerCharacter* Me = Cast<ASoccerCharacter>(GetPawn());
	if (!Me || !IsPlayAllowed() || !Me->HasBall())
	{
		return false; // without the ball the button tackles
	}
	float Side = 1.f;
	const ESoccerSkill Skill = SoccerSkill::Choose(Me->GetLastMovementInputVector(), Me->GetActorForwardVector(), bSecondButton, Me->GetSkillSide(), Side);
	Me->TrySkill(Skill, Side);
	return true; // still in the last one: not a tackle on himself
}

void ASoccerPlayerController::OnTackle(const FInputActionValue&)
{
	if (TrySkipGoal() || TrySkill(false)) { return; }
	PressBuffered(EBufferedAction::Tackle);
}

void ASoccerPlayerController::OnAggressiveTackle(const FInputActionValue&)
{
	if (TrySkipGoal() || TryConfront(EConfrontationChoice::Shove) || TrySkill(true)) { return; } // after a red card F is "shove the ref"
	PressBuffered(EBufferedAction::Aggressive);
}

float ASoccerPlayerController::GetShootCharge() const
{
	const USoccerSetPieceComponent* SetPiece = GetSetPiece();
	return (ShootPressTime < 0.f || !(IsPlayAllowed() || (SetPiece && SetPiece->IsHumanAiming()))) ? 0.f : FMath::Clamp((GetWorld()->GetTimeSeconds() - ShootPressTime) / ShootChargeTime, 0.f, 1.f);
}

void ASoccerPlayerController::OnSwitch(const FInputActionValue&)
{
	if (TrySkipGoal()) { return; }
	if (const USoccerSetPieceComponent* SetPiece = GetSetPiece(); SetPiece && SetPiece->IsDriving())
	{
		return; // the free-kick taker is yours
	}
	SwitchPlayer();
}

bool ASoccerPlayerController::TryConfront(EConfrontationChoice Choice)
{
	ASoccerGameMode* Mode = GetWorld()->GetAuthGameMode<ASoccerGameMode>();
	return Mode && Mode->Confrontation && Mode->Confrontation->Choose(GetSoccerPawn(), Choice);
}

void ASoccerPlayerController::OnTaunt(const FInputActionValue&)
{
	if (IsMatchFrozen())
	{
		return;
	}
	ASoccerGameMode* Mode = GetWorld()->GetAuthGameMode<ASoccerGameMode>();
	if (Mode && Mode->Confrontation)
	{
		Mode->Confrontation->TryTaunt(GetSoccerPawn());
	}
}

int32 ASoccerPlayerController::ChooseNearest(const FVector& Target, const TArray<FVector>& Candidates, int32 Exclude)
{
	int32 Best = INDEX_NONE;
	float BestDist = TNumericLimits<float>::Max();
	for (int32 i = 0; i < Candidates.Num(); ++i)
	{
		const float Dist = FVector::DistSquared2D(Target, Candidates[i]);
		if (i != Exclude && Dist < BestDist)
		{
			BestDist = Dist;
			Best = i;
		}
	}
	return Best;
}

int32 ASoccerPlayerController::ChooseSwitch(const FVector& Me, const FVector& Stick, const FVector& Ball, const FVector& OwnGoal, bool bTeamHasBall,
	const TArray<FVector>& Mates, const TArray<bool>& Visited, int32 Shown)
{
	const FVector Aim = Stick.GetSafeNormal2D();
	const FVector Home = (OwnGoal - Ball).GetSafeNormal2D();
	auto Cheapest = [&](bool bAimed, bool bSkipVisited)
	{
		int32 Best = INDEX_NONE;
		float BestCost = TNumericLimits<float>::Max();
		for (int32 i = 0; i < Mates.Num(); ++i)
		{
			if (bSkipVisited && Visited.IsValidIndex(i) && Visited[i])
			{
				continue;
			}
			const float ToBall = FVector::Dist2D(Mates[i], Ball);
			const float Upfield = -FVector::DotProduct(Mates[i] - Ball, Home); // cm in front of the ball
			float Cost = i == Shown ? -150.f : 0.f;
			if (bAimed)
			{
				const float Dot = FVector::DotProduct(Aim, (Mates[i] - Me).GetSafeNormal2D());
				if (Dot < 0.5f) // 60 degrees either side
				{
					continue;
				}
				Cost += (1.f - Dot) * 3000.f + 0.3f * FVector::Dist2D(Mates[i], Me) + 0.2f * ToBall;
			}
			else if (bTeamHasBall)
			{
				Cost += ToBall - 0.5f * FMath::Clamp(Upfield, -1000.f, 1000.f);
			}
			else
			{
				Cost += ToBall + (Upfield > 0.f ? 600.f : 0.f); // a man the ball has gone past is no defender
			}
			if (Cost < BestCost)
			{
				BestCost = Cost;
				Best = i;
			}
		}
		return Best;
	};
	int32 Pick = Aim.IsNearlyZero() ? INDEX_NONE : Cheapest(true, false);
	Pick = Pick == INDEX_NONE ? Cheapest(false, true) : Pick;
	return Pick == INDEX_NONE ? Cheapest(false, false) : Pick;
}

ASoccerCharacter* ASoccerPlayerController::PickSwitchTarget(const ASoccerCharacter* Current, bool bAuto) const
{
	const ASoccerBall* Ball = Current ? Current->GetBall() : nullptr;
	const ASoccerGameState* GS = GetWorld()->GetGameState<ASoccerGameState>();
	if (!Ball)
	{
		return nullptr;
	}
	// The ball where it will be in a moment, so a pass in flight already points at the receiver.
	FVector BallLoc = Ball->GetActorLocation();
	if (!Ball->Dribbler && Ball->Mesh)
	{
		BallLoc += Ball->Mesh->GetPhysicsLinearVelocity() * 0.35f;
	}
	TArray<ASoccerCharacter*> Mates;
	TArray<FVector> Locations;
	TArray<bool> Visited;
	const bool bWalking = GetWorld()->GetTimeSeconds() < SwitchWalkUntil;
	for (TActorIterator<ASoccerCharacter> It(GetWorld()); It; ++It)
	{
		const bool bKeeper = It->FormationRole == EFormationRole::Keeper;
		if (*It == Current || It->Team != Current->Team || It->bIsReferee || It->IsDowned() || (bKeeper && (bAuto || !It->HasBall() || It->IsKickPending())))
		{
			continue;
		}
		Mates.Add(*It);
		Locations.Add(It->GetActorLocation());
		Visited.Add(bWalking && !bAuto && SwitchWalk.Contains(*It));
	}
	const float AttackSign = GS ? GS->GetAttackSign(Current->Team) : (Current->Team == ETeam::Cat ? 1.f : -1.f); // test maps have no soccer game state
	const FVector OwnGoal(-AttackSign * SoccerPitch::HalfLength, 0.f, 0.f);
	const FVector Stick = bAuto || MoveInput.SizeSquared() < 0.04f ? FVector::ZeroVector : GetAimDirection();
	const int32 Pick = ChooseSwitch(Current->GetActorLocation(), Stick, BallLoc, OwnGoal, Ball->Dribbler && Ball->Dribbler->Team == Current->Team,
		Locations, Visited, bAuto ? INDEX_NONE : Mates.IndexOfByKey(SwitchTarget.Get()));
	return Mates.IsValidIndex(Pick) ? Mates[Pick] : nullptr;
}

bool ASoccerPlayerController::ShouldAutoSwitch(float CurrentDist, float CandidateDist, float Closer)
{
	return CandidateDist <= CurrentDist * Closer && CurrentDist - CandidateDist > 200.f;
}

bool ASoccerPlayerController::WantsAutoSwitch(const FSwitchView& V, float Closer, float Cooldown, float KickoffHold)
{
	if (V.bBusy || V.SinceSwitch < Cooldown)
	{
		return false;
	}
	if (V.bPassedToMate)
	{
		return true;
	}
	if (V.SinceKickoff < KickoffHold)
	{
		return false;
	}
	if (V.bOurBall)
	{
		return V.bMateHasBall && V.bFollowBall; // follow the man who wins it, not every pass between team-mates, nor back to the man you just left
	}
	if (V.bGoalSide)
	{
		return false;
	}
	// Out of the play: a team-mate is much closer, and you are not nearly there or on your way. While the opponents pass it round, control must not hop after every ball.
	return (V.bJustLost || V.SinceSwitch >= 2.5f * Cooldown) && V.MyDistance > (V.bRunningAtBall ? 1400.f : 800.f) && ShouldAutoSwitch(V.MyDistance, V.MateDistance, Closer);
}

bool ASoccerPlayerController::SwitchTo(ASoccerCharacter* Target)
{
	ASoccerCharacter* Current = GetSoccerPawn();
	if (!Current || !Target || Target == Current)
	{
		return false;
	}
	// Hand the new player's AI controller to the old player, so SEN-107's AI drives it and no controller is orphaned.
	AController* FreedAI = Target->GetController();
	Possess(Target);
	if (FreedAI)
	{
		FreedAI->Possess(Current);
	}
	else
	{
		Current->SpawnDefaultController();
	}
	LastSwitchTime = GetWorld()->GetTimeSeconds();
	SwitchTarget = IsPlayAllowed() ? PickSwitchTarget(Target, false) : nullptr;
	UE_LOG(LogSoccerInput, Display, TEXT("Switch: %s -> %s"), *Current->GetName(), *Target->GetName());
	return true;
}

bool ASoccerPlayerController::SwitchPlayer()
{
	ASoccerCharacter* Current = GetSoccerPawn();
	ASoccerCharacter* Target = IsPlayAllowed() ? PickSwitchTarget(Current, false) : nullptr;
	if (!Target)
	{
		return false;
	}
	const float Now = GetWorld()->GetTimeSeconds();
	if (Now >= SwitchWalkUntil || SwitchWalk.Contains(Target)) // a new walk, or once round the whole team
	{
		SwitchWalk.Reset();
	}
	SwitchWalk.AddUnique(Current);
	SwitchWalk.AddUnique(Target);
	SwitchWalkUntil = Now + SwitchWalkSeconds;
	bFollowBall = false; // the player chose: leave him there until the ball is lost or his own man has played it
	return SwitchTo(Target);
}

void ASoccerPlayerController::TickAutoSwitch()
{
	const float Now = GetWorld()->GetTimeSeconds();
	const ASoccerCharacter* Current = GetSoccerPawn();
	SwitchTarget = IsPlayAllowed() ? PickSwitchTarget(Current, false) : nullptr;
	const ASoccerBall* Ball = Current ? Current->GetBall() : nullptr;
	if (!Ball || !IsPlayAllowed())
	{
		return;
	}
	ASoccerCharacter* Dribbler = Ball->Dribbler;
	ASoccerCharacter* Toucher = Ball->LastToucher.Get();
	// An opponent's touch counts even if he never had it under control, and so does your own (a free kick is never dribbled); a team-mate has to pick it up.
	if (ASoccerCharacter* Holder = Dribbler ? Dribbler : (Toucher && (Toucher == Current || Toucher->Team != Current->Team) ? Toucher : nullptr))
	{
		if (Holder == Current || Holder->Team != Current->Team)
		{
			bFollowBall = true;
		}
		else if (Holder != LastHolder && LastHolder.IsValid() && LastHolder != Current && LastHolder->Team == Current->Team)
		{
			bFollowBall = false; // one team-mate to another
		}
		LastHolder = Holder;
	}
	if (!bAutoSwitch || bDebugControls || bCameraParked || Current->bIsReferee || Current->IsDowned())
	{
		return;
	}
	ASoccerCharacter* Receiver = Ball->GetReceiver();
	Receiver = Receiver && Receiver->Team == Current->Team ? Receiver : nullptr;
	auto IsOutfieldMate = [Current](const ASoccerCharacter* Who)
	{
		return Who && Who != Current && Who->Team == Current->Team && Who->FormationRole != EFormationRole::Keeper && !Who->IsDowned();
	};
	const ASoccerGameMode* Mode = GetWorld()->GetAuthGameMode<ASoccerGameMode>();
	const FVector ToBall = Ball->GetActorLocation() - Current->GetActorLocation();
	const bool bKeeper = Current->FormationRole == EFormationRole::Keeper;
	const ASoccerGoal* Attacked = Current->GetAttackedGoal();
	const FVector Home = Attacked ? (-Attacked->GetActorLocation() - Ball->GetActorLocation()).GetSafeNormal2D() : FVector::ZeroVector; // from the ball to the own goal, the mirror image
	if (Dribbler && Dribbler->Team == Current->Team)
	{
		LastOurBallTime = Now;
	}
	FSwitchView View;
	View.SinceSwitch = Now - LastSwitchTime;
	View.SinceKickoff = Mode ? Now - Mode->LastKickoffTime : View.SinceKickoff;
	View.bBusy = Current->HasBall() || Current->IsTackling() || Current->IsKickPending() || Receiver == Current;
	View.bPassedToMate = Toucher == Current && IsOutfieldMate(Receiver);
	View.bOurBall = Receiver || (Dribbler && Dribbler->Team == Current->Team);
	View.bMateHasBall = IsOutfieldMate(Dribbler);
	View.bFollowBall = bFollowBall;
	View.bGoalSide = !bKeeper && (FVector::DotProduct(-ToBall, Home) > 0.f || FVector::DotProduct(Current->GetVelocity(), Home) > 200.f);
	View.bJustLost = LastOurBallTime > LastSwitchTime;
	View.bRunningAtBall = MoveInput.SizeSquared() >= 0.04f && FVector::DotProduct(GetAimDirection(), ToBall.GetSafeNormal2D()) > 0.5f;
	View.MyDistance = bKeeper ? 10000.f : ToBall.Size2D(); // a keeper without the ball belongs to the AI
	ASoccerCharacter* Best = View.bPassedToMate ? Receiver : (View.bMateHasBall ? Dribbler : PickSwitchTarget(Current, true));
	View.MateDistance = Best ? FVector::Dist2D(Best->GetActorLocation(), Ball->GetActorLocation()) : View.MyDistance;
	if (Best && WantsAutoSwitch(View, AutoSwitchCloser, AutoSwitchCooldown, AutoSwitchKickoffHold))
	{
		SwitchTo(Best);
		LastHolder = nullptr; // whoever takes this ball next, it was not passed on by a team-mate you had left
	}
}

FVector ASoccerPlayerController::CameraFocus() const
{
	const ASoccerCharacter* P = GetSoccerPawn();
	// No pawn (AI-only match): watch the ball.
	const ASoccerBall* Ball = P ? P->GetBall() : nullptr;
	if (!Ball)
	{
		const TActorIterator<ASoccerBall> It(GetWorld());
		Ball = It ? *It : nullptr;
	}
	FVector L = FVector::ZeroVector;
	if (P)
	{
		// Lean toward the ball (capped, so the player stays framed) and lead the run, so a sprint doesn't outrun the lag.
		L = P->GetActorLocation() + P->GetVelocity().GetClampedToMaxSize2D(500.f) * CameraLookAhead;
		if (Ball)
		{
			L += ((Ball->GetActorLocation() - P->GetActorLocation()) * CameraBallBias).GetClampedToMaxSize2D(CameraMaxBallPull);
		}
	}
	else if (Ball)
	{
		L = Ball->GetActorLocation();
	}
	return FVector(FMath::Clamp(L.X, -CameraMaxX, CameraMaxX), FMath::Clamp(L.Y * CameraFollowY, -CameraMaxY, CameraMaxY), 0.f);
}

bool ASoccerPlayerController::IsBehindCamera() const
{
	return CVarSoccerCamera.GetValueOnGameThread() == 0 && GetSoccerPawn();
}

FVector ASoccerPlayerController::ComputeBehindPosition(const FVector& Pivot, const FRotator& View, float Distance)
{
	const FVector Back = -View.Vector();
	// The stands rise 40 cm for every 80 cm outwards (Tools/ue_build_match_art.py): stop where the camera would sink into the seats.
	const FVector2D FirstRow(SoccerPitch::HalfLength + 500.f, SoccerPitch::HalfWidth + 260.f);
	for (int32 Axis = 0; Axis < 2; ++Axis)
	{
		const float Clear = Pivot.Z - (90.f + 0.5f * (FMath::Abs(Pivot[Axis]) - FirstRow[Axis])); // first row is 50 cm high, plus 40 to spare
		const float Closing = 0.5f * FMath::Sign(Pivot[Axis]) * Back[Axis] - Back.Z;
		if (Closing > UE_KINDA_SMALL_NUMBER)
		{
			Distance = FMath::Min(Distance, FMath::Max(Clear / Closing, 0.f));
		}
	}
	FVector Position = Pivot + Back * Distance;
	Position.Z = FMath::Max(Position.Z, 35.f); // looking up from the grass, not from under it
	return Position;
}

void ASoccerPlayerController::UpdateBehindCamera(const ASoccerCharacter& Me, float DeltaTime, bool bSnap)
{
	const FVector Pivot = Me.GetActorLocation() + FVector(0.f, 0.f, BehindPivotHeight);
	// Face the ball, or the goal once the player has it. Straight away while play is frozen: the ends swap at half time.
	FVector Face = bSnap ? Me.GetActorForwardVector() : LookView.Vector();
	const ASoccerBall* Ball = Me.GetBall();
	if (const ASoccerGoal* Goal = Me.HasBall() || !IsPlayAllowed() ? Me.GetAttackedGoal() : nullptr)
	{
		Face = Goal->GetActorLocation() - Pivot;
	}
	else if (Ball && FVector::Dist2D(Ball->GetActorLocation(), Pivot) > 200.f) // closer, its direction swings too fast to follow
	{
		Face = Ball->GetActorLocation() - Pivot;
	}
	const FRotator Rest(BehindPitch, Face.Rotation().Yaw, 0.f);
	// While play is frozen nobody runs: a jump of the player means a kickoff placed him (or control moved). Cut, or the camera flies through bodies.
	bSnap |= !IsPlayAllowed() && FVector::Dist(LookPivot, Pivot) > 300.f;
	if (bSnap)
	{
		LookView = Rest;
		LookPivot = Pivot;
	}
	else
	{
		// Never while the player runs with the ball: turning the view would steer the run.
		const bool bDribbling = Me.HasBall() && Me.GetVelocity().Size2D() > 50.f;
		if (!IsPlayAllowed() || (!bDribbling && GetWorld()->GetTimeSeconds() - LastLookTime > RecentreDelay))
		{
			LookView = FMath::RInterpTo(LookView, Rest, DeltaTime, RecentreSpeed);
		}
		// Tight on your own player, slower across the pitch when control moves to a team-mate.
		const float Lag = FMath::GetMappedRangeValueClamped(FVector2D(100.f, 600.f), FVector2D(12.f, 5.f), FVector::Dist(LookPivot, Pivot));
		LookPivot = FMath::VInterpTo(LookPivot, Pivot, DeltaTime, Lag);
	}
	ExtraDistance = bSnap ? 0.f : FMath::FInterpTo(ExtraDistance, 0.f, DeltaTime, 2.f);
	const FVector Shoulder = LookPivot + FRotationMatrix(LookView).GetUnitAxis(EAxis::Y) * BehindSide;
	FollowCamera->SetActorLocationAndRotation(ComputeBehindPosition(Shoulder, LookView, BehindDistance + ExtraDistance), LookView);
	SetAudioListenerAttenuationOverride(nullptr, Me.GetActorLocation());
}

void ASoccerPlayerController::UpdateCamera(float DeltaTime, bool bSnap)
{
	if (!FollowCamera)
	{
		return;
	}
	if (bCameraParked)
	{
		FollowCamera->SetActorTransform(ParkedCamera);
		ClearAudioListenerAttenuationOverride(); // a parked camera hears from where it is
		return;
	}
	if (UpdateFreeKickCamera(bSnap))
	{
		return;
	}
	const ASoccerCharacter* ControlledSoccer = GetSoccerPawn();
	const bool bBehind = IsBehindCamera();
	bSnap |= bBehind != bWasBehind; // a camera change is a cut
	bWasBehind = bBehind;
	FollowCamera->GetCameraComponent()->SetFieldOfView(bBehind ? BehindFOV : CameraFOV);
	if (bBehind)
	{
		UpdateBehindCamera(*ControlledSoccer, DeltaTime, bSnap);
		return;
	}
	const FVector Focus = CameraFocus();
	const float WantedZoom = (ControlledSoccer && ControlledSoccer->HasBall()) ? CameraBallZoom : 1.f;
	CurrentZoom = bSnap ? WantedZoom : FMath::FInterpTo(CurrentZoom, WantedZoom, DeltaTime, CameraZoomSpeed);
	const FVector Wanted = Focus + CameraOffset * CurrentZoom;
	const FVector Location = bSnap ? Wanted : FMath::VInterpTo(FollowCamera->GetActorLocation(), Wanted, DeltaTime, CameraLag);
	FollowCamera->SetActorLocationAndRotation(Location, (Focus - Wanted).Rotation()); // fixed angle: only the position lags
	// SEN-208: measure sound distance from where the camera looks; from the camera itself ATT_Player leaves kicks almost
	// silent. Only distance is overridden, so left/right still follows whichever camera is on screen (cuts included).
	SetAudioListenerAttenuationOverride(nullptr, Focus);
}

// ---- Free kick (USoccerSetPieceComponent) ----

USoccerSetPieceComponent* ASoccerPlayerController::GetSetPiece() const
{
	const ASoccerGameMode* Mode = GetWorld()->GetAuthGameMode<ASoccerGameMode>();
	return Mode ? Mode->SetPiece : nullptr;
}

void ASoccerPlayerController::CutToFreeKick(ASoccerCharacter* Taker)
{
	SwitchTo(Taker);
	ShootPressTime = -1.f; // a button held through the stoppage is not a charge
#if !UE_BUILD_SHIPPING
	FreeKickTestTime = 0.f;
#endif
	if (!FollowCamera)
	{
		return;
	}
	GetWorldTimerManager().ClearTimer(CutTimer);
	bFreeKickCamera = true;
	UpdateCamera(0.f, true);
	SetViewTarget(FollowCamera); // no blend: this cut hides whoever is put on his place
	PlayerCameraManager->SetGameCameraCutThisFrame();
}

bool ASoccerPlayerController::UpdateFreeKickCamera(bool& bSnap)
{
	if (!bFreeKickCamera)
	{
		return false;
	}
	const USoccerSetPieceComponent* SetPiece = GetSetPiece();
	FVector Pivot;
	float Yaw = 0.f;
	if (!SetPiece || !SetPiece->GetCameraView(Pivot, Yaw))
	{
		bFreeKickCamera = false;
		// Your own kick: the behind camera carries on from this very shot. Anything else is a cut back to your player.
		// Not while another camera is on screen (a goal straight from the kick): its blend starts from this one, and a jump here would show.
		if (GetViewTarget() == FollowCamera && (!SetPiece || SetPiece->GetTaker() != GetSoccerPawn() || !IsBehindCamera()))
		{
			bSnap = true;
			PlayerCameraManager->SetGameCameraCutThisFrame();
		}
		return false;
	}
	LookView = FRotator(FreeKickPitch, Yaw, 0.f);
	ExtraDistance = FreeKickExtraDistance;
	LookPivot = Pivot + FVector(0.f, 0.f, 92.f + BehindPivotHeight); // a standing player's middle is 92 cm up
	LastLookTime = GetWorld()->GetTimeSeconds();
	bWasBehind = IsBehindCamera();
	FollowCamera->GetCameraComponent()->SetFieldOfView(BehindFOV);
	const FVector Shoulder = LookPivot + FRotationMatrix(LookView).GetUnitAxis(EAxis::Y) * BehindSide;
	FollowCamera->SetActorLocationAndRotation(ComputeBehindPosition(Shoulder, LookView, BehindDistance + ExtraDistance), LookView);
	SetAudioListenerAttenuationOverride(nullptr, Pivot);
	return true;
}

void ASoccerPlayerController::TickFreeKick(float DeltaTime)
{
	USoccerSetPieceComponent* SetPiece = GetSetPiece();
	if (SetPiece && SetPiece->IsTaking())
	{
		LastSwitchTime = GetWorld()->GetTimeSeconds(); // you stay with the taker for a moment after his kick
	}
	if (!SetPiece || !SetPiece->IsHumanAiming())
	{
		return;
	}
	SetPiece->TurnAim(MoveInput.X * SetPiece->AimTurnSpeed * DeltaTime);
#if !UE_BUILD_SHIPPING
	if (const int32 Test = CVarFreeKickTest.GetValueOnGameThread())
	{
		auto Key = [this](const FKey& Which, bool bDown)
		{
			InputKey(FInputKeyEventArgs(nullptr, FInputDeviceId::CreateFromInternalId(0), Which, bDown ? IE_Pressed : IE_Released, bDown ? 1.f : 0.f, false, 0));
		};
		auto At = [this, DeltaTime](float Time) { return FreeKickTestTime < Time && FreeKickTestTime + DeltaTime >= Time; };
		if (At(0.5f)) { Key(EKeys::D, true); }
		if (At(0.8f)) { Key(EKeys::D, false); }
		if (At(1.f) && Test == 1) { Key(EKeys::SpaceBar, true); }
		if (At(1.7f) && Test == 1) { Key(EKeys::SpaceBar, false); }
		if (At(1.2f) && Test == 2) { Key(EKeys::E, true); }
		if (At(1.3f) && Test == 2) { Key(EKeys::E, false); }
		FreeKickTestTime += DeltaTime;
	}
#endif
}

void ASoccerPlayerController::SoccerCamAt(float X, float Y, float Z, float Pitch, float Yaw)
{
	bCameraParked = true; // applied in UpdateCamera: the camera may not exist yet when this runs from -ExecCmds
	ParkedCamera = FTransform(FRotator(Pitch, Yaw, 0.f), FVector(X, Y, Z));
	FTimerHandle Handle;
	GetWorldTimerManager().SetTimer(Handle, []() { FScreenshotRequest::RequestScreenshot(TEXT("CAMAT"), false, false); }, 2.f, false);
	UE_LOG(LogSoccerInput, Display, TEXT("SoccerCamAt: camera parked at (%.0f, %.0f, %.0f), screenshot in 2 s"), X, Y, Z);
}

void ASoccerPlayerController::PlayerTick(float DeltaTime)
{
	Super::PlayerTick(DeltaTime);
	if (IsMatchFrozen())
	{
		bWasPlayAllowed = false; // a sprint key that is still down counts again afterwards
		if (PromptsWidget) { PromptsWidget->SetRenderOpacity(0.f); }
		return;
	}
	TickAutoSwitch();
	TickGoalShots(DeltaTime);
	TickCardShots();
	TickDebugStage(DeltaTime);
	TickDebugCuts();
	TickFreeKick(DeltaTime);
	UpdateCamera(DeltaTime, false);
	TickDebugLook(DeltaTime);
	const float Now = GetWorld()->GetTimeSeconds();
	for (int32 i = 0; i < BufferedUntil.Num(); ++i)
	{
		if (Now < BufferedUntil[i] && TryBuffered(static_cast<EBufferedAction>(i)))
		{
			BufferedUntil[i] = -1.f;
		}
	}
	// Shift held through a goal freeze: the freeze cleared sprint and no new key press will come, so restore it on resume.
	const bool bAllowed = IsPlayAllowed();
	if (bAllowed && !bWasPlayAllowed && bSprintHeld)
	{
		if (ASoccerCharacter* C = GetSoccerPawn()) { C->SetSprinting(true); }
	}
	bWasPlayAllowed = bAllowed;
	// Prompts follow the red-card window (the component has no event for it): flip them when it opens or closes for this player.
	const ASoccerGameMode* Mode = GetWorld()->GetAuthGameMode<ASoccerGameMode>();
	const bool bWindowOpen = Mode && Mode->Confrontation && Mode->Confrontation->IsWindowOpenFor(GetSoccerPawn());
	if (bWindowOpen != bConfrontationPromptsShown)
	{
		SetConfrontationPrompts(bWindowOpen);
	}
	const ASoccerGameState* GS = GetWorld()->GetGameState<ASoccerGameState>();
	if (GS && (GS->MatchPhase == EMatchPhase::Playing || GS->MatchPhase == EMatchPhase::Kickoff))
	{
		ControlsPlaySeconds += DeltaTime;
	}
	UpdateControlsPrompts();
	if (bDebugControls)
	{
		TickDebugControls(DeltaTime);
	}
	if (bProbe)
	{
		TickAnimProbe(DeltaTime);
	}
}

void ASoccerPlayerController::SoccerDebugSwitch(float Delay)
{
	DebugSwitchPress = 0;
	GetWorldTimerManager().SetTimer(DebugSwitchTimer, FTimerDelegate::CreateWeakLambda(this, [this]()
	{
		if (DebugSwitchPress > 0)
		{
			const bool bOk = SwitchPlayer();
			UE_LOG(LogSoccerInput, Display, TEXT("SoccerDebugSwitch press %d, stick (%.0f, %.0f): %s"), DebugSwitchPress, MoveInput.X, MoveInput.Y,
				bOk ? *GetPawn()->GetName() : TEXT("nobody"));
		}
		MoveInput = DebugSwitchPress >= 4 && DebugSwitchPress < 8 ? FVector2D(1.f, 0.f) : FVector2D::ZeroVector;
		if (++DebugSwitchPress > 8)
		{
			GetWorldTimerManager().ClearTimer(DebugSwitchTimer);
			return;
		}
		FScreenshotRequest::RequestScreenshot(FString::Printf(TEXT("SWITCH_%d"), DebugSwitchPress), true, false);
	}), 0.7f, true, FMath::Max(Delay, 0.01f));
}

void ASoccerPlayerController::SoccerDebugLook()
{
	DebugLookTime = 0.f;
	SetDebugAIEnabled(false);
}

void ASoccerPlayerController::SoccerDebugKeeper(const FString& Side)
{
#if !UE_BUILD_SHIPPING
	StageKind = Side.ToLower() == TEXT("cat") ? -1 : 1; // the sign is only which team
	StageStep = -1;
	StageTime = 0.f;
#endif
}

void ASoccerPlayerController::SoccerDebugSkills(const FString& Side)
{
#if !UE_BUILD_SHIPPING
	StageKind = Side.ToLower() == TEXT("cat") ? -2 : 2;
	StageStep = -1;
	StageTime = 0.f;
#endif
}

void ASoccerPlayerController::SoccerDebugDrill()
{
#if !UE_BUILD_SHIPPING
	StageKind = -3; // the Cat; the Duck follows
	StageStep = -1;
	StageTime = 0.f;
#endif
}

void ASoccerPlayerController::SoccerDebugMoves(const FString& Side)
{
#if !UE_BUILD_SHIPPING
	StageKind = Side.ToLower() == TEXT("cat") ? -7 : 7;
	StageStep = -1;
	StageTime = 0.f;
#endif
}

void ASoccerPlayerController::SoccerDebugReceive()
{
#if !UE_BUILD_SHIPPING
	StageKind = -4; // the Cat; the Duck follows
	StageStep = -1;
	StageTime = 0.f;
#endif
}

void ASoccerPlayerController::SoccerDebugMoments(const FString& Side)
{
#if !UE_BUILD_SHIPPING
	StageKind = Side.ToLower() == TEXT("cat") ? -5 : 5;
	StageStep = -1;
	StageTime = 0.f;
#endif
}

void ASoccerPlayerController::SoccerDebugTackles(const FString& Side)
{
#if !UE_BUILD_SHIPPING
	SoccerDebugMoments(Side);
	StageKind = StageKind < 0 ? -6 : 6;
#endif
}

void ASoccerPlayerController::TickMomentStage(ASoccerCharacter& Me, ASoccerBall& Ball, float DeltaTime)
{
	const bool bTackles = FMath::Abs(StageKind) == 6;
	const float Gap = bTackles ? 7.f : 4.f;
	const int32 Step = FMath::FloorToInt(StageTime / Gap);
	const float In = FMath::Fmod(StageTime, Gap);
	const float Floor = Me.GetActorLocation().Z;
	auto Put = [](ASoccerCharacter& Who, const FVector& At, const FVector& Way)
	{
		Who.CancelKick();
		Who.Combat->StandUp();
		Who.GetBodyMesh()->GetAnimInstance()->Montage_Stop(0.f);
		Who.SetActorLocationAndRotation(At, Way.Rotation(), false, nullptr, ETeleportType::TeleportPhysics);
		Who.GetCharacterMovement()->StopMovementImmediately();
		Who.GetCharacterMovement()->bOrientRotationToMovement = true; // as under a human
		Who.GetCharacterMovement()->RotationRate = GetDefault<ASoccerCharacter>(Who.GetClass())->GetCharacterMovement()->RotationRate;
	};
	if (!StageFoe.IsValid())
	{
		for (TActorIterator<ASoccerCharacter> It(GetWorld()); It && !StageFoe.IsValid(); ++It)
		{
			if (!It->bIsReferee && It->Team != Me.Team && It->FormationRole != EFormationRole::Keeper && !It->IsPlayerControlled()) { StageFoe = *It; }
		}
		if (!StageFoe.IsValid()) { return; }
	}
	ASoccerCharacter& Foe = *StageFoe;
	const ASoccerGoal* Goal = Foe.GetAttackedGoal();
	const int32 Scene = bTackles ? 1 : Step % 3; // he beats a man, wins the ball, blocks a shot
	const float Aside = Step % 2 ? 1.f : -1.f;
	const FVector Sign(Goal && Goal->GetActorLocation().X < 0.f ? -1.f : 1.f, 0.f, 0.f);
	const FVector Corner = Sign * SoccerPitch::HalfLength + FVector(0.f, Aside * Foe.ShotCornerOffset, 0.f);
	if (Step != StageStep)
	{
		StageStep = Step;
		ASoccerCharacter& Man = Scene == 0 ? Me : Foe;
		const FVector From(-700.f * Sign.X, 0.f, Floor), Way = Scene == 0 ? Sign : (Scene == 1 ? Sign : (Corner - From).GetSafeNormal2D());
		Put(Man, From, Way);
		if (Scene == 0) { Put(Foe, From + Sign * 950.f, -Sign); }
		if (Scene == 1) { Put(Me, From + Sign * 900.f + FVector(0.f, Aside * 380.f, 0.f), -Sign); }
		if (Scene == 2) { Put(Me, From + Way * 480.f, -Way); }
		Ball.Release();
		Ball.SetActorLocation(From * FVector(1.f, 1.f, 0.f) + Way * 80.f + FVector(0.f, 0.f, SoccerPitch::BallRestZ), false, nullptr, ETeleportType::TeleportPhysics);
		Ball.AttachToDribbler(&Man);
	}
	const FVector ToBall = (Ball.GetActorLocation() - Me.GetActorLocation()) * FVector(1.f, 1.f, 0.f);
	const float Apart = FVector::Dist2D(Me.GetActorLocation(), Foe.GetActorLocation());
	if (Scene == 0)
	{
		if (Apart < 300.f && In < 2.f) { Me.TrySkill(ESoccerSkill::StepOver, Aside); }
		const bool bPast = FVector::DotProduct(Foe.GetActorLocation() - Me.GetActorLocation(), Sign) < 0.f;
		Me.AddMovementInput(bPast || Apart > 320.f ? Sign : SoccerSkill::Exit(ESoccerSkill::StepOver, Aside), 1.f);
		Foe.AddMovementInput(Foe.GetWrongWay().IsNearlyZero() ? (Ball.GetActorLocation() - Foe.GetActorLocation()).GetSafeNormal2D() : Foe.GetWrongWay(), 0.5f);
	}
	else if (Scene == 1)
	{
		if (Ball.Dribbler == &Foe) { Foe.AddMovementInput(Sign, 1.f); }
		if (!Me.IsPlayingRootMotion()) { Me.AddMovementInput((ToBall + Foe.GetVelocity() * 0.35f).GetSafeNormal2D(), 1.f); }
		FVector Reach;
		bool bSure = false;
		if (In > 0.3f && Me.AimTackle(Reach, &bSure) && bSure && Ball.Dribbler == &Foe) { Me.Tackle(false); }
	}
	else if (In > 0.4f && In - DeltaTime <= 0.4f)
	{
		Foe.Shoot(0.8f, Corner - Foe.GetActorLocation());
	}
	const FVector Middle = bTackles ? Foe.GetActorLocation() + FVector(-110.f, 0.f, 0.f) : 0.5f * (Me.GetActorLocation() + Foe.GetActorLocation());
	ParkedCamera = FTransform(FRotator(bTackles ? -8.f : -14.f, 90.f, 0.f), Middle + FVector(0.f, bTackles ? -520.f : -800.f, bTackles ? 40.f : 200.f));
}

void ASoccerPlayerController::TickDebugStage(float DeltaTime)
{
	const ASoccerGameState* GS = GetWorld()->GetGameState<ASoccerGameState>();
	if (!StageKind || !GS || GS->MatchPhase != EMatchPhase::Playing)
	{
		return;
	}
	TActorIterator<ASoccerBall> Ball(GetWorld());
	const ETeam Team = StageKind < 0 ? ETeam::Cat : ETeam::Duck;
	const bool bKeeper = FMath::Abs(StageKind) == 1;
	if (!StageActor.IsValid())
	{
		// Everybody else stands still, out of the picture.
		int32 Row = 0;
		for (TActorIterator<ASoccerCharacter> It(GetWorld()); It; ++It)
		{
			if (It->bIsReferee) { continue; }
			if (!StageActor.IsValid() && It->Team == Team && (It->FormationRole == EFormationRole::Keeper) == bKeeper && !It->IsPlayerControlled())
			{
				StageActor = *It;
				if (!bKeeper && It->GetController()) { It->GetController()->SetActorTickEnabled(false); }
				continue;
			}
			if (It->GetController() && !It->IsPlayerControlled()) { It->GetController()->SetActorTickEnabled(false); }
			It->SetActorLocation(FVector(-1200.f + 300.f * Row++, 1700.f, It->GetActorLocation().Z), false, nullptr, ETeleportType::TeleportPhysics);
		}
	}
	ASoccerCharacter* Me = StageActor.Get();
	if (!Me || !Ball) { return; }
	StageTime += DeltaTime;
	const bool bDrill = FMath::Abs(StageKind) == 3, bReceive = FMath::Abs(StageKind) == 4;
	const bool bMoments = FMath::Abs(StageKind) == 5 || FMath::Abs(StageKind) == 6;
	if (StageTime > (bKeeper ? 900.f : (bDrill ? 11.7f : FMath::Abs(StageKind) == 7 ? 27.f : (bReceive ? 10.4f : (bMoments ? 24.f : 32.f))))) // twelve shots, every move four times, one run through the drill, or three passes and a shot at him
	{
		StageKind = StageKind < -2 ? -StageKind : 0;
		StageStep = -1;
		StageTime = 0.f;
		StageActor = nullptr;
		StageFoe = nullptr;
		bCameraParked = false;
		SetDebugAIEnabled(true);
		return;
	}
	bCameraParked = true;
	if (bMoments)
	{
		TickMomentStage(*Me, **Ball, DeltaTime);
		return;
	}
	if (bKeeper)
	{
		const float End = Me->HomeLocation.X > 0.f ? 1.f : -1.f, GoalX = End * SoccerPitch::HalfLength;
		const FVector Lens(GoalX - End * 1150.f, -620.f, 230.f), Aim(GoalX - End * 170.f, 20.f, 90.f);
		ParkedCamera = FTransform((Aim - Lens).Rotation(), Lens);
		static const FVector Shots[] = { { 0.f, 40.f, 1300.f }, { 60.f, 130.f, 1700.f }, { 170.f, 40.f, 1500.f }, { -170.f, 110.f, 1500.f }, { 250.f, 60.f, 1700.f },
			{ -250.f, 60.f, 1700.f }, { 290.f, 180.f, 1900.f }, { -290.f, 180.f, 1900.f }, { 30.f, 190.f, 1700.f }, { -40.f, 25.f, 900.f }, { 325.f, 170.f, 3200.f }, { -325.f, 60.f, 3200.f } }; // aside, high, cm/s
		// The save, getting up and his throw first. Then the ball lies on its spot until he is back in his place and looks at it.
		if (StageStep >= 0 && (StageTime < 4.f || (Me->HasBall() && StageTime < 9.f))) { return; }
		if (StageStep + 1 >= UE_ARRAY_COUNT(Shots)) { StageTime = 1000.f; return; }
		const float Out = StageStep + 1 < 10 ? 1600.f : 1080.f; // the last two from close in, out of his reach: for the net
		const FVector From(GoalX - End * Out, 0.f, SoccerPitch::BallRestZ);
		const FVector Off = (SoccerKeeper::Spot(From, GoalX) - Me->GetActorLocation()) * FVector(1.f, 1.f, 0.f);
		const bool bSet = Off.Size() < 60.f && FVector::DotProduct(Me->GetActorForwardVector(), (From - Me->GetActorLocation()).GetSafeNormal2D()) > 0.98f;
		StageSet = bSet ? StageSet + DeltaTime : 0.f;
		if (StageSet < 0.7f && StageTime < 16.f)
		{
			Ball->Release();
			Ball->SetActorLocation(From, false, nullptr, ETeleportType::TeleportPhysics);
			Ball->Mesh->SetPhysicsLinearVelocity(FVector::ZeroVector);
			return;
		}
		const int32 Step = ++StageStep;
		StageTime = StageSet = 0.f;
		const FVector To(GoalX, Shots[Step].X, Shots[Step].Y);
		ASoccerCharacter* Shooter = nullptr; // somebody of the other team: else it is no save
		for (TActorIterator<ASoccerCharacter> It(GetWorld()); It && !Shooter; ++It) { if (!It->bIsReferee && It->Team != Me->Team) { Shooter = *It; } }
		const float Flight = FVector::Dist2D(From, To) / Shots[Step].Z, Gravity = -GetWorld()->GetGravityZ();
		Ball->Release();
		Ball->SetActorLocation(From, false, nullptr, ETeleportType::TeleportPhysics);
		Ball->Kick((To - From).GetSafeNormal2D() * Shots[Step].Z + FVector(0.f, 0.f, (To.Z - From.Z) / Flight + 0.5f * Gravity * Flight), Shooter);
		UE_LOG(LogSoccerInput, Display, TEXT("Stage: shot %d, %.0f aside, %.0f high"), Step, Shots[Step].X, Shots[Step].Y);
		return;
	}
	if (FMath::Abs(StageKind) == 7)
	{
		constexpr float Free = 1000.f; // he turns into his run
		struct FPart { const TCHAR* Name; float Seconds, Way, Push; bool bSprint; float Face; };
		static const FPart Parts[] = { { TEXT("stands"), 1.f, 0.f, 0.f, false, 0.f }, { TEXT("round to 70"), 1.2f, 0.f, 0.f, false, 70.f }, { TEXT("round to -80"), 1.5f, 0.f, 0.f, false, -80.f },
			{ TEXT("round to 0"), 1.2f, 0.f, 0.f, false, 0.f }, { TEXT("start to a sprint"), 1.8f, 0.f, 1.f, true, Free }, { TEXT("down to a run"), 1.f, 0.f, 1.f, false, Free },
			{ TEXT("down to a walk"), 1.2f, 0.f, 0.4f, false, Free }, { TEXT("up to a run"), 0.8f, 0.f, 1.f, false, Free }, { TEXT("curve to 90"), 1.f, 90.f, 1.f, false, Free },
			{ TEXT("sprint back to -90"), 1.8f, -90.f, 1.f, true, Free }, { TEXT("curve to 180"), 1.4f, 180.f, 1.f, true, Free }, { TEXT("stop"), 1.2f, 0.f, 0.f, false, Free },
			{ TEXT("start the other way"), 1.2f, 0.f, 1.f, false, Free }, { TEXT("stop"), 1.f, 0.f, 0.f, false, Free }, { TEXT("walk"), 1.f, 0.f, 0.4f, false, Free }, { TEXT("stop out of the walk"), 0.9f, 0.f, 0.f, false, Free },
			{ TEXT("side-steps right"), 1.4f, 90.f, 0.45f, false, 0.f }, { TEXT("stands"), 0.8f, 0.f, 0.f, false, 0.f }, { TEXT("side-steps left"), 1.4f, -90.f, 0.45f, false, 0.f }, { TEXT("stands"), 0.8f, 0.f, 0.f, false, 0.f },
			{ TEXT("backwards"), 1.5f, 180.f, 0.45f, false, 0.f }, { TEXT("stands"), 1.f, 0.f, 0.f, false, 0.f } };
		int32 Part = 0;
		float In = StageTime;
		while (Part < UE_ARRAY_COUNT(Parts) - 1 && In >= Parts[Part].Seconds) { In -= Parts[Part++].Seconds; }
		const FPart& Is = Parts[Part];
		UCharacterMovementComponent* Legs = Me->GetCharacterMovement();
		if (StageStep < 0)
		{
			Me->SetActorLocationAndRotation(FVector(-900.f, 0.f, Me->GetActorLocation().Z), FRotator::ZeroRotator, false, nullptr, ETeleportType::TeleportPhysics);
			Legs->RotationRate = GetDefault<ASoccerCharacter>(Me->GetClass())->GetCharacterMovement()->RotationRate; // as under a human
			Ball->Release();
			Ball->SetActorLocation(FVector(0.f, 1500.f, SoccerPitch::BallRestZ), false, nullptr, ETeleportType::TeleportPhysics);
		}
		if (Part != StageStep)
		{
			UE_LOG(LogSoccerInput, Display, TEXT("Stage: %s, %s at %.2f"), Me->Team == ETeam::Cat ? TEXT("cat") : TEXT("duck"), Is.Name, StageTime);
			StageStep = Part;
		}
		Me->SetSprinting(Is.bSprint);
		Legs->bOrientRotationToMovement = Is.Face == Free;
		if (Is.Push > 0.f) { Me->AddMovementInput(FRotator(0.f, Is.Way, 0.f).Vector(), Is.Push); }
		if (Is.Face != Free) { Me->SetActorRotation(FMath::RInterpConstantTo(Me->GetActorRotation(), FRotator(0.f, Is.Face, 0.f), DeltaTime, 300.f)); }
		ParkedCamera = FTransform(FRotator(-8.f, 90.f, 0.f), Me->GetActorLocation() + FVector(0.f, -430.f, 50.f));
		return;
	}
	if (bDrill)
	{
		const FVector Eye = Me->GetActorLocation() + FVector(0.f, -520.f, 190.f);
		ParkedCamera = FTransform(FRotator(-20.f, 90.f, 0.f), Eye);
		if (StageStep < 0)
		{
			Me->SetActorLocationAndRotation(FVector(-900.f, -300.f, Me->GetActorLocation().Z), FRotator::ZeroRotator, false, nullptr, ETeleportType::TeleportPhysics);
			Me->GetCharacterMovement()->bOrientRotationToMovement = true; // as under a human
			Me->GetCharacterMovement()->RotationRate = GetDefault<ASoccerCharacter>(Me->GetClass())->GetCharacterMovement()->RotationRate;
			Ball->Release();
			Ball->SetActorLocation(Me->GetActorLocation() * FVector(1.f, 1.f, 0.f) + FVector(80.f, 0.f, SoccerPitch::BallRestZ), false, nullptr, ETeleportType::TeleportPhysics);
			Ball->AttachToDribbler(Me);
		}
		struct FLeg { float Seconds, Yaw; int32 Pace; }; // pace 0 stands, 1 runs, 2 sprints
		static const FLeg Legs[] = { { 1.f, 0.f, 0 }, { 1.7f, 0.f, 2 }, { 1.1f, 90.f, 2 }, { 1.3f, -90.f, 2 }, { 1.3f, 180.f, 2 }, { 1.5f, 0.f, 0 }, { 1.6f, 0.f, 1 }, { 1.f, 180.f, 1 }, { 1.2f, 0.f, 0 } };
		int32 Leg = 0;
		float In = StageTime;
		while (Leg < UE_ARRAY_COUNT(Legs) - 1 && In >= Legs[Leg].Seconds) { In -= Legs[Leg++].Seconds; }
		StageStep = Leg;
		Me->SetSprinting(Legs[Leg].Pace == 2);
		if (Legs[Leg].Pace) { Me->AddMovementInput(FRotator(0.f, Legs[Leg].Yaw, 0.f).Vector(), 1.f); }
		const FVector BallAt = Ball->GetActorLocation();
		const USkeletalMeshComponent* Body = Me->GetBodyMesh();
		const float Foot = FMath::Min(FVector::Dist(BallAt, Body->GetBoneLocation(TEXT("ball_l"))), FVector::Dist(BallAt, Body->GetBoneLocation(TEXT("ball_r"))));
		UE_LOG(LogSoccerInput, Display, TEXT("Drill: %d %.3f leg %d in %.3f speed %.0f way %.0f body %.0f at %.0f %.0f ball %.0f foot %.0f has %d"), StageKind, StageTime, Leg, In,
			Me->GetVelocity().Size2D(), Me->GetVelocity().Rotation().Yaw, Me->GetActorRotation().Yaw, Me->GetActorLocation().X, Me->GetActorLocation().Y,
			FVector::Dist2D(BallAt, Me->GetActorLocation()), Foot, Me->HasBall());
		// Which way hips and chest point off the way he faces (deg), the toes in the world, and how fast the ball goes against how fast it turns.
		auto Off = [&](const TCHAR* Left, const TCHAR* Right)
		{
			const FVector Across = Body->GetBoneLocation(Right) - Body->GetBoneLocation(Left);
			return FMath::FindDeltaAngleDegrees(Me->GetActorRotation().Yaw, FVector(Across.Y, -Across.X, 0.f).Rotation().Yaw);
		};
		const FVector ToeL = Body->GetBoneLocation(TEXT("ball_l")), ToeR = Body->GetBoneLocation(TEXT("ball_r"));
		UE_LOG(LogSoccerInput, Display, TEXT("DrillBody: %d %.3f leg %d hips %.0f chest %.0f toeL %.1f %.1f %.1f toeR %.1f %.1f %.1f ball %.0f rolls %.0f"), StageKind, StageTime, Leg,
			Off(TEXT("thigh_l"), TEXT("thigh_r")), Off(TEXT("upperarm_l"), TEXT("upperarm_r")), ToeL.X, ToeL.Y, ToeL.Z, ToeR.X, ToeR.Y, ToeR.Z,
			Ball->Mesh->GetPhysicsLinearVelocity().Size2D(), Ball->Mesh->GetPhysicsAngularVelocityInRadians().Size() * SoccerPitch::BallRestZ);
		return;
	}
	const FVector Lens = Me->GetActorLocation() + FVector(60.f, -430.f, 25.f);
	ParkedCamera = FTransform(FRotator(-7.f, 90.f, 0.f), Lens);
	constexpr float Gap = 2.6f;
	const int32 Step = FMath::FloorToInt(StageTime / Gap);
	if (Step != StageStep)
	{
		StageStep = Step;
		Me->SetActorLocationAndRotation(FVector(-600.f, 0.f, Me->GetActorLocation().Z), FRotator::ZeroRotator, false, nullptr, ETeleportType::TeleportPhysics);
		Ball->Release();
		Ball->SetActorLocation(Me->GetActorLocation() * FVector(1.f, 1.f, 0.f) + FVector(80.f, 0.f, SoccerPitch::BallRestZ), false, nullptr, ETeleportType::TeleportPhysics);
		Ball->AttachToDribbler(Me);
	}
	const float In = FMath::Fmod(StageTime, Gap);
	if (bReceive)
	{
		Me->GetCharacterMovement()->bOrientRotationToMovement = true; // as under a human
		if (In - DeltaTime <= 0.5f && In > 0.5f)
		{
			Ball->Release();
			Ball->SetActorLocation(Me->GetActorLocation() * FVector(1.f, 1.f, 0.f) + FVector(900.f, 0.f, SoccerPitch::BallRestZ), false, nullptr, ETeleportType::TeleportPhysics);
			static const FVector Balls[] = { { -1100.f, 0.f, 0.f }, { -900.f, 0.f, 0.f }, { -1750.f, 0.f, 0.f }, { -2400.f, 0.f, 350.f } };
			Ball->Kick(Balls[FMath::Min(Step, 3)], nullptr);
			Ball->PassTarget = Me;
		}
		if (In < 0.5f) { Ball->Release(); Ball->SetActorLocation(FVector(0.f, 1500.f, SoccerPitch::BallRestZ), false, nullptr, ETeleportType::TeleportPhysics); }
		if (Step == 1 && In > 0.5f) { Me->AddMovementInput(FVector::ForwardVector, 1.f); }
		const FVector BallAt = Ball->GetActorLocation(), ToeL = Me->GetBodyMesh()->GetBoneLocation(TEXT("ball_l"));
		UE_LOG(LogSoccerInput, Display, TEXT("Receive: %d pass %d %.3f ball %.0f cm off at %.0f cm/s, left toe %.0f cm from it, has %d"), StageKind, Step, In,
			FVector::Dist2D(BallAt, Me->GetActorLocation()), Ball->Mesh->GetPhysicsLinearVelocity().Size2D(), FVector::Dist(BallAt, ToeL), Me->HasBall());
		return;
	}
	static const ESoccerSkill Moves[] = { ESoccerSkill::StepOver, ESoccerSkill::DragBack, ESoccerSkill::BallRoll };
	const ESoccerSkill Skill = Moves[Step / 2 % 3];
	const float Side = Step % 2 ? -1.f : 1.f;
	if (In > 1.1f && In - DeltaTime <= 1.1f) { Me->TrySkill(Skill, Side); }
	Me->AddMovementInput(In < 1.1f ? FVector::ForwardVector : SoccerSkill::Exit(Skill, Side), 1.f);
}

void ASoccerPlayerController::TickDebugLook(float DeltaTime)
{
	const ASoccerCharacter* Me = GetSoccerPawn();
	if (DebugLookTime < 0.f || !Me || !IsPlayAllowed())
	{
		return;
	}
	auto Press = [this, DeltaTime](const FKey& Key, float Amount, int32 Samples)
	{
		InputKey(FInputKeyEventArgs(nullptr, FInputDeviceId::CreateFromInternalId(0), Key, Amount, DeltaTime, Samples, 0));
	};
	if (DebugLookTime == 0.f)
	{
		InputKey(FInputKeyEventArgs(nullptr, FInputDeviceId::CreateFromInternalId(0), EKeys::W, IE_Pressed, 1.f, false, 0));
	}
	if (DebugLookTime < 1.f)
	{
		DebugLookYaw = LookView.Yaw;
	}
	else
	{
		Press(EKeys::MouseX, 600.f * DeltaTime, 1);
	}
	if ((DebugLookTime += DeltaTime) > 3.f)
	{
		InputKey(FInputKeyEventArgs(nullptr, FInputDeviceId::CreateFromInternalId(0), EKeys::W, IE_Released, 0.f, false, 0));
		const float Turned = FMath::FindDeltaAngleDegrees(DebugLookYaw, LookView.Yaw);
		const float Off = FMath::FindDeltaAngleDegrees(LookView.Yaw, Me->GetVelocity().Rotation().Yaw);
		UE_LOG(LogSoccerInput, Display, TEXT("SoccerDebugLook RESULT %s: view turned %.0f degrees, the run is %.0f degrees off the view at %.0f cm/s"),
			Turned > 45.f && FMath::Abs(Off) < 25.f ? TEXT("OK") : TEXT("FAIL"), Turned, Off, Me->GetVelocity().Size2D());
		DebugLookTime = -1.f;
		SetDebugAIEnabled(true);
	}
}

void ASoccerPlayerController::SoccerAnimProbe(const FString& Option)
{
	bProbe = true;
	bProbeShots = Option.Equals(TEXT("shots"), ESearchCase::IgnoreCase);
	ProbePhase = 0;
	ProbePawn = nullptr;
	ResetProbePhase();
	SetDebugAIEnabled(false);
	UE_LOG(LogSoccerInput, Display, TEXT("SoccerAnimProbe on: for a Cat, then a Duck: 3 s run toward +X, 3 s sprint toward -X, a turn and a stop, then a slide, a dive and a flying kick, then slow steps forward, sideways and back"));
}

void ASoccerPlayerController::ResetProbePhase()
{
	ProbeTime = 0.f;
	ProbeGround = 0.f;
	ProbeSamples = 0;
	ProbeShot = 0;
	ProbeTravelMin = FLT_MAX;
	ProbeTravelMax = -FLT_MAX;
	ProbeFootPrev.Reset();
	ProbeBackSpeeds.Reset();
}

void ASoccerPlayerController::TickAnimProbe(float DeltaTime)
{
	if (!IsPlayAllowed() || DeltaTime <= 0.f)
	{
		return; // kickoff freeze
	}
	constexpr int32 PerSide = 12;
	const int32 Gait = ProbePhase % PerSide; // 0 run, 1 sprint, 2 turn and stop, 3 slide, 4 dive, 5 flying kick, 6 on: slow steps, always facing +X
	const bool bMove = Gait >= 3 && Gait <= 5, bStep = Gait >= 6;
	if (Gait == 0 && ProbeTime == 0.f)
	{
		// An outfield player of each team in turn; its AI is parked, so only this moves it.
		ProbePawn = nullptr;
		for (TActorIterator<ASoccerCharacter> It(GetWorld()); It && ProbePhase < 2 * PerSide; ++It)
		{
			if (!It->bIsReferee && It->FormationRole != EFormationRole::Keeper && It->Team == (ProbePhase < PerSide ? ETeam::Cat : ETeam::Duck))
			{
				ProbePawn = *It;
				break;
			}
		}
	}
	ASoccerCharacter* Me = ProbePawn.Get();
	USkeletalMeshComponent* Mesh = Me ? Me->GetBodyMesh() : nullptr;
	if (!Me || !Mesh)
	{
		bProbe = false;
		bCameraParked = false;
		SetDebugAIEnabled(true);
		UE_LOG(LogSoccerInput, Display, TEXT("SoccerAnimProbe done"));
		return;
	}
	const TCHAR* Side = Me->Team == ETeam::Cat ? TEXT("Cat") : TEXT("Duck");
	const TCHAR* Names[PerSide] = { TEXT("run"), TEXT("sprint"), TEXT("turn"), TEXT("slide"), TEXT("dive"), TEXT("kick"),
		TEXT("walk110"), TEXT("walk190"), TEXT("left190"), TEXT("right110"), TEXT("back110"), TEXT("back190") };
	const TCHAR* GaitName = Names[Gait];
	const float LastTime = ProbeTime;
	ProbeTime += DeltaTime;
	Me->SetSprinting(Gait == 1);
	constexpr float RunUp = 0.8f;
	if (bStep && LastTime == 0.f)
	{
		Me->GetCharacterMovement()->bOrientRotationToMovement = false;
		Me->SetActorRotation(FRotator::ZeroRotator);
	}
	if (bStep)
	{
		const FVector Ways[] = { FVector::ForwardVector, FVector::ForwardVector, FVector::LeftVector, FVector::RightVector, FVector::BackwardVector, FVector::BackwardVector };
		const float Speeds[] = { 110.f, 190.f, 190.f, 110.f, 110.f, 190.f }; // left goes first and furthest: the slide and kick end near the right wall
		Me->AddMovementInput(Ways[Gait - 6], Speeds[Gait - 6] / Me->RunSpeed);
	}
	else if (Gait < 2 || ProbeTime < RunUp)
	{
		Me->AddMovementInput(Gait == 0 || Gait == 4 ? FVector::ForwardVector : Gait == 1 ? FVector::BackwardVector : FVector::RightVector, 1.f); // the pitch is only 62 m long, so sprint back
	}
	// Side view, level with the body. Always on: a body off screen stops updating its bones, and a frozen pose would pass the checks.
	bCameraParked = true;
	ParkedCamera = FTransform(FRotator(-4.f, 90.f, 0.f), Me->GetActorLocation() + FVector(0.f, -420.f, 10.f));
	if (bProbeShots && ProbeTime >= 0.1f * ProbeShot)
	{
		FScreenshotRequest::RequestScreenshot(FString::Printf(TEXT("PROBE_%s_%s_%02d"), Side, GaitName, ProbeShot), false, false);
		++ProbeShot;
	}
	if (bMove && ProbeTime >= RunUp)
	{
		// The clip's root motion must carry the capsule: the hips stay over it, right through the clip's end.
		if (LastTime < RunUp)
		{
			ProbeBackSpeeds.Reset();
			Me->PlaySoccerMontage(Gait == 3 ? Me->SlideTackleMontage : Gait == 4 ? Me->DiveLeftMontage : Me->FlyingKickMontage, Gait == 4 ? 1.8f : 1.5f);
		}
		const FVector Pelvis = Mesh->GetBoneLocation(TEXT("pelvis"));
		ProbeBackSpeeds.Add(FVector::Dist2D(Pelvis, Me->GetActorLocation()));
		ProbeTravelMin = FMath::Min(ProbeTravelMin, Pelvis.Z);
		ProbeTravelMax = FMath::Max(ProbeTravelMax, Pelvis.Z);
	}
	if (Gait == 2 || bMove)
	{
		if (ProbeTime >= (Gait == 2 ? 2.2f : 3.2f) && Gait > 2)
		{
			int32 Worst = 0;
			const float Apart = ProbeBackSpeeds.Num() ? FMath::Max(ProbeBackSpeeds, &Worst) : 0.f;
			const float Rise = ProbeTravelMax - ProbeTravelMin;
			UE_LOG(LogSoccerInput, Display, TEXT("SoccerAnimProbe %s %s: %s. Hips at most %.1f cm from the capsule (want 20 or less), at sample %d of %d; hips moved %.0f cm up and down (want > 10, 0 = the clip did not play)"),
				Side, GaitName, Apart <= 20.f && Rise > 10.f ? TEXT("OK") : TEXT("FAIL"), Apart, Worst, ProbeBackSpeeds.Num(), Rise);
		}
		if (ProbeTime >= (Gait == 2 ? 2.2f : 3.2f))
		{
			++ProbePhase;
			ResetProbePhase();
		}
		return;
	}
	if (ProbeTime < 1.2f)
	{
		return; // acceleration
	}

	// Foot velocity relative to the body along the direction of travel: a planted foot moves backward at the ground speed.
	const FTransform ActorT = Me->GetActorTransform();
	const FVector Fwd = Me->GetVelocity().GetSafeNormal2D();
	for (const FName Bone : { FName("ball_l"), FName("ball_r") })
	{
		const FVector Local = ActorT.InverseTransformPositionNoScale(Mesh->GetBoneLocation(Bone));
		if (const FVector* Prev = ProbeFootPrev.Find(Bone))
		{
			ProbeBackSpeeds.Add(-FVector::DotProduct(ActorT.GetRotation().RotateVector((Local - *Prev) / ProbeLastDelta), Fwd)); // the pose we read here is the last frame's
		}
		ProbeFootPrev.Add(Bone, Local);
	}
	ProbeLastDelta = DeltaTime;
	// A frozen pose (blend space with no triangulation) never changes: track how far a foot moves in component space.
	const FVector Foot = Mesh->GetSocketTransform(FName("ball_l"), RTS_Component).GetLocation();
	ProbeTravelMin = FMath::Min(ProbeTravelMin, Foot.X + Foot.Z);
	ProbeTravelMax = FMath::Max(ProbeTravelMax, Foot.X + Foot.Z);
	ProbeGround += Me->GetVelocity().Size2D();
	++ProbeSamples;

	if (ProbeTime >= 3.f)
	{
		ProbeBackSpeeds.Sort();
		const float Ground = ProbeGround / FMath::Max(ProbeSamples, 1);
		// The stance phase is the top of the backward speeds: the 90th percentile, robust to one noisy frame.
		const float Stance = ProbeBackSpeeds.Num() ? ProbeBackSpeeds[FMath::Min(ProbeBackSpeeds.Num() - 1, int32(ProbeBackSpeeds.Num() * 0.9f))] : 0.f;
		const float Ratio = Stance / FMath::Max(Ground, 1.f);
		const float Travel = ProbeTravelMax - ProbeTravelMin;
		const bool bOk = Travel > 1.f && Ratio >= 0.8f && Ratio <= 1.25f;
		UE_LOG(LogSoccerInput, Display, TEXT("SoccerAnimProbe %s %s: %s. Ground %.0f cm/s, planted foot %.0f cm/s, ratio %.2f (want 0.8 to 1.25; below = sliding), foot travel %.1f cm (want > 1, 0 = frozen pose)"),
			Side, GaitName, bOk ? TEXT("OK") : TEXT("FAIL"), Ground, Stance, Ratio, Travel);
		Me->GetCharacterMovement()->bOrientRotationToMovement = true;
		++ProbePhase;
		ResetProbePhase();
	}
}

void ASoccerPlayerController::SoccerDebugControls(const FString& Option)
{
	if (bDebugControls)
	{
		EndDebugControls(); // toggled off by hand: put the AI back
		UE_LOG(LogSoccerInput, Display, TEXT("SoccerDebugControls off"));
		return;
	}
	bDebugControls = true;
	SetDebugAIEnabled(false);
	bDebugShots = Option.Equals(TEXT("shots"), ESearchCase::IgnoreCase);
	DebugTime = 0.f;
	DebugShotClock = 0.f;
	DebugStep = 0;
	DebugShotIndex = 0;
	UE_LOG(LogSoccerInput, Display, TEXT("SoccerDebugControls on (AI switched off for the other characters)"));
}

void ASoccerPlayerController::SetDebugAIEnabled(bool bEnabled) const
{
	// Tick off, not unpossessed: a pawn with no controller doesn't run character movement, and the script drives the Duck by hand.
	// SwitchPlayer hands the same (parked) controller to the old player, so none is spawned mid-script.
	for (TActorIterator<ASoccerAIController> It(GetWorld()); It; ++It)
	{
		It->SetActorTickEnabled(bEnabled);
		if (ASoccerCharacter* Parked = bEnabled ? nullptr : Cast<ASoccerCharacter>(It->GetPawn()))
		{
			Parked->SetSprinting(false);
		}
	}
}

void ASoccerPlayerController::EndDebugControls()
{
	bDebugControls = false;
	SetDebugAIEnabled(true);
}

void ASoccerPlayerController::TickDebugControls(float DeltaTime)
{
	ASoccerCharacter* Me = GetSoccerPawn();
	ASoccerBall* Ball = Me ? Me->GetBall() : nullptr;
	if (!Me || !Ball)
	{
		UE_LOG(LogSoccerInput, Error, TEXT("SoccerDebugControls RESULT FAIL: needs a possessed SoccerCharacter and a SoccerBall"));
		EndDebugControls();
		return;
	}
	SetDebugAIEnabled(false); // again each tick: SoccerDebugAIMatch or a SwitchPlayer fallback can spawn a live AI mid-script
	DebugTime += DeltaTime;
	if (bDebugShots && (DebugShotClock += DeltaTime) >= 0.5f)
	{
		DebugShotClock = 0.f;
		FScreenshotRequest::RequestScreenshot(FString::Printf(TEXT("SEN106_%03d"), DebugShotIndex++), false, false);
	}

	const FVector ToBall = (Ball->GetActorLocation() - Me->GetActorLocation()).GetSafeNormal2D();
	const ASoccerGoal* Goal = Me->GetAttackedGoal();
	const FVector ToGoal = Goal ? (Goal->GetActorLocation() - Me->GetActorLocation()).GetSafeNormal2D() : FVector::ForwardVector;
	auto Next = [this, Me, Ball](const TCHAR* Label, bool bOk)
	{
		UE_LOG(LogSoccerInput, Display, TEXT("SoccerDebugControls step %d %s: %s (t=%.1fs) player %s %s, ball %s"), DebugStep, Label,
			bOk ? TEXT("OK") : TEXT("FAIL"), DebugTime, *Me->GetActorLocation().ToCompactString(),
			*UEnum::GetValueAsString(Me->GetCharacterMovement()->MovementMode.GetValue()), *Ball->GetActorLocation().ToCompactString());
		++DebugStep;
		DebugTime = 0.f;
	};

	switch (DebugStep)
	{
	case 0: // run onto the ball
		Me->AddMovementInput(ToBall);
		if (Me->HasBall() || DebugTime > 8.f) { Next(TEXT("pick up the ball"), Me->HasBall()); }
		break;
	case 1: // dribble toward goal, sprinting for the second half
		Me->SetSprinting(DebugTime > 1.5f);
		Me->AddMovementInput(ToGoal);
		if (DebugTime > 3.f)
		{
			const bool bHad = Me->HasBall();
			Me->SetSprinting(false);
			// The nearest outfield team-mate (AI is off, so he stands still) is set up 9 m ahead and a little to the side, facing us:
			// a clear pass the camera can follow, which he then takes at his feet.
			ASoccerCharacter* Mate = nullptr;
			float BestMate = TNumericLimits<float>::Max();
			for (TActorIterator<ASoccerCharacter> It(GetWorld()); It; ++It)
			{
				const float Dist = FVector::DistSquared2D(It->GetActorLocation(), Me->GetActorLocation());
				if (*It != Me && It->Team == Me->Team && !It->bIsReferee && It->FormationRole != EFormationRole::Keeper && Dist < BestMate)
				{
					BestMate = Dist;
					Mate = *It;
				}
			}
			FVector ToMate = Me->GetActorForwardVector();
			if (Mate)
			{
				const FVector Spot = Me->GetActorLocation() + Me->GetActorForwardVector() * 900.f + Me->GetActorRightVector() * 250.f;
				Mate->SetActorLocation(Spot, false, nullptr, ETeleportType::TeleportPhysics);
				Mate->SetActorRotation((Me->GetActorLocation() - Spot).Rotation());
				ToMate = (Mate->GetActorLocation() - Me->GetActorLocation()).GetSafeNormal2D();
			}
			// Two results in one frame: this logs step 1 and step 2, so the next case is 3.
			Next(TEXT("dribble 3 s"), bHad);
			Next(TEXT("pass to teammate"), Me->Pass(ToMate));
		}
		break;
	case 3: // let the pass travel, then switch to whoever is nearest the ball
		if (DebugTime > 0.8f) { Next(TEXT("switch player"), SwitchPlayer()); }
		break;
	case 4: // the new player collects it
		Me->AddMovementInput(ToBall);
		if (Me->HasBall() || DebugTime > 8.f) { Next(TEXT("collect the pass"), Me->HasBall()); }
		break;
	case 5: // dribble at goal and shoot
		Me->AddMovementInput(ToGoal);
		if (DebugTime > 1.5f) { Next(TEXT("shoot"), Me->Shoot(0.8f, ToGoal)); }
		break;
	case 6: // watch the shot, then hand the ball to the Duck
		if (DebugTime > 2.5f)
		{
			// The nearest outfield opponent: with a full team on the pitch the first one found can be the keeper, 55 m away.
			ASoccerCharacter* Duck = nullptr;
			float BestDist = TNumericLimits<float>::Max();
			for (TActorIterator<ASoccerCharacter> It(GetWorld()); It; ++It)
			{
				const float Dist = FVector::DistSquared2D(It->GetActorLocation(), Me->GetActorLocation());
				if (It->Team != Me->Team && It->FormationRole != EFormationRole::Keeper && Dist < BestDist)
				{
					BestDist = Dist;
					Duck = *It;
				}
			}
			if (!Duck) { Next(TEXT("give the Duck the ball"), false); EndDebugControls(); break; }
			Ball->SetActorLocation(Duck->GetActorLocation() + Duck->GetActorForwardVector() * 60.f + FVector(0.f, 0.f, -65.f),
				false, nullptr, ETeleportType::TeleportPhysics);
			Ball->AttachToDribbler(Duck);
			DebugOpponent = Duck;
			Next(TEXT("give the Duck the ball"), Ball->Dribbler == Duck);
		}
		break;
	case 7: // run at the Duck and tackle
	{
		ASoccerCharacter* Duck = DebugOpponent.Get();
		if (!Duck) { Next(TEXT("tackle"), false); break; }
		// The Duck dribbles across the pitch, so the tackle is tested against a moving dribbler who could re-pick the ball.
		Duck->AddMovementInput(FVector(0.f, -1.f, 0.f), 0.7f);
		Me->AddMovementInput(ToBall, 1.f);
		Me->SetSprinting(true); // catching a dribbler from behind takes a sprint
		if (FVector::Dist2D(Ball->GetActorLocation(), Me->GetActorLocation()) < 180.f || DebugTime > 10.f)
		{
			Next(TEXT("tackle lunge"), Me->Tackle());
		}
		break;
	}
	case 8: // the Duck chases the ball it just lost: the tackle only counts if it can't take it straight back
		if (ASoccerCharacter* Duck = DebugOpponent.Get())
		{
			Duck->AddMovementInput((Ball->GetActorLocation() - Duck->GetActorLocation()).GetSafeNormal2D(), 0.7f);
		}
		Me->AddMovementInput(ToBall);
		if (DebugTime > 1.5f)
		{
			Me->SetSprinting(false);
			const bool bWon = !Ball->Dribbler || Ball->Dribbler->Team == Me->Team;
			Next(TEXT("tackle wins the ball"), bWon);
			const bool bSlid = Me->Tackle(true);
			Next(TEXT("slide tackle opens its window"), bSlid && Me->IsTackling());
			Next(TEXT("slide tackle refused during recovery"), !Me->Tackle(true));
		}
		break;
	case 11: // SEN-112: flying kick a standing opponent once the slide cooldown is over
		if (ASoccerCharacter* Duck = DebugOpponent.Get(); Duck && !Duck->IsDowned() && DebugTime > 2.5f)
		{
			Duck->SetActorLocation(Me->GetActorLocation() + Me->GetActorForwardVector() * 220.f, false, nullptr, ETeleportType::TeleportPhysics);
			Next(TEXT("flying kick starts"), Me->Tackle(true));
		}
		else if (!Duck || DebugTime > 15.f) { Next(TEXT("flying kick starts"), false); EndDebugControls(); }
		break;
	case 12: // the kick lands: the victim is down
		if (DebugTime > 1.2f)
		{
			// The kick takes the nearest opponent in reach, which can be another Duck than the one teleported in front: any downed opponent counts.
			bool bDowned = false;
			for (TActorIterator<ASoccerCharacter> It(GetWorld()); It && !bDowned; ++It)
			{
				bDowned = It->Team != Me->Team && !It->bIsReferee && It->IsDowned();
			}
			Next(TEXT("victim is downed"), bDowned);
		}
		break;
	case 13: // stomp from beside the downed victim
	{
		// The flying kick can down a different Duck than DebugOpponent: stand beside whichever opponent is down.
		ASoccerCharacter* Duck = nullptr;
		for (TActorIterator<ASoccerCharacter> It(GetWorld()); It && !Duck; ++It)
		{
			if (It->Team != Me->Team && !It->bIsReferee && It->IsDowned()) { Duck = *It; }
		}
		if (Duck)
		{
			Me->SetActorLocation(Duck->GetActorLocation() + FVector(90.f, 0.f, 0.f), false, nullptr, ETeleportType::TeleportPhysics);
			Next(TEXT("stomp the downed opponent"), Me->Combat->TryStomp());
		}
		break;
	}
	case 14: // the victim gets back up and everyone runs at normal time again
	{
		bool bAnyDown = false;
		float WorstDilation = 1.f;
		for (TActorIterator<ASoccerCharacter> It(GetWorld()); It; ++It)
		{
			bAnyDown |= It->Team != Me->Team && !It->bIsReferee && It->IsDowned();
			WorstDilation = FMath::Min(WorstDilation, It->CustomTimeDilation);
		}
		if (!bAnyDown || DebugTime > 9.f)
		{
			Next(TEXT("victim gets up, hit-stop released"), !bAnyDown && WorstDilation == 1.f);
			UE_LOG(LogSoccerInput, Display, TEXT("SoccerDebugControls RESULT done (check the step lines above for FAIL)"));
			EndDebugControls();
		}
		break;
	}
	default:
		break;
	}
}

bool ASoccerPlayerController::ComputeCut(EMatchEvent Event, const FVector& Location, FVector& OutPosition, FVector& OutLookAt)
{
	switch (Event)
	{
	case EMatchEvent::Card:
		// Close on the carded player (the referee stands beside them).
		OutPosition = Location + CardCutOffset;
		OutLookAt = Location + FVector(0.f, 0.f, 100.f);
		return true;
	default:
		return false;
	}
}

void ASoccerPlayerController::OnCutEvent(EMatchEvent Event, FVector Location)
{
	if (Event == EMatchEvent::Goal)
	{
		StartGoalShots(Location);
	}
	else if (Event == EMatchEvent::Kickoff)
	{
		EndGoalShots(); // the teams have just been put in place, this same frame
	}
	else if (FVector Position, LookAt; !CardReferee.IsValid() && ComputeCut(Event, Location, Position, LookAt)) // without a referee the card has this one shot
	{
		PlayCinematic(Position, LookAt, CutHoldSeconds);
	}
}

void ASoccerPlayerController::SpawnCutCamera()
{
	if (CutCamera)
	{
		return;
	}
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	CutCamera = GetWorld()->SpawnActor<ACameraActor>(Params);
	CutCamera->GetCameraComponent()->bConstrainAspectRatio = false;
}

void ASoccerPlayerController::PlayCinematic(FVector Position, FVector LookAt, float Hold)
{
	if (!FollowCamera)
	{
		return; // no soccer pawn yet (test map): nothing to return to
	}
	SpawnCutCamera();
	GoalShot = EGoalShot::None;
	if (PromptsWidget) { PromptsWidget->SetRenderOpacity(1.f); } // the goal shots hide it
	CutCamera->GetCameraComponent()->SetFieldOfView(CameraFOV);
	CutCamera->GetCameraComponent()->PostProcessBlendWeight = 0.f; // the goal shots' focus blur
	CutCamera->SetActorLocationAndRotation(Position, (LookAt - Position).Rotation());
	SetViewTargetWithBlend(CutCamera, CutBlendSeconds);
	GetWorldTimerManager().SetTimer(CutTimer, this, &ASoccerPlayerController::EndCinematic, FMath::Max(Hold, 0.1f), false);
}

void ASoccerPlayerController::ComputeCardShot(const FVector& Referee, const FVector& Offender, bool bReverse, float Side, float Push, FVector& OutPosition, FVector& OutLookAt)
{
	const FVector Along = ((Offender - Referee) * FVector(1.f, 1.f, 0.f)).GetSafeNormal(UE_SMALL_NUMBER, FVector::ForwardVector);
	const FVector Across = FVector(-Along.Y, Along.X, 0.f) * Side;
	const float Ground = Referee.Z - 92.f; // capsule centre to grass
	if (bReverse)
	{
		// Past the referee's shoulder to the offender's face.
		OutPosition = Referee + Across * 125.f - Along * (110.f - 30.f * Push);
		OutPosition.Z = Ground + 165.f;
		OutLookAt = FVector(Offender.X, Offender.Y, Ground + 135.f);
		return;
	}
	// Low, behind the offender's shoulder, looking up: the arm and the card go up against the sky.
	OutPosition = Offender + Along * (235.f - 45.f * Push) + Across * 130.f;
	OutPosition.Z = Ground + 105.f;
	OutLookAt = FVector(Referee.X, Referee.Y, Ground + 190.f) + Across * 25.f;
}

void ASoccerPlayerController::StartCardShots(ASoccerReferee* Referee, ASoccerCharacter* Offender)
{
	if (!FollowCamera || bCameraParked || !Referee || !Offender)
	{
		return;
	}
	SpawnCutCamera();
	CardReferee = Referee;
	CardOffender = Offender;
	GetWorldTimerManager().ClearTimer(CutTimer);
	GoalShot = EGoalShot::None;
	bCardReverse = false;
	CardShotStart = -1.f;
	if (PromptsWidget) { PromptsWidget->SetRenderOpacity(0.f); }
	if (CardWidget) { CardWidget->SetRenderTranslation(FVector2D(0.f, 330.f)); } // below the card and the face, not over them
	TickCardShots();
}

void ASoccerPlayerController::TickCardShots()
{
	if (!CardReferee.IsValid())
	{
		return;
	}
	const ASoccerReferee* Referee = CardReferee.Get();
	const ASoccerCharacter* Offender = CardOffender.Get();
	if (!Offender || !Referee->IsCarding() || !CutCamera)
	{
		CardReferee = nullptr;
		for (const TWeakObjectPtr<ASoccerCharacter>& Who : CardHidden) { if (Who.IsValid()) { Who->SetActorHiddenInGame(false); } }
		CardHidden.Reset();
		if (CardWidget) { CardWidget->SetRenderTranslation(FVector2D::ZeroVector); }
		UpdateControlsPrompts();
		EndCinematic();
		return;
	}
	const float Now = GetWorld()->GetTimeSeconds();
	const bool bReverse = Referee->GetCardUpSeconds() > 1.1f;
	const FVector R = Referee->GetActorLocation(), O = Offender->GetActorLocation();
	FVector Position, LookAt;
	if (const bool bCut = CardShotStart < 0.f || bReverse != bCardReverse; bCut)
	{
		if (CardShotStart < 0.f)
		{
			// The lit side of them, unless somebody stands in that shot. Both shots stay on it, so left stays left.
			const FVector Along = (O - R).GetSafeNormal2D(), Sun = SoccerGoalShots::FindSun(GetWorld());
			CardShotSide = FVector::DotProduct(FVector(-Along.Y, Along.X, 0.f), Sun) >= 0.f ? 1.f : -1.f;
			TArray<FVector> Others;
			for (TActorIterator<ASoccerCharacter> It(GetWorld()); It; ++It) { if (*It != Referee && *It != Offender) { Others.Add(It->GetActorLocation()); } }
			ComputeCardShot(R, O, false, CardShotSide, 0.f, Position, LookAt);
			if (SoccerGoalShots::IsBlockedByPlayer(Position, R, Others)) { CardShotSide = -CardShotSide; }
		}
		bCardReverse = bReverse;
		CardShotStart = Now;
		UCameraComponent* Lens = CutCamera->GetCameraComponent();
		Lens->SetFieldOfView(bReverse ? 42.f : 60.f);
		Lens->PostProcessSettings = FPostProcessSettings();
		Lens->PostProcessBlendWeight = 1.f;
		Lens->PostProcessSettings.bOverride_DepthOfFieldFstop = Lens->PostProcessSettings.bOverride_DepthOfFieldFocalDistance = true;
		Lens->PostProcessSettings.DepthOfFieldFstop = bReverse ? 2.f : 4.f;
		SetViewTarget(CutCamera);
		PlayerCameraManager->SetGameCameraCutThisFrame();
	}
	ComputeCardShot(R, O, bReverse, CardShotSide, FMath::SmoothStep(0.f, 3.f, Now - CardShotStart), Position, LookAt);
	CutCamera->SetActorLocationAndRotation(Position, (LookAt - Position).Rotation());
	CutCamera->GetCameraComponent()->PostProcessSettings.DepthOfFieldFocalDistance = FVector::Dist2D(Position, bReverse ? O : R);
	// The others are on their way to the free kick: whoever walks between the lens and the two of them is not in this picture.
	for (TActorIterator<ASoccerCharacter> It(GetWorld()); It; ++It)
	{
		if (*It == CardReferee.Get() || *It == CardOffender.Get()) { continue; }
		const FVector At = It->GetActorLocation() * FVector(1.f, 1.f, 0.f), Lens = Position * FVector(1.f, 1.f, 0.f), Far = (bReverse ? O : R) * FVector(1.f, 1.f, 0.f);
		const bool bHide = FMath::PointDistToSegment(At, Lens, Far) < 95.f;
		if (bHide && !It->IsHidden()) { It->SetActorHiddenInGame(true); CardHidden.Add(*It); }
	}
}

void ASoccerPlayerController::EndCinematic()
{
	if (FollowCamera)
	{
		SetViewTargetWithBlend(FollowCamera, CutBlendSeconds);
	}
}

bool ASoccerPlayerController::TrySkipGoal()
{
	ASoccerGameMode* GM = GetWorld()->GetAuthGameMode<ASoccerGameMode>();
	if (!GM || !GM->IsCelebrating())
	{
		return false;
	}
	UE_LOG(LogSoccerInput, Display, TEXT("Goal moment: %s"), GM->SkipGoalMoment() ? TEXT("skipped") : TEXT("too early to skip"));
	return true; // too early to skip: still not a pass, a tackle or a change of player
}

TArray<FVector> ASoccerPlayerController::GetOthers(const ASoccerCharacter* Subject) const
{
	TArray<FVector> Others;
	for (TActorIterator<ASoccerCharacter> It(GetWorld()); It; ++It)
	{
		if (*It != Subject) { Others.Add(It->GetActorLocation()); }
	}
	return Others;
}

void ASoccerPlayerController::StartGoalShots(const FVector& Location)
{
	if (!FollowCamera || bCameraParked)
	{
		return; // no soccer pawn yet (test map), or a QA camera that must stay where it is
	}
	SpawnCutCamera();
	GetWorldTimerManager().ClearTimer(CutTimer); // a card cut must not end this one
	GoalShot = EGoalShot::Net;
	// Aim where the ball will meet the net, not where it crossed the line.
	FVector Ball = Location;
	if (const TActorIterator<ASoccerBall> It(GetWorld()); It)
	{
		const FVector Velocity = It->Mesh->GetPhysicsLinearVelocity();
		Ball += Velocity * FMath::Min(ASoccerGoal::NetDepth / FMath::Max(FMath::Abs(Velocity.X), 300.f), 0.5f);
	}
	Ball.X = Location.X;
	FVector Position, LookAt;
	SoccerGoalShots::PlaceNetCamera(Ball, SoccerGoalShots::FindSun(GetWorld()), GetOthers(nullptr), Position, LookAt);
	UCameraComponent* Lens = CutCamera->GetCameraComponent();
	Lens->SetFieldOfView(NetFOV);
	const bool bShade = SoccerGoalShots::FindSun(GetWorld()).X * Location.X > 0.f;
	Lens->PostProcessBlendWeight = 1.f;
	Lens->PostProcessSettings = FPostProcessSettings();
	Lens->PostProcessSettings.bOverride_AutoExposureBias = bShade;
	Lens->PostProcessSettings.AutoExposureBias = NetShadeExposure;
	if (PromptsWidget) { PromptsWidget->SetRenderOpacity(0.f); } // the controls list would cover the picture
	CutCamera->SetActorLocationAndRotation(Position, (LookAt - Position).Rotation());
	SetViewTarget(CutCamera); // a hard cut: a blend would spend the moment the ball hits the net
	PlayerCameraManager->SetGameCameraCutThisFrame();
}

void ASoccerPlayerController::EndGoalShots()
{
	if (GoalShot == EGoalShot::None)
	{
		return;
	}
	GoalShot = EGoalShot::None;
	UpdateControlsPrompts();
	UpdateCamera(0.f, true);
	SetViewTarget(FollowCamera);
	PlayerCameraManager->SetGameCameraCutThisFrame();
}

void ASoccerPlayerController::TickGoalShots(float DeltaTime)
{
	const ASoccerGameMode* GM = GetWorld()->GetAuthGameMode<ASoccerGameMode>();
	const ASoccerCharacter* Scorer = GM ? GM->LastScorer.Get() : nullptr;
	if (GoalShot == EGoalShot::None || !CutCamera || !GM || !GM->Confrontation->IsCelebrating() || !Scorer)
	{
		return; // no scorer found: stay on the goal
	}
	const USoccerConfrontationComponent& Party = *GM->Confrontation;
	EGoalShot Want = FMath::Max(SoccerGoalShots::ShotAt(Party.GetCelebrationTime(), NetShotSeconds, ScorerShotSeconds), GoalShot);
	if (Want == EGoalShot::Net)
	{
		const FVector Lens = CutCamera->GetActorLocation();
		if (!SoccerGoalShots::IsBlockedByPlayer(Lens, Lens, GetOthers(nullptr)))
		{
			return;
		}
		Want = EGoalShot::Scorer; // somebody ran into the net camera: on to the next shot early
	}
	bool bCut = Want != GoalShot;
	GoalShot = Want;
	const bool bGroup = Want == EGoalShot::Group;

	// Follow the body, not the capsule: a celebration clip can carry it away from there. Bones are only fresh while he is on screen.
	const FVector Capsule = Scorer->GetActorLocation();
	const USkeletalMeshComponent* Body = Scorer->GetBodyMesh();
	const bool bFresh = !bCut && Body->WasRecentlyRendered(0.1f);
	const FVector Offset = bFresh ? ((Body->GetBoneLocation(TEXT("pelvis")) - Capsule) * FVector(1.f, 1.f, 0.f)).GetClampedToMaxSize(600.f) : FVector::ZeroVector;
	GoalBodyOffset = bCut ? (bGroup ? GoalBodyOffset : FVector::ZeroVector) : FMath::VInterpTo(GoalBodyOffset, Offset, DeltaTime, 5.f);
	const FVector Subject = Capsule + GoalBodyOffset;
	GoalHead = bFresh ? FMath::FInterpTo(GoalHead, FMath::Clamp(Body->GetBoneLocation(TEXT("head")).Z, 80.f, 190.f), DeltaTime, 5.f) : 118.f;

	FVector Aim = Subject;
	if (bGroup)
	{
		TArray<const ASoccerCharacter*> Mates;
		Party.GetArrivedMates(Mates);
		for (const ASoccerCharacter* Mate : Mates) { Aim += (Mate->GetActorLocation() - Subject) / (Mates.Num() + 1); }
	}
	const float Distance = bGroup ? GroupDistance : (Party.HasRunOff() ? ScorerCelebrateDistance : ScorerRunDistance);
	const float Height = bGroup ? 150.f : 105.f, AimHeight = bGroup ? 108.f : GoalHead + 8.f; // the head bone is at the chin of these big heads: this keeps waist and crown in
	GoalDistance = bCut ? Distance : FMath::FInterpTo(GoalDistance, Distance, DeltaTime, 2.f);
	const FVector Facing = Party.GetCelebrationFacing();
	const TArray<FVector> Others = GetOthers(Scorer);
	GoalTurn += GoalOrbit * GoalOrbitSpeed * DeltaTime;
	auto Place = [&]() { return SoccerGoalShots::PlaceSubjectCamera(Subject, Facing, GoalDistance, Height, GoalTurn); };
	if (!bCut)
	{
		const FVector Camera = Place();
		const bool bClear = SoccerGoalShots::IsInsideGround(Camera) && SoccerGoalShots::SeesPlayer(Camera, Subject, Others);
		const bool bRoomy = !SoccerGoalShots::IsLensCrowded(Camera, Subject, Others);
		const float RealTime = DeltaTime / UGameplayStatics::GetGlobalTimeDilation(this); // the viewer's seconds, also in slow motion
		GoalBlockedFor = bClear && bRoomy ? 0.f : GoalBlockedFor + RealTime * (bClear ? 0.4f : 1.f);
		GoalCutAge += RealTime;
		// Someone walked into the shot: cut to an angle that is clear. Not twice within a second, unless he stands at the lens and fills the picture.
		bCut = GoalBlockedFor > 0.15f && (GoalCutAge > 1.f || SoccerGoalShots::IsBlockedByPlayer(Camera, Camera, Others));
	}
	if (bCut)
	{
		GoalBlockedFor = GoalCutAge = 0.f;
		PlayerCameraManager->SetGameCameraCutThisFrame(); // the engine only sees the big ones by itself, and would smear the old picture into this one
		const FVector Sun = SoccerGoalShots::FindSun(GetWorld());
		const bool bFound = SoccerGoalShots::PickTurn(Subject, Facing, GoalDistance, Height, Others, Sun, bGroup ? 0.f : ScorerTurn, GoalTurn);
		GoalOrbit = FVector::CrossProduct(Place() - Subject, Sun).Z >= 0.f ? 1.f : -1.f;
		GoalAim = Aim;
		UE_LOG(LogSoccerInput, Display, TEXT("Goal shot: %s on %s, %.0f cm away at %.0f degrees%s"), bGroup ? TEXT("group") : TEXT("scorer"), *Scorer->GetName(),
			GoalDistance, GoalTurn, bFound ? TEXT("") : TEXT(", NO CLEAR ANGLE"));
		UCameraComponent* Lens = CutCamera->GetCameraComponent();
		Lens->SetFieldOfView(bGroup ? GroupFOV : ScorerFOV);
		Lens->PostProcessBlendWeight = ScorerFStop > 0.f ? 1.f : 0.f;
		Lens->PostProcessSettings.bOverride_AutoExposureBias = false;
		Lens->PostProcessSettings.bOverride_DepthOfFieldFstop = true;
		Lens->PostProcessSettings.DepthOfFieldFstop = FMath::Max(ScorerFStop, 0.1f) * (bGroup ? 1.6f : 1.f);
		Lens->PostProcessSettings.bOverride_DepthOfFieldFocalDistance = true;
	}
	GoalAim = FMath::VInterpTo(GoalAim, Aim, DeltaTime, bGroup ? 3.f : 14.f);
	const FVector Camera = Place(), LookAt(GoalAim.X, GoalAim.Y, AimHeight);
	CutCamera->SetActorLocationAndRotation(Camera, (LookAt - Camera).Rotation());
	CutCamera->GetCameraComponent()->PostProcessSettings.DepthOfFieldFocalDistance = FVector::Dist(Camera, Subject);
}

void ASoccerPlayerController::SoccerShot(const FString& Name, float Delay)
{
	FTimerHandle Handle;
	GetWorldTimerManager().SetTimer(Handle, FTimerDelegate::CreateWeakLambda(this, [Name]() { FScreenshotRequest::RequestScreenshot(Name, true, false); }), FMath::Max(Delay, 0.05f), false);
}

void ASoccerPlayerController::SoccerDebugCuts(const FString& Count, const FString& Option, const FString& First)
{
	DebugCutsLeft = FMath::Max(FCString::Atoi(*Count), 1);
	DebugCut = FMath::Max(FCString::Atoi(*First), 0);
	DebugCutStage = DebugCutTries = 0;
	DebugCutTime = -1.f;
	DebugCutChecks = DebugCutBad = 0;
	bDebugCutShots = !Option.Equals(TEXT("noshots"), ESearchCase::IgnoreCase);
	bDebugCutFilm = Option.Equals(TEXT("film"), ESearchCase::IgnoreCase);
	bAutoSwitch = false;
	if (ASoccerGameMode* GM = GetWorld()->GetAuthGameMode<ASoccerGameMode>()) { GM->KickoffDelaySeconds = 0.6f; } // no need to watch 20 countdowns
	UE_LOG(LogSoccerInput, Display, TEXT("SoccerDebugCuts: %d goals"), DebugCutsLeft);
}

void ASoccerPlayerController::ShootDebugGoal()
{
	ASoccerGameState* GS = GetWorld()->GetGameState<ASoccerGameState>();
	const TActorIterator<ASoccerBall> Ball(GetWorld());
	FRandomStream Random(1000 + DebugCut + 100 * DebugCutTries); // the same goals every run
	const ETeam Team = DebugCut % 2 ? ETeam::Duck : ETeam::Cat;
	const float End = GS->GetAttackSign(Team);
	TArray<ASoccerCharacter*> Field; // the scoring team's outfielders
	for (TActorIterator<ASoccerCharacter> It(GetWorld()); It; ++It)
	{
		if (It->bIsReferee || It->FormationRole == EFormationRole::Keeper) { continue; }
		if (It->Team == Team) { Field.Add(*It); }
		// Everyone somewhere between halfway and the box, as in a real attack.
		It->SetActorLocation(FVector(End * Random.FRandRange(300.f, 2500.f), Random.FRandRange(-1600.f, 1600.f), It->HomeLocation.Z), false, nullptr, ETeleportType::TeleportPhysics);
	}
	if (!Ball || Field.IsEmpty())
	{
		return;
	}
	Field.Sort([](const ASoccerCharacter& A, const ASoccerCharacter& B) { return A.GetName() < B.GetName(); });
	ASoccerCharacter* Scorer = Field[(DebugCut / 2) % Field.Num()];
	const FVector Goal(End * SoccerPitch::HalfLength, 0.f, 0.f);
	FVector From(End * Random.FRandRange(900.f, 2200.f), Random.FRandRange(-1100.f, 1100.f), Scorer->HomeLocation.Z);
	From -= (Goal - From).GetSafeNormal2D() * 650.f; // the run with the ball before the shot
	Scorer->SetActorLocationAndRotation(From, FRotator(0.f, (Goal - From).Rotation().Yaw, 0.f), false, nullptr, ETeleportType::TeleportPhysics);
	const FVector At = From + (Goal - From).GetSafeNormal2D() * 90.f;
	Ball->Release();
	Ball->SetActorLocation(FVector(At.X, At.Y, 30.f), false, nullptr, ETeleportType::TeleportPhysics);
	Ball->AttachToDribbler(Scorer);
	DebugCutRunner = Scorer;
	Scorer->ShotError.Scale = 0.f; // this drill films goals, not misses
	DebugCutAim = (Goal + FVector(0.f, Random.FRandRange(-1.f, 1.f) * 300.f, 0.f) - At).GetSafeNormal2D();
	UE_LOG(LogSoccerInput, Display, TEXT("SoccerDebugCuts goal %02d: %s shoots at the %s goal from (%.0f, %.0f)"), DebugCut, *Scorer->GetName(), End > 0.f ? TEXT("+X") : TEXT("-X"), From.X, From.Y);
}

void ASoccerPlayerController::CheckScorerView(int32 Stage) const
{
	const ASoccerGameMode* GM = GetWorld()->GetAuthGameMode<ASoccerGameMode>();
	const ASoccerCharacter* Scorer = GM ? GM->LastScorer.Get() : nullptr;
	int32 W = 0, H = 0;
	GetViewportSize(W, H);
	if (!Scorer || !W || !H)
	{
		return;
	}
	const USkeletalMeshComponent* Body = Scorer->GetBodyMesh();
	const FVector HeadAt = Body->GetBoneLocation(TEXT("head")), WaistAt = Body->GetBoneLocation(TEXT("pelvis")), Camera = PlayerCameraManager->GetCameraLocation();
	FVector2D Head, Waist;
	const bool bOnScreen = ProjectWorldLocationToScreen(HeadAt, Head) && ProjectWorldLocationToScreen(WaistAt, Waist);
	Head /= FVector2D(W, H);
	Waist /= FVector2D(W, H);
	const bool bFramed = bOnScreen && Head.X > 0.1f && Head.X < 0.9f && Head.Y > (Stage >= 7 ? 0.2f : 0.38f) && Head.Y < 0.75f && Waist.Y < 1.1f && Waist.X > 0.05f && Waist.X < 0.95f;
	FVector2D Crown, Middle;
	const FVector At = Scorer->GetActorLocation();
	const float Tall = ProjectWorldLocationToScreen(At + FVector(0.f, 0.f, 95.f), Crown) && ProjectWorldLocationToScreen(At, Middle) ? (Middle.Y - Crown.Y) / H : 0.f; // waist to crown, as a share of the picture
	const TArray<FVector> Others = GetOthers(Scorer);
	const bool bClear = !SoccerGoalShots::CrossesGoal(Camera, HeadAt) && !SoccerGoalShots::IsBlockedByPlayer(Camera, HeadAt, Others, 30.f) && !SoccerGoalShots::IsBlockedByPlayer(Camera, WaistAt, Others, 30.f);
	const float Light = FVector::DotProduct((Camera - HeadAt).GetSafeNormal2D(), SoccerGoalShots::FindSun(GetWorld())); // > 0: we look at the lit side
	const bool bUnderPanel = Waist.X * 1920.f < ASoccerHUD::SafeMargin + ASoccerHUD::GoalPanelWidth + 60.f && Waist.Y * 1080.f > 890.f;
	const float Front = FVector::DotProduct((Camera - HeadAt).GetSafeNormal2D(), GM->Confrontation->GetCelebrationFacing()); // 1: from straight ahead of him
	const bool bOk = bFramed && bClear && Front > 0.5f && !bUnderPanel && Light > 0.f && Tall > (Stage >= 7 ? 0.25f : 0.4f);
	++DebugCutChecks;
	DebugCutBad += bOk ? 0 : 1;
	UE_LOG(LogSoccerInput, Display, TEXT("SoccerDebugCuts goal %02d still %d: %s. %s framed=%d clear=%d light=%.2f front=%.2f size=%.2f head=(%.2f, %.2f) underPanel=%d"), DebugCut, Stage,
		bOk ? TEXT("OK") : TEXT("BAD"), *Scorer->GetName(), bFramed, bClear, Light, Front, Tall, Head.X, Head.Y, bUnderPanel);
}

void ASoccerPlayerController::LogDebugKickoff() const
{
	const TActorIterator<ASoccerBall> Ball(GetWorld());
	FString Line = FString::Printf(TEXT("ball %s"), Ball ? *Ball->GetActorLocation().ToCompactString() : TEXT("none"));
	for (TActorIterator<ASoccerCharacter> It(GetWorld()); It; ++It)
	{
		if (It->bIsReferee) { continue; }
		Line += FString::Printf(TEXT(", %s (%.0f %.0f) yaw %.0f ball %d brain %d stamina %.0f"), *It->GetName(), It->GetActorLocation().X, It->GetActorLocation().Y,
			FRotator::NormalizeAxis(It->GetActorRotation().Yaw), It->HasBall(), It->GetController() && It->GetController()->IsActorTickEnabled(), It->Stamina);
	}
	UE_LOG(LogSoccerInput, Display, TEXT("SoccerDebugCuts kickoff after goal %02d: control %s, %s"), DebugCut, *GetNameSafe(GetPawn()), *Line);
}

void ASoccerPlayerController::TickDebugCuts()
{
	const ASoccerGameMode* GM = GetWorld()->GetAuthGameMode<ASoccerGameMode>();
	if (DebugCutsLeft <= 0 || !GM)
	{
		return;
	}
	const float Now = GetWorld()->GetTimeSeconds();
	auto Still = [this](int32 Stage)
	{
		if (bDebugCutShots) { FScreenshotRequest::RequestScreenshot(FString::Printf(TEXT("CUT_%02d_%d"), DebugCut, Stage), true, false); }
	};
	if (GM->IsCelebrating())
	{
		static constexpr float Times[] = { 0.02f, 0.14f, 0.3f, 1.1f, 2.2f, 4.4f, 6.4f, 8.8f, 10.8f }; // s after the goal
		if (DebugCutStage < UE_ARRAY_COUNT(Times) && GM->Confrontation->GetCelebrationTime() >= Times[DebugCutStage])
		{
			if (!bDebugCutFilm) { Still(DebugCutStage); }
			if (DebugCutStage >= 4) { CheckScorerView(DebugCutStage); }
			++DebugCutStage;
		}
		if (const int32 Frame = FMath::FloorToInt(GM->Confrontation->GetCelebrationTime() * 4.f); bDebugCutFilm && GM->Confrontation->IsCelebrating() && Frame != DebugCutFrame)
		{
			DebugCutFrame = Frame;
			FScreenshotRequest::RequestScreenshot(FString::Printf(TEXT("FILM_%02d_%02d"), DebugCut, Frame), true, false);
		}
		DebugCutTime = Now;
		return;
	}
	if (DebugCutStage > 0)
	{
		if (Now - DebugCutTime < 0.3f) { return; }
		Still(9); // back at the kickoff
		LogDebugKickoff();
		DebugCutStage = 0;
		DebugCutTries = 0;
		++DebugCut;
		if (--DebugCutsLeft == 0)
		{
			UE_LOG(LogSoccerInput, Display, TEXT("SoccerDebugCuts RESULT: done up to goal %02d, %d checks of the scorer, %d bad"), DebugCut - 1, DebugCutChecks, DebugCutBad);
			SetDebugAIEnabled(true);
			for (TActorIterator<ASoccerCharacter> It(GetWorld()); It; ++It) { It->ShotError.Scale = It->GetClass()->GetDefaultObject<ASoccerCharacter>()->ShotError.Scale; }
			bAutoSwitch = GetClass()->GetDefaultObject<ASoccerPlayerController>()->bAutoSwitch;
			GetWorld()->GetAuthGameMode<ASoccerGameMode>()->KickoffDelaySeconds = GM->GetClass()->GetDefaultObject<ASoccerGameMode>()->KickoffDelaySeconds;
			return;
		}
	}
	if (!IsPlayAllowed())
	{
		DebugCutTime = -1.f; // shoot as soon as play is on
		return;
	}
	SetDebugAIEnabled(false); // nobody saves or clears it
	if (ASoccerCharacter* Runner = DebugCutRunner.Get())
	{
		Runner->AddMovementInput(DebugCutAim, 1.f);
		if (Now - DebugCutTime > 1.6f)
		{
			Runner->Shoot(0.45f + 0.1f * (DebugCut % 5), DebugCutAim);
			DebugCutRunner = nullptr;
		}
	}
	if (DebugCutTime < 0.f || Now - DebugCutTime > 6.f)
	{
		if (DebugCutTime >= 0.f)
		{
			++DebugCutTries;
			UE_LOG(LogSoccerInput, Display, TEXT("SoccerDebugCuts goal %02d: the shot missed, again from another place"), DebugCut);
		}
		DebugCutTime = Now;
		ShootDebugGoal();
	}
}
