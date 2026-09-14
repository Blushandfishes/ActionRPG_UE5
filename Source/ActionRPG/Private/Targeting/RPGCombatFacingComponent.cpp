#include "Targeting/RPGCombatFacingComponent.h"

#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/Controller.h"

URPGCombatFacingComponent::URPGCombatFacingComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
}

void URPGCombatFacingComponent::BeginLock()
{
	ACharacter* Character = Cast<ACharacter>(GetOwner());
	if (bLockActive || !IsValid(Character) || !Character->GetCharacterMovement())
	{
		return;
	}

	LockedCharacter = Character;
	UCharacterMovementComponent* Movement = Character->GetCharacterMovement();
	bSavedOrientRotationToMovement = Movement->bOrientRotationToMovement;
	bSavedUseControllerDesiredRotation = Movement->bUseControllerDesiredRotation;
	bSavedUseControllerRotationYaw = Character->bUseControllerRotationYaw;
	Movement->bOrientRotationToMovement = false;
	Movement->bUseControllerDesiredRotation = false;
	Character->bUseControllerRotationYaw = false;
	bLockActive = true;
}

void URPGCombatFacingComponent::EndLock()
{
	if (!bLockActive)
	{
		return;
	}
	if (ACharacter* Character = LockedCharacter.Get())
	{
		if (UCharacterMovementComponent* Movement = Character->GetCharacterMovement())
		{
			Movement->bOrientRotationToMovement = bSavedOrientRotationToMovement;
			Movement->bUseControllerDesiredRotation = bSavedUseControllerDesiredRotation;
		}
		Character->bUseControllerRotationYaw = bSavedUseControllerRotationYaw;
	}
	LockedCharacter.Reset();
	bLockActive = false;
}

bool URPGCombatFacingComponent::ShouldOverrideFacing(bool bAllowDuringRootMotion) const
{
	const ACharacter* Character = LockedCharacter.Get();
	const UCharacterMovementComponent* Movement = Character ? Character->GetCharacterMovement() : nullptr;
	return bLockActive && Movement && (bAllowDuringRootMotion || (!Character->IsPlayingRootMotion()
		&& !Movement->HasAnimRootMotion() && !Movement->HasRootMotionSources()));
}

void URPGCombatFacingComponent::UpdateFacing(AActor* Target, float DeltaTime, float SpeedOverride)
{
	if (!IsValid(Target) || !ShouldOverrideFacing(SpeedOverride > 0.0f) || !FMath::IsFinite(DeltaTime) || DeltaTime <= 0.0f)
	{
		return;
	}

	ACharacter* Character = LockedCharacter.Get();
	FVector ToTarget = Target->GetActorLocation() - Character->GetActorLocation();
	ToTarget.Z = 0.0f;
	if (ToTarget.SizeSquared() <= FMath::Square(FMath::Max(1.0f, MinFacingDistance)))
	{
		return;
	}

	FRotator Rotation = Character->GetActorRotation();
	const float DesiredYaw = FMath::RadiansToDegrees(FMath::Atan2(ToTarget.Y, ToTarget.X));
	const float Error = FMath::FindDeltaAngleDegrees(Rotation.Yaw, DesiredYaw);
	if (FMath::Abs(Error) <= FMath::Max(0.0f, TurnDeadZone))
	{
		return;
	}
	const float TurnSpeed = FMath::Max(0.0f, SpeedOverride > 0.0f ? SpeedOverride : CharacterTurnSpeed);
	const float MaxStep = TurnSpeed * FMath::Min(DeltaTime, 0.05f);
	Rotation.Yaw = FRotator::NormalizeAxis(Rotation.Yaw + FMath::Clamp(Error, -MaxStep, MaxStep));
	Character->SetActorRotation(Rotation);
}

FVector URPGCombatFacingComponent::GetLockedMovementDirection(float Forward, float Right, AActor* Target) const
{
	const ACharacter* Character = LockedCharacter.IsValid() ? LockedCharacter.Get() : Cast<ACharacter>(GetOwner());
	if (!Character || !FMath::IsFinite(Forward) || !FMath::IsFinite(Right))
	{
		return FVector::ZeroVector;
	}

	// Camera yaw avoids an actor-rotation -> movement -> actor-rotation feedback loop.
	// Target is only a fallback for an unpossessed character without a control rotation.
	float MovementYaw = Character->GetActorRotation().Yaw;
	if (const AController* Controller = Character->GetController())
	{
		MovementYaw = Controller->GetControlRotation().Yaw;
	}
	else if (IsValid(Target))
	{
		const FVector ToTarget = Target->GetActorLocation() - Character->GetActorLocation();
		if (ToTarget.SizeSquared2D() > FMath::Square(FMath::Max(1.0f, MinFacingDistance)))
		{
			MovementYaw = FMath::RadiansToDegrees(FMath::Atan2(ToTarget.Y, ToTarget.X));
		}
	}

	const FRotationMatrix Basis(FRotator(0.0f, MovementYaw, 0.0f));
	return (Basis.GetUnitAxis(EAxis::X) * Forward + Basis.GetUnitAxis(EAxis::Y) * Right).GetClampedToMaxSize(1.0f);
}

void URPGCombatFacingComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	EndLock();
	Super::EndPlay(EndPlayReason);
}
