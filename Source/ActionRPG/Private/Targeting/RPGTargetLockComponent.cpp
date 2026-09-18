#include "Targeting/RPGTargetLockComponent.h"

#include "RPGCharacterBase.h"
#include "Targeting/RPGLockOnMath.h"
#include "Targeting/RPGMeleeAssistComponent.h"
#include "Components/CapsuleComponent.h"
#include "Engine/OverlapResult.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "GenericTeamAgentInterface.h"

URPGTargetLockComponent::URPGTargetLockComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
}

AActor* URPGTargetLockComponent::GetTarget() const
{
	return CurrentTarget.Get();
}

bool URPGTargetLockComponent::IsLockedOn() const
{
	return bLockActive && CurrentTarget.IsValid();
}

APlayerController* URPGTargetLockComponent::GetLocalPlayerController() const
{
	const ARPGCharacterBase* Character = Cast<ARPGCharacterBase>(GetOwner());
	APlayerController* Controller = Character ? Cast<APlayerController>(Character->GetController()) : nullptr;
	return Controller && Controller->IsLocalController() ? Controller : nullptr;
}

bool URPGTargetLockComponent::IsTargetEligible(AActor* Candidate) const
{
	ARPGCharacterBase* Character = Cast<ARPGCharacterBase>(GetOwner());
	ARPGCharacterBase* TargetCharacter = Cast<ARPGCharacterBase>(Candidate);
	return IsValid(Character) && IsValid(TargetCharacter) && TargetCharacter != Character
		&& !TargetCharacter->IsActorBeingDestroyed() && TargetCharacter->GetHealth() > 0.f
		&& !TargetCharacter->IsHidden() && TargetCharacter->GetActorEnableCollision() && TargetCharacter->CanBeDamaged()
		&& FGenericTeamId::GetAttitude(Character, TargetCharacter) == ETeamAttitude::Hostile
		&& TargetCharacter->CanBeLockedOnBy(Character);
}

FVector URPGTargetLockComponent::GetTargetPoint(AActor* Candidate) const
{
	if (!IsValid(Candidate))
	{
		return FVector::ZeroVector;
	}
	if (const ACharacter* Character = Cast<ACharacter>(Candidate))
	{
		// Capsule-relative aim points remain stable while attack/death animations move bones.
		return Character->GetActorLocation() + FVector(0.f, 0.f, Character->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() * 0.35f);
	}
	return Candidate->GetActorLocation();
}

bool URPGTargetLockComponent::HasLineOfSight(AActor* Candidate) const
{
	APlayerController* Controller = GetLocalPlayerController();
	const ACharacter* TargetCharacter = Cast<ACharacter>(Candidate);
	if (!Controller || !IsValid(TargetCharacter) || !GetWorld())
	{
		return false;
	}

	FVector ViewLocation;
	FRotator ViewRotation;
	Controller->GetPlayerViewPoint(ViewLocation, ViewRotation);
	FCollisionQueryParams Query(SCENE_QUERY_STAT(RPGLockLineOfSight), false, GetOwner());
	// Other enemies and their attached weapons must not cause lock churn in a crowd.
	// Keep the Visibility channel so doors and moving world geometry can still occlude.
	for (TActorIterator<APawn> It(GetWorld()); It; ++It)
	{
		Query.AddIgnoredActor(*It);
		TArray<AActor*> AttachedActors;
		It->GetAttachedActors(AttachedActors, true, true);
		Query.AddIgnoredActors(AttachedActors);
	}

	const float HalfHeight = TargetCharacter->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
	const float Radius = TargetCharacter->GetCapsuleComponent()->GetScaledCapsuleRadius();
	const FVector Centre = TargetCharacter->GetActorLocation();
	const FVector ViewRight = FRotationMatrix(ViewRotation).GetUnitAxis(EAxis::Y);
	const FVector Points[] = {
		GetTargetPoint(Candidate),
		Centre + FVector(0.f, 0.f, HalfHeight * 0.75f),
		Centre + FVector(0.f, 0.f, HalfHeight * 0.45f) + ViewRight * Radius * 0.65f
	};
	for (const FVector& Point : Points)
	{
		FHitResult Hit;
		if (!GetWorld()->LineTraceSingleByChannel(Hit, ViewLocation, Point, ECC_Visibility, Query))
		{
			return true;
		}
	}
	return false;
}

