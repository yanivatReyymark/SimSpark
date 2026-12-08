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
class UUserWidget;
class UTextRenderComponent;
class FJsonObject;
enum class ESlateVisibility : uint8;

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
	void SelectEntity(UScenarioEntityComponent* Entity);

	UFUNCTION(BlueprintCallable, Category = "Scenario")
	void SetRouteEditMode(bool bEnable);

	UFUNCTION(BlueprintPure, Category = "Scenario")
	bool IsRouteEditMode() const { return bRouteEditMode; }

	/**
	 * What the web needs to draw over the streamed picture and on its minimap: the camera (lat/lon/alt),
	 * its footprint on the ground (4 corners: near left, near right, far right, far left) and where each
	 * entity's name goes on screen (x, y from 0 to 1 of the viewport). Null without a player camera.
	 */
	TSharedPtr<FJsonObject> MakeViewJson() const;

	/**
	 * Per-frame work: auto-select, route clicks, route drawing. Runs at most once per
	 * engine frame; called from Tick and from the panel's NativeTick, so it keeps working
	 * even if the actor's own tick is not running.
	 */
	void UpdateFrame();

	/** Shows / hides the NavMesh overlay in the view (navigation show flag). */
	UFUNCTION(BlueprintCallable, Category = "Scenario")
	void SetNavMeshVisible(bool bVisible);

	UFUNCTION(BlueprintPure, Category = "Scenario")
	bool IsNavMeshVisible() const { return bNavMeshVisible; }

	/**
	 * Stream mode (step 3.7): the screen is being watched in the web as a Pixel Streaming video.
	 * Hides the Unreal panel and the engine's on-screen debug messages; off restores them.
	 */
	UFUNCTION(BlueprintCallable, Category = "Scenario")
	void SetStreamMode(bool bOn);

	UFUNCTION(BlueprintPure, Category = "Scenario")
	bool IsStreamMode() const { return bStreamMode; }

	/** Moves the viewer behind and above the selected entity (DistanceM away), looking at it. */
	UFUNCTION(BlueprintCallable, Category = "Scenario")
	void FocusOnSelected(float DistanceM = 10.f);

	/**
	 * Waypoint under the mouse (or the one being dragged). False if none.
	 * Used by the panel for the hover tooltip.
	 */
	bool GetHoveredWaypoint(UScenarioEntityComponent*& OutEntity, int32& OutIndex) const;

	bool IsDraggingWaypoint() const { return DragIndex != INDEX_NONE; }

	/** Moves the viewer to look at a world point from DistanceM away, keeping the current view direction. */
	UFUNCTION(BlueprintCallable, Category = "Scenario")
	void FocusOnLocation(const FVector& Target, float DistanceM = 30.f);

	/** Mouse distance (px) at which a waypoint marker counts as under the cursor. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scenario|UI")
	float WaypointPickRadiusPx = 18.f;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;

private:
	/** Hover, drag, right-click and add-point handling for route waypoints. */
	void HandleRouteInput(APlayerController* PC);
	/** Closest waypoint marker to the mouse within WaypointPickRadiusPx. */
	bool PickWaypoint(APlayerController* PC, UScenarioEntityComponent*& OutEntity, int32& OutIndex) const;
	/** Terrain point under the mouse, ignoring entities and markers. */
	bool TraceTerrainUnderCursor(APlayerController* PC, FVector& OutPoint) const;
	void EndDrag(APlayerController* PC);
	void DrawRoutes();

	/** Route markers are real mesh components (visible in any build), pooled and reused every frame. */
	void PlaceMarker(UStaticMesh* Mesh, UMaterialInstanceDynamic* Material, const FVector& Location, const FRotator& Rotation, const FVector& Scale);
	void PlaceSegment(const FVector& From, const FVector& To, UMaterialInstanceDynamic* Material, float Diameter);
	void InitMarkerAssets();
	/** The number of a waypoint, above its sphere, turned to the camera at a constant size on screen. */
	void PlaceNumber(int32 Number, const FVector& Location, bool bSelected);
	UPROPERTY() TArray<TObjectPtr<UTextRenderComponent>> NumberPool;
	int32 NumbersUsed = 0;
	FVector NumberCamLoc = FVector::ZeroVector;
	double NumberWorldPerPixel = 0.0; // world cm per screen pixel at 1 cm distance

	UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> MarkerPool;
	UPROPERTY() TObjectPtr<UStaticMesh> SphereMesh;
	UPROPERTY() TObjectPtr<UStaticMesh> CylinderMesh;
	UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> RouteMaterial;
	UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> OtherRouteMaterial;
	UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> TargetMaterial;
	UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> PathMaterial;
	UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> HoverMaterial;
	UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> ForeignMaterial;
	UPROPERTY() TObjectPtr<UStaticMesh> CubeMesh;
	int32 MarkersUsed = 0;
	bool bLoggedDraw = false;

	UPROPERTY() TObjectPtr<UScenarioPanelWidget> Panel;

	/** Name above every entity (local ones and ghosts of other simulators), in this many pixels. */
	UPROPERTY(EditAnywhere, Category = "Scenario|Labels")
	bool bShowEntityLabels = true;

	UPROPERTY(EditAnywhere, Category = "Scenario|Labels", meta = (ClampMin = "8", ClampMax = "64"))
	float LabelHeightPx = 18.f;

	void UpdateLabels();
	// components are owned by this actor (outer), so the GC keeps them alive through OwnedComponents
	TMap<TWeakObjectPtr<AActor>, TObjectPtr<UTextRenderComponent>> Labels;

	bool bStreamMode = false;
	bool bScreenMessagesBeforeStream = true;
	/** Other on-screen widgets hidden in stream mode (e.g. the Lat / Lon box), with their visibility before. */
	TArray<TPair<TWeakObjectPtr<UUserWidget>, ESlateVisibility>> HiddenForStream;

	TWeakObjectPtr<UScenarioEntityComponent> Selected;
	bool bRouteEditMode = false;

	TWeakObjectPtr<UScenarioEntityComponent> HoverEntity;
	int32 HoverIndex = INDEX_NONE;
	TWeakObjectPtr<UScenarioEntityComponent> DragEntity;
	int32 DragIndex = INDEX_NONE;
	uint64 LastUpdateFrame = 0;
	bool bNavMeshVisible = false;
	bool bLoggedTick = false;
};
