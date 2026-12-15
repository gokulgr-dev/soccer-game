#include "Rules/SoccerFoulComponent.h"
#include "SoccerCharacter.h"
#include "SoccerGameMode.h"
#include "SoccerGameState.h"
#include "UObject/ConstructorHelpers.h"

DEFINE_LOG_CATEGORY_STATIC(LogSoccerFoul, Log, All);

USoccerFoulComponent::USoccerFoulComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	static ConstructorHelpers::FObjectFinderOptional<USoccerFoulRules> Asset(TEXT("/Game/Gameplay/Rules/DA_FoulRules"));
	Rules = Asset.Get(); // missing asset: the class defaults apply
}

FFoulVerdict USoccerFoulComponent::ReportTackle(ASoccerCharacter* Attacker, ASoccerCharacter* Victim, bool bTouchedBallFirst, bool bFromBehind, bool bAggressive, bool bStomp)
{
	ASoccerGameMode* Mode = Cast<ASoccerGameMode>(GetOwner());
	const ASoccerGameState* GS = Mode ? Mode->GetGameState<ASoccerGameState>() : nullptr;
	if (!Attacker || !GS || GS->MatchPhase != EMatchPhase::Playing || Attacker->bIsReferee || (Victim && Victim->bIsReferee))
	{
		return FFoulVerdict();
	}
	FTackleReport Report;
	Report.bTouchedBallFirst = bTouchedBallFirst;
	Report.bFromBehind = bFromBehind;
	Report.bAggressive = bAggressive;
	Report.bStomp = bStomp;
	if (Mode->IsInFoulGrace() && !bTouchedBallFirst && !bAggressive && !bStomp)
	{
		UE_LOG(LogSoccerFoul, Display, TEXT("Foul check: %s on %s inside the restart grace, not called"), *Attacker->GetName(), Victim ? *Victim->GetName() : TEXT("nobody"));
		return FFoulVerdict();
	}
	const FFoulVerdict Verdict = GetRules().Judge(Report, Attacker->CardState);
	UE_LOG(LogSoccerFoul, Display, TEXT("Foul check: %s on %s ball-first=%d behind=%d aggressive=%d stomp=%d -> foul=%d card=%d"),
		*Attacker->GetName(), Victim ? *Victim->GetName() : TEXT("nobody"), bTouchedBallFirst, bFromBehind, bAggressive, bStomp,
		Verdict.bFoul, static_cast<int32>(Verdict.Card));
	if (!Verdict.bFoul)
	{
		return Verdict;
	}
	FFoulCall Call;
	Call.Offender = Attacker;
	Call.Victim = Victim;
	Call.Spot = USoccerFoulRules::ComputeFreeKickSpot(Victim ? Victim->GetActorLocation() : Attacker->GetActorLocation());
	Call.FouledTeam = Victim ? Victim->Team : ASoccerGameMode::OtherTeam(Attacker->Team);
	Call.Card = Verdict.Card;
	Mode->BeginFoulStoppage(Call);
	return Verdict;
}
