#include "Targeting/RPGLockOnReticleWidget.h"
#include "RPGCharacterBase.h"
#include "Targeting/RPGTargetLockComponent.h"
#include "Blueprint/WidgetBlueprintLibrary.h"
#include "Blueprint/WidgetLayoutLibrary.h"
#include "GameFramework/PlayerController.h"

URPGLockOnReticleWidget::URPGLockOnReticleWidget(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	SetIsFocusable(false);
	SetVisibility(ESlateVisibility::HitTestInvisible);
	// The world-space marker changes every frame, including when the rest of the HUD is cached.
	ForceVolatile(true);
}

int32 URPGLockOnReticleWidget::NativePaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry,
	const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements,
	int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const
{
	const int32 BaseLayer = Super::NativePaint(Args, AllottedGeometry, MyCullingRect,
		OutDrawElements, LayerId, InWidgetStyle, bParentEnabled);
	const APlayerController* Controller = GetOwningPlayer();
	const ARPGCharacterBase* Character = Controller ? Cast<ARPGCharacterBase>(Controller->GetPawn()) : nullptr;
	if (!Character || !Character->TargetLock) { return BaseLayer; }
	AActor* Target = Character->GetLockedTarget();
	if (!IsValid(Target)) { return BaseLayer; }

	// AddToViewport gives this widget the full viewport. The projection already removes DPI scale.
	FVector2D Position;
	if (!UWidgetLayoutLibrary::ProjectWorldLocationToWidgetPosition(Controller,
		Character->TargetLock->GetTargetPoint(Target), Position, false))
	{
		return BaseLayer;
	}
	constexpr float Radius = 7.f;
	constexpr float Margin = Radius + 3.f;
	const FVector2D Size = AllottedGeometry.GetLocalSize();
	if (Position.X < Margin || Position.Y < Margin || Position.X > Size.X - Margin || Position.Y > Size.Y - Margin)
	{
		return BaseLayer;
	}

	FPaintContext Context(AllottedGeometry, MyCullingRect, OutDrawElements,
		BaseLayer + 1, InWidgetStyle, bParentEnabled);
	TArray<FVector2D> Ring;
	constexpr int32 Segments = 32;
	Ring.Reserve(Segments + 1);
	for (int32 Index = 0; Index <= Segments; ++Index)
	{
		const float Angle = 2.f * PI * static_cast<float>(Index) / Segments;
		Ring.Add(Position + FVector2D(FMath::Cos(Angle), FMath::Sin(Angle)) * Radius);
	}
	// A narrow dark outline keeps the pale gold marker readable against both stone and sky.
	UWidgetBlueprintLibrary::DrawLines(Context, Ring, FLinearColor(0.02f, 0.02f, 0.02f, 0.8f), true, 3.5f);
	UWidgetBlueprintLibrary::DrawLines(Context, Ring, FLinearColor(1.f, 0.92f, 0.66f, 0.95f), true, 1.4f);
	TArray<FVector2D> Centre;
	Centre.Add(Position - FVector2D(0.8f, 0.f));
	Centre.Add(Position + FVector2D(0.8f, 0.f));
	UWidgetBlueprintLibrary::DrawLines(Context, Centre, FLinearColor::White, true, 2.f);
	return Context.MaxLayer;
}
