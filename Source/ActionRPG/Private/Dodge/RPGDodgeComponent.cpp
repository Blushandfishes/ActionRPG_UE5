#include "Dodge/RPGDodgeComponent.h"
#include "Combat/RPGCombatInputComponent.h"
#include "Dodge/RPGDodgeAbility.h"
#include "Dodge/RPGDodgeConfig.h"
#include "Dodge/RPGDodgeFeedbackComponent.h"
#include "RPGCharacterBase.h"
#include "Abilities/RPGAbilitySystemComponent.h"
#include "Targeting/RPGMeleeAssistComponent.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Components/SkeletalMeshComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "NativeGameplayTags.h"
#include "Engine/World.h"

UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_Dodging, "Status.Dodging");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_DodgeInvulnerable, "Status.Invulnerable.Dodge");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_PerfectWindow, "Status.Dodge.PerfectWindow");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_CounterReady, "Status.Dodge.CounterReady");

URPGDodgeComponent::URPGDodgeComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = false;
	PrimaryComponentTick.TickGroup = TG_PrePhysics;
}

void URPGDodgeComponent::BeginPlay()
{
	Super::BeginPlay();
	if (ARPGCharacterBase* Character = GetCharacter())
	{
		Character->GetCharacterMovement()->AddTickPrerequisiteComponent(this);
		Feedback = NewObject<URPGDodgeFeedbackComponent>(Character, TEXT("DodgeFeedback"));
		if (Config) { Feedback->GhostMaterial = Config->GhostMaterial; Feedback->PerfectSound = Config->PerfectSound; }
		Feedback->RegisterComponent();
	}
}

ARPGCharacterBase* URPGDodgeComponent::GetCharacter() const { return Cast<ARPGCharacterBase>(GetOwner()); }
double URPGDodgeComponent::Now() const { return GetWorld() ? GetWorld()->GetTimeSeconds() : 0.; }
float URPGDodgeComponent::GetDodgeElapsed() const { return bDodging ? FMath::Max(0., Now() - StartedAt) : 0.f; }
bool URPGDodgeComponent::IsInvulnerable() const { return bDodging && Config && Config->IsInvulnerableAt(GetDodgeElapsed()); }
bool URPGDodgeComponent::IsPerfectWindow() const { return bDodging && Config && Config->IsPerfectAt(GetDodgeElapsed()); }
bool URPGDodgeComponent::IsCounterReady() const { return CounterUntil > Now(); }
bool URPGDodgeComponent::CanStartMelee() const { return !bDodging || (Config && GetDodgeElapsed() >= Config->MeleeCancelTime); }

bool URPGDodgeComponent::HasValidContext() const
{
	const ARPGCharacterBase* C = GetCharacter();
	const APlayerController* PC = C ? Cast<APlayerController>(C->GetController()) : nullptr;
	return C && C->HasAuthority() && C->GetHealth() > 0.f && PC && PC->IsLocalController()
		&& PC->GetPawn() == C
		&& !GetWorld()->IsPaused() && !PC->bCinematicMode && !PC->bShowMouseCursor && PC->GetViewTarget() == C
		&& C->GetCharacterMovement()->IsMovingOnGround();
}

bool URPGDodgeComponent::CanBeginNow() const
{
	if (!HasValidContext() || !Config || !Config->IsValidTiming() || !Config->Montage || !Config->Montage->HasRootMotion()) { return false; }
	ARPGCharacterBase* C = GetCharacter();
	if (bDodging) { return GetDodgeElapsed() >= Config->DodgeCancelTime; }
	UAnimInstance* Anim = C->GetMesh()->GetAnimInstance();
	if (!Anim) { return false; }
	// A hit reaction, skill, potion or cinematic montage keeps priority over a dodge request.
	if (Anim->GetCurrentActiveMontage())
	{
		TArray<URPGGameplayAbility*> Melee;
		FGameplayTagContainer Tags(FGameplayTag::RequestGameplayTag(TEXT("Ability.Melee")));
		CastChecked<URPGAbilitySystemComponent>(C->GetAbilitySystemComponent())->GetActiveAbilitiesWithTags(Tags, Melee);
		if (!Melee.ContainsByPredicate([Anim](const URPGGameplayAbility* Active)
			{ return Active && Active->IsActive() && Active->GetCurrentMontage() == Anim->GetCurrentActiveMontage(); })) { return false; }
	}
	return true;
}

