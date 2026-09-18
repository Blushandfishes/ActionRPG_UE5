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
				AddSample(0.f, 0.f, DeltaTime, Window);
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
		if (MouseX * HorizontalTravel < 0.f && FMath::Abs(MouseX) >= QuietThreshold)
		{
			ResetWindow();
		}
		// Opposite vertical movements must not cancel each other and manufacture horizontal dominance.
		AddSample(MouseX, FMath::Abs(MouseY), DeltaTime, Window);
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
	struct FSample
	{
		float Duration;
		float Horizontal;
		float Vertical;
	};

	void AddSample(float Horizontal, float Vertical, float Duration, float Window)
	{
		Samples.Add({Duration, Horizontal, Vertical});
		WindowElapsed += Duration;
		HorizontalTravel += Horizontal;
		VerticalTravel += Vertical;
		// Keep a sliding time window. Trimming a fractional oldest sample avoids reducing the
		// effective 150 ms window to 133 ms at 30 FPS (and changing the flick sensitivity).
		while (Samples.Num() > 0 && WindowElapsed > Window)
		{
			FSample& Oldest = Samples[0];
			const float TrimDuration = FMath::Min(WindowElapsed - Window, Oldest.Duration);
			const float TrimFraction = TrimDuration / Oldest.Duration;
			HorizontalTravel -= Oldest.Horizontal * TrimFraction;
			VerticalTravel -= Oldest.Vertical * TrimFraction;
			WindowElapsed -= TrimDuration;
			if (TrimDuration >= Oldest.Duration)
			{
				Samples.RemoveAt(0, 1, EAllowShrinking::No);
			}
			else
			{
				Oldest.Duration -= TrimDuration;
				Oldest.Horizontal *= 1.f - TrimFraction;
				Oldest.Vertical *= 1.f - TrimFraction;
			}
		}
	}

	void ResetWindow()
	{
		Samples.Reset();
		WindowElapsed = 0.f;
		HorizontalTravel = 0.f;
		VerticalTravel = 0.f;
	}

	bool bArmed = true;
	float QuietTime = 0.f;
	float WindowElapsed = 0.f;
	float HorizontalTravel = 0.f;
	float VerticalTravel = 0.f;
	TArray<FSample, TInlineAllocator<32>> Samples;
};
