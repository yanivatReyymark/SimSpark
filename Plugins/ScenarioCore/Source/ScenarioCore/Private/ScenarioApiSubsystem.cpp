#include "ScenarioApiSubsystem.h"
#include "ScenarioMobility.h"
#include "ScenarioBehavior.h"

#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Actor.h"
#include "GeoreferenceActor.h"
#include "HAL/PlatformTime.h"
#include "Misc/CommandLine.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/DateTime.h"
#include "Misc/Parse.h"
#include "Policies/CondensedJsonPrintPolicy.h"
#include "RealscapeGeoLibrary.h"
#include "ScenarioClockSubsystem.h"
#include "ScenarioControlActor.h"
#include "ScenarioEntityComponent.h"
#include "ScenarioFileLibrary.h"
#include "ScenarioSyncSubsystem.h"
#include "ScenarioWebSocketServer.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"

#include "Framework/Application/SlateApplication.h"
#include "Engine/GameViewportClient.h"
#include "Widgets/SViewport.h"

#if WITH_EDITOR
#include "Editor.h"
#include "FileHelpers.h"
#endif

DEFINE_LOG_CATEGORY_STATIC(LogScenarioApi, Log, All);

// ---------------------------------------------------------------------------
// Routes edited during Play live in the Play copy of the level and are gone when Play stops.
// route.commit copies an entity's route into the same entity in the editor's level, and the level
// is saved as soon as Play ends (Unreal does not save levels while playing).

namespace
{
	int32 ScenarioApi_CommitGeneration = 0;

#if WITH_EDITOR
	TArray<TWeakObjectPtr<UPackage>> ScenarioApi_PackagesToSave;
	bool ScenarioApi_EndPieHooked = false;

	UScenarioEntityComponent* ScenarioApi_EditorCounterpart(const UScenarioEntityComponent* PlayEntity)
	{
		if (!GEditor || !PlayEntity || !PlayEntity->GetWorld() || !PlayEntity->GetWorld()->IsPlayInEditor())
			return nullptr;
		UWorld* EditorWorld = GEditor->GetEditorWorldContext().World();
		if (!EditorWorld)
			return nullptr;
		const FString Id = PlayEntity->GetResolvedEntityId();
		const AActor* PlayOwner = PlayEntity->GetOwner();
		for (TActorIterator<AActor> It(EditorWorld); It; ++It)
		{
			UScenarioEntityComponent* Candidate = It->FindComponentByClass<UScenarioEntityComponent>();
			if (Candidate && Candidate->GetResolvedEntityId() == Id)
				return Candidate;
		}
		// fall back to the actor of the same name (an entity whose id comes from its actor)
		if (PlayOwner)
		{
			for (TActorIterator<AActor> It(EditorWorld); It; ++It)
				if (It->GetFName() == PlayOwner->GetFName())
					return It->FindComponentByClass<UScenarioEntityComponent>();
		}
		return nullptr;
	}

	FString ScenarioApi_RouteKey(const UScenarioEntityComponent* Entity)
	{
		FString Key = Entity->bLoopRoute ? TEXT("L") : TEXT("-");
		for (const FScenarioGeoPoint& Point : Entity->Route)
			Key += FString::Printf(TEXT("|%.7f,%.7f"), Point.Lat, Point.Lon);
		return Key;
	}

	void ScenarioApi_SavePendingPackages(bool /*bIsSimulating*/)
	{
		TArray<UPackage*> Packages;
		for (const TWeakObjectPtr<UPackage>& Package : ScenarioApi_PackagesToSave)
			if (Package.IsValid())
				Packages.AddUnique(Package.Get());
		ScenarioApi_PackagesToSave.Reset();
		if (Packages.Num() == 0)
			return;
		// after the Play world is torn down
		GEditor->GetTimerManager()->SetTimerForNextTick([Packages]()
		{
			const bool bOk = UEditorLoadingAndSavingUtils::SavePackages(Packages, /*bOnlyDirty=*/false);
			UE_LOG(LogScenarioApi, Log, TEXT("saved %d level package(s) with committed routes: %s"), Packages.Num(), bOk ? TEXT("ok") : TEXT("FAILED"));
		});
	}
#endif

	/** "" when the route was written into the level; otherwise why not. */
	FString ScenarioApi_CommitRoute(UScenarioEntityComponent* PlayEntity)
	{
#if WITH_EDITOR
		UScenarioEntityComponent* EditorEntity = ScenarioApi_EditorCounterpart(PlayEntity);
		if (!EditorEntity)
			return PlayEntity->GetWorld() && PlayEntity->GetWorld()->IsPlayInEditor()
				? TEXT("this entity is not part of the level (added or loaded during Play) - save the scenario to a file instead")
				: TEXT("route.commit works while playing in the Unreal editor");
		EditorEntity->Modify();
		EditorEntity->Route = PlayEntity->Route;
		EditorEntity->bLoopRoute = PlayEntity->bLoopRoute;
		if (AActor* Owner = EditorEntity->GetOwner())
			Owner->Modify();
		ScenarioApi_PackagesToSave.AddUnique(EditorEntity->GetPackage());
		if (!ScenarioApi_EndPieHooked)
		{
			ScenarioApi_EndPieHooked = true;
			FEditorDelegates::EndPIE.AddStatic(&ScenarioApi_SavePendingPackages);
		}
		++ScenarioApi_CommitGeneration;
		return FString();
#else
		return TEXT("route.commit works only in the Unreal editor - save the scenario to a file instead");
#endif
	}

	/** true/false: the Play route differs from the level's; unset when there is no level to compare with. */
	TOptional<bool> ScenarioApi_RouteDirty(const UScenarioEntityComponent* PlayEntity, TArray<FScenarioGeoPoint>& OutLevelRoute)
	{
#if WITH_EDITOR
		if (const UScenarioEntityComponent* EditorEntity = ScenarioApi_EditorCounterpart(PlayEntity))
		{
			OutLevelRoute = EditorEntity->Route;
			return ScenarioApi_RouteKey(EditorEntity) != ScenarioApi_RouteKey(PlayEntity);
		}
#endif
		return TOptional<bool>();
	}
}

namespace
{
	const TCHAR* ScenarioApi_ParticipantId = TEXT("generator");
	const TCHAR* ScenarioApi_ConfigSection = TEXT("/Script/ScenarioCore.ScenarioApi");
	constexpr int32 ScenarioApi_Version = 1;

