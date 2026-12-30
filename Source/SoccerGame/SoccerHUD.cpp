#include "SoccerHUD.h"
#include "SoccerPlayerController.h"
#include "SoccerCharacter.h"
#include "SoccerBall.h"
#include "Confrontation/SoccerConfrontationComponent.h"
#include "Replay/SoccerReplay.h"
#include "SoccerGameState.h"
#include "SoccerGameMode.h"
#include "AI/SoccerFormation.h"
#include "Rules/SoccerSetPieceComponent.h"
#include "CanvasItem.h"
#include "CanvasTypes.h"
#include "Engine/Canvas.h"
#include "Engine/Engine.h"
#include "Kismet/GameplayStatics.h"
#include "Engine/Font.h"
#include "EngineUtils.h"
#include "RenderResource.h"
#include "SoccerMenuTypes.h"

namespace
{
	const FLinearColor Ink = FLinearColor(0.025f, 0.035f, 0.06f, 0.88f);       // panel background
	const FLinearColor InkTop = FLinearColor(0.07f, 0.09f, 0.14f, 0.92f);
	const FLinearColor White = FLinearColor::White;
	const FLinearColor Muted = FLinearColor(0.62f, 0.68f, 0.78f, 1.f);

	float Frac(float V) { return V - FMath::FloorToFloat(V); }
	float EaseOut(float T) { T = FMath::Clamp(T, 0.f, 1.f); return 1.f - FMath::Pow(1.f - T, 3.f); }
	FLinearColor WithAlpha(FLinearColor C, float A) { C.A = A; return C; }
	FLinearColor Scaled(FLinearColor C, float F) { return FLinearColor(C.R * F, C.G * F, C.B * F, C.A); }
}

FLinearColor ASoccerHUD::TeamColor(ETeam Team)
{
	return Team == ETeam::Cat ? FLinearColor::FromSRGBColor(FColor(0x2B, 0xA8, 0xFF)) : FLinearColor::FromSRGBColor(FColor(0xFF, 0xB3, 0x1A));
}

FString ASoccerHUD::FormatClock(float Seconds)
{
	const int32 Whole = FMath::Max(0, FMath::CeilToInt(Seconds));
	return FString::Printf(TEXT("%d:%02d"), Whole / 60, Whole % 60);
}

float ASoccerHUD::PossessionShare(float CatSeconds, float DuckSeconds)
{
	const float Total = CatSeconds + DuckSeconds;
	return Total > KINDA_SMALL_NUMBER ? CatSeconds / Total : 0.5f;
}

FString ASoccerHUD::FormatMatchMinute(float ElapsedSeconds)
{
	return FString::Printf(TEXT("%d'"), FMath::Max(1, FMath::CeilToInt(ElapsedSeconds / 60.f)));
}

FString ASoccerHUD::PlayerLabel(EFormationRole Role)
{
	switch (Role)
	{
	case EFormationRole::Keeper: return TEXT("KEEPER");
	case EFormationRole::Defender: return TEXT("DEFENDER");
	default: return TEXT("STRIKER");
	}
}

// ---------------------------------------------------------------- helpers

void ASoccerHUD::Quad(FVector2D A, FVector2D B, FVector2D C, FVector2D D, FLinearColor CA, FLinearColor CB, FLinearColor CC, FLinearColor CD) const
{
	auto Px = [this](FVector2D P) { return FVector2D(OffX + P.X * S, P.Y * S); };
	TArray<FCanvasUVTri> Tris;
	Tris.SetNum(2);
	auto Set = [](FCanvasUVTri& T, FVector2D P0, FVector2D P1, FVector2D P2, FLinearColor C0, FLinearColor C1, FLinearColor C2)
	{
		T.V0_Pos = P0; T.V1_Pos = P1; T.V2_Pos = P2;
		T.V0_UV = T.V1_UV = T.V2_UV = FVector2D::ZeroVector;
		T.V0_Color = C0; T.V1_Color = C1; T.V2_Color = C2;
	};
	Set(Tris[0], Px(A), Px(B), Px(C), CA, CB, CC);
	Set(Tris[1], Px(A), Px(C), Px(D), CA, CC, CD);
	FCanvasTriangleItem Item(Tris, GWhiteTexture);
	Item.BlendMode = SE_BLEND_Translucent;
	Canvas->DrawItem(Item);
}

void ASoccerHUD::Slab(float X, float Y, float W, float H, float Skew, FLinearColor Top, FLinearColor Bottom) const
{
	Quad(FVector2D(X + Skew, Y), FVector2D(X + W + Skew, Y), FVector2D(X + W, Y + H), FVector2D(X, Y + H), Top, Top, Bottom, Bottom);
}

void ASoccerHUD::Label(const FString& Text, float X, float Y, float Size, FLinearColor Color, int32 Align, bool bShadow) const
{
	if (!Font)
	{
		return;
	}
	const float Scale = Size * S / FMath::Max(1.f, Font->GetMaxCharHeight());
	float W = 0.f, H = 0.f;
	Canvas->StrLen(Font, Text, W, H);
	float Px = OffX + X * S;
	if (Align == 1) { Px -= W * Scale * 0.5f; }
	else if (Align == 2) { Px -= W * Scale; }
	FCanvasTextItem Item(FVector2D(FMath::RoundToFloat(Px), FMath::RoundToFloat(Y * S)), FText::FromString(Text), Font, Color);
	Item.Scale = FVector2D(Scale, Scale);
	if (bShadow)
	{
		Item.EnableShadow(FLinearColor(0.f, 0.f, 0.f, 0.65f), FVector2D(FMath::Max(1.f, 2.f * S), FMath::Max(1.f, 2.f * S)));
	}
	Canvas->DrawItem(Item);
}

void ASoccerHUD::Disc(FVector2D Centre, float Radius, FLinearColor Color) const
{
	constexpr int32 Sides = 20;
	for (int32 i = 0; i < Sides; ++i)
	{
		const float A0 = 2.f * PI * i / Sides, A1 = 2.f * PI * (i + 1) / Sides;
		const FVector2D P0 = Centre + FVector2D(FMath::Cos(A0), FMath::Sin(A0)) * Radius;
		const FVector2D P1 = Centre + FVector2D(FMath::Cos(A1), FMath::Sin(A1)) * Radius;
		Quad(Centre, P0, P1, P1, Color, Color, Color, Color);
	}
}

void ASoccerHUD::Ring(FVector2D Centre, float Radius, FLinearColor Color, float Thickness) const
{
	constexpr int32 Sides = 28;
	for (int32 i = 0; i < Sides; ++i)
	{
		const float A0 = 2.f * PI * i / Sides, A1 = 2.f * PI * (i + 1) / Sides;
		const FVector2D P0 = FVector2D(OffX, 0.f) + (Centre + FVector2D(FMath::Cos(A0), FMath::Sin(A0)) * Radius) * S;
		const FVector2D P1 = FVector2D(OffX, 0.f) + (Centre + FVector2D(FMath::Cos(A1), FMath::Sin(A1)) * Radius) * S;
		FCanvasLineItem Line(P0, P1);
		Line.SetColor(Color);
		Line.LineThickness = Thickness * S;
		Line.BlendMode = SE_BLEND_Translucent;
		Canvas->DrawItem(Line);
	}
}

