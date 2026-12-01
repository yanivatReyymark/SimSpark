#include "ScenarioFileLibrary.h"
#include "ScenarioMobility.h"

#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "GeoreferenceActor.h"
#include "HAL/FileManager.h"
#include "Misc/DateTime.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "RealscapeGeoLibrary.h"
#include "ScenarioClockSubsystem.h"
#include "ScenarioEntityComponent.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"

namespace
{
	const TCHAR* ScenarioFile_Format = TEXT("ScenarioForge/1");

	UScenarioClockSubsystem* ScenarioFile_GetClock(const UObject* WorldContextObject, UWorld*& OutWorld)
	{
		OutWorld = GEngine ? GEngine->GetWorldFromContextObject(WorldContextObject, EGetWorldErrorMode::LogAndReturnNull) : nullptr;
		return OutWorld ? OutWorld->GetSubsystem<UScenarioClockSubsystem>() : nullptr;
	}

	TSharedRef<FJsonObject> ScenarioFile_GeoPoint(double Lat, double Lon)
	{
		TSharedRef<FJsonObject> Point = MakeShared<FJsonObject>();
		Point->SetNumberField(TEXT("lat"), Lat);
		Point->SetNumberField(TEXT("lon"), Lon);
		return Point;
	}
}

FString UScenarioFileLibrary::GetScenarioDirectory()
{
	return FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("Scenarios"));
}

FString UScenarioFileLibrary::ResolveScenarioPath(const FString& ScenarioName)
{
	FString Name = ScenarioName.TrimStartAndEnd();
	if (Name.IsEmpty())
		Name = TEXT("scenario");
	if (!Name.EndsWith(TEXT(".json"), ESearchCase::IgnoreCase))
		Name += TEXT(".json");

	FString Path = FPaths::IsRelative(Name) ? FPaths::Combine(GetScenarioDirectory(), Name) : Name;
	FPaths::NormalizeFilename(Path);
	return FPaths::ConvertRelativePathToFull(Path);
}

