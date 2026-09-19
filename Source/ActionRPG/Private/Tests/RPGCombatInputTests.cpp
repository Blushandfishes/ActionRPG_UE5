#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Engine/Engine.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "GameplayEffect.h"
#include "Abilities/RPGAttributeSet.h"
#include "Combat/RPGCombatInputComponent.h"
#include "RPGCharacterBase.h"
#include "RPGPlayerControllerBase.h"

/** Supplies pending weapon identities and elapsed deadlines without loading a player Blueprint. */
struct FRPGCombatInputTestAccess
{
	static bool IsHeld(const URPGCombatInputComponent* Input) { return Input->bMeleeHeld; }
	static bool HasContext(const URPGCombatInputComponent* Input) { return Input->HasValidContext(); }
	static double MeleeDeadline(const URPGCombatInputComponent* Input) { return Input->MeleeExpires; }
	static void MeleeRemaining(URPGCombatInputComponent* Input, double Seconds) { Input->MeleeExpires = Input->Now() + Seconds; }
	static void WeaponRemaining(URPGCombatInputComponent* Input, double Seconds) { Input->WeaponExpires = Input->Now() + Seconds; }
	static void StageWeapon(URPGCombatInputComponent* Input, AActor* Weapon, int32 Index = 1)
	{
		Input->PendingWeapon = Weapon;
		Input->PendingWeaponIndex = Index;
		Input->WeaponExpires = Input->Now() + Input->WeaponBufferDuration;
	}
	static bool HasStoredWeapon(const URPGCombatInputComponent* Input)
	{
		return Input->PendingWeaponIndex != INDEX_NONE || Input->PendingWeapon.IsValid() || Input->WeaponExpires >= 0.;
	}
};

