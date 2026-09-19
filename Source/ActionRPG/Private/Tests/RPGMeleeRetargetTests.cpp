#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
#include "Misc/AutomationTest.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/Engine.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "Abilities/RPGAttributeSet.h"
#include "RPGCharacterBase.h"
#include "RPGPlayerControllerBase.h"
#include "Targeting/RPGMeleeAssistComponent.h"
#include "Targeting/RPGTargetLockComponent.h"

/** Only installs the synthetic montage/initial lock; assertions exercise the production switch and section paths. */
struct FRPGMeleeRetargetTestAccess
{
	static void SetTarget(URPGTargetLockComponent* Lock, AActor* Target) { Lock->SetTarget(Target); }
	static void BindMontage(URPGMeleeAssistComponent* Assist, FAnimMontageInstance* Instance)
	{
		Assist->MontageInstanceID = Instance->GetInstanceID();
		Assist->LastMontageSection = Instance->GetCurrentSection();
		Assist->LastMontagePosition = Instance->GetPosition();
		Assist->AssistedSections.Add(Instance->GetCurrentSection());
	}
	static AActor* Pending(const URPGMeleeAssistComponent* Assist) { return Assist->PendingComboTarget.Get(); }
	static void UseBudget(URPGMeleeAssistComponent* Assist, float Used) { Assist->ExtraDisplacementUsed = Used; }
	static float UsedBudget(const URPGMeleeAssistComponent* Assist) { return Assist->ExtraDisplacementUsed; }
	static bool TranslationEligible(const URPGMeleeAssistComponent* Assist) { return Assist->bTranslationEligibleAtStart; }
};

namespace RPGMeleeRetargetTest
{
	struct FFixture
	{
		UWorld* World = nullptr;
		ARPGPlayerControllerBase* Controller = nullptr;
		ARPGCharacterBase* Player = nullptr;
		ARPGCharacterBase* A = nullptr;
		ARPGCharacterBase* B = nullptr;
		ARPGCharacterBase* C = nullptr;
		UAnimInstance* Anim = nullptr;
		UAnimMontage* Montage = nullptr;
		FAnimMontageInstance* Instance = nullptr;

		ARPGCharacterBase* SpawnCharacter(const FVector& Position)
		{
			FActorSpawnParameters Params;
			Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			ARPGCharacterBase* Character = World->SpawnActor<ARPGCharacterBase>(Position, FRotator::ZeroRotator, Params);
			UAbilitySystemComponent* ASC = Character->GetAbilitySystemComponent();
			if (!ASC->HasBeenInitialized()) { ASC->InitializeComponent(); }
			ASC->InitAbilityActorInfo(Character, Character);
			ASC->SetNumericAttributeBase(URPGAttributeSet::GetMaxHealthAttribute(), 100.f);
			ASC->SetNumericAttributeBase(URPGAttributeSet::GetHealthAttribute(), 100.f);
			return Character;
		}