// ---------------------------------------------------------------- state tracking

void ASoccerHUD::Track(float Now, float DeltaTime)
{
	const ASoccerGameState* GS = GetWorld()->GetGameState<ASoccerGameState>();
	if (!GS)
	{
		return;
	}
	if (FirstDrawTime < 0.f)
	{
		FirstDrawTime = Now;
		LastCats = GS->CatsScore;
		LastDucks = GS->DucksScore;
	}
	const ASoccerGameMode* GM = GetWorld()->GetAuthGameMode<ASoccerGameMode>();
	const float HalfLength = GM ? GM->HalfLengthSeconds : 180.f;
	const float Elapsed = HalfLength * (GS->bSidesSwapped ? 2.f : 1.f) - GS->MatchTime; // the clock counts down in each half
	if (GS->CatsScore > LastCats)
	{
		CatScoreFlash = GoalTime = Now;
		GoalTeam = ETeam::Cat;
		GoalElapsed = Elapsed;
	}
	if (GS->DucksScore > LastDucks)
	{
		DuckScoreFlash = GoalTime = Now;
		GoalTeam = ETeam::Duck;
		GoalElapsed = Elapsed;
	}
	LastCats = GS->CatsScore;
	LastDucks = GS->DucksScore;
	if (GS->MatchPhase != LastPhase)
	{
		LastPhase = GS->MatchPhase;
		PhaseSince = Now;
	}
	if (GS->MatchPhase == EMatchPhase::Playing)
	{
		const TActorIterator<ASoccerBall> Ball(GetWorld());
		if (Ball && Ball->Dribbler)
		{
			(Ball->Dribbler->Team == ETeam::Cat ? CatPossession : DuckPossession) += DeltaTime;
		}
	}
}

// ---------------------------------------------------------------- main

void ASoccerHUD::DrawHUD()
{
	Super::DrawHUD();
	if (!Canvas || !GetWorld() || !GEngine)
	{
		return;
	}
	if (!Font)
	{
		// Distance-field Roboto stays crisp when scaled up for the big banners; the stock large font blurs.
		Font = LoadObject<UFont>(nullptr, TEXT("/Engine/EngineFonts/RobotoDistanceField.RobotoDistanceField"));
		if (!Font)
		{
			Font = GEngine->GetLargeFont();
		}
	}
	S = FMath::Max(0.3f, FMath::Min(Canvas->ClipX / 1920.f, Canvas->ClipY / 1080.f));
	OffX = (Canvas->ClipX - 1920.f * S) * 0.5f;
	const float Now = GetWorld()->GetTimeSeconds();
	const float Delta = FMath::Clamp(Now - LastDrawTime, 0.f, 0.25f);
	LastDrawTime = Now;
	Track(Now, Delta);

	const ASoccerGameState* GS = GetWorld()->GetGameState<ASoccerGameState>();
	if (!GS)
	{
		return;
	}
	ASoccerGameMode* Mode = GetWorld()->GetAuthGameMode<ASoccerGameMode>();
	if (!Mode)
	{
		Mode = Cast<ASoccerGameMode>(UGameplayStatics::GetGameMode(GetWorld()));
	}
	ASoccerPlayerController* Viewer = Cast<ASoccerPlayerController>(GetOwningPlayerController());
	if (Viewer && Mode && Mode->IsWaitingForMenu() && Viewer->NeedsFrontEndBootstrap())
	{
		Viewer->EnsureMenuFlow();
	}
	const bool bFrontEnd = Mode && Mode->IsWaitingForMenu();
	const bool bMenuUp = Viewer && Viewer->ShouldDrawMenuOverlay();
	if (bFrontEnd || bMenuUp)
	{
		DrawMenus(Now);
		if (bFrontEnd)
		{
			return;
		}
	}
	if ((!Mode || !Mode->IsCelebrating()) && !(Viewer && Viewer->IsCardViewOn())) // a goal and a card are watched, not played
	{
		DrawMinimap();
		DrawOffScreenTeammates();
		DrawControlledMarker(Now);
		DrawLiveStats();
	}
	// The dimmed half-time / full-time screens go under the scoreboard, which stays crisp on top.
	if (GS->MatchPhase == EMatchPhase::HalfTime)
	{
		DrawHalfTime();
	}
	else if (GS->MatchPhase == EMatchPhase::FullTime)
	{
		DrawFullTime(Now);
	}
	DrawScoreboard(Now);
	DrawFoul(Now);
	DrawIntro(Now);
	DrawKickoff(Now);
	DrawGoalBanner(Now);
	DrawReplay();
}

// ---------------------------------------------------------------- scoreboard

