#include "ScenarioMobility.h"

#include "AI/NavigationModifier.h"
#include "AI/Navigation/NavigationRelevantData.h"
#include "AI/NavigationSystemBase.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Dom/JsonObject.h"
#include "Engine/StaticMesh.h"
#include "EngineUtils.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "NavMesh/RecastNavMesh.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "StaticMeshResources.h"

#if WITH_EDITOR
#include "MeshDescription.h"
#include "StaticMeshAttributes.h"
#endif

DEFINE_LOG_CATEGORY_STATIC(LogScenarioMobility, Log, All);

// ---------------------------------------------------------------------------
// Nav area

UScenarioNavArea_Road::UScenarioNavArea_Road()
{
	DefaultCost = 1.f;
	DrawColor = FColor(255, 170, 40);
}

// ---------------------------------------------------------------------------
// Profiles (Config/SimSpark/Mobility.json)

namespace
{
	TMap<FString, FScenarioMobilityProfile> GProfiles;
	TArray<FString> GProfileOrder;
	TMap<FString, FString> GTypeDefaults;
	FScenarioRoadMarkingSettings GRoad;
	bool GLoaded = false;

	FScenarioMobilityProfile BuiltInRoad()
	{
		FScenarioMobilityProfile P;
		P.Name = TEXT("road");
		P.Label = TEXT("Road vehicle");
		P.Agent = FName(TEXT("Vehicle"));
		P.StepCm = 35.f;
		P.SlopeDeg = 30.f;
		P.Cost.Add(TEXT("road"), 1.f);
		P.Cost.Add(TEXT("terrain"), 8.f);
		return P;
	}

	void StringArray(const TSharedPtr<FJsonObject>& Obj, const TCHAR* Field, TArray<FString>& Out)
	{
		const TArray<TSharedPtr<FJsonValue>>* Values = nullptr;
		if (Obj.IsValid() && Obj->TryGetArrayField(Field, Values))
		{
			Out.Reset();
			for (const TSharedPtr<FJsonValue>& V : *Values)
				if (V.IsValid() && V->Type == EJson::String)
					Out.Add(V->AsString());
		}
	}

	/** A key of FJsonObject::Values as FString (the key type is a shared string in UE 5.8, FString before). */
	template <typename KeyType>
	FString JsonKey(const KeyType& Key)
	{
		return FString(*Key);
	}

	void EnsureLoaded()
	{
		if (!GLoaded)
			UScenarioMobility::Reload();
	}
}

FString UScenarioMobility::ConfigFile()
{
	return FPaths::Combine(FPaths::ProjectConfigDir(), TEXT("SimSpark"), TEXT("Mobility.json"));
}