		FFixture()
		{
			const UWorld::InitializationValues Values = UWorld::InitializationValues().AllowAudioPlayback(false)
				.CreatePhysicsScene(true).RequiresHitProxies(false).CreateNavigation(false).CreateAISystem(false)
				.ShouldSimulatePhysics(false).SetTransactional(false);
			World = UWorld::CreateWorld(EWorldType::Game, false, NAME_None, nullptr, true, ERHIFeatureLevel::Num, &Values);
			GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
			Controller = World->SpawnActor<ARPGPlayerControllerBase>();
			Controller->Player = NewObject<ULocalPlayer>(GEngine);
			Player = SpawnCharacter(FVector(0, 0, 100));
			Controller->Possess(Player);
			Controller->SetViewTarget(Player);
			Controller->SetControlRotation(FRotator::ZeroRotator);
			A = SpawnCharacter(FVector(180, -60, 100));
			B = SpawnCharacter(FVector(180, 0, 100));
			C = SpawnCharacter(FVector(180, 120, 100));
			Player->GetCharacterMovement()->SetMovementMode(MOVE_Walking);
			Player->TargetLock->SwitchCooldown = 0.f;
			FRPGMeleeRetargetTestAccess::SetTarget(Player->TargetLock, A);

			// No content assets or animation graph are required: use actual montage section lookup with
			// deterministic positions, while this fixture supplies the anim instance's ownership list.
			Anim = NewObject<UAnimInstance>(Player->GetMesh());
			Player->GetMesh()->AnimScriptInstance = Anim;
			Montage = NewObject<UAnimMontage>(GetTransientPackage());
			UAnimCompositeBase* Composite = Montage;
			Composite->SetCompositeLength(4.f);
			Montage->AddAnimCompositeSection(TEXT("Combo1"), 0.f);
			Montage->AddAnimCompositeSection(TEXT("Combo2"), 1.f);
			Montage->AddAnimCompositeSection(TEXT("Combo3"), 2.f);
			Montage->AddAnimCompositeSection(TEXT("End"), 3.f);
			Instance = new FAnimMontageInstance(Anim);
			Instance->Initialize(Montage);
			Instance->Play(1.f);
			Anim->MontageInstances.Add(Instance);
			Player->MeleeAssist->BeginAttack(A, Montage);
			FRPGMeleeRetargetTestAccess::BindMontage(Player->MeleeAssist, Instance);
		}

