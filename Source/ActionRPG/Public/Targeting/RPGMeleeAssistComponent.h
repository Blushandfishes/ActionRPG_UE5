#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "RPGMeleeAssistComponent.generated.h"

class ARPGCharacterBase;
class UAnimMontage;
class URPGTargetLockComponent;

/**
 * Bounded melee startup assistance. The facing component owns rotation; this component only supplies its window/speed
 * and prevents animation root rotation from competing with it. Target identity is frozen for each combo section.
 */
UCLASS(ClassGroup = (Combat), meta = (BlueprintSpawnableComponent))
class ACTIONRPG_API URPGMeleeAssistComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	URPGMeleeAssistComponent();

	UFUNCTION(BlueprintCallable, Category = "Combat|Melee Assist")
	void BeginAttack(AActor* Target, UAnimMontage* Montage = nullptr, float PlayRate = 1.f);

	UFUNCTION(BlueprintCallable, Category = "Combat|Melee Assist")
	void EndAttack();

	/** Driven by the local player controller before its facing update. */
	UFUNCTION(BlueprintCallable, Category = "Combat|Melee Assist")
	void UpdateAssist(float DeltaTime);

	/** Only the short startup window, even if the montage continues to play. */
	UFUNCTION(BlueprintPure, Category = "Combat|Melee Assist")
	bool IsAssisting() const;

	UFUNCTION(BlueprintPure, Category = "Combat|Melee Assist")
	bool IsAttackActive() const;

	UFUNCTION(BlueprintPure, Category = "Combat|Melee Assist")
	float GetFacingSpeed() const;

	UFUNCTION(BlueprintPure, Category = "Combat|Melee Assist")
	AActor* GetAttackTarget() const;

	UFUNCTION(BlueprintPure, Category = "Combat|Melee Assist")
	UAnimMontage* GetAttackMontage() const;

	/** Native task ownership token; two plays of the same montage still own different attacks. */
	uint64 GetAttackSerial() const { return AttackSerial; }
	void NotifyAttackBlendingOut(uint64 Serial);
	void NotifyAttackMontageEnded(uint64 Serial);

	/** TargetLock calls this before committing a successful manual switch; apply only at the next combo startup. */
	void QueueTargetForNextCombo(AActor* Target);

	/** Maximum centre-to-centre distance for extra translation; facing assistance may begin farther away. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Combat|Melee Assist", meta = (ClampMin = "0", Units = "cm"))
	float AttackAssistDistance = 220.f;

	/** Must be satisfied both at attack start and at every assisted step; large turns get no translation. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Combat|Melee Assist", meta = (ClampMin = "0", ClampMax = "60", Units = "deg"))
	float AttackAssistMaxAngle = 25.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Combat|Melee Assist", meta = (ClampMin = "0", Units = "cm"))
	float MaxAssistDisplacement = 45.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Combat|Melee Assist", meta = (ClampMin = "0", Units = "cm/s"))
	float AssistSpeed = 160.f;

	/** Montage timeline seconds, divided by instance play rate * montage asset RateScale for the startup window. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Combat|Melee Assist", meta = (ClampMin = "0", ClampMax = "0.5", Units = "s"))
	float WindupDuration = 0.18f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Combat|Melee Assist", meta = (ClampMin = "0", Units = "deg/s"))
	float AttackFacingSpeed = 540.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Combat|Melee Assist", meta = (ClampMin = "0", Units = "cm"))
	float CapsuleSafetyGap = 12.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Combat|Melee Assist", meta = (ClampMin = "0", Units = "cm"))
	float MaxAssistHeightDifference = 60.f;

	/** Only these combo sections restart startup assistance. Empty allows every newly visited section. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Combat|Melee Assist")
	TArray<FName> AssistedComboSections = { TEXT("Combo1"), TEXT("Combo2"), TEXT("Combo3"), TEXT("Combo4"), TEXT("Combo5") };

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	friend struct FRPGMeleeRetargetTestAccess;

	ARPGCharacterBase* GetPlayerCharacter() const;
	void InstallRootMotionFilter();
	void StartWindup(float PlayRate);
	void UpdateMontageState();
	bool ApplyPendingComboTarget();
	bool GetTargetGap(FVector& Direction, float& Gap) const;
	bool CanAddTranslation(FVector& Direction, float& Gap) const;
	float GetExtraStepBudget(float DeltaTime, float ExistingApproach) const;
	FTransform ProcessRootMotion(const FTransform& WorldRootMotion, UCharacterMovementComponent* Movement, float DeltaSeconds);

	UPROPERTY(Transient)
	TWeakObjectPtr<AActor> AttackTarget;

	UPROPERTY(Transient)
	TWeakObjectPtr<AActor> PendingComboTarget;

	UPROPERTY(Transient)
	TWeakObjectPtr<UAnimMontage> AttackMontage;

	UPROPERTY(Transient)
	TWeakObjectPtr<UCharacterMovementComponent> FilteredMovement;

	UPROPERTY(Transient)
	TWeakObjectPtr<URPGTargetLockComponent> TargetLock;

	FOnProcessRootMotion PreviousRootMotionProcessor;
	bool bAttackActive = false;
	bool bTranslationEligibleAtStart = false;
	bool bMontageRequired = false;
	bool bMontageBlendingOut = false;
	bool bMontageEnded = false;
	bool bUseAnimationRootMotion = false;
	uint64 AttackSerial = 0;
	uint64 LastProtectedFrame = 0;
	int32 MontageInstanceID = INDEX_NONE;
	FName LastMontageSection = NAME_None;
	float LastMontagePosition = -1.f;
	TSet<FName> AssistedSections;
	float AttackElapsed = 0.f;
	float WindupElapsed = 0.f;
	float ActiveWindupDuration = 0.f;
	float MaxAttackDuration = 0.f;
	float ExtraDisplacementUsed = 0.f;
	float ExtraDisplacementThisFrame = 0.f;
	FVector LastTargetDirection = FVector::ForwardVector;
};
