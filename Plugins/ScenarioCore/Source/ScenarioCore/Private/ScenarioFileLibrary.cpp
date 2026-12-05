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
		// what to make it from if the level does not have it (entities added during Play)
		E->SetStringField(TEXT("class"), Entity->GetOwner()->GetClass()->GetPathName());
		if (!Entity->CopiedFrom.IsEmpty())
			E->SetStringField(TEXT("copyOf"), Entity->CopiedFrom);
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
	// every entity of the scenario is listed: loading adds the missing ones and removes the others
	Root->SetStringField(TEXT("entitySet"), TEXT("complete"));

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

	UWorld* World = nullptr;
	if (UScenarioClockSubsystem* Clock = ScenarioFile_GetClock(WorldContextObject, World))
		Clock->ClearUnsavedEntityChanges();
	{
		// the saved scenario is what the next Play starts with (unless the operator turned that off)
		FString StartupName;
		bool bLoadOnPlay = true;
		if (!GetStartupScenario(StartupName, bLoadOnPlay))
			bLoadOnPlay = true;
		SetStartupScenario(FPaths::GetBaseFilename(Path), bLoadOnPlay);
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
	if (bOk)
	{
		FString StartupName;
		bool bLoadOnPlay = true;
		if (!GetStartupScenario(StartupName, bLoadOnPlay))
			bLoadOnPlay = true;
		SetStartupScenario(FPaths::GetBaseFilename(Path), bLoadOnPlay);
	}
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

	// The file lists every entity of the scenario ("entitySet": "complete"): entities it does not
	// have are removed, and entities the level does not have are added (a copy of the entity they
	// were copied from, else a new actor of their class).
	FString EntitySet;
	const bool bComplete = Root->TryGetStringField(TEXT("entitySet"), EntitySet) && EntitySet == TEXT("complete");
	int32 Added = 0, Removed = 0;
	const TArray<TSharedPtr<FJsonValue>>* AllJson = nullptr;
	if (bComplete && Root->TryGetArrayField(TEXT("entities"), AllJson))
	{
		TSet<FString> InFile;
		for (const TSharedPtr<FJsonValue>& Value : *AllJson)
		{
			FString Id;
			if (Value.IsValid() && Value->AsObject().IsValid() && Value->AsObject()->TryGetStringField(TEXT("id"), Id))
				InFile.Add(Id);
		}
		TSet<FString> InLevel;
		for (UScenarioEntityComponent* Entity : Clock->GetEntities())
			InLevel.Add(Entity->GetResolvedEntityId());

		for (const TSharedPtr<FJsonValue>& Value : *AllJson)
		{
			const TSharedPtr<FJsonObject> E = Value.IsValid() ? Value->AsObject() : nullptr;
			FString Id, CopyOf, ClassPath;
			if (!E.IsValid() || !E->TryGetStringField(TEXT("id"), Id) || InLevel.Contains(Id))
				continue;
			E->TryGetStringField(TEXT("copyOf"), CopyOf);
			E->TryGetStringField(TEXT("class"), ClassPath);
			UScenarioEntityComponent* Template = nullptr;
			for (UScenarioEntityComponent* Candidate : Clock->GetEntities())
				if (Candidate->GetResolvedEntityId() == CopyOf)
					Template = Candidate;
			FString Why;
			UScenarioEntityComponent* New = nullptr;
			if (Template)
				New = AddEntityCopy(Template, Id, 0.0, 0.0, 0.f, Why);
			else if (UClass* ActorClass = ClassPath.IsEmpty() ? nullptr : LoadClass<AActor>(nullptr, *ClassPath))
				New = AddEntityOfClass(World, ActorClass, Id, Why);
			else
				Why = TEXT("no entity to copy and no class");
			if (New)
			{
				New->CopiedFrom = CopyOf;
				InLevel.Add(Id);
				++Added;
			}
			else
				Warnings.Add(FString::Printf(TEXT("cannot add %s: %s"), *Id, *Why));
		}
		for (UScenarioEntityComponent* Entity : Clock->GetEntities())
			if (!InFile.Contains(Entity->GetResolvedEntityId()) && RemoveEntity(Entity))
				++Removed;
	}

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

	Clock->ClearUnsavedEntityChanges(); // what is running now is what the file says
	OutMessage = FString::Printf(TEXT("Loaded %s: %d entit%s"), *Label, Loaded, Loaded == 1 ? TEXT("y") : TEXT("ies"));
	if (Added || Removed)
		OutMessage += FString::Printf(TEXT(", %d added, %d removed"), Added, Removed);
	if (Warnings.Num() > 0)
		OutMessage += TEXT(" (") + FString::Join(Warnings, TEXT("; ")) + TEXT(")");

	return Missing == 0;
}

namespace
{
	FString ScenarioFile_StartupPath()
	{
		return FPaths::Combine(UScenarioFileLibrary::GetScenarioDirectory(), TEXT("_startup.json"));
	}
}

