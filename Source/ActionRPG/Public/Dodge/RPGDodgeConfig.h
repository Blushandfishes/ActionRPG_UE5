#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "RPGDodgeConfig.generated.h"

class UAnimMontage;
class UMaterialInterface;
class USoundBase;

/** All times are game seconds; the same half-open windows apply at every frame rate. */
UCLASS(BlueprintType)
class ACTIONRPG_API URPGDodgeConfig : public UDataAsset
{
	GENERATED_BODY()
public:
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Dodge") TObjectPtr<UAnimMontage> Montage;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Dodge|Feedback") TObjectPtr<UMaterialInterface> GhostMaterial;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Dodge|Feedback") TObjectPtr<USoundBase> PerfectSound;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Dodge", meta=(ClampMin="0.1")) float Duration = 0.55f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Dodge", meta=(ClampMin="0")) float InvulnerableStart = 0.03f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Dodge", meta=(ClampMin="0")) float PerfectEnd = 0.15f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Dodge", meta=(ClampMin="0")) float InvulnerableEnd = 0.28f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Dodge", meta=(ClampMin="0")) float MeleeCancelTime = 0.38f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Dodge", meta=(ClampMin="0")) float DodgeCancelTime = 0.45f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Dodge", meta=(ClampMin="0", ClampMax="0.3")) float InputBuffer = 0.12f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Dodge", meta=(ClampMin="0", Units="cm")) float Distance = 300.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Dodge", meta=(ClampMin="0.05")) float TravelDuration = 0.40f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Dodge|Counter", meta=(ClampMin="0")) float CounterDuration = 2.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Dodge|Counter", meta=(ClampMin="1")) float CounterMultiplier = 1.2f;

	bool IsValidTiming() const;
	bool IsInvulnerableAt(float Time) const { return Time >= InvulnerableStart && Time < InvulnerableEnd; }
	bool IsPerfectAt(float Time) const { return Time >= InvulnerableStart && Time < PerfectEnd; }
	float TravelFraction(float Time) const;
};