void ASoccerHUD::DrawScoreboard(float Now)
{
	const ASoccerGameState* GS = GetWorld()->GetGameState<ASoccerGameState>();
	constexpr float Y = 26.f, H = 72.f, Skew = 16.f;
	const FLinearColor CatCol = TeamColor(ETeam::Cat), DuckCol = TeamColor(ETeam::Duck);

	// Panels
	Slab(496.f, Y, 380.f, H, Skew, InkTop, Ink);
	Slab(1044.f, Y, 380.f, H, Skew, InkTop, Ink);
	Slab(882.f, Y, 156.f, H, Skew, FLinearColor(0.10f, 0.12f, 0.19f, 0.96f), FLinearColor(0.03f, 0.04f, 0.08f, 0.96f));
	// Team stripes on the outer edges and tinted score boxes
	Slab(496.f, Y, 12.f, H, Skew, CatCol, Scaled(CatCol, 0.55f));
	Slab(1412.f, Y, 12.f, H, Skew, DuckCol, Scaled(DuckCol, 0.55f));
	Slab(770.f, Y, 106.f, H, Skew, WithAlpha(Scaled(CatCol, 0.9f), 0.95f), WithAlpha(Scaled(CatCol, 0.5f), 0.95f));
	Slab(1044.f, Y, 106.f, H, Skew, WithAlpha(Scaled(DuckCol, 0.9f), 0.95f), WithAlpha(Scaled(DuckCol, 0.5f), 0.95f));
	// thin highlight on top of the whole bar
	Slab(496.f, Y, 928.f, 3.f, Skew, FLinearColor(1.f, 1.f, 1.f, 0.22f), FLinearColor(1.f, 1.f, 1.f, 0.05f));

	Label(TEXT("CATSTANBUL"), 532.f, Y + 22.f, 28.f, White);
	Label(TEXT("DUBLIN DUCKS"), 1388.f, Y + 22.f, 28.f, White, 2);

	auto Score = [&](int32 Value, float CentreX, float FlashTime)
	{
		const float T = Now - FlashTime;
		const float Pop = T >= 0.f && T < 1.4f ? 1.f + 0.45f * FMath::Square(1.f - T / 1.4f) : 1.f;
		const float Size = 56.f * Pop;
		Label(FString::FromInt(Value), CentreX + Skew * 0.5f, Y + 36.f - Size * 0.5f, Size, White, 1);
	};
	Score(GS->CatsScore, 823.f, CatScoreFlash);
	Score(GS->DucksScore, 1097.f, DuckScoreFlash);

	// Clock
	FString Half = GS->bSidesSwapped ? TEXT("2ND HALF") : TEXT("1ST HALF");
	if (GS->MatchPhase == EMatchPhase::HalfTime) { Half = TEXT("HALF TIME"); }
	if (GS->MatchPhase == EMatchPhase::FullTime) { Half = TEXT("FULL TIME"); }
	const bool bLow = GS->MatchPhase == EMatchPhase::Playing && GS->MatchTime <= 10.f;
	const FLinearColor ClockColor = bLow ? FMath::Lerp(White, FLinearColor(1.f, 0.25f, 0.2f), 0.5f + 0.5f * FMath::Sin(Now * 9.f)) : White;
	Label(FormatClock(GS->MatchTime), 960.f + Skew * 0.5f, Y + 8.f, 42.f, ClockColor, 1);
	Label(Half, 960.f + Skew * 0.5f, Y + 51.f, 15.f, Muted, 1, false);

	// Possession bar
	const float Share = PossessionShare(CatPossession, DuckPossession);
	if (CatPossession + DuckPossession > 2.f)
	{
		constexpr float BX = 700.f, BW = 520.f, BY = Y + H + 12.f;
		Slab(BX, BY, BW, 9.f, 0.f, FLinearColor(0.f, 0.f, 0.f, 0.55f), FLinearColor(0.f, 0.f, 0.f, 0.55f));
		Slab(BX, BY, BW * Share, 9.f, 0.f, CatCol, Scaled(CatCol, 0.7f));
		Slab(BX + BW * Share, BY, BW * (1.f - Share), 9.f, 0.f, DuckCol, Scaled(DuckCol, 0.7f));
		Label(FString::Printf(TEXT("%d%%"), FMath::RoundToInt(Share * 100.f)), BX - 18.f, BY - 10.f, 24.f, White, 2);
		Label(FString::Printf(TEXT("%d%%"), 100 - FMath::RoundToInt(Share * 100.f)), BX + BW + 18.f, BY - 10.f, 24.f, White, 0);
		Label(TEXT("POSSESSION"), 960.f, BY + 12.f, 16.f, Muted, 1, false);
	}
}

// ---------------------------------------------------------------- minimap

void ASoccerHUD::DrawMinimap()
{
	const ASoccerGameState* GS = GetWorld()->GetGameState<ASoccerGameState>();
	const float DH = Canvas->ClipY / S;
	constexpr float PW = 264.f, PH = PW * (2.f * SoccerPitch::HalfWidth) / (2.f * SoccerPitch::HalfLength);
	constexpr float Pad = 10.f;
	const float X0 = SafeMargin, Y0 = DH - SafeMargin - PH - 2.f * Pad;
	const float PX = X0 + Pad, PY = Y0 + Pad;

	Slab(X0, Y0, PW + 2.f * Pad, PH + 2.f * Pad, 0.f, InkTop, Ink);
	Slab(X0, Y0, PW + 2.f * Pad, 3.f, 0.f, FLinearColor(1.f, 1.f, 1.f, 0.2f), FLinearColor(1.f, 1.f, 1.f, 0.05f));
	// grass with mowing stripes
	for (int32 i = 0; i < 8; ++i)
	{
		const float C = i % 2 ? 0.20f : 0.17f;
		Slab(PX + PW / 8.f * i, PY, PW / 8.f, PH, 0.f, FLinearColor(0.04f, C, 0.07f, 0.95f), FLinearColor(0.04f, C, 0.07f, 0.95f));
	}
	const FLinearColor Line(1.f, 1.f, 1.f, 0.55f);
	auto Rect = [&](float X, float Y, float W, float H)
	{
		Slab(X, Y, W, 1.5f, 0.f, Line, Line); Slab(X, Y + H - 1.5f, W, 1.5f, 0.f, Line, Line);
		Slab(X, Y, 1.5f, H, 0.f, Line, Line); Slab(X + W - 1.5f, Y, 1.5f, H, 0.f, Line, Line);
	};
	Rect(PX, PY, PW, PH);
	Slab(PX + PW * 0.5f - 0.75f, PY, 1.5f, PH, 0.f, Line, Line);
	Ring(FVector2D(PX + PW * 0.5f, PY + PH * 0.5f), PH * 0.17f, Line, 1.5f);
	const float BoxW = PW * 0.13f, BoxH = PH * 0.46f;
	Rect(PX, PY + (PH - BoxH) * 0.5f, BoxW, BoxH);
	Rect(PX + PW - BoxW, PY + (PH - BoxH) * 0.5f, BoxW, BoxH);

	auto Map = [&](const FVector& W)
	{
		return FVector2D(PX + (W.X + SoccerPitch::HalfLength) / (2.f * SoccerPitch::HalfLength) * PW,
			PY + (W.Y + SoccerPitch::HalfWidth) / (2.f * SoccerPitch::HalfWidth) * PH);
	};
	// The team that attacks +X defends the left goal: colour the goal mouths so you know which end is whose.
	const ETeam LeftDefender = GS->GetAttackSign(ETeam::Cat) > 0.f ? ETeam::Cat : ETeam::Duck;
	const ETeam RightDefender = LeftDefender == ETeam::Cat ? ETeam::Duck : ETeam::Cat;
	const float GoalH = PH * (2.f * SoccerPitch::GoalHalfWidth) / (2.f * SoccerPitch::HalfWidth);
	Slab(PX - 4.f, PY + (PH - GoalH) * 0.5f, 4.f, GoalH, 0.f, TeamColor(LeftDefender), TeamColor(LeftDefender));
	Slab(PX + PW, PY + (PH - GoalH) * 0.5f, 4.f, GoalH, 0.f, TeamColor(RightDefender), TeamColor(RightDefender));

	const ASoccerPlayerController* PC = Cast<ASoccerPlayerController>(GetOwningPlayerController());
	const APawn* Mine = PC ? PC->GetPawn() : nullptr;
	for (TActorIterator<ASoccerCharacter> It(GetWorld()); It; ++It)
	{
		if (It->bIsReferee)
		{
			continue;
		}
		const FVector2D P = Map(It->GetActorLocation());
		const bool bMe = *It == Mine;
		Disc(P, bMe ? 7.5f : 6.f, FLinearColor(0.f, 0.f, 0.f, 0.85f));
		Disc(P, bMe ? 5.8f : 4.4f, TeamColor(It->Team));
		if (bMe || (PC && *It == PC->GetSwitchTarget()))
		{
			Ring(P, 9.5f, WithAlpha(White, bMe ? 1.f : 0.45f), bMe ? 2.f : 1.f);
		}
	}
	if (const TActorIterator<ASoccerBall> Ball(GetWorld()); Ball)
	{
		const FVector2D P = Map(Ball->GetActorLocation());
		Disc(P, 4.6f, FLinearColor(0.f, 0.f, 0.f, 0.9f));
		Disc(P, 3.4f, White);
	}
}