namespace RPGCombatInputTest
{
	struct FFixture
	{
		UWorld* World = nullptr;
		ARPGPlayerControllerBase* Controller = nullptr;
		ARPGCharacterBase* Player = nullptr;
		AActor* Weapon = nullptr;
		FFixture()
		{
			const UWorld::InitializationValues Values = UWorld::InitializationValues().AllowAudioPlayback(false)
				.CreatePhysicsScene(true).RequiresHitProxies(false).CreateNavigation(false).CreateAISystem(false)
				.ShouldSimulatePhysics(false).SetTransactional(false);
			World = UWorld::CreateWorld(EWorldType::Game, false, NAME_None, nullptr, true, ERHIFeatureLevel::Num, &Values);
			GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
			Controller = World->SpawnActor<ARPGPlayerControllerBase>();
			Controller->Player = NewObject<ULocalPlayer>(GEngine);
			// This isolated world has not initialized actors, so the controller's usual
			// PostInitializeComponents camera setup has not run. SetViewTarget needs it.
			if (!Controller->PlayerCameraManager) { Controller->SpawnPlayerCameraManager(); }
			FActorSpawnParameters Params;
			Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			Player = World->SpawnActor<ARPGCharacterBase>(FVector(0, 0, 100), FRotator::ZeroRotator, Params);
			UAbilitySystemComponent* ASC = Player->GetAbilitySystemComponent();
			if (!ASC->HasBeenInitialized()) { ASC->InitializeComponent(); }
			ASC->InitAbilityActorInfo(Player, Player);
			ASC->SetNumericAttributeBase(URPGAttributeSet::GetMaxHealthAttribute(), 100.f);
			ASC->SetNumericAttributeBase(URPGAttributeSet::GetHealthAttribute(), 100.f);
			Controller->Possess(Player);
			Controller->SetViewTarget(Player);
			Weapon = World->SpawnActor<AActor>();
		}
		~FFixture()
		{
			World->DestroyWorld(false);
			GEngine->DestroyWorldContext(World);
		}
		URPGCombatInputComponent* Input() const { return Player->CombatInput; }
		bool ValidateContext(FAutomationTestBase& Test) const
		{
			if (Test.TestTrue(TEXT("Fixture is a living possessed local player"), FRPGCombatInputTestAccess::HasContext(Input())))
			{
				return true;
			}
			Test.AddError(FString::Printf(TEXT("Input fixture: authority=%d health=%.1f local=%d pawn=%s view=%s player=%s cursor=%d cinematic=%d paused=%d"),
				Player->HasAuthority(), Player->GetHealth(), Controller->IsLocalController(), *GetNameSafe(Controller->GetPawn()),
				*GetNameSafe(Controller->GetViewTarget()), *GetNameSafe(Player), Controller->bShowMouseCursor,
				Controller->bCinematicMode, World->IsPaused()));
			return false;
		}
		void StageBoth()
		{
			Player->SetCombatMeleeHeld(true);
			FRPGCombatInputTestAccess::StageWeapon(Input(), Weapon);
		}
		void ApplyAttribute(const FGameplayAttribute& Attribute, float Amount)
		{
			UGameplayEffect* Effect = NewObject<UGameplayEffect>(GetTransientPackage());
			Effect->DurationPolicy = EGameplayEffectDurationType::Instant;
			FGameplayModifierInfo& Modifier = Effect->Modifiers.AddDefaulted_GetRef();
			Modifier.Attribute = Attribute;
			Modifier.ModifierOp = EGameplayModOp::Additive;
			Modifier.ModifierMagnitude = FGameplayEffectModifierMagnitude(FScalableFloat(Amount));
			UAbilitySystemComponent* ASC = Player->GetAbilitySystemComponent();
			FGameplayEffectSpec Spec(Effect, ASC->MakeEffectContext(), 1.f);
			ASC->ApplyGameplayEffectSpecToSelf(Spec);
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRPGCombatInputExpiryTest, "ActionRPG.CombatInput.World.TapExpiryAndHeldRelease",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRPGCombatInputExpiryTest::RunTest(const FString& Parameters)
{
	RPGCombatInputTest::FFixture F;
	if (!F.ValidateContext(*this)) { return false; }
	URPGCombatInputComponent* Input = F.Input();
	TestTrue(TEXT("An attack rejected by the native adapter remains available briefly"), F.Player->RequestCombatMelee());
	TestTrue(TEXT("Tap creates a buffered attack"), Input->HasBufferedMelee());
	TestFalse(TEXT("A tap does not enable held repetition"), FRPGCombatInputTestAccess::IsHeld(Input));
	F.Player->SetCombatMeleeHeld(false);
	TestTrue(TEXT("Releasing a quick tap retains the pending input"), Input->HasBufferedMelee());
	FRPGCombatInputTestAccess::MeleeRemaining(Input, 0.001);
	TestTrue(TEXT("Tap is available immediately before its deadline"), Input->HasBufferedMelee());
	FRPGCombatInputTestAccess::MeleeRemaining(Input, 0.);
	TestFalse(TEXT("Exact deadline expires the tap"), Input->HasBufferedMelee());
	Input->UpdateInput(1.f / 30.f);
	TestFalse(TEXT("Expired tap does not enable later repetition"), FRPGCombatInputTestAccess::IsHeld(Input));
	TestTrue(TEXT("A new physical press can replace the expired tap"), F.Player->RequestCombatMelee());
	F.Player->SetCombatMeleeHeld(true);
	const double Deadline = FRPGCombatInputTestAccess::MeleeDeadline(Input);
	F.Player->SetCombatMeleeHeld(true);
	TestEqual(TEXT("Duplicate held notification does not refresh the tap deadline"), FRPGCombatInputTestAccess::MeleeDeadline(Input), Deadline);
	FRPGCombatInputTestAccess::MeleeRemaining(Input, -0.001);
	Input->UpdateInput(1.f / 120.f);
	TestFalse(TEXT("Expired one-shot slot is cleared even while held"), Input->HasBufferedMelee());
	TestTrue(TEXT("Physical hold remains eligible for existing automatic attacks"), FRPGCombatInputTestAccess::IsHeld(Input));
	F.Player->SetCombatMeleeHeld(false);
	Input->UpdateInput(1.f / 60.f);
	TestFalse(TEXT("Releasing the hold cannot create another tap"), Input->HasBufferedMelee());
	TestFalse(TEXT("Releasing the hold stops repetition"), FRPGCombatInputTestAccess::IsHeld(Input));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRPGCombatInputDodgeCleanupTest, "ActionRPG.CombatInput.World.DodgeClearsEarlierAttack",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRPGCombatInputDodgeCleanupTest::RunTest(const FString& Parameters)
{
	RPGCombatInputTest::FFixture F;
	if (!F.ValidateContext(*this)) { return false; }
	URPGCombatInputComponent* Input = F.Input();
	F.StageBoth();
	TestTrue(TEXT("Attack staged before dodge"), Input->HasBufferedMelee());
	TestEqual(TEXT("Final weapon slot staged before dodge"), Input->GetPendingWeaponIndex(), 1);
	Input->NotifyDodgeStarted();
	TestFalse(TEXT("Successful dodge consumes the earlier attack intention"), Input->HasBufferedMelee());
	TestFalse(TEXT("Successful dodge also stops the old held repetition"), FRPGCombatInputTestAccess::IsHeld(Input));
	TestEqual(TEXT("Dodge preserves the final weapon request for a safe completion point"), Input->GetPendingWeaponIndex(), 1);
	F.Player->SetCombatMeleeHeld(true);
	TestTrue(TEXT("A fresh attack press after dodge start is accepted for buffering"), Input->HasBufferedMelee());
	FRPGCombatInputTestAccess::WeaponRemaining(Input, 0.001);
	TestTrue(TEXT("Weapon request is available before its deadline"), Input->HasBufferedWeapon());
	FRPGCombatInputTestAccess::WeaponRemaining(Input, 0.);
	TestEqual(TEXT("Weapon request is unavailable at its deadline"), Input->GetPendingWeaponIndex(), INDEX_NONE);
	Input->UpdateInput(1.f / 60.f);
	TestFalse(TEXT("Expired weapon identity is discarded instead of resurrected later"), FRPGCombatInputTestAccess::HasStoredWeapon(Input));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRPGCombatInputContextCleanupTest, "ActionRPG.CombatInput.World.MenuCinematicAndPossessionCleanup",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRPGCombatInputContextCleanupTest::RunTest(const FString& Parameters)
{
	RPGCombatInputTest::FFixture F;
	if (!F.ValidateContext(*this)) { return false; }
	URPGCombatInputComponent* Input = F.Input();
	const auto CheckCleared = [this, Input](const TCHAR* Reason)
	{
		TestFalse(FString::Printf(TEXT("%s clears tap"), Reason), Input->HasBufferedMelee());
		TestFalse(FString::Printf(TEXT("%s clears held repetition"), Reason), FRPGCombatInputTestAccess::IsHeld(Input));
		TestFalse(FString::Printf(TEXT("%s clears weapon identity"), Reason), FRPGCombatInputTestAccess::HasStoredWeapon(Input));
	};
	F.StageBoth();
	F.Controller->bShowMouseCursor = true;
	Input->UpdateInput(1.f / 60.f);
	CheckCleared(TEXT("Entering mouse UI"));
	TestFalse(TEXT("New attacks are rejected while UI owns the mouse"), F.Player->RequestCombatMelee());
	F.Controller->bShowMouseCursor = false;
	Input->UpdateInput(1.f / 60.f);
	CheckCleared(TEXT("Leaving UI without a new press"));

	F.StageBoth();
	F.Controller->bCinematicMode = true;
	Input->UpdateInput(1.f / 60.f);
	CheckCleared(TEXT("Entering cinematic mode"));
	F.Controller->bCinematicMode = false;

	F.StageBoth();
	F.Controller->SetViewTarget(F.Weapon);
	Input->UpdateInput(1.f / 60.f);
	CheckCleared(TEXT("Changing controlled view target"));
	F.Controller->SetViewTarget(F.Player);

	F.StageBoth();
	F.Controller->UnPossess();
	CheckCleared(TEXT("Unpossessing the character without another update"));
	F.Controller->Possess(F.Player);
	F.Controller->SetViewTarget(F.Player);
	Input->UpdateInput(1.f / 60.f);
	CheckCleared(TEXT("Repossessing without a new press"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRPGCombatInputDamageCleanupTest, "ActionRPG.CombatInput.World.DamageAndDeathCleanup",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRPGCombatInputDamageCleanupTest::RunTest(const FString& Parameters)
{
	RPGCombatInputTest::FFixture F;
	if (!F.ValidateContext(*this)) { return false; }
	URPGCombatInputComponent* Input = F.Input();
	F.StageBoth();
	F.ApplyAttribute(URPGAttributeSet::GetDamageAttribute(), 5.f);
	TestEqual(TEXT("Damage traverses the real attribute callback"), F.Player->GetHealth(), 95.f);
	TestFalse(TEXT("Actual damage immediately clears the queued attack"), Input->HasBufferedMelee());
	TestFalse(TEXT("Actual damage immediately clears held repetition"), FRPGCombatInputTestAccess::IsHeld(Input));
	TestFalse(TEXT("Actual damage immediately clears the queued weapon"), FRPGCombatInputTestAccess::HasStoredWeapon(Input));
	TestTrue(TEXT("Living player may submit a new press after damage"), F.Player->RequestCombatMelee());
	F.StageBoth();
	F.ApplyAttribute(URPGAttributeSet::GetHealthAttribute(), 2.f);
	TestEqual(TEXT("Healing traverses the independent health callback"), F.Player->GetHealth(), 97.f);
	TestTrue(TEXT("Healing preserves the player's pending attack"), Input->HasBufferedMelee());
	TestTrue(TEXT("Healing preserves the player's pending weapon"), Input->HasBufferedWeapon());
	F.ApplyAttribute(URPGAttributeSet::GetHealthAttribute(), -100.f);
	TestEqual(TEXT("Direct health loss reaches zero without HandleDamage"), F.Player->GetHealth(), 0.f);
	TestFalse(TEXT("Death immediately clears the queued attack"), Input->HasBufferedMelee());
	TestFalse(TEXT("Death immediately clears held repetition"), FRPGCombatInputTestAccess::IsHeld(Input));
	TestFalse(TEXT("Death immediately clears the queued weapon"), FRPGCombatInputTestAccess::HasStoredWeapon(Input));
	TestFalse(TEXT("Dead character cannot queue another attack"), F.Player->RequestCombatMelee());
	TestFalse(TEXT("Dead character cannot queue another weapon switch"), F.Player->RequestCombatWeaponSwitch());
	return true;
}
#endif
