#include "SoccerPlayerController.h"
#include "Blueprint/UserWidget.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Components/TextBlock.h"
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
#include "TimerManager.h"
#include "SoccerBall.h"
#include "Components/StaticMeshComponent.h"
#include "SoccerCharacter.h"
#include "Combat/SoccerCombatComponent.h"
#include "Confrontation/SoccerConfrontationComponent.h"
#include "SoccerGameState.h"
#include "SoccerGoal.h"
#include "SoccerGameMode.h"
#include "Kismet/GameplayStatics.h"

DEFINE_LOG_CATEGORY_STATIC(LogSoccerInput, Log, All);

// A console variable so the choice survives a rematch, which reloads the level.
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
			}
		}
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
}

void ASoccerPlayerController::OnRematch()
{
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
	for (float& Until : BufferedUntil) { Until = -1.f; } // nor does a buffered pass or tackle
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
	return !GS || GS->MatchPhase == EMatchPhase::Playing;
}

void ASoccerPlayerController::OnMove(const FInputActionValue& Value)
{
	MoveInput = Value.Get<FVector2D>();
	if (APawn* P = IsPlayAllowed() ? GetPawn() : nullptr) // frozen for kickoff, goal celebration, half time and full time
	{
		P->AddMovementInput(GetAimDirection(), FMath::Min(MoveInput.Size(), 1.f));
	}
}