	FString ScenarioApi_ToString(const TSharedPtr<FJsonObject>& Object)
	{
		FString Text;
		const TSharedRef<TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>> Writer =
			TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Text);
		FJsonSerializer::Serialize(Object.ToSharedRef(), Writer);
		return Text;
	}

	double ScenarioApi_NowMs()
	{
		return (FDateTime::UtcNow() - FDateTime(1970, 1, 1)).GetTotalMilliseconds();
	}

	const TCHAR* ScenarioApi_StateName(EScenarioRunState State)
	{
		switch (State)
		{
		case EScenarioRunState::Running: return TEXT("Running");
		case EScenarioRunState::Paused:  return TEXT("Paused");
		default:                         return TEXT("Stopped");
		}
	}

	TSharedPtr<FJsonValue> ScenarioApi_Number(double Value)
	{
		return MakeShared<FJsonValueNumber>(Value);
	}

	bool ScenarioApi_GetLatLon(const TSharedPtr<FJsonObject>& Object, double& OutLat, double& OutLon)
	{
		return Object.IsValid()
			&& Object->TryGetNumberField(TEXT("lat"), OutLat)
			&& Object->TryGetNumberField(TEXT("lon"), OutLon)
			&& OutLat >= -90.0 && OutLat <= 90.0 && OutLon >= -180.0 && OutLon <= 180.0;
	}
}

// ---------------------------------------------------------------------------
// lifetime

bool UScenarioApiSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

TStatId UScenarioApiSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UScenarioApiSubsystem, STATGROUP_Tickables);
}

void UScenarioApiSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);

	if (FParse::Param(FCommandLine::Get(), TEXT("ScenarioApiOff")))
	{
		UE_LOG(LogScenarioApi, Log, TEXT("Scenario API disabled (-ScenarioApiOff)"));
		return;
	}

	if (GConfig)
	{
		GConfig->GetInt(ScenarioApi_ConfigSection, TEXT("Port"), Port, GGameIni);
		GConfig->GetString(ScenarioApi_ConfigSection, TEXT("OperatorToken"), OperatorToken, GGameIni);
	}
	FParse::Value(FCommandLine::Get(), TEXT("ScenarioApiPort="), Port);
	FParse::Value(FCommandLine::Get(), TEXT("ScenarioApiToken="), OperatorToken);

	Server = MakeShared<FScenarioWebSocketServer>();
	if (Server->Start(Port))
	{
		UE_LOG(LogScenarioApi, Log, TEXT("Scenario API listening on ws://0.0.0.0:%d (operator token %s)"),
			Port, OperatorToken.IsEmpty() ? TEXT("not required") : TEXT("required"));
	}
	else
	{
		UE_LOG(LogScenarioApi, Warning, TEXT("Scenario API: cannot open port %d (in use?)"), Port);
		Server.Reset();
	}

	LastSignature = ComputeScenarioSignature();
}

void UScenarioApiSubsystem::Deinitialize()
{
	if (Server)
	{
		Server->Stop();
		Server.Reset();
	}
	ClientInfo.Empty();
	Super::Deinitialize();
}

bool UScenarioApiSubsystem::IsServerRunning() const
{
	return Server.IsValid() && Server->IsRunning();
}

int32 UScenarioApiSubsystem::GetClientCount() const
{
	return Server.IsValid() ? Server->NumClients() : 0;
}

FString UScenarioApiSubsystem::GetStatusText() const
{
	if (!IsServerRunning())
		return TEXT("API: off");
	const int32 Count = GetClientCount();
	return FString::Printf(TEXT("API: ws port %d   %d client%s"), Port, Count, Count == 1 ? TEXT("") : TEXT("s"));
}

bool UScenarioApiSubsystem::IsGatewayConnected() const
{
	for (const TPair<int32, FClientInfo>& Pair : ClientInfo)
	{
		if (Pair.Value.bHello && Pair.Value.Name == TEXT("SimSpark gateway"))
			return true;
	}
	return false;
}

// ---------------------------------------------------------------------------
// per frame

void UScenarioApiSubsystem::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);

	// Play starts from the level as saved in Unreal; then the startup scenario (the last one saved or
	// loaded) is loaded, so entities added in a scenario come back. Half a second in: the entities
	// have begun play by then.
	if (!bStartupScenarioDone && GetWorld() && GetWorld()->HasBegunPlay())
	{
		StartupScenarioWait += DeltaTime;
		if (StartupScenarioWait >= 0.5f)
		{
			bStartupScenarioDone = true;
			FString Name;
			bool bLoadOnPlay = false;
			if (UScenarioFileLibrary::GetStartupScenario(Name, bLoadOnPlay) && bLoadOnPlay)
			{
				FString Message;
				const bool bOk = UScenarioFileLibrary::LoadScenario(GetWorld(), Name, Message);
				UE_LOG(LogScenarioApi, Log, TEXT("startup scenario %s: %s"), *Name, *Message);
				if (!bOk)
					UE_LOG(LogScenarioApi, Warning, TEXT("startup scenario %s not loaded - Play goes on with the level as it is"), *Name);
			}
		}
	}

	if (!Server.IsValid())
		return;

	TArray<FScenarioWebSocketServer::FMessage> Messages;
	TArray<int32> Opened;
	TArray<int32> Closed;
	Server->Poll(Messages, Opened, Closed);

	for (const int32 Id : Opened)
	{
		ClientInfo.Add(Id, FClientInfo());
		UE_LOG(LogScenarioApi, Log, TEXT("client %d connected from %s"), Id, *Server->GetClientAddress(Id));
	}
	for (const int32 Id : Closed)
	{
		ClientInfo.Remove(Id);
		UE_LOG(LogScenarioApi, Log, TEXT("client %d disconnected"), Id);
	}
	for (const FScenarioWebSocketServer::FMessage& Message : Messages)
		HandleMessage(Message.ClientId, Message.Text);

	DetectEvents();

	const double Now = FPlatformTime::Seconds();
	if (Now >= NextSignatureCheck)
	{
		NextSignatureCheck = Now + 0.25;
		const FString Signature = ComputeScenarioSignature();
		if (Signature != LastSignature)
		{
			LastSignature = Signature;
			BroadcastEnvelope(TEXT("scenario"), MakeScenarioJson());
		}
	}

	// the Unreal camera, its footprint and the names' screen positions, while the web shows the picture
	if (Now >= NextViewTime)
	{
		NextViewTime = Now + 0.1;
		for (TActorIterator<AScenarioControlActor> It(GetWorld()); It; ++It)
		{
			if (!It->IsStreamMode() || !HasReadyClients())
				break;
			const TSharedPtr<FJsonObject> View = It->MakeViewJson();
			if (View.IsValid())
			{
				const FString Text = ScenarioApi_ToString(View);
				if (Text != LastViewText)
				{
					const int32 OnScreen = View->HasField(TEXT("labels")) ? View->GetArrayField(TEXT("labels")).Num() : 0;
					if (LastViewText.IsEmpty() || (OnScreen > 0) != bLastViewHadNames)
						UE_LOG(LogScenarioApi, Log, TEXT("view to the web: %d of %d entity name(s) on screen, footprint %s"),
							OnScreen, View->HasField(TEXT("entities")) ? static_cast<int32>(View->GetNumberField(TEXT("entities"))) : -1, View->HasField(TEXT("footprint")) ? TEXT("yes") : TEXT("no"));
					bLastViewHadNames = OnScreen > 0;
					LastViewText = Text;
					BroadcastEnvelope(TEXT("view"), View);
				}
			}
			else if (!bLoggedNoView)
			{
				bLoggedNoView = true;
				UE_LOG(LogScenarioApi, Warning, TEXT("stream mode is on but there is no player camera / georeference to describe the view"));
			}
			break;
		}
	}

	if (Now >= NextStateTime)
	{
		const UScenarioClockSubsystem* Clock = GetClock();
		const bool bRunning = Clock && Clock->GetRunState() == EScenarioRunState::Running;
		NextStateTime = Now + (bRunning ? 0.1 : 1.0);
		if (HasReadyClients())
			BroadcastEnvelope(TEXT("state"), MakeStateBody(/*bAdvanceSeq=*/true));
	}
}

