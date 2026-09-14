#include "Dodge/RPGDodgeConfig.h"

bool URPGDodgeConfig::IsValidTiming() const
{
	return FMath::IsFinite(Duration) && Duration >= 0.1f && InvulnerableStart >= 0.f
		&& InvulnerableStart < PerfectEnd && PerfectEnd <= InvulnerableEnd
		&& InvulnerableEnd <= MeleeCancelTime && MeleeCancelTime <= DodgeCancelTime
		&& DodgeCancelTime <= Duration && TravelDuration > 0.f && TravelDuration <= Duration
		&& Distance >= 0.f && FMath::IsFinite(Distance) && InputBuffer >= 0.f && InputBuffer <= 0.3f
		&& CounterDuration >= 0.f && FMath::IsFinite(CounterDuration)
		&& CounterMultiplier >= 1.f && FMath::IsFinite(CounterMultiplier);
}

float URPGDodgeConfig::TravelFraction(float Time) const
{
	const float T = FMath::Clamp(Time / FMath::Max(0.05f, TravelDuration), 0.f, 1.f);
	return T * (2.f - T);
}
