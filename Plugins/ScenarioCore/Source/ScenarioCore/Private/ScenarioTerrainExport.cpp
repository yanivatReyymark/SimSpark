#include "ScenarioTerrainExport.h"

#include "Components/InstancedStaticMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Dom/JsonObject.h"
#include "Engine/StaticMesh.h"
#include "StaticMeshResources.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "HAL/PlatformTime.h"
#include "LandscapeProxy.h"
#include "Misc/DateTime.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "RealscapeGeoLibrary.h"
#include "ScenarioEntityComponent.h"
#include "ScenarioGhostActor.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "HAL/FileManager.h"

DEFINE_LOG_CATEGORY_STATIC(LogScenarioWebExport, Log, All);

namespace
{
	// local tangent plane on WGS-84 around the map origin (same formulas as the web page)
	struct FScenarioLocalFrame
	{
		double Lat0 = 0.0, Lon0 = 0.0, M = 0.0, N = 0.0, CosLat = 1.0;

		void Init(double Lat, double Lon)
		{
			constexpr double A = 6378137.0, F = 1.0 / 298.257223563, E2 = F * (2.0 - F);
			Lat0 = Lat;
			Lon0 = Lon;
			const double S = FMath::Sin(FMath::DegreesToRadians(Lat));
			const double W = 1.0 - E2 * S * S;
			M = A * (1.0 - E2) / FMath::Pow(W, 1.5);
			N = A / FMath::Sqrt(W);
			CosLat = FMath::Cos(FMath::DegreesToRadians(Lat));
		}
		void ToLatLon(double E, double Nn, double& Lat, double& Lon) const
		{
			Lat = Lat0 + FMath::RadiansToDegrees(Nn / M);
			Lon = Lon0 + FMath::RadiansToDegrees(E / (N * CosLat));
		}
		void ToEN(double Lat, double Lon, double& E, double& Nn) const
		{
			E = FMath::DegreesToRadians(Lon - Lon0) * N * CosLat;
			Nn = FMath::DegreesToRadians(Lat - Lat0) * M;
		}
	};

	TSharedPtr<FJsonObject> ScenarioWeb_ReadJson(const FString& File)
	{
		FString Text;
		if (!FFileHelper::LoadFileToString(Text, *File))
			return nullptr;
		TSharedPtr<FJsonObject> Root;
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Text);
		return FJsonSerializer::Deserialize(Reader, Root) ? Root : nullptr;
	}

	bool ScenarioWeb_Affine(const TSharedPtr<FJsonObject>& Obj, double Out[6])
	{
		const TArray<TSharedPtr<FJsonValue>>* Values = nullptr;
		if (!Obj.IsValid() || !Obj->TryGetArrayField(TEXT("affine"), Values) || Values->Num() != 6)
			return false;
		for (int32 Index = 0; Index < 6; ++Index)
			Out[Index] = (*Values)[Index]->AsNumber();
		return true;
	}

	FString ScenarioWeb_Kind(const FString& Name)
	{
		const FString L = Name.ToLower();
		if (L.Contains(TEXT("bridge"))) return TEXT("bridge");
		if (L.Contains(TEXT("road")) && !L.Contains(TEXT("road_material"))) return TEXT("road");
		if (L.Contains(TEXT("fence")) || L.Contains(TEXT("wall")) || L.Contains(TEXT("barrier"))) return TEXT("wall");
		if (L.Contains(TEXT("house")) || L.Contains(TEXT("build")) || L.Contains(TEXT("container")) || L.Contains(TEXT("shed"))) return TEXT("building");
		return TEXT("object");
	}
}

