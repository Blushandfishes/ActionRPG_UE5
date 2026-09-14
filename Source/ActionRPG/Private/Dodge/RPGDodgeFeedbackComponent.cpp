#include "Dodge/RPGDodgeFeedbackComponent.h"

#include "Components/PoseableMeshComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/GameViewportClient.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Sound/SoundBase.h"
#include "Styling/CoreStyle.h"
#include "Widgets/SOverlay.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

URPGDodgeFeedbackComponent::URPGDodgeFeedbackComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = false;
}

bool URPGDodgeFeedbackComponent::HasLocalPlayer() const
{
	const APawn* Pawn = Cast<APawn>(GetOwner());
	const APlayerController* PlayerController = Pawn ? Cast<APlayerController>(Pawn->GetController()) : nullptr;
	return PlayerController && PlayerController->IsLocalPlayerController() && PlayerController->GetLocalPlayer();
}

void URPGDodgeFeedbackComponent::PlayPerfectDodgeFeedback()
{
	if (!GetWorld() || !HasLocalPlayer())
	{
		return;
	}

	FeedbackStartRealTime = GetWorld()->GetRealTimeSeconds();
	ActiveGhostLifetime = FMath::Clamp(GhostLifetime, 0.05f, 1.0f);
	ActiveNotificationLifetime = FMath::Clamp(NotificationLifetime, 0.1f, 3.0f);
	SpawnGhost();
	if (bShowNotification)
	{
		ShowNotification();
	}
	else
	{
		RemoveNotification();
	}
	if (PerfectSound)
	{
		UGameplayStatics::PlaySound2D(this, PerfectSound, 0.65f);
	}
	SetComponentTickEnabled(GhostMesh != nullptr || NotificationWidget.IsValid());
}

void URPGDodgeFeedbackComponent::SpawnGhost()
{
	DestroyGhost();
	const ACharacter* Character = Cast<ACharacter>(GetOwner());
	USkeletalMeshComponent* SourceMesh = Character ? Character->GetMesh() : nullptr;
	if (!GhostMaterial || !SourceMesh || !SourceMesh->GetSkinnedAsset() || !SourceMesh->IsVisible())
	{
		return;
	}

	GhostMesh = NewObject<UPoseableMeshComponent>(GetOwner(), NAME_None, RF_Transient);
	GhostMesh->SetMobility(EComponentMobility::Movable);
	GhostMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	GhostMesh->SetGenerateOverlapEvents(false);
	GhostMesh->SetCanEverAffectNavigation(false);
	GhostMesh->CastShadow = false;
	GhostMesh->bReceivesDecals = false;
	GhostMesh->SetOnlyOwnerSee(true);
	GhostMesh->SetSkinnedAssetAndUpdate(SourceMesh->GetSkinnedAsset());
	// Intentionally unattached: the captured pose stays at the original world position.
	GhostMesh->SetWorldTransform(SourceMesh->GetComponentTransform());
	GhostMesh->RegisterComponentWithWorld(GetWorld());
	GhostMesh->CopyPoseFromSkeletalComponent(SourceMesh);
	GhostMesh->RefreshBoneTransforms();
	GhostMesh->SetComponentTickEnabled(false);

	GhostMID = UMaterialInstanceDynamic::Create(GhostMaterial, this);
	if (GhostMID)
	{
		GhostMID->SetScalarParameterValue(TEXT("GhostOpacity"), 0.48f);
		GhostMID->SetVectorParameterValue(TEXT("GhostColor"), FeedbackColor);
		for (int32 MaterialIndex = 0; MaterialIndex < GhostMesh->GetNumMaterials(); ++MaterialIndex)
		{
			GhostMesh->SetMaterial(MaterialIndex, GhostMID);
		}
	}
}

