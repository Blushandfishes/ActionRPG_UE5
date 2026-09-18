#include "Targeting/RPGMeleeAssistComponent.h"

#include "RPGCharacterBase.h"
#include "Dodge/RPGDodgeComponent.h"
#include "Targeting/RPGTargetLockComponent.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "GameFramework/PlayerController.h"

URPGMeleeAssistComponent::URPGMeleeAssistComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
}

void URPGMeleeAssistComponent::BeginPlay()
{
	Super::BeginPlay();
	TargetLock = GetOwner()->FindComponentByClass<URPGTargetLockComponent>();
	InstallRootMotionFilter();
}

void URPGMeleeAssistComponent::InstallRootMotionFilter()
{
	ARPGCharacterBase* Character = Cast<ARPGCharacterBase>(GetOwner());
	UCharacterMovementComponent* Movement = Character ? Character->GetCharacterMovement() : nullptr;
	if (!Movement || FilteredMovement.IsValid())
	{
		return;
	}
	FilteredMovement = Movement;
	PreviousRootMotionProcessor = Movement->ProcessRootMotionPostConvertToWorld;
	Movement->ProcessRootMotionPostConvertToWorld.BindUObject(this, &URPGMeleeAssistComponent::ProcessRootMotion);
}

void URPGMeleeAssistComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	EndAttack();
	if (UCharacterMovementComponent* Movement = FilteredMovement.Get())
	{
		// Do not overwrite a processor installed by another system after ours.
		if (Movement->ProcessRootMotionPostConvertToWorld.IsBoundToObject(this))
		{
			Movement->ProcessRootMotionPostConvertToWorld = PreviousRootMotionProcessor;
		}
	}
	PreviousRootMotionProcessor.Unbind();
	FilteredMovement.Reset();
	Super::EndPlay(EndPlayReason);
}

ARPGCharacterBase* URPGMeleeAssistComponent::GetPlayerCharacter() const
{
	ARPGCharacterBase* Character = Cast<ARPGCharacterBase>(GetOwner());
	APlayerController* Controller = Character ? Cast<APlayerController>(Character->GetController()) : nullptr;
	return Character && Controller && Controller->IsLocalController() && Character->GetHealth() > 0.f ? Character : nullptr;
}

void URPGMeleeAssistComponent::BeginAttack(AActor* Target, UAnimMontage* Montage, float PlayRate)
{
	EndAttack();
	ARPGCharacterBase* Character = GetPlayerCharacter();
	if (!Character || Character->Dodge->IsDodging())
	{
		return;
	}
	if (!TargetLock.IsValid())
	{
		TargetLock = Character->FindComponentByClass<URPGTargetLockComponent>();
	}
	URPGTargetLockComponent* Lock = TargetLock.Get();
	if (!Lock || !Lock->IsLockedOn() || !Lock->IsTargetEligible(Target))
	{
		return;
	}
	InstallRootMotionFilter();
	AttackTarget = Target;
	AttackMontage = Montage;
	bAttackActive = true;
	++AttackSerial;
	if (AttackSerial == 0) { ++AttackSerial; }
	bMontageRequired = Montage != nullptr;
	// UE advances mixed montages through the root-motion pipeline even during in-place segments:
	// ExtractRootMotionFromTrackRange returns identity, which Advance still accumulates as root motion.
	// Keep one route for the whole montage so identity frames receive assistance here without a second sweep.
	bUseAnimationRootMotion = Montage && Montage->HasRootMotion();
	const float EffectivePlayRate = FMath::Max(0.01f, FMath::Abs(PlayRate * (Montage ? Montage->RateScale : 1.f)));
	MaxAttackDuration = Montage ? Montage->GetPlayLength() / EffectivePlayRate + 1.f : FMath::Clamp(WindupDuration, 0.f, 0.5f) / EffectivePlayRate;
	if (UAnimInstance* AnimInstance = Character->GetMesh()->GetAnimInstance())
	{
		if (FAnimMontageInstance* Instance = Montage ? AnimInstance->GetActiveInstanceForMontage(Montage) : nullptr)
		{
			MontageInstanceID = Instance->GetInstanceID();
			LastMontageSection = Instance->GetCurrentSection();
			LastMontagePosition = Instance->GetPosition();
			AssistedSections.Add(Instance->GetCurrentSection());
		}
	}
	LastTargetDirection = (Target->GetActorLocation() - Character->GetActorLocation()).GetSafeNormal2D();
	if (LastTargetDirection.IsNearlyZero())
	{
		LastTargetDirection = Character->GetActorForwardVector().GetSafeNormal2D();
	}
	StartWindup(PlayRate);
}

