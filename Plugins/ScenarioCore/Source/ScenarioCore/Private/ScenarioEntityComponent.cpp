#include "ScenarioEntityComponent.h"

#include "CollisionQueryParams.h"
#include "CollisionShape.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "NavigationPath.h"
#include "NavigationSystem.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Math/RotationMatrix.h"
#include "GeoreferenceActor.h"
#include "RealscapeGeoLibrary.h"
#include "ScenarioClockSubsystem.h"
#include "ScenarioMobility.h"
#include "NavMesh/RecastNavMesh.h"
#include "NavAreas/NavArea_Default.h"
#include "NavigationData.h"
#include "AI/Navigation/NavQueryFilter.h"
#include "ScenarioGhostActor.h"
#include "ScenarioSyncSubsystem.h"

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
	MeasureBodyExtents();
	ApplyMobilityLimits();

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

void UScenarioEntityComponent::RefreshModel()
{
	CollectHierarchy();
	EnsureMovable();
	// the travel direction comes from the shape of the whole model, which it did not have before
	if (AActor* Owner = GetOwner())
	{
		InitialTransform = Owner->GetActorTransform();
		InitialTravelYawDeg = DetectInitialTravelYaw();
		TravelYawDeg = InitialTravelYawDeg;
		ModelOffset = FRotator(0.0, InitialTravelYawDeg, 0.0).Quaternion().Inverse() * InitialTransform.GetRotation();
	}
	MeasureBodyExtents();
}

