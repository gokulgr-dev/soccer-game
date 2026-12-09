#include "SoccerGameState.h"
#include "SoccerCharacter.h"
#include "Kismet/GameplayStatics.h"

void ASoccerGameState::AddGoal(ETeam Team)
{
	(Team == ETeam::Cat ? CatsScore : DucksScore)++;
	OnScoreChanged.Broadcast(CatsScore, DucksScore);
}

void ASoccerGameState::SetMatchTime(float SecondsLeft)
{
	MatchTime = FMath::Max(0.f, SecondsLeft);
	OnMatchTimeChanged.Broadcast(MatchTime);
}

void ASoccerGameState::SetMatchPhase(EMatchPhase Phase)
{
	MatchPhase = Phase;
	OnMatchPhaseChanged.Broadcast(Phase);
}

void ASoccerGameState::ShowCard(ASoccerCharacter* Player, ECardType Card)
{
	if (!Player || Card == ECardType::None)
	{
		return;
	}
	Player->CardState = Card;
	OnCardShown.Broadcast(Player, Card);
	OnMatchEvent.Broadcast(EMatchEvent::Card, Player->GetActorLocation());
}

void ASoccerGameState::FireDebugEvents()
{
	UE_LOG(LogTemp, Display, TEXT("SoccerDebugEvents: firing every GameState event once"));
	OnScoreChanged.Broadcast(CatsScore, DucksScore);
	OnMatchTimeChanged.Broadcast(MatchTime);
	OnMatchPhaseChanged.Broadcast(MatchPhase);

	// Prefers a real SoccerCharacter; with none in the level, listeners get a null Player.
	ASoccerCharacter* AnyPlayer = Cast<ASoccerCharacter>(UGameplayStatics::GetActorOfClass(this, ASoccerCharacter::StaticClass()));
	OnCardShown.Broadcast(AnyPlayer, ECardType::Yellow);

	for (EMatchEvent Event : TEnumRange<EMatchEvent>())
	{
		OnMatchEvent.Broadcast(Event, FVector::ZeroVector);
	}
}