void URPGTargetLockComponent::GatherCandidates(TArray<FCandidate>& OutCandidates, AActor* ExcludedTarget) const
{
	OutCandidates.Reset();
	APlayerController* Controller = GetLocalPlayerController();
	if (!Controller || !GetWorld())
	{
		return;
	}

	const float DistanceLimit = FMath::Max(1.f, MaxLockDistance);
	const float AngleLimit = FMath::Clamp(MaxLockAngle, 1.f, 89.f);
	const FVector OwnerLocation = GetOwner()->GetActorLocation();
	FVector ViewLocation;
	FRotator ViewRotation;
	Controller->GetPlayerViewPoint(ViewLocation, ViewRotation);
	const FVector ViewForward = ViewRotation.Vector();

	TArray<FOverlapResult> Overlaps;
	const FCollisionQueryParams Query(SCENE_QUERY_STAT(RPGLockCandidates), false, GetOwner());
	GetWorld()->OverlapMultiByObjectType(Overlaps, OwnerLocation, FQuat::Identity,
		FCollisionObjectQueryParams(ECC_Pawn), FCollisionShape::MakeSphere(DistanceLimit), Query);
	TSet<AActor*> SeenActors;
	for (const FOverlapResult& Overlap : Overlaps)
	{
		AActor* Candidate = Overlap.GetActor();
		if (!Candidate || Candidate == ExcludedTarget || SeenActors.Contains(Candidate))
		{
			continue;
		}
		SeenActors.Add(Candidate);
		if (!IsTargetEligible(Candidate))
		{
			continue;
		}
		const float Distance = FVector::Distance(OwnerLocation, Candidate->GetActorLocation());
		const FVector ToTarget = GetTargetPoint(Candidate) - ViewLocation;
		if (Distance > DistanceLimit || ToTarget.IsNearlyZero())
		{
			continue;
		}
		const float Angle = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(
			FVector::DotProduct(ViewForward, ToTarget.GetSafeNormal()), -1.0, 1.0)));
		if (Angle > AngleLimit || !HasLineOfSight(Candidate))
		{
			continue;
		}
		FCandidate& Entry = OutCandidates.AddDefaulted_GetRef();
		Entry.Actor = Candidate;
		Entry.Score = RPGLockOnMath::AcquisitionScore(Distance, Angle, DistanceLimit, AngleLimit, DistanceWeight, AngleWeight);
		Entry.ViewAngle = RPGLockOnMath::SignedViewAngle(ToTarget, ViewRotation);
		Entry.StableName = Candidate->GetPathName();
	}
}

AActor* URPGTargetLockComponent::FindBestTarget(AActor* ExcludedTarget) const
{
	TArray<FCandidate> Candidates;
	GatherCandidates(Candidates, ExcludedTarget);
	const FCandidate* Best = nullptr;
	for (const FCandidate& Candidate : Candidates)
	{
		if (!Best || Candidate.Score < Best->Score
			|| (Candidate.Score == Best->Score && Candidate.StableName < Best->StableName))
		{
			Best = &Candidate;
		}
	}
	return Best ? Best->Actor : nullptr;
}

void URPGTargetLockComponent::SetTarget(AActor* NewTarget)
{
	AActor* PreviousTarget = CurrentTarget.Get();
	const bool bPreviouslyActive = bLockActive;
	CurrentTarget = NewTarget;
	bLockActive = IsValid(NewTarget);
	if (!bLockActive)
	{
		if (URPGMeleeAssistComponent* Assist = GetOwner()->FindComponentByClass<URPGMeleeAssistComponent>())
		{
			Assist->EndAttack();
		}
	}
	bLastVisibility = true;
	OccludedTime = 0.f;
	TimeSinceVisibilityCheck = 0.f;
	if (PreviousTarget != NewTarget || bPreviouslyActive != bLockActive)
	{
		SwitchCooldownRemaining = FMath::Max(0.f, SwitchCooldown);
		OnTargetChanged.Broadcast(PreviousTarget, NewTarget);
	}
}

