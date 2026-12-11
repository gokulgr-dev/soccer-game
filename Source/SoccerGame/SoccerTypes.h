#pragma once

#include "CoreMinimal.h"
#include "SoccerTypes.generated.h"

UENUM(BlueprintType)
enum class ETeam : uint8
{
	Cat,
	Duck
};

UENUM(BlueprintType)
enum class EFormationRole : uint8
{
	Keeper,
	Defender,
	Forward
};

UENUM(BlueprintType)
enum class ECardType : uint8
{
	None,
	Yellow,
	Red
};

UENUM(BlueprintType)
enum class EMatchPhase : uint8
{
	Kickoff,
	Playing,
	HalfTime,
	FullTime
};

UENUM(BlueprintType)
enum class EMatchEvent : uint8
{
	Goal,
	Foul,
	Card,
	Kickoff,
	Whistle,
	BigHit,
	Taunt
};
ENUM_RANGE_BY_FIRST_AND_LAST(EMatchEvent, EMatchEvent::Goal, EMatchEvent::Taunt);
