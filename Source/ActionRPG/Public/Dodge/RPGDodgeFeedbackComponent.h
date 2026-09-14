#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "RPGDodgeFeedbackComponent.generated.h"

class ULocalPlayer;
class UMaterialInstanceDynamic;
class UMaterialInterface;
class UPoseableMeshComponent;
class USoundBase;
class SWidget;

/** Cosmetic, local-player-only feedback. Never changes damage, movement or world time. */
UCLASS(ClassGroup=(Combat), meta=(BlueprintSpawnableComponent))
class ACTIONRPG_API URPGDodgeFeedbackComponent : public UActorComponent
{

	GENERATED_BODY()

public:
	URPGDodgeFeedbackComponent();

	/** Optional translucent material with GhostOpacity and GhostColor parameters. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Dodge|Feedback")
	TObjectPtr<UMaterialInterface> GhostMaterial;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Dodge|Feedback")
	TObjectPtr<USoundBase> PerfectSound;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Dodge|Feedback")
	FLinearColor FeedbackColor = FLinearColor(1.0f, 0.65f, 0.18f, 1.0f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Dodge|Feedback", meta=(ClampMin="0.05", ClampMax="1.0", Units="s"))
	float GhostLifetime = 0.32f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Dodge|Feedback", meta=(ClampMin="0.1", ClampMax="3.0", Units="s"))
	float NotificationLifetime = 1.05f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Dodge|Feedback")
	bool bShowNotification = true;

	/** A repeated call replaces the existing ghost and refreshes the one notification. */
	UFUNCTION(BlueprintCallable, Category="Dodge|Feedback")
	void PlayPerfectDodgeFeedback();

	/** Call on death or possession loss to remove cosmetics immediately. */
	UFUNCTION(BlueprintCallable, Category="Dodge|Feedback")
	void ClearFeedback();

protected:
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	bool HasLocalPlayer() const;
	void SpawnGhost();
	void DestroyGhost();
	void ShowNotification();
	void RemoveNotification();

	UPROPERTY(Transient)
	TObjectPtr<UPoseableMeshComponent> GhostMesh;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> GhostMID;

	TSharedPtr<SWidget> NotificationWidget;
	TWeakObjectPtr<ULocalPlayer> NotificationPlayer;
	double FeedbackStartRealTime = 0.0;
	float ActiveGhostLifetime = 0.32f;
	float ActiveNotificationLifetime = 1.05f;
};