void URPGMeleeAssistComponent::QueueTargetForNextCombo(AActor* Target)
{
	// Observe a section entered by animation evaluation before this input. A new switch must not redirect it.
	// TargetLock commits its new target after this call, so an older request can still enter that section first.
	UpdateMontageState();
	const URPGTargetLockComponent* Lock = TargetLock.Get();
	if (bAttackActive && bMontageRequired && !bMontageBlendingOut && !bMontageEnded
		&& Lock && Lock->IsLockedOn() && Lock->IsTargetEligible(Target))
	{
		PendingComboTarget = Target;
	}
}

bool URPGMeleeAssistComponent::ApplyPendingComboTarget()
{
	AActor* Target = PendingComboTarget.Get();
	PendingComboTarget.Reset();
	const URPGTargetLockComponent* Lock = TargetLock.Get();
	ARPGCharacterBase* Character = GetPlayerCharacter();
	if (Character && Lock && Lock->IsLockedOn() && Lock->GetTarget() == Target && Lock->IsTargetEligible(Target))
	{
		AttackTarget = Target;
		LastTargetDirection = (Target->GetActorLocation() - Character->GetActorLocation()).GetSafeNormal2D();
		if (LastTargetDirection.IsNearlyZero())
		{
			LastTargetDirection = Character->GetActorForwardVector().GetSafeNormal2D();
		}
		return true;
	}
	return false;
}

void URPGMeleeAssistComponent::StartWindup(float PlayRate)
{
	WindupElapsed = 0.f;
	const UAnimMontage* Montage = AttackMontage.Get();
	// GetPlayRate() on a montage instance excludes the asset's RateScale. UE multiplies both when advancing.
	// Applying the same conversion here covers both the initial attack and later combo-section windups.
	const float EffectivePlayRate = FMath::Max(0.01f, FMath::Abs(PlayRate * (Montage ? Montage->RateScale : 1.f)));
	ActiveWindupDuration = FMath::Clamp(WindupDuration, 0.f, 0.5f) / EffectivePlayRate;
	ExtraDisplacementUsed = 0.f;
	// Freeze each section's eligibility: a large initial error must never later turn into a lunge.
	bTranslationEligibleAtStart = true;
	FVector Direction;
	float Gap = 0.f;
	bTranslationEligibleAtStart = CanAddTranslation(Direction, Gap);
}

void URPGMeleeAssistComponent::EndAttack()
{
	bAttackActive = false;
	bTranslationEligibleAtStart = false;
	bMontageRequired = false;
	bMontageBlendingOut = false;
	bMontageEnded = false;
	bUseAnimationRootMotion = false;
	LastProtectedFrame = 0;
	MontageInstanceID = INDEX_NONE;
	LastMontageSection = NAME_None;
	LastMontagePosition = -1.f;
	AssistedSections.Reset();
	AttackElapsed = 0.f;
	WindupElapsed = 0.f;
	ActiveWindupDuration = 0.f;
	MaxAttackDuration = 0.f;
	ExtraDisplacementUsed = 0.f;
	ExtraDisplacementThisFrame = 0.f;
	AttackTarget.Reset();
	PendingComboTarget.Reset();
	AttackMontage.Reset();
}

bool URPGMeleeAssistComponent::IsAssisting() const
{
	const URPGTargetLockComponent* Lock = TargetLock.Get();
	return bAttackActive && !bMontageBlendingOut && !bMontageEnded && Lock && Lock->IsTargetEligible(AttackTarget.Get())
		&& WindupElapsed < ActiveWindupDuration;
}

