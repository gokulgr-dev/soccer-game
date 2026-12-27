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
#include "Engine/Font.h"
#include "EngineUtils.h"
#include "RenderResource.h"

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
	if (GS->CatsScore > LastCats)
	{
		CatScoreFlash = GoalTime = Now;
		GoalTeam = ETeam::Cat;
	}
	if (GS->DucksScore > LastDucks)
	{
		DuckScoreFlash = GoalTime = Now;
		GoalTeam = ETeam::Duck;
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
	const ASoccerGameMode* Mode = GetWorld()->GetAuthGameMode<ASoccerGameMode>();
	const ASoccerPlayerController* Viewer = Cast<ASoccerPlayerController>(GetOwningPlayerController());
	if ((!Mode || !Mode->IsCelebrating()) && !(Viewer && Viewer->IsCardViewOn())) // a goal and a card are watched, not played
	{
		DrawMinimap();
		DrawControlledMarker(Now);
		DrawBars();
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
		Slab(BX, BY, BW, 7.f, 0.f, FLinearColor(0.f, 0.f, 0.f, 0.55f), FLinearColor(0.f, 0.f, 0.f, 0.55f));
		Slab(BX, BY, BW * Share, 7.f, 0.f, CatCol, Scaled(CatCol, 0.7f));
		Slab(BX + BW * Share, BY, BW * (1.f - Share), 7.f, 0.f, DuckCol, Scaled(DuckCol, 0.7f));
		Label(FString::Printf(TEXT("%d%%"), FMath::RoundToInt(Share * 100.f)), BX - 14.f, BY - 6.f, 18.f, White, 2);
		Label(FString::Printf(TEXT("%d%%"), 100 - FMath::RoundToInt(Share * 100.f)), BX + BW + 14.f, BY - 6.f, 18.f, White, 0);
		Label(TEXT("POSSESSION"), 960.f, BY + 9.f, 13.f, Muted, 1, false);
	}
}

// ---------------------------------------------------------------- minimap

