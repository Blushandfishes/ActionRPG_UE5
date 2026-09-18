#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "RPGTargetLockComponent.generated.h"

class APlayerController;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FRPGOnLockTargetChanged, AActor*, PreviousTarget, AActor*, NewTarget);

/**
 * Local-player target acquisition and retention only. Camera, facing and attack assistance consume GetTarget().
 * The owning player controller drives UpdateTarget before updating those consumers, so this component does not tick.
 */
UCLASS(ClassGroup = (Combat), meta = (BlueprintSpawnableComponent))
class ACTIONRPG_API URPGTargetLockComponent : public UActorComponent
{

	GENERATED_BODY()

public:
	URPGTargetLockComponent();

	UFUNCTION(BlueprintPure, Category = "Combat|Lock On")
	AActor* GetTarget() const;

	UFUNCTION(BlueprintPure, Category = "Combat|Lock On")
	bool IsLockedOn() const;

	/** Toggle the lock. Returns whether there is a valid target after the operation. */
	UFUNCTION(BlueprintCallable, Category = "Combat|Lock On")
	bool ToggleLock();

	/** Positive switches right, negative left. No wrap-around; returns true only when the target changed. */
	UFUNCTION(BlueprintCallable, Category = "Combat|Lock On")
	bool SwitchTarget(float Direction);

	UFUNCTION(BlueprintCallable, Category = "Combat|Lock On")
	void ClearLock();

	UFUNCTION(BlueprintCallable, Category = "Combat|Lock On")
	void UpdateTarget(float DeltaTime);

	/** Semantic eligibility only; distance, acquisition angle and visibility are checked separately. */
	UFUNCTION(BlueprintPure, Category = "Combat|Lock On")
	bool IsTargetEligible(AActor* Candidate) const;

	UFUNCTION(BlueprintPure, Category = "Combat|Lock On")
	bool HasLineOfSight(AActor* Candidate) const;

	UFUNCTION(BlueprintPure, Category = "Combat|Lock On")
	FVector GetTargetPoint(AActor* Candidate) const;

	UPROPERTY(BlueprintAssignable, Category = "Combat|Lock On")
	FRPGOnLockTargetChanged OnTargetChanged;

	/** Acquisition radius from the player capsule centre, in centimetres. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Combat|Lock On|Selection", meta = (ClampMin = "1", Units = "cm"))
	float MaxLockDistance = 1800.f;

	/** Half angle about the actual camera forward vector, in degrees. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Combat|Lock On|Selection", meta = (ClampMin = "1", ClampMax = "89", Units = "deg"))
	float MaxLockAngle = 85.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Combat|Lock On|Selection", meta = (ClampMin = "0"))
	float DistanceWeight = 0.35f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Combat|Lock On|Selection", meta = (ClampMin = "0"))
	float AngleWeight = 0.65f;

	/** Existing locks may move outside the acquisition radius before they break. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Combat|Lock On|Retention", meta = (ClampMin = "1"))
	float BreakDistanceMultiplier = 1.2f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Combat|Lock On|Retention", meta = (ClampMin = "0", Units = "s"))
	float OcclusionTolerance = 0.65f;

	/** Expensive visibility checks run at 10 Hz; semantic validity and distance are checked every frame. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Combat|Lock On|Retention", meta = (ClampMin = "0.01", ClampMax = "0.25", Units = "s"))
	float VisibilityCheckInterval = 0.1f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Combat|Lock On|Switching", meta = (ClampMin = "0", Units = "s"))
	float SwitchCooldown = 0.35f;

	/** Ignore nearly superimposed targets when processing a directional switch. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Combat|Lock On|Switching", meta = (ClampMin = "0.1", ClampMax = "30", Units = "deg"))
	float MinimumSwitchSeparation = 3.f;

private:
	friend struct FRPGMeleeRetargetTestAccess;

	struct FCandidate
	{
		AActor* Actor = nullptr;
		float Score = 0.f;
		float ViewAngle = 0.f;
		FString StableName;
	};

	APlayerController* GetLocalPlayerController() const;
	void GatherCandidates(TArray<FCandidate>& OutCandidates, AActor* ExcludedTarget = nullptr) const;
	AActor* FindBestTarget(AActor* ExcludedTarget = nullptr) const;
	void SetTarget(AActor* NewTarget);

	UPROPERTY(Transient)
	TWeakObjectPtr<AActor> CurrentTarget;

	// Separate from the weak pointer so a destroyed target still triggers one replacement attempt.
	bool bLockActive = false;
	bool bLastVisibility = true;
	float OccludedTime = 0.f;
	float TimeSinceVisibilityCheck = 0.f;
	float SwitchCooldownRemaining = 0.f;
};