void URPGMeleeAssistComponent::NotifyAttackBlendingOut(uint64 Serial)
{
	if (bAttackActive && Serial == AttackSerial)
	{
		// Stop steering/lunging immediately, while retaining collision protection for the fading animation.
		bMontageBlendingOut = true;
		PendingComboTarget.Reset();
	}
}

void URPGMeleeAssistComponent::NotifyAttackMontageEnded(uint64 Serial)
{
	if (bAttackActive && Serial == AttackSerial && !bMontageEnded)
	{
		bMontageBlendingOut = true;
		bMontageEnded = true;
		PendingComboTarget.Reset();
		// End delegates may fire after root motion extraction but before CharacterMovement consumes it.
		LastProtectedFrame = GFrameCounter + 1;
	}
}

void URPGMeleeAssistComponent::UpdateMontageState()
{
	if (!bAttackActive) { return; }
	ARPGCharacterBase* Character = GetPlayerCharacter();
	const URPGTargetLockComponent* Lock = TargetLock.Get();
	if (!Character || Character->Dodge->IsDodging() || !Lock || !Lock->IsLockedOn())
	{
		EndAttack();
		return;
	}
	if (Lock->GetTarget() != PendingComboTarget.Get() || !Lock->IsTargetEligible(PendingComboTarget.Get()))
	{
		PendingComboTarget.Reset();
	}
	if (!Lock->IsTargetEligible(AttackTarget.Get()))
	{
		// Death or temporary ineligibility stops steering toward this target, but the live montage still owns
		// the attack. Retain its section history so a pending manual choice can start the next strike.
		AttackTarget.Reset();
		bTranslationEligibleAtStart = false;
	}
	if (bMontageEnded)
	{
		if (GFrameCounter > LastProtectedFrame) { EndAttack(); }
		return;
	}
	if (!bMontageRequired) { return; }
	UAnimInstance* AnimInstance = Character ? Character->GetMesh()->GetAnimInstance() : nullptr;
	FAnimMontageInstance* Instance = AnimInstance && MontageInstanceID != INDEX_NONE
		? AnimInstance->GetMontageInstanceForID(MontageInstanceID) : nullptr;
	if (!Instance)
	{
		if (MontageInstanceID != INDEX_NONE || AttackElapsed >= 0.1f)
		{
			NotifyAttackMontageEnded(AttackSerial);
		}
		return;
	}
	if (Instance->IsStopped())
	{
		NotifyAttackBlendingOut(AttackSerial);
		return;
	}
	const FName Section = Instance->GetCurrentSection();
	const float Position = Instance->GetPosition();
	const float TimelineRate = Instance->GetPlayRate() * Instance->Montage->RateScale;
	const bool bWrappedSection = LastMontagePosition >= 0.f && Section == LastMontageSection
		&& ((TimelineRate >= 0.f && Position < LastMontagePosition - KINDA_SMALL_NUMBER)
			|| (TimelineRate < 0.f && Position > LastMontagePosition + KINDA_SMALL_NUMBER));
	const bool bEnteredSection = Section != LastMontageSection || bWrappedSection;
	LastMontageSection = Section;
	LastMontagePosition = Position;
	if (!bMontageBlendingOut && bEnteredSection && !Section.IsNone()
		&& (AssistedComboSections.IsEmpty() || AssistedComboSections.Contains(Section)))
	{
		// A real section entry consumes manual intent even when returning to an earlier section.
		const bool bAppliedManualTarget = ApplyPendingComboTarget();
		// Preserve the existing once-per-section assistance budget even if the montage loops a section.
		if (!AssistedSections.Contains(Section))
		{
			AssistedSections.Add(Section);
			StartWindup(Instance->GetPlayRate());
		}
		else if (bAppliedManualTarget)
		{
			// A repeated section may face the new manual choice, but cannot gain another lunge budget.
			const float PreviousDisplacementUsed = ExtraDisplacementUsed;
			StartWindup(Instance->GetPlayRate());
			ExtraDisplacementUsed = PreviousDisplacementUsed;
			bTranslationEligibleAtStart = false;
		}
	}
}

bool URPGMeleeAssistComponent::IsAttackActive() const
{
	return bAttackActive;
}

float URPGMeleeAssistComponent::GetFacingSpeed() const
{
	return IsAssisting() ? FMath::Max(0.f, AttackFacingSpeed) : 0.f;
}