// ---------------------------------------------------------------- the marker over the player you control

void ASoccerHUD::DrawOffScreenTeammates() const
{
	const ASoccerPlayerController* PC = Cast<ASoccerPlayerController>(GetOwningPlayerController());
	const ASoccerCharacter* Me = PC ? Cast<ASoccerCharacter>(PC->GetPawn()) : nullptr;
	if (!Me || !PC)
	{
		return;
	}
	const float DH = Canvas->ClipY / S;
	constexpr float MinX = SafeMargin, MaxX = 1920.f - SafeMargin, MinY = 120.f;
	const float MaxY = DH - SafeMargin; // DH is more than 1080 on a 16:10 screen
	const FVector2D Centre(960.f, DH * 0.5f);
	auto Edge = [&](FVector2D Dir) -> FVector2D
	{
		Dir = Dir.GetSafeNormal();
		float BestT = BIG_NUMBER;
		const auto Try = [&](float T) { if (T > KINDA_SMALL_NUMBER && T < BestT) { BestT = T; } };
		if (FMath::Abs(Dir.X) > KINDA_SMALL_NUMBER)
		{
			Try((Dir.X > 0.f ? MaxX - Centre.X : MinX - Centre.X) / Dir.X);
		}
		if (FMath::Abs(Dir.Y) > KINDA_SMALL_NUMBER)
		{
			Try((Dir.Y > 0.f ? MaxY - Centre.Y : MinY - Centre.Y) / Dir.Y);
		}
		return Centre + Dir * (BestT * 0.92f);
	};
	auto OnScreen = [&](const FVector2D& P) { return P.X >= MinX && P.X <= MaxX && P.Y >= MinY && P.Y <= MaxY; };

	for (TActorIterator<ASoccerCharacter> It(GetWorld()); It; ++It)
	{
		if (It->bIsReferee || It->Team != Me->Team || *It == Me || (It->FormationRole == EFormationRole::Keeper && *It != PC->GetSwitchTarget()))
		{
			continue;
		}
		const FVector At = Canvas->Project(It->GetActorLocation() + FVector(0.f, 0.f, 110.f));
		if (At.Z <= 0.f)
		{
			continue;
		}
		const FVector2D P((At.X - OffX) / S, At.Y / S);
		if (OnScreen(P))
		{
			// A small open chevron over the man the switch button would give you, when he is in frame.
			if (*It == PC->GetSwitchTarget())
			{
				const FLinearColor Dark(0.f, 0.f, 0.f, 0.55f), Light = WithAlpha(White, 0.9f);
				Quad(FVector2D(P.X - 17.f, P.Y - 25.f), FVector2D(P.X + 17.f, P.Y - 25.f), FVector2D(P.X, P.Y + 3.f), FVector2D(P.X, P.Y + 3.f), Dark, Dark, Dark, Dark);
				Quad(FVector2D(P.X - 13.f, P.Y - 22.f), FVector2D(P.X, P.Y - 12.f), FVector2D(P.X, P.Y - 2.f), FVector2D(P.X, P.Y - 2.f), Light, Light, Light, Light);
				Quad(FVector2D(P.X + 13.f, P.Y - 22.f), FVector2D(P.X, P.Y - 12.f), FVector2D(P.X, P.Y - 2.f), FVector2D(P.X, P.Y - 2.f), Light, Light, Light, Light);
			}
			continue;
		}
		const FVector2D EdgeP = Edge(P - Centre);
		const FVector2D Aim = (P - EdgeP).GetSafeNormal();
		const FLinearColor Col = TeamColor(It->Team);
		Quad(EdgeP - Aim * 10.f + FVector2D(-Aim.Y, Aim.X) * 12.f, EdgeP - Aim * 10.f - FVector2D(-Aim.Y, Aim.X) * 12.f, EdgeP + Aim * 18.f, EdgeP + Aim * 18.f, Col, Col, Col, Col);
	}
}

void ASoccerHUD::DrawLiveStats() const
{
	const ASoccerGameState* GS = GetWorld()->GetGameState<ASoccerGameState>();
	if (!GS || GS->MatchPhase != EMatchPhase::Playing || CatPossession + DuckPossession < 2.f)
	{
		return;
	}
	const ASoccerPlayerController* PC = Cast<ASoccerPlayerController>(GetOwningPlayerController());
	if (PC && PC->ShouldShowControlsHelp())
	{
		return; // the controls list is in this corner
	}
	const float DH = Canvas->ClipY / S;
	const float Share = PossessionShare(CatPossession, DuckPossession);
	const FLinearColor CatCol = TeamColor(ETeam::Cat), DuckCol = TeamColor(ETeam::Duck);
	constexpr float W = 250.f, H = 92.f;
	const float X = 1920.f - SafeMargin - W, Y = DH - SafeMargin - H - 12.f;
	Slab(X, Y, W, H, 12.f, InkTop, Ink);
	Slab(X, Y, W, 3.f, 12.f, FLinearColor(1.f, 1.f, 1.f, 0.2f), FLinearColor(1.f, 1.f, 1.f, 0.05f));
	Label(TEXT("MATCH STATS"), X + W * 0.5f, Y + 8.f, 15.f, Muted, 1, false);
	Label(FString::Printf(TEXT("GOALS  %d - %d"), GS->CatsScore, GS->DucksScore), X + W * 0.5f, Y + 30.f, 22.f, White, 1);
	const float BarY = Y + 62.f;
	Slab(X + 16.f, BarY, W - 32.f, 12.f, 0.f, FLinearColor(0.f, 0.f, 0.f, 0.55f), FLinearColor(0.f, 0.f, 0.f, 0.55f));
	Slab(X + 16.f, BarY, (W - 32.f) * Share, 12.f, 0.f, CatCol, Scaled(CatCol, 0.7f));
	Slab(X + 16.f + (W - 32.f) * Share, BarY, (W - 32.f) * (1.f - Share), 12.f, 0.f, DuckCol, Scaled(DuckCol, 0.7f));
	Label(FString::Printf(TEXT("%d%%"), FMath::RoundToInt(Share * 100.f)), X + 22.f, BarY + 16.f, 20.f, CatCol, 0, false);
	Label(FString::Printf(TEXT("%d%%"), 100 - FMath::RoundToInt(Share * 100.f)), X + W - 22.f, BarY + 16.f, 20.f, DuckCol, 2, false);
}

