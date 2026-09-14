#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Engine/LocalPlayer.h"
#include "AIController.h"
#include "Components/BoxComponent.h"
#include "Components/CapsuleComponent.h"
#include "RPGCharacterBase.h"
#include "RPGPlayerControllerBase.h"
#include "Abilities/RPGAttributeSet.h"
#include "Targeting/RPGTargetLockComponent.h"
#include "Targeting/RPGCombatFacingComponent.h"
#include "Targeting/RPGLockOnCameraComponent.h"
#include "Targeting/RPGMeleeAssistComponent.h"

namespace RPGLockWorldTest
{
struct FFixture
{
	UWorld* World;
	ARPGPlayerControllerBase* Controller;
	ARPGCharacterBase* Player;
	FFixture()
	{
		const UWorld::InitializationValues Values = UWorld::InitializationValues().AllowAudioPlayback(false).CreatePhysicsScene(true)
			.RequiresHitProxies(false).CreateNavigation(false).CreateAISystem(false).ShouldSimulatePhysics(false).SetTransactional(false);
		World = UWorld::CreateWorld(EWorldType::Game, false, NAME_None, nullptr, true, ERHIFeatureLevel::Num, &Values);
		GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
		Controller = World->SpawnActor<ARPGPlayerControllerBase>();
		// UE 5.8 identifies standalone local controllers through their ULocalPlayer.
		Controller->Player = NewObject<ULocalPlayer>(GEngine);
		Player = SpawnCharacter(FVector(0, 0, 100));
		Controller->Possess(Player);
		Controller->SetViewTarget(Player);
		Controller->SetControlRotation(FRotator::ZeroRotator);
	}
	~FFixture()
	{
		World->DestroyWorld(false);
		GEngine->DestroyWorldContext(World);
	}
	ARPGCharacterBase* SpawnCharacter(FVector Location)
	{
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		ARPGCharacterBase* Character = World->SpawnActor<ARPGCharacterBase>(Location, FRotator::ZeroRotator, Params);
		// This fixture intentionally has no BeginPlay; initialize GAS's default attribute subobjects explicitly.
		if (!Character->GetAbilitySystemComponent()->HasBeenInitialized())
		{
			Character->GetAbilitySystemComponent()->InitializeComponent();
		}
		Character->GetAbilitySystemComponent()->SetNumericAttributeBase(URPGAttributeSet::GetMaxHealthAttribute(), 100.f);
		Character->GetAbilitySystemComponent()->SetNumericAttributeBase(URPGAttributeSet::GetHealthAttribute(), 100.f);
		return Character;
	}
	ARPGCharacterBase* Enemy(FVector Location)
	{
		ARPGCharacterBase* Result = SpawnCharacter(Location);
		World->SpawnActor<AAIController>()->Possess(Result);
		return Result;
	}
	void Health(ARPGCharacterBase* Character, float Value)
	{
		Character->GetAbilitySystemComponent()->SetNumericAttributeBase(URPGAttributeSet::GetHealthAttribute(), Value);
	}
};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRPGLockRetentionTest, "ActionRPG.LockOn.World.RetentionAndReplacement",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRPGLockRetentionTest::RunTest(const FString& Parameters)
{
	RPGLockWorldTest::FFixture F;
	ARPGCharacterBase* Centre = F.Enemy(FVector(650, 0, 100));
	ARPGCharacterBase* Right = F.Enemy(FVector(500, 350, 100));
	URPGTargetLockComponent* Lock = F.Player->TargetLock;
	TestTrue(TEXT("Fixture owns a local player controller"), F.Controller->IsLocalController());
	TestTrue(TEXT("Live hostile fixture is eligible"), Lock->IsTargetEligible(Centre));
	TestTrue(TEXT("Acquires an enemy"), Lock->ToggleLock());
	TestEqual(TEXT("Screen centre beats a closer side target"), Lock->GetTarget(), static_cast<AActor*>(Centre));
	Centre->SetActorLocation(FVector(1900, 0, 100));
	Lock->UpdateTarget(0.016f);
	TestEqual(TEXT("Retention distance hysteresis holds current target"), Lock->GetTarget(), static_cast<AActor*>(Centre));
	Centre->Destroy();
	Lock->UpdateTarget(0.016f);
	TestEqual(TEXT("Destroyed weak target is replaced"), Lock->GetTarget(), static_cast<AActor*>(Right));
	Right->bCanBeTargetLocked = false;
	Lock->UpdateTarget(0.016f);
	TestFalse(TEXT("Untargetable last enemy clears lock"), Lock->IsLockedOn());
	Right->bCanBeTargetLocked = true;
	Lock->ToggleLock();
	F.Health(Right, 0);
	Lock->UpdateTarget(0.016f);
	TestFalse(TEXT("Death clears lock without another enemy"), Lock->IsLockedOn());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRPGLockOcclusionTest, "ActionRPG.LockOn.World.OcclusionAndSwitchCooldown",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRPGLockOcclusionTest::RunTest(const FString& Parameters)
{
	RPGLockWorldTest::FFixture F;
	ARPGCharacterBase* Centre = F.Enemy(FVector(650, 0, 100));
	ARPGCharacterBase* Right = F.Enemy(FVector(650, 400, 100));
	URPGTargetLockComponent* Lock = F.Player->TargetLock;
	Lock->ToggleLock();
	Lock->UpdateTarget(0.4f);
	TestTrue(TEXT("Switch right selects screen neighbour"), Lock->SwitchTarget(1));
	TestEqual(TEXT("Right target"), Lock->GetTarget(), static_cast<AActor*>(Right));
	TestFalse(TEXT("Immediate reverse switch is rejected"), Lock->SwitchTarget(-1));
	Lock->UpdateTarget(0.4f);
	TestTrue(TEXT("Reverse switch after cooldown succeeds"), Lock->SwitchTarget(-1));
	Right->bCanBeTargetLocked = false;
	AActor* Wall = F.World->SpawnActor<AActor>();
	UBoxComponent* Box = NewObject<UBoxComponent>(Wall);
	Wall->SetRootComponent(Box);
	Box->SetBoxExtent(FVector(20, 800, 400));
	Box->SetCollisionProfileName(TEXT("BlockAll"));
	Box->RegisterComponent();
	Wall->SetActorLocation(FVector(325, 0, 100));
	TestFalse(TEXT("Wall fully occludes all target sample points"), Lock->HasLineOfSight(Centre));
	Lock->UpdateTarget(0.11f);
	TestTrue(TEXT("Brief occlusion is tolerated"), Lock->IsLockedOn());
	Lock->UpdateTarget(0.7f);
	TestFalse(TEXT("Long occlusion releases lock"), Lock->IsLockedOn());
	TestFalse(TEXT("Cannot acquire through wall"), Lock->ToggleLock());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRPGLockMeleeSafetyTest, "ActionRPG.LockOn.World.FacingAndMeleeSafety",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRPGLockMeleeSafetyTest::RunTest(const FString& Parameters)
{
	RPGLockWorldTest::FFixture F;
	ARPGCharacterBase* Enemy = F.Enemy(FVector(190, 0, 100));
	F.Player->TargetLock->ToggleLock();
	F.Player->CombatFacing->BeginLock();
	F.Player->SetActorRotation(FRotator(0, 180, 0));
	F.Player->CombatFacing->UpdateFacing(Enemy, 0.016f);
	const float Turn = FMath::Abs(FMath::FindDeltaAngleDegrees(180.f, F.Player->GetActorRotation().Yaw));
	TestTrue(TEXT("No instant 180 turn"), Turn > 0 && Turn <= 7.f);
	F.Player->SetActorRotation(FRotator(0, 70, 0));
	F.Player->GetCharacterMovement()->SetMovementMode(MOVE_Walking);
	F.Player->MeleeAssist->BeginAttack(Enemy);
	const FVector Before = F.Player->GetActorLocation();
	F.Player->MeleeAssist->UpdateAssist(0.016f);
	TestTrue(TEXT("Large initial angle does not produce a lunge"), Before.Equals(F.Player->GetActorLocation(), 0.01f));
	F.Player->MeleeAssist->EndAttack();
	F.Player->SetActorRotation(FRotator::ZeroRotator);
	F.Player->MeleeAssist->BeginAttack(Enemy);
	UCharacterMovementComponent* Movement = F.Player->GetCharacterMovement();
	if (!TestTrue(TEXT("An eligible attack installs the root motion filter"), Movement->ProcessRootMotionPostConvertToWorld.IsBound()))
	{
		return false;
	}
	const FTransform RootMotion(FRotator(0, 90, 0), FVector(1000, 0, 0));
	const FTransform Filtered = Movement->ProcessRootMotionPostConvertToWorld.Execute(RootMotion, Movement, 0.016f);
	const float Gap = 190.f - F.Player->GetCapsuleComponent()->GetScaledCapsuleRadius()
		- Enemy->GetCapsuleComponent()->GetScaledCapsuleRadius() - F.Player->MeleeAssist->CapsuleSafetyGap;
	TestTrue(TEXT("Root motion cannot pass through enemy capsule"), Filtered.GetTranslation().X <= Gap + 0.01f);
	TestTrue(TEXT("Startup facing has one rotation owner"), Filtered.GetRotation().Equals(FQuat::Identity));
	const uint64 OldSerial = F.Player->MeleeAssist->GetAttackSerial();
	F.Player->MeleeAssist->BeginAttack(Enemy);
	F.Player->MeleeAssist->NotifyAttackMontageEnded(OldSerial);
	TestTrue(TEXT("An old task cannot end a newer attack"), F.Player->MeleeAssist->IsAssisting());
	const uint64 Serial = F.Player->MeleeAssist->GetAttackSerial();
	F.Player->MeleeAssist->NotifyAttackBlendingOut(Serial);
	TestFalse(TEXT("Blend-out disables windup assistance"), F.Player->MeleeAssist->IsAssisting());
	TestTrue(TEXT("Blend-out retains collision protection"), F.Player->MeleeAssist->IsAttackActive());
	F.Player->MeleeAssist->NotifyAttackMontageEnded(Serial);
	const FTransform Tail = Movement->ProcessRootMotionPostConvertToWorld.Execute(RootMotion, Movement, 0.016f);
	TestTrue(TEXT("Extracted root motion in the ending frame remains bounded"), Tail.GetTranslation().X <= Gap + 0.01f);
	F.Player->MeleeAssist->EndAttack();
	const FTransform Released = Movement->ProcessRootMotionPostConvertToWorld.Execute(RootMotion, Movement, 0.016f);
	TestTrue(TEXT("Unlocked root motion is preserved"), Released.Equals(RootMotion));
	F.Player->CombatFacing->EndLock();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRPGLockCameraTest, "ActionRPG.LockOn.World.CameraRateAndNearStability",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRPGLockCameraTest::RunTest(const FString& Parameters)
{
	RPGLockWorldTest::FFixture F;
	ARPGCharacterBase* Enemy = F.Enemy(FVector(-650, 0, 100));
	URPGLockOnCameraComponent* Camera = F.Player->LockOnCamera;
	Camera->BeginLock(F.Controller);
	Camera->UpdateCamera(F.Controller, Enemy, F.Player->TargetLock->GetTargetPoint(Enemy), 0.016f);
	const float Turn = FMath::Abs(F.Controller->GetControlRotation().Yaw);
	TestTrue(TEXT("Acquisition cannot snap 180 degrees"), Turn > 0 && Turn <= 2.41f);
	Camera->UpdateCamera(F.Controller, Enemy, F.Player->TargetLock->GetTargetPoint(Enemy), 1.f);
	TestTrue(TEXT("A long frame still has a bounded camera step"),
		FMath::Abs(F.Controller->GetControlRotation().Yaw) <= Turn + 7.51f);
	Enemy->SetActorLocation(F.Player->GetActorLocation() + FVector(1, 1, 0));
	const double BeforeYaw = F.Controller->GetControlRotation().Yaw;
	Camera->UpdateCamera(F.Controller, Enemy, F.Player->TargetLock->GetTargetPoint(Enemy), 0.016f);
	TestEqual(TEXT("Near-overlap freezes camera yaw"), F.Controller->GetControlRotation().Yaw, BeforeYaw);
	Camera->EndLock();
	return true;
}
#endif