AActor* URPGMeleeAssistComponent::GetAttackTarget() const
{
	return AttackTarget.Get();
}

UAnimMontage* URPGMeleeAssistComponent::GetAttackMontage() const
{
	return AttackMontage.Get();
}

bool URPGMeleeAssistComponent::GetTargetGap(FVector& Direction, float& Gap) const
{
	const ARPGCharacterBase* Character = GetPlayerCharacter();
	const ACharacter* TargetCharacter = Cast<ACharacter>(AttackTarget.Get());
	if (!Character || !IsValid(TargetCharacter))
	{
		return false;
	}
	const UCapsuleComponent* PlayerCapsule = Character->GetCapsuleComponent();
	const UCapsuleComponent* TargetCapsule = TargetCharacter->GetCapsuleComponent();
	const FVector Offset = TargetCharacter->GetActorLocation() - Character->GetActorLocation();
	if (FMath::Abs(Offset.Z) > PlayerCapsule->GetScaledCapsuleHalfHeight() + TargetCapsule->GetScaledCapsuleHalfHeight())
	{
		return false;
	}
	const float Distance = Offset.Size2D();
	Direction = Distance > 1.f ? Offset.GetSafeNormal2D() : LastTargetDirection;
	const float StopDistance = PlayerCapsule->GetScaledCapsuleRadius() + TargetCapsule->GetScaledCapsuleRadius()
		+ FMath::Max(0.f, CapsuleSafetyGap);
	Gap = FMath::Max(0.f, Distance - StopDistance);
	return !Direction.IsNearlyZero();
}

bool URPGMeleeAssistComponent::CanAddTranslation(FVector& Direction, float& Gap) const
{
	const ARPGCharacterBase* Character = GetPlayerCharacter();
	const URPGTargetLockComponent* Lock = TargetLock.Get();
	AActor* Target = AttackTarget.Get();
	if (!IsAssisting() || !bTranslationEligibleAtStart || !Character || !Lock || !Lock->IsTargetEligible(Target)
		|| !Character->GetCharacterMovement()->IsMovingOnGround() || !GetTargetGap(Direction, Gap) || Gap <= KINDA_SMALL_NUMBER)
	{
		return false;
	}
	const FVector Offset = Target->GetActorLocation() - Character->GetActorLocation();
	const float Angle = FMath::Abs(FMath::FindDeltaAngleDegrees(Character->GetActorRotation().Yaw, Direction.Rotation().Yaw));
	return Offset.Size2D() <= FMath::Max(0.f, AttackAssistDistance)
		&& FMath::Abs(Offset.Z) <= FMath::Max(0.f, MaxAssistHeightDifference)
		&& Angle <= FMath::Clamp(AttackAssistMaxAngle, 0.f, 60.f) && Lock->HasLineOfSight(Target);
}

float URPGMeleeAssistComponent::GetExtraStepBudget(float DeltaTime, float ExistingApproach) const
{
	// Count the animation's own forward progress against this frame's requested closing speed.
	// An animation already moving faster than the assist receives no extra acceleration.
	const float SpeedBudget = FMath::Max(0.f, AssistSpeed) * FMath::Max(0.f, DeltaTime) - FMath::Max(0.f, ExistingApproach);
	const float AttackBudget = FMath::Max(0.f, MaxAssistDisplacement - ExtraDisplacementUsed);
	const float FrameBudget = FMath::Max(0.f, 8.f - ExtraDisplacementThisFrame);
	return FMath::Max(0.f, FMath::Min3(SpeedBudget, AttackBudget, FrameBudget));
}