void ASoccerHUD::DrawControlledMarker(float Now)
{
	const ASoccerPlayerController* PC = Cast<ASoccerPlayerController>(GetOwningPlayerController());
	const ASoccerCharacter* Me = PC ? Cast<ASoccerCharacter>(PC->GetPawn()) : nullptr;
	if (!Me)
	{
		return;
	}
	const FVector Screen = Canvas->Project(Me->GetActorLocation() + FVector(0.f, 0.f, 135.f));
	if (Screen.Z <= 0.f)
	{
		return;
	}
	const float Bob = FMath::Sin(Now * 5.f) * 5.f;
	const float X = (Screen.X - OffX) / S, Y = Screen.Y / S - 6.f + Bob;
	const FLinearColor Col = TeamColor(Me->Team);

	// Shot power beside the player while Shoot is held.
	const float Charge = PC->GetShootCharge();
	if (Charge > 0.f)
	{
		constexpr float PW = 130.f, PH = 10.f;
		const float PX = X - PW * 0.5f, PY = Y - 118.f;
		Slab(PX - 3.f, PY - 3.f, PW + 6.f, PH + 6.f, 6.f, FLinearColor(0.f, 0.f, 0.f, 0.75f), FLinearColor(0.f, 0.f, 0.f, 0.75f));
		constexpr int32 Ticks = 12;
		for (int32 i = 0; i < Ticks; ++i)
		{
			const float F = (i + 0.5f) / Ticks;
			if (F <= Charge)
			{
				const FLinearColor C = FLinearColor::LerpUsingHSV(FLinearColor(1.f, 0.9f, 0.1f), FLinearColor(1.f, 0.12f, 0.08f), F);
				Slab(PX + PW / Ticks * i + 1.f, PY, PW / Ticks - 2.f, PH, 6.f, C, Scaled(C, 0.65f));
			}
		}
		Label(TEXT("SHOT"), X, PY - 22.f, 14.f, White, 1, false);
	}

	const float Stamina = FMath::Clamp(Me->Stamina / FMath::Max(Me->MaxStamina, 1.f), 0.f, 1.f);
	const bool bLow = Stamina < 0.25f;
	const float Alpha = Stamina > 0.98f && !Me->IsSprinting() ? 0.55f : 1.f;
	constexpr float NameW = 128.f, BarH = 8.f;
	const float TagY = Y - 82.f;
	Slab(X - NameW * 0.5f, TagY, NameW, 42.f, 8.f, FLinearColor(0.f, 0.f, 0.f, 0.72f * Alpha), FLinearColor(0.f, 0.f, 0.f, 0.72f * Alpha));
	Label(PlayerLabel(Me->FormationRole), X, TagY + 4.f, 18.f, WithAlpha(White, Alpha), 1, false);
	const float BarX = X - NameW * 0.5f + 10.f, BarY = TagY + 28.f;
	FLinearColor Fill = bLow ? FMath::Lerp(FLinearColor(1.f, 0.55f, 0.1f), FLinearColor(1.f, 0.2f, 0.15f), 0.5f + 0.5f * FMath::Sin(Now * 10.f)) : Col;
	Slab(BarX, BarY, NameW - 20.f, BarH, 4.f, FLinearColor(0.f, 0.f, 0.f, 0.55f * Alpha), FLinearColor(0.f, 0.f, 0.f, 0.55f * Alpha));
	Slab(BarX, BarY, (NameW - 20.f) * Stamina, BarH, 4.f, WithAlpha(Fill, Alpha), WithAlpha(Scaled(Fill, 0.65f), Alpha));

	// white outline triangle, then the team-coloured chevron on top
	Quad(FVector2D(X - 24.f, Y - 40.f), FVector2D(X + 24.f, Y - 40.f), FVector2D(X, Y + 4.f), FVector2D(X, Y + 4.f), White, White, White, White);
	Quad(FVector2D(X - 19.f, Y - 36.f), FVector2D(X + 19.f, Y - 36.f), FVector2D(X, Y - 3.f), FVector2D(X, Y - 3.f), Col, Col, Col, Col);
}

// ---------------------------------------------------------------- event screens

void ASoccerHUD::DrawFoul(float Now)
{
	const ASoccerGameState* GS = GetWorld()->GetGameState<ASoccerGameState>();
	if (GS->MatchPhase != EMatchPhase::Stoppage)
	{
		return;
	}
	const ASoccerGameMode* GM = GetWorld()->GetAuthGameMode<ASoccerGameMode>();
	if (GM && GM->SetPiece && GM->SetPiece->IsTaking())
	{
		const ASoccerCharacter* Taker = GM->SetPiece->GetTaker();
		const FLinearColor Col = Taker ? TeamColor(Taker->Team) : White;
		const float Y = Canvas->ClipY / S - ChipFromBottom;
		Slab(SafeMargin, Y, 360.f, 52.f, 14.f, Ink, Ink);
		Slab(SafeMargin, Y, 360.f, 4.f, 14.f, Col, Col);
		Label(TEXT("FREE KICK"), SafeMargin + 180.f, Y + 10.f, 28.f, White, 1, false);
		const ASoccerPlayerController* PC = Cast<ASoccerPlayerController>(GetOwningPlayerController());
		if (PC && GM->SetPiece->IsHumanAiming())
		{
			const float PromptY = Canvas->ClipY / S - 190.f;
			auto Keys = [PC](const UInputAction* Action)
			{
				return FString::Printf(TEXT("%s / %s"), *ASoccerPlayerController::GetPromptLabel(PC->MappingContext, Action, false).ToString().ToUpper(),
					*ASoccerPlayerController::GetPromptLabel(PC->MappingContext, Action, true).ToString());
			};
			const TPair<FString, const TCHAR*> Prompts[] = { { TEXT("A D / STICK"), TEXT("Aim") }, { Keys(PC->ShootAction), TEXT("Hold to shoot") }, { Keys(PC->PassAction), TEXT("Pass") } };
			for (int32 i = 0; i < UE_ARRAY_COUNT(Prompts); ++i)
			{
				const float X = 960.f + (i - 1) * 270.f;
				Slab(X - 125.f, PromptY - 12.f, 250.f, 66.f, 10.f, Ink, Ink);
				Label(Prompts[i].Key, X, PromptY - 6.f, 26.f, Col, 1, false);
				Label(Prompts[i].Value, X, PromptY + 24.f, 22.f, White, 1, false);
			}
		}
		return;
	}
	const float In = EaseOut((Now - PhaseSince) / 0.25f);
	const float Pulse = 0.75f + 0.25f * FMath::Sin(Now * 8.f);
	const FLinearColor Warn(1.f, 0.78f, 0.1f);
	const float Y = Canvas->ClipY / S - ChipFromBottom;
	const float W = 400.f * In;
	Slab(SafeMargin, Y, W, 52.f, 14.f, WithAlpha(Warn, 0.95f * Pulse), WithAlpha(Scaled(Warn, 0.6f), 0.95f * Pulse));
	if (In > 0.9f)
	{
		Label(TEXT("FOUL  -  PLAY STOPPED"), SafeMargin + W * 0.5f, Y + 10.f, 28.f, FLinearColor(0.08f, 0.06f, 0.0f), 1, false);
	}
}