TSharedPtr<FJsonObject> UScenarioFileLibrary::BuildScenarioJson(const UObject* WorldContextObject, const FString& ScenarioName, FString& OutMessage)
{
	UWorld* World = nullptr;
	UScenarioClockSubsystem* Clock = ScenarioFile_GetClock(WorldContextObject, World);
	if (!Clock)
	{
		OutMessage = TEXT("no scenario clock (not in Play?)");
		return nullptr;
	}

	TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
	Root->SetStringField(TEXT("format"), ScenarioFile_Format);
	Root->SetStringField(TEXT("name"), ScenarioName);
	Root->SetStringField(TEXT("map"), UWorld::RemovePIEPrefix(World->GetOutermost()->GetName()));
	Root->SetStringField(TEXT("savedUtc"), FDateTime::UtcNow().ToIso8601());

	if (const AGeoreferenceActor* Geo = URealscapeGeoLibrary::GetGeoreference(WorldContextObject))
	{
		TSharedRef<FJsonObject> GeoJson = MakeShared<FJsonObject>();
		GeoJson->SetNumberField(TEXT("lat"), Geo->OriginLat);
		GeoJson->SetNumberField(TEXT("lon"), Geo->OriginLon);
		GeoJson->SetNumberField(TEXT("alt"), Geo->OriginAlt);
		Root->SetObjectField(TEXT("georeference"), GeoJson);
	}

	TSharedRef<FJsonObject> ClockJson = MakeShared<FJsonObject>();
	ClockJson->SetNumberField(TEXT("fixedStepHz"), 1.0 / Clock->GetFixedStep());
	ClockJson->SetNumberField(TEXT("timeScale"), Clock->GetTimeScale());
	Root->SetObjectField(TEXT("clock"), ClockJson);

	TArray<TSharedPtr<FJsonValue>> EntitiesJson;
	for (const UScenarioEntityComponent* Entity : Clock->GetEntities())
	{
		TSharedRef<FJsonObject> E = MakeShared<FJsonObject>();
		E->SetStringField(TEXT("id"), Entity->GetResolvedEntityId());
		E->SetStringField(TEXT("type"), Entity->EntityType);
		E->SetStringField(TEXT("actor"), Entity->GetOwner() ? Entity->GetOwner()->GetName() : FString());
		E->SetNumberField(TEXT("speedMps"), Entity->SpeedMps);
		E->SetNumberField(TEXT("turnRateDegPerSec"), Entity->TurnRateDegPerSec);
		E->SetNumberField(TEXT("arrivalRadiusM"), Entity->ArrivalRadiusM);
		E->SetNumberField(TEXT("yawOffsetDeg"), Entity->YawOffsetDeg);
		E->SetBoolField(TEXT("alignToTerrain"), Entity->bAlignToTerrain);
		E->SetBoolField(TEXT("loopRoute"), Entity->bLoopRoute);
		E->SetBoolField(TEXT("avoidObstacles"), Entity->bAvoidObstacles);
		E->SetBoolField(TEXT("usePathPlanning"), Entity->bUsePathPlanning);
		E->SetStringField(TEXT("mobility"), Entity->GetResolvedMobility());
		E->SetNumberField(TEXT("stepHeightCm"), Entity->StepHeightCm);
		E->SetNumberField(TEXT("maxSlopeDeg"), Entity->MaxSlopeDeg);
		E->SetNumberField(TEXT("stopMarginM"), Entity->StopMarginM);
		E->SetNumberField(TEXT("brakeDecelMps2"), Entity->BrakeDecelMps2);
		E->SetNumberField(TEXT("accelMps2"), Entity->AccelMps2);

		double Lat, Lon, Alt;
		float Heading;
		if (Entity->GetStartPose(Lat, Lon, Alt, Heading))
		{
			TSharedRef<FJsonObject> Start = ScenarioFile_GeoPoint(Lat, Lon);
			Start->SetNumberField(TEXT("alt"), Alt);
			Start->SetNumberField(TEXT("headingDeg"), Heading);
			E->SetObjectField(TEXT("start"), Start);
		}

		TArray<TSharedPtr<FJsonValue>> RouteJson;
		for (const FScenarioGeoPoint& Point : Entity->Route)
			RouteJson.Add(MakeShared<FJsonValueObject>(ScenarioFile_GeoPoint(Point.Lat, Point.Lon)));
		E->SetArrayField(TEXT("route"), RouteJson);

		EntitiesJson.Add(MakeShared<FJsonValueObject>(E));
	}
	Root->SetArrayField(TEXT("entities"), EntitiesJson);

	return Root;
}

bool UScenarioFileLibrary::SaveScenario(const UObject* WorldContextObject, const FString& ScenarioName, FString& OutMessage)
{
	const TSharedPtr<FJsonObject> Root = BuildScenarioJson(WorldContextObject, FPaths::GetBaseFilename(ResolveScenarioPath(ScenarioName)), OutMessage);
	if (!Root.IsValid())
	{
		OutMessage = TEXT("Save failed: ") + OutMessage;
		return false;
	}
	const int32 EntityCount = Root->GetArrayField(TEXT("entities")).Num();

	FString Text;
	const TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&Text);
	if (!FJsonSerializer::Serialize(Root.ToSharedRef(), Writer))
	{
		OutMessage = TEXT("Save failed: JSON serialization error");
		return false;
	}

	const FString Path = ResolveScenarioPath(ScenarioName);
	IFileManager::Get().MakeDirectory(*FPaths::GetPath(Path), /*Tree=*/true);
	if (!FFileHelper::SaveStringToFile(Text, *Path, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
	{
		OutMessage = FString::Printf(TEXT("Save failed: cannot write %s"), *Path);
		return false;
	}

	OutMessage = FString::Printf(TEXT("Saved %d entit%s -> %s"), EntityCount, EntityCount == 1 ? TEXT("y") : TEXT("ies"), *FPaths::GetCleanFilename(Path));
	UE_LOG(LogTemp, Log, TEXT("Scenario saved: %s"), *Path);
	return true;
}

bool UScenarioFileLibrary::LoadScenario(const UObject* WorldContextObject, const FString& ScenarioName, FString& OutMessage)
{
	const FString Path = ResolveScenarioPath(ScenarioName);
	FString Text;
	if (!FFileHelper::LoadFileToString(Text, *Path))
	{
		OutMessage = FString::Printf(TEXT("Load failed: file not found (%s)"), *FPaths::GetCleanFilename(Path));
		return false;
	}

	TSharedPtr<FJsonObject> Root;
	const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Text);
	if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid())
	{
		OutMessage = TEXT("Load failed: invalid JSON");
		return false;
	}

	const bool bOk = ApplyScenarioJson(WorldContextObject, Root, FPaths::GetBaseFilename(Path), OutMessage);
	UE_LOG(LogTemp, Log, TEXT("Scenario loaded: %s - %s"), *Path, *OutMessage);
	return bOk;
}