// ---------------------------------------------------------------------------
// messages

void UScenarioApiSubsystem::HandleMessage(int32 ClientId, const FString& Text)
{
	FClientInfo* Info = ClientInfo.Find(ClientId);
	if (!Info)
		return;

	TSharedPtr<FJsonObject> Message;
	const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Text);
	if (!FJsonSerializer::Deserialize(Reader, Message) || !Message.IsValid())
	{
		SendError(ClientId, FString(), TEXT("bad_json"), TEXT("message is not a JSON object"));
		return;
	}

	FString Type;
	FString ReplyId;
	Message->TryGetStringField(TEXT("type"), Type);
	Message->TryGetStringField(TEXT("id"), ReplyId);

	TSharedPtr<FJsonObject> Body = MakeShared<FJsonObject>();
	const TSharedPtr<FJsonObject>* BodyField = nullptr;
	if (Message->TryGetObjectField(TEXT("body"), BodyField) && BodyField && BodyField->IsValid())
		Body = *BodyField;

	if (Type == TEXT("hello"))
	{
		FString Role = TEXT("viewer");
		Body->TryGetStringField(TEXT("role"), Role);
		Role = Role.ToLower();
		if (RoleRank(Role) < 0)
		{
			SendError(ClientId, ReplyId, TEXT("bad_role"), FString::Printf(TEXT("unknown role '%s'"), *Role));
			return;
		}

		FString Token;
		Body->TryGetStringField(TEXT("token"), Token);
		if (!OperatorToken.IsEmpty() && RoleRank(Role) >= RoleRank(TEXT("operator")) && Token != OperatorToken)
		{
			SendError(ClientId, ReplyId, TEXT("unauthorized"), TEXT("operator token required"));
			return;
		}

		Body->TryGetStringField(TEXT("client"), Info->Name);
		Info->Role = Role;
		Info->bHello = true;
		UE_LOG(LogScenarioApi, Log, TEXT("client %d hello: %s as %s"), ClientId, *Info->Name, *Role);

		TSharedPtr<FJsonObject> Welcome = MakeStateBody(/*bAdvanceSeq=*/false);
		Welcome->SetStringField(TEXT("participantId"), ScenarioApi_ParticipantId);
		Welcome->SetStringField(TEXT("role"), Role);
		Welcome->SetNumberField(TEXT("apiVersion"), ScenarioApi_Version);
		Welcome->SetObjectField(TEXT("scenario"), MakeScenarioJson());
		TArray<TSharedPtr<FJsonValue>> Names;
		for (const FString& Name : UScenarioFileLibrary::ListScenarios())
			Names.Add(MakeShared<FJsonValueString>(Name));
		Welcome->SetArrayField(TEXT("scenarios"), Names);
		SendEnvelope(ClientId, TEXT("welcome"), Welcome, ReplyId);
		return;
	}

	if (!Info->bHello)
	{
		SendError(ClientId, ReplyId, TEXT("not_ready"), TEXT("send hello first"));
		return;
	}

	TSharedPtr<FJsonObject> Result;
	const FString Error = ExecuteCommand(Type, Body, Info->Role, Result);
	if (!Error.IsEmpty())
	{
		const bool bForbidden = Error.StartsWith(TEXT("forbidden:"));
		SendError(ClientId, ReplyId, bForbidden ? TEXT("forbidden") : TEXT("bad_request"), bForbidden ? Error.Mid(10).TrimStart() : Error);
		return;
	}

	TSharedPtr<FJsonObject> Ack = Result.IsValid() ? Result : MakeShared<FJsonObject>();
	Ack->SetStringField(TEXT("command"), Type);
	SendEnvelope(ClientId, TEXT("ack"), Ack, ReplyId);

	// show the effect without waiting for the next periodic update
	NextStateTime = 0.0;
	NextSignatureCheck = 0.0;
}

