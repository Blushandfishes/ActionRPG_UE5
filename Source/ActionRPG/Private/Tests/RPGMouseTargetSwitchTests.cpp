#include "Targeting/RPGMouseTargetSwitchGesture.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRPGMouseSwitchFrameRateTest, "ActionRPG.LockOn.Mouse.FrameRateIndependentIntent",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRPGMouseSwitchFrameRateTest::RunTest(const FString& Parameters)
{
	for (const int32 FPS : {30, 60, 120})
	{
		const float Step = 1.f / FPS;
		for (const float Direction : {-1.f, 1.f})
		{
			FRPGMouseTargetSwitchGesture Fast, Slow, Vertical, ShakingVertical;
			int32 FastAttempts = 0, SlowAttempts = 0, VerticalAttempts = 0, ShakingAttempts = 0;
			for (int32 Frame = 0; Frame < FPS; ++Frame)
			{
				const float Attempt = Fast.Update(Direction * 300.f * Step, 100.f * Step, Step);
				if (Attempt != 0.f)
				{
					++FastAttempts;
					TestEqual(TEXT("Accepted flick retains its direction"), Attempt, Direction);
				}
				SlowAttempts += Slow.Update(Direction * 100.f * Step, 0.f, Step) != 0.f;
				VerticalAttempts += Vertical.Update(Direction * 300.f * Step, 400.f * Step, Step) != 0.f;
				ShakingAttempts += ShakingVertical.Update(Direction * 300.f * Step,
					(Frame % 2 == 0 ? 400.f : -400.f) * Step, Step) != 0.f;
			}
			TestEqual(FString::Printf(TEXT("%d FPS: deliberate flick only attempts once until pause"), FPS), FastAttempts, 1);
			TestEqual(FString::Printf(TEXT("%d FPS: slow horizontal movement never builds stale displacement"), FPS), SlowAttempts, 0);
			TestEqual(FString::Printf(TEXT("%d FPS: vertical gesture never switches"), FPS), VerticalAttempts, 0);
			TestEqual(FString::Printf(TEXT("%d FPS: opposite Y deltas cannot manufacture dominance"), FPS), ShakingAttempts, 0);
			for (const float Speed : {159.f, 160.f, 170.f, 180.f})
			{
				FRPGMouseTargetSwitchGesture Boundary;
				int32 Attempts = 0;
				for (int32 Frame = 0; Frame < FPS; ++Frame)
				{
					const float Attempt = Boundary.Update(Direction * Speed * Step, 0.f, Step);
					if (Attempt != 0.f)
					{
						++Attempts;
						TestEqual(TEXT("A threshold-speed flick retains its direction"), Attempt, Direction);
					}
				}
				TestEqual(FString::Printf(TEXT("%d FPS: %.0f units/s respects the full 150 ms window"), FPS, Speed),
					Attempts, Speed >= 160.f ? 1 : 0);
			}
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRPGMouseSwitchWindowTest, "ActionRPG.LockOn.Mouse.WindowAndReversal",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRPGMouseSwitchWindowTest::RunTest(const FString& Parameters)
{
	FRPGMouseTargetSwitchGesture Gesture;
	TestEqual(TEXT("First short displacement is not enough"), Gesture.Update(15.f, 0.f, 0.1f), 0.f);
	TestEqual(TEXT("Only the expired half of the oldest sample is discarded"), Gesture.Update(15.f, 0.f, 0.1f), 0.f);
	TestEqual(TEXT("Recent movement completes the sliding 150 ms window"), Gesture.Update(9.f, 0.f, 0.05f), 1.f);
	Gesture.Reset();
	TestEqual(TEXT("First fraction of a boundary-speed gesture is below threshold"), Gesture.Update(16.f, 0.f, 0.1f), 0.f);
	TestEqual(TEXT("The retained 50 ms plus a fresh 100 ms reaches exactly 24 units"), Gesture.Update(16.f, 0.f, 0.1f), 1.f);
	Gesture.Reset();
	TestEqual(TEXT("Build initial rightward movement"), Gesture.Update(20.f, 0.f, 0.04f), 0.f);
	TestEqual(TEXT("Reversal starts a fresh left gesture"), Gesture.Update(-20.f, 0.f, 0.04f), 0.f);
	TestEqual(TEXT("Left displacement is independent of the original rightward movement"), Gesture.Update(-4.f, 0.f, 0.02f), -1.f);
	Gesture.Reset();
	Gesture.Update(20.f, 0.f, 0.03f);
	Gesture.Update(0.f, 0.f, 0.14f);
	TestEqual(TEXT("A sub-rearm pause still ages the unfinished gesture"), Gesture.Update(4.f, 0.f, 0.01f), 0.f);
	Gesture.Reset();
	TestEqual(TEXT("A large hitch cannot attribute old movement to a short flick"), Gesture.Update(100.f, 0.f, 0.2f), 0.f);
	TestEqual(TEXT("An ordinary fresh sample works after the hitch"), Gesture.Update(24.f, 0.f, 0.02f), 1.f);
	Gesture.Reset();
	TestEqual(TEXT("Movement exactly at the 1.5 ratio is accepted"), Gesture.Update(24.f, 16.f, 0.1f), 1.f);
	Gesture.Reset();
	TestEqual(TEXT("A diagonal below the horizontal ratio is rejected"), Gesture.Update(24.f, 17.f, 0.1f), 0.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRPGMouseSwitchRearmTest, "ActionRPG.LockOn.Mouse.QuietRearmAndSensitivity",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRPGMouseSwitchRearmTest::RunTest(const FString& Parameters)
{
	FRPGMouseTargetSwitchGesture Gesture;
	TestEqual(TEXT("First gesture produces an attempt"), Gesture.Update(24.f, 0.f, 0.02f), 1.f);
	// Target selection may fail or be on cooldown; the recognizer must still consume the gesture.
	TestEqual(TEXT("A second frame cannot retry even if the target search failed"), Gesture.Update(100.f, 0.f, 0.02f), 0.f);
	for (int32 Frame = 0; Frame < 12; ++Frame) { Gesture.Update(0.f, 3.f, 1.f / 60.f); }
	TestEqual(TEXT("Vertical movement does not count as a mouse pause"), Gesture.Update(24.f, 0.f, 0.02f), 0.f);
	Gesture.Update(0.f, 0.f, 0.15f);
	TestEqual(TEXT("150 ms is shorter than the required rearm pause"), Gesture.Update(24.f, 0.f, 0.02f), 0.f);
	Gesture.Update(0.f, 0.f, 0.16f);
	TestEqual(TEXT("160 ms quiet on both axes allows a new gesture"), Gesture.Update(-24.f, 0.f, 0.02f), -1.f);
	Gesture.Reset();
	TestEqual(TEXT("Adjusted sensitivity threshold is honored"), Gesture.Update(12.f, 0.f, 0.02f, 12.f), 1.f);
	Gesture.Reset();
	TestEqual(TEXT("Twelve units do not pass ordinary sensitivity"), Gesture.Update(12.f, 0.f, 0.02f), 0.f);
	for (const int32 FPS : {30, 60, 120})
	{
		Gesture.Reset();
		Gesture.Update(24.f, 0.f, 1.f / FPS);
		for (int32 Frame = 0; Frame < FPS; ++Frame)
		{
			// At 120 FPS these are sub-0.5 deltas: a fixed per-frame dead zone would falsely rearm.
			Gesture.Update(40.f / FPS, 0.f, 1.f / FPS);
		}
		TestEqual(FString::Printf(TEXT("%d FPS: ongoing same-speed movement never rearms"), FPS),
			Gesture.Update(24.f, 0.f, 1.f / FPS), 0.f);
		for (int32 Frame = 0; Frame < FMath::CeilToInt(0.16f * FPS); ++Frame)
		{
			Gesture.Update(0.f, 0.f, 1.f / FPS);
		}
		TestEqual(FString::Printf(TEXT("%d FPS: quiet rearm uses elapsed time"), FPS),
			Gesture.Update(24.f, 0.f, 1.f / FPS), 1.f);
	}
	return true;
}
#endif