void ASoccerPlayerController::AddLook(const FVector2D& Degrees)
{
	if (!IsBehindCamera() || Degrees.IsNearlyZero())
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

void ASoccerPlayerController::OnMoveStopped(const FInputActionValue&)
{
	MoveInput = FVector2D::ZeroVector;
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
	if (TryConfront(EConfrontationChoice::Argue)) { return; } // after a red card E is "argue"
	PressBuffered(EBufferedAction::Pass);
}

void ASoccerPlayerController::OnShootStarted(const FInputActionValue&)
{
	ShootPressTime = GetWorld()->GetTimeSeconds();
}

void ASoccerPlayerController::OnShootReleased(const FInputActionValue&)
{
	ASoccerCharacter* C = GetSoccerPawn();
	if (!C || ShootPressTime < 0.f)
	{
		return;
	}
	if (!IsPlayAllowed())
	{
		ShootPressTime = -1.f;
		return;
	}
	const float Charge = FMath::Clamp((GetWorld()->GetTimeSeconds() - ShootPressTime) / ShootChargeTime, 0.f, 1.f);
	ShootPressTime = -1.f;
	C->Shoot(Charge, GetAimDirection());
}

void ASoccerPlayerController::OnTackle(const FInputActionValue&)
{
	PressBuffered(EBufferedAction::Tackle);
}

void ASoccerPlayerController::OnAggressiveTackle(const FInputActionValue&)
{
	if (TryConfront(EConfrontationChoice::Shove)) { return; } // after a red card F is "shove the ref"
	PressBuffered(EBufferedAction::Aggressive);
}

float ASoccerPlayerController::GetShootCharge() const
{
	return (ShootPressTime < 0.f || !IsPlayAllowed()) ? 0.f : FMath::Clamp((GetWorld()->GetTimeSeconds() - ShootPressTime) / ShootChargeTime, 0.f, 1.f);
}

void ASoccerPlayerController::OnSwitch(const FInputActionValue&)
{
	SwitchPlayer();
}

bool ASoccerPlayerController::TryConfront(EConfrontationChoice Choice)
{
	ASoccerGameMode* Mode = GetWorld()->GetAuthGameMode<ASoccerGameMode>();
	return Mode && Mode->Confrontation && Mode->Confrontation->Choose(GetSoccerPawn(), Choice);
}

void ASoccerPlayerController::OnTaunt(const FInputActionValue&)
{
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
	// An opponent's touch counts even if he never had it under control; a team-mate has to pick it up.
	if (ASoccerCharacter* Holder = Dribbler ? Dribbler : (Toucher && Toucher->Team != Current->Team ? Toucher : nullptr))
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
	const FVector Shoulder = LookPivot + FRotationMatrix(LookView).GetUnitAxis(EAxis::Y) * BehindSide;
	FollowCamera->SetActorLocationAndRotation(ComputeBehindPosition(Shoulder, LookView, BehindDistance), LookView);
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
	TickAutoSwitch();
	TickScorerDolly();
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

void ASoccerPlayerController::SoccerAnimProbe()
{
	bProbe = true;
	ProbeTime = 0.f;
	ProbePhase = 0;
	ProbeGround = 0.f;
	ProbeSamples = 0;
	ProbeTravelMin = FLT_MAX;
	ProbeTravelMax = -FLT_MAX;
	ProbeFootPrev.Reset();
	ProbeBackSpeeds.Reset();
	SetDebugAIEnabled(false);
	UE_LOG(LogSoccerInput, Display, TEXT("SoccerAnimProbe on: 3 s run toward +X, then 3 s sprint toward -X"));
}

void ASoccerPlayerController::TickAnimProbe(float DeltaTime)
{
	ASoccerCharacter* Me = GetSoccerPawn();
	USkeletalMeshComponent* Mesh = Me ? Me->GetBodyMesh() : nullptr;
	if (!Me || !Mesh || DeltaTime <= 0.f)
	{
		bProbe = false;
		return;
	}
	if (!IsPlayAllowed())
	{
		return; // kickoff freeze
	}
	ProbeTime += DeltaTime;
	Me->SetSprinting(ProbePhase == 1);
	Me->AddMovementInput(FVector(ProbePhase == 1 ? -1.f : 1.f, 0.f, 0.f), 1.f); // the pitch is only 62 m long, so sprint back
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
			ProbeBackSpeeds.Add(-FVector::DotProduct(ActorT.GetRotation().RotateVector((Local - *Prev) / DeltaTime), Fwd));
		}
		ProbeFootPrev.Add(Bone, Local);
	}
	// A frozen pose (blend space with no triangulation) never changes: track how far a foot moves in component space.
	const FVector Foot = Mesh->GetSocketTransform(FName("ball_l"), RTS_Component).GetLocation();
	ProbeTravelMin = FMath::Min(ProbeTravelMin, Foot.X + Foot.Z);
	ProbeTravelMax = FMath::Max(ProbeTravelMax, Foot.X + Foot.Z);
	ProbeGround += Me->GetVelocity().Size2D();
	++ProbeSamples;

	if (ProbeTime >= (ProbePhase == 0 ? 3.f : 6.f))
	{
		ProbeBackSpeeds.Sort();
		const float Ground = ProbeGround / FMath::Max(ProbeSamples, 1);
		// The stance phase is the top of the backward speeds: the 90th percentile, robust to one noisy frame.
		const float Stance = ProbeBackSpeeds.Num() ? ProbeBackSpeeds[FMath::Min(ProbeBackSpeeds.Num() - 1, int32(ProbeBackSpeeds.Num() * 0.9f))] : 0.f;
		const float Ratio = Stance / FMath::Max(Ground, 1.f);
		const float Travel = ProbeTravelMax - ProbeTravelMin;
		const bool bOk = Travel > 1.f && Ratio >= 0.8f && Ratio <= 1.25f;
		UE_LOG(LogSoccerInput, Display, TEXT("SoccerAnimProbe %s: %s. Ground %.0f cm/s, planted foot %.0f cm/s, ratio %.2f (want 0.8 to 1.25; below = sliding), foot travel %.1f cm (want > 1, 0 = frozen pose)"),
			ProbePhase == 0 ? TEXT("run") : TEXT("sprint"), bOk ? TEXT("OK") : TEXT("FAIL"), Ground, Stance, Ratio, Travel);
		ProbeGround = 0.f;
		ProbeSamples = 0;
		ProbeTravelMin = FLT_MAX;
		ProbeTravelMax = -FLT_MAX;
		ProbeBackSpeeds.Reset();
		ProbeFootPrev.Reset();
		if (++ProbePhase > 1)
		{
			bProbe = false;
			Me->SetSprinting(false);
			SetDebugAIEnabled(true);
			UE_LOG(LogSoccerInput, Display, TEXT("SoccerAnimProbe done"));
		}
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
	case EMatchEvent::Goal:
	{
		// Behind the goal the ball went into, looking back up the pitch at the net.
		const float Sign = Location.X >= 0.f ? 1.f : -1.f;
		OutPosition = FVector(Sign * (SoccerPitch::HalfLength + 700.f), FMath::Clamp(Location.Y, -400.f, 400.f), 260.f);
		OutLookAt = FVector(Sign * (SoccerPitch::HalfLength - 150.f), Location.Y * 0.5f, 150.f);
		return true;
	}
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
	FVector Position, LookAt;
	if (!ComputeCut(Event, Location, Position, LookAt))
	{
		return;
	}
	if (Event == EMatchEvent::Goal)
	{
		PlayCinematic(Position, LookAt, CutScorerDelay + ScorerHoldSeconds);
		GetWorldTimerManager().SetTimer(ScorerCutTimer, this, &ASoccerPlayerController::CutToScorer, FMath::Max(CutScorerDelay, 0.05f), false);
	}
	else
	{
		PlayCinematic(Position, LookAt, CutHoldSeconds);
	}
}

void ASoccerPlayerController::PlayCinematic(FVector Position, FVector LookAt, float Hold)
{
	if (!FollowCamera)
	{
		return; // no soccer pawn yet (test map): nothing to return to
	}
	if (!CutCamera)
	{
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		CutCamera = GetWorld()->SpawnActor<ACameraActor>(Params);
		CutCamera->GetCameraComponent()->SetFieldOfView(CameraFOV);
		CutCamera->GetCameraComponent()->bConstrainAspectRatio = false;
	}
	GetWorldTimerManager().ClearTimer(ScorerCutTimer); // a new cut replaces a pending scorer shot
	bScorerDolly = false;
	CutCamera->SetActorLocationAndRotation(Position, (LookAt - Position).Rotation());
	SetViewTargetWithBlend(CutCamera, CutBlendSeconds);
	GetWorldTimerManager().SetTimer(CutTimer, this, &ASoccerPlayerController::EndCinematic, FMath::Max(Hold, 0.1f), false);
}

void ASoccerPlayerController::EndCinematic()
{
	bScorerDolly = false;
	if (FollowCamera)
	{
		SetViewTargetWithBlend(FollowCamera, CutBlendSeconds);
	}
}

void ASoccerPlayerController::ComputeScorerCut(const FVector& ScorerLocation, const FVector& ScorerForward, FVector& OutPosition, FVector& OutLookAt, float Distance)
{
	const FVector Forward = ScorerForward.GetSafeNormal2D(UE_SMALL_NUMBER, FVector::ForwardVector);
	// Front-on if there is room, else turn away in steps: a scorer at the goal line faces the stands, and a camera out there sees a wall.
	const float MaxX = SoccerPitch::HalfLength + 500.f, MaxY = SoccerPitch::HalfWidth + 500.f;
	FVector Spot = FVector::ZeroVector;
	bool bFound = false;
	for (const float Turn : { 0.f, 40.f, -40.f, 80.f, -80.f, 120.f, -120.f, 180.f })
	{
		Spot = ScorerLocation + Forward.RotateAngleAxis(Turn, FVector::UpVector) * Distance;
		if (FMath::Abs(Spot.X) <= MaxX && FMath::Abs(Spot.Y) <= MaxY)
		{
			bFound = true;
			break;
		}
	}
	if (!bFound)
	{
		Spot = ScorerLocation + (-ScorerLocation).GetSafeNormal2D(UE_SMALL_NUMBER, FVector::ForwardVector) * Distance; // toward the centre spot
	}
	OutPosition = FVector(Spot.X, Spot.Y, 150.f);
	OutLookAt = ScorerLocation + FVector(0.f, 0.f, 95.f); // chest height: the whole player, arms up, with room above
}

void ASoccerPlayerController::CutToScorer()
{
	const ASoccerGameMode* GM = GetWorld()->GetAuthGameMode<ASoccerGameMode>();
	const ASoccerCharacter* Scorer = GM ? GM->LastScorer.Get() : nullptr;
	if (!Scorer || !CutCamera)
	{
		return; // no scorer found: stay on the goal shot
	}
	FVector Position, LookAt;
	ComputeScorerCut(Scorer->GetActorLocation(), Scorer->GetActorForwardVector(), Position, LookAt, ScorerCutDistance);
	UE_LOG(LogSoccerInput, Display, TEXT("CutToScorer: %s at %s facing %s, camera at %s"), *Scorer->GetName(), *Scorer->GetActorLocation().ToString(), *Scorer->GetActorForwardVector().ToString(), *Position.ToString());
	CutCamera->SetActorLocationAndRotation(Position, (LookAt - Position).Rotation()); // already the view target: a hard cut
	bScorerDolly = true;
	ScorerDollyBase = Position;
	ScorerDollyStart = GetWorld()->GetTimeSeconds();
	ScorerDollyHold = FMath::Max(ScorerHoldSeconds, 0.1f);
}

void ASoccerPlayerController::TickScorerDolly()
{
	const ASoccerGameMode* GM = GetWorld()->GetAuthGameMode<ASoccerGameMode>();
	const ASoccerCharacter* Scorer = GM ? GM->LastScorer.Get() : nullptr;
	if (!bScorerDolly || !CutCamera || !Scorer)
	{
		return;
	}
	// Slow push-in while the camera keeps the scorer framed as they run off to celebrate.
	const float Alpha = FMath::Clamp((GetWorld()->GetTimeSeconds() - ScorerDollyStart) / ScorerDollyHold, 0.f, 1.f);
	const FVector LookAt = Scorer->GetActorLocation() + FVector(0.f, 0.f, 95.f);
	const FVector Push = (LookAt - ScorerDollyBase).GetSafeNormal2D() * ScorerPushIn * FMath::InterpEaseInOut(0.f, 1.f, Alpha, 2.f);
	const FVector Position = ScorerDollyBase + Push;
	CutCamera->SetActorLocationAndRotation(Position, (LookAt - Position).Rotation());
}

void ASoccerPlayerController::SoccerShot(const FString& Name, float Delay)
{
	FTimerHandle Handle;
	GetWorldTimerManager().SetTimer(Handle, FTimerDelegate::CreateWeakLambda(this, [Name]() { FScreenshotRequest::RequestScreenshot(Name, true, false); }), FMath::Max(Delay, 0.05f), false);
}

void ASoccerPlayerController::SoccerDebugCuts()
{
	if (!FollowCamera) // run from -ExecCmds before the pawn is possessed: try again shortly
	{
		FTimerHandle Retry;
		GetWorldTimerManager().SetTimer(Retry, this, &ASoccerPlayerController::SoccerDebugCuts, 1.f, false);
		return;
	}
	ASoccerGameMode* GM = GetWorld()->GetAuthGameMode<ASoccerGameMode>();
	ASoccerGameState* GS = GetWorld()->GetGameState<ASoccerGameState>();
	if (!GM || !GS)
	{
		return;
	}
	GS->SetMatchPhase(EMatchPhase::Playing); // OnGoalScored ignores goals outside play
	GM->OnGoalScored(ETeam::Cat, FVector(SoccerPitch::HalfLength, 0.f, 50.f));
	const float Times[] = { 0.15f, 1.0f, 1.6f, 2.8f, 4.5f }; // blending in, goal shot, scorer shot, still scorer, back on the broadcast camera
	for (int32 i = 0; i < UE_ARRAY_COUNT(Times); ++i)
	{
		FTimerHandle Handle;
		const FString Name = FString::Printf(TEXT("CUT_%d"), i);
		GetWorldTimerManager().SetTimer(Handle, [Name]() { FScreenshotRequest::RequestScreenshot(Name, true, false); }, Times[i], false);
	}
	UE_LOG(LogSoccerInput, Display, TEXT("SoccerDebugCuts: Cat goal fired, screenshots CUT_0..CUT_4 over 4.5 s"));
}