FString UScenarioApiSubsystem::ExecuteCommand(const FString& Type, const TSharedPtr<FJsonObject>& Body, const FString& Role, TSharedPtr<FJsonObject>& OutResult)
{
	const int32 Rank = RoleRank(Role);
	const auto Requires = [&Type, Rank](const TCHAR* Needed, FString& OutError)
	{
		if (Rank >= RoleRank(Needed))
			return true;
		OutError = FString::Printf(TEXT("forbidden: %s requires role %s"), *Type, Needed);
		return false;
	};

	UScenarioClockSubsystem* Clock = GetClock();
	if (!Clock)
		return TEXT("scenario is not running (not in Play)");

	FString Error;

	// ---- clock
	if (Type.StartsWith(TEXT("clock.")))
	{
		if (!Requires(TEXT("operator"), Error))
			return Error;

		if (Type == TEXT("clock.play"))
			Clock->Play();
		else if (Type == TEXT("clock.pause"))
			Clock->Pause();
		else if (Type == TEXT("clock.stop"))
			Clock->Stop();
		else if (Type == TEXT("clock.setTimeScale"))
		{
			double Scale = 1.0;
			if (!Body->TryGetNumberField(TEXT("timeScale"), Scale))
				return TEXT("timeScale missing");
			Clock->SetTimeScale(static_cast<float>(Scale));
		}
		else
			return FString::Printf(TEXT("unknown command '%s'"), *Type);
		return FString();
	}

	// ---- entity / route
	// ---- entities added / removed during Play (kept by saving the scenario)
	if (Type == TEXT("entity.add"))
	{
		if (!Requires(TEXT("operator"), Error))
			return Error;
		FString TemplateId, WantedId;
		Body->TryGetStringField(TEXT("copyOf"), TemplateId);
		Body->TryGetStringField(TEXT("id"), WantedId);
		double Lat = 0.0, Lon = 0.0, Heading = -1.0; // none: the heading of the entity copied
		if (!Body->TryGetNumberField(TEXT("lat"), Lat) || !Body->TryGetNumberField(TEXT("lon"), Lon))
			return TEXT("entity.add needs lat and lon");
		if (Body->TryGetNumberField(TEXT("headingDeg"), Heading))
			Heading = FMath::Fmod(FMath::Fmod(Heading, 360.0) + 360.0, 360.0);
		UScenarioEntityComponent* Template = TemplateId.IsEmpty() ? nullptr : FindEntity(TemplateId);
		if (!Template)
			return TemplateId.IsEmpty() ? FString(TEXT("entity.add needs copyOf (an entity to copy)")) : FString::Printf(TEXT("unknown entity '%s'"), *TemplateId);
		FString Message;
		UScenarioEntityComponent* New = UScenarioFileLibrary::AddEntityCopy(Template, WantedId, Lat, Lon, static_cast<float>(Heading), Message);
		if (!New)
			return Message;
		OutResult = MakeShared<FJsonObject>();
		OutResult->SetStringField(TEXT("entityId"), New->GetResolvedEntityId());
		OutResult->SetStringField(TEXT("message"), Message);
		return FString();
	}
	if (Type == TEXT("entity.remove"))
	{
		if (!Requires(TEXT("operator"), Error))
			return Error;
		FString Id;
		Body->TryGetStringField(TEXT("entityId"), Id);
		UScenarioEntityComponent* Entity = FindEntity(Id);
		if (!Entity)
			return FString::Printf(TEXT("unknown entity '%s'"), *Id);
		if (!UScenarioFileLibrary::RemoveEntity(Entity))
			return TEXT("cannot remove it");
		OutResult = MakeShared<FJsonObject>();
		OutResult->SetStringField(TEXT("removed"), Id);
		return FString();
	}

	if (Type.StartsWith(TEXT("entity.")) || Type.StartsWith(TEXT("route.")))
	{
		if (!Requires(TEXT("operator"), Error))
			return Error;

		FString EntityId;
		Body->TryGetStringField(TEXT("entityId"), EntityId);
		UScenarioEntityComponent* Entity = FindEntity(EntityId);
		if (!Entity)
			return FString::Printf(TEXT("unknown entityId '%s'"), *EntityId);

		double Lat = 0.0, Lon = 0.0;
		int32 Index = INDEX_NONE;

		if (Type == TEXT("entity.setMotion"))
		{
			double Number = 0.0;
			bool bFlag = false;
			if (Body->TryGetNumberField(TEXT("speedMps"), Number))
				Entity->SpeedMps = FMath::Clamp(static_cast<float>(Number), 0.f, 100.f);
			if (Body->TryGetBoolField(TEXT("usePathPlanning"), bFlag))
				Entity->SetUsePathPlanning(bFlag);
			if (Body->TryGetBoolField(TEXT("avoidObstacles"), bFlag))
				Entity->bAvoidObstacles = bFlag;
			if (Body->TryGetBoolField(TEXT("loopRoute"), bFlag))
				Entity->bLoopRoute = bFlag;
			FString Profile;
			if (Body->TryGetStringField(TEXT("mobility"), Profile))
			{
				if (!Profile.IsEmpty() && !UScenarioMobility::HasProfile(Profile))
					return FString::Printf(TEXT("unknown mobility profile '%s' (see Config/SimSpark/Mobility.json)"), *Profile);
				Entity->SetMobility(Profile);
			}
		}
		else if (Type == TEXT("entity.order"))
		{
			// behaviours (6.1): {kind, ...its parameters}
			FString Kind;
			if (!Body->TryGetStringField(TEXT("kind"), Kind) || Kind.IsEmpty())
				return TEXT("entity.order needs kind");
			UScenarioBehaviorSubsystem* Behavior = GetWorld()->GetSubsystem<UScenarioBehaviorSubsystem>();
			if (!Behavior)
				return TEXT("no behaviour subsystem");
			const FString Why = Behavior->Order(Entity, Kind, Body);
			if (!Why.IsEmpty())
				return Why;
		}
		else if (Type == TEXT("entity.cancelOrder"))
		{
			if (UScenarioBehaviorSubsystem* Behavior = GetWorld()->GetSubsystem<UScenarioBehaviorSubsystem>())
				Behavior->CancelOrder(Entity);
		}
		else if (Type == TEXT("entity.setRoutine"))
		{
			bool bOn = true;
			if (!Body->TryGetBoolField(TEXT("on"), bOn))
				return TEXT("entity.setRoutine needs on (true/false)");
			if (UScenarioBehaviorSubsystem* Behavior = GetWorld()->GetSubsystem<UScenarioBehaviorSubsystem>())
				Behavior->SetRoutineEnabled(Entity, bOn);
		}
		else if (Type == TEXT("entity.setStartPose"))
		{
			double Heading = 0.0;
			if (!ScenarioApi_GetLatLon(Body, Lat, Lon))
				return TEXT("lat / lon missing or out of range");
			Body->TryGetNumberField(TEXT("headingDeg"), Heading);
			if (!Entity->SetStartPose(Lat, Lon, static_cast<float>(Heading)))
				return TEXT("cannot place the entity there");
		}
		else if (Type == TEXT("route.commit"))
		{
			const FString Why = ScenarioApi_CommitRoute(Entity);
			if (!Why.IsEmpty())
				return Why;
			OutResult = MakeShared<FJsonObject>();
			OutResult->SetStringField(TEXT("message"), FString::Printf(TEXT("route of %s kept in the level (saved when Play stops)"), *EntityId));
		}
		else if (Type == TEXT("route.set"))
		{
			const TArray<TSharedPtr<FJsonValue>>* Points = nullptr;
			if (!Body->TryGetArrayField(TEXT("route"), Points))
				return TEXT("route missing");

			TArray<FScenarioGeoPoint> NewRoute;
			for (const TSharedPtr<FJsonValue>& Value : *Points)
			{
				FScenarioGeoPoint Point;
				if (!Value.IsValid() || !ScenarioApi_GetLatLon(Value->AsObject(), Point.Lat, Point.Lon))
					return FString::Printf(TEXT("route point %d: lat / lon missing or out of range"), NewRoute.Num());
				NewRoute.Add(Point);
			}
			Entity->ClearRoute();
			for (const FScenarioGeoPoint& Point : NewRoute)
				Entity->InsertWaypointGeo(INDEX_NONE, Point.Lat, Point.Lon);
		}
		else if (Type == TEXT("route.add"))
		{
			if (!ScenarioApi_GetLatLon(Body, Lat, Lon))
				return TEXT("lat / lon missing or out of range");
			Body->TryGetNumberField(TEXT("index"), Index);
			Entity->InsertWaypointGeo(Index, Lat, Lon);
		}
		else if (Type == TEXT("route.move"))
		{
			if (!Body->TryGetNumberField(TEXT("index"), Index) || !ScenarioApi_GetLatLon(Body, Lat, Lon))
				return TEXT("index / lat / lon missing or out of range");
			if (!Entity->SetWaypointGeo(Index, Lat, Lon, /*bReplan=*/true))
				return FString::Printf(TEXT("no waypoint %d"), Index);
		}
		else if (Type == TEXT("route.remove"))
		{
			if (!Body->TryGetNumberField(TEXT("index"), Index) || !Entity->RemoveWaypoint(Index))
				return FString::Printf(TEXT("no waypoint %d"), Index);
		}
		else if (Type == TEXT("route.clear"))
		{
			Entity->ClearRoute();
		}
		else
		{
			return FString::Printf(TEXT("unknown command '%s'"), *Type);
		}
		return FString();
	}

	// ---- scenario files
	if (Type == TEXT("scenario.list"))
	{
		TArray<TSharedPtr<FJsonValue>> Names;
		for (const FString& Name : UScenarioFileLibrary::ListScenarios())
			Names.Add(MakeShared<FJsonValueString>(Name));
		OutResult = MakeShared<FJsonObject>();
		OutResult->SetArrayField(TEXT("scenarios"), Names);
		return FString();
	}
	if (Type == TEXT("scenario.setStartup"))
	{
		if (!Requires(TEXT("operator"), Error))
			return Error;
		FString Name, Current;
		bool bOn = true, bCurrentOn = false;
		UScenarioFileLibrary::GetStartupScenario(Current, bCurrentOn);
		if (!Body->TryGetStringField(TEXT("name"), Name) || Name.IsEmpty())
			Name = Current;
		Body->TryGetBoolField(TEXT("loadOnPlay"), bOn);
		if (Name.IsEmpty())
			return TEXT("no scenario saved or loaded yet");
		UScenarioFileLibrary::SetStartupScenario(Name, bOn);
		++ScenarioApi_CommitGeneration; // the scenario message carries it
		OutResult = MakeShared<FJsonObject>();
		OutResult->SetStringField(TEXT("name"), Name);
		OutResult->SetBoolField(TEXT("loadOnPlay"), bOn);
		return FString();
	}

	if (Type == TEXT("scenario.save") || Type == TEXT("scenario.load"))
	{
		if (!Requires(TEXT("operator"), Error))
			return Error;

		FString Name;
		if (!Body->TryGetStringField(TEXT("name"), Name) || Name.TrimStartAndEnd().IsEmpty())
			return TEXT("name missing");

		FString Message;
		const bool bOk = Type == TEXT("scenario.save")
			? UScenarioFileLibrary::SaveScenario(GetWorld(), Name, Message)
			: UScenarioFileLibrary::LoadScenario(GetWorld(), Name, Message);
		if (!bOk)
			return Message;
		OutResult = MakeShared<FJsonObject>();
		OutResult->SetStringField(TEXT("message"), Message);
		return FString();
	}

	// ---- view (moves the camera on the generator's own screen, if it has one)
	// WASD from the streamed picture reaches whatever has keyboard focus in Unreal. If something else
	// took it (an editor panel, a dialog), or a key-up got lost on the way, the camera stops answering
	// or keeps moving: give the keyboard back to the Play viewport and release all held keys.
	if (Type == TEXT("view.keyboard"))
	{
		bool bRefocused = false;
		UGameViewportClient* ViewportClient = GetWorld() ? GetWorld()->GetGameViewport() : nullptr;
		const TSharedPtr<SViewport> ViewportWidget = ViewportClient ? ViewportClient->GetGameViewportWidget() : nullptr;
		if (FSlateApplication::IsInitialized() && ViewportWidget.IsValid() && !ViewportWidget->HasKeyboardFocus())
		{
			FSlateApplication::Get().SetAllUserFocusToGameViewport(EFocusCause::SetDirectly);
			bRefocused = true;
		}
		bool bRelease = false;
		Body->TryGetBoolField(TEXT("releaseKeys"), bRelease);
		if (bRefocused || bRelease)
			for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
				if (APlayerController* PC = It->Get())
					PC->FlushPressedKeys();
		if (bRefocused)
			UE_LOG(LogScenarioApi, Log, TEXT("keyboard focus given back to the Play viewport (web view)"));
		OutResult = MakeShared<FJsonObject>();
		OutResult->SetBoolField(TEXT("refocused"), bRefocused);
		return FString();
	}

	if (Type == TEXT("view.focus"))
	{
		AScenarioControlActor* Control = nullptr;
		for (TActorIterator<AScenarioControlActor> It(GetWorld()); It; ++It)
		{
			Control = *It;
			break;
		}
		if (!Control)
			return TEXT("no ScenarioControlActor in the level");

		FString EntityId;
		double Lat = 0.0, Lon = 0.0;
		if (Body->TryGetStringField(TEXT("entityId"), EntityId))
		{
			UScenarioEntityComponent* Entity = FindEntity(EntityId);
			if (!Entity)
				return FString::Printf(TEXT("unknown entityId '%s'"), *EntityId);
			Control->SelectEntity(Entity);
			Control->FocusOnSelected(10.f);
		}
		else if (ScenarioApi_GetLatLon(Body, Lat, Lon))
		{
			const AGeoreferenceActor* Geo = URealscapeGeoLibrary::GetGeoreference(GetWorld());
			FVector Point;
			if (!Geo || !URealscapeGeoLibrary::GeoToWorld(GetWorld(), Lat, Lon, Geo->OriginAlt, Point))
				return TEXT("no georeference in the level");

			FHitResult Hit;
			const FVector Top(Point.X, Point.Y, 1.0e5);
			const FVector Bottom(Point.X, Point.Y, -1.0e5);
			if (GetWorld()->LineTraceSingleByChannel(Hit, Top, Bottom, ECC_Visibility))
				Point = Hit.ImpactPoint;
			Control->FocusOnLocation(Point, 30.f);
		}
		else
		{
			return TEXT("entityId or lat / lon required");
		}
		return FString();
	}

	// The web shows this screen as a video (Pixel Streaming, step 3.7): hide the Unreal panel and
	// the engine's on-screen messages while it does, since the web has its own panels.
	// selection and "add points" for clicks in Unreal's own picture (the web shows it streamed)
	if (Type == TEXT("view.edit"))
	{
		if (!Requires(TEXT("operator"), Error))
			return Error;
		FString EntityId;
		bool bAdd = false;
		Body->TryGetStringField(TEXT("entityId"), EntityId);
		Body->TryGetBoolField(TEXT("addPoints"), bAdd);
		UScenarioEntityComponent* Entity = EntityId.IsEmpty() ? nullptr : FindEntity(EntityId);
		if (!EntityId.IsEmpty() && !Entity)
			return FString::Printf(TEXT("unknown entityId '%s'"), *EntityId);
		int32 Count = 0;
		for (TActorIterator<AScenarioControlActor> It(GetWorld()); It; ++It)
		{
			if (Entity)
				It->SelectEntity(Entity);
			It->SetRouteEditMode(bAdd && Entity != nullptr);
			++Count;
		}
		if (Count == 0)
			return TEXT("no ScenarioControlActor in the level");
		OutResult = MakeShared<FJsonObject>();
		OutResult->SetBoolField(TEXT("addPoints"), bAdd && Entity != nullptr);
		return FString();
	}

	if (Type == TEXT("view.streamMode"))
	{
		bool bOn = true;
		Body->TryGetBoolField(TEXT("on"), bOn);
		int32 Count = 0;
		for (TActorIterator<AScenarioControlActor> It(GetWorld()); It; ++It)
		{
			It->SetStreamMode(bOn);
			++Count;
		}
		if (Count == 0)
			return TEXT("no ScenarioControlActor in the level");
		OutResult = MakeShared<FJsonObject>();
		OutResult->SetBoolField(TEXT("on"), bOn);
		return FString();
	}

	return FString::Printf(TEXT("unknown command '%s'"), *Type);
}

