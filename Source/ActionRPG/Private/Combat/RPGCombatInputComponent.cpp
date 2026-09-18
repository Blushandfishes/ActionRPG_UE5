#include "Combat/RPGCombatInputComponent.h"
#include "RPGCharacterBase.h"
#include "Abilities/RPGGameplayAbility.h"
#include "Dodge/RPGDodgeComponent.h"
#include "Animation/AnimInstance.h"
#include "Components/SkeletalMeshComponent.h"
#include "GameFramework/PlayerController.h"
#include "Engine/World.h"

URPGCombatInputComponent::URPGCombatInputComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
}

ARPGCharacterBase* URPGCombatInputComponent::Character() const { return Cast<ARPGCharacterBase>(GetOwner()); }
double URPGCombatInputComponent::Now() const { return GetWorld() ? GetWorld()->GetTimeSeconds() : 0.; }
bool URPGCombatInputComponent::HasBufferedMelee() const { return MeleeExpires > Now(); }
bool URPGCombatInputComponent::HasBufferedWeapon() const { return WeaponExpires > Now() && PendingWeaponIndex != INDEX_NONE; }
int32 URPGCombatInputComponent::GetPendingWeaponIndex() const { return HasBufferedWeapon() ? PendingWeaponIndex : INDEX_NONE; }

bool URPGCombatInputComponent::HasValidContext() const
{
	const ARPGCharacterBase* C = Character();
	const APlayerController* PC = C ? Cast<APlayerController>(C->GetController()) : nullptr;
	return IsValid(C) && C->HasAuthority() && C->GetHealth() > 0.f && PC && PC->IsLocalController()
		&& PC->GetPawn() == C && PC->GetViewTarget() == C && !PC->bShowMouseCursor
		&& !PC->bCinematicMode && !GetWorld()->IsPaused();
}

bool URPGCombatInputComponent::HasExclusiveAction() const
{
	ARPGCharacterBase* C = Character();
	if (!C) { return true; }
	if (C->Dodge->IsDodging()) { return false; }
	TArray<URPGGameplayAbility*> Skills;
	C->GetActiveAbilitiesWithTags(FGameplayTagContainer(FGameplayTag::RequestGameplayTag(TEXT("Ability.Skill"))), Skills);
	if (!Skills.IsEmpty()) { return true; }
	UAnimInstance* Anim = C->GetMesh()->GetAnimInstance();
	UAnimMontage* Montage = Anim ? Anim->GetCurrentActiveMontage() : nullptr;
	if (!Montage) { return false; }
	TArray<URPGGameplayAbility*> Melee;
	C->GetActiveAbilitiesWithTags(FGameplayTagContainer(FGameplayTag::RequestGameplayTag(TEXT("Ability.Melee"))), Melee);
	return !Melee.ContainsByPredicate([Montage](const URPGGameplayAbility* Ability)
		{ return Ability && Ability->IsActive() && Ability->GetCurrentMontage() == Montage; });
}

bool URPGCombatInputComponent::RequestMelee()
{
	if (!HasValidContext() || HasExclusiveAction()) { ClearRequests(); return false; }
	MeleeExpires = Now() + FMath::Clamp(MeleeBufferDuration, 0.01f, 0.3f);
	const int32 Before = AcceptedMeleeCount;
	UpdateInput(0.f);
	return AcceptedMeleeCount != Before || HasBufferedMelee();
}

void URPGCombatInputComponent::SetMeleeHeld(bool bHeld)
{
	if (!bHeld) { bMeleeHeld = false; return; }
	if (bMeleeHeld) { return; }
	bMeleeHeld = true;
	RequestMelee();
}

bool URPGCombatInputComponent::RequestWeaponSwitch()
{
	if (!HasValidContext() || HasExclusiveAction()) { ClearRequests(); return false; }
	ARPGCharacterBase* C = Character();
	int32 CurrentIndex = INDEX_NONE;
	TArray<AActor*> Weapons;
	C->ReadCombatWeaponState(CurrentIndex, Weapons);
	if (Weapons.Num() < 2 || !Weapons.IsValidIndex(CurrentIndex)) { ClearWeapon(); return false; }
	int32 From = CurrentIndex;
	if (HasBufferedWeapon() && Weapons.IsValidIndex(PendingWeaponIndex) && Weapons[PendingWeaponIndex] == PendingWeapon.Get())
	{
		From = PendingWeaponIndex;
	}
	int32 Next = From;
	for (int32 Step = 1; Step <= Weapons.Num(); ++Step)
	{
		const int32 Candidate = (From + Step) % Weapons.Num();
		if (IsValid(Weapons[Candidate])) { Next = Candidate; break; }
	}
	if (Next == CurrentIndex) { ClearWeapon(); return true; }
	PendingWeaponIndex = Next;
	PendingWeapon = Weapons[Next];
	WeaponExpires = Now() + FMath::Clamp(WeaponBufferDuration, 0.01f, 1.f);
	const int32 Before = AppliedWeaponCount;
	UpdateInput(0.f);
	return AppliedWeaponCount != Before || HasBufferedWeapon();
}

void URPGCombatInputComponent::ClearWeapon()
{
	WeaponExpires = -1.;
	PendingWeaponIndex = INDEX_NONE;
	PendingWeapon.Reset();
}

void URPGCombatInputComponent::ClearRequests()
{
	MeleeExpires = -1.;
	bMeleeHeld = false;
	ClearWeapon();
}

void URPGCombatInputComponent::NotifyDodgeStarted()
{
	// A new press during the dodge may still request an attack at the existing recovery gate.
	MeleeExpires = -1.;
	bMeleeHeld = false;
}

void URPGCombatInputComponent::UpdateInput(float DeltaTime)
{
	if (bUpdating) { return; }
	if (MeleeExpires < 0. && WeaponExpires < 0. && !bMeleeHeld) { return; }
	TGuardValue<bool> UpdatingGuard(bUpdating, true);
	if (!HasValidContext() || HasExclusiveAction()) { ClearRequests(); return; }
	ARPGCharacterBase* C = Character();
	if (C->Dodge->TryStartBufferedDodge()) { return; }
	if (!HasBufferedMelee()) { MeleeExpires = -1.; }
	if (!HasBufferedWeapon()) { ClearWeapon(); }
	UAnimInstance* Anim = C->GetMesh()->GetAnimInstance();
	if (HasBufferedWeapon() && !C->Dodge->IsDodging() && Anim && !Anim->GetCurrentActiveMontage())
	{
		int32 Current = INDEX_NONE;
		TArray<AActor*> Weapons;
		C->ReadCombatWeaponState(Current, Weapons);
		const int32 Index = PendingWeaponIndex;
		const bool bValid = Weapons.IsValidIndex(Index) && IsValid(Weapons[Index]) && Weapons[Index] == PendingWeapon.Get();
		ClearWeapon();
		if (bValid && Current != Index && C->ApplyBufferedWeapon(Index)) { ++AppliedWeaponCount; }
	}
	if (!HasValidContext()) { ClearRequests(); return; }
	if ((HasBufferedMelee() || bMeleeHeld) && C->Dodge->CanStartMelee())
	{
		// Blueprint reports both ability activation and accepted next-section registration as success.
		if (C->TryExecuteBufferedMelee())
		{
			MeleeExpires = -1.;
			++AcceptedMeleeCount;
		}
	}
}

void URPGCombatInputComponent::EndPlay(const EEndPlayReason::Type Reason)
{
	ClearRequests();
	Super::EndPlay(Reason);
}
