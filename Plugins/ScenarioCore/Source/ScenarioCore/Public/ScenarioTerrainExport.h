#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "ScenarioTerrainExport.generated.h"

/**
 * Exports what the web 3D view needs, for every map under Gateway/public/maps/<id>/:
 *   terrain.bin   Float32 little-endian heights (altitude, m), rows north -> south, columns west -> east
 *   terrain.json  grid description (spacing, extent in local E/N metres, altitude range)
 *   objects.json  boxes of the static models (walls, buildings, ...) with collision
 * The grid covers the orthophoto (its affine: the saved calibration if there is one).
 * Heights come from the Landscape only (no trees, walls or vehicles).
 */
UCLASS()
class SCENARIOCORE_API UScenarioTerrainExport : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintCallable, Category = "Scenario|Web", meta = (WorldContext = "WorldContextObject"))
	static bool ExportForWeb(const UObject* WorldContextObject, float SpacingM, FString& OutMessage);
};
