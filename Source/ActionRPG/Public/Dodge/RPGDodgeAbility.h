#pragma once
#include "Abilities/RPGGameplayAbility.h"
#include "RPGDodgeAbility.generated.h"

UCLASS()
class ACTIONRPG_API URPGDodgeAbility : public URPGGameplayAbility
{
	GENERATED_BODY()
public:
	URPGDodgeAbility();
	virtual void ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData) override;
	virtual void EndAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility, bool bWasCancelled) override;
	void FinishDodge(bool bCancelled);
};
