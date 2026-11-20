#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "ScenarioTypes.h"
#include "ScenarioEntityComponent.generated.h"

/**
 * Turns the owning actor (and everything attached to it) into a dynamic scenario entity.
 *
 * Add it to the ROOT of an entity hierarchy that is already placed in the level
 * (e.g. Free_Racing_Car). On BeginPlay the whole attached hierarchy is made Movable,
 * the entity registers with the scenario clock, and on every fixed simulation step it
 * drives along its Route:
 *   - position moves straight toward the current waypoint at SpeedMps,
 *   - height is clamped to the ground under it (line trace, keeping the initial clearance),
 *   - the visual heading turns toward the waypoint at TurnRateDegPerSec,
 *   - optionally pitch/roll follow the terrain normal.
 * Route points are stored as lat/lon (via the level's GeoreferenceActor), so a scenario
 * is independent of the UE map origin.
 */
UCLASS(ClassGroup = (Scenario), meta = (BlueprintSpawnableComponent))
class SCENARIOCORE_API UScenarioEntityComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UScenarioEntityComponent();

	/** Unique id within the scenario. Empty = owner actor name. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scenario|Entity")
	FString EntityId;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scenario|Entity")
	FString EntityType = TEXT("GroundVehicle");

	/** Cruise speed along the route (m/s). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scenario|Motion", meta = (ClampMin = "0", ClampMax = "100"))
	float SpeedMps = 8.f;

	/** How fast the body turns toward the next waypoint (deg/s). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scenario|Motion", meta = (ClampMin = "1"))
	float TurnRateDegPerSec = 120.f;

	/** A waypoint counts as reached within this distance (m). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scenario|Motion", meta = (ClampMin = "0.1"))
	float ArrivalRadiusM = 1.5f;

	/**
	 * Extra yaw (deg) added to the auto-detected model forward direction.
	 * The forward axis is detected on BeginPlay as the root's horizontal local axis that
	 * best matches the long side of the vehicle. If it drives backwards set 180,
	 * sideways set 90 / -90.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scenario|Motion")
	float YawOffsetDeg = 0.f;

	/** Pitch/roll follow the ground normal under the entity. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scenario|Motion")
	bool bAlignToTerrain = true;

	/** Start over from the first waypoint at the end of the route. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scenario|Route")
	bool bLoopRoute = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scenario|Route")
	TArray<FScenarioGeoPoint> Route;

	/** Appends a waypoint at a world position (converted to lat/lon). */
	UFUNCTION(BlueprintCallable, Category = "Scenario|Route")
	bool AddWaypointWorld(const FVector& WorldLocation);

	UFUNCTION(BlueprintCallable, Category = "Scenario|Route")
	void ClearRoute();

	/** World position of a waypoint, on the ground. False if out of range / no georeference. */
	UFUNCTION(BlueprintPure, Category = "Scenario|Route")
	bool GetWaypointWorld(int32 Index, FVector& OutWorldLocation) const;

	/** Back to the initial pose and the first waypoint. */
	UFUNCTION(BlueprintCallable, Category = "Scenario|Entity")
	void ResetEntity();

	UFUNCTION(BlueprintPure, Category = "Scenario|Entity")
	FScenarioEntityState GetEntityState() const;

	UFUNCTION(BlueprintPure, Category = "Scenario|Entity")
	FString GetResolvedEntityId() const;

	/** Initial pose (where Stop / Reset returns to), in geographic terms. False if no georeference. */
	UFUNCTION(BlueprintPure, Category = "Scenario|Entity")
	bool GetStartPose(double& OutLat, double& OutLon, double& OutAlt, float& OutHeadingDeg) const;

	/**
	 * Sets the scenario initial condition: start position (lat/lon, height from the ground)
	 * and compass heading of travel; the entity is reset there.
	 */
	UFUNCTION(BlueprintCallable, Category = "Scenario|Entity")
	bool SetStartPose(double Lat, double Lon, float HeadingDeg);

	/** One fixed simulation step - called by UScenarioClockSubsystem. */
	void SimStep(double StepSeconds, double SimTimeNow);

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	void CollectHierarchy();
	void EnsureMovable();
	bool TraceGround(const FVector& Above, FVector& OutPoint, FVector& OutNormal) const;
	FQuat MakeBodyRotation(double TravelYaw, const FVector& GroundNormal, bool bHaveNormal) const;
	double DetectInitialTravelYaw() const;

	FTransform InitialTransform;
	/** Body rotation relative to the travel frame (keeps import axis corrections such as a 90 deg roll). */
	FQuat ModelOffset = FQuat::Identity;
	double InitialTravelYawDeg = 0.0;
	double TravelYawDeg = 0.0;
	double GroundClearanceCm = 0.0;
	float CurrentSpeedMps = 0.f;
	int32 TargetIndex = 0;
	bool bRouteComplete = false;
	double LastSimTime = 0.0;

	/** Owner + all attached actors; ignored by ground traces. */
	TArray<TWeakObjectPtr<AActor>> Hierarchy;
};