FVector URPGDodgeComponent::ReadDodgeDirection() const
{
	ARPGCharacterBase* C = GetCharacter();
	if (!C) { return FVector::ForwardVector; }
	FVector Input = C->GetPendingMovementInputVector();
	if (Input.IsNearlyZero()) { Input = C->GetLastMovementInputVector(); }
	Input.Z = 0.f;
	if (!Input.IsNearlyZero(0.1f)) { return Input.GetSafeNormal(); }
	if (AActor* Target = C->GetLockedTarget())
	{
		const FVector Away = (C->GetActorLocation() - Target->GetActorLocation()).GetSafeNormal2D();
		if (!Away.IsNearlyZero()) { return Away; }
	}
	return C->GetActorForwardVector().GetSafeNormal2D();
}

bool URPGDodgeComponent::RequestDodge()
{
	if (!HasValidContext() || !Config || !Config->IsValidTiming()) { return false; }
	BufferedDirection = ReadDodgeDirection();
	BufferedUntil = Now() + Config->InputBuffer;
	SetComponentTickEnabled(true);
	return CanBeginNow() ? ActivateDodge() : true;
}

bool URPGDodgeComponent::ActivateDodge()
{
	ARPGCharacterBase* C = GetCharacter();
	URPGAbilitySystemComponent* ASC = C ? Cast<URPGAbilitySystemComponent>(C->GetAbilitySystemComponent()) : nullptr;
	if (!ASC) { return false; }
	if (bDodging) { FinishDodge(false, false); }
	// This project is single-player. Grant lazily after possession initializes GAS; no enemy startup ability is changed.
	FGameplayAbilitySpec* Spec = ASC->FindAbilitySpecFromClass(URPGDodgeAbility::StaticClass());
	const FGameplayAbilitySpecHandle Handle = Spec ? Spec->Handle : ASC->GiveAbility(FGameplayAbilitySpec(URPGDodgeAbility::StaticClass(), 1));
	BufferedUntil = -1.;
	return ASC->TryActivateAbility(Handle, false);
}

bool URPGDodgeComponent::TryStartBufferedDodge()
{
	return BufferedUntil >= Now() && CanBeginNow() && ActivateDodge();
}

bool URPGDodgeComponent::StartDodge(URPGDodgeAbility* Ability)
{
	if (!Ability || !CanBeginNow()) { return false; }
	ARPGCharacterBase* C = GetCharacter();
	UAbilitySystemComponent* ASC = C->GetAbilitySystemComponent();
	FGameplayTagContainer Melee(FGameplayTag::RequestGameplayTag(TEXT("Ability.Melee")));
	ASC->CancelAbilities(&Melee);
	C->MeleeAssist->EndAttack();
	DodgeDirection = BufferedDirection.IsNearlyZero() ? ReadDodgeDirection() : BufferedDirection;
	C->SetActorRotation(DodgeDirection.Rotation());
	C->GetCharacterMovement()->StopMovementImmediately();
	UAnimInstance* Anim = C->GetMesh()->GetAnimInstance();
	if (Anim->Montage_Play(Config->Montage, Config->Montage->GetPlayLength() / Config->Duration) <= 0.f) { return false; }
	ActiveAbility = Ability;
	DodgeController = C->GetController();
	StartedAt = Now();
	TravelElapsed = 0.f;
	bDodging = true;
	if (C->CombatInput) { C->CombatInput->NotifyDodgeStarted(); }
	bRewardedThisDodge = false;
	SetComponentTickEnabled(true);
	UpdateTags();
	OnDodgeStarted.Broadcast();
	return true;
}

bool URPGDodgeComponent::PrepareForAbility(const FGameplayTagContainer& AbilityTags)
{
	if (!bDodging) { return true; }
	if (AbilityTags.HasTag(FGameplayTag::RequestGameplayTag(TEXT("Ability.Melee"))) && CanStartMelee())
	{
		FinishDodge(false, false);
		return true;
	}
	return false;
}

FTransform URPGDodgeComponent::ProcessRootMotion(const FTransform& WorldRootMotion, float DeltaSeconds)
{
	if (!bDodging || !Config) { return WorldRootMotion; }
	const float Before = Config->TravelFraction(TravelElapsed);
	TravelElapsed += FMath::Max(0.f, DeltaSeconds);
	const float Step = Config->Distance * (Config->TravelFraction(TravelElapsed) - Before);
	// Replace, never add to, animation translation. CharacterMovement sweeps this against walls and terrain.
	return FTransform(FQuat::Identity, DodgeDirection * Step, FVector::OneVector);
}

