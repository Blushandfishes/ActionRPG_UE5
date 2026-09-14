#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "RPGCombatFacingComponent.generated.h"

class ACharacter;

/** Lock-on locomotion orientation, separated from target selection and attack displacement. */
UCLASS(ClassGroup=(Combat), meta=(BlueprintSpawnableComponent))
class ACTIONRPG_API URPGCombatFacingComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	URPGCombatFacingComponent();

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Lock On|Facing", meta=(ClampMin="0.0", Units="deg/s"))
	float CharacterTurnSpeed = 420.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Lock On|Facing", meta=(ClampMin="0.0", Units="deg"))
	float TurnDeadZone = 1.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Lock On|Facing", meta=(ClampMin="1.0", Units="cm"))
	float MinFacingDistance = 35.0f;

	UFUNCTION(BlueprintCallable, Category="Lock On|Facing")
	void BeginLock();

	UFUNCTION(BlueprintCallable, Category="Lock On|Facing")
	void EndLock();

	/**
	 * Root motion keeps its own rotation unless the caller explicitly owns an attack startup window.
	 * When allowing it, the movement component must suppress the montage's root rotation that frame.
	 */
	UFUNCTION(BlueprintPure, Category="Lock On|Facing")
	bool ShouldOverrideFacing(bool bAllowDuringRootMotion = false) const;

	/**
	 * A positive SpeedOverride explicitly enables facing during the attack startup window, including
	 * root motion. Its caller must ensure montage root rotation is suppressed during that window.
	 */
	UFUNCTION(BlueprintCallable, Category="Lock On|Facing")
	void UpdateFacing(AActor* Target, float DeltaTime, float SpeedOverride = 0.0f);

	/** A camera-relative input vector, clamped to unit length. Does not move the character. */
	UFUNCTION(BlueprintPure, Category="Lock On|Facing")
	FVector GetLockedMovementDirection(float Forward, float Right, AActor* Target) const;

protected:
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	TWeakObjectPtr<ACharacter> LockedCharacter;
	bool bLockActive = false;
	bool bSavedOrientRotationToMovement = false;
	bool bSavedUseControllerDesiredRotation = false;
	bool bSavedUseControllerRotationYaw = false;
};
