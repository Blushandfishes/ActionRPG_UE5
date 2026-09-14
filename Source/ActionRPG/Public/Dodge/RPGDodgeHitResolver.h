#pragma once

#include "CoreMinimal.h"
#include "Abilities/GameplayAbilityTargetTypes.h"

struct FRPGGameplayEffectContainerSpec;
struct FGameplayEffectSpec;

/** Shared defense gate for ability and projectile containers, before any of the hit's effects run. */
class ACTIONRPG_API FRPGDodgeHitResolver
{
public:
	static FGameplayAbilityTargetDataHandle FilterTargets(const FRPGGameplayEffectContainerSpec& Container);
	/** Fallback for direct/periodic damage executions that bypass the project container helpers. */
	static bool ShouldAvoidDamageSpec(AActor* Target, const FGameplayEffectSpec& Spec);
};