bool URPGDodgeComponent::TryAvoidHit(AActor* Source, const FGuid& AttackId, bool bCanPerfect, bool bUndodgeable, bool bContinuous)
{
	if (bUndodgeable) { return false; }
	if (!bContinuous && AttackId.IsValid())
	{
		if (const double* Until = AvoidedAttacks.Find(AttackId); Until && *Until > Now()) { return true; }
	}
	if (!IsInvulnerable()) { return false; }
	++AvoidedHitCount;
	if (AttackId.IsValid() && !bContinuous) { AvoidedAttacks.Add(AttackId, Now() + 10.); }
	const APawn* SourcePawn = Cast<APawn>(Source);
	const bool bHostile = Source && Source != GetOwner() && (!SourcePawn || !SourcePawn->IsPlayerControlled());
	if (bCanPerfect && !bContinuous && bHostile && IsPerfectWindow() && !bRewardedThisDodge)
	{
		bRewardedThisDodge = true;
		++PerfectDodgeCount;
		CounterUntil = Now() + Config->CounterDuration;
		UpdateTags();
		if (Feedback) { Feedback->PlayPerfectDodgeFeedback(); }
		OnPerfectDodge.Broadcast();
	}
	return true;
}

float URPGDodgeComponent::ConsumeCounterBonus()
{
	if (!IsCounterReady() || !Config) { return 1.f; }
	CounterUntil = -1.;
	UpdateTags();
	return Config->CounterMultiplier;
}

void URPGDodgeComponent::UpdateTags()
{
	if (ARPGCharacterBase* C = GetCharacter())
	{
		if (UAbilitySystemComponent* ASC = C->GetAbilitySystemComponent())
		{
			ASC->SetLooseGameplayTagCount(TAG_Dodging, bDodging ? 1 : 0);
			ASC->SetLooseGameplayTagCount(TAG_DodgeInvulnerable, IsInvulnerable() ? 1 : 0);
			ASC->SetLooseGameplayTagCount(TAG_PerfectWindow, IsPerfectWindow() ? 1 : 0);
			ASC->SetLooseGameplayTagCount(TAG_CounterReady, IsCounterReady() ? 1 : 0);
		}
	}
}

void URPGDodgeComponent::FinishDodge(bool bCancelled, bool bClearCounter)
{
	const bool bWasDodging = bDodging;
	bDodging = false;
	URPGDodgeAbility* Ability = ActiveAbility;
	ActiveAbility = nullptr;
	DodgeController.Reset();
	if (bClearCounter)
	{
		CounterUntil = -1.; BufferedUntil = -1.; AvoidedAttacks.Reset();
		if (Feedback) { Feedback->ClearFeedback(); }
	}
	if (bWasDodging)
	{
		if (ARPGCharacterBase* C = GetCharacter())
		{
			if (UAnimInstance* Anim = C->GetMesh()->GetAnimInstance(); Anim && Config)
			{
				Anim->Montage_Stop(0.f, Config->Montage);
			}
			C->GetCharacterMovement()->StopMovementImmediately();
		}
	}
	UpdateTags();
	if (Ability) { Ability->FinishDodge(bCancelled); }
	if (bWasDodging) { OnDodgeEnded.Broadcast(); }
}

void URPGDodgeComponent::CancelDodge(bool bClearCounter) { FinishDodge(true, bClearCounter); }
void URPGDodgeComponent::NotifyAbilityEnded(URPGDodgeAbility* Ability)
{
	if (Ability == ActiveAbility) { ActiveAbility = nullptr; FinishDodge(true, false); }
}

void URPGDodgeComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* TickFunction)
{
	Super::TickComponent(DeltaTime, TickType, TickFunction);
	ARPGCharacterBase* C = GetCharacter();
	if (!HasValidContext() || (bDodging && C->GetController() != DodgeController.Get())) { CancelDodge(); SetComponentTickEnabled(false); return; }
	if (bDodging)
	{
		UAnimInstance* Anim = C->GetMesh()->GetAnimInstance();
		if (GetDodgeElapsed() >= Config->Duration) { FinishDodge(false, false); }
		else if (!Anim || !Anim->Montage_IsPlaying(Config->Montage)) { FinishDodge(true, false); }
		else { C->SetActorRotation(DodgeDirection.Rotation()); }
	}
	TryStartBufferedDodge();
	if (BufferedUntil < Now()) { BufferedUntil = -1.; }
	for (auto It = AvoidedAttacks.CreateIterator(); It; ++It) { if (It.Value() <= Now()) { It.RemoveCurrent(); } }
	UpdateTags();
	if (!bDodging && BufferedUntil < 0. && !IsCounterReady() && AvoidedAttacks.IsEmpty()) { SetComponentTickEnabled(false); }
}

void URPGDodgeComponent::EndPlay(const EEndPlayReason::Type Reason)
{
	CancelDodge();
	Super::EndPlay(Reason);
}
