#include "Dodge/RPGDodgeHitResolver.h"

#include "Abilities/RPGAbilityTypes.h"
#include "Abilities/RPGDamageExecution.h"
#include "Abilities/RPGAttributeSet.h"
#include "Dodge/RPGDodgeComponent.h"
#include "AbilitySystemComponent.h"
#include "GameplayEffect.h"
#include "NativeGameplayTags.h"
#include "RPGCharacterBase.h"

namespace RPGDodgeDamageTags
{
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Damage, "Effect.Damage");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Undodgeable, "Effect.Damage.Undodgeable");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Continuous, "Effect.Damage.Continuous");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(NoPerfect, "Effect.Damage.NoPerfect");
}

namespace
{
	struct FDamagePolicy
	{
		bool bDamage = false;
		bool bUndodgeable = false;
		bool bContinuous = false;
		bool bCanPerfect = true;
	};

	FDamagePolicy GetDamagePolicy(const FGameplayEffectSpec& Spec)
	{
		FDamagePolicy Policy;
		FGameplayTagContainer Tags;
		Spec.GetAllAssetTags(Tags);
		Policy.bDamage = Tags.HasTag(RPGDodgeDamageTags::Damage);
		if (Spec.Def)
		{
			for (const FGameplayEffectExecutionDefinition& Execution : Spec.Def->Executions)
			{
				if (Execution.CalculationClass && Execution.CalculationClass->IsChildOf(URPGDamageExecution::StaticClass()))
				{
					Policy.bDamage = true;
					break;
				}
			}
			// Classify plain negative-health effects too, so their accompanying hit effects are gated
			// together. Dynamic health formulas should declare Effect.Damage; the attribute hook still
			// protects their final negative delta when their sign cannot be known before target capture.
			for (const FGameplayModifierInfo& Modifier : Spec.Def->Modifiers)
			{
				float StaticMagnitude = 0.f;
				if (Modifier.Attribute == URPGAttributeSet::GetHealthAttribute()
					&& Modifier.ModifierOp == EGameplayModOp::Additive
					&& Modifier.ModifierMagnitude.GetStaticMagnitudeIfPossible(Spec.GetLevel(), StaticMagnitude)
					&& StaticMagnitude < 0.f)
				{
					Policy.bDamage = true;
					break;
				}
			}
		}
		Policy.bUndodgeable = Tags.HasTag(RPGDodgeDamageTags::Undodgeable);
		Policy.bContinuous = Tags.HasTag(RPGDodgeDamageTags::Continuous) || Spec.GetPeriod() > 0.f;
		Policy.bCanPerfect = !Policy.bContinuous && !Policy.bUndodgeable && !Tags.HasTag(RPGDodgeDamageTags::NoPerfect);
		return Policy;
	}

	AActor* GetAttackSource(const FGameplayEffectSpec& Spec)
	{
		const FGameplayEffectContextHandle& Context = Spec.GetContext();
		if (UAbilitySystemComponent* ASC = Context.GetOriginalInstigatorAbilitySystemComponent())
		{
			if (AActor* Avatar = ASC->GetAvatarActor()) { return Avatar; }
		}
		return Context.GetOriginalInstigator() ? Context.GetOriginalInstigator() : Context.GetEffectCauser();
	}

	bool ShouldAvoid(AActor* Target, AActor* Source, const FGuid& AttackId, const FDamagePolicy& Policy)
	{
		if (!IsValid(Target) || !Policy.bDamage || Target == Source) { return false; }
		if (ARPGCharacterBase* TargetCharacter = Cast<ARPGCharacterBase>(Target))
		{
			if (TargetCharacter->GetHealth() <= 0.f) { return false; }
			if (const ARPGCharacterBase* SourceCharacter = Cast<ARPGCharacterBase>(Source))
			{
				if (FGenericTeamId::GetAttitude(SourceCharacter, TargetCharacter) != ETeamAttitude::Hostile) { return false; }
			}
			// Existing cinematic/spawn immunity still owns its original GAS behavior; it earns no reward.
			const FGameplayTag OldImmune = FGameplayTag::RequestGameplayTag(TEXT("Status.DamageImmune"), false);
			if (UAbilitySystemComponent* ASC = TargetCharacter->GetAbilitySystemComponent())
			{
				if (OldImmune.IsValid() && ASC->HasMatchingGameplayTag(OldImmune)) { return false; }
			}
		}
		URPGDodgeComponent* Dodge = Target->FindComponentByClass<URPGDodgeComponent>();
		return Dodge && Dodge->TryAvoidHit(Source, AttackId, Policy.bCanPerfect && IsValid(Source),
			Policy.bUndodgeable, Policy.bContinuous);
	}
}