bool UScenarioTerrainExport::ExportForWeb(const UObject* WorldContextObject, float SpacingM, FString& OutMessage)
{
	UWorld* World = WorldContextObject ? WorldContextObject->GetWorld() : nullptr;
	if (!World)
	{
		OutMessage = TEXT("no world");
		return false;
	}
	const double StartTime = FPlatformTime::Seconds();
	const FString Project = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir());
	const FString MapsDir = FPaths::Combine(Project, TEXT("Gateway/public/maps"));
	const FString SavedDir = FPaths::Combine(Project, TEXT("Gateway/data/maps"));

	TArray<FString> MapIds;
	IFileManager::Get().FindFiles(MapIds, *FPaths::Combine(MapsDir, TEXT("*")), /*Files=*/false, /*Directories=*/true);
	if (MapIds.Num() == 0)
	{
		OutMessage = TEXT("no maps in Gateway/public/maps");
		return false;
	}

	// landscape collision, with 2D bounds for a quick filter
	struct FLandPart { UPrimitiveComponent* Comp; FBox2D Bounds; };
	TArray<FLandPart> Land;
	for (TActorIterator<ALandscapeProxy> It(World); It; ++It)
	{
		TInlineComponentArray<UPrimitiveComponent*> Prims(*It);
		for (UPrimitiveComponent* Prim : Prims)
		{
			if (Prim && Prim->IsCollisionEnabled())
			{
				const FBox Box = Prim->Bounds.GetBox();
				Land.Add({ Prim, FBox2D(FVector2D(Box.Min), FVector2D(Box.Max)) });
			}
		}
	}
	if (Land.Num() == 0)
	{
		OutMessage = TEXT("no Landscape with collision in this level");
		return false;
	}

	int32 Exported = 0;
	FString Summary;
	for (const FString& Id : MapIds)
	{
		const FString Dir = FPaths::Combine(MapsDir, Id);
		const TSharedPtr<FJsonObject> Map = ScenarioWeb_ReadJson(FPaths::Combine(Dir, TEXT("map.json")));
		if (!Map.IsValid())
			continue;
		double Affine[6];
		if (!ScenarioWeb_Affine(ScenarioWeb_ReadJson(FPaths::Combine(SavedDir, Id + TEXT(".json"))), Affine) && !ScenarioWeb_Affine(Map, Affine))
			continue;
		const TSharedPtr<FJsonObject>* Origin = nullptr;
		if (!Map->TryGetObjectField(TEXT("origin"), Origin))
			continue;
		FScenarioLocalFrame Frame;
		Frame.Init((*Origin)->GetNumberField(TEXT("lat")), (*Origin)->GetNumberField(TEXT("lon")));
		const double Width = Map->GetNumberField(TEXT("width"));
		const double Height = Map->GetNumberField(TEXT("height"));

		// extent of the image in E/N
		double MinE = DBL_MAX, MaxE = -DBL_MAX, MinN = DBL_MAX, MaxN = -DBL_MAX;
		for (const FVector2D Corner : { FVector2D(0, 0), FVector2D(Width, 0), FVector2D(0, Height), FVector2D(Width, Height) })
		{
			const double E = Affine[0] * Corner.X + Affine[1] * Corner.Y + Affine[2];
			const double Nn = Affine[3] * Corner.X + Affine[4] * Corner.Y + Affine[5];
			MinE = FMath::Min(MinE, E); MaxE = FMath::Max(MaxE, E);
			MinN = FMath::Min(MinN, Nn); MaxN = FMath::Max(MaxN, Nn);
		}
		double Spacing = FMath::Max(0.25, static_cast<double>(SpacingM));
		while ((MaxE - MinE) / Spacing > 2048.0 || (MaxN - MinN) / Spacing > 2048.0)
			Spacing *= 1.5;
		const int32 Cols = FMath::FloorToInt32((MaxE - MinE) / Spacing) + 1;
		const int32 Rows = FMath::FloorToInt32((MaxN - MinN) / Spacing) + 1;

		// heights: trace the landscape only, from high above
		TArray<float> Heights;
		Heights.SetNumUninitialized(Cols * Rows);
		float MinAlt = FLT_MAX, MaxAlt = -FLT_MAX;
		int32 Holes = 0;
		FCollisionQueryParams Params(SCENE_QUERY_STAT(ScenarioWebTerrain), /*bTraceComplex=*/true);
		for (int32 Row = 0; Row < Rows; ++Row)
		{
			const double Nn = MaxN - Row * Spacing;
			for (int32 Col = 0; Col < Cols; ++Col)
			{
				const double E = MinE + Col * Spacing;
				double Lat, Lon;
				Frame.ToLatLon(E, Nn, Lat, Lon);
				FVector World0;
				constexpr float NoHeight = -1.0e9f;
				float Alt = NoHeight;
				if (URealscapeGeoLibrary::GeoToWorld(World, Lat, Lon, 0.0, World0))
				{
					const FVector2D XY(World0.X, World0.Y);
					const FVector Start(World0.X, World0.Y, 1000000.0);
					const FVector End(World0.X, World0.Y, -1000000.0);
					double BestZ = -DBL_MAX;
					for (const FLandPart& Part : Land)
					{
						if (!Part.Bounds.IsInside(XY))
							continue;
						FHitResult Hit;
						if (Part.Comp->LineTraceComponent(Hit, Start, End, Params) && Hit.ImpactPoint.Z > BestZ)
							BestZ = Hit.ImpactPoint.Z;
					}
					if (BestZ > -DBL_MAX)
					{
						double HitLat, HitLon, HitAlt;
						if (URealscapeGeoLibrary::WorldToGeo(World, FVector(World0.X, World0.Y, BestZ), HitLat, HitLon, HitAlt))
							Alt = static_cast<float>(HitAlt);
					}
				}
				if (Alt == NoHeight)
					++Holes;
				else
				{
					MinAlt = FMath::Min(MinAlt, Alt);
					MaxAlt = FMath::Max(MaxAlt, Alt);
				}
				Heights[Row * Cols + Col] = Alt;
			}
		}
		if (MinAlt > MaxAlt)
		{
			Summary += FString::Printf(TEXT("%s: no terrain under the map  "), *Id);
			continue;
		}
		for (float& H : Heights)
			if (H < -1.0e8f)
				H = MinAlt; // holes: flat at the lowest point

		TArray<uint8> Bytes;
		Bytes.Append(reinterpret_cast<const uint8*>(Heights.GetData()), Heights.Num() * sizeof(float)); // little-endian on Windows/x64
		FFileHelper::SaveArrayToFile(Bytes, *FPaths::Combine(Dir, TEXT("terrain.bin")));

		// static models with collision: real triangles (lowest LOD) when the mesh data is readable,
		// else an oriented box
		TArray<TSharedPtr<FJsonValue>> Objects;
		TArray<float> GeoVerts;   // E, N, altitude per vertex
		TArray<uint32> GeoIndices;
		constexpr int32 MaxTrianglesPerMesh = 60000;
		constexpr int32 MaxTrianglesTotal = 2000000;
		for (TActorIterator<AActor> It(World); It; ++It)
		{
			AActor* Actor = *It;
			if (!Actor || Actor->IsA<ALandscapeProxy>() || Actor->IsA<AScenarioGhostActor>() || Actor->FindComponentByClass<UScenarioEntityComponent>())
				continue;
			if (const AActor* Parent = Actor->GetAttachParentActor())
				if (Parent->FindComponentByClass<UScenarioEntityComponent>())
					continue;
			TInlineComponentArray<UStaticMeshComponent*> Meshes(Actor);
			for (UStaticMeshComponent* Comp : Meshes)
			{
				if (!Comp || Comp->IsA<UInstancedStaticMeshComponent>() || !Comp->GetStaticMesh() || !Comp->IsCollisionEnabled() || !Comp->IsVisible())
					continue;
				const FBox Local = Comp->GetStaticMesh()->GetBoundingBox();
				const FTransform T = Comp->GetComponentTransform();
				FVector Corners[8];
				for (int32 C = 0; C < 8; ++C)
					Corners[C] = T.TransformPosition(FVector((C & 1) ? Local.Max.X : Local.Min.X, (C & 2) ? Local.Max.Y : Local.Min.Y, (C & 4) ? Local.Max.Z : Local.Min.Z));

				// horizontal axis: the component's X, or its Y if X points up
				FVector Axis = T.GetUnitAxis(EAxis::X);
				if (FVector2D(Axis).Size() < 0.5)
					Axis = T.GetUnitAxis(EAxis::Y);
				const FVector2D U = FVector2D(Axis).GetSafeNormal();
				const FVector2D V(-U.Y, U.X);
				double MinU = DBL_MAX, MaxU = -DBL_MAX, MinV = DBL_MAX, MaxV = -DBL_MAX, MinZ = DBL_MAX, MaxZ = -DBL_MAX;
				for (const FVector& P : Corners)
				{
					const double PU = FVector2D::DotProduct(FVector2D(P), U), PV = FVector2D::DotProduct(FVector2D(P), V);
					MinU = FMath::Min(MinU, PU); MaxU = FMath::Max(MaxU, PU);
					MinV = FMath::Min(MinV, PV); MaxV = FMath::Max(MaxV, PV);
					MinZ = FMath::Min(MinZ, P.Z); MaxZ = FMath::Max(MaxZ, P.Z);
				}
				const double L = (MaxU - MinU) / 100.0, W = (MaxV - MinV) / 100.0, H = (MaxZ - MinZ) / 100.0;
				if (FMath::Max3(L, W, H) < 0.3 || FMath::Max(L, W) > 400.0)
					continue;
				const FVector2D Center2 = U * ((MinU + MaxU) * 0.5) + V * ((MinV + MaxV) * 0.5);
				double Lat, Lon, BottomAlt;
				if (!URealscapeGeoLibrary::WorldToGeo(World, FVector(Center2.X, Center2.Y, MinZ), Lat, Lon, BottomAlt))
					continue;
				double E, Nn;
				Frame.ToEN(Lat, Lon, E, Nn);
				if (E < MinE - 20.0 || E > MaxE + 20.0 || Nn < MinN - 20.0 || Nn > MaxN + 20.0)
					continue;
				// compass heading of the length axis (world X east, Y south)
				const double Heading = FMath::Fmod(FMath::RadiansToDegrees(FMath::Atan2(U.X, -U.Y)) + 360.0, 360.0);

				TSharedPtr<FJsonObject> O = MakeShared<FJsonObject>();
				const FString Name = Actor->GetActorNameOrLabel();
				O->SetStringField(TEXT("name"), Name);
				O->SetStringField(TEXT("kind"), ScenarioWeb_Kind(Name + TEXT(" ") + Comp->GetStaticMesh()->GetName()));
				O->SetNumberField(TEXT("e"), FMath::RoundToDouble(E * 100.0) / 100.0);
				O->SetNumberField(TEXT("n"), FMath::RoundToDouble(Nn * 100.0) / 100.0);
				O->SetNumberField(TEXT("alt"), FMath::RoundToDouble(BottomAlt * 100.0) / 100.0);
				O->SetNumberField(TEXT("l"), FMath::RoundToDouble(L * 100.0) / 100.0);
				O->SetNumberField(TEXT("w"), FMath::RoundToDouble(W * 100.0) / 100.0);
				O->SetNumberField(TEXT("h"), FMath::RoundToDouble(H * 100.0) / 100.0);
				O->SetNumberField(TEXT("heading"), FMath::RoundToDouble(Heading * 10.0) / 10.0);
				// geometry
				if (GeoIndices.Num() / 3 < MaxTrianglesTotal)
				{
					const FStaticMeshRenderData* RenderData = Comp->GetStaticMesh()->GetRenderData();
					const int32 NumLods = RenderData ? RenderData->LODResources.Num() : 0;
					int32 Lod = NumLods - 1; // lowest detail first; go finer while it stays small
					while (Lod > 0 && RenderData->LODResources[Lod - 1].GetNumTriangles() <= 4000)
						--Lod;
					if (Lod >= 0)
					{
						const FStaticMeshLODResources& Res = RenderData->LODResources[Lod];
						const FPositionVertexBuffer& Positions = Res.VertexBuffers.PositionVertexBuffer;
						TArray<uint32> Indices;
						if (Res.GetNumTriangles() <= MaxTrianglesPerMesh && Positions.GetNumVertices() > 0 && const_cast<FPositionVertexBuffer&>(Positions).GetVertexData())
							Res.IndexBuffer.GetCopy(Indices);
						if (Indices.Num() >= 3)
						{
							const int32 Base = GeoVerts.Num() / 3;
							const int32 FirstIndex = GeoIndices.Num();
							const int32 NumVerts = Positions.GetNumVertices();
							bool bOk = true;
							for (int32 Vi = 0; Vi < NumVerts && bOk; ++Vi)
							{
								const FVector P = T.TransformPosition(FVector(Positions.VertexPosition(Vi)));
								double VLat, VLon, VAlt, VE, VN;
								bOk = URealscapeGeoLibrary::WorldToGeo(World, P, VLat, VLon, VAlt);
								Frame.ToEN(VLat, VLon, VE, VN);
								GeoVerts.Add(static_cast<float>(VE));
								GeoVerts.Add(static_cast<float>(VN));
								GeoVerts.Add(static_cast<float>(VAlt));
							}
							if (bOk)
							{
								for (const uint32 Index : Indices)
									GeoIndices.Add(static_cast<uint32>(Base) + Index);
								TArray<TSharedPtr<FJsonValue>> Range;
								Range.Add(MakeShared<FJsonValueNumber>(Base));
								Range.Add(MakeShared<FJsonValueNumber>(NumVerts));
								Range.Add(MakeShared<FJsonValueNumber>(FirstIndex));
								Range.Add(MakeShared<FJsonValueNumber>(Indices.Num()));
								O->SetArrayField(TEXT("geo"), Range);
							}
							else
							{
								GeoVerts.SetNum(Base * 3);
							}
						}
					}
				}
				Objects.Add(MakeShared<FJsonValueObject>(O));
			}
		}

		const FString Now = FDateTime::UtcNow().ToIso8601();
		TSharedPtr<FJsonObject> Info = MakeShared<FJsonObject>();
		Info->SetNumberField(TEXT("version"), 1);
		Info->SetNumberField(TEXT("cols"), Cols);
		Info->SetNumberField(TEXT("rows"), Rows);
		Info->SetNumberField(TEXT("spacingM"), Spacing);
		Info->SetNumberField(TEXT("west"), MinE);
		Info->SetNumberField(TEXT("north"), MaxN);
		Info->SetNumberField(TEXT("minAlt"), MinAlt);
		Info->SetNumberField(TEXT("maxAlt"), MaxAlt);
		Info->SetNumberField(TEXT("holes"), Holes);
		Info->SetNumberField(TEXT("objects"), Objects.Num());
		Info->SetStringField(TEXT("format"), TEXT("terrain.bin: float32 LE altitude (m), rows north->south, cols west->east"));
		Info->SetStringField(TEXT("generatedAt"), Now);
		Info->SetStringField(TEXT("level"), World->GetMapName());
		FString InfoText;
		FJsonSerializer::Serialize(Info.ToSharedRef(), TJsonWriterFactory<>::Create(&InfoText));
		FFileHelper::SaveStringToFile(InfoText, *FPaths::Combine(Dir, TEXT("terrain.json")), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);

		// models.bin: float32 E,N,alt per vertex, then uint32 indices
		{
			TArray<uint8> ModelBytes;
			ModelBytes.Append(reinterpret_cast<const uint8*>(GeoVerts.GetData()), GeoVerts.Num() * sizeof(float));
			ModelBytes.Append(reinterpret_cast<const uint8*>(GeoIndices.GetData()), GeoIndices.Num() * sizeof(uint32));
			FFileHelper::SaveArrayToFile(ModelBytes, *FPaths::Combine(Dir, TEXT("models.bin")));
		}

		TSharedPtr<FJsonObject> ObjRoot = MakeShared<FJsonObject>();
		ObjRoot->SetStringField(TEXT("generatedAt"), Now);
		ObjRoot->SetNumberField(TEXT("vertexCount"), GeoVerts.Num() / 3);
		ObjRoot->SetNumberField(TEXT("indexCount"), GeoIndices.Num());
		ObjRoot->SetStringField(TEXT("models"), TEXT("models.bin: float32 E,N,alt x vertexCount, then uint32 indices x indexCount; objects[].geo = [firstVertex, vertexCount, firstIndex, indexCount]"));
		ObjRoot->SetArrayField(TEXT("objects"), Objects);
		FString ObjText;
		FJsonSerializer::Serialize(ObjRoot.ToSharedRef(), TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&ObjText));
		FFileHelper::SaveStringToFile(ObjText, *FPaths::Combine(Dir, TEXT("objects.json")), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);

		++Exported;
		Summary += FString::Printf(TEXT("%s: %dx%d @ %.2f m, alt %.0f-%.0f, %d objects, %dk triangles  "), *Id, Cols, Rows, Spacing, MinAlt, MaxAlt, Objects.Num(), GeoIndices.Num() / 3000);
		UE_LOG(LogScenarioWebExport, Log, TEXT("Web 3D export %s: %d x %d at %.2f m, E %.0f..%.0f N %.0f..%.0f, alt %.1f..%.1f, %d holes, %d objects"),
			*Id, Cols, Rows, Spacing, MinE, MaxE, MinN, MaxN, MinAlt, MaxAlt, Holes, Objects.Num());
	}

	OutMessage = Exported > 0
		? FString::Printf(TEXT("3D exported in %.1f s - %s"), FPlatformTime::Seconds() - StartTime, *Summary.TrimEnd())
		: (Summary.IsEmpty() ? TEXT("nothing exported (map.json without affine/origin?)") : Summary.TrimEnd());
	return Exported > 0;
}
