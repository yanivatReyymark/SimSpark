#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "Dom/JsonObject.h"
#include "ScenarioFileLibrary.generated.h"

/**
 * Scenario save / load (JSON).
 *
 * A scenario file holds the run settings and, per entity, its motion parameters,
 * initial condition (start lat/lon + heading) and route (lat/lon). Everything spatial is
 * geographic, so a file is independent of the UE map origin. Files live in
 * <Project>/Saved/Scenarios/ unless an absolute path is given.
 *
 * Format "ScenarioForge/1":
 * {
 *   "format": "ScenarioForge/1", "name": "...", "map": "/Game/...", "savedUtc": "...",
 *   "georeference": { "lat", "lon", "alt" },
 *   "clock": { "fixedStepHz", "timeScale" },
 *   "entities": [ { "id", "type", "actor", "speedMps", "turnRateDegPerSec", "arrivalRadiusM",
 *                   "yawOffsetDeg", "alignToTerrain", "loopRoute",
 *                   "start": { "lat", "lon", "alt", "headingDeg" },
 *                   "route": [ { "lat", "lon" } ] } ]
 * }
 * Entities are matched on load by id, then by actor name. Loading stops the clock and
 * resets every entity to its (new) start pose.
 */
UCLASS()
class SCENARIOCORE_API UScenarioFileLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintCallable, Category = "Scenario|File", meta = (WorldContext = "WorldContextObject"))
	static bool SaveScenario(const UObject* WorldContextObject, const FString& ScenarioName, FString& OutMessage);

	UFUNCTION(BlueprintCallable, Category = "Scenario|File", meta = (WorldContext = "WorldContextObject"))
	static bool LoadScenario(const UObject* WorldContextObject, const FString& ScenarioName, FString& OutMessage);

	/** Names (without .json) of the scenario files in the scenario directory. */
	UFUNCTION(BlueprintPure, Category = "Scenario|File")
	static TArray<FString> ListScenarios();

	/** The current scenario as a ScenarioForge/1 JSON object (no file written). Null if not in Play. */
	static TSharedPtr<FJsonObject> BuildScenarioJson(const UObject* WorldContextObject, const FString& ScenarioName, FString& OutMessage);

	/** Applies a ScenarioForge/1 JSON object to the running level (as LoadScenario does after reading the file). */
	static bool ApplyScenarioJson(const UObject* WorldContextObject, const TSharedPtr<FJsonObject>& Root, const FString& Label, FString& OutMessage);

	/**
	 * Adds an entity during Play: a copy of Template (its actor class, model and settings) at lat/lon,
	 * with no route. Id: WantedId if free, else the template's name with the next free number.
	 * HeadingDeg: compass (0 = north); negative = the template's current heading.
	 */
	static UScenarioEntityComponent* AddEntityCopy(UScenarioEntityComponent* Template, const FString& WantedId, double Lat, double Lon, float HeadingDeg, FString& OutMessage);

	/** Adds an entity of an actor class (from a scenario file whose template entity is gone). */
	static UScenarioEntityComponent* AddEntityOfClass(UWorld* World, UClass* ActorClass, const FString& Id, FString& OutMessage);

	/** Removes an entity from the running scenario (its actor is destroyed). */
	static bool RemoveEntity(UScenarioEntityComponent* Entity);

	/** "Car_01" -> the next free "Car_NN". */
	static FString MakeUniqueEntityId(UWorld* World, const FString& Base);

	/**
	 * The scenario loaded automatically when Play starts: the last one saved or loaded
	 * (Saved/Scenarios/_startup.json). Without it Play starts from the level as it is, and entities
	 * added during Play are gone.
	 */
	static bool GetStartupScenario(FString& OutName, bool& bOutLoadOnPlay);
	static void SetStartupScenario(const FString& Name, bool bLoadOnPlay);

	/** <Project>/Saved/Scenarios/ */
	UFUNCTION(BlueprintPure, Category = "Scenario|File")
	static FString GetScenarioDirectory();

	/** Name -> full path (.json added; relative names go to the scenario directory). */
	UFUNCTION(BlueprintPure, Category = "Scenario|File")
	static FString ResolveScenarioPath(const FString& ScenarioName);
};