void UScenarioEntityComponent::CopyTravelFrameFrom(const UScenarioEntityComponent* Template)
{
	if (!Template)
		return;
	// same model, spawned with the template's rotation: its calibration and direction apply as they are
	ModelOffset = Template->ModelOffset;
	YawOffsetDeg = Template->YawOffsetDeg;
	InitialTravelYawDeg = Template->TravelYawDeg;
	TravelYawDeg = InitialTravelYawDeg;
	MeasureBodyExtents();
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
	// ghosts of other simulators' entities are obstacles, never ground to stand on
	if (const UScenarioSyncSubsystem* Sync = World->GetSubsystem<UScenarioSyncSubsystem>())
		Sync->IgnoreGhosts(Params);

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
	if (!Owner)
		return;

	// a behaviour (6.1) holding the entity: brake to a stop where it is
	if (BehaviorMode == EBehaviorMode::Hold)
	{
		CurrentSpeedMps = static_cast<float>(FMath::Max(0.0, CurrentSpeedMps - BrakeDecelMps2 * StepSeconds));
		if (CurrentSpeedMps > 0.f)
		{
			const FVector Ahead = FRotator(0.0, TravelYawDeg, 0.0).Vector() * CurrentSpeedMps * 100.0 * StepSeconds;
			FVector Next = Owner->GetActorLocation() + FVector(Ahead.X, Ahead.Y, 0.0), Ground;
			if (GroundUnder(Next, Ground))
				Next.Z = Ground.Z + GroundClearanceCm;
			Owner->SetActorLocation(Next, false, nullptr, ETeleportType::None);
		}
		return;
	}
	const bool bGoal = BehaviorMode == EBehaviorMode::Goal;
	if (!bGoal && (Route.Num() == 0 || bRouteComplete))
	{
		CurrentSpeedMps = 0.f;
		return;
	}

	FVector Target;
	if (bGoal)
		Target = BehaviorGoal;
	else if (!GetWaypointWorld(TargetIndex, Target))
	{
		CurrentSpeedMps = 0.f;
		return;
	}

	const FVector Location = Owner->GetActorLocation();
	FVector2D Pos(Location.X, Location.Y);
	const FVector2D ToTarget = FVector2D(Target.X, Target.Y) - Pos;
	const double Distance = ToTarget.Size();

	if (bGoal && Distance <= BehaviorArriveM * 100.0)
	{
		bBehaviorGoalReached = true;
		CurrentSpeedMps = 0.f;
		return;
	}
	if (!bGoal && Distance <= ArrivalRadiusM * 100.0)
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

	// steering point: the next point of the planned NavMesh path, or the waypoint itself
	FVector Steer = Target;
	if (bUsePathPlanning)
	{
		if (bGoal)
		{
			// a moving goal (escort): plan again when it has moved, at most twice a second
			constexpr int32 GoalKey = -2;
			const bool bMoved = FVector::Dist2D(PlannedBehaviorGoal, BehaviorGoal) > FMath::Max(500.0, 0.15 * Distance);
			if (PlannedForWaypoint != GoalKey || (bMoved && SimTimeNow >= NextBehaviorReplanTime))
			{
				PlanPathTo(Location, Target);
				PlannedForWaypoint = GoalKey;
				PlannedBehaviorGoal = BehaviorGoal;
				NextBehaviorReplanTime = SimTimeNow + 0.5;
			}
		}
		else if (PlannedForWaypoint != TargetIndex)
			PlanPathTo(Location, Target);
		if (bPathValid)
		{
			const double ReachCm = FMath::Max(ArrivalRadiusM * 100.0, 200.0);
			while (PathIndex < PathPoints.Num() - 1
				&& FVector2D::Distance(FVector2D(PathPoints[PathIndex].X, PathPoints[PathIndex].Y), Pos) <= ReachCm)
			{
				++PathIndex;
			}
			Steer = PathPoints[PathIndex];
		}
	}
	const FVector2D ToSteer = FVector2D(Steer.X, Steer.Y) - Pos;
	const double SteerDistance = FMath::Max(ToSteer.Size(), 1.0);

	// heading turns toward the steering point at a bounded rate
	const double DesiredYaw = FMath::RadiansToDegrees(FMath::Atan2(ToSteer.Y, ToSteer.X));
	const double YawError = FMath::FindDeltaAngleDegrees(TravelYawDeg, DesiredYaw);
	const double MaxTurn = TurnRateDegPerSec * StepSeconds;
	TravelYawDeg = FRotator::NormalizeAxis(TravelYawDeg + FMath::Clamp(YawError, -MaxTurn, MaxTurn));

	// slow down while the body is still far from facing the waypoint
	const double TurnFactor = FMath::Clamp(1.0 - FMath::Abs(YawError) / 120.0, 0.2, 1.0);
	double TargetSpeed = (bGoal ? BehaviorSpeedMps : SpeedMps) * TurnFactor;

	// obstacle look-ahead: brake so the body stops StopMarginM before anything ahead
	const FVector2D MoveDir2D = ToSteer / SteerDistance;
	double FreeCm = -1.0;
	bBlocked = false;
	BlockedBy.Reset();
	ObstacleDistanceM = -1.f;
	if (bAvoidObstacles)
	{
		const double Speed = CurrentSpeedMps;
		const double LookCm = (Speed * Speed / (2.0 * BrakeDecelMps2) + StopMarginM + 3.0) * 100.0;
		FString HitName;
		// The body is moved along MoveDir (the planned path), so sweep its footprint aligned with
		// that direction; using the lagging visual heading would sweep the box sideways into
		// corners the path deliberately keeps clear of.
		const double MoveYaw = FMath::RadiansToDegrees(FMath::Atan2(MoveDir2D.Y, MoveDir2D.X));
		FreeCm = SweepAhead(Location, MoveYaw, FVector(MoveDir2D.X, MoveDir2D.Y, 0.0), LookCm, HitName);
		if (FreeCm >= 0.0)
		{
			ObstacleDistanceM = static_cast<float>(FreeCm / 100.0);
			const double AvailableM = FMath::Max(0.0, FreeCm / 100.0 - StopMarginM);
			TargetSpeed = FMath::Min(TargetSpeed, FMath::Sqrt(2.0 * BrakeDecelMps2 * AvailableM));
			if (AvailableM < 0.05)
			{
				bBlocked = true;
				BlockedBy = HitName;
				TargetSpeed = 0.0;
			}
		}
	}

	// accelerate smoothly; braking follows the (already smooth) stopping profile
	if (TargetSpeed > CurrentSpeedMps)
		CurrentSpeedMps = static_cast<float>(FMath::Min(TargetSpeed, CurrentSpeedMps + AccelMps2 * StepSeconds));
	else
		CurrentSpeedMps = static_cast<float>(TargetSpeed);

	double StepCm = FMath::Min(CurrentSpeedMps * 100.0 * StepSeconds, FMath::Min(SteerDistance, Distance));
	if (FreeCm >= 0.0)
		StepCm = FMath::Min(StepCm, FMath::Max(0.0, FreeCm - StopMarginM * 100.0));
	Pos += MoveDir2D * StepCm;

	FVector NewLocation(Pos.X, Pos.Y, Location.Z);
	FVector Ground, Normal;
	const bool bHit = TraceGround(FVector(Pos.X, Pos.Y, Location.Z + ScenarioGroundProbeUpCm), Ground, Normal);

	// Only walkable ground drives height and tilt. A steep normal means the probe hit an
	// edge or a wall (e.g. the side of a curb or a pillar base with complex collision):
	// keep the previous height and attitude instead of snapping onto it.
	const double WalkableNormalZ = FMath::Cos(FMath::DegreesToRadians(static_cast<double>(MaxSlopeDeg)));
	if (bHit && Normal.Z >= WalkableNormalZ)
	{
		NewLocation.Z = Ground.Z + GroundClearanceCm;
		const double Blend = FMath::Clamp(StepSeconds * 6.0, 0.0, 1.0); // ~0.2 s settling
		SmoothedUp = FMath::Lerp(SmoothedUp, Normal, Blend).GetSafeNormal();
	}

	Owner->SetActorLocationAndRotation(NewLocation, MakeBodyRotation(TravelYawDeg, SmoothedUp, true),
		/*bSweep=*/false, /*OutSweepHitResult=*/nullptr, ETeleportType::None);
}

