#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "GameplayTagContainer.h"
#include "RPGDodgeComponent.generated.h"

class URPGDodgeConfig;
class URPGDodgeAbility;
class URPGDodgeFeedbackComponent;
class ARPGCharacterBase;

DECLARE_DYNAMIC_MULTICAST_DELEGATE(FRPGDodgeEvent);

/** Single-player dodge lifecycle. Collision is always owned by CharacterMovement. */
UCLASS(ClassGroup=(Combat), meta=(BlueprintSpawnableComponent))
class ACTIONRPG_API URPGDodgeComponent : public UActorComponent
{
	GENERATED_BODY()
public:
	URPGDodgeComponent();
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Combat|Dodge") TObjectPtr<URPGDodgeConfig> Config;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Combat|Dodge") TObjectPtr<URPGDodgeFeedbackComponent> Feedback;
	UPROPERTY(BlueprintAssignable, Category="Combat|Dodge") FRPGDodgeEvent OnDodgeStarted;
	UPROPERTY(BlueprintAssignable, Category="Combat|Dodge") FRPGDodgeEvent OnDodgeEnded;
	UPROPERTY(BlueprintAssignable, Category="Combat|Dodge") FRPGDodgeEvent OnPerfectDodge;
	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category="Combat|Dodge|Debug") int32 PerfectDodgeCount = 0;
	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category="Combat|Dodge|Debug") int32 AvoidedHitCount = 0;
	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category="Combat|Dodge|Debug") FVector DodgeDirection;

	UFUNCTION(BlueprintCallable, Category="Combat|Dodge") bool RequestDodge();
	UFUNCTION(BlueprintPure, Category="Combat|Dodge") bool IsDodging() const { return bDodging; }
	UFUNCTION(BlueprintPure, Category="Combat|Dodge") bool IsInvulnerable() const;
	UFUNCTION(BlueprintPure, Category="Combat|Dodge") bool IsPerfectWindow() const;
	UFUNCTION(BlueprintPure, Category="Combat|Dodge") bool IsCounterReady() const;
	UFUNCTION(BlueprintPure, Category="Combat|Dodge") float GetDodgeElapsed() const;
	UFUNCTION(BlueprintPure, Category="Combat|Dodge") bool CanStartMelee() const;
	UFUNCTION(BlueprintCallable, Category="Combat|Dodge") void CancelDodge(bool bClearCounter = true);
	bool PrepareForAbility(const FGameplayTagContainer& AbilityTags);
	/** Input arbitration may consume a ready dodge before an attack/weapon request. */
	bool TryStartBufferedDodge();
	FTransform ProcessRootMotion(const FTransform& WorldRootMotion, float DeltaSeconds);
	bool TryAvoidHit(AActor* Source, const FGuid& AttackId, bool bCanPerfect, bool bUndodgeable = false, bool bContinuous = false);
	float ConsumeCounterBonus();
	bool StartDodge(URPGDodgeAbility* Ability);
	void NotifyAbilityEnded(URPGDodgeAbility* Ability);

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* TickFunction) override;

private:
	friend struct FRPGDodgeTestAccess;
	ARPGCharacterBase* GetCharacter() const;
	bool HasValidContext() const;
	bool CanBeginNow() const;
	bool ActivateDodge();
	FVector ReadDodgeDirection() const;
	void FinishDodge(bool bCancelled, bool bClearCounter);
	void UpdateTags();
	double Now() const;
	UPROPERTY(Transient) TObjectPtr<URPGDodgeAbility> ActiveAbility;
	TWeakObjectPtr<AController> DodgeController;
	FVector BufferedDirection;
	double StartedAt = 0.;
	double BufferedUntil = -1.;
	double CounterUntil = -1.;
	float TravelElapsed = 0.f;
	bool bDodging = false;
	bool bRewardedThisDodge = false;
	// IDs survive dodge end so the same blocked swing cannot hit on its last trace frame.
	TMap<FGuid, double> AvoidedAttacks;
};
