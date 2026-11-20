#include "ScenarioEntityComponent.h"

#include "CollisionQueryParams.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Math/RotationMatrix.h"
#include "GeoreferenceActor.h"
#include "RealscapeGeoLibrary.h"
#include "ScenarioClockSubsystem.h"

namespace
{
	// ground traces start this far above the entity, so bridges/tunnel roofs overhead are skipped
	constexpr double ScenarioGroundProbeUpCm = 500.0;
	constexpr double ScenarioGroundProbeDownCm = 200000.0;
	// waypoint markers have no current height - probe from 1 km above the map origin
	// (the downward probe is ScenarioGroundProbeDownCm = 2 km, so it reaches 1 km below)
	constexpr double ScenarioWaypointProbeZ = 100000.0;
}

UScenarioEntityComponent::UScenarioEntityComponent()
{
	PrimaryComponentTick.bCanEverTick = false; // driven by the scenario clock, not by frame ticks
}

void UScenarioEntityComponent::BeginPlay()
{
	Super::BeginPlay();

	AActor* Owner = GetOwner();
	if (!Owner)
		return;

	CollectHierarchy();
	EnsureMovable();

	InitialTransform = Owner->GetActorTransform();
	InitialTravelYawDeg = DetectInitialTravelYaw();
	TravelYawDeg = InitialTravelYawDeg;
	ModelOffset = FRotator(0.0, InitialTravelYawDeg, 0.0).Quaternion().Inverse() * InitialTransform.GetRotation();

	// keep the clearance the entity was placed with (pivot height above the ground)
	FVector Ground, Normal;
	if (TraceGround(Owner->GetActorLocation() + FVector(0, 0, ScenarioGroundProbeUpCm), Ground, Normal))
		GroundClearanceCm = Owner->GetActorLocation().Z - Ground.Z;

	if (UWorld* World = GetWorld())
	{
		if (UScenarioClockSubsystem* Clock = World->GetSubsystem<UScenarioClockSubsystem>())
			Clock->RegisterEntity(this);
	}
}

void UScenarioEntityComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UWorld* World = GetWorld())
	{
		if (UScenarioClockSubsystem* Clock = World->GetSubsystem<UScenarioClockSubsystem>())
			Clock->UnregisterEntity(this);
	}
	Super::EndPlay(EndPlayReason);
}

void UScenarioEntityComponent::CollectHierarchy()
{
	Hierarchy.Reset();
	AActor* Owner = GetOwner();
	if (!Owner)
		return;

	Hierarchy.Add(Owner);
	TArray<AActor*> Attached;
	Owner->GetAttachedActors(Attached, /*bResetArray=*/true, /*bRecursivelyIncludeAttachedActors=*/true);
	for (AActor* Child : Attached)
		Hierarchy.Add(Child);
}

void UScenarioEntityComponent::EnsureMovable()
{
	// Imported scene parts are usually Static; a Static child under a moving parent
	// is not allowed to move, so promote the whole hierarchy.
	for (const TWeakObjectPtr<AActor>& Weak : Hierarchy)
	{
		AActor* Part = Weak.Get();
		if (!Part)
			continue;

		TInlineComponentArray<USceneComponent*> SceneComponents(Part);
		for (USceneComponent* Comp : SceneComponents)
		{
			if (Comp && Comp->Mobility != EComponentMobility::Movable)
				Comp->SetMobility(EComponentMobility::Movable);
		}
	}
}

bool UScenarioEntityComponent::TraceGround(const FVector& Above, FVector& OutPoint, FVector& OutNormal) const
{
	UWorld* World = GetWorld();
	if (!World)
		return false;

	FCollisionQueryParams Params(SCENE_QUERY_STAT(ScenarioEntityGround), /*bTraceComplex=*/false);
	for (const TWeakObjectPtr<AActor>& Weak : Hierarchy)
	{
		if (const AActor* Part = Weak.Get())
			Params.AddIgnoredActor(Part);
	}

	FHitResult Hit;
	const FVector End = Above - FVector(0, 0, ScenarioGroundProbeDownCm);
	if (!World->LineTraceSingleByChannel(Hit, Above, End, ECC_Visibility, Params))
		return false;

	OutPoint = Hit.ImpactPoint;
	OutNormal = Hit.ImpactNormal;
	return true;
}