void UScenarioEntityComponent::SetBehaviorGoal(const FVector& WorldGoal, float GoalSpeedMps, float ArriveM)
{
	if (BehaviorMode != EBehaviorMode::Goal)
		InvalidatePath();
	if (BehaviorMode != EBehaviorMode::Goal || FVector::Dist2D(WorldGoal, BehaviorGoal) > ArriveM * 100.0)
		bBehaviorGoalReached = false;
	BehaviorMode = EBehaviorMode::Goal;
	BehaviorGoal = WorldGoal;
	BehaviorSpeedMps = FMath::Clamp(GoalSpeedMps, 0.f, 100.f);
	BehaviorArriveM = FMath::Max(0.3f, ArriveM);
}

void UScenarioEntityComponent::SetBehaviorHold()
{
	if (BehaviorMode != EBehaviorMode::Hold)
		InvalidatePath();
	BehaviorMode = EBehaviorMode::Hold;
}

void UScenarioEntityComponent::ClearBehaviorControl()
{
	if (BehaviorMode == EBehaviorMode::None)
		return;
	BehaviorMode = EBehaviorMode::None;
	bBehaviorGoalReached = false;
	InvalidatePath(); // the route's path is planned again from where the entity is now
}

bool UScenarioEntityComponent::GroundUnder(const FVector& World, FVector& OutWorld) const
{
	FVector Ground, Normal;
	if (!TraceGround(FVector(World.X, World.Y, ScenarioWaypointProbeZ), Ground, Normal))
		return false;
	OutWorld = FVector(World.X, World.Y, Ground.Z);
	return true;
}

bool UScenarioEntityComponent::GeoToGroundWorld(double Lat, double Lon, FVector& OutWorld) const
{
	const AGeoreferenceActor* Geo = URealscapeGeoLibrary::GetGeoreference(this);
	if (!Geo)
		return false;
	OutWorld = Geo->GeoToWorld(Lat, Lon, Geo->OriginAlt);
	FVector Ground;
	if (GroundUnder(OutWorld, Ground))
		OutWorld = Ground;
	return true;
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
	InvalidatePath();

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
	InvalidatePath();
	Route.Reset();
	TargetIndex = 0;
	bRouteComplete = false;
	CurrentSpeedMps = 0.f;
}

bool UScenarioEntityComponent::SetWaypointGeo(int32 Index, double Lat, double Lon, bool bReplan)
{
	if (!Route.IsValidIndex(Index) || Lat < -90.0 || Lat > 90.0 || Lon < -180.0 || Lon > 180.0)
		return false;

	Route[Index].Lat = Lat;
	Route[Index].Lon = Lon;
	if (bReplan)
		InvalidatePath();
	return true;
}

bool UScenarioEntityComponent::SetWaypointWorld(int32 Index, const FVector& WorldLocation, bool bReplan)
{
	double Lat, Lon, Alt;
	if (!Route.IsValidIndex(Index) || !URealscapeGeoLibrary::WorldToGeo(this, WorldLocation, Lat, Lon, Alt))
		return false;
	return SetWaypointGeo(Index, Lat, Lon, bReplan);
}

