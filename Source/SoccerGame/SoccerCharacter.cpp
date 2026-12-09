#include "SoccerCharacter.h"

float ASoccerCharacter::PlaySoccerMontage(UAnimMontage* Montage, float PlayRate, FName Section)
{
	// shortcut: no queueing or priority; a new montage interrupts the current one. Upgrade when combat (SEN-112) needs layering.
	return Montage ? PlayAnimMontage(Montage, PlayRate, Section) : 0.f;
}