void ASoccerHUD::DrawKickoff(float Now)
{
	const ASoccerGameState* GS = GetWorld()->GetGameState<ASoccerGameState>();
	const ASoccerGameMode* GM = GetWorld()->GetAuthGameMode<ASoccerGameMode>();
	const float Left = GM ? GM->GetKickoffCountdown() : 0.f; // 0 during a goal celebration, which has the Kickoff phase too
	if (Left <= 0.f)
	{
		return;
	}
	const int32 Number = FMath::CeilToInt(Left);
	const float Pop = 1.f + 0.3f * FMath::Square(1.f - Frac(Left));
	const FVector2D C(960.f, 760.f);
	Disc(C, 92.f, FLinearColor(0.f, 0.f, 0.02f, 0.5f));
	Ring(C, 92.f, FLinearColor(1.f, 1.f, 1.f, 0.85f), 3.f);
	Label(TEXT("KICK OFF IN"), 960.f, 626.f, 30.f, White, 1);
	Label(FString::FromInt(Number), 960.f, C.Y - 62.f * Pop, 124.f * Pop, White, 1);
}

void ASoccerHUD::DrawIntro(float Now)
{
	const ASoccerGameState* GS = GetWorld()->GetGameState<ASoccerGameState>();
	const ASoccerGameMode* GM = GetWorld()->GetAuthGameMode<ASoccerGameMode>();
	const float Span = (GM ? GM->KickoffDelaySeconds : 3.f) + 1.f;
	const float T = Now - FirstDrawTime;
	if (FirstDrawTime < 0.f || T > Span || GS->bSidesSwapped || GS->CatsScore + GS->DucksScore > 0 || GS->MatchPhase != EMatchPhase::Kickoff)
	{
		return;
	}
	const float In = EaseOut(T / 0.5f);
	const float Out = 1.f - FMath::Clamp((T - (Span - 0.5f)) / 0.5f, 0.f, 1.f);
	const float A = In * Out;
	const FLinearColor Cat = TeamColor(ETeam::Cat), Duck = TeamColor(ETeam::Duck);
	const float Slide = (1.f - In) * 500.f;
	// split card: Cats from the left, Ducks from the right
	Slab(-60.f - Slide, 250.f, 1010.f, 150.f, 60.f, WithAlpha(Scaled(Cat, 0.55f), 0.95f * A), WithAlpha(Scaled(Cat, 0.25f), 0.95f * A));
	Slab(970.f + Slide, 250.f, 1010.f, 150.f, 60.f, WithAlpha(Scaled(Duck, 0.55f), 0.95f * A), WithAlpha(Scaled(Duck, 0.25f), 0.95f * A));
	Label(TEXT("CATSTANBUL"), 700.f - Slide, 292.f, 76.f, WithAlpha(White, A), 2);
	Label(TEXT("DUBLIN DUCKS"), 1220.f + Slide, 292.f, 76.f, WithAlpha(White, A), 0);
	Slab(930.f, 270.f, 64.f, 110.f, 14.f, WithAlpha(FLinearColor::Black, 0.85f * A), WithAlpha(FLinearColor::Black, 0.85f * A));
	Label(TEXT("VS"), 968.f, 298.f, 50.f, WithAlpha(White, A), 1);
	Label(TEXT("FRIENDLY  -  5 v 5  -  2 x 3:00"), 960.f, 428.f, 24.f, WithAlpha(Muted, A), 1);
}

void ASoccerHUD::DrawGoalBanner(float Now)
{
	const ASoccerGameState* GS = GetWorld()->GetGameState<ASoccerGameState>();
	const ASoccerGameMode* GM = GetWorld()->GetAuthGameMode<ASoccerGameMode>();
	if (!GM || !GM->Confrontation->IsCelebrating())
	{
		return;
	}
	// A lower third, clear of the middle of the picture: the ball in the net, then the scorer.
	const float T = Now - GoalTime;
	const FLinearColor Col = TeamColor(GoalTeam);
	const float DH = Canvas->ClipY / S;
	const float In = EaseOut(T / 0.3f);
	const float X = SafeMargin - (1.f - In) * 700.f, Y = DH - 190.f;
	Slab(X, Y, GoalPanelWidth, 88.f, 24.f, WithAlpha(Scaled(Col, 1.05f), 0.97f), WithAlpha(Scaled(Col, 0.55f), 0.97f));
	Slab(X, Y, GoalPanelWidth, 4.f, 24.f, FLinearColor(1.f, 1.f, 1.f, 0.6f), FLinearColor(1.f, 1.f, 1.f, 0.1f));
	Label(TEXT("GOAL!"), X + 40.f, Y + 6.f, 78.f, White, 0);
	Label(FormatMatchMinute(GoalElapsed), X + GoalPanelWidth - 42.f, Y + 18.f, 34.f, White, 2);
	Slab(X, Y + 92.f, GoalPanelWidth, 48.f, 11.f, InkTop, Ink);
	const FString Who = GoalTeam == ETeam::Cat ? TEXT("CATSTANBUL") : TEXT("DUBLIN DUCKS");
	const ASoccerCharacter* Scorer = GM->LastScorer.Get();
	const FString ScorerLine = Scorer ? FString::Printf(TEXT("%s  -  %s"), *PlayerLabel(Scorer->FormationRole), *Who) : Who;
	Label(ScorerLine, X + 22.f, Y + 98.f, 24.f, White, 0);
	Label(FString::Printf(TEXT("%d - %d"), GS->CatsScore, GS->DucksScore), X + 22.f, Y + 124.f, 20.f, Muted, 0, false);
	const ASoccerPlayerController* PC = Cast<ASoccerPlayerController>(GetOwningPlayerController());
	if (PC && GM->CanSkipGoalMoment())
	{
		Label(FString::Printf(TEXT("%s / %s   SKIP"), *ASoccerPlayerController::GetPromptLabel(PC->MappingContext, PC->PassAction, false).ToString(),
			*ASoccerPlayerController::GetPromptLabel(PC->MappingContext, PC->PassAction, true).ToString()), 1860.f, DH - 90.f, 24.f, Muted, 2);
	}
}

void ASoccerHUD::DrawReplay()
{
	const ASoccerGameMode* GM = GetWorld()->GetAuthGameMode<ASoccerGameMode>();
	if (!GM || !GM->Replay)
	{
		return;
	}
	const FLinearColor Col = TeamColor(GoalTeam);
	const float DH = Canvas->ClipY / S;
	if (GM->Replay->IsShowing())
	{
		const float Ry = Canvas->ClipY / S - 168.f;
		Slab(SafeMargin, Ry, 220.f, 50.f, 14.f, WithAlpha(Scaled(Col, 1.05f), 0.95f), WithAlpha(Scaled(Col, 0.55f), 0.95f));
		Label(TEXT("REPLAY"), SafeMargin + 112.f, Ry + 9.f, 32.f, White, 1);
		if (const ASoccerPlayerController* PC = Cast<ASoccerPlayerController>(GetOwningPlayerController()))
		{
			Label(FString::Printf(TEXT("%s / %s   SKIP"), *ASoccerPlayerController::GetPromptLabel(PC->MappingContext, PC->PassAction, false).ToString(),
				*ASoccerPlayerController::GetPromptLabel(PC->MappingContext, PC->PassAction, true).ToString()), 1860.f, DH - 90.f, 24.f, Muted, 2);
		}
	}
	const float Wipe = GM->Replay->GetWipe();
	if (Wipe <= 0.f)
	{
		return;
	}
	// A slanting panel in the scorers' colour crosses the screen from left to right; behind it the picture changes.
	const float Wide = 1920.f + 2.f * OffX / S, Slant = 420.f, Panel = Wide + 2.f * Slant;
	const float X = -OffX / S - Slant + (Wipe - 1.f) * (Panel + Slant + 160.f);
	Slab(X - 70.f, 0.f, 90.f, DH, Slant, White, Muted);
	Slab(X, 0.f, Panel, DH, Slant, WithAlpha(Scaled(Col, 1.f), 1.f), WithAlpha(Scaled(Col, 0.35f), 1.f));
	Slab(X + Panel - 10.f, 0.f, 70.f, DH, Slant, White, Muted);
	Label(GoalTeam == ETeam::Cat ? TEXT("CATSTANBUL") : TEXT("DUBLIN DUCKS"), X + Panel * 0.5f, DH * 0.5f - 80.f, 150.f, White, 1);
}

