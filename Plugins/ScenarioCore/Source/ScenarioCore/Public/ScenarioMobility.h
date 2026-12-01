#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "NavAreas/NavArea.h"
#include "AI/Navigation/NavRelevantInterface.h"
#include "ScenarioMobility.generated.h"

/**
 * Mobility (plan 2.8): what kind of ground an entity moves on and how much it prefers each kind.
 *
 *  - Profiles come from Config/SimSpark/Mobility.json (no rebuild): NavMesh agent, step, slope, and a
 *    cost per kind of ground ("road", "terrain"). A road car pays a lot off the road, so its planned
 *    path keeps to the roads; an off-road vehicle cuts across; a person walks anywhere.
 *  - Roads are marked on the NavMesh by AScenarioRoadAreas (see below) with UScenarioNavArea_Road.
 *    Everything else is the default area ("terrain").
 */

/** Road surface (from the road meshes of the terrain). */
UCLASS(Config = Engine)
class SCENARIOCORE_API UScenarioNavArea_Road : public UNavArea
{
	GENERATED_BODY()
public:
	UScenarioNavArea_Road();
};

struct FScenarioMobilityProfile
{
	FString Name;
	FString Label;
	/** NavMesh agent (DefaultEngine.ini SupportedAgents). None: the default NavMesh. */
	FName Agent;
	float StepCm = 35.f;
	float SlopeDeg = 35.f;
	/** Cost per kind of ground: "road", "terrain". */
	TMap<FString, float> Cost;
	TArray<FString> Blocked;
};

/** Settings for marking the roads (Mobility.json "areas.road"). */
struct FScenarioRoadMarkingSettings
{
	TArray<FString> MeshPathContains = { TEXT("/Roads/") };
	TArray<FString> ExcludePathContains;
	float MaxSlopeDeg = 25.f;
	float CellM = 1.f;
};

UCLASS()
class SCENARIOCORE_API UScenarioMobility : public UObject
{
	GENERATED_BODY()
public:
	/** Reads Mobility.json again (called when Play starts). */
	static void Reload();

	/** The profile by name; unknown or empty: the one for EntityType (typeDefaults), then "road". */
	static const FScenarioMobilityProfile& Resolve(const FString& ProfileName, const FString& EntityType);

	static bool HasProfile(const FString& ProfileName);

	/** name -> label, for the UI. */
	static TArray<TPair<FString, FString>> List();

	static FScenarioRoadMarkingSettings RoadMarking();

	static FString ConfigFile();
};

/**
 * Marks the roads of the terrain on the NavMesh, so mobility profiles can prefer or avoid them.
 *
 * One per level. In the editor press "Mark roads" (Details panel): the road meshes (Mobility.json
 * areas.road) are rasterized into 1 m cells and stored here as boxes; then rebuild the NavMesh
 * (Build > Build Paths). The boxes are saved with the level - nothing is computed at run time.
 */
UCLASS(hidecategories = (Rendering, Replication, Collision, Input, HLOD, Physics, Networking, LevelInstance, Cooking, DataLayers, WorldPartition))
class SCENARIOCORE_API AScenarioRoadAreas : public AActor, public INavRelevantInterface
{
	GENERATED_BODY()

public:
	AScenarioRoadAreas();

	/** Finds the road meshes in the level and stores their footprint as road areas. */
	UFUNCTION(CallInEditor, Category = "Scenario|Roads", meta = (DisplayName = "Mark roads"))
	void MarkRoads();

	/** Sets each agent NavMesh's max slope from Mobility.json (RecastNavMesh-<agent> actors). */
	UFUNCTION(CallInEditor, Category = "Scenario|Roads", meta = (DisplayName = "Apply slopes to NavMeshes"))
	void ApplySlopesToNavMeshes();

	UFUNCTION(CallInEditor, Category = "Scenario|Roads", meta = (DisplayName = "Clear"))
	void ClearAreas();

	/** Road boxes (world space). */
	UPROPERTY(VisibleAnywhere, Category = "Scenario|Roads")
	TArray<FBox> RoadBoxes;

	UPROPERTY(VisibleAnywhere, Category = "Scenario|Roads")
	FString LastResult;

	// INavRelevantInterface
	virtual void GetNavigationData(FNavigationRelevantData& Data) const override;
	virtual FBox GetNavigationBounds() const override;
	virtual bool IsNavigationRelevant() const override { return RoadBoxes.Num() > 0; }

private:
	void NavDataChanged();
};