bool URPGTargetLockComponent::ToggleLock()
{
	if (!GetLocalPlayerController())
	{
		return false;
	}
	if (bLockActive)
	{
		ClearLock();
		return false;
	}
	const ARPGCharacterBase* Character = Cast<ARPGCharacterBase>(GetOwner());
	if (Character->GetHealth() <= 0.f)
	{
		return false;
	}
	SetTarget(FindBestTarget());
	return IsLockedOn();
}

void URPGTargetLockComponent::ClearLock()
{
	SetTarget(nullptr);
}

bool URPGTargetLockComponent::SwitchTarget(float Direction)
{
	APlayerController* Controller = GetLocalPlayerController();
	AActor* Target = GetTarget();
	if (!Controller || !Target || FMath::IsNearlyZero(Direction) || SwitchCooldownRemaining > 0.f)
	{
		return false;
	}
	FVector ViewLocation;
	FRotator ViewRotation;
	Controller->GetPlayerViewPoint(ViewLocation, ViewRotation);
	const float CurrentAngle = RPGLockOnMath::SignedViewAngle(GetTargetPoint(Target) - ViewLocation, ViewRotation);
	TArray<FCandidate> Candidates;
	GatherCandidates(Candidates, Target);
	const FCandidate* Best = nullptr;
	float BestSeparation = TNumericLimits<float>::Max();
	for (const FCandidate& Candidate : Candidates)
	{
		if (!RPGLockOnMath::IsInSwitchDirection(CurrentAngle, Candidate.ViewAngle, Direction, MinimumSwitchSeparation))
		{
			continue;
		}
		const float Separation = FMath::Abs(FMath::FindDeltaAngleDegrees(CurrentAngle, Candidate.ViewAngle));
		// Select the immediate screen neighbour. Acquisition score only breaks equal angular separations.
		if (!Best || Separation < BestSeparation
			|| (Separation == BestSeparation && (Candidate.Score < Best->Score
				|| (Candidate.Score == Best->Score && Candidate.StableName < Best->StableName))))
		{
			Best = &Candidate;
			BestSeparation = Separation;
		}
	}
	// Failed gestures also consume the cooldown, avoiding full world queries every frame at screen edges.
	SwitchCooldownRemaining = FMath::Max(0.f, SwitchCooldown);
	if (!Best)
	{
		return false;
	}
	// Only a successful explicit switch can redirect a later strike. Automatic replacement uses SetTarget
	// directly and must not turn a death/occlusion change into a player attack command.
	if (URPGMeleeAssistComponent* Assist = GetOwner()->FindComponentByClass<URPGMeleeAssistComponent>())
	{
		Assist->QueueTargetForNextCombo(Best->Actor);
	}
	SetTarget(Best->Actor);
	return true;
}

void URPGTargetLockComponent::UpdateTarget(float DeltaTime)
{
	const float Step = FMath::Max(0.f, DeltaTime);
	SwitchCooldownRemaining = FMath::Max(0.f, SwitchCooldownRemaining - Step);
	const ARPGCharacterBase* Character = Cast<ARPGCharacterBase>(GetOwner());
	if (!GetLocalPlayerController() || !Character || Character->GetHealth() <= 0.f)
	{
		if (bLockActive)
		{
			ClearLock();
		}
		return;
	}
	if (!bLockActive)
	{
		return;
	}

	AActor* Target = GetTarget();
	const float BreakDistance = FMath::Max(1.f, MaxLockDistance) * FMath::Max(1.f, BreakDistanceMultiplier);
	if (!IsTargetEligible(Target)
		|| FVector::DistSquared(Character->GetActorLocation(), Target->GetActorLocation()) > FMath::Square(BreakDistance))
	{
		SetTarget(FindBestTarget(Target));
		return;
	}

	TimeSinceVisibilityCheck += Step;
	if (TimeSinceVisibilityCheck >= FMath::Clamp(VisibilityCheckInterval, 0.01f, 0.25f))
	{
		bLastVisibility = HasLineOfSight(Target);
		TimeSinceVisibilityCheck = 0.f;
	}
	OccludedTime = bLastVisibility ? 0.f : OccludedTime + Step;
	if (!bLastVisibility && OccludedTime >= FMath::Max(0.f, OcclusionTolerance))
	{
		SetTarget(FindBestTarget(Target));
	}
	// Deliberately do not rescore a healthy retained target or apply the acquisition cone here.
}