bool UScenarioFileLibrary::ApplyScenarioJson(const UObject* WorldContextObject, const TSharedPtr<FJsonObject>& Root, const FString& Label, FString& OutMessage)
{
	if (!Root.IsValid())
	{
		OutMessage = TEXT("Load failed: no scenario");
		return false;
	}
	UWorld* World = nullptr;
	UScenarioClockSubsystem* Clock = ScenarioFile_GetClock(WorldContextObject, World);
	if (!Clock)
	{
		OutMessage = TEXT("Load failed: no scenario clock (not in Play?)");
		return false;
	}

	FString Format;
	if (!Root->TryGetStringField(TEXT("format"), Format) || !Format.StartsWith(TEXT("ScenarioForge/")))
	{
		OutMessage = TEXT("Load failed: not a ScenarioForge scenario file");
		return false;
	}

	TArray<FString> Warnings;
	FString Map;
	if (Root->TryGetStringField(TEXT("map"), Map) && Map != UWorld::RemovePIEPrefix(World->GetOutermost()->GetName()))
		Warnings.Add(FString::Printf(TEXT("saved on map %s"), *Map));

	const TSharedPtr<FJsonObject>* ClockJson = nullptr;
	if (Root->TryGetObjectField(TEXT("clock"), ClockJson))
	{
		double TimeScale = 1.0;
		if ((*ClockJson)->TryGetNumberField(TEXT("timeScale"), TimeScale))
			Clock->SetTimeScale(static_cast<float>(TimeScale));
	}

	// stop first so the run restarts cleanly from the loaded initial conditions
	Clock->Stop();

	const TArray<UScenarioEntityComponent*> Entities = Clock->GetEntities();
	int32 Loaded = 0;
	int32 Missing = 0;

	const TArray<TSharedPtr<FJsonValue>>* EntitiesJson = nullptr;
	if (Root->TryGetArrayField(TEXT("entities"), EntitiesJson))
	{
		for (const TSharedPtr<FJsonValue>& Value : *EntitiesJson)
		{
			const TSharedPtr<FJsonObject> E = Value.IsValid() ? Value->AsObject() : nullptr;
			if (!E.IsValid())
				continue;

			FString Id, ActorName;
			E->TryGetStringField(TEXT("id"), Id);
			E->TryGetStringField(TEXT("actor"), ActorName);

			UScenarioEntityComponent* Entity = nullptr;
			for (UScenarioEntityComponent* Candidate : Entities)
			{
				if (!Id.IsEmpty() && Candidate->GetResolvedEntityId() == Id)
				{
					Entity = Candidate;
					break;
				}
			}
			if (!Entity && !ActorName.IsEmpty())
			{
				for (UScenarioEntityComponent* Candidate : Entities)
				{
					if (Candidate->GetOwner() && Candidate->GetOwner()->GetName() == ActorName)
					{
						Entity = Candidate;
						break;
					}
				}
			}
			if (!Entity)
			{
				++Missing;
				Warnings.Add(FString::Printf(TEXT("entity %s not in level"), *Id));
				continue;
			}

			double Number = 0.0;
			bool bFlag = false;
			FString Text;
			// first: the profile sets step and slope, which the fields below may then override
			if (E->TryGetStringField(TEXT("mobility"), Text))             Entity->SetMobility(UScenarioMobility::HasProfile(Text) ? Text : FString());
			if (E->TryGetNumberField(TEXT("speedMps"), Number))          Entity->SpeedMps = static_cast<float>(Number);
			if (E->TryGetNumberField(TEXT("turnRateDegPerSec"), Number)) Entity->TurnRateDegPerSec = static_cast<float>(Number);
			if (E->TryGetNumberField(TEXT("arrivalRadiusM"), Number))    Entity->ArrivalRadiusM = static_cast<float>(Number);
			if (E->TryGetBoolField(TEXT("alignToTerrain"), bFlag))        Entity->bAlignToTerrain = bFlag;
			if (E->TryGetBoolField(TEXT("loopRoute"), bFlag))             Entity->bLoopRoute = bFlag;
			if (E->TryGetBoolField(TEXT("avoidObstacles"), bFlag))        Entity->bAvoidObstacles = bFlag;
			if (E->TryGetBoolField(TEXT("usePathPlanning"), bFlag))       Entity->SetUsePathPlanning(bFlag);
			if (E->TryGetNumberField(TEXT("stepHeightCm"), Number))       Entity->StepHeightCm = static_cast<float>(Number);
			if (E->TryGetNumberField(TEXT("maxSlopeDeg"), Number))        Entity->MaxSlopeDeg = static_cast<float>(Number);
			if (E->TryGetNumberField(TEXT("stopMarginM"), Number))        Entity->StopMarginM = static_cast<float>(Number);
			if (E->TryGetNumberField(TEXT("brakeDecelMps2"), Number))     Entity->BrakeDecelMps2 = static_cast<float>(Number);
			if (E->TryGetNumberField(TEXT("accelMps2"), Number))          Entity->AccelMps2 = static_cast<float>(Number);
			// yawOffsetDeg is model calibration set up with the actor; it is saved for reference only

			TArray<FScenarioGeoPoint> NewRoute;
			const TArray<TSharedPtr<FJsonValue>>* RouteJson = nullptr;
			if (E->TryGetArrayField(TEXT("route"), RouteJson))
			{
				for (const TSharedPtr<FJsonValue>& PointValue : *RouteJson)
				{
					const TSharedPtr<FJsonObject> P = PointValue.IsValid() ? PointValue->AsObject() : nullptr;
					FScenarioGeoPoint Point;
					if (P.IsValid() && P->TryGetNumberField(TEXT("lat"), Point.Lat) && P->TryGetNumberField(TEXT("lon"), Point.Lon))
						NewRoute.Add(Point);
				}
			}
			Entity->ClearRoute();
			Entity->Route = NewRoute;

			const TSharedPtr<FJsonObject>* Start = nullptr;
			double Lat = 0.0, Lon = 0.0, Heading = 0.0;
			if (E->TryGetObjectField(TEXT("start"), Start)
				&& (*Start)->TryGetNumberField(TEXT("lat"), Lat)
				&& (*Start)->TryGetNumberField(TEXT("lon"), Lon)
				&& (*Start)->TryGetNumberField(TEXT("headingDeg"), Heading))
			{
				Entity->SetStartPose(Lat, Lon, static_cast<float>(Heading));
			}
			else
			{
				Entity->ResetEntity();
			}
			++Loaded;
		}
	}

	OutMessage = FString::Printf(TEXT("Loaded %s: %d entit%s"), *Label, Loaded, Loaded == 1 ? TEXT("y") : TEXT("ies"));
	if (Warnings.Num() > 0)
		OutMessage += TEXT(" (") + FString::Join(Warnings, TEXT("; ")) + TEXT(")");

	return Missing == 0;
}

TArray<FString> UScenarioFileLibrary::ListScenarios()
{
	TArray<FString> Files;
	IFileManager::Get().FindFiles(Files, *FPaths::Combine(GetScenarioDirectory(), TEXT("*.json")), /*Files=*/true, /*Directories=*/false);
	for (FString& File : Files)
		File = FPaths::GetBaseFilename(File);
	Files.Sort();
	return Files;
}
