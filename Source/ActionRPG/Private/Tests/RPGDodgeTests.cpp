#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Engine/Engine.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "Components/CapsuleComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Abilities/RPGAbilitySystemComponent.h"
#include "Abilities/RPGAttributeSet.h"
#include "Abilities/RPGDamageExecution.h"
#include "Abilities/GameplayAbility.h"
#include "Dodge/RPGDodgeComponent.h"
#include "Dodge/RPGDodgeConfig.h"
#include "RPGBlueprintLibrary.h"
#include "RPGCharacterBase.h"
#include "RPGPlayerControllerBase.h"

/** Only supplies a legal post-activation state/time. All defense, effects, movement and cleanup use production code. */
struct FRPGDodgeTestAccess
{
	static void Start(URPGDodgeComponent* Dodge, float Elapsed = 0.f)
	{
		Dodge->bDodging = true;
		Dodge->bRewardedThisDodge = false;
		Dodge->StartedAt = Dodge->Now() - Elapsed;
		Dodge->TravelElapsed = 0.f;
		Dodge->DodgeDirection = FVector(0.6, 0.8, 0.0);
		Dodge->DodgeController = CastChecked<ARPGCharacterBase>(Dodge->GetOwner())->GetController();
		Dodge->UpdateTags();
	}
	static void At(URPGDodgeComponent* Dodge, float Elapsed)
	{
		Dodge->StartedAt = Dodge->Now() - Elapsed;
		Dodge->UpdateTags();
	}
	static void FinishNaturally(URPGDodgeComponent* Dodge) { Dodge->FinishDodge(false, false); }
	static void ExpireCounter(URPGDodgeComponent* Dodge) { Dodge->CounterUntil = Dodge->Now() - 0.01; Dodge->UpdateTags(); }
	static void BeginLifecycle(URPGDodgeComponent* Dodge)
	{
		Dodge->RegisterAllComponentTickFunctions(true);
		Dodge->BeginPlay();
	}
	static void EndLifecycle(URPGDodgeComponent* Dodge) { Dodge->EndPlay(EEndPlayReason::RemovedFromWorld); }
};

