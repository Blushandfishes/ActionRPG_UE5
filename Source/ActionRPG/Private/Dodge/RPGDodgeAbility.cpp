#include "Dodge/RPGDodgeAbility.h"
#include "Dodge/RPGDodgeComponent.h"
#include "RPGCharacterBase.h"
#include "NativeGameplayTags.h"

UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_AbilityDodge, "Ability.Dodge");

URPGDodgeAbility::URPGDodgeAbility()
{
	InstancingPolicy = EGameplayAbilityInstancingPolicy::InstancedPerActor;
	NetExecutionPolicy = EGameplayAbilityNetExecutionPolicy::ServerOnly;
	FGameplayTagContainer Tags;
	Tags.AddTag(TAG_AbilityDodge);
	SetAssetTags(Tags);
}

void URPGDodgeAbility::ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData)
{
	ARPGCharacterBase* Character = ActorInfo ? Cast<ARPGCharacterBase>(ActorInfo->AvatarActor.Get()) : nullptr;
	if (!Character || !Character->Dodge || !CommitAbility(Handle, ActorInfo, ActivationInfo)
		|| !Character->Dodge->StartDodge(this))
	{
		EndAbility(Handle, ActorInfo, ActivationInfo, true, true);
	}
}

void URPGDodgeAbility::EndAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility, bool bWasCancelled)
{
	if (ARPGCharacterBase* Character = ActorInfo ? Cast<ARPGCharacterBase>(ActorInfo->AvatarActor.Get()) : nullptr)
	{
		if (Character->Dodge) { Character->Dodge->NotifyAbilityEnded(this); }
	}
	Super::EndAbility(Handle, ActorInfo, ActivationInfo, bReplicateEndAbility, bWasCancelled);
}

void URPGDodgeAbility::FinishDodge(bool bCancelled)
{
	if (IsActive()) { EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, true, bCancelled); }
}
