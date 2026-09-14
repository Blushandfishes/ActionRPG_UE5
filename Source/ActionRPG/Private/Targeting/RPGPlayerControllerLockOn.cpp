#include "RPGPlayerControllerBase.h"
#include "RPGCharacterBase.h"
#include "Targeting/RPGTargetLockComponent.h"
#include "Targeting/RPGLockOnCameraComponent.h"
#include "Targeting/RPGCombatFacingComponent.h"
#include "Targeting/RPGMeleeAssistComponent.h"
#include "Dodge/RPGDodgeComponent.h"
#include "Targeting/RPGLockOnReticleWidget.h"
#include "Components/InputComponent.h"
#include "InputCoreTypes.h"
#include "Engine/World.h"

void ARPGPlayerControllerBase::SetupInputComponent()
{
	Super::SetupInputComponent();
	if (InputComponent)
	{
		// Key bindings coexist with the project's Enhanced Input mapping context.
		InputComponent->BindKey(EKeys::MiddleMouseButton, IE_Pressed, this, &ARPGPlayerControllerBase::ToggleTargetLock);
		InputComponent->BindKey(EKeys::Q, IE_Pressed, this, &ARPGPlayerControllerBase::SwitchLockTargetLeft);
		InputComponent->BindKey(EKeys::E, IE_Pressed, this, &ARPGPlayerControllerBase::SwitchLockTargetRight);
	}
	if (IsLocalController() && !LockOnReticle)
	{
		LockOnReticle = CreateWidget<URPGLockOnReticleWidget>(this, URPGLockOnReticleWidget::StaticClass());
		if (LockOnReticle)
		{
			LockOnReticle->SetVisibility(ESlateVisibility::HitTestInvisible);
			LockOnReticle->AddToViewport(20);
		}
	}
}

bool ARPGPlayerControllerBase::IsLockOnContextActive() const
{
	const ARPGCharacterBase* PlayerCharacter = Cast<ARPGCharacterBase>(GetPawn());
	return bLockOnInputEnabled && IsLocalController() && IsValid(PlayerCharacter)
		&& PlayerCharacter->GetHealth() > 0.f && GetViewTarget() == PlayerCharacter
		&& !bShowMouseCursor && GetWorld() && !GetWorld()->IsPaused();
}

void ARPGPlayerControllerBase::ReleaseLockOnState()
{
	if (ARPGCharacterBase* PlayerCharacter = LockOnCharacter.Get())
	{
		PlayerCharacter->TargetLock->ClearLock();
		PlayerCharacter->LockOnCamera->EndLock();
		PlayerCharacter->CombatFacing->EndLock();
		PlayerCharacter->MeleeAssist->EndAttack();
	}
	bLockOnStateApplied = false;
	MouseSwitchAccumulation = 0.f;
	MouseQuietTime = 0.f;
	bMouseSwitchArmed = true;
}

void ARPGPlayerControllerBase::SynchronizeLockOnState()
{
	ARPGCharacterBase* PlayerCharacter = Cast<ARPGCharacterBase>(GetPawn());
	if (PlayerCharacter != LockOnCharacter.Get())
	{
		ReleaseLockOnState();
		LockOnCharacter = PlayerCharacter;
	}
	if (!IsLockOnContextActive())
	{
		ReleaseLockOnState();
		return;
	}
	// Input/GAS may destroy a target during Super::PlayerTick, before UpdateRotation.
	PlayerCharacter->TargetLock->UpdateTarget(0.f);
	const bool bLocked = PlayerCharacter->TargetLock->IsLockedOn();
	if (bLocked && !bLockOnStateApplied)
	{
		PlayerCharacter->CombatFacing->BeginLock();
		PlayerCharacter->LockOnCamera->BeginLock(this);
		bLockOnStateApplied = true;
	}
	else if (!bLocked && bLockOnStateApplied)
	{
		ReleaseLockOnState();
	}
}

void ARPGPlayerControllerBase::ToggleTargetLock()
{
	if (!IsLockOnContextActive()) { return; }
	SynchronizeLockOnState();
	if (ARPGCharacterBase* PlayerCharacter = LockOnCharacter.Get())
	{
		PlayerCharacter->TargetLock->ToggleLock();
		SynchronizeLockOnState();
	}
}

void ARPGPlayerControllerBase::SwitchLockTargetLeft()
{
	if (IsLockOnContextActive())
	{
		if (ARPGCharacterBase* PlayerCharacter = Cast<ARPGCharacterBase>(GetPawn())) { PlayerCharacter->TargetLock->SwitchTarget(-1.f); }
	}
}

void ARPGPlayerControllerBase::SwitchLockTargetRight()
{
	if (IsLockOnContextActive())
	{
		if (ARPGCharacterBase* PlayerCharacter = Cast<ARPGCharacterBase>(GetPawn())) { PlayerCharacter->TargetLock->SwitchTarget(1.f); }
	}
}

