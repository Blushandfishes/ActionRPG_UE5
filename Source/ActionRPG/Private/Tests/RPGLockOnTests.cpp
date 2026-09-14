#include "Targeting/RPGLockOnMath.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRPGLockAcquisitionScoreTest, "ActionRPG.LockOn.Selection.ScorePolicy",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRPGLockAcquisitionScoreTest::RunTest(const FString& Parameters)
{
	using namespace RPGLockOnMath;
	TestEqual(TEXT("A centred target at the player has zero penalty"), AcquisitionScore(0.f, 0.f, 1800.f, 85.f), 0.f);
	TestTrue(TEXT("The furthest candidate at the cone edge has unit penalty"),
		FMath::IsNearlyEqual(AcquisitionScore(1800.f, 85.f, 1800.f, 85.f), 1.f));
	TestTrue(TEXT("On-axis targets prefer the nearer enemy"),
		AcquisitionScore(400.f, 0.f, 1800.f, 85.f) < AcquisitionScore(1200.f, 0.f, 1800.f, 85.f));
	TestTrue(TEXT("A centred 900 cm enemy wins over a 300 cm enemy near the view edge"),
		AcquisitionScore(900.f, 5.f, 1800.f, 85.f) < AcquisitionScore(300.f, 70.f, 1800.f, 85.f));
	TestEqual(TEXT("Left and right have the same acquisition preference"),
		AcquisitionScore(500.f, -30.f, 1800.f, 85.f), AcquisitionScore(500.f, 30.f, 1800.f, 85.f));
	TestTrue(TEXT("Runtime zero tuning values cannot cause a NaN or division by zero"),
		FMath::IsFinite(AcquisitionScore(1.f, 1.f, 0.f, 0.f)));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRPGLockSwitchDirectionTest, "ActionRPG.LockOn.Selection.DirectionalSwitch",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRPGLockSwitchDirectionTest::RunTest(const FString& Parameters)
{
	using namespace RPGLockOnMath;
	TestTrue(TEXT("Positive direction selects a candidate to the right"), IsInSwitchDirection(0.f, 15.f, 1.f, 3.f));
	TestFalse(TEXT("Right gesture cannot select a left candidate"), IsInSwitchDirection(0.f, -15.f, 1.f, 3.f));
	TestTrue(TEXT("Negative direction selects a candidate to the left"), IsInSwitchDirection(0.f, -15.f, -1.f, 3.f));
	TestFalse(TEXT("Nearly superimposed enemies cannot oscillate on small gestures"), IsInSwitchDirection(0.f, 2.f, 1.f, 3.f));
	TestFalse(TEXT("A zero gesture never switches"), IsInSwitchDirection(0.f, 15.f, 0.f, 3.f));
	TestTrue(TEXT("Yaw wrap uses the short arc"), IsInSwitchDirection(179.f, -176.f, 1.f, 3.f));
	TestTrue(TEXT("An enemy on camera right produces a positive view angle"), SignedViewAngle(FVector(100.f, 50.f, 0.f), FRotator::ZeroRotator) > 0.f);
	TestTrue(TEXT("World yaw does not reverse camera-relative direction"), SignedViewAngle(FVector(-50.f, 100.f, 0.f), FRotator(0.f, 90.f, 0.f)) > 0.f);
	return true;
}
#endif