bool UScenarioFileLibrary::GetStartupScenario(FString& OutName, bool& bOutLoadOnPlay)
{
	OutName.Reset();
	bOutLoadOnPlay = false;
	FString Text;
	TSharedPtr<FJsonObject> Root;
	if (!FFileHelper::LoadFileToString(Text, *ScenarioFile_StartupPath()) || !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Root) || !Root.IsValid())
		return false;
	Root->TryGetStringField(TEXT("name"), OutName);
	Root->TryGetBoolField(TEXT("loadOnPlay"), bOutLoadOnPlay);
	return !OutName.IsEmpty();
}

void UScenarioFileLibrary::SetStartupScenario(const FString& Name, bool bLoadOnPlay)
{
	TSharedPtr<FJsonObject> Root = MakeShared<FJsonObject>();
	Root->SetStringField(TEXT("name"), Name);
	Root->SetBoolField(TEXT("loadOnPlay"), bLoadOnPlay);
	FString Text;
	const TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&Text);
	FJsonSerializer::Serialize(Root.ToSharedRef(), Writer);
	FFileHelper::SaveStringToFile(Text, *ScenarioFile_StartupPath(), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
}

FString UScenarioFileLibrary::MakeUniqueEntityId(UWorld* World, const FString& Base)
{
	UScenarioClockSubsystem* Clock = World ? World->GetSubsystem<UScenarioClockSubsystem>() : nullptr;
	TSet<FString> Taken;
	if (Clock)
		for (UScenarioEntityComponent* Entity : Clock->GetEntities())
			Taken.Add(Entity->GetResolvedEntityId());
	// "Car_01" -> "Car"
	FString Stem = Base;
	int32 Cut = Stem.Len();
	while (Cut > 0 && FChar::IsDigit(Stem[Cut - 1]))
		--Cut;
	Stem.LeftInline(Cut);
	Stem.RemoveFromEnd(TEXT("_"));
	if (Stem.IsEmpty())
		Stem = TEXT("Entity");
	for (int32 N = 1; N < 10000; ++N)
	{
		const FString Id = FString::Printf(TEXT("%s_%02d"), *Stem, N);
		if (!Taken.Contains(Id))
			return Id;
	}
	return Stem + TEXT("_") + FGuid::NewGuid().ToString().Left(6);
}

namespace
{
	/**
	 * The model of an entity is often several actors attached to its actor (body, wheels, ...): copy
	 * them too, at the same place relative to their parent, recursively.
	 */
	int32 ScenarioFile_CopyAttached(AActor* SourceParent, AActor* CopyParent)
	{
		int32 Count = 0;
		TArray<AActor*> Children;
		SourceParent->GetAttachedActors(Children, /*bResetArray=*/true, /*bRecursivelyIncludeAttachedActors=*/false);
		UWorld* World = CopyParent->GetWorld();
		for (AActor* Child : Children)
		{
			if (!Child || Child->IsPendingKillPending())
				continue;
			const FTransform Relative = Child->GetActorTransform().GetRelativeTransform(SourceParent->GetActorTransform());
			const FTransform At = Relative * CopyParent->GetActorTransform();
			FActorSpawnParameters Params;
			Params.Template = Child;
			Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			AActor* Copy = World->SpawnActor(Child->GetClass(), &At, Params);
			if (!Copy)
				continue;
			if (USceneComponent* Root = Copy->GetRootComponent())
				Root->SetMobility(EComponentMobility::Movable); // a static part cannot ride a moving parent
			Copy->AttachToActor(CopyParent, FAttachmentTransformRules::KeepWorldTransform, Child->GetAttachParentSocketName());
			Copy->SetActorTransform(At);
			++Count;
			Count += ScenarioFile_CopyAttached(Child, Copy);
		}
		return Count;
	}

	/** Destroys an actor and everything attached to it. */
	void ScenarioFile_DestroyWithAttached(AActor* Actor)
	{
		TArray<AActor*> Attached;
		Actor->GetAttachedActors(Attached, /*bResetArray=*/true, /*bRecursivelyIncludeAttachedActors=*/true);
		for (AActor* Part : Attached)
			if (Part)
				Part->Destroy();
		Actor->Destroy();
	}

	/** The entity component of a newly spawned actor; one is added (copying Template) if it has none. */
	UScenarioEntityComponent* ScenarioFile_EntityOf(AActor* Actor, const UScenarioEntityComponent* Template)
	{
		if (UScenarioEntityComponent* Existing = Actor->FindComponentByClass<UScenarioEntityComponent>())
			return Existing;
		UScenarioEntityComponent* Component = Template
			? NewObject<UScenarioEntityComponent>(Actor, Template->GetClass(), NAME_None, RF_NoFlags, const_cast<UScenarioEntityComponent*>(Template))
			: NewObject<UScenarioEntityComponent>(Actor);
		Actor->AddInstanceComponent(Component);
		Component->RegisterComponent(); // begins play: registers with the clock
		return Component;
	}
}