bool UScenarioEntityComponent::InsertWaypointGeo(int32 Index, double Lat, double Lon)
{
	if (Lat < -90.0 || Lat > 90.0 || Lon < -180.0 || Lon > 180.0)
		return false;

	FScenarioGeoPoint Point;
	Point.Lat = Lat;
	Point.Lon = Lon;
	if (Index < 0 || Index >= Route.Num())
	{
		Index = Route.Num();
		Route.Add(Point);
	}
	else
	{
		Route.Insert(Point, Index);
		if (Index <= TargetIndex && !bRouteComplete)
			++TargetIndex; // keep heading to the same point
	}

	if (bRouteComplete)
	{
		// extending a finished route resumes driving toward the new point
		bRouteComplete = false;
		TargetIndex = Index;
	}
	InvalidatePath();
	return true;
}

bool UScenarioEntityComponent::RemoveWaypoint(int32 Index)
{
	if (!Route.IsValidIndex(Index))
		return false;

	Route.RemoveAt(Index);
	if (Index < TargetIndex)
		--TargetIndex;

	if (Route.Num() == 0)
	{
		TargetIndex = 0;
		bRouteComplete = false;
		CurrentSpeedMps = 0.f;
	}
	else if (TargetIndex >= Route.Num())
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
	InvalidatePath();
	return true;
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
	bBlocked = false;
	BlockedBy.Reset();
	ObstacleDistanceM = -1.f;
	SmoothedUp = FVector::UpVector;
	BehaviorMode = EBehaviorMode::None;
	bBehaviorGoalReached = false;
	InvalidatePath();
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
	State.bBlocked = bBlocked;
	State.BlockedBy = BlockedBy;
	State.ObstacleDistanceM = ObstacleDistanceM;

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

void UScenarioEntityComponent::MeasureBodyExtents()
{
	// body box in the travel frame at the initial pose, from the static meshes' local bounds
	const FTransform TravelFrame(FRotator(0.0, InitialTravelYawDeg, 0.0), InitialTransform.GetLocation());
	FBox Box(ForceInit);

	for (const TWeakObjectPtr<AActor>& Weak : Hierarchy)
	{
		const AActor* Part = Weak.Get();
		if (!Part)
			continue;

		TInlineComponentArray<UStaticMeshComponent*> Meshes(Part);
		for (const UStaticMeshComponent* MeshComp : Meshes)
		{
			const UStaticMesh* Mesh = MeshComp ? MeshComp->GetStaticMesh() : nullptr;
			if (!Mesh)
				continue;

			const FBox Local = Mesh->GetBoundingBox();
			const FTransform& CompXf = MeshComp->GetComponentTransform();
			for (int32 Corner = 0; Corner < 8; ++Corner)
			{
				const FVector P((Corner & 1) ? Local.Max.X : Local.Min.X,
				                (Corner & 2) ? Local.Max.Y : Local.Min.Y,
				                (Corner & 4) ? Local.Max.Z : Local.Min.Z);
				Box += TravelFrame.InverseTransformPosition(CompXf.TransformPosition(P));
			}
		}
	}

	if (Box.IsValid)
		BodyBoxTravel = Box;

	UE_LOG(LogTemp, Log, TEXT("ScenarioEntity %s: body %.1f x %.1f x %.1f m (L x W x H), clearance %.2f m"),
		*GetResolvedEntityId(),
		(BodyBoxTravel.Max.X - BodyBoxTravel.Min.X) / 100.0,
		(BodyBoxTravel.Max.Y - BodyBoxTravel.Min.Y) / 100.0,
		(BodyBoxTravel.Max.Z - BodyBoxTravel.Min.Z) / 100.0,
		GroundClearanceCm / 100.0);
}

double UScenarioEntityComponent::SweepAhead(const FVector& Pivot, double BodyYaw, const FVector& MoveDir, double LookCm, FString& OutHitName) const
{
	UWorld* World = GetWorld();
	if (!World || LookCm <= 0.0)
		return -1.0;

	// vertical band: from StepHeight above the ground under the pivot to the top of the body
	const double GroundRelZ = -GroundClearanceCm;
	const double Bottom = FMath::Max(BodyBoxTravel.Min.Z, GroundRelZ + StepHeightCm);
	const double Top = FMath::Max(BodyBoxTravel.Max.Z, Bottom + 20.0);

	const FVector HalfExtent(
		FMath::Max(10.0, (BodyBoxTravel.Max.X - BodyBoxTravel.Min.X) * 0.5),
		FMath::Max(10.0, (BodyBoxTravel.Max.Y - BodyBoxTravel.Min.Y) * 0.5),
		(Top - Bottom) * 0.5);
	const FVector CenterLocal(
		(BodyBoxTravel.Max.X + BodyBoxTravel.Min.X) * 0.5,
		(BodyBoxTravel.Max.Y + BodyBoxTravel.Min.Y) * 0.5,
		(Top + Bottom) * 0.5);

	const FQuat BoxRot = FRotator(0.0, BodyYaw, 0.0).Quaternion();
	const FVector Start = Pivot + BoxRot.RotateVector(CenterLocal);
	const FVector End = Start + MoveDir.GetSafeNormal() * LookCm;

	FCollisionQueryParams Params(SCENE_QUERY_STAT(ScenarioEntitySweep), /*bTraceComplex=*/false);
	Params.bFindInitialOverlaps = false; // things already touching the body at the start do not block
	for (const TWeakObjectPtr<AActor>& Weak : Hierarchy)
	{
		if (const AActor* Part = Weak.Get())
			Params.AddIgnoredActor(Part);
	}

	const double WalkableNormalZ = FMath::Cos(FMath::DegreesToRadians(static_cast<double>(MaxSlopeDeg)));
	const FCollisionShape Shape = FCollisionShape::MakeBox(FVector3f(HalfExtent));

	// a walkable surface ahead (rising ground) is not an obstacle: skip it and look again
	for (int32 Attempt = 0; Attempt < 4; ++Attempt)
	{
		FHitResult Hit;
		if (!World->SweepSingleByChannel(Hit, Start, End, BoxRot, ECC_Visibility, Shape, Params))
			return -1.0;

		if (Hit.ImpactNormal.Z >= WalkableNormalZ && Hit.GetComponent())
		{
			Params.AddIgnoredComponent(Hit.GetComponent());
			continue;
		}

		const AActor* HitActor = Hit.GetActor();
		if (const AScenarioGhostActor* Ghost = Cast<AScenarioGhostActor>(HitActor))
		{
			OutHitName = Ghost->GetDisplayName(); // "UUT_01 @ uut-test"
			return Hit.Distance;
		}
		OutHitName = HitActor ? HitActor->GetActorNameOrLabel() : (Hit.GetComponent() ? Hit.GetComponent()->GetName() : FString(TEXT("obstacle")));
		return Hit.Distance;
	}
	return -1.0;
}

void UScenarioEntityComponent::InvalidatePath()
{
	PathPoints.Reset();
	PathIndex = 0;
	PlannedForWaypoint = INDEX_NONE;
	bPathValid = false;
	PathStatus = bUsePathPlanning ? TEXT("planning...") : TEXT("direct");
}

FString UScenarioEntityComponent::GetResolvedMobility() const
{
	return UScenarioMobility::Resolve(Mobility, EntityType).Name;
}

void UScenarioEntityComponent::ApplyMobilityLimits()
{
	const FScenarioMobilityProfile& Profile = UScenarioMobility::Resolve(Mobility, EntityType);
	StepHeightCm = Profile.StepCm;
	MaxSlopeDeg = FMath::Clamp(Profile.SlopeDeg, 5.f, 89.f);
}

void UScenarioEntityComponent::SetMobility(const FString& Profile)
{
	Mobility = Profile;
	ApplyMobilityLimits();
	InvalidatePath();
}

void UScenarioEntityComponent::SetUsePathPlanning(bool bEnable)
{
	bUsePathPlanning = bEnable;
	InvalidatePath();
}

void UScenarioEntityComponent::PlanPathTo(const FVector& From, const FVector& To)
{
	PathPoints.Reset();
	PathIndex = 0;
	bPathValid = false;
	PlannedForWaypoint = TargetIndex;

	UWorld* World = GetWorld();
	UNavigationSystemV1* Nav = World ? FNavigationSystem::GetCurrent<UNavigationSystemV1>(World) : nullptr;
	if (!Nav)
	{
		PathStatus = TEXT("no NavMesh - driving direct");
		return;
	}

	// the NavMesh of this kind of entity (its agent), else the default one
	const FScenarioMobilityProfile& Profile = UScenarioMobility::Resolve(Mobility, EntityType);
	ANavigationData* NavData = Profile.Agent.IsNone() ? nullptr : Nav->GetNavDataForAgentName(Profile.Agent);
	FString NavNote;
	if (!NavData)
	{
		NavData = Nav->GetDefaultNavDataInstance(FNavigationSystem::DontCreate);
		if (!Profile.Agent.IsNone())
			NavNote = FString::Printf(TEXT(" (no %s NavMesh, default used)"), *Profile.Agent.ToString());
	}
	if (!NavData)
	{
		PathStatus = TEXT("no NavMesh - driving direct");
		return;
	}

	// how much this kind of entity pays for each kind of ground
	FSharedNavQueryFilter Filter = NavData->GetDefaultQueryFilter() ? NavData->GetDefaultQueryFilter()->GetCopy() : nullptr;
	if (Filter.IsValid())
	{
		auto SetCost = [&](const UClass* Area, const FString& Kind)
		{
			const int32 AreaId = NavData->GetAreaID(Area);
			if (AreaId == INDEX_NONE)
				return;
			if (Profile.Blocked.Contains(Kind))
				Filter->SetExcludedArea(static_cast<uint8>(AreaId));
			else if (const float* Cost = Profile.Cost.Find(Kind))
				Filter->SetAreaCost(static_cast<uint8>(AreaId), *Cost);
		};
		SetCost(UScenarioNavArea_Road::StaticClass(), TEXT("road"));
		SetCost(UNavArea_Default::StaticClass(), TEXT("terrain"));
	}

	// Start and goal on the NavMesh at the height of the ground actually under them, not the nearest
	// NavMesh in a tall box: on a bridge that was the road under it (the path went through the rail).
	auto OnNav = [&](const FVector& Ground, FVector& Out) -> bool
	{
		FNavLocation Loc;
		if (Nav->ProjectPointToNavigation(Ground, Loc, FVector(200.0, 200.0, 120.0), NavData, Filter)
			|| Nav->ProjectPointToNavigation(Ground, Loc, FVector(500.0, 500.0, 300.0), NavData, Filter))
		{
			Out = Loc.Location;
			return true;
		}
		return false;
	};
	FVector StartGround = From - FVector(0.0, 0.0, GroundClearanceCm), Normal;
	TraceGround(From + FVector(0.0, 0.0, 50.0), StartGround, Normal);
	FVector Start, Goal;
	if (!OnNav(StartGround, Start) || !OnNav(To, Goal))
	{
		PathStatus = TEXT("off the NavMesh - driving direct") + NavNote;
		UE_LOG(LogTemp, Warning, TEXT("ScenarioEntity %s: start or waypoint %d is off the %s NavMesh"), *GetResolvedEntityId(), TargetIndex + 1, *Profile.Agent.ToString());
		return;
	}

	FPathFindingQuery Query(GetOwner(), *NavData, Start, Goal, Filter);
	const FPathFindingResult Result = Nav->FindPathSync(Query);
	if (!Result.IsSuccessful() || !Result.Path.IsValid() || Result.Path->GetPathPoints().Num() < 2)
	{
		PathStatus = TEXT("no path - driving direct") + NavNote;
		UE_LOG(LogTemp, Warning, TEXT("ScenarioEntity %s: no NavMesh path to waypoint %d"), *GetResolvedEntityId(), TargetIndex + 1);
		return;
	}

	for (const FNavPathPoint& Point : Result.Path->GetPathPoints())
		PathPoints.Add(Point.Location);
	PathIndex = 1; // point 0 is the start
	bPathValid = true;

	double LengthCm = 0.0;
	for (int32 Index = 1; Index < PathPoints.Num(); ++Index)
		LengthCm += FVector::Dist2D(PathPoints[Index - 1], PathPoints[Index]);

	PathStatus = FString::Printf(TEXT("%s %s: %d pts, %.0f m%s"), *Profile.Name,
		Result.IsPartial() ? TEXT("partial") : TEXT("path"), PathPoints.Num(), LengthCm / 100.0, *NavNote);
}

void UScenarioEntityComponent::GetPathAhead(TArray<FVector>& OutPoints) const
{
	OutPoints.Reset();
	const AActor* EntityOwner = GetOwner();
	if (!EntityOwner)
		return;
	OutPoints.Add(EntityOwner->GetActorLocation());
	if (bRouteComplete || !Route.IsValidIndex(TargetIndex))
		return;

	if (bPathValid && PlannedForWaypoint == TargetIndex)
	{
		for (int32 Index = FMath::Max(PathIndex, 0); Index < PathPoints.Num(); ++Index)
			OutPoints.Add(PathPoints[Index]);
	}
	for (int32 Index = TargetIndex; Index < Route.Num(); ++Index)
	{
		FVector Point;
		if (GetWaypointWorld(Index, Point))
			OutPoints.Add(Point);
	}
}
