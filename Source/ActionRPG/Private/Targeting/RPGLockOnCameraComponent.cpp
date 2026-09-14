#include "Targeting/RPGLockOnCameraComponent.h"

#include "Camera/CameraComponent.h"
#include "GameFramework/Character.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/SpringArmComponent.h"

namespace RPGLockCamera
{
	float StepAngle(float Current, float Desired, float Alpha, float MaxStep, float DeadZone)
	{
		const float Error = FMath::FindDeltaAngleDegrees(Current, Desired);
		if (FMath::Abs(Error) <= FMath::Max(0.0f, DeadZone))
		{
			return FRotator::NormalizeAxis(Current);
		}
		return FRotator::NormalizeAxis(Current + FMath::Clamp(Error * Alpha, -MaxStep, MaxStep));
	}
}

URPGLockOnCameraComponent::URPGLockOnCameraComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
}

USpringArmComponent* URPGLockOnCameraComponent::FindCameraSpringArm() const
{
	if (!GetOwner())
	{
		return nullptr;
	}

	// Prefer the active camera's actual boom, without depending on a Blueprint component name.
	TArray<UCameraComponent*> Cameras;
	GetOwner()->GetComponents(Cameras);
	for (const UCameraComponent* Camera : Cameras)
	{
		if (!Camera || !Camera->IsActive())
		{
			continue;
		}
		for (USceneComponent* Parent = Camera->GetAttachParent(); Parent; Parent = Parent->GetAttachParent())
		{
			if (USpringArmComponent* Arm = Cast<USpringArmComponent>(Parent))
			{
				return Arm;
			}
		}
	}
	return GetOwner()->FindComponentByClass<USpringArmComponent>();
}

void URPGLockOnCameraComponent::BeginLock(APlayerController* PlayerController)
{
	if (bLockActive || !IsValid(PlayerController) || !IsValid(GetOwner()))
	{
		return;
	}

	bLockActive = true;
	bHasSmoothedTargetPoint = false;
	CameraSpringArm = FindCameraSpringArm();
	if (USpringArmComponent* Arm = CameraSpringArm.Get())
	{
		bSavedUsePawnControlRotation = Arm->bUsePawnControlRotation;
		bSavedInheritPitch = Arm->bInheritPitch;
		bSavedInheritYaw = Arm->bInheritYaw;
		bSavedInheritRoll = Arm->bInheritRoll;
		bSavedCameraRotationLag = Arm->bEnableCameraRotationLag;

		// Transfer the currently rendered orientation, including existing lag, into the
		// tracker. This removes the second rotation smoother without an entry snap.
		FRotator CurrentView = Arm->GetSocketTransform(USpringArmComponent::SocketName, RTS_World).Rotator();
		CurrentView.Roll = 0.0f;
		PlayerController->SetControlRotation(CurrentView);
		Arm->bUsePawnControlRotation = true;
		Arm->bInheritPitch = true;
		Arm->bInheritYaw = true;
		Arm->bInheritRoll = true;
		Arm->bEnableCameraRotationLag = false;
		Arm->PreviousDesiredRot = CurrentView;
	}
}

void URPGLockOnCameraComponent::EndLock()
{
	if (!bLockActive)
	{
		return;
	}

	if (USpringArmComponent* Arm = CameraSpringArm.Get())
	{
		const FRotator CurrentView = Arm->GetSocketTransform(USpringArmComponent::SocketName, RTS_World).Rotator();
		Arm->bUsePawnControlRotation = bSavedUsePawnControlRotation;
		Arm->bInheritPitch = bSavedInheritPitch;
		Arm->bInheritYaw = bSavedInheritYaw;
		Arm->bInheritRoll = bSavedInheritRoll;

		// Keep the final view when restoring a boom that did not use control rotation.
		// Restoring its pre-lock relative rotation would visibly jump the camera.
		Arm->SetWorldRotation(CurrentView);
		if (!Arm->IsUsingAbsoluteRotation())
		{
			FRotator RelativeRotation = Arm->GetRelativeRotation();
			if (!bSavedInheritPitch) { RelativeRotation.Pitch = CurrentView.Pitch; }
			if (!bSavedInheritYaw) { RelativeRotation.Yaw = CurrentView.Yaw; }
			if (!bSavedInheritRoll) { RelativeRotation.Roll = CurrentView.Roll; }
			Arm->SetRelativeRotation(RelativeRotation);
		}
		Arm->PreviousDesiredRot = CurrentView;
		Arm->bEnableCameraRotationLag = bSavedCameraRotationLag;
	}

	CameraSpringArm.Reset();
	bLockActive = false;
	bHasSmoothedTargetPoint = false;
}

