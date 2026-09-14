#include "Abilities/RPGAbilitySystemComponent.h"
#include "RPGCharacterBase.h"
#include "Abilities/RPGGameplayAbility.h"
#include "AbilitySystemGlobals.h"
#include "Engine/World.h"

URPGAbilitySystemComponent::URPGAbilitySystemComponent() {}

void URPGAbilitySystemComponent::BeginAttackWindow(const UObject* WindowOwner, float Duration)
{
	if (!WindowOwner || !GetWorld()) { return; }
	PruneAttackWindows();
	// A merged animation notify lifecycle has one window per notify object on this actor.
	EndAttackWindow(WindowOwner);
	FAttackWindow& Window = AttackWindows.AddDefaulted_GetRef();
	Window.Owner = WindowOwner;
	Window.Id = FGuid::NewGuid();
	// NotifyEnd normally closes the window. Expiry protects against teardown/missing ends.
	Window.ExpiresAt = GetWorld()->GetTimeSeconds() + FMath::Max(0.01f, Duration) + 0.5;
}

void URPGAbilitySystemComponent::EndAttackWindow(const UObject* WindowOwner)
{
	AttackWindows.RemoveAll([WindowOwner](const FAttackWindow& Window)
	{
		return Window.Owner.Get() == WindowOwner || !Window.Owner.IsValid();
	});
}

void URPGAbilitySystemComponent::PruneAttackWindows()
{
	const double Now = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;
	AttackWindows.RemoveAll([Now](const FAttackWindow& Window)
	{
		return !Window.Owner.IsValid() || Window.ExpiresAt <= Now;
	});
}

FGuid URPGAbilitySystemComponent::GetCurrentAttackId()
{
	PruneAttackWindows();
	return AttackWindows.IsEmpty() ? FGuid() : AttackWindows.Last().Id;
}

void URPGAbilitySystemComponent::ClearAttackWindows()
{
	AttackWindows.Reset();
}

void URPGAbilitySystemComponent::OnUnregister()
{
	ClearAttackWindows();
	Super::OnUnregister();
}

void URPGAbilitySystemComponent::GetActiveAbilitiesWithTags(const FGameplayTagContainer& GameplayTagContainer, TArray<URPGGameplayAbility*>& ActiveAbilities)
{
	TArray<FGameplayAbilitySpec*> AbilitiesToActivate;
	GetActivatableGameplayAbilitySpecsByAllMatchingTags(GameplayTagContainer, AbilitiesToActivate, false);

	// Iterate the list of all ability specs
	for (FGameplayAbilitySpec* Spec : AbilitiesToActivate)
	{
		// Iterate all instances on this ability spec
		TArray<UGameplayAbility*> AbilityInstances = Spec->GetAbilityInstances();

		for (UGameplayAbility* ActiveAbility : AbilityInstances)
		{
			if (URPGGameplayAbility* RPGAbility = Cast<URPGGameplayAbility>(ActiveAbility); RPGAbility && RPGAbility->IsActive())
			{
				ActiveAbilities.Add(RPGAbility);
			}
		}
	}
}

int32 URPGAbilitySystemComponent::GetDefaultAbilityLevel() const
{
	ARPGCharacterBase* OwningCharacter = Cast<ARPGCharacterBase>(GetOwnerActor());

	if (OwningCharacter)
	{
		return OwningCharacter->GetCharacterLevel();
	}
	return 1;
}

URPGAbilitySystemComponent* URPGAbilitySystemComponent::GetAbilitySystemComponentFromActor(const AActor* Actor, bool LookForComponent)
{
	return Cast<URPGAbilitySystemComponent>(UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(Actor, LookForComponent));
}