void URPGMeleeAssistComponent::UpdateAssist(float DeltaTime)
{
	ExtraDisplacementThisFrame = 0.f;
	if (!bAttackActive)
	{
		return;
	}
	const float Step = FMath::Max(0.f, DeltaTime);
	AttackElapsed += Step;
	WindupElapsed += Step;
	ARPGCharacterBase* Character = GetPlayerCharacter();
	URPGTargetLockComponent* Lock = TargetLock.Get();
	if (!Character || Character->Dodge->IsDodging() || !Lock || !Lock->IsLockedOn())
	{
		EndAttack();
		return;
	}
	if (AttackElapsed >= MaxAttackDuration && !bMontageRequired)
	{
		EndAttack();
		return;
	}
	UpdateMontageState();
	if (!bAttackActive) { return; }
	FVector Direction;
	float Gap = 0.f;
	if (GetTargetGap(Direction, Gap))
	{
		LastTargetDirection = Direction;
	}
	UCharacterMovementComponent* Movement = Character->GetCharacterMovement();
	if (!IsAssisting() || bUseAnimationRootMotion || Movement->HasAnimRootMotion() || Movement->HasRootMotionSources()
		|| !CanAddTranslation(Direction, Gap))
	{
		return;
	}
	const float Distance = FMath::Min(GetExtraStepBudget(Step, 0.f), Gap);
	if (Distance <= KINDA_SMALL_NUMBER)
	{
		return;
	}
	const FVector Start = Character->GetActorLocation();
	FHitResult Hit;
	Movement->SafeMoveUpdatedComponent(Direction * Distance, Character->GetActorQuat(), true, Hit, ETeleportType::None);
	const float Applied = FMath::Min(Distance, FVector::Dist2D(Start, Character->GetActorLocation()));
	ExtraDisplacementUsed += Applied;
	ExtraDisplacementThisFrame += Applied;
}

FTransform URPGMeleeAssistComponent::ProcessRootMotion(const FTransform& WorldRootMotion, UCharacterMovementComponent* Movement, float DeltaSeconds)
{
	FTransform Result = PreviousRootMotionProcessor.IsBound()
		? PreviousRootMotionProcessor.Execute(WorldRootMotion, Movement, DeltaSeconds) : WorldRootMotion;
	if (ARPGCharacterBase* DodgeCharacter = Cast<ARPGCharacterBase>(GetOwner()))
	{
		if (Movement == FilteredMovement.Get() && DodgeCharacter->Dodge->IsDodging())
		{
			// Keep a single CharacterMovement root-motion processor and a single swept displacement route.
			return DodgeCharacter->Dodge->ProcessRootMotion(Result, DeltaSeconds);
		}
	}
	// The montage may have ended or changed section during mesh animation evaluation this frame.
	UpdateMontageState();
	ARPGCharacterBase* Character = GetPlayerCharacter();
	URPGTargetLockComponent* Lock = TargetLock.Get();
	if (!bAttackActive || !Character || Movement != FilteredMovement.Get() || !Lock || !Lock->IsLockedOn()
		|| !Lock->IsTargetEligible(AttackTarget.Get()))
	{
		return Result;
	}
	if (IsAssisting())
	{
		// The facing module is the only source of startup rotation; montage rotation resumes after this window.
		Result.SetRotation(FQuat::Identity);
	}
	FVector Direction;
	float Gap = 0.f;
	if (!GetTargetGap(Direction, Gap))
	{
		return Result;
	}
	LastTargetDirection = Direction;
	FVector Translation = Result.GetTranslation();
	const float OriginalApproach = FVector::DotProduct(Translation, Direction);
	const float ClampedApproach = FMath::Min(FMath::Max(0.f, OriginalApproach), Gap);
	if (OriginalApproach > ClampedApproach)
	{
		// Remove only excess approach. Retreat, vertical motion and the tangential component are preserved.
		Translation -= Direction * (OriginalApproach - ClampedApproach);
	}
	if (bUseAnimationRootMotion && OriginalApproach >= 0.f && FMath::Abs(Translation.Z) <= 2.f
		&& CanAddTranslation(Direction, Gap))
	{
		const float Extra = FMath::Min(GetExtraStepBudget(DeltaSeconds, ClampedApproach), FMath::Max(0.f, Gap - ClampedApproach));
		Translation += Direction * Extra;
		// Budget the requested extra, even if a later sweep blocks it. This cannot create repeated wall pushing.
		ExtraDisplacementUsed += Extra;
		ExtraDisplacementThisFrame += Extra;
	}
	Result.SetTranslation(Translation);
	// CharacterMovement applies this combined root motion using its normal swept collision movement.
	return Result;
}
