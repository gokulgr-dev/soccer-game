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

/** How far off his line a man may strike a shot: degrees, one standard deviation, sideways and up alike. The parts add up. */
USTRUCT(BlueprintType)
struct FShotError
{
	GENERATED_BODY()

	/** Always there, also standing free. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer|Ball", meta = (ClampMin = "0"))
	float Calm = 0.8f;

	/** Added at full charge, by the square: half power costs a quarter of it. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer|Ball", meta = (ClampMin = "0"))
	float Power = 1.6f;

	/** Added at a full sprint. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer|Ball", meta = (ClampMin = "0"))
	float Run = 0.8f;

	/** Added when he shoots square across his run. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer|Ball", meta = (ClampMin = "0"))
	float Across = 2.f;

	/** Added with an opponent on him. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer|Ball", meta = (ClampMin = "0"))
	float Pressure = 2.2f;

	/** An opponent this near (cm) is on him; beyond the second distance he is no bother. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer|Ball")
	FVector2f PressureRange = FVector2f(90.f, 250.f);

	/** On the whole sum. 0 = every shot goes exactly where it is aimed. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Soccer|Ball", meta = (ClampMin = "0"))
	float Scale = 1.f;

	/** Charge and RunShare (of sprint speed) 0..1; RunWay and ShotWay are directions; FoeDist is to the nearest opponent (cm). */
	float Degrees(float Charge, float RunShare, const FVector& RunWay, const FVector& ShotWay, float FoeDist) const;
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
