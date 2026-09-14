#pragma once

#include "CoreMinimal.h"
#include "Math/RotationMatrix.h"

/** Pure selection math, shared by the target selector and its automation tests. */
namespace RPGLockOnMath
{

inline float AcquisitionScore(float Distance, float AngleDegrees, float MaxDistance, float MaxAngleDegrees,
	float DistanceWeight = 0.35f, float AngleWeight = 0.65f)
{
	const float NormalizedDistance = FMath::Max(0.f, Distance) / FMath::Max(1.f, MaxDistance);
	const float NormalizedAngle = FMath::Abs(AngleDegrees) / FMath::Max(1.f, MaxAngleDegrees);
	return FMath::Max(0.f, DistanceWeight) * FMath::Square(NormalizedDistance)
		+ FMath::Max(0.f, AngleWeight) * FMath::Square(NormalizedAngle);
}

/** Positive angles are to the right of the view. Pitch does not flip the horizontal switch direction. */
inline float SignedViewAngle(const FVector& ToTarget, const FRotator& ViewRotation)
{
	const FRotationMatrix ViewMatrix(ViewRotation);
	return FMath::RadiansToDegrees(FMath::Atan2(
		FVector::DotProduct(ToTarget, ViewMatrix.GetUnitAxis(EAxis::Y)),
		FVector::DotProduct(ToTarget, ViewMatrix.GetUnitAxis(EAxis::X))));
}

inline bool IsInSwitchDirection(float CurrentAngle, float CandidateAngle, float Direction, float MinimumSeparation)
{
	if (FMath::IsNearlyZero(Direction))
	{
		return false;
	}
	const float DeltaAngle = FMath::FindDeltaAngleDegrees(CurrentAngle, CandidateAngle);
	return DeltaAngle * FMath::Sign(Direction) >= FMath::Max(0.1f, MinimumSeparation);
}

}