void ASoccerHUD::DrawMinimap()
{
	const ASoccerGameState* GS = GetWorld()->GetGameState<ASoccerGameState>();
	const float DH = Canvas->ClipY / S;
	constexpr float PW = 264.f, PH = PW * (2.f * SoccerPitch::HalfWidth) / (2.f * SoccerPitch::HalfLength);
	constexpr float Pad = 10.f;
	const float X0 = 40.f, Y0 = DH - 40.f - PH - 2.f * Pad;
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

void ASoccerHUD::DrawControlledMarker(float Now)
{
	const ASoccerPlayerController* PC = Cast<ASoccerPlayerController>(GetOwningPlayerController());
	const ASoccerCharacter* Me = PC ? Cast<ASoccerCharacter>(PC->GetPawn()) : nullptr;
	if (!Me)
	{
		return;
	}
	// A small open chevron over the man the switch button would give you.
	if (const ASoccerCharacter* Next = PC->GetSwitchTarget())
	{
		const FVector At = Canvas->Project(Next->GetActorLocation() + FVector(0.f, 0.f, 125.f));
		if (At.Z > 0.f)
		{
			const float NX = (At.X - OffX) / S, NY = At.Y / S;
			const FLinearColor Dark(0.f, 0.f, 0.f, 0.55f), Light = WithAlpha(White, 0.9f);
			Quad(FVector2D(NX - 17.f, NY - 25.f), FVector2D(NX + 17.f, NY - 25.f), FVector2D(NX, NY + 3.f), FVector2D(NX, NY + 3.f), Dark, Dark, Dark, Dark);
			Quad(FVector2D(NX - 13.f, NY - 22.f), FVector2D(NX, NY - 12.f), FVector2D(NX, NY - 2.f), FVector2D(NX, NY - 2.f), Light, Light, Light, Light);
			Quad(FVector2D(NX + 13.f, NY - 22.f), FVector2D(NX, NY - 12.f), FVector2D(NX, NY - 2.f), FVector2D(NX, NY - 2.f), Light, Light, Light, Light);
		}
	}
	const FVector Screen = Canvas->Project(Me->GetActorLocation() + FVector(0.f, 0.f, 135.f));
	if (Screen.Z <= 0.f)
	{
		return;
	}
	const float Bob = FMath::Sin(Now * 5.f) * 5.f;
	const float X = (Screen.X - OffX) / S, Y = Screen.Y / S - 6.f + Bob;
	const FLinearColor Col = TeamColor(Me->Team);
	// white outline triangle, then the team-coloured chevron on top
	Quad(FVector2D(X - 24.f, Y - 40.f), FVector2D(X + 24.f, Y - 40.f), FVector2D(X, Y + 4.f), FVector2D(X, Y + 4.f), White, White, White, White);
	Quad(FVector2D(X - 19.f, Y - 36.f), FVector2D(X + 19.f, Y - 36.f), FVector2D(X, Y - 3.f), FVector2D(X, Y - 3.f), Col, Col, Col, Col);
	Slab(X - 28.f, Y - 68.f, 56.f, 22.f, 6.f, FLinearColor(0.f, 0.f, 0.f, 0.7f), FLinearColor(0.f, 0.f, 0.f, 0.7f));
	Label(TEXT("YOU"), X + 3.f, Y - 67.f, 17.f, Col, 1, false);
}

// ---------------------------------------------------------------- bottom-centre bars: sprint and shot power

void ASoccerHUD::DrawBars()
{
	const ASoccerPlayerController* PC = Cast<ASoccerPlayerController>(GetOwningPlayerController());
	const ASoccerCharacter* Me = PC ? Cast<ASoccerCharacter>(PC->GetPawn()) : nullptr;
	if (!Me)
	{
		return;
	}
	const float DH = Canvas->ClipY / S;
	const float Now = GetWorld()->GetTimeSeconds();
	const FLinearColor Col = TeamColor(Me->Team);

	// Sprint
	const float Stamina = FMath::Clamp(Me->Stamina / FMath::Max(Me->MaxStamina, 1.f), 0.f, 1.f);
	const bool bLow = Stamina < 0.25f;
	const float Alpha = Stamina > 0.98f && !Me->IsSprinting() ? 0.45f : 1.f;
	constexpr float W = 360.f, H = 14.f;
	const float X = 960.f - W * 0.5f, Y = DH - 62.f;
	FLinearColor Fill = bLow ? FMath::Lerp(FLinearColor(1.f, 0.55f, 0.1f), FLinearColor(1.f, 0.2f, 0.15f), 0.5f + 0.5f * FMath::Sin(Now * 10.f)) : Col;
	Slab(X - 3.f, Y - 3.f, W + 6.f, H + 6.f, 8.f, FLinearColor(0.f, 0.f, 0.f, 0.6f * Alpha), FLinearColor(0.f, 0.f, 0.f, 0.6f * Alpha));
	Slab(X, Y, W * Stamina, H, 8.f, WithAlpha(Fill, Alpha), WithAlpha(Scaled(Fill, 0.6f), Alpha));
	Slab(X, Y, W * Stamina, 4.f, 8.f, FLinearColor(1.f, 1.f, 1.f, 0.35f * Alpha), FLinearColor(1.f, 1.f, 1.f, 0.f));
	Label(TEXT("SPRINT"), X + 4.f, Y - 25.f, 16.f, WithAlpha(Muted, Alpha), 0, false);
	if (bLow)
	{
		Label(TEXT("LOW"), X + W + 10.f, Y - 5.f, 16.f, FLinearColor(1.f, 0.4f, 0.2f), 0, false);
	}

	// Shot power: ticks fill from yellow to red while Shoot is held
	const float Charge = PC->GetShootCharge();
	if (Charge > 0.f)
	{
		constexpr float PW = 460.f, PH = 22.f;
		const float PX = 960.f - PW * 0.5f, PY = Y - 70.f;
		Slab(PX - 4.f, PY - 4.f, PW + 8.f, PH + 8.f, 10.f, FLinearColor(0.f, 0.f, 0.f, 0.7f), FLinearColor(0.f, 0.f, 0.f, 0.7f));
		constexpr int32 Ticks = 24;
		for (int32 i = 0; i < Ticks; ++i)
		{
			const float F = (i + 0.5f) / Ticks;
			if (F <= Charge)
			{
				const FLinearColor C = FLinearColor::LerpUsingHSV(FLinearColor(1.f, 0.9f, 0.1f), FLinearColor(1.f, 0.12f, 0.08f), F);
				Slab(PX + PW / Ticks * i + 1.f, PY, PW / Ticks - 3.f, PH, 10.f, C, Scaled(C, 0.65f));
			}
		}
		Label(TEXT("SHOT POWER"), 960.f, PY - 28.f, 17.f, White, 1);
	}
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
		Slab(800.f, 150.f, 320.f, 46.f, 12.f, Ink, Ink);
		Slab(800.f, 192.f, 320.f, 4.f, 1.f, Col, Col);
		Label(TEXT("FREE KICK"), 966.f, 158.f, 28.f, White, 1, false);
		const ASoccerPlayerController* PC = Cast<ASoccerPlayerController>(GetOwningPlayerController());
		if (PC && GM->SetPiece->IsHumanAiming())
		{
			const float Y = Canvas->ClipY / S - 190.f;
			auto Keys = [PC](const UInputAction* Action)
			{
				return FString::Printf(TEXT("%s / %s"), *ASoccerPlayerController::GetPromptLabel(PC->MappingContext, Action, false).ToString().ToUpper(),
					*ASoccerPlayerController::GetPromptLabel(PC->MappingContext, Action, true).ToString());
			};
			const TPair<FString, const TCHAR*> Prompts[] = { { TEXT("A D / STICK"), TEXT("Aim") }, { Keys(PC->ShootAction), TEXT("Hold to shoot") }, { Keys(PC->PassAction), TEXT("Pass") } };
			for (int32 i = 0; i < UE_ARRAY_COUNT(Prompts); ++i)
			{
				const float X = 960.f + (i - 1) * 270.f;
				Slab(X - 125.f, Y - 12.f, 250.f, 66.f, 10.f, Ink, Ink);
				Label(Prompts[i].Key, X, Y - 6.f, 26.f, Col, 1, false);
				Label(Prompts[i].Value, X, Y + 24.f, 22.f, White, 1, false);
			}
		}
		return;
	}
	const float In = EaseOut((Now - PhaseSince) / 0.25f);
	const float Pulse = 0.75f + 0.25f * FMath::Sin(Now * 8.f);
	const FLinearColor Warn(1.f, 0.78f, 0.1f);
	Slab(960.f - 230.f * In, 150.f, 460.f * In, 46.f, 12.f, WithAlpha(Warn, 0.95f * Pulse), WithAlpha(Scaled(Warn, 0.6f), 0.95f * Pulse));
	if (In > 0.9f)
	{
		Label(TEXT("FOUL  -  PLAY STOPPED"), 966.f, 158.f, 28.f, FLinearColor(0.08f, 0.06f, 0.0f), 1, false);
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
	const float X = 60.f - (1.f - In) * 700.f, Y = DH - 190.f;
	Slab(X, Y, GoalPanelWidth, 88.f, 24.f, WithAlpha(Scaled(Col, 1.05f), 0.97f), WithAlpha(Scaled(Col, 0.55f), 0.97f));
	Slab(X, Y, GoalPanelWidth, 4.f, 24.f, FLinearColor(1.f, 1.f, 1.f, 0.6f), FLinearColor(1.f, 1.f, 1.f, 0.1f));
	Label(TEXT("GOAL!"), X + 40.f, Y + 6.f, 78.f, White, 0);
	Slab(X - 14.f, Y + 92.f, GoalPanelWidth, 40.f, 11.f, InkTop, Ink);
	const FString Who = GoalTeam == ETeam::Cat ? TEXT("CATSTANBUL") : TEXT("DUBLIN DUCKS");
	Label(FString::Printf(TEXT("%s   %d - %d"), *Who, GS->CatsScore, GS->DucksScore), X + 26.f, Y + 99.f, 26.f, White, 0);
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
		Slab(60.f, 150.f, 220.f, 50.f, 14.f, WithAlpha(Scaled(Col, 1.05f), 0.95f), WithAlpha(Scaled(Col, 0.55f), 0.95f));
		Label(TEXT("REPLAY"), 172.f, 159.f, 32.f, White, 1);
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
