#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "GeoreferenceActor.generated.h"

/**
 * Empty actor placed at the world origin, holding the dataset's geographic origin.
 *
 * Lives in the game (Runtime) module so it is available in packaged builds and
 * usable from gameplay code / UMG. The editor-only importer plugin spawns it by
 * class path ("/Script/GeoreferencedViewer.GeoreferenceActor") and fills the
 * Origin* properties via reflection, so the plugin has NO link dependency on
 * this module.
 *
 * Conversion model: local tangent plane at the origin (WGS-84 metres-per-degree
 * at the origin latitude). Accurate to well under a metre at city scale.
 * Axis convention matches the importer's UnityToUnreal():
 *   UE X = east, UE Y = -north, UE Z = up   (metres -> centimetres)
 */
UCLASS()
class GEOREFERENCEDVIEWER_API AGeoreferenceActor : public AActor
{
	GENERATED_BODY()

public:
	AGeoreferenceActor();

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Georeference")
	double OriginLat = 0.0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Georeference")
	double OriginLon = 0.0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Georeference")
	double OriginAlt = 0.0;

	/** Geographic coordinates (degrees / metres above the ellipsoid) -> UE world position (cm). */
	UFUNCTION(BlueprintPure, Category = "Georeference")
	FVector GeoToWorld(double Lat, double Lon, double Alt) const;

	/** UE world position (cm) -> geographic coordinates (degrees / metres). */
	UFUNCTION(BlueprintPure, Category = "Georeference")
	void WorldToGeo(const FVector& WorldLocation, double& Lat, double& Lon, double& Alt) const;
};
