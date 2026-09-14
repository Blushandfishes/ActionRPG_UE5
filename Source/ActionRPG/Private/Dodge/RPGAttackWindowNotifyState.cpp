#include "Dodge/RPGAttackWindowNotifyState.h"

#include "Abilities/RPGAbilitySystemComponent.h"
#include "Components/SkeletalMeshComponent.h"

void URPGAttackWindowNotifyState::NotifyBegin(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation,
	float TotalDuration, const FAnimNotifyEventReference& EventReference)
{
	if (URPGAbilitySystemComponent* ASC = MeshComp
		? URPGAbilitySystemComponent::GetAbilitySystemComponentFromActor(MeshComp->GetOwner()) : nullptr)
	{
		ASC->BeginAttackWindow(this, TotalDuration);
	}
	Super::NotifyBegin(MeshComp, Animation, TotalDuration, EventReference);
}

void URPGAttackWindowNotifyState::NotifyEnd(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation,
	const FAnimNotifyEventReference& EventReference)
{
	if (URPGAbilitySystemComponent* ASC = MeshComp
			? URPGAbilitySystemComponent::GetAbilitySystemComponentFromActor(MeshComp->GetOwner()) : nullptr)
	{
		ASC->EndAttackWindow(this);
	}
	Super::NotifyEnd(MeshComp, Animation, EventReference);
}