void URPGLockOnCameraComponent::UpdateCamera(APlayerController* PlayerController, AActor* Target,
	const FVector& TargetPoint, float DeltaTime)
{
	if (!bLockActive || !IsValid(PlayerController) || !IsValid(Target) || !IsValid(GetOwner())
		|| !FMath::IsFinite(DeltaTime) || DeltaTime <= 0.0f || TargetPoint.ContainsNaN())
	{
		return;
	}

	// A long frame must never turn an entire lock-on acquisition into one visible snap.
	const float StepTime = FMath::Min(DeltaTime, 0.05f);
	if (!bHasSmoothedTargetPoint)
	{
		SmoothedTargetPoint = TargetPoint;
		bHasSmoothedTargetPoint = true;
	}
	else
	{
		const float PointAlpha = 1.0f - FMath::Exp(-FMath::Max(0.0f, TargetPointSmoothingSpeed) * StepTime);
		SmoothedTargetPoint = FMath::Lerp(SmoothedTargetPoint, TargetPoint, PointAlpha);
	}

	// Camera collision changes the socket position abruptly. Aim from the stable boom
	// pivot instead, so a wall retraction cannot feed back into the camera's own yaw.
	FVector Pivot = GetOwner()->GetActorLocation();
	if (const USpringArmComponent* Arm = CameraSpringArm.Get())
	{
		Pivot = Arm->GetComponentLocation() + Arm->TargetOffset;
	}
	else if (const ACharacter* Character = Cast<ACharacter>(GetOwner()))
	{
		Pivot.Z += Character->BaseEyeHeight;
	}

	const FVector Aim = SmoothedTargetPoint - Pivot;
	const FRotator Current = PlayerController->GetControlRotation().GetNormalized();
	const float PlanarDistance = Aim.Size2D();
	const float ActualTargetDistance = FVector::Dist2D(GetOwner()->GetActorLocation(), Target->GetActorLocation());
	const float FreezeDistance = FMath::Max(1.0f, YawFreezeDistance);
	const float DesiredYaw = PlanarDistance > FreezeDistance && ActualTargetDistance > FreezeDistance
		? FMath::RadiansToDegrees(FMath::Atan2(Aim.Y, Aim.X)) : Current.Yaw;
	const float PitchFloor = FMath::Clamp(FMath::Min(MinPitch, MaxPitch), -85.0f, 85.0f);
	const float PitchCeiling = FMath::Clamp(FMath::Max(MinPitch, MaxPitch), -85.0f, 85.0f);
	const float DesiredPitch = FMath::Clamp(FMath::RadiansToDegrees(FMath::Atan2(Aim.Z,
		FMath::Max(PlanarDistance, FMath::Max(50.0f, MinimumAimDistance)))), PitchFloor, PitchCeiling);
	const float Alpha = 1.0f - FMath::Exp(-FMath::Max(0.0f, CameraTrackingSpeed) * StepTime);

	FRotator Next = Current;
	Next.Yaw = RPGLockCamera::StepAngle(Current.Yaw, DesiredYaw, Alpha,
		FMath::Max(0.0f, MaxCameraYawSpeed) * StepTime, CameraDeadZoneDegrees);
	Next.Pitch = RPGLockCamera::StepAngle(Current.Pitch, DesiredPitch, Alpha,
		FMath::Max(0.0f, MaxCameraPitchSpeed) * StepTime, CameraDeadZoneDegrees);
	// Desired pitch is clamped above; approach it gradually even when the initial view
	// started outside the lock-on range, instead of snapping to a boundary on entry.
	Next.Roll = 0.0f;
	PlayerController->SetControlRotation(Next);
}

void URPGLockOnCameraComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	EndLock();
	Super::EndPlay(EndPlayReason);
}
