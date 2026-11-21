#pragma once

#include "CoreMinimal.h"
#include "ScenarioTypes.generated.h"

/** Run state of the scenario clock. */
UENUM(BlueprintType)
enum class EScenarioRunState : uint8
{
	Stopped,
	Running,
	Paused
};

/** A route point stored in geographic coordinates (WGS-84 degrees), independent of any UE map origin. */
USTRUCT(BlueprintType)
struct SCENARIOCORE_API FScenarioGeoPoint
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scenario")
	double Lat = 0.0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scenario")
	double Lon = 0.0;
};

/**
 * Snapshot of an entity's state at a simulation step.
 * This is the record that will later be published to the other simulators / recorder.
 */
USTRUCT(BlueprintType)
struct SCENARIOCORE_API FScenarioEntityState
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Scenario")
	FString EntityId;

	UPROPERTY(BlueprintReadOnly, Category = "Scenario")
	FString EntityType;

	/** Simulation time of the last step (s). */
	UPROPERTY(BlueprintReadOnly, Category = "Scenario")
	double SimTime = 0.0;

	UPROPERTY(BlueprintReadOnly, Category = "Scenario")
	double Lat = 0.0;

	UPROPERTY(BlueprintReadOnly, Category = "Scenario")
	double Lon = 0.0;

	/** Metres above the ellipsoid, per the level's georeference. */
	UPROPERTY(BlueprintReadOnly, Category = "Scenario")
	double Alt = 0.0;

	/** Compass heading of travel, degrees clockwise from north. */
	UPROPERTY(BlueprintReadOnly, Category = "Scenario")
	float HeadingDeg = 0.f;

	UPROPERTY(BlueprintReadOnly, Category = "Scenario")
	float SpeedMps = 0.f;

	UPROPERTY(BlueprintReadOnly, Category = "Scenario")
	int32 WaypointIndex = 0;

	UPROPERTY(BlueprintReadOnly, Category = "Scenario")
	int32 WaypointCount = 0;

	UPROPERTY(BlueprintReadOnly, Category = "Scenario")
	bool bRouteComplete = false;

	UPROPERTY(BlueprintReadOnly, Category = "Scenario")
	bool bGeoValid = false;

	/** Stopped (or creeping) because an obstacle is ahead. */
	UPROPERTY(BlueprintReadOnly, Category = "Scenario")
	bool bBlocked = false;

	/** Name of the obstacle ahead, when blocked. */
	UPROPERTY(BlueprintReadOnly, Category = "Scenario")
	FString BlockedBy;

	/** Distance to the nearest obstacle ahead (m); negative when none within look-ahead. */
	UPROPERTY(BlueprintReadOnly, Category = "Scenario")
	float ObstacleDistanceM = -1.f;
};