void ASoccerHUD::DrawHalfTime()
{
	const ASoccerGameState* GS = GetWorld()->GetGameState<ASoccerGameState>();
	const float DH = Canvas->ClipY / S;
	Slab(-OffX / S - 20.f, 0.f, 1960.f + 2.f * OffX / S, DH, 0.f, FLinearColor(0.f, 0.f, 0.02f, 0.6f), FLinearColor(0.f, 0.f, 0.02f, 0.75f));
	Slab(300.f, 330.f, 1320.f, 330.f, 50.f, InkTop, Ink);
	Slab(300.f, 330.f, 1320.f, 6.f, 50.f, FLinearColor(1.f, 1.f, 1.f, 0.5f), FLinearColor(1.f, 1.f, 1.f, 0.1f));
	Label(TEXT("HALF TIME"), 960.f, 355.f, 96.f, White, 1);
	Label(TEXT("CATS"), 700.f, 500.f, 54.f, TeamColor(ETeam::Cat), 2);
	Label(TEXT("DUCKS"), 1220.f, 500.f, 54.f, TeamColor(ETeam::Duck), 0);
	Label(FString::Printf(TEXT("%d  -  %d"), GS->CatsScore, GS->DucksScore), 960.f, 484.f, 88.f, White, 1);
	Label(TEXT("TEAMS SWITCH ENDS"), 960.f, 610.f, 24.f, Muted, 1, false);
}

void ASoccerHUD::DrawFullTime(float Now)
{
	const ASoccerGameState* GS = GetWorld()->GetGameState<ASoccerGameState>();
	const float DH = Canvas->ClipY / S;
	const float In = EaseOut((Now - PhaseSince) / 0.6f);
	const bool bDraw = GS->CatsScore == GS->DucksScore;
	const ETeam Winner = GS->CatsScore > GS->DucksScore ? ETeam::Cat : ETeam::Duck;
	const FLinearColor Col = bDraw ? White : TeamColor(Winner);

	Slab(-OffX / S - 20.f, 0.f, 1960.f + 2.f * OffX / S, DH, 0.f, FLinearColor(0.f, 0.f, 0.02f, 0.7f * In), FLinearColor(0.f, 0.f, 0.02f, 0.85f * In));
	const float Y = 250.f + (1.f - In) * 80.f;
	Slab(260.f, Y, 1400.f, 520.f, 60.f, WithAlpha(InkTop, In), WithAlpha(Ink, In));
	Slab(260.f, Y, 1400.f, 8.f, 60.f, WithAlpha(Col, In), WithAlpha(Scaled(Col, 0.4f), In));
	Label(TEXT("FULL TIME"), 960.f, Y + 24.f, 40.f, WithAlpha(Muted, In), 1, false);
	Label(bDraw ? TEXT("IT'S A DRAW!") : (Winner == ETeam::Cat ? TEXT("CATSTANBUL WIN!") : TEXT("DUBLIN DUCKS WIN!")), 960.f, Y + 76.f, 108.f, WithAlpha(Col, In), 1);

	// result card: team, score, score, team
	constexpr float RY = 40.f;
	Slab(430.f, Y + 230.f + RY, 480.f, 110.f, 24.f, WithAlpha(Scaled(TeamColor(ETeam::Cat), 0.7f), In), WithAlpha(Scaled(TeamColor(ETeam::Cat), 0.3f), In));
	Slab(1010.f, Y + 230.f + RY, 480.f, 110.f, 24.f, WithAlpha(Scaled(TeamColor(ETeam::Duck), 0.7f), In), WithAlpha(Scaled(TeamColor(ETeam::Duck), 0.3f), In));
	Label(TEXT("CATS"), 470.f, Y + 262.f + RY, 52.f, WithAlpha(White, In), 0);
	Label(TEXT("DUCKS"), 1450.f, Y + 262.f + RY, 52.f, WithAlpha(White, In), 2);
	Label(FString::FromInt(GS->CatsScore), 850.f, Y + 246.f + RY, 82.f, WithAlpha(White, In), 1);
	Label(FString::FromInt(GS->DucksScore), 1070.f, Y + 246.f + RY, 82.f, WithAlpha(White, In), 1);
	Label(TEXT("-"), 960.f, Y + 246.f + RY, 82.f, WithAlpha(Muted, In), 1);

	if (CatPossession + DuckPossession > 2.f)
	{
		const float Share = PossessionShare(CatPossession, DuckPossession);
		Label(FString::Printf(TEXT("POSSESSION   %d%%  -  %d%%"), FMath::RoundToInt(Share * 100.f), 100 - FMath::RoundToInt(Share * 100.f)), 960.f, Y + 214.f, 24.f, WithAlpha(Muted, In), 1, false);
	}
	const float Blink = 0.6f + 0.4f * FMath::Sin(Now * 4.f);
	Label(TEXT("PRESS  ENTER  OR  (A)  TO PLAY AGAIN"), 960.f, Y + 440.f, 30.f, WithAlpha(White, In * Blink), 1);
}