void URPGDodgeFeedbackComponent::ShowNotification()
{
	RemoveNotification();
	const APawn* Pawn = Cast<APawn>(GetOwner());
	APlayerController* PlayerController = Pawn ? Cast<APlayerController>(Pawn->GetController()) : nullptr;
	ULocalPlayer* Player = PlayerController ? PlayerController->GetLocalPlayer() : nullptr;
	if (!Player || !Player->ViewportClient)
	{
		return;
	}

	NotificationWidget = SNew(SOverlay)
		.Visibility(EVisibility::HitTestInvisible)
		+ SOverlay::Slot()
		.HAlign(HAlign_Center)
		.VAlign(VAlign_Center)
		.Padding(FMargin(0.0f, 185.0f, 0.0f, 0.0f))
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot()
			.AutoHeight()
			.HAlign(HAlign_Center)
			[
				SNew(STextBlock)
				// Dodge UI remains English regardless of the active game culture.
				.Text(FText::AsCultureInvariant(TEXT("Perfect Dodge")))
				.Font(FCoreStyle::GetDefaultFontStyle("Bold", 25))
				.ColorAndOpacity(FeedbackColor)
				.ShadowOffset(FVector2D(1.0f, 2.0f))
				.ShadowColorAndOpacity(FLinearColor(0.0f, 0.0f, 0.0f, 0.85f))
			]
			+ SVerticalBox::Slot()
			.AutoHeight()
			.HAlign(HAlign_Center)
			.Padding(FMargin(0.0f, 6.0f))
			[
				SNew(STextBlock)
				.Text(FText::AsCultureInvariant(TEXT("Counter Ready")))
				.Font(FCoreStyle::GetDefaultFontStyle("Regular", 14))
				.ColorAndOpacity(FLinearColor(1.0f, 0.88f, 0.63f, 1.0f))
				.ShadowOffset(FVector2D(1.0f, 1.0f))
				.ShadowColorAndOpacity(FLinearColor::Black)
			]
		];
	NotificationPlayer = Player;
	Player->ViewportClient->AddViewportWidgetForPlayer(Player, NotificationWidget.ToSharedRef(), 50);
}

void URPGDodgeFeedbackComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	if (!GetWorld() || !HasLocalPlayer())
	{
		ClearFeedback();
		return;
	}

	const float Elapsed = static_cast<float>(GetWorld()->GetRealTimeSeconds() - FeedbackStartRealTime);
	if (GhostMesh)
	{
		if (Elapsed >= ActiveGhostLifetime)
		{
			DestroyGhost();
		}
		else if (GhostMID)
		{
			GhostMID->SetScalarParameterValue(TEXT("GhostOpacity"), 0.48f * (1.0f - Elapsed / ActiveGhostLifetime));
		}
	}
	if (NotificationWidget.IsValid())
	{
		if (Elapsed >= ActiveNotificationLifetime)
		{
			RemoveNotification();
		}
		else
		{
			const float FadeIn = FMath::Clamp(Elapsed / 0.06f, 0.0f, 1.0f);
			const float FadeOut = FMath::Clamp((ActiveNotificationLifetime - Elapsed) / 0.28f, 0.0f, 1.0f);
			NotificationWidget->SetRenderOpacity(FadeIn * FadeOut);
		}
	}
	if (!GhostMesh && !NotificationWidget.IsValid())
	{
		SetComponentTickEnabled(false);
	}
}

void URPGDodgeFeedbackComponent::DestroyGhost()
{
	if (IsValid(GhostMesh))
	{
		GhostMesh->DestroyComponent();
	}
	GhostMesh = nullptr;
	GhostMID = nullptr;
}

void URPGDodgeFeedbackComponent::RemoveNotification()
{
	ULocalPlayer* Player = NotificationPlayer.Get();
	if (NotificationWidget.IsValid() && Player && Player->ViewportClient)
	{
		Player->ViewportClient->RemoveViewportWidgetForPlayer(Player, NotificationWidget.ToSharedRef());
	}
	NotificationWidget.Reset();
	NotificationPlayer.Reset();
}

void URPGDodgeFeedbackComponent::ClearFeedback()
{
	DestroyGhost();
	RemoveNotification();
	SetComponentTickEnabled(false);
}

void URPGDodgeFeedbackComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	ClearFeedback();
	Super::EndPlay(EndPlayReason);
}