void UScenarioApiSubsystem::SendEnvelope(int32 ClientId, const FString& Type, const TSharedPtr<FJsonObject>& Body, const FString& ReplyId)
{
	if (!Server.IsValid())
		return;

	TSharedPtr<FJsonObject> Envelope = MakeShared<FJsonObject>();
	Envelope->SetNumberField(TEXT("v"), ScenarioApi_Version);
	Envelope->SetStringField(TEXT("type"), Type);
	if (!ReplyId.IsEmpty())
		Envelope->SetStringField(TEXT("id"), ReplyId);
	Envelope->SetNumberField(TEXT("ts"), FMath::RoundToDouble(ScenarioApi_NowMs()));
	Envelope->SetObjectField(TEXT("body"), Body.IsValid() ? Body : MakeShared<FJsonObject>());
	Server->Send(ClientId, ScenarioApi_ToString(Envelope));
}

void UScenarioApiSubsystem::BroadcastEnvelope(const FString& Type, const TSharedPtr<FJsonObject>& Body)
{
	if (!Server.IsValid())
		return;

	TSharedPtr<FJsonObject> Envelope = MakeShared<FJsonObject>();
	Envelope->SetNumberField(TEXT("v"), ScenarioApi_Version);
	Envelope->SetStringField(TEXT("type"), Type);
	Envelope->SetNumberField(TEXT("ts"), FMath::RoundToDouble(ScenarioApi_NowMs()));
	Envelope->SetObjectField(TEXT("body"), Body.IsValid() ? Body : MakeShared<FJsonObject>());
	const FString Text = ScenarioApi_ToString(Envelope);

	for (const TPair<int32, FClientInfo>& Pair : ClientInfo)
	{
		if (Pair.Value.bHello)
			Server->Send(Pair.Key, Text);
	}
}

