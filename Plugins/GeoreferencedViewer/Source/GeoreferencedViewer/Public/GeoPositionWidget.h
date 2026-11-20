#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "GeoPositionWidget.generated.h"

class UEditableTextBox;
class UButton;
class AGeoreferenceActor;

/**
 * In-game position panel, built entirely in C++ (no Widget Blueprint needed).
 *
 * Shows the camera's current latitude/longitude in two editable text fields.
 * The fields are rewritten ONLY when the camera actually moves in X/Y - while
 * the camera is still (i.e. while the user is typing), whatever is in the boxes
 * stays untouched, so the "Go" button can simply read the current text and
 * teleport the pawn to the entered coordinates, snapped above the ground.
 *
 * Spawned on screen by AGeoPositionUIActor - drop that actor into the level.
 */
UCLASS()
class GEOREFERENCEDVIEWER_API UGeoPositionWidget : public UUserWidget
{
	GENERATED_BODY()

protected:
	// builds the widget hierarchy (panel, two text boxes, button) in code
	virtual TSharedRef<SWidget> RebuildWidget() override;

	virtual void NativeConstruct() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;

	UFUNCTION()
	void OnGoClicked();

private:
	AGeoreferenceActor* GetGeoreference();
	static bool ParseDouble(const FText& Text, double& OutValue);

	UPROPERTY() TObjectPtr<UEditableTextBox> LatBox;
	UPROPERTY() TObjectPtr<UEditableTextBox> LonBox;
	UPROPERTY() TObjectPtr<UButton> GoButton;

	TWeakObjectPtr<AGeoreferenceActor> CachedGeo;

	// camera X/Y at the last text refresh; unset = refresh on first tick
	TOptional<FVector2D> LastCameraXY;
};