namespace RPGDodgeTest
{
	struct FFixture
	{
		UWorld* World = nullptr;
		ARPGPlayerControllerBase* Controller = nullptr;
		ARPGCharacterBase* Player = nullptr;
		ARPGCharacterBase* Enemy = nullptr;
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
			Enemy = SpawnCharacter(FVector(500, 0, 100));
		}
		~FFixture()
		{
			World->DestroyWorld(false);
			GEngine->DestroyWorldContext(World);
		}
		ARPGCharacterBase* SpawnCharacter(const FVector& Location)
		{
			FActorSpawnParameters Params;
			Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			ARPGCharacterBase* Character = World->SpawnActor<ARPGCharacterBase>(Location, FRotator::ZeroRotator, Params);
			UAbilitySystemComponent* ASC = Character->GetAbilitySystemComponent();
			if (!ASC->HasBeenInitialized()) { ASC->InitializeComponent(); }
			ASC->InitAbilityActorInfo(Character, Character);
			ASC->SetNumericAttributeBase(URPGAttributeSet::GetMaxHealthAttribute(), 100.f);
			ASC->SetNumericAttributeBase(URPGAttributeSet::GetHealthAttribute(), 100.f);
			ASC->SetNumericAttributeBase(URPGAttributeSet::GetMaxManaAttribute(), 100.f);
			ASC->SetNumericAttributeBase(URPGAttributeSet::GetManaAttribute(), 100.f);
			ASC->SetNumericAttributeBase(URPGAttributeSet::GetAttackPowerAttribute(), 1.f);
			ASC->SetNumericAttributeBase(URPGAttributeSet::GetDefensePowerAttribute(), 1.f);
			Character->GetCharacterMovement()->SetMovementMode(MOVE_Walking);
			Character->Dodge->Config = NewObject<URPGDodgeConfig>(Character);
			return Character;
		}
	};

	FGameplayEffectSpecHandle Spec(ARPGCharacterBase* Source, bool bDamageExecution, float HealthDelta = 0.f,
		const UGameplayAbility* Ability = nullptr, const TCHAR* PolicyTag = nullptr)
	{
		UGameplayEffect* Definition = NewObject<UGameplayEffect>(GetTransientPackage());
		Definition->DurationPolicy = EGameplayEffectDurationType::Instant;
		if (bDamageExecution)
		{
			FGameplayEffectExecutionDefinition& Execution = Definition->Executions.AddDefaulted_GetRef();
			Execution.CalculationClass = URPGDamageExecution::StaticClass();
			FGameplayEffectExecutionScopedModifierInfo RawDamage(FGameplayEffectAttributeCaptureDefinition(
				URPGAttributeSet::GetDamageAttribute(), EGameplayEffectAttributeCaptureSource::Source, true));
			RawDamage.ModifierOp = EGameplayModOp::Override;
			RawDamage.ModifierMagnitude = FGameplayEffectModifierMagnitude(FScalableFloat(10.f));
			Execution.CalculationModifiers.Add(RawDamage);
		}
		else if (HealthDelta != 0.f)
		{
			FGameplayModifierInfo& Modifier = Definition->Modifiers.AddDefaulted_GetRef();
			Modifier.Attribute = URPGAttributeSet::GetHealthAttribute();
			Modifier.ModifierOp = EGameplayModOp::Additive;
			Modifier.ModifierMagnitude = FGameplayEffectModifierMagnitude(FScalableFloat(HealthDelta));
		}
		FGameplayEffectContextHandle Context = Source->GetAbilitySystemComponent()->MakeEffectContext();
		if (Ability) { Context.SetAbility(Ability); }
		FGameplayEffectSpecHandle Handle(new FGameplayEffectSpec(Definition, Context, 1.f));
		if (PolicyTag) { Handle.Data->AddDynamicAssetTag(FGameplayTag::RequestGameplayTag(PolicyTag)); }
		return Handle;
	}

	FRPGGameplayEffectContainerSpec Container(ARPGCharacterBase* Target, const FGameplayEffectSpecHandle& Effect,
		FGuid Id = FGuid::NewGuid())
	{
		FRPGGameplayEffectContainerSpec Result;
		Result.AttackId = Id;
		Result.TargetGameplayEffectSpecs.Add(Effect);
		TArray<FHitResult> Hits;
		Hits.Emplace(Target, Target->GetCapsuleComponent(), Target->GetActorLocation(), FVector::UpVector);
		Result.AddTargets(Hits, {});
		return Result;
	}

	void Apply(const FRPGGameplayEffectContainerSpec& Hit) { URPGBlueprintLibrary::ApplyExternalEffectContainerSpec(Hit); }
	bool HasTag(ARPGCharacterBase* Character, const TCHAR* Tag)
	{
		return Character->GetAbilitySystemComponent()->HasMatchingGameplayTag(FGameplayTag::RequestGameplayTag(Tag));
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRPGDodgeTimingTest, "ActionRPG.Dodge.Config.HalfOpenWindows",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRPGDodgeTimingTest::RunTest(const FString& Parameters)
{
	URPGDodgeConfig* Config = NewObject<URPGDodgeConfig>();
	TestTrue(TEXT("Default timing is valid"), Config->IsValidTiming());
	TestFalse(TEXT("Startup is vulnerable"), Config->IsInvulnerableAt(0.029f));
	TestTrue(TEXT("Exact 30 ms opens immunity"), Config->IsInvulnerableAt(0.03f));
	TestTrue(TEXT("Exact 30 ms opens perfect window"), Config->IsPerfectAt(0.03f));
	TestTrue(TEXT("149 ms is still perfect"), Config->IsPerfectAt(0.149f));
	TestFalse(TEXT("Exact 150 ms closes perfect window"), Config->IsPerfectAt(0.15f));
	TestTrue(TEXT("150 ms retains ordinary immunity"), Config->IsInvulnerableAt(0.15f));
	TestTrue(TEXT("279 ms remains invulnerable"), Config->IsInvulnerableAt(0.279f));
	TestFalse(TEXT("Exact 280 ms is vulnerable"), Config->IsInvulnerableAt(0.28f));
	TestFalse(TEXT("Recovery is vulnerable"), Config->IsInvulnerableAt(0.4f));
	Config->PerfectEnd = 0.30f;
	TestFalse(TEXT("Perfect window cannot exceed immunity"), Config->IsValidTiming());
	Config->PerfectEnd = 0.15f;
	Config->DodgeCancelTime = 0.60f;
	TestFalse(TEXT("Cancel window cannot exceed total duration"), Config->IsValidTiming());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRPGDodgeMotionTest, "ActionRPG.Dodge.World.FrameRateIndependentRootMotion",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRPGDodgeMotionTest::RunTest(const FString& Parameters)
{
	RPGDodgeTest::FFixture F;
	URPGDodgeComponent* Dodge = F.Player->Dodge;
	for (const int32 FPS : {30, 60, 120})
	{
		FRPGDodgeTestAccess::Start(Dodge);
		FVector Travel = FVector::ZeroVector;
		const FTransform ExcessiveAnimationMotion(FRotator(0, 170, 0), FVector(10000, -9000, 1200));
		for (int32 Frame = 0; Frame < FMath::CeilToInt(Dodge->Config->Duration * FPS); ++Frame)
		{
			const FTransform Step = Dodge->ProcessRootMotion(ExcessiveAnimationMotion, 1.f / FPS);
			Travel += Step.GetTranslation();
			TestTrue(TEXT("Animation yaw cannot curve a dodge"), Step.GetRotation().Equals(FQuat::Identity));
		}
		TestTrue(FString::Printf(TEXT("%d FPS travels exactly configured 300 cm"), FPS),
			Travel.Equals(FVector(180, 240, 0), 0.01));
		TestTrue(TEXT("Recovery/tail adds no extra displacement"),
			Dodge->ProcessRootMotion(ExcessiveAnimationMotion, 0.2f).GetTranslation().IsNearlyZero());
		Dodge->CancelDodge();
		TestTrue(TEXT("After cleanup unrelated animation root motion is preserved"),
			Dodge->ProcessRootMotion(ExcessiveAnimationMotion, 0.016f).Equals(ExcessiveAnimationMotion));
	}
	FRPGDodgeTestAccess::Start(Dodge);
	const FVector HitchTravel = Dodge->ProcessRootMotion(FTransform::Identity, 0.19f).GetTranslation()
		+ Dodge->ProcessRootMotion(FTransform::Identity, 0.32f).GetTranslation();
	TestTrue(TEXT("A hitch crossing travel end cannot overshoot"), HitchTravel.Equals(FVector(180, 240, 0), 0.01));
	Dodge->CancelDodge();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRPGDodgeDamageLifecycleTest, "ActionRPG.Dodge.World.DamageWindowsAndStrikeIdentity",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRPGDodgeDamageLifecycleTest::RunTest(const FString& Parameters)
{
	using namespace RPGDodgeTest;
	FFixture F;
	URPGDodgeComponent* Dodge = F.Player->Dodge;
	const FGameplayEffectSpecHandle Damage = Spec(F.Enemy, true);
	Apply(Container(F.Player, Damage));
	TestEqual(TEXT("Baseline traverses real GAS execution and attribute health deduction"), F.Player->GetHealth(), 90.f);
	URPGAbilitySystemComponent* EnemyASC = CastChecked<URPGAbilitySystemComponent>(F.Enemy->GetAbilitySystemComponent());
	UObject* WeaponWindow = NewObject<URPGDodgeConfig>();
	EnemyASC->BeginAttackWindow(WeaponWindow, 1.f);
	const FGuid FirstSwing = EnemyASC->GetCurrentAttackId();
	TestTrue(TEXT("Notify window creates an attack ID"), FirstSwing.IsValid());
	TestEqual(TEXT("Repeated traces retain the same attack ID"), EnemyASC->GetCurrentAttackId(), FirstSwing);
	FRPGDodgeTestAccess::Start(Dodge, 0.1f);
	const FRPGGameplayEffectContainerSpec FirstHit = Container(F.Player, Damage, FirstSwing);
	Apply(FirstHit);
	TestEqual(TEXT("Perfect dodge stops actual damage before health mutation"), F.Player->GetHealth(), 90.f);
	TestEqual(TEXT("Real attack grants one perfect reward"), Dodge->PerfectDodgeCount, 1);
	Apply(FirstHit);
	Apply(Container(F.Player, Damage));
	TestEqual(TEXT("Repeated traces and a second attack cannot duplicate reward in one dodge"), Dodge->PerfectDodgeCount, 1);
	TestTrue(TEXT("Reward grants a visible GAS tag"), HasTag(F.Player, TEXT("Status.Dodge.CounterReady")));
	FRPGDodgeTestAccess::At(Dodge, 0.30f);
	Apply(FirstHit);
	TestEqual(TEXT("Same swing cannot catch player after immunity closes"), F.Player->GetHealth(), 90.f);
	EnemyASC->EndAttackWindow(WeaponWindow);
	TestFalse(TEXT("NotifyEnd clears current window"), EnemyASC->GetCurrentAttackId().IsValid());
	EnemyASC->BeginAttackWindow(WeaponWindow, 1.f);
	const FGuid SecondSwing = EnemyASC->GetCurrentAttackId();
	TestTrue(TEXT("Next combo segment receives a distinct ID"), SecondSwing != FirstSwing);
	Apply(Container(F.Player, Damage, SecondSwing));
	TestEqual(TEXT("Next combo segment can punish recovery"), F.Player->GetHealth(), 80.f);
	FRPGDodgeTestAccess::FinishNaturally(Dodge);
	Apply(FirstHit);
	TestEqual(TEXT("Blocked swing also remains blocked after dodge end"), F.Player->GetHealth(), 80.f);
	TestFalse(TEXT("Natural end clears invulnerability"), HasTag(F.Player, TEXT("Status.Invulnerable.Dodge")));
	TestEqual(TEXT("Counter is available once"), Dodge->ConsumeCounterBonus(), 1.2f);
	TestEqual(TEXT("Counter cannot be consumed twice"), Dodge->ConsumeCounterBonus(), 1.f);
	Dodge->CancelDodge();
	EnemyASC->ClearAttackWindows();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRPGDodgePolicyTest, "ActionRPG.Dodge.World.HitPoliciesAndDirectHealth",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRPGDodgePolicyTest::RunTest(const FString& Parameters)
{
	using namespace RPGDodgeTest;
	FFixture F;
	URPGDodgeComponent* Dodge = F.Player->Dodge;
	FRPGDodgeTestAccess::Start(Dodge, 0.1f);
	Apply(Container(F.Player, Spec(F.Enemy, true, 0.f, nullptr, TEXT("Effect.Damage.Undodgeable"))));
	TestEqual(TEXT("Explicit undodgeable damage penetrates immunity"), F.Player->GetHealth(), 90.f);
	TestEqual(TEXT("Undodgeable attacks grant no reward"), Dodge->PerfectDodgeCount, 0);
	Apply(Container(F.Player, Spec(F.Enemy, true, 0.f, nullptr, TEXT("Effect.Damage.NoPerfect"))));
	TestEqual(TEXT("NoPerfect attack is still immune"), F.Player->GetHealth(), 90.f);
	TestEqual(TEXT("NoPerfect attack does not grant counter"), Dodge->PerfectDodgeCount, 0);
	const FRPGGameplayEffectContainerSpec Fire = Container(F.Player,
		Spec(F.Enemy, true, 0.f, nullptr, TEXT("Effect.Damage.Continuous")));
	Apply(Fire);
	TestEqual(TEXT("Continuous hazard is immune during the window"), F.Player->GetHealth(), 90.f);
	TestEqual(TEXT("Continuous hazard earns no perfect reward"), Dodge->PerfectDodgeCount, 0);
	FRPGDodgeTestAccess::At(Dodge, 0.30f);
	Apply(Fire);
	TestEqual(TEXT("Continuous hazard resumes damaging after immunity, even with the same ID"), F.Player->GetHealth(), 80.f);
	FRPGDodgeTestAccess::Start(Dodge, 0.1f);
	Apply(Container(F.Player, Spec(F.Enemy, false, 10.f)));
	TestEqual(TEXT("Healing remains effective while dodging"), F.Player->GetHealth(), 90.f);
	const FGameplayEffectSpecHandle DirectDamage = Spec(F.Enemy, false, -10.f);
	F.Enemy->GetAbilitySystemComponent()->ApplyGameplayEffectSpecToTarget(*DirectDamage.Data, F.Player->GetAbilitySystemComponent());
	TestEqual(TEXT("Direct negative Health modifier cannot bypass dodge"), F.Player->GetHealth(), 90.f);
	TestEqual(TEXT("Direct damage fallback can recognize a real perfect attempt"), Dodge->PerfectDodgeCount, 1);
	Dodge->CancelDodge();
	F.Enemy->GetAbilitySystemComponent()->ApplyGameplayEffectSpecToTarget(*DirectDamage.Data, F.Player->GetAbilitySystemComponent());
	TestEqual(TEXT("Direct health damage works normally after cleanup"), F.Player->GetHealth(), 80.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRPGDodgeCounterTest, "ActionRPG.Dodge.World.CounterConsumedBySuccessfulMeleeOnly",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRPGDodgeCounterTest::RunTest(const FString& Parameters)
{
	using namespace RPGDodgeTest;
	FFixture F;
	URPGDodgeComponent* Dodge = F.Player->Dodge;
	FRPGDodgeTestAccess::Start(Dodge, 0.1f);
	Apply(Container(F.Player, Spec(F.Enemy, true)));
	FRPGDodgeTestAccess::FinishNaturally(Dodge);
	if (!TestTrue(TEXT("Incoming real attack prepared a counter"), Dodge->IsCounterReady())) { return false; }
	FRPGGameplayEffectContainerSpec Whiff;
	Whiff.TargetGameplayEffectSpecs.Add(Spec(F.Player, true));
	Apply(Whiff);
	TestTrue(TEXT("An attack without hit targets cannot consume counter"), Dodge->IsCounterReady());
	Apply(Container(F.Enemy, Spec(F.Player, true)));
	TestEqual(TEXT("Unclassified/non-melee hit deals ordinary damage"), F.Enemy->GetHealth(), 90.f);
	TestTrue(TEXT("Non-melee damage preserves counter"), Dodge->IsCounterReady());
	UClass* AxeClass = LoadClass<UGameplayAbility>(nullptr,
		TEXT("/Game/Abilities/Player/Axe/GA_PlayerAxeMelee.GA_PlayerAxeMelee_C"));
	if (!TestNotNull(TEXT("Project axe ability is available for real melee classification"), AxeClass)) { return false; }
	const UGameplayAbility* AxeAbility = AxeClass->GetDefaultObject<UGameplayAbility>();
	if (!TestTrue(TEXT("Project axe ability has melee asset tag"), AxeAbility->GetAssetTags().HasTag(
		FGameplayTag::RequestGameplayTag(TEXT("Ability.Melee"))))) { return false; }
	Apply(Container(F.Enemy, Spec(F.Player, true, 0.f, AxeAbility)));
	TestEqual(TEXT("First successful melee hit applies the 20 percent bonus"), F.Enemy->GetHealth(), 78.f);
	TestFalse(TEXT("Successful melee consumes counter"), Dodge->IsCounterReady());
	Apply(Container(F.Enemy, Spec(F.Player, true, 0.f, AxeAbility)));
	TestEqual(TEXT("Second melee returns to ordinary damage"), F.Enemy->GetHealth(), 68.f);
	FRPGDodgeTestAccess::Start(Dodge, 0.1f);
	Apply(Container(F.Player, Spec(F.Enemy, true)));
	FRPGDodgeTestAccess::ExpireCounter(Dodge);
	TestEqual(TEXT("Expired counter gives no damage bonus"), Dodge->ConsumeCounterBonus(), 1.f);
	Dodge->CancelDodge();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRPGDodgeCleanupTest, "ActionRPG.Dodge.World.EndPlayClearsAllProtection",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRPGDodgeCleanupTest::RunTest(const FString& Parameters)
{
	using namespace RPGDodgeTest;
	FFixture F;
	URPGDodgeComponent* Dodge = F.Player->Dodge;
	FRPGDodgeTestAccess::BeginLifecycle(Dodge);
	FRPGDodgeTestAccess::Start(Dodge, 0.1f);
	const FRPGGameplayEffectContainerSpec Hit = Container(F.Player, Spec(F.Enemy, true));
	Apply(Hit);
	TestTrue(TEXT("Fixture has immunity before EndPlay"), Dodge->IsInvulnerable());
	TestTrue(TEXT("Fixture has a counter before EndPlay"), Dodge->IsCounterReady());
	FRPGDodgeTestAccess::EndLifecycle(Dodge);
	TestFalse(TEXT("EndPlay ends active dodge"), Dodge->IsDodging());
	TestFalse(TEXT("EndPlay clears counter"), Dodge->IsCounterReady());
	for (const TCHAR* Tag : {TEXT("Status.Dodging"), TEXT("Status.Invulnerable.Dodge"),
		TEXT("Status.Dodge.PerfectWindow"), TEXT("Status.Dodge.CounterReady")})
	{
		TestFalse(FString::Printf(TEXT("EndPlay removes %s"), Tag), HasTag(F.Player, Tag));
	}
	Apply(Hit);
	TestEqual(TEXT("EndPlay also clears retained attack immunity"), F.Player->GetHealth(), 90.f);
	return true;
}
#endif
