#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimNotifies/AnimNotifyState.h"
#include "RPGAttackWindowNotifyState.generated.h"

/** Native parent for WeaponAttackNS; Super keeps its existing Blueprint hit detection intact. */
UCLASS(Blueprintable, meta = (DisplayName = "RPG Attack Window"))
class ACTIONRPG_API URPGAttackWindowNotifyState : public UAnimNotifyState
{
	GENERATED_BODY()

public:
	virtual void NotifyBegin(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation,
		float TotalDuration, const FAnimNotifyEventReference& EventReference) override;
	virtual void NotifyEnd(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation,
		const FAnimNotifyEventReference& EventReference) override;
};