void ASoccerHUD::DrawMenus(float Now)
{
	static const TCHAR* HalfLabels[] = { TEXT("1 MIN HALVES"), TEXT("3 MIN HALVES"), TEXT("6 MIN HALVES"), TEXT("45 MIN HALVES") };
	static const TCHAR* DiffLabels[] = { TEXT("EASY"), TEXT("NORMAL"), TEXT("HARD") };
	ASoccerPlayerController* PC = Cast<ASoccerPlayerController>(GetOwningPlayerController());
	if (!PC)
	{
		return;
	}
	FSoccerMenuView View;
	PC->BuildMenuView(View);
	const float DH = Canvas->ClipY / S;
	const float TextScale = View.bLargeText ? 1.18f : 1.f;
	const FLinearColor Panel = View.bHighContrast ? FLinearColor(0.f, 0.f, 0.f, 0.92f) : Ink;
	Slab(-OffX / S - 20.f, 0.f, 1960.f + 2.f * OffX / S, DH, 0.f, FLinearColor(0.f, 0.f, 0.02f, 0.75f), FLinearColor(0.f, 0.f, 0.02f, 0.88f));
	Slab(360.f, 170.f, 1200.f, 740.f, 40.f, InkTop, Panel);
	auto Row = [&](int32 Index, float Y, const FString& Line, bool bSel)
	{
		if (bSel)
		{
			Slab(400.f, Y - 8.f, 1120.f, 56.f, 12.f, Scaled(TeamColor(ETeam::Cat), 0.35f), Scaled(TeamColor(ETeam::Cat), 0.15f));
		}
		Label(Line, 440.f, Y, 34.f * TextScale, bSel ? White : Muted, 0);
	};
	auto CenterTitle = [&](const FString& Title)
	{
		Label(Title, 960.f, 200.f, 64.f * TextScale, White, 1);
		const bool bSettings = Title == TEXT("SETTINGS");
		const bool bPause = Title == TEXT("PAUSED");
		Label(bSettings ? TEXT("UP / DOWN   LEFT / RIGHT adjust   ENTER rebind pass   ESC back")
			            : bPause ? TEXT("UP / DOWN   ENTER   ESC resume   ESC on QUIT exits   (B) back")
			                     : TEXT("UP / DOWN   ENTER   ESC back   ESC on QUIT exits"),
			960.f, 880.f, 22.f, Muted, 1, false);
	};
	if (View.Screen == ESoccerMenuScreen::PressStart)
	{
		const float Blink = 0.55f + 0.45f * FMath::Sin(Now * 4.f);
		Label(TEXT("CATSTANBUL  VS  DUBLIN DUCKS"), 960.f, 320.f, 72.f * TextScale, White, 1);
		Label(TEXT("PRESS START"), 960.f, 500.f, 96.f * TextScale, TeamColor(View.PendingTeam), 1);
		Label(TEXT("ENTER  /  SPACE  /  (A)"), 960.f, 620.f, 36.f * TextScale, WithAlpha(White, Blink), 1);
		Label(TEXT("LEFT / RIGHT — team   ENTER start   ESC quit"), 960.f, 880.f, 22.f, Muted, 1, false);
		return;
	}
	if (View.Screen == ESoccerMenuScreen::Main)
	{
		CenterTitle(TEXT("MAIN MENU"));
		const TCHAR* Items[] = { TEXT("PLAY MATCH"), TEXT("TUTORIAL"), TEXT("SETTINGS"), TEXT("QUIT") };
		for (int32 i = 0; i < 4; ++i) { Row(i, 310.f + 72.f * i, Items[i], i == View.MenuIndex); }
		return;
	}
	if (View.Screen == ESoccerMenuScreen::PlaySetup)
	{
		CenterTitle(TEXT("MATCH SETUP"));
		Row(0, 300.f, FString::Printf(TEXT("YOUR TEAM      %s"), View.PendingTeam == ETeam::Cat ? TEXT("CATSTANBUL") : TEXT("DUBLIN DUCKS")), View.MenuIndex == 0);
		Row(1, 372.f, FString::Printf(TEXT("HALF LENGTH    %s"), HalfLabels[FMath::Clamp(View.PendingHalfIndex, 0, 3)]), View.MenuIndex == 1);
		Row(2, 444.f, FString::Printf(TEXT("DIFFICULTY     %s"), DiffLabels[FMath::Clamp(View.PendingDifficulty, 0, 2)]), View.MenuIndex == 2);
		Row(3, 516.f, FString::Printf(TEXT("LOCAL 2P       %s"), View.bTwoPlayer ? TEXT("ON") : TEXT("OFF")), View.MenuIndex == 3);
		Row(4, 588.f, FString::Printf(TEXT("PRACTICE       %s"), View.bPractice ? TEXT("ON") : TEXT("OFF")), View.MenuIndex == 4);
		Row(5, 700.f, TEXT("KICK OFF"), View.MenuIndex == 4);
		return;
	}
	if (View.Screen == ESoccerMenuScreen::Pause)
	{
		CenterTitle(TEXT("PAUSED"));
		const TCHAR* Items[] = { TEXT("RESUME"), TEXT("RESTART MATCH"), TEXT("CONTROLS"), TEXT("SETTINGS"), TEXT("QUIT TO DESKTOP") };
		for (int32 i = 0; i < 5; ++i) { Row(i, 300.f + 68.f * i, Items[i], i == View.MenuIndex); }
		return;
	}
	if (View.Screen == ESoccerMenuScreen::PauseControls)
	{
		CenterTitle(TEXT("CONTROLS"));
		float Y = 280.f;
		for (const FString& Line : View.ControlLines)
		{
			Label(Line, 500.f, Y, 28.f * TextScale, Muted, 1);
			Y += 42.f;
		}
		return;
	}
	if (View.Screen == ESoccerMenuScreen::PauseSettings)
	{
		CenterTitle(TEXT("SETTINGS"));
		const FString Cam = View.DefaultCamera == 0 ? TEXT("BEHIND PLAYER") : TEXT("BROADCAST");
		Row(0, 280.f, FString::Printf(TEXT("MASTER VOLUME   %.0f%%"), View.MasterVolume * 100.f), View.SettingsRow == 0);
		Row(1, 340.f, FString::Printf(TEXT("MUSIC           %.0f%%"), View.MusicVolume * 100.f), View.SettingsRow == 1);
		Row(2, 400.f, FString::Printf(TEXT("SFX             %.0f%%"), View.SfxVolume * 100.f), View.SettingsRow == 2);
		Row(3, 460.f, FString::Printf(TEXT("GRAPHICS        %d"), View.GraphicsQuality), View.SettingsRow == 3);
		Row(4, 520.f, FString::Printf(TEXT("CAMERA          %s"), *Cam), View.SettingsRow == 4);
		Row(5, 580.f, FString::Printf(TEXT("HIGH CONTRAST   %s"), View.bHighContrast ? TEXT("ON") : TEXT("OFF")), View.SettingsRow == 5);
		Row(6, 640.f, FString::Printf(TEXT("LARGE TEXT      %s"), View.bLargeText ? TEXT("ON") : TEXT("OFF")), View.SettingsRow == 6);
		Row(7, 720.f, TEXT("REBIND PASS KEY   ENTER"), View.SettingsRow == 7);
		if (View.bRebindWait)
		{
			Label(View.RebindLabel, 960.f, 800.f, 32.f, White, 1);
		}
		return;
	}
	if (View.Screen == ESoccerMenuScreen::TutorialOverlay)
	{
		Slab(240.f, 780.f, 1440.f, 200.f, 30.f, InkTop, Ink);
		static const TCHAR* Steps[] = { TEXT("MOVE with WASD or the left stick"), TEXT("PASS with E / A"), TEXT("SHOOT with Space / B (hold to charge)") };
		const int32 Step = FMath::Clamp(View.TutorialStep, 0, 2);
		Label(TEXT("TUTORIAL"), 960.f, 800.f, 38.f, TeamColor(ETeam::Cat), 1);
		Label(Steps[Step], 960.f, 860.f, 30.f, White, 1);
	}
}