		~FFixture()
		{
			Player->MeleeAssist->EndAttack();
			Anim->MontageInstances.Remove(Instance);
			delete Instance;
			Player->GetMesh()->AnimScriptInstance = nullptr;
			World->DestroyWorld(false);
			GEngine->DestroyWorldContext(World);
		}
		URPGMeleeAssistComponent* Assist() const { return Player->MeleeAssist; }
		URPGTargetLockComponent* Lock() const { return Player->TargetLock; }
		void EnterSection(float Position)
		{
			Instance->SetPosition(Position);
			Assist()->UpdateAssist(0.f);
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRPGMeleeRetargetManualTest, "ActionRPG.LockOn.Combo.ManualSwitchAndLastChoice",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRPGMeleeRetargetManualTest::RunTest(const FString& Parameters)
{
	RPGMeleeRetargetTest::FFixture F;
	TestTrue(TEXT("Fixture starts a live locked attack"), F.Assist()->IsAttackActive());
	FRPGMeleeRetargetTestAccess::UseBudget(F.Assist(), 20.f);
	TestTrue(TEXT("Right switch chooses the immediate neighbour"), F.Lock()->SwitchTarget(1.f));
	TestEqual(TEXT("Camera lock changes immediately"), F.Lock()->GetTarget(), static_cast<AActor*>(F.B));
	TestEqual(TEXT("Current swing retains its original target"), F.Assist()->GetAttackTarget(), static_cast<AActor*>(F.A));
	TestEqual(TEXT("Switch does not refill current swing displacement"), FRPGMeleeRetargetTestAccess::UsedBudget(F.Assist()), 20.f);
	TestTrue(TEXT("A second successful manual switch can replace the choice"), F.Lock()->SwitchTarget(1.f));
	TestEqual(TEXT("Only the latest successful target is pending"), FRPGMeleeRetargetTestAccess::Pending(F.Assist()), static_cast<AActor*>(F.C));
	TestFalse(TEXT("An edge switch with no candidate fails"), F.Lock()->SwitchTarget(1.f));
	TestEqual(TEXT("Failed switches preserve the latest valid choice"), FRPGMeleeRetargetTestAccess::Pending(F.Assist()), static_cast<AActor*>(F.C));
	F.EnterSection(0.5f);
	TestEqual(TEXT("Moving within a section cannot redirect its swing"), F.Assist()->GetAttackTarget(), static_cast<AActor*>(F.A));
	F.EnterSection(1.05f);
	TestEqual(TEXT("Entering the next section applies the latest choice"), F.Assist()->GetAttackTarget(), static_cast<AActor*>(F.C));
	TestNull(TEXT("Section entry consumes the choice exactly once"), FRPGMeleeRetargetTestAccess::Pending(F.Assist()));
	TestEqual(TEXT("Existing next-section displacement allowance starts fresh"), FRPGMeleeRetargetTestAccess::UsedBudget(F.Assist()), 0.f);
	TestFalse(TEXT("Large retarget angle still disallows translation"), FRPGMeleeRetargetTestAccess::TranslationEligible(F.Assist()));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRPGMeleeRetargetSectionOrderTest, "ActionRPG.LockOn.Combo.SectionBeforeNewInput",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRPGMeleeRetargetSectionOrderTest::RunTest(const FString& Parameters)
{
	RPGMeleeRetargetTest::FFixture F;
	TestTrue(TEXT("First manual choice is accepted"), F.Lock()->SwitchTarget(1.f));
	// Animation evaluated the section before controller input, but UpdateAssist has not run yet.
	F.Instance->SetPosition(1.05f);
	TestTrue(TEXT("Second manual choice is accepted after animation advanced"), F.Lock()->SwitchTarget(1.f));
	TestEqual(TEXT("Already entered section uses the preceding choice"), F.Assist()->GetAttackTarget(), static_cast<AActor*>(F.B));
	TestEqual(TEXT("New input remains pending for a future section"), FRPGMeleeRetargetTestAccess::Pending(F.Assist()), static_cast<AActor*>(F.C));
	F.EnterSection(1.2f);
	TestEqual(TEXT("Later controller update cannot rewrite the same swing"), F.Assist()->GetAttackTarget(), static_cast<AActor*>(F.B));
	F.EnterSection(2.05f);
	TestEqual(TEXT("Next actual section consumes the new input"), F.Assist()->GetAttackTarget(), static_cast<AActor*>(F.C));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRPGMeleeRetargetRepeatedSectionTest, "ActionRPG.LockOn.Combo.RepeatedSectionKeepsMovementBudget",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRPGMeleeRetargetRepeatedSectionTest::RunTest(const FString& Parameters)
{
	RPGMeleeRetargetTest::FFixture F;
	F.EnterSection(1.05f);
	FRPGMeleeRetargetTestAccess::UseBudget(F.Assist(), 20.f);
	TestTrue(TEXT("Manual choice can be queued before a repeated section"), F.Lock()->SwitchTarget(1.f));
	F.EnterSection(0.05f);
	TestEqual(TEXT("Returning to a visited section adopts the manual target"), F.Assist()->GetAttackTarget(), static_cast<AActor*>(F.B));
	TestTrue(TEXT("Repeated section opens a facing window for the manual choice"), F.Assist()->IsAssisting());
	TestTrue(TEXT("Repeated section exposes active facing speed"), F.Assist()->GetFacingSpeed() > 0.f);
	TestNull(TEXT("Repeated section consumes the queued choice"), FRPGMeleeRetargetTestAccess::Pending(F.Assist()));
	TestEqual(TEXT("Repeated section preserves spent displacement"), FRPGMeleeRetargetTestAccess::UsedBudget(F.Assist()), 20.f);
	TestFalse(TEXT("Repeated section cannot add another lunge"), FRPGMeleeRetargetTestAccess::TranslationEligible(F.Assist()));
	F.EnterSection(0.8f);
	TestTrue(TEXT("Another manual choice is accepted before a same-section loop"), F.Lock()->SwitchTarget(1.f));
	F.EnterSection(0.05f);
	TestEqual(TEXT("Same-section timeline wrap consumes the next choice"), F.Assist()->GetAttackTarget(), static_cast<AActor*>(F.C));
	TestTrue(TEXT("Same-section loop opens a facing window"), F.Assist()->IsAssisting());
	TestNull(TEXT("Same-section loop clears its consumed choice"), FRPGMeleeRetargetTestAccess::Pending(F.Assist()));
	TestEqual(TEXT("Same-section loop also preserves displacement budget"), FRPGMeleeRetargetTestAccess::UsedBudget(F.Assist()), 20.f);
	TestFalse(TEXT("Same-section loop also prevents an added lunge"), FRPGMeleeRetargetTestAccess::TranslationEligible(F.Assist()));
	F.Assist()->UpdateAssist(F.Assist()->WindupDuration + 0.01f);
	TestFalse(TEXT("Repeated evaluation cannot reopen the consumed facing window"), F.Assist()->IsAssisting());
	F.EnterSection(0.1f);
	TestFalse(TEXT("Forward progress within the loop cannot reconsume manual intent"), F.Assist()->IsAssisting());
	TestEqual(TEXT("Further evaluation preserves spent displacement"), FRPGMeleeRetargetTestAccess::UsedBudget(F.Assist()), 20.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRPGMeleeRetargetDeathTest, "ActionRPG.LockOn.Combo.TargetDeathAndAutomaticReplacement",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRPGMeleeRetargetDeathTest::RunTest(const FString& Parameters)
{
	{
		RPGMeleeRetargetTest::FFixture F;
		TestTrue(TEXT("Manual target selected before original target dies"), F.Lock()->SwitchTarget(1.f));
		F.A->GetAbilitySystemComponent()->SetNumericAttributeBase(URPGAttributeSet::GetHealthAttribute(), 0.f);
		F.Assist()->UpdateAssist(0.f);
		TestNull(TEXT("Dead original target stops receiving steering"), F.Assist()->GetAttackTarget());
		TestTrue(TEXT("Target death preserves the live montage's tracking"), F.Assist()->IsAttackActive());
		F.EnterSection(1.05f);
		TestEqual(TEXT("Pending manual target still receives the next strike"), F.Assist()->GetAttackTarget(), static_cast<AActor*>(F.B));
	}
	{
		RPGMeleeRetargetTest::FFixture F;
		F.A->GetAbilitySystemComponent()->SetNumericAttributeBase(URPGAttributeSet::GetHealthAttribute(), 0.f);
		F.Lock()->UpdateTarget(0.f);
		TestTrue(TEXT("Death causes automatic lock replacement"), F.Lock()->GetTarget() != F.A && F.Lock()->IsLockedOn());
		TestNull(TEXT("Automatic replacement is not a manual attack command"), FRPGMeleeRetargetTestAccess::Pending(F.Assist()));
		F.EnterSection(1.05f);
		TestNull(TEXT("Next section does not acquire automatic replacement"), F.Assist()->GetAttackTarget());
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRPGMeleeRetargetCleanupTest, "ActionRPG.LockOn.Combo.InvalidChoiceAndLifecycleCleanup",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRPGMeleeRetargetCleanupTest::RunTest(const FString& Parameters)
{
	{
		RPGMeleeRetargetTest::FFixture F;
		TestTrue(TEXT("Pending manual choice created"), F.Lock()->SwitchTarget(1.f));
		F.B->GetAbilitySystemComponent()->SetNumericAttributeBase(URPGAttributeSet::GetHealthAttribute(), 0.f);
		F.EnterSection(1.05f);
		TestEqual(TEXT("Invalid pending choice cannot redirect the swing"), F.Assist()->GetAttackTarget(), static_cast<AActor*>(F.A));
		TestNull(TEXT("Invalid pending identity is discarded"), FRPGMeleeRetargetTestAccess::Pending(F.Assist()));
	}
	{
		RPGMeleeRetargetTest::FFixture F;
		TestTrue(TEXT("Choice staged before blend-out"), F.Lock()->SwitchTarget(1.f));
		F.Assist()->NotifyAttackBlendingOut(F.Assist()->GetAttackSerial());
		TestNull(TEXT("Blend-out discards pending input"), FRPGMeleeRetargetTestAccess::Pending(F.Assist()));
		F.EnterSection(1.05f);
		TestEqual(TEXT("Blending animation cannot begin another assisted strike"), F.Assist()->GetAttackTarget(), static_cast<AActor*>(F.A));
	}
	{
		RPGMeleeRetargetTest::FFixture F;
		TestTrue(TEXT("Choice staged before unlocking"), F.Lock()->SwitchTarget(1.f));
		F.Lock()->ClearLock();
		TestFalse(TEXT("Unlock ends assistance"), F.Assist()->IsAttackActive());
		TestNull(TEXT("Unlock discards pending choice"), FRPGMeleeRetargetTestAccess::Pending(F.Assist()));
	}
	return true;
}
#endif