FQuat UScenarioEntityComponent::MakeBodyRotation(double TravelYaw, const FVector& GroundNormal, bool bHaveNormal) const
{
	const double YawRad = FMath::DegreesToRadians(TravelYaw);
	const FVector Forward(FMath::Cos(YawRad), FMath::Sin(YawRad), 0.0);

	FQuat Travel;
	if (bAlignToTerrain && bHaveNormal && GroundNormal.Z > 0.2)
		Travel = FRotationMatrix::MakeFromXZ(Forward, GroundNormal).ToQuat();
	else
		Travel = FRotator(0.0, TravelYaw, 0.0).Quaternion();

	// travel frame -> body (keeps the model's own axis convention)
	return Travel * ModelOffset;
}

double UScenarioEntityComponent::DetectInitialTravelYaw() const
{
	const AActor* Owner = GetOwner();
	if (!Owner)
		return 0.0;

	// long horizontal direction of the whole vehicle (world AABB of the hierarchy)
	FBox Bounds(ForceInit);
	for (const TWeakObjectPtr<AActor>& Weak : Hierarchy)
	{
		if (const AActor* Part = Weak.Get())
			Bounds += Part->GetComponentsBoundingBox(/*bNonColliding=*/true);
	}
	const FVector Extent = Bounds.IsValid ? Bounds.GetExtent() : FVector(1.0, 0.0, 0.0);
	const FVector LongDir = Extent.X >= Extent.Y ? FVector::XAxisVector : FVector::YAxisVector;

	// pick the root's local axis that is horizontal and best aligned with the long side
	const FQuat Root = Owner->GetActorQuat();
	const FVector Axes[3] = { Root.GetAxisX(), Root.GetAxisY(), Root.GetAxisZ() };
	FVector Best = Axes[0];
	double BestScore = -1.0;
	for (const FVector& Axis : Axes)
	{
		const FVector Flat(Axis.X, Axis.Y, 0.0);
		if (Flat.SizeSquared() < 0.5) // mostly vertical - not a driving direction
			continue;
		const double Score = FMath::Abs(FVector::DotProduct(Flat.GetSafeNormal(), LongDir));
		if (Score > BestScore)
		{
			BestScore = Score;
			Best = Flat;
		}
	}

	return FRotator::NormalizeAxis(FMath::RadiansToDegrees(FMath::Atan2(Best.Y, Best.X)) + YawOffsetDeg);
}

void UScenarioEntityComponent::SimStep(double StepSeconds, double SimTimeNow)
{
	LastSimTime = SimTimeNow;

	AActor* Owner = GetOwner();
	if (!Owner || Route.Num() == 0 || bRouteComplete)
	{
		CurrentSpeedMps = 0.f;
		return;
	}

	FVector Target;
	if (!GetWaypointWorld(TargetIndex, Target))
	{
		CurrentSpeedMps = 0.f;
		return;
	}

	const FVector Location = Owner->GetActorLocation();
	FVector2D Pos(Location.X, Location.Y);
	const FVector2D ToTarget = FVector2D(Target.X, Target.Y) - Pos;
	const double Distance = ToTarget.Size();

	if (Distance <= ArrivalRadiusM * 100.0)
	{
		++TargetIndex;
		if (TargetIndex >= Route.Num())
		{
			if (bLoopRoute)
			{
				TargetIndex = 0;
			}
			else
			{
				TargetIndex = Route.Num() - 1;
				bRouteComplete = true;
				CurrentSpeedMps = 0.f;
			}
		}
		return;
	}

	// heading turns toward the waypoint at a bounded rate
	const double DesiredYaw = FMath::RadiansToDegrees(FMath::Atan2(ToTarget.Y, ToTarget.X));
	const double YawError = FMath::FindDeltaAngleDegrees(TravelYawDeg, DesiredYaw);
	const double MaxTurn = TurnRateDegPerSec * StepSeconds;
	TravelYawDeg = FRotator::NormalizeAxis(TravelYawDeg + FMath::Clamp(YawError, -MaxTurn, MaxTurn));

	// slow down while the body is still far from facing the waypoint
	const double TurnFactor = FMath::Clamp(1.0 - FMath::Abs(YawError) / 120.0, 0.2, 1.0);
	CurrentSpeedMps = static_cast<float>(SpeedMps * TurnFactor);

	const double StepCm = FMath::Min(CurrentSpeedMps * 100.0 * StepSeconds, Distance);
	Pos += ToTarget / Distance * StepCm;

	FVector NewLocation(Pos.X, Pos.Y, Location.Z);
	FVector Ground, Normal;
	const bool bHit = TraceGround(FVector(Pos.X, Pos.Y, Location.Z + ScenarioGroundProbeUpCm), Ground, Normal);
	if (bHit)
		NewLocation.Z = Ground.Z + GroundClearanceCm;

	Owner->SetActorLocationAndRotation(NewLocation, MakeBodyRotation(TravelYawDeg, Normal, bHit),
		/*bSweep=*/false, /*OutSweepHitResult=*/nullptr, ETeleportType::None);
}