void UScenarioMobility::Reload()
{
	GLoaded = true;
	GProfiles.Reset();
	GProfileOrder.Reset();
	GTypeDefaults.Reset();
	GRoad = FScenarioRoadMarkingSettings();

	FString Text;
	TSharedPtr<FJsonObject> Root;
	if (!FFileHelper::LoadFileToString(Text, *ConfigFile()) || !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Root) || !Root.IsValid())
	{
		UE_LOG(LogScenarioMobility, Warning, TEXT("cannot read %s - using the built-in road profile only"), *ConfigFile());
		GProfiles.Add(TEXT("road"), BuiltInRoad());
		GProfileOrder.Add(TEXT("road"));
		return;
	}

	const TSharedPtr<FJsonObject>* Profiles = nullptr;
	if (Root->TryGetObjectField(TEXT("profiles"), Profiles))
	{
		for (const auto& Pair : (*Profiles)->Values)
		{
			const FString Key = JsonKey(Pair.Key);
			const TSharedPtr<FJsonObject> O = Pair.Value.IsValid() ? Pair.Value->AsObject() : nullptr;
			if (!O.IsValid() || Key.StartsWith(TEXT("_")))
				continue;
			FScenarioMobilityProfile P;
			P.Name = Key;
			O->TryGetStringField(TEXT("label"), P.Label);
			FString Agent;
			if (O->TryGetStringField(TEXT("agent"), Agent) && !Agent.IsEmpty())
				P.Agent = FName(*Agent);
			double Number = 0.0;
			if (O->TryGetNumberField(TEXT("stepCm"), Number))
				P.StepCm = static_cast<float>(Number);
			if (O->TryGetNumberField(TEXT("slopeDeg"), Number))
				P.SlopeDeg = static_cast<float>(Number);
			const TSharedPtr<FJsonObject>* Cost = nullptr;
			if (O->TryGetObjectField(TEXT("cost"), Cost))
				for (const auto& C : (*Cost)->Values)
					if (C.Value.IsValid() && C.Value->Type == EJson::Number)
						P.Cost.Add(JsonKey(C.Key), FMath::Max(1.f, static_cast<float>(C.Value->AsNumber())));
			StringArray(O, TEXT("blocked"), P.Blocked);
			GProfiles.Add(P.Name, P);
			GProfileOrder.Add(P.Name);
		}
	}
	if (!GProfiles.Contains(TEXT("road")))
	{
		GProfiles.Add(TEXT("road"), BuiltInRoad());
		GProfileOrder.Insert(TEXT("road"), 0);
	}

	const TSharedPtr<FJsonObject>* Types = nullptr;
	if (Root->TryGetObjectField(TEXT("typeDefaults"), Types))
		for (const auto& Pair : (*Types)->Values)
			if (Pair.Value.IsValid() && Pair.Value->Type == EJson::String && !JsonKey(Pair.Key).StartsWith(TEXT("_")))
				GTypeDefaults.Add(JsonKey(Pair.Key), Pair.Value->AsString());

	const TSharedPtr<FJsonObject>* Areas = nullptr;
	const TSharedPtr<FJsonObject>* Road = nullptr;
	if (Root->TryGetObjectField(TEXT("areas"), Areas) && (*Areas)->TryGetObjectField(TEXT("road"), Road))
	{
		StringArray(*Road, TEXT("meshPathContains"), GRoad.MeshPathContains);
		StringArray(*Road, TEXT("excludePathContains"), GRoad.ExcludePathContains);
		double Number = 0.0;
		if ((*Road)->TryGetNumberField(TEXT("maxSlopeDeg"), Number))
			GRoad.MaxSlopeDeg = static_cast<float>(Number);
		if ((*Road)->TryGetNumberField(TEXT("cellM"), Number))
			GRoad.CellM = FMath::Clamp(static_cast<float>(Number), 0.25f, 10.f);
	}
	UE_LOG(LogScenarioMobility, Log, TEXT("%d mobility profile(s) from %s"), GProfiles.Num(), *ConfigFile());
}

bool UScenarioMobility::HasProfile(const FString& ProfileName)
{
	EnsureLoaded();
	return GProfiles.Contains(ProfileName);
}

const FScenarioMobilityProfile& UScenarioMobility::Resolve(const FString& ProfileName, const FString& EntityType)
{
	EnsureLoaded();
	if (const FScenarioMobilityProfile* P = GProfiles.Find(ProfileName))
		return *P;
	const FString* ByType = GTypeDefaults.Find(EntityType);
	if (!ByType)
		ByType = GTypeDefaults.Find(TEXT("*"));
	if (ByType)
		if (const FScenarioMobilityProfile* P = GProfiles.Find(*ByType))
			return *P;
	return GProfiles.FindChecked(TEXT("road"));
}

TArray<TPair<FString, FString>> UScenarioMobility::List()
{
	EnsureLoaded();
	TArray<TPair<FString, FString>> Out;
	for (const FString& Name : GProfileOrder)
		if (const FScenarioMobilityProfile* P = GProfiles.Find(Name))
			Out.Emplace(Name, P->Label.IsEmpty() ? Name : P->Label);
	return Out;
}

FScenarioRoadMarkingSettings UScenarioMobility::RoadMarking()
{
	EnsureLoaded();
	return GRoad;
}

// ---------------------------------------------------------------------------
// Road areas

AScenarioRoadAreas::AScenarioRoadAreas()
{
	PrimaryActorTick.bCanEverTick = false;
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetCanBeDamaged(false);
}

void AScenarioRoadAreas::GetNavigationData(FNavigationRelevantData& Data) const
{
	for (const FBox& Box : RoadBoxes)
		Data.Modifiers.Add(FAreaNavModifier(Box, FTransform::Identity, UScenarioNavArea_Road::StaticClass()));
}

FBox AScenarioRoadAreas::GetNavigationBounds() const
{
	FBox Bounds(ForceInit);
	for (const FBox& Box : RoadBoxes)
		Bounds += Box;
	return Bounds;
}

