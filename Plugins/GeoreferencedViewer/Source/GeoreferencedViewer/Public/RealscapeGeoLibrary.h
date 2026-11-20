#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "RealscapeGeoLibrary.generated.h"

class AGeoreferenceActor;

/**
 * Blueprint helpers for the runtime position widget (and any other gameplay code):
 * find the level's GeoreferenceActor and convert between UE world positions and
 * geographic coordinates without wiring an actor reference by hand.
 */
UCLASS()
class GEOREFERENCEDVIEWER_API URealscapeGeoLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/** The level's georeference actor, or null if the level has none (scene not imported). */
	UFUNCTION(BlueprintPure, Category = "Realscape|Geo", meta = (WorldContext = "WorldContextObject"))
	static AGeoreferenceActor* GetGeoreference(const UObject* WorldContextObject);

	/** UE world position (cm) -> lat/lon (degrees) and altitude (metres). False if no georeference actor. */
	UFUNCTION(BlueprintPure, Category = "Realscape|Geo", meta = (WorldContext = "WorldContextObject"))
	static bool WorldToGeo(const UObject* WorldContextObject, FVector WorldLocation, double& Lat, double& Lon, double& Alt);

	/** Lat/lon (degrees) and altitude (metres) -> UE world position (cm). False if no georeference actor. */
	UFUNCTION(BlueprintPure, Category = "Realscape|Geo", meta = (WorldContext = "WorldContextObject"))
	static bool GeoToWorld(const UObject* WorldContextObject, double Lat, double Lon, double Alt, FVector& WorldLocation);
};
