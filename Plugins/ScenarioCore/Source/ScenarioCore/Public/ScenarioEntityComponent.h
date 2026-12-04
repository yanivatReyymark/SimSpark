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

	/** Added during Play as a copy of this entity (id); saved so loading can add it again. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Scenario|Entity")
	FString CopiedFrom;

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

	/**
	 * Plan the way to each waypoint on the NavMesh (around buildings, walls, trees, steep slopes)
	 * instead of driving straight at it. Falls back to straight driving if there is no path.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scenario|Navigation")
	bool bUsePathPlanning = true;

	/**
	 * Mobility profile (Config/SimSpark/Mobility.json): "road", "offroad", "foot", ... It picks the
	 * NavMesh of that kind of entity and how much it prefers roads over open terrain, and sets the
	 * step and slope of the obstacle check. Empty: by EntityType (typeDefaults in the file).
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scenario|Navigation")
	FString Mobility;

	/** Sets the mobility profile (empty: by type), takes its step and slope, and replans. */
	UFUNCTION(BlueprintCallable, Category = "Scenario|Navigation")
	void SetMobility(const FString& Profile);

	/** The profile in use: Mobility, or the default for EntityType. */
	UFUNCTION(BlueprintPure, Category = "Scenario|Navigation")
	FString GetResolvedMobility() const;

	/** Sets path planning on/off and replans. */
	UFUNCTION(BlueprintCallable, Category = "Scenario|Navigation")
	void SetUsePathPlanning(bool bEnable);

	/** Human-readable state of the planned path (for the UI). */
	UFUNCTION(BlueprintPure, Category = "Scenario|Navigation")
	FString GetPathStatus() const { return PathStatus; }

	/** Planned path points (world), and the index of the point currently steered to. */
	const TArray<FVector>& GetPlannedPath() const { return PathPoints; }
	int32 GetPlannedPathIndex() const { return PathIndex; }
	bool HasPlannedPath() const { return bPathValid && bUsePathPlanning; }

	/** Look ahead along the direction of travel and brake / stop before obstacles. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scenario|Obstacles")
	bool bAvoidObstacles = true;

	/** Bumps lower than this (curbs, debris) are driven over, not treated as obstacles (cm). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scenario|Obstacles", meta = (ClampMin = "0"))
	float StepHeightCm = 35.f;

	/** Surfaces steeper than this count as obstacles (walls, rails, too-steep slopes) (deg). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scenario|Obstacles", meta = (ClampMin = "5", ClampMax = "89"))
	float MaxSlopeDeg = 35.f;

	/** Gap kept in front of an obstacle when stopped (m). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scenario|Obstacles", meta = (ClampMin = "0"))
	float StopMarginM = 1.0f;

	/** Braking deceleration (m/s^2). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scenario|Motion", meta = (ClampMin = "0.5"))
	float BrakeDecelMps2 = 6.f;

	/** Acceleration (m/s^2). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scenario|Motion", meta = (ClampMin = "0.1"))
	float AccelMps2 = 2.5f;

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

	/**
	 * Moves an existing waypoint to a lat/lon. bReplan=false while it is being dragged
	 * (cheap, every frame); call once more with true (or InvalidateRoutePath) when done.
	 */
	UFUNCTION(BlueprintCallable, Category = "Scenario|Route")
	bool SetWaypointGeo(int32 Index, double Lat, double Lon, bool bReplan = true);

	/** Moves an existing waypoint to a world position (converted to lat/lon). */
	UFUNCTION(BlueprintCallable, Category = "Scenario|Route")
	bool SetWaypointWorld(int32 Index, const FVector& WorldLocation, bool bReplan = true);

	/** Inserts a waypoint at Index (INDEX_NONE or >= count: appends). */
	UFUNCTION(BlueprintCallable, Category = "Scenario|Route")
	bool InsertWaypointGeo(int32 Index, double Lat, double Lon);

	/** Removes a waypoint; the entity keeps heading to the same next point where possible. */
	UFUNCTION(BlueprintCallable, Category = "Scenario|Route")
	bool RemoveWaypoint(int32 Index);

	/** Drops the planned NavMesh path so it is planned again on the next step. */
	UFUNCTION(BlueprintCallable, Category = "Scenario|Route")
	void InvalidateRoutePath() { InvalidatePath(); }

	/** World position of a waypoint, on the ground. False if out of range / no georeference. */
	UFUNCTION(BlueprintPure, Category = "Scenario|Route")
	bool GetWaypointWorld(int32 Index, FVector& OutWorldLocation) const;

	/** The way the entity will drive from here: its location, the planned path to the current
	 *  waypoint (if planned), then the remaining waypoints. World positions. */
	void GetPathAhead(TArray<FVector>& OutPoints) const;

	/** Back to the initial pose and the first waypoint. */
	UFUNCTION(BlueprintCallable, Category = "Scenario|Entity")
	void ResetEntity();

	UFUNCTION(BlueprintPure, Category = "Scenario|Entity")
	FScenarioEntityState GetEntityState() const;

	UFUNCTION(BlueprintPure, Category = "Scenario|Entity")
	FString GetResolvedEntityId() const;

	/** Body box in the travel frame relative to the pivot (cm), measured on BeginPlay. */
	FBox GetBodyBoxTravel() const { return BodyBoxTravel; }

	/** Initial pose (where Stop / Reset returns to), in geographic terms. False if no georeference. */
	UFUNCTION(BlueprintPure, Category = "Scenario|Entity")
	bool GetStartPose(double& OutLat, double& OutLon, double& OutAlt, float& OutHeadingDeg) const;

	/**
	 * Sets the scenario initial condition: start position (lat/lon, height from the ground)
	 * and compass heading of travel; the entity is reset there.
	 */
	UFUNCTION(BlueprintCallable, Category = "Scenario|Entity")
	bool SetStartPose(double Lat, double Lon, float HeadingDeg);

	// ---- behaviour control (6.1): an activity steers the entity instead of its Route ----

	/** Move to WorldGoal (on the ground) at SpeedMps, planned on the NavMesh like a waypoint. */
	void SetBehaviorGoal(const FVector& WorldGoal, float GoalSpeedMps, float ArriveM = 1.5f);
	/** Stand still (brakes to a stop). */
	void SetBehaviorHold();
	/** Back to following the Route. */
	void ClearBehaviorControl();
	bool IsUnderBehaviorControl() const { return BehaviorMode != EBehaviorMode::None; }
	/** The last goal set was reached (until a new goal is set). */
	bool HasReachedBehaviorGoal() const { return bBehaviorGoalReached; }
	/** World position on the ground at lat/lon. */
	bool GeoToGroundWorld(double Lat, double Lon, FVector& OutWorld) const;
	/** The actors attached to the owner changed (a copy got its model parts): gather them again. */
	void RefreshModel();
	/** A copy has the same model as Template: take its travel direction and model calibration. */
	void CopyTravelFrameFrom(const UScenarioEntityComponent* Template);
	/** Compass heading of travel (0 = north, clockwise). */
	double GetHeadingDeg() const { return FRotator::NormalizeAxis(TravelYawDeg + 90.0); }

	/** Height of the pivot above the ground, as measured on the entity placed in the level. */
	double GetGroundClearanceCm() const { return GroundClearanceCm; }
	/** For a copy spawned in the air: take the clearance of the entity it copies. */
	void SetGroundClearanceCm(double Cm) { GroundClearanceCm = Cm; }

	/** Ground under a world position (Z replaced). */
	bool GroundUnder(const FVector& World, FVector& OutWorld) const;
	float GetCurrentSpeedMps() const { return CurrentSpeedMps; }
	double GetTravelYawDeg() const { return TravelYawDeg; }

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
	void PlanPathTo(const FVector& From, const FVector& To);
	void ApplyMobilityLimits();
	void InvalidatePath();
	void MeasureBodyExtents();
	/**
	 * Sweeps the body box (oriented by BodyYaw) from Pivot along MoveDir. Returns the distance (cm)
	 * the body can travel before touching an obstacle, or < 0 if clear within LookCm.
	 * Walkable surfaces (flatter than MaxSlopeDeg) and bumps below StepHeightCm are not obstacles.
	 */
	double SweepAhead(const FVector& Pivot, double BodyYaw, const FVector& MoveDir, double LookCm, FString& OutHitName) const;

	enum class EBehaviorMode : uint8 { None, Goal, Hold };
	EBehaviorMode BehaviorMode = EBehaviorMode::None;
	FVector BehaviorGoal = FVector::ZeroVector;
	FVector PlannedBehaviorGoal = FVector::ZeroVector;
	float BehaviorSpeedMps = 0.f;
	float BehaviorArriveM = 1.5f;
	bool bBehaviorGoalReached = false;
	double NextBehaviorReplanTime = 0.0;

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

	/** Body box in the travel frame, relative to the pivot (cm), measured on BeginPlay. */
	FBox BodyBoxTravel = FBox(FVector(-200.0, -90.0, -50.0), FVector(200.0, 90.0, 100.0));
	/** NavMesh path to the current waypoint. */
	TArray<FVector> PathPoints;
	int32 PathIndex = 0;
	int32 PlannedForWaypoint = INDEX_NONE;
	bool bPathValid = false;
	FString PathStatus = TEXT("direct");

	/** Smoothed ground "up" used for pitch/roll; only walkable normals feed it. */
	FVector SmoothedUp = FVector::UpVector;
	bool bBlocked = false;
	FString BlockedBy;
	float ObstacleDistanceM = -1.f;

	/** Owner + all attached actors; ignored by ground traces. */
	TArray<TWeakObjectPtr<AActor>> Hierarchy;
};