void AScenarioRoadAreas::NavDataChanged()
{
	FNavigationSystem::UpdateActorData(*this);
}

void AScenarioRoadAreas::ClearAreas()
{
	Modify();
	RoadBoxes.Reset();
	LastResult = TEXT("cleared");
	NavDataChanged();
}

namespace
{
	struct FRoadCell
	{
		float MinZ = TNumericLimits<float>::Max();
		float MaxZ = TNumericLimits<float>::Lowest();
	};

	bool MatchesAny(const FString& Text, const TArray<FString>& Parts)
	{
		for (const FString& Part : Parts)
			if (!Part.IsEmpty() && Text.Contains(Part))
				return true;
		return false;
	}

	/** Local-space triangles of a static mesh (LOD 0). */
	bool MeshTriangles(UStaticMesh* Mesh, TArray<FVector>& OutCorners)
	{
		OutCorners.Reset();
#if WITH_EDITOR
		if (const FMeshDescription* Description = Mesh->GetMeshDescription(0))
		{
			FStaticMeshConstAttributes Attributes(*Description);
			const TVertexAttributesConstRef<FVector3f> Positions = Attributes.GetVertexPositions();
			for (const FTriangleID Triangle : Description->Triangles().GetElementIDs())
			{
				const TArrayView<const FVertexID> Vertices = Description->GetTriangleVertices(Triangle);
				if (Vertices.Num() != 3)
					continue;
				for (const FVertexID Vertex : Vertices)
					OutCorners.Add(FVector(Positions[Vertex]));
			}
			if (OutCorners.Num() > 0)
				return true;
		}
#endif
		const FStaticMeshRenderData* RenderData = Mesh->GetRenderData();
		if (!RenderData || RenderData->LODResources.Num() == 0)
			return false;
		const FStaticMeshLODResources& LOD = RenderData->LODResources[0];
		TArray<uint32> Indices;
		LOD.IndexBuffer.GetCopy(Indices);
		const FPositionVertexBuffer& Positions = LOD.VertexBuffers.PositionVertexBuffer;
		if (Indices.Num() < 3 || Positions.GetNumVertices() == 0)
			return false;
		for (int32 I = 0; I + 2 < Indices.Num(); I += 3)
			for (int32 K = 0; K < 3; ++K)
				OutCorners.Add(FVector(Positions.VertexPosition(Indices[I + K])));
		return true;
	}

	void RasterizeTriangle(const FVector& A, const FVector& B, const FVector& C, double Cell, double MinNormalZ, TMap<FIntPoint, FRoadCell>& Cells)
	{
		const FVector Normal = FVector::CrossProduct(B - A, C - A).GetSafeNormal();
		if (FMath::Abs(Normal.Z) < MinNormalZ)
			return; // curb, wall, side of a bridge

		auto Mark = [&Cells](const FIntPoint& Key, double Z)
		{
			FRoadCell& Entry = Cells.FindOrAdd(Key);
			Entry.MinZ = FMath::Min(Entry.MinZ, static_cast<float>(Z));
			Entry.MaxZ = FMath::Max(Entry.MaxZ, static_cast<float>(Z));
		};

		const int32 X0 = FMath::FloorToInt(FMath::Min3(A.X, B.X, C.X) / Cell);
		const int32 X1 = FMath::FloorToInt(FMath::Max3(A.X, B.X, C.X) / Cell);
		const int32 Y0 = FMath::FloorToInt(FMath::Min3(A.Y, B.Y, C.Y) / Cell);
		const int32 Y1 = FMath::FloorToInt(FMath::Max3(A.Y, B.Y, C.Y) / Cell);
		const double Den = (B.Y - C.Y) * (A.X - C.X) + (C.X - B.X) * (A.Y - C.Y);
		bool bAny = false;
		if (FMath::Abs(Den) > 1e-6 && (X1 - X0 + 1) * (Y1 - Y0 + 1) < 4000000)
		{
			for (int32 Y = Y0; Y <= Y1; ++Y)
				for (int32 X = X0; X <= X1; ++X)
				{
					const double Px = (X + 0.5) * Cell, Py = (Y + 0.5) * Cell;
					const double L1 = ((B.Y - C.Y) * (Px - C.X) + (C.X - B.X) * (Py - C.Y)) / Den;
					const double L2 = ((C.Y - A.Y) * (Px - C.X) + (A.X - C.X) * (Py - C.Y)) / Den;
					const double L3 = 1.0 - L1 - L2;
					if (L1 < -1e-4 || L2 < -1e-4 || L3 < -1e-4)
						continue;
					Mark(FIntPoint(X, Y), L1 * A.Z + L2 * B.Z + L3 * C.Z);
					bAny = true;
				}
		}
		if (!bAny) // smaller than a cell: its centre
		{
			const FVector Centre = (A + B + C) / 3.0;
			Mark(FIntPoint(FMath::FloorToInt(Centre.X / Cell), FMath::FloorToInt(Centre.Y / Cell)), Centre.Z);
		}
	}