UScenarioEntityComponent* UScenarioFileLibrary::AddEntityCopy(UScenarioEntityComponent* Template, const FString& WantedId, double Lat, double Lon, float HeadingDeg, FString& OutMessage)
{
	AActor* TemplateActor = Template ? Template->GetOwner() : nullptr;
	UWorld* World = TemplateActor ? TemplateActor->GetWorld() : nullptr;
	UScenarioClockSubsystem* Clock = World ? World->GetSubsystem<UScenarioClockSubsystem>() : nullptr;
	if (!Clock)
	{
		OutMessage = TEXT("no entity to copy (not in Play?)");
		return nullptr;
	}
	FString Id = WantedId.TrimStartAndEnd();
	for (UScenarioEntityComponent* Entity : Clock->GetEntities())
		if (!Id.IsEmpty() && Entity->GetResolvedEntityId() == Id)
			Id.Reset(); // taken
	if (Id.IsEmpty())
		Id = MakeUniqueEntityId(World, Template->GetResolvedEntityId());

	// next to the template first; it is moved to lat/lon right after
	FActorSpawnParameters Params;
	Params.Template = TemplateActor;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	const FTransform At(TemplateActor->GetActorRotation(), TemplateActor->GetActorLocation() + FVector(0.0, 0.0, 300.0));
	AActor* Actor = World->SpawnActor(TemplateActor->GetClass(), &At, Params);
	if (!Actor)
	{
		OutMessage = TEXT("spawn failed");
		return nullptr;
	}
	if (USceneComponent* Root = Actor->GetRootComponent())
		Root->SetMobility(EComponentMobility::Movable);
	const int32 Parts = ScenarioFile_CopyAttached(TemplateActor, Actor);
	UScenarioEntityComponent* Entity = ScenarioFile_EntityOf(Actor, Template);
	Entity->RefreshModel(); // it began play before its parts were attached
	Entity->CopyTravelFrameFrom(Template); // and faced the way the template's model faces
	Entity->EntityId = Id;
	Entity->CopiedFrom = Template->CopiedFrom.IsEmpty() ? Template->GetResolvedEntityId() : Template->CopiedFrom;
	Entity->ClearRoute();
	// it began play 3 m above the template and measured that as its height above the ground
	Entity->SetGroundClearanceCm(Template->GetGroundClearanceCm());
#if WITH_EDITOR
	Actor->SetActorLabel(Id);
#endif
	if (Lat != 0.0 || Lon != 0.0)
		Entity->SetStartPose(Lat, Lon, HeadingDeg < 0.f ? static_cast<float>(Template->GetHeadingDeg()) : HeadingDeg);
	else
		Entity->ResetEntity();
	Clock->NoteEntityAdded(Id);
	OutMessage = FString::Printf(TEXT("added %s (copy of %s, %d model part(s))"), *Id, *Entity->CopiedFrom, Parts);
	UE_LOG(LogTemp, Log, TEXT("Scenario: %s"), *OutMessage);
	return Entity;
}

UScenarioEntityComponent* UScenarioFileLibrary::AddEntityOfClass(UWorld* World, UClass* ActorClass, const FString& Id, FString& OutMessage)
{
	UScenarioClockSubsystem* Clock = World ? World->GetSubsystem<UScenarioClockSubsystem>() : nullptr;
	if (!Clock || !ActorClass)
	{
		OutMessage = TEXT("no class");
		return nullptr;
	}
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AActor* Actor = World->SpawnActor(ActorClass, nullptr, Params);
	if (!Actor)
	{
		OutMessage = TEXT("spawn failed");
		return nullptr;
	}
	UScenarioEntityComponent* Entity = ScenarioFile_EntityOf(Actor, nullptr);
	Entity->EntityId = Id;
#if WITH_EDITOR
	Actor->SetActorLabel(Id);
#endif
	Clock->NoteEntityAdded(Id);
	OutMessage = FString::Printf(TEXT("added %s (%s)"), *Id, *ActorClass->GetName());
	return Entity;
}

bool UScenarioFileLibrary::RemoveEntity(UScenarioEntityComponent* Entity)
{
	AActor* Actor = Entity ? Entity->GetOwner() : nullptr;
	UWorld* World = Actor ? Actor->GetWorld() : nullptr;
	if (!Actor || !World)
		return false;
	const FString Id = Entity->GetResolvedEntityId();
	if (UScenarioClockSubsystem* Clock = World->GetSubsystem<UScenarioClockSubsystem>())
	{
		Clock->UnregisterEntity(Entity);
		Clock->NoteEntityRemoved(Id);
	}
	ScenarioFile_DestroyWithAttached(Actor); // its model parts too
	UE_LOG(LogTemp, Log, TEXT("Scenario: removed %s"), *Id);
	return true;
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
