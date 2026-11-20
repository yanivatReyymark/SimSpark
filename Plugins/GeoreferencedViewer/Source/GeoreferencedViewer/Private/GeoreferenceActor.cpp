#include "GeoreferenceActor.h"

namespace
{
	// WGS-84 ellipsoid - same constants and formulas as the Unity side (GeoUtils.LLAtoENU /
	// ENUtoLLA, local ENU approximation), so coordinates round-trip identically between the
	// Unity exporter and this viewer.
	constexpr double WgsA  = 6378137.0;                  // semi-major axis
	constexpr double WgsF  = 1.0 / 298.257223563;        // flattening
	constexpr double WgsB  = WgsA * (1.0 - WgsF);              // semi-minor axis
	constexpr double WgsE2 = 1.0 - (WgsB * WgsB) / (WgsA * WgsA);    // eccentricity squared
	constexpr double Deg2Rad = UE_DOUBLE_PI / 180.0;

	// Radii of curvature at the reference latitude:
	// M = meridional (north-south), N = prime vertical (east-west)
	void RadiiOfCurvature(double RefLatDeg, double& OutM, double& OutN, double& OutCosLat)
	{
		const double SinLat = FMath::Sin(RefLatDeg * Deg2Rad);
		OutCosLat = FMath::Cos(RefLatDeg * Deg2Rad);
		const double D = 1.0 - WgsE2 * SinLat * SinLat;
		OutM = WgsA * (1.0 - WgsE2) / FMath::Pow(D, 1.5);
		OutN = WgsA / FMath::Sqrt(D);
	}
}

AGeoreferenceActor::AGeoreferenceActor()
{
	// a bare root so the actor has a transform and shows in the viewport
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetActorEnableCollision(false);
}

FVector AGeoreferenceActor::GeoToWorld(double Lat, double Lon, double Alt) const
{
	double M, N, CosLat;
	RadiiOfCurvature(OriginLat, M, N, CosLat);

	// identical to GeoUtils.LLAtoENU
	const double EastMeters  = N * (Lon - OriginLon) * Deg2Rad * CosLat;
	const double NorthMeters = M * (Lat - OriginLat) * Deg2Rad;
	const double UpMeters    = Alt - OriginAlt;

	// ENU -> UE axes: X = east, Y = -north, Z = up (metres -> centimetres),
	// matching the importer's UnityToUnreal() axis convention.
	const FVector Local(EastMeters * 100.0, -NorthMeters * 100.0, UpMeters * 100.0);

	// Goes through the actor transform so the whole dataset can be moved/rotated if ever needed.
	return GetActorTransform().TransformPosition(Local);
}

void AGeoreferenceActor::WorldToGeo(const FVector& WorldLocation, double& Lat, double& Lon, double& Alt) const
{
	const FVector Local = GetActorTransform().InverseTransformPosition(WorldLocation);

	const double EastMeters  =  Local.X / 100.0;
	const double NorthMeters = -Local.Y / 100.0;
	const double UpMeters    =  Local.Z / 100.0;

	double M, N, CosLat;
	RadiiOfCurvature(OriginLat, M, N, CosLat);

	// identical to GeoUtils.ENUtoLLA
	Lat = OriginLat + (NorthMeters / M) / Deg2Rad;
	Lon = OriginLon + (EastMeters / N / CosLat) / Deg2Rad;
	Alt = OriginAlt + UpMeters;
}
