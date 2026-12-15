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
	FullTime,
	/** A foul has stopped play: whistle, referee, card, free kick (SEN-113). Frozen like every phase but Playing. Appended last so existing values keep their numbers. */
	Stoppage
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

/** The four stands around the pitch. East (+X) and West (-X) are behind the goals, North (+Y) and South (-Y) run along the touchlines. */
UENUM(BlueprintType)
enum class EStand : uint8
{
	North,
	South,
	East,
	West
};
ENUM_RANGE_BY_FIRST_AND_LAST(EStand, EStand::North, EStand::West);

UENUM(BlueprintType)
enum class ECrowdMood : uint8
{
	Idle,
	Cheer,
	Boo,
	Taunted
};