	/** Cells -> few boxes: runs along X, then runs with the same span stacked along Y. */
	void MergeCells(const TMap<FIntPoint, FRoadCell>& Cells, double Cell, TArray<FBox>& OutBoxes)
	{
		struct FRun { int32 X0, X1; float MinZ, MaxZ; };
		TMap<int32, TArray<TPair<int32, FRoadCell>>> Rows;
		for (const auto& Pair : Cells)
			Rows.FindOrAdd(Pair.Key.Y).Emplace(Pair.Key.X, Pair.Value);
		TArray<int32> RowKeys;
		Rows.GetKeys(RowKeys);
		RowKeys.Sort();

		struct FRect { int32 X0, X1, Y0, Y1; float MinZ, MaxZ; };
		TArray<FRect> Rects;
		TMap<FIntPoint, int32> Open; // (X0, X1) -> rect still growing (ends at the previous row)
		for (const int32 Y : RowKeys)
		{
			TArray<TPair<int32, FRoadCell>>& Row = Rows[Y];
			Row.Sort([](const TPair<int32, FRoadCell>& L, const TPair<int32, FRoadCell>& R) { return L.Key < R.Key; });
			TArray<FRun> Runs;
			for (const TPair<int32, FRoadCell>& C : Row)
			{
				if (Runs.Num() && Runs.Last().X1 == C.Key - 1 && FMath::Abs(C.Value.MinZ - Runs.Last().MinZ) < 300.f)
				{
					Runs.Last().X1 = C.Key;
					Runs.Last().MinZ = FMath::Min(Runs.Last().MinZ, C.Value.MinZ);
					Runs.Last().MaxZ = FMath::Max(Runs.Last().MaxZ, C.Value.MaxZ);
				}
				else
					Runs.Add(FRun{ C.Key, C.Key, C.Value.MinZ, C.Value.MaxZ });
			}
			TMap<FIntPoint, int32> NextOpen;
			for (const FRun& Run : Runs)
			{
				const FIntPoint Key(Run.X0, Run.X1);
				int32* Index = Open.Find(Key);
				if (Index && Rects[*Index].Y1 == Y - 1 && FMath::Abs(Rects[*Index].MinZ - Run.MinZ) < 300.f)
				{
					FRect& R = Rects[*Index];
					R.Y1 = Y;
					R.MinZ = FMath::Min(R.MinZ, Run.MinZ);
					R.MaxZ = FMath::Max(R.MaxZ, Run.MaxZ);
					NextOpen.Add(Key, *Index);
				}
				else
					NextOpen.Add(Key, Rects.Add(FRect{ Run.X0, Run.X1, Y, Y, Run.MinZ, Run.MaxZ }));
			}
			Open = MoveTemp(NextOpen);
		}
		OutBoxes.Reset(Rects.Num());
		for (const FRect& R : Rects)
			OutBoxes.Add(FBox(FVector(R.X0 * Cell, R.Y0 * Cell, R.MinZ - 100.0), FVector((R.X1 + 1) * Cell, (R.Y1 + 1) * Cell, R.MaxZ + 250.0)));
	}
}

