#pragma once

#include "CoreMinimal.h"

/** Consumes frame mouse deltas and returns one signed switch attempt per deliberate horizontal flick. */
struct FRPGMouseTargetSwitchGesture
{
	void Reset()
	{
		bArmed = true;
		QuietTime = 0.f;
		ResetWindow();
	}

	float Update(float MouseX, float MouseY, float DeltaTime, float Threshold = 24.f,
		float Window = 0.15f, float HorizontalRatio = 1.5f, float RearmTime = 0.16f)
	{
		if (!FMath::IsFinite(DeltaTime) || DeltaTime <= 0.f
			|| !FMath::IsFinite(MouseX) || !FMath::IsFinite(MouseY))
		{
			ResetWindow();
			QuietTime = 0.f;
			return 0.f;
		}
		Window = FMath::Max(0.05f, Window);
		// Equivalent to the old 0.5-unit dead zone at 60 FPS, without a per-frame sensitivity change.
		const float QuietThreshold = 30.f * DeltaTime;
		const bool bQuiet = FMath::Abs(MouseX) < QuietThreshold && FMath::Abs(MouseY) < QuietThreshold;
		if (bQuiet)
		{
			QuietTime += DeltaTime;
			if (QuietTime + KINDA_SMALL_NUMBER >= FMath::Max(0.05f, RearmTime))
			{
				bArmed = true;
				ResetWindow();
			}
			else if (WindowElapsed > 0.f)
			{
				WindowElapsed += DeltaTime;
				if (WindowElapsed > Window + KINDA_SMALL_NUMBER) { ResetWindow(); }
			}
			return 0.f;
		}
		QuietTime = 0.f;
		if (!bArmed) { return 0.f; }
		// A frame spanning the entire window cannot establish when its movement occurred.
		if (DeltaTime > Window + KINDA_SMALL_NUMBER)
		{
			ResetWindow();
			return 0.f;
		}
		if (WindowElapsed + DeltaTime > Window + KINDA_SMALL_NUMBER
			|| (MouseX * HorizontalTravel < 0.f && FMath::Abs(MouseX) >= QuietThreshold))
		{
			ResetWindow();
		}
		WindowElapsed += DeltaTime;
		HorizontalTravel += MouseX;
		// Opposite vertical movements must not cancel each other and manufacture horizontal dominance.
		VerticalTravel += FMath::Abs(MouseY);
		if (FMath::Abs(HorizontalTravel) + KINDA_SMALL_NUMBER >= FMath::Max(1.f, Threshold)
			&& FMath::Abs(HorizontalTravel) + KINDA_SMALL_NUMBER >= VerticalTravel * FMath::Max(1.f, HorizontalRatio))
		{
			const float Direction = FMath::Sign(HorizontalTravel);
			// Consume before the target search: even a failed/cooldown-blocked search is one attempt.
			bArmed = false;
			ResetWindow();
			return Direction;
		}
		return 0.f;
	}

private:
	void ResetWindow()
	{
		WindowElapsed = 0.f;
		HorizontalTravel = 0.f;
		VerticalTravel = 0.f;
	}

	bool bArmed = true;
	float QuietTime = 0.f;
	float WindowElapsed = 0.f;
	float HorizontalTravel = 0.f;
	float VerticalTravel = 0.f;
};