FGameplayAbilityTargetDataHandle FRPGDodgeHitResolver::FilterTargets(const FRPGGameplayEffectContainerSpec& Container)
{
	FDamagePolicy HitPolicy;
	AActor* Source = nullptr;
	for (const FGameplayEffectSpecHandle& SpecHandle : Container.TargetGameplayEffectSpecs)
	{
		if (!SpecHandle.IsValid()) { continue; }
		const FDamagePolicy Policy = GetDamagePolicy(*SpecHandle.Data);
		if (!Policy.bDamage) { continue; }
		HitPolicy.bDamage = true;
		HitPolicy.bUndodgeable |= Policy.bUndodgeable;
		HitPolicy.bContinuous |= Policy.bContinuous;
		HitPolicy.bCanPerfect &= Policy.bCanPerfect;
		if (!Source) { Source = GetAttackSource(*SpecHandle.Data); }
	}
	if (!HitPolicy.bDamage) { return Container.TargetData; }

	// One decision covers every effect belonging to this hit, including attached stagger/debuffs.
	FGameplayAbilityTargetDataHandle Result;
	TSet<TWeakObjectPtr<AActor>> SeenActors;
	const FGuid AttackId = Container.AttackId.IsValid() ? Container.AttackId : FGuid::NewGuid();
	for (const TSharedPtr<FGameplayAbilityTargetData>& Data : Container.TargetData.Data)
	{
		if (!Data.IsValid()) { continue; }
		const TArray<TWeakObjectPtr<AActor>> Actors = Data->GetActors();
		if (Actors.IsEmpty())
		{
			Result.Data.Add(Data);
			continue;
		}

		TArray<TWeakObjectPtr<AActor>> AcceptedActors;
		for (const TWeakObjectPtr<AActor>& Actor : Actors)
		{
			if (!Actor.IsValid() || SeenActors.Contains(Actor)) { continue; }
			SeenActors.Add(Actor);
			if (!ShouldAvoid(Actor.Get(), Source, AttackId, HitPolicy)) { AcceptedActors.Add(Actor); }
		}
		if (AcceptedActors.IsEmpty()) { continue; }
		if (AcceptedActors.Num() == Actors.Num())
		{
			// Preserve hit results and custom data whenever no actors had to be removed.
			Result.Data.Add(Data);
		}
		else
		{
			FGameplayAbilityTargetData_ActorArray* Filtered = new FGameplayAbilityTargetData_ActorArray();
			if (Data->GetScriptStruct() == FGameplayAbilityTargetData_ActorArray::StaticStruct())
			{
				Filtered->SourceLocation = static_cast<const FGameplayAbilityTargetData_ActorArray*>(Data.Get())->SourceLocation;
			}
			else if (Data->HasOrigin())
			{
				Filtered->SourceLocation.LiteralTransform = Data->GetOrigin();
			}
			Filtered->TargetActorArray = MoveTemp(AcceptedActors);
			Result.Add(Filtered);
		}
	}
	return Result;
}

bool FRPGDodgeHitResolver::ShouldAvoidDamageSpec(AActor* Target, const FGameplayEffectSpec& Spec)
{
	// An execution is already a genuine damage attempt. An invalid ID cannot poison a previously
	// accepted container's deduplication, while the component still limits rewards per dodge.
	FDamagePolicy Policy = GetDamagePolicy(Spec);
	Policy.bDamage = true;
	return ShouldAvoid(Target, GetAttackSource(Spec), FGuid(), Policy);
}