bool UScenarioEntityComponent::AddWaypointWorld(const FVector& WorldLocation)
{
	double Lat, Lon, Alt;
	if (!URealscapeGeoLibrary::WorldToGeo(this, WorldLocation, Lat, Lon, Alt))
		return false;

	FScenarioGeoPoint Point;
	Point.Lat = Lat;
	Point.Lon = Lon;
	Route.Add(Point);

	// extending a finished route resumes driving toward the new point
	if (bRouteComplete)
	{
		bRouteComplete = false;
		TargetIndex = Route.Num() - 1;
	}
	return true;
}

void UScenarioEntityComponent::ClearRoute()
{
	Route.Reset();
	TargetIndex = 0;
	bRouteComplete = false;
	CurrentSpeedMps = 0.f;
}

bool UScenarioEntityComponent::GetWaypointWorld(int32 Index, FVector& OutWorldLocation) const
{
	if (!Route.IsValidIndex(Index))
		return false;

	const AGeoreferenceActor* Geo = URealscapeGeoLibrary::GetGeoreference(this);
	if (!Geo)
		return false;

	OutWorldLocation = Geo->GeoToWorld(Route[Index].Lat, Route[Index].Lon, Geo->OriginAlt);

	FVector Ground, Normal;
	if (TraceGround(FVector(OutWorldLocation.X, OutWorldLocation.Y, ScenarioWaypointProbeZ), Ground, Normal))
		OutWorldLocation.Z = Ground.Z;
	return true;
}

void UScenarioEntityComponent::ResetEntity()
{
	if (AActor* Owner = GetOwner())
		Owner->SetActorTransform(InitialTransform, /*bSweep=*/false, /*OutSweepHitResult=*/nullptr, ETeleportType::TeleportPhysics);

	TravelYawDeg = InitialTravelYawDeg;
	TargetIndex = 0;
	bRouteComplete = false;
	CurrentSpeedMps = 0.f;
	LastSimTime = 0.0;
}

FString UScenarioEntityComponent::GetResolvedEntityId() const
{
	if (!EntityId.IsEmpty())
		return EntityId;
	return GetOwner() ? GetOwner()->GetName() : FString(TEXT("Entity"));
}

FScenarioEntityState UScenarioEntityComponent::GetEntityState() const
{
	FScenarioEntityState State;
	State.EntityId = GetResolvedEntityId();
	State.EntityType = EntityType;
	State.SimTime = LastSimTime;
	State.SpeedMps = CurrentSpeedMps;
	State.WaypointIndex = TargetIndex;
	State.WaypointCount = Route.Num();
	State.bRouteComplete = bRouteComplete;

	// UE yaw 0 = +X = east; compass heading is clockwise from north
	State.HeadingDeg = static_cast<float>(FRotator::ClampAxis(90.0 + TravelYawDeg));

	if (const AActor* Owner = GetOwner())
		State.bGeoValid = URealscapeGeoLibrary::WorldToGeo(this, Owner->GetActorLocation(), State.Lat, State.Lon, State.Alt);

	return State;
}

bool UScenarioEntityComponent::GetStartPose(double& OutLat, double& OutLon, double& OutAlt, float& OutHeadingDeg) const
{
	OutHeadingDeg = static_cast<float>(FRotator::ClampAxis(90.0 + InitialTravelYawDeg));
	return URealscapeGeoLibrary::WorldToGeo(this, InitialTransform.GetLocation(), OutLat, OutLon, OutAlt);
}

bool UScenarioEntityComponent::SetStartPose(double Lat, double Lon, float HeadingDeg)
{
	const AGeoreferenceActor* Geo = URealscapeGeoLibrary::GetGeoreference(this);
	if (!Geo || !GetOwner())
		return false;

	FVector Location = Geo->GeoToWorld(Lat, Lon, Geo->OriginAlt);
	FVector Ground, Normal;
	const bool bHit = TraceGround(FVector(Location.X, Location.Y, ScenarioWaypointProbeZ), Ground, Normal);
	Location.Z = bHit ? Ground.Z + GroundClearanceCm : InitialTransform.GetLocation().Z;

	// compass heading (clockwise from north) -> UE yaw (0 = +X = east)
	InitialTravelYawDeg = FRotator::NormalizeAxis(static_cast<double>(HeadingDeg) - 90.0);
	InitialTransform.SetLocation(Location);
	InitialTransform.SetRotation(MakeBodyRotation(InitialTravelYawDeg, Normal, bHit));

	ResetEntity();
	return true;
}