void AScenarioRoadAreas::MarkRoads()
{
	UWorld* World = GetWorld();
	if (!World)
		return;
	UScenarioMobility::Reload();
	const FScenarioRoadMarkingSettings Settings = UScenarioMobility::RoadMarking();
	const double Cell = Settings.CellM * 100.0;
	const double MinNormalZ = FMath::Cos(FMath::DegreesToRadians(Settings.MaxSlopeDeg));

	TMap<FIntPoint, FRoadCell> Cells;
	TMap<UStaticMesh*, TArray<FVector>> MeshCache;
	int32 Components = 0, Instances = 0, Triangles = 0;
	TSet<FString> MeshNames;

	for (TActorIterator<AActor> It(World); It; ++It)
	{
		if (*It == this)
			continue;
		TArray<UStaticMeshComponent*> MeshComponents;
		It->GetComponents(MeshComponents);
		for (UStaticMeshComponent* Component : MeshComponents)
		{
			UStaticMesh* Mesh = Component ? Component->GetStaticMesh() : nullptr;
			if (!Mesh)
				continue;
			const FString MeshPath = Mesh->GetPathName();
			if (!MatchesAny(MeshPath, Settings.MeshPathContains) || MatchesAny(MeshPath, Settings.ExcludePathContains))
				continue;

			TArray<FVector>* Corners = MeshCache.Find(Mesh);
			if (!Corners)
			{
				Corners = &MeshCache.Add(Mesh);
				if (!MeshTriangles(Mesh, *Corners))
					UE_LOG(LogScenarioMobility, Warning, TEXT("road mesh %s: no triangles readable"), *MeshPath);
			}
			if (Corners->Num() == 0)
				continue;
			MeshNames.Add(Mesh->GetName());

			TArray<FTransform> Transforms;
			if (const UInstancedStaticMeshComponent* Instanced = Cast<UInstancedStaticMeshComponent>(Component))
			{
				for (int32 I = 0; I < Instanced->GetInstanceCount(); ++I)
				{
					FTransform T;
					if (Instanced->GetInstanceTransform(I, T, /*bWorldSpace=*/true))
						Transforms.Add(T);
				}
			}
			else
				Transforms.Add(Component->GetComponentTransform());

			++Components;
			for (const FTransform& T : Transforms)
			{
				++Instances;
				for (int32 I = 0; I + 2 < Corners->Num(); I += 3)
				{
					RasterizeTriangle(T.TransformPosition((*Corners)[I]), T.TransformPosition((*Corners)[I + 1]), T.TransformPosition((*Corners)[I + 2]), Cell, MinNormalZ, Cells);
					++Triangles;
				}
			}
		}
	}

	Modify();
	MergeCells(Cells, Cell, RoadBoxes);
	const double AreaKm2 = Cells.Num() * Cell * Cell / 1e10;
	LastResult = FString::Printf(TEXT("%d road mesh component(s) (%d placed, %d mesh(es)), %d triangles -> %d cells of %.1f m (%.3f km2) -> %d area boxes. Now rebuild the NavMesh (Build > Build Paths)."),
		Components, Instances, MeshNames.Num(), Triangles, Cells.Num(), Cell / 100.0, AreaKm2, RoadBoxes.Num());
	UE_LOG(LogScenarioMobility, Log, TEXT("Mark roads: %s"), *LastResult);
	NavDataChanged();
}

void AScenarioRoadAreas::ApplySlopesToNavMeshes()
{
	UWorld* World = GetWorld();
	if (!World)
		return;
	UScenarioMobility::Reload();
	TMap<FName, float> SlopeByAgent;
	for (const TPair<FString, FString>& Entry : UScenarioMobility::List())
	{
		const FScenarioMobilityProfile& P = UScenarioMobility::Resolve(Entry.Key, FString());
		float& Slope = SlopeByAgent.FindOrAdd(P.Agent, 0.f);
		Slope = FMath::Max(Slope, P.SlopeDeg);
	}
	TArray<FString> Done;
	for (TActorIterator<ARecastNavMesh> It(World); It; ++It)
	{
		const FName Agent = It->GetConfig().Name;
		if (const float* Slope = SlopeByAgent.Find(Agent))
		{
			It->Modify();
			It->AgentMaxSlope = *Slope;
			Done.Add(FString::Printf(TEXT("%s %.0f deg"), *Agent.ToString(), *Slope));
		}
	}
	LastResult = Done.Num() ? TEXT("max slope set: ") + FString::Join(Done, TEXT(", ")) + TEXT(". Now rebuild the NavMesh.")
		: TEXT("no RecastNavMesh actors for the agents in Mobility.json - build paths once first (Build > Build Paths)");
	UE_LOG(LogScenarioMobility, Log, TEXT("%s"), *LastResult);
}
