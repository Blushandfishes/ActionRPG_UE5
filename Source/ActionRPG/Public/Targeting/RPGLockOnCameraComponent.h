#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "RPGLockOnCameraComponent.generated.h"

class APlayerController;
class USpringArmComponent;

/** Owns only camera tracking. The lock-on coordinator calls UpdateCamera explicitly. */
UCLASS(ClassGroup=(Combat), meta=(BlueprintSpawnableComponent))
class ACTIONRPG_API URPGLockOnCameraComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	URPGLockOnCameraComponent();

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Lock On|Camera", meta=(ClampMin="0.0"))
	float CameraTrackingSpeed = 6.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Lock On|Camera", meta=(ClampMin="0.0", Units="deg/s"))
	float MaxCameraYawSpeed = 150.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Lock On|Camera", meta=(ClampMin="0.0", Units="deg/s"))
	float MaxCameraPitchSpeed = 90.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Lock On|Camera", meta=(ClampMin="-85.0", ClampMax="85.0", Units="deg"))
	float MinPitch = -40.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Lock On|Camera", meta=(ClampMin="-85.0", ClampMax="85.0", Units="deg"))
	float MaxPitch = 25.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Lock On|Camera", meta=(ClampMin="0.0", Units="deg"))
	float CameraDeadZoneDegrees = 0.5f;

	/** Smooth the target's body position; switching targets does not reset this filter. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Lock On|Camera", meta=(ClampMin="0.0"))
	float TargetPointSmoothingSpeed = 12.0f;

	/** Prevent steep pitch changes when the target is directly beside or above the pawn. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Lock On|Camera", meta=(ClampMin="50.0", Units="cm"))
	float MinimumAimDistance = 250.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Lock On|Camera", meta=(ClampMin="1.0", Units="cm"))
	float YawFreezeDistance = 35.0f;

	UFUNCTION(BlueprintCallable, Category="Lock On|Camera")
	void BeginLock(APlayerController* PlayerController);

	UFUNCTION(BlueprintCallable, Category="Lock On|Camera")
	void EndLock();

	UFUNCTION(BlueprintCallable, Category="Lock On|Camera")
	void UpdateCamera(APlayerController* PlayerController, AActor* Target, const FVector& TargetPoint, float DeltaTime);

protected:
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	USpringArmComponent* FindCameraSpringArm() const;
	TWeakObjectPtr<USpringArmComponent> CameraSpringArm;
	FVector SmoothedTargetPoint = FVector::ZeroVector;
	bool bHasSmoothedTargetPoint = false;
	bool bLockActive = false;
	bool bSavedUsePawnControlRotation = false;
	bool bSavedInheritPitch = true;
	bool bSavedInheritYaw = true;
	bool bSavedInheritRoll = true;
	bool bSavedCameraRotationLag = false;
};
