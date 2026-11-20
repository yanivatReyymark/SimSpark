#include "RealscapeGeoLibrary.h"

#include "EngineUtils.h"
#include "GeoreferenceActor.h"

AGeoreferenceActor* URealscapeGeoLibrary::GetGeoreference(const UObject* WorldContextObject)
{
	UWorld* World = GEngine ? GEngine->GetWorldFromContextObject(WorldContextObject, EGetWorldErrorMode::LogAndReturnNull) : nullptr;
	if (!World)
		return nullptr;

	for (TActorIterator<AGeoreferenceActor> It(World); It; ++It)
		return *It;

	return nullptr;
}

bool URealscapeGeoLibrary::WorldToGeo(const UObject* WorldContextObject, FVector WorldLocation, double& Lat, double& Lon, double& Alt)
{
	Lat = Lon = Alt = 0.0;

	if (const AGeoreferenceActor* Geo = GetGeoreference(WorldContextObject))
	{
		Geo->WorldToGeo(WorldLocation, Lat, Lon, Alt);
		return true;
	}
	return false;
}

bool URealscapeGeoLibrary::GeoToWorld(const UObject* WorldContextObject, double Lat, double Lon, double Alt, FVector& WorldLocation)
{
	WorldLocation = FVector::ZeroVector;

	if (const AGeoreferenceActor* Geo = GetGeoreference(WorldContextObject))
	{
		WorldLocation = Geo->GeoToWorld(Lat, Lon, Alt);
		return true;
	}
	return false;
}