void ARPGPlayerControllerBase::ApplyFreeMovementFacing(FRotator NewRotation)
{
	if (ARPGCharacterBase* PlayerCharacter = Cast<ARPGCharacterBase>(GetPawn()))
	{
		if (!PlayerCharacter->IsTargetLocked() && !PlayerCharacter->Dodge->IsDodging())
		{
			PlayerCharacter->SetActorRotation(NewRotation);
		}
	}
}

void ARPGPlayerControllerBase::UpdateMouseTargetSwitch(float DeltaTime)
{
	float MouseX = 0.f, MouseY = 0.f;
	GetInputMouseDelta(MouseX, MouseY);
	if (FMath::Abs(MouseX) < 0.5f)
	{
		MouseQuietTime += DeltaTime;
		if (MouseQuietTime >= FMath::Max(0.05f, MouseSwitchRearmTime))
		{
			bMouseSwitchArmed = true;
			MouseSwitchAccumulation = 0.f;
		}
		return;
	}
	MouseQuietTime = 0.f;
	if (!bMouseSwitchArmed) { return; }
	// Opposite-direction motion starts a new gesture instead of cancelling a stale one.
	if (MouseX * MouseSwitchAccumulation < 0.f) { MouseSwitchAccumulation = 0.f; }
	MouseSwitchAccumulation += MouseX;
	if (FMath::Abs(MouseSwitchAccumulation) >= FMath::Max(1.f, MouseSwitchThreshold) / FMath::Max(0.1f, TargetSwitchSensitivity))
	{
		if (ARPGCharacterBase* PlayerCharacter = LockOnCharacter.Get())
		{
			PlayerCharacter->TargetLock->SwitchTarget(FMath::Sign(MouseSwitchAccumulation));
		}
		bMouseSwitchArmed = false;
		MouseSwitchAccumulation = 0.f;
	}
}

void ARPGPlayerControllerBase::PlayerTick(float DeltaTime)
{
	if (Cast<ARPGCharacterBase>(GetPawn()) != LockOnCharacter.Get())
	{
		ReleaseLockOnState();
		LockOnCharacter = Cast<ARPGCharacterBase>(GetPawn());
	}
	// Retention must see an expired weak target before presentation clears the lock state.
	if (IsLockOnContextActive())
	{
		if (ARPGCharacterBase* PlayerCharacter = LockOnCharacter.Get()) { PlayerCharacter->TargetLock->UpdateTarget(DeltaTime); }
	}
	SynchronizeLockOnState();
	Super::PlayerTick(DeltaTime);
	SynchronizeLockOnState();
	if (bLockOnStateApplied)
	{
		ARPGCharacterBase* PlayerCharacter = LockOnCharacter.Get();
		UpdateMouseTargetSwitch(DeltaTime);
		// The dodge freezes body direction; lock retention and camera tracking continue above and in UpdateRotation.
		if (PlayerCharacter->Dodge->IsDodging()) { return; }
		PlayerCharacter->MeleeAssist->UpdateAssist(DeltaTime);
		if (PlayerCharacter->MeleeAssist->IsAssisting())
		{
			PlayerCharacter->CombatFacing->UpdateFacing(PlayerCharacter->MeleeAssist->GetAttackTarget(), DeltaTime, PlayerCharacter->MeleeAssist->GetFacingSpeed());
		}
		else if (!PlayerCharacter->MeleeAssist->IsAttackActive())
		{
			PlayerCharacter->CombatFacing->UpdateFacing(PlayerCharacter->GetLockedTarget(), DeltaTime);
		}
	}
}

void ARPGPlayerControllerBase::UpdateRotation(float DeltaTime)
{
	SynchronizeLockOnState();
	if (bLockOnStateApplied)
	{
		ARPGCharacterBase* PlayerCharacter = LockOnCharacter.Get();
		PlayerCharacter->LockOnCamera->UpdateCamera(this, PlayerCharacter->GetLockedTarget(), PlayerCharacter->TargetLock->GetTargetPoint(PlayerCharacter->GetLockedTarget()), DeltaTime);
		// Look input becomes target-switch input while locked; do not also rotate the camera.
		RotationInput = FRotator::ZeroRotator;
		return;
	}
	Super::UpdateRotation(DeltaTime);
}

bool ARPGPlayerControllerBase::SetPause(bool bPause, FCanUnpause CanUnpauseDelegate)
{
	const bool bSucceeded = Super::SetPause(bPause, CanUnpauseDelegate);
	if (bSucceeded && bPause)
	{
		if (ARPGCharacterBase* PlayerCharacter = Cast<ARPGCharacterBase>(GetPawn()))
		{
			PlayerCharacter->Dodge->CancelDodge();
		}
		ReleaseLockOnState();
	}
	return bSucceeded;
}

void ARPGPlayerControllerBase::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	ReleaseLockOnState();
	if (LockOnReticle) { LockOnReticle->RemoveFromParent(); }
	Super::EndPlay(EndPlayReason);
}
