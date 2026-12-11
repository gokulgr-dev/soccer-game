#include "SoccerFormation.h"

USoccerFormation::USoccerFormation()
{
	// Keeper stands 1.5 m in front of the line (0.015 x 10500 cm).
	Slots = {
		{ EFormationRole::Keeper, 0.015f, 0.f },
		{ EFormationRole::Defender, 0.22f, -0.5f },
		{ EFormationRole::Defender, 0.22f, 0.5f },
		{ EFormationRole::Forward, 0.40f, -0.35f },
		{ EFormationRole::Forward, 0.40f, 0.35f },
	};
}

FVector USoccerFormation::SlotToWorld(const FFormationSlot& Slot, ETeam Team, float PitchHalfLength, float PitchHalfWidth, float Z)
{
	const float Sign = Team == ETeam::Cat ? 1.f : -1.f;
	return FVector(Sign * (-PitchHalfLength + Slot.Depth * 2.f * PitchHalfLength), Sign * Slot.Lane * PitchHalfWidth, Z);
}