void UScenarioApiSubsystem::SendError(int32 ClientId, const FString& ReplyId, const FString& Code, const FString& Message)
{
	TSharedPtr<FJsonObject> Body = MakeShared<FJsonObject>();
	Body->SetStringField(TEXT("code"), Code);
	Body->SetStringField(TEXT("message"), Message);
	SendEnvelope(ClientId, TEXT("error"), Body, ReplyId);
}

bool UScenarioApiSubsystem::HasReadyClients() const
{
	for (const TPair<int32, FClientInfo>& Pair : ClientInfo)
	{
		if (Pair.Value.bHello)
			return true;
	}
	return false;
}

// ---------------------------------------------------------------------------
// records

TSharedPtr<FJsonObject> UScenarioApiSubsystem::MakeClockJson() const
{
	TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
	const UScenarioClockSubsystem* Clock = GetClock();
	if (!Clock)
	{
		Json->SetStringField(TEXT("state"), TEXT("Stopped"));
		return Json;
	}

	const double SimTime = Clock->GetSimTime();
	const double Scale = FMath::Max(0.001, static_cast<double>(Clock->GetTimeScale()));
	Json->SetStringField(TEXT("state"), ScenarioApi_StateName(Clock->GetRunState()));
	Json->SetNumberField(TEXT("simTime"), SimTime);
	Json->SetNumberField(TEXT("timeScale"), Clock->GetTimeScale());
	Json->SetNumberField(TEXT("fixedStepHz"), FMath::RoundToDouble(1.0 / Clock->GetFixedStep()));
	Json->SetStringField(TEXT("masterId"), ScenarioApi_ParticipantId);
	// wall time at which simTime would have been 0 at the current rate
	Json->SetNumberField(TEXT("epochWallMs"), FMath::RoundToDouble(ScenarioApi_NowMs() - SimTime * 1000.0 / Scale));
	return Json;
}

TSharedPtr<FJsonObject> UScenarioApiSubsystem::MakeEntityJson(const UScenarioEntityComponent* Entity, bool bAdvanceSeq)
{
	const FScenarioEntityState State = Entity->GetEntityState();
	FEntityTrack& Track = Tracks.FindOrAdd(State.EntityId);
	if (bAdvanceSeq)
		++Track.Seq;

	TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
	Json->SetStringField(TEXT("entityId"), State.EntityId);
	Json->SetStringField(TEXT("entityType"), State.EntityType);
	Json->SetStringField(TEXT("ownerId"), ScenarioApi_ParticipantId);
	Json->SetNumberField(TEXT("seq"), Track.Seq);
	Json->SetNumberField(TEXT("simTime"), State.SimTime);
	Json->SetBoolField(TEXT("geoValid"), State.bGeoValid);
	Json->SetNumberField(TEXT("lat"), State.Lat);
	Json->SetNumberField(TEXT("lon"), State.Lon);
	Json->SetNumberField(TEXT("alt"), State.Alt);
	Json->SetNumberField(TEXT("headingDeg"), State.HeadingDeg);
	Json->SetNumberField(TEXT("speedMps"), State.SpeedMps);

	const double HeadingRad = FMath::DegreesToRadians(static_cast<double>(State.HeadingDeg));
	TArray<TSharedPtr<FJsonValue>> Velocity;
	Velocity.Add(ScenarioApi_Number(State.SpeedMps * FMath::Sin(HeadingRad)));
	Velocity.Add(ScenarioApi_Number(State.SpeedMps * FMath::Cos(HeadingRad)));
	Velocity.Add(ScenarioApi_Number(0.0));
	Json->SetArrayField(TEXT("velEnu"), Velocity);
	Json->SetStringField(TEXT("dr"), TEXT("FVW"));

	TSharedPtr<FJsonObject> Route = MakeShared<FJsonObject>();
	Route->SetNumberField(TEXT("index"), State.WaypointIndex);
	Route->SetNumberField(TEXT("count"), State.WaypointCount);
	Route->SetBoolField(TEXT("complete"), State.bRouteComplete);
	Json->SetObjectField(TEXT("route"), Route);

	TSharedPtr<FJsonObject> Motion = MakeShared<FJsonObject>();
	Motion->SetBoolField(TEXT("blocked"), State.bBlocked);
	Motion->SetStringField(TEXT("blockedBy"), State.BlockedBy);
	Motion->SetNumberField(TEXT("obstacleM"), State.ObstacleDistanceM);
	Motion->SetStringField(TEXT("pathStatus"), Entity->GetPathStatus());
	Motion->SetNumberField(TEXT("cruiseMps"), Entity->SpeedMps);
	Motion->SetBoolField(TEXT("usePathPlanning"), Entity->bUsePathPlanning);
	Motion->SetBoolField(TEXT("avoidObstacles"), Entity->bAvoidObstacles);
	Motion->SetBoolField(TEXT("loopRoute"), Entity->bLoopRoute);
	Motion->SetStringField(TEXT("mobility"), Entity->GetResolvedMobility());
	Json->SetObjectField(TEXT("motion"), Motion);
	if (const UScenarioBehaviorSubsystem* Behavior = GetWorld() ? GetWorld()->GetSubsystem<UScenarioBehaviorSubsystem>() : nullptr)
		Json->SetObjectField(TEXT("behavior"), Behavior->Describe(Entity));
	return Json;
}

