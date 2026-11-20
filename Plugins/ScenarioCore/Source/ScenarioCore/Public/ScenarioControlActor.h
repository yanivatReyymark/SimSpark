#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "ScenarioControlActor.generated.h"

class UScenarioClockSubsystem;
class UScenarioEntityComponent;
class UScenarioPanelWidget;
class APlayerController;
class UMaterialInstanceDynamic;
class UStaticMesh;
class UStaticMeshComponent;

/**
 * Scenario run-control. Drop ONE into the level (Place Actors -> "Scenario Control").
 * On Play it shows the scenario panel, keeps track of the selected entity, places
 * waypoints where the user clicks on the terrain while route editing is on, and draws
 * the routes in the world.
 */
UCLASS()
class SCENARIOCORE_API AScenarioControlActor : public AActor
{
	GENERATED_BODY()

public:
	AScenarioControlActor();

	virtual void Tick(float DeltaSeconds) override;

	/** Draw waypoints and route lines in the world during Play. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scenario|UI")
	bool bDrawRoutes = true;

	UFUNCTION(BlueprintPure, Category = "Scenario")
	UScenarioClockSubsystem* GetClock() const;

	UFUNCTION(BlueprintPure, Category = "Scenario")
	UScenarioEntityComponent* GetSelectedEntity() const { return Selected.Get(); }

	UFUNCTION(BlueprintCallable, Category = "Scenario")
	void SelectNextEntity();

	UFUNCTION(BlueprintCallable, Category = "Scenario")
	void SetRouteEditMode(bool bEnable);

	UFUNCTION(BlueprintPure, Category = "Scenario")
	bool IsRouteEditMode() const { return bRouteEditMode; }

	/**
	 * Per-frame work: auto-select, route clicks, route drawing. Runs at most once per
	 * engine frame; called from Tick and from the panel's NativeTick, so it keeps working
	 * even if the actor's own tick is not running.
	 */
	void UpdateFrame();

	/** Moves the viewer above/behind the selected entity, looking at it. */
	UFUNCTION(BlueprintCallable, Category = "Scenario")
	void FocusOnSelected();

protected:
	virtual void BeginPlay() override;

private:
	void HandleRouteClick(APlayerController* PC);
	void DrawRoutes();

	/** Route markers are real mesh components (visible in any build), pooled and reused every frame. */
	void PlaceMarker(UStaticMesh* Mesh, UMaterialInstanceDynamic* Material, const FVector& Location, const FRotator& Rotation, const FVector& Scale);
	void PlaceSegment(const FVector& From, const FVector& To, UMaterialInstanceDynamic* Material, float Diameter);
	void InitMarkerAssets();

	UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> MarkerPool;
	UPROPERTY() TObjectPtr<UStaticMesh> SphereMesh;
	UPROPERTY() TObjectPtr<UStaticMesh> CylinderMesh;
	UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> RouteMaterial;
	UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> OtherRouteMaterial;
	UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> TargetMaterial;
	int32 MarkersUsed = 0;
	bool bLoggedDraw = false;

	UPROPERTY() TObjectPtr<UScenarioPanelWidget> Panel;

	TWeakObjectPtr<UScenarioEntityComponent> Selected;
	bool bRouteEditMode = false;
	uint64 LastUpdateFrame = 0;
	bool bLoggedTick = false;
};
