#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "RPGLockOnReticleWidget.generated.h"

/** Full-viewport, non-interactive marker for the local player's current lock target. */
UCLASS()
class ACTIONRPG_API URPGLockOnReticleWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	URPGLockOnReticleWidget(const FObjectInitializer& ObjectInitializer);

protected:
	virtual int32 NativePaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry,
		const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements,
		int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override;
};