TSharedPtr<FJsonObject> UScenarioApiSubsystem::MakeStateBody(bool bAdvanceSeq)
{
	TSharedPtr<FJsonObject> Body = MakeShared<FJsonObject>();
	Body->SetObjectField(TEXT("clock"), MakeClockJson());

	TArray<TSharedPtr<FJsonValue>> Entities;
	if (const UScenarioClockSubsystem* Clock = GetClock())
	{
		for (const UScenarioEntityComponent* Entity : Clock->GetEntities())
			Entities.Add(MakeShared<FJsonValueObject>(MakeEntityJson(Entity, bAdvanceSeq)));
	}
	// entities of other participants on the sync bus (dead-reckoned to now)
	if (const UScenarioSyncSubsystem* Sync = GetWorld() ? GetWorld()->GetSubsystem<UScenarioSyncSubsystem>() : nullptr)
	{
		for (const FScenarioForeignEntity& F : Sync->GetForeignEntities())
		{
			double Lat = F.Lat, Lon = F.Lon, Alt = F.Alt;
			Sync->GetForeignGeo(F, Lat, Lon, Alt);
			TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
			Json->SetStringField(TEXT("entityId"), F.EntityId);
			Json->SetStringField(TEXT("entityType"), F.EntityType);
			Json->SetStringField(TEXT("ownerId"), F.OwnerId);
			Json->SetBoolField(TEXT("foreign"), true);
			Json->SetNumberField(TEXT("seq"), static_cast<double>(F.EntitySeq));
			Json->SetNumberField(TEXT("simTime"), F.SimTime);
			Json->SetBoolField(TEXT("geoValid"), true);
			Json->SetBoolField(TEXT("stale"), F.bStale);
			Json->SetNumberField(TEXT("lat"), Lat);
			Json->SetNumberField(TEXT("lon"), Lon);
			Json->SetNumberField(TEXT("alt"), Alt);
			Json->SetNumberField(TEXT("headingDeg"), F.HeadingDeg);
			Json->SetNumberField(TEXT("speedMps"), F.SpeedMps);
			TArray<TSharedPtr<FJsonValue>> Velocity;
			Velocity.Add(ScenarioApi_Number(F.VelEnu.X));
			Velocity.Add(ScenarioApi_Number(F.VelEnu.Y));
			Velocity.Add(ScenarioApi_Number(F.VelEnu.Z));
			Json->SetArrayField(TEXT("velEnu"), Velocity);
			TSharedPtr<FJsonObject> Route = MakeShared<FJsonObject>();
			Route->SetNumberField(TEXT("index"), 0);
			Route->SetNumberField(TEXT("count"), 0);
			Route->SetBoolField(TEXT("complete"), false);
			Json->SetObjectField(TEXT("route"), Route);
			TSharedPtr<FJsonObject> Motion = MakeShared<FJsonObject>();
			Motion->SetBoolField(TEXT("blocked"), F.bBlocked);
			Motion->SetStringField(TEXT("pathStatus"), FString::Printf(TEXT("%s%s"), *F.OwnerId, F.bStale ? TEXT(" (stale)") : TEXT("")));
			Json->SetObjectField(TEXT("motion"), Motion);
			Entities.Add(MakeShared<FJsonValueObject>(Json));
		}
	}
	Body->SetArrayField(TEXT("entities"), Entities);
	return Body;
}

TSharedPtr<FJsonObject> UScenarioApiSubsystem::MakeScenarioJson() const
{
	FString Message;
	const TSharedPtr<FJsonObject> Json = UScenarioFileLibrary::BuildScenarioJson(GetWorld(), TEXT("live"), Message);
	if (!Json.IsValid())
		return MakeShared<FJsonObject>();

	// the mobility profiles an entity can be given (Config/SimSpark/Mobility.json)
	TArray<TSharedPtr<FJsonValue>> Profiles;
	for (const TPair<FString, FString>& P : UScenarioMobility::List())
	{
		TSharedPtr<FJsonObject> O = MakeShared<FJsonObject>();
		O->SetStringField(TEXT("name"), P.Key);
		O->SetStringField(TEXT("label"), P.Value);
		Profiles.Add(MakeShared<FJsonValueObject>(O));
	}
	Json->SetArrayField(TEXT("mobilityProfiles"), Profiles);

	// the scenario loaded when Play starts
	{
		FString StartupName;
		bool bLoadOnPlay = false;
		UScenarioFileLibrary::GetStartupScenario(StartupName, bLoadOnPlay);
		TSharedPtr<FJsonObject> Startup = MakeShared<FJsonObject>();
		Startup->SetStringField(TEXT("name"), StartupName);
		Startup->SetBoolField(TEXT("loadOnPlay"), bLoadOnPlay);
		Json->SetObjectField(TEXT("startup"), Startup);
	}

	// the kinds of behaviour (6.1): the web shows a button for each, with what it needs
	TArray<TSharedPtr<FJsonValue>> Kinds;
	for (const FScenarioActivityInfo& Info : UScenarioBehaviorSubsystem::Activities())
	{
		TSharedPtr<FJsonObject> O = MakeShared<FJsonObject>();
		O->SetStringField(TEXT("kind"), Info.Kind);
		O->SetStringField(TEXT("label"), Info.Label);
		O->SetStringField(TEXT("needs"), Info.Needs);
		Kinds.Add(MakeShared<FJsonValueObject>(O));
	}
	Json->SetArrayField(TEXT("behaviorKinds"), Kinds);

	// entities added / removed during Play and not saved yet: the web marks them with *
	const UScenarioClockSubsystem* ChangeClock = GetWorld() ? GetWorld()->GetSubsystem<UScenarioClockSubsystem>() : nullptr;
	if (ChangeClock)
	{
		TArray<TSharedPtr<FJsonValue>> Removed;
		for (const FString& Id : ChangeClock->GetUnsavedRemoved())
			Removed.Add(MakeShared<FJsonValueString>(Id));
		Json->SetArrayField(TEXT("removedUnsaved"), Removed);
	}

	// routeDirty: the route was changed during Play and not yet kept in the level (route.commit)
	const TArray<TSharedPtr<FJsonValue>>* Entities = nullptr;
	if (Json->TryGetArrayField(TEXT("entities"), Entities))
	{
		for (const TSharedPtr<FJsonValue>& Value : *Entities)
		{
			const TSharedPtr<FJsonObject> E = Value.IsValid() ? Value->AsObject() : nullptr;
			FString Id;
			if (!E.IsValid() || !E->TryGetStringField(TEXT("id"), Id))
				continue;
			if (ChangeClock && ChangeClock->IsEntityUnsaved(Id))
				E->SetBoolField(TEXT("unsaved"), true);
			if (const UScenarioEntityComponent* Entity = FindEntity(Id))
			{
				TArray<FScenarioGeoPoint> LevelRoute;
				const TOptional<bool> Dirty = ScenarioApi_RouteDirty(Entity, LevelRoute);
				if (Dirty.IsSet())
				{
					E->SetBoolField(TEXT("routeDirty"), Dirty.GetValue());
					if (Dirty.GetValue()) // the route as kept in the level, so changed points can be marked
					{
						TArray<TSharedPtr<FJsonValue>> Points;
						for (const FScenarioGeoPoint& Point : LevelRoute)
						{
							TSharedPtr<FJsonObject> P = MakeShared<FJsonObject>();
							P->SetNumberField(TEXT("lat"), Point.Lat);
							P->SetNumberField(TEXT("lon"), Point.Lon);
							Points.Add(MakeShared<FJsonValueObject>(P));
						}
						E->SetArrayField(TEXT("levelRoute"), Points);
					}
				}
			}
		}
	}
	return Json;
}

