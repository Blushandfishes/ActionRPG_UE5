#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "RPGCombatInputComponent.generated.h"

class ARPGCharacterBase;

/** Single-player input intentions. The controller pumps requests after receiving input. */
UCLASS(ClassGroup=(Combat), meta=(BlueprintSpawnableComponent))
class ACTIONRPG_API URPGCombatInputComponent : public UActorComponent
{
	GENERATED_BODY()
public:
	URPGCombatInputComponent();
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Combat|Input", meta=(ClampMin="0.01", ClampMax="0.3", Units="s"))
	float MeleeBufferDuration = 0.15f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Combat|Input", meta=(ClampMin="0.01", ClampMax="1", Units="s"))
	float WeaponBufferDuration = 0.6f;
	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category="Combat|Input|Debug") int32 AcceptedMeleeCount = 0;
	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category="Combat|Input|Debug") int32 AppliedWeaponCount = 0;

	UFUNCTION(BlueprintCallable, Category="Combat|Input") bool RequestMelee();
	UFUNCTION(BlueprintCallable, Category="Combat|Input") void SetMeleeHeld(bool bHeld);
	UFUNCTION(BlueprintCallable, Category="Combat|Input") bool RequestWeaponSwitch();
	UFUNCTION(BlueprintCallable, Category="Combat|Input") void ClearRequests();
	UFUNCTION(BlueprintPure, Category="Combat|Input") bool HasBufferedMelee() const;
	UFUNCTION(BlueprintPure, Category="Combat|Input") bool HasBufferedWeapon() const;
	UFUNCTION(BlueprintPure, Category="Combat|Input") int32 GetPendingWeaponIndex() const;
	void UpdateInput(float DeltaTime);
	void NotifyDodgeStarted();

protected:
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;

private:
	friend struct FRPGCombatInputTestAccess;
	ARPGCharacterBase* Character() const;
	double Now() const;
	bool HasValidContext() const;
	bool HasExclusiveAction() const;
	void ClearWeapon();
	double MeleeExpires = -1.;
	double WeaponExpires = -1.;
	int32 PendingWeaponIndex = INDEX_NONE;
	TWeakObjectPtr<AActor> PendingWeapon;
	bool bMeleeHeld = false;
	bool bUpdating = false;
};