// ---------------------------------------------------------------------------
// events

void UScenarioApiSubsystem::EmitEvent(const FString& Type, const FString& EntityId, const TSharedPtr<FJsonObject>& Data)
{
	const UScenarioClockSubsystem* Clock = GetClock();

	TSharedPtr<FJsonObject> Event = MakeShared<FJsonObject>();
	Event->SetStringField(TEXT("eventId"), FString::Printf(TEXT("e-%06d"), NextEventId++));
	Event->SetStringField(TEXT("type"), Type);
	Event->SetNumberField(TEXT("simTime"), Clock ? Clock->GetSimTime() : 0.0);
	Event->SetStringField(TEXT("sourceId"), ScenarioApi_ParticipantId);
	if (!EntityId.IsEmpty())
		Event->SetStringField(TEXT("entityId"), EntityId);
	Event->SetObjectField(TEXT("data"), Data.IsValid() ? Data : MakeShared<FJsonObject>());

	UE_LOG(LogScenarioApi, Verbose, TEXT("event %s %s"), *Type, *EntityId);
	BroadcastEnvelope(TEXT("event"), Event);
}

void UScenarioApiSubsystem::DetectEvents()
{
	const UScenarioClockSubsystem* Clock = GetClock();
	if (!Clock)
		return;

	if (Clock->GetRunState() != LastRunState || !FMath::IsNearlyEqual(Clock->GetTimeScale(), LastTimeScale))
	{
		LastRunState = Clock->GetRunState();
		LastTimeScale = Clock->GetTimeScale();
		TSharedPtr<FJsonObject> Data = MakeShared<FJsonObject>();
		Data->SetStringField(TEXT("state"), ScenarioApi_StateName(LastRunState));
		Data->SetNumberField(TEXT("timeScale"), LastTimeScale);
		EmitEvent(TEXT("ClockChanged"), FString(), Data);
		NextStateTime = 0.0;
	}

	const bool bRunning = Clock->GetRunState() == EScenarioRunState::Running;
	for (const UScenarioEntityComponent* Entity : Clock->GetEntities())
	{
		const FScenarioEntityState State = Entity->GetEntityState();
		FEntityTrack& Track = Tracks.FindOrAdd(State.EntityId);

		if (Track.bInitialized)
		{
			if (bRunning && State.WaypointIndex != Track.WaypointIndex && !Track.bComplete)
			{
				TSharedPtr<FJsonObject> Data = MakeShared<FJsonObject>();
				Data->SetNumberField(TEXT("index"), Track.WaypointIndex);
				EmitEvent(TEXT("WaypointReached"), State.EntityId, Data);
			}
			if (State.bRouteComplete && !Track.bComplete)
				EmitEvent(TEXT("RouteComplete"), State.EntityId, nullptr);
			if (State.bBlocked != Track.bBlocked)
			{
				TSharedPtr<FJsonObject> Data = MakeShared<FJsonObject>();
				Data->SetStringField(TEXT("by"), State.BlockedBy);
				EmitEvent(State.bBlocked ? TEXT("Blocked") : TEXT("Unblocked"), State.EntityId, Data);
			}
		}

		Track.WaypointIndex = State.WaypointIndex;
		Track.bComplete = State.bRouteComplete;
		Track.bBlocked = State.bBlocked;
		Track.bInitialized = true;
	}
}

FString UScenarioApiSubsystem::ComputeScenarioSignature() const
{
	const UScenarioClockSubsystem* Clock = GetClock();
	if (!Clock)
		return FString();

	UScenarioClockSubsystem* SignatureClock = GetWorld() ? GetWorld()->GetSubsystem<UScenarioClockSubsystem>() : nullptr;
	FString Signature = FString::Printf(TEXT("C%d;E%d;"), ScenarioApi_CommitGeneration, SignatureClock ? SignatureClock->GetEntityChangeGeneration() : 0);
	for (const UScenarioEntityComponent* Entity : Clock->GetEntities())
	{
		Signature += Entity->GetResolvedEntityId();
		Signature += Entity->bLoopRoute ? TEXT("|L") : TEXT("|-");
		for (const FScenarioGeoPoint& Point : Entity->Route)
			Signature += FString::Printf(TEXT("|%.7f,%.7f"), Point.Lat, Point.Lon);

		double Lat, Lon, Alt;
		float Heading;
		if (Entity->GetStartPose(Lat, Lon, Alt, Heading))
			Signature += FString::Printf(TEXT("|S%.7f,%.7f,%.1f"), Lat, Lon, Heading);
		Signature += TEXT(";");
	}
	return Signature;
}

// ---------------------------------------------------------------------------
// helpers

UScenarioClockSubsystem* UScenarioApiSubsystem::GetClock() const
{
	const UWorld* World = GetWorld();
	return World ? World->GetSubsystem<UScenarioClockSubsystem>() : nullptr;
}

UScenarioEntityComponent* UScenarioApiSubsystem::FindEntity(const FString& EntityId) const
{
	if (const UScenarioClockSubsystem* Clock = GetClock())
	{
		for (UScenarioEntityComponent* Entity : Clock->GetEntities())
		{
			if (Entity->GetResolvedEntityId() == EntityId)
				return Entity;
		}
	}
	return nullptr;
}

int32 UScenarioApiSubsystem::RoleRank(const FString& Role)
{
	if (Role == TEXT("viewer"))       return 0;
	if (Role == TEXT("uut-operator")) return 1;
	if (Role == TEXT("operator"))     return 2;
	if (Role == TEXT("admin"))        return 3;
	return -1;
}
