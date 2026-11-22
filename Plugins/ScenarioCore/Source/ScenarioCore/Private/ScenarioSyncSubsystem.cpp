#include "ScenarioSyncSubsystem.h"

#include "CollisionQueryParams.h"
#include "Common/UdpSocketBuilder.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "HAL/PlatformProcess.h"
#include "HAL/PlatformTime.h"
#include "IPAddress.h"
#include "Interfaces/IPv4/IPv4Address.h"
#include "Misc/CommandLine.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/DateTime.h"
#include "Misc/Parse.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "RealscapeGeoLibrary.h"
#include "ScenarioGhostActor.h"
#include "ScenarioClockSubsystem.h"
#include "ScenarioEntityComponent.h"
#include "Sockets.h"
#include "SocketSubsystem.h"

DEFINE_LOG_CATEGORY_STATIC(LogScenarioSync, Log, All);

static_assert(PLATFORM_LITTLE_ENDIAN, "the sync bus wire format is little-endian");

namespace
{
	const TCHAR* ScenarioSync_Section = TEXT("/Script/ScenarioCore.ScenarioSync");
	constexpr uint32 ScenarioSync_Magic = 0x31425353; // "SSB1"
	constexpr uint8 ScenarioSync_Version = 1;
	constexpr int32 ScenarioSync_MaxDatagram = 1200;

	enum : uint8
	{
		MsgHeartbeat = 1,
		MsgEntityState = 2,
		MsgEntityRemove = 3,
		MsgClockSync = 4,
		MsgEvent = 5,
		MsgCommand = 6,
		MsgEntityInfo = 7,
	};
	constexpr double ScenarioSync_InfoInterval = 2.0;

	// dead-reckoning send rules (Docs/SyncBus.md)
	constexpr double ScenarioSync_PosThresholdCm = 30.0;
	constexpr float ScenarioSync_HeadingThresholdDeg = 2.f;
	constexpr double ScenarioSync_MaxSilence = 1.0;
	constexpr double ScenarioSync_MinInterval = 1.0 / 60.0;
	constexpr double ScenarioSync_ProximityCm = 2500.0;
	constexpr double ScenarioSync_StaleAfter = 5.0;
	constexpr double ScenarioSync_DropAfter = 10.0;
	constexpr double ScenarioSync_MaxExtrapolation = 5.0;

	template <typename T>
	void ScenarioSync_Put(TArray<uint8>& Out, T Value)
	{
		const int32 At = Out.AddUninitialized(sizeof(T));
		FMemory::Memcpy(Out.GetData() + At, &Value, sizeof(T));
	}

	void ScenarioSync_PutStr8(TArray<uint8>& Out, const FString& Text)
	{
		const FTCHARToUTF8 Utf8(*Text);
		const int32 Len = FMath::Min(Utf8.Length(), 255);
		ScenarioSync_Put<uint8>(Out, static_cast<uint8>(Len));
		Out.Append(reinterpret_cast<const uint8*>(Utf8.Get()), Len);
	}

	/** Bounds-checked little-endian reader; any overrun sets bOk = false and returns zeros. */
	struct FScenarioSyncReader
	{
		const uint8* Data;
		int32 Size;
		int32 Pos = 0;
		bool bOk = true;

		FScenarioSyncReader(const uint8* InData, int32 InSize) : Data(InData), Size(InSize) {}

		template <typename T>
		T Get()
		{
			T Value{};
			if (!bOk || Pos + static_cast<int32>(sizeof(T)) > Size)
			{
				bOk = false;
				return Value;
			}
			FMemory::Memcpy(&Value, Data + Pos, sizeof(T));
			Pos += sizeof(T);
			return Value;
		}

		FString Str(int32 Len)
		{
			if (!bOk || Len < 0 || Pos + Len > Size)
			{
				bOk = false;
				return FString();
			}
			const FUTF8ToTCHAR Converted(reinterpret_cast<const ANSICHAR*>(Data + Pos), Len);
			Pos += Len;
			return FString(Converted.Length(), Converted.Get());
		}

		FString Str8() { return Str(Get<uint8>()); }
		FString Str16() { return Str(Get<uint16>()); }
	};

	double ScenarioSync_WallMs()
	{
		return (FDateTime::UtcNow() - FDateTime(1970, 1, 1)).GetTotalMilliseconds();
	}

	/** Compass heading -> UE world direction (X = east, Y = -north). */
	FVector ScenarioSync_HeadingDir(float HeadingDeg)
	{
		const double H = FMath::DegreesToRadians(static_cast<double>(HeadingDeg));
		return FVector(FMath::Sin(H), -FMath::Cos(H), 0.0);
	}
}

// ---------------------------------------------------------------------------
// lifetime

bool UScenarioSyncSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

TStatId UScenarioSyncSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UScenarioSyncSubsystem, STATGROUP_Tickables);
}

void UScenarioSyncSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);

	bool bEnabled = true;
	if (GConfig)
	{
		GConfig->GetBool(ScenarioSync_Section, TEXT("Enabled"), bEnabled, GGameIni);
		GConfig->GetString(ScenarioSync_Section, TEXT("ParticipantId"), ParticipantId, GGameIni);
		GConfig->GetString(ScenarioSync_Section, TEXT("Role"), Role, GGameIni);
		GConfig->GetBool(ScenarioSync_Section, TEXT("ClockMaster"), bClockMaster, GGameIni);
		GConfig->GetString(ScenarioSync_Section, TEXT("Group"), GroupText, GGameIni);
		GConfig->GetInt(ScenarioSync_Section, TEXT("Port"), Port, GGameIni);
		GConfig->GetBool(ScenarioSync_Section, TEXT("Ghosts"), bGhosts, GGameIni);
		GConfig->GetBool(ScenarioSync_Section, TEXT("UseSenderModels"), bUseSenderModels, GGameIni);
		GConfig->GetBool(ScenarioSync_Section, TEXT("SnapGhostsToGround"), bSnapGhostsToGround, GGameIni);

		TArray<FString> Rules;
		GConfig->GetArray(ScenarioSync_Section, TEXT("GhostMesh"), Rules, GGameIni);
		for (const FString& Rule : Rules)
		{
			TArray<FString> Parts;
			Rule.ParseIntoArray(Parts, TEXT(","), /*InCullEmpty=*/true);
			if (Parts.Num() < 2)
				continue;
			FGhostMeshRule& Added = GhostMeshRules.AddDefaulted_GetRef();
			Added.EntityType = Parts[0].TrimStartAndEnd();
			Added.MeshPath = Parts[1].TrimStartAndEnd();
			Added.YawDeg = Parts.Num() > 2 ? FCString::Atof(*Parts[2].TrimStartAndEnd()) : 0.f;
		}
	}
	const TCHAR* CommandLine = FCommandLine::Get();
	if (FParse::Param(CommandLine, TEXT("SyncOff")))
		bEnabled = false;
	if (FParse::Param(CommandLine, TEXT("SyncNoGhosts")))
		bGhosts = false;
	FParse::Value(CommandLine, TEXT("SyncId="), ParticipantId);
	FParse::Value(CommandLine, TEXT("SyncGroup="), GroupText);
	FParse::Value(CommandLine, TEXT("SyncPort="), Port);
	FParse::Bool(CommandLine, TEXT("SyncClockMaster="), bClockMaster);

	if (!bEnabled)
	{
		UE_LOG(LogScenarioSync, Log, TEXT("Sync bus disabled"));
		return;
	}
	if (ParticipantId.IsEmpty())
		ParticipantId = FString::Printf(TEXT("%s-%s-%u"), *Role, FPlatformProcess::ComputerName(), FPlatformProcess::GetCurrentProcessId());

	FIPv4Address Group;
	if (!FIPv4Address::Parse(GroupText, Group))
	{
		UE_LOG(LogScenarioSync, Warning, TEXT("Sync bus: bad group address '%s'"), *GroupText);
		return;
	}

	Socket = FUdpSocketBuilder(TEXT("ScenarioSync"))
		.AsNonBlocking()
		.AsReusable()
		.BoundToAddress(FIPv4Address::Any)
		.BoundToPort(Port)
		.JoinedToGroup(Group)
		.WithMulticastLoopback()
		.WithMulticastTtl(1)
		.WithReceiveBufferSize(1 << 20)
		.WithSendBufferSize(1 << 20)
		.Build();

	if (!Socket)
	{
		UE_LOG(LogScenarioSync, Warning, TEXT("Sync bus: cannot open UDP %s:%d"), *GroupText, Port);
		return;
	}

	ISocketSubsystem* Sockets = ISocketSubsystem::Get(PLATFORM_SOCKETSUBSYSTEM);
	GroupAddr = Sockets->CreateInternetAddr();
	GroupAddr->SetIp(Group.Value);
	GroupAddr->SetPort(Port);
	RateWindowStart = FPlatformTime::Seconds();

	UE_LOG(LogScenarioSync, Log, TEXT("Sync bus: %s (%s%s) on %s:%d, ghosts %s, %d ghost mesh rule(s)"),
		*ParticipantId, *Role, bClockMaster ? TEXT(", clock master") : TEXT(""), *GroupText, Port,
		bGhosts ? TEXT("on") : TEXT("off"), GhostMeshRules.Num());
}

void UScenarioSyncSubsystem::Deinitialize()
{
	if (Socket)
	{
		// tell the others our entities are gone
		if (const UScenarioClockSubsystem* Clock = GetWorld() ? GetWorld()->GetSubsystem<UScenarioClockSubsystem>() : nullptr)
		{
			for (const UScenarioEntityComponent* Entity : Clock->GetEntities())
			{
				TArray<uint8> Msg;
				BeginMessage(Msg, MsgEntityRemove);
				ScenarioSync_PutStr8(Msg, Entity->GetResolvedEntityId());
				Send(Msg);
			}
		}
		Socket->Close();
		ISocketSubsystem::Get(PLATFORM_SOCKETSUBSYSTEM)->DestroySocket(Socket);
		Socket = nullptr;
	}
	Ghosts.Empty(); // transient actors: they go with the world
	Foreign.Empty();
	Infos.Empty();
	Participants.Empty();
	MeshCache.Empty();
	Super::Deinitialize();
}

void UScenarioSyncSubsystem::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);
	if (!Socket)
		return;

	const double Now = FPlatformTime::Seconds();
	ReceiveAll();
	PublishEntities(Now);
	PublishHeartbeat(Now);
	PublishInfo(Now);
	if (bClockMaster)
		PublishClock(Now, false);
	Expire(Now);
	UpdateGhosts(DeltaTime);

	if (Now - RateWindowStart >= 1.0)
	{
		const float Window = static_cast<float>(Now - RateWindowStart);
		SentPerSecond = SentCount / Window;
		ReceivedPerSecond = ReceivedCount / Window;
		SentCount = 0;
		ReceivedCount = 0;
		RateWindowStart = Now;
	}
}

// ---------------------------------------------------------------------------
// sending

void UScenarioSyncSubsystem::BeginMessage(TArray<uint8>& Out, uint8 Type)
{
	const UScenarioClockSubsystem* Clock = GetWorld() ? GetWorld()->GetSubsystem<UScenarioClockSubsystem>() : nullptr;
	Out.Reset();
	ScenarioSync_Put<uint32>(Out, ScenarioSync_Magic);
	ScenarioSync_Put<uint8>(Out, ScenarioSync_Version);
	ScenarioSync_Put<uint8>(Out, Type);
	ScenarioSync_Put<uint16>(Out, 0);
	ScenarioSync_Put<uint32>(Out, Seq++);
	ScenarioSync_Put<double>(Out, Clock ? Clock->GetSimTime() : 0.0);
	ScenarioSync_PutStr8(Out, ParticipantId);
}

void UScenarioSyncSubsystem::Send(const TArray<uint8>& Data)
{
	if (!Socket || !GroupAddr.IsValid() || Data.Num() > ScenarioSync_MaxDatagram)
		return;
	int32 BytesSent = 0;
	Socket->SendTo(Data.GetData(), Data.Num(), BytesSent, *GroupAddr);
	++SentCount;
}

void UScenarioSyncSubsystem::PublishEntities(double Now)
{
	const UScenarioClockSubsystem* Clock = GetWorld()->GetSubsystem<UScenarioClockSubsystem>();
	if (!Clock)
		return;

	TArray<uint8> Msg;
	for (const UScenarioEntityComponent* Entity : Clock->GetEntities())
	{
		const AActor* Owner = Entity->GetOwner();
		const FScenarioEntityState State = Entity->GetEntityState();
		if (!Owner || !State.bGeoValid)
			continue;

		const FVector Location = Owner->GetActorLocation();
		const FVector Velocity = ScenarioSync_HeadingDir(State.HeadingDeg) * (State.SpeedMps * 100.0);
		const bool bMoving = State.SpeedMps > 0.05f;

		FSentState& Last = Sent.FindOrAdd(State.EntityId);
		const double SinceLast = Now - Last.At;
		if (Last.At >= 0.0 && SinceLast < ScenarioSync_MinInterval)
			continue;

		bool bSend = Last.At < 0.0 || SinceLast >= ScenarioSync_MaxSilence || bMoving != Last.bMoving;
		if (!bSend)
		{
			const FVector Predicted = Last.Location + Last.Velocity * SinceLast;
			const float HeadingError = FMath::Abs(FMath::FindDeltaAngleDegrees(Last.HeadingDeg, State.HeadingDeg));
			bSend = FVector::Dist2D(Predicted, Location) > ScenarioSync_PosThresholdCm || HeadingError > ScenarioSync_HeadingThresholdDeg;
		}
		if (!bSend)
			bSend = ForeignWithin(Location, ScenarioSync_ProximityCm, Now); // proximity mode
		if (!bSend)
			continue;

		BeginMessage(Msg, MsgEntityState);
		ScenarioSync_PutStr8(Msg, State.EntityId);
		ScenarioSync_PutStr8(Msg, State.EntityType);
		ScenarioSync_Put<uint32>(Msg, Last.Seq++);
		ScenarioSync_Put<double>(Msg, State.Lat);
		ScenarioSync_Put<double>(Msg, State.Lon);
		ScenarioSync_Put<double>(Msg, State.Alt);
		ScenarioSync_Put<float>(Msg, State.HeadingDeg);
		ScenarioSync_Put<float>(Msg, 0.f); // pitch: not tracked yet
		ScenarioSync_Put<float>(Msg, 0.f); // roll
		ScenarioSync_Put<float>(Msg, State.SpeedMps);
		const double H = FMath::DegreesToRadians(static_cast<double>(State.HeadingDeg));
		ScenarioSync_Put<float>(Msg, static_cast<float>(State.SpeedMps * FMath::Sin(H))); // east
		ScenarioSync_Put<float>(Msg, static_cast<float>(State.SpeedMps * FMath::Cos(H))); // north
		ScenarioSync_Put<float>(Msg, 0.f);                                               // up
		ScenarioSync_Put<uint8>(Msg, bMoving ? 1 : 0);
		ScenarioSync_Put<uint8>(Msg, static_cast<uint8>((State.bBlocked ? 1 : 0) | (State.bRouteComplete ? 2 : 0)));
		Send(Msg);

		Last.Location = Location;
		Last.Velocity = bMoving ? Velocity : FVector::ZeroVector;
		Last.HeadingDeg = State.HeadingDeg;
		Last.bMoving = bMoving;
		Last.At = Now;
	}
}

void UScenarioSyncSubsystem::PublishHeartbeat(double Now)
{
	if (Now - LastHeartbeat < 1.0)
		return;
	LastHeartbeat = Now;

	TArray<FString> Ids;
	if (const UScenarioClockSubsystem* Clock = GetWorld()->GetSubsystem<UScenarioClockSubsystem>())
	{
		for (const UScenarioEntityComponent* Entity : Clock->GetEntities())
			Ids.Add(Entity->GetResolvedEntityId());
	}

	TArray<uint8> Msg;
	BeginMessage(Msg, MsgHeartbeat);
	ScenarioSync_PutStr8(Msg, Role);
	ScenarioSync_Put<double>(Msg, ScenarioSync_WallMs());
	int32 Count = 0;
	TArray<uint8> List;
	for (const FString& Id : Ids)
	{
		if (Msg.Num() + List.Num() + 2 + Id.Len() + 1 > ScenarioSync_MaxDatagram)
			break;
		ScenarioSync_PutStr8(List, Id);
		++Count;
	}
	ScenarioSync_Put<uint16>(Msg, static_cast<uint16>(Count));
	Msg.Append(List);
	Send(Msg);
}

void UScenarioSyncSubsystem::PublishClock(double Now, bool bForce)
{
	const UScenarioClockSubsystem* Clock = GetWorld()->GetSubsystem<UScenarioClockSubsystem>();
	if (!Clock)
		return;

	const bool bChanged = Clock->GetRunState() != LastClockState || !FMath::IsNearlyEqual(Clock->GetTimeScale(), LastTimeScale);
	if (!bForce && !bChanged && Now - LastClock < 0.1)
		return;
	LastClock = Now;
	LastClockState = Clock->GetRunState();
	LastTimeScale = Clock->GetTimeScale();

	const double Scale = FMath::Max(0.001, static_cast<double>(LastTimeScale));
	TArray<uint8> Msg;
	BeginMessage(Msg, MsgClockSync);
	ScenarioSync_Put<uint8>(Msg, static_cast<uint8>(LastClockState == EScenarioRunState::Running ? 1 : LastClockState == EScenarioRunState::Paused ? 2 : 0));
	ScenarioSync_Put<float>(Msg, LastTimeScale);
	ScenarioSync_Put<float>(Msg, static_cast<float>(1.0 / Clock->GetFixedStep()));
	ScenarioSync_Put<double>(Msg, ScenarioSync_WallMs() - Clock->GetSimTime() * 1000.0 / Scale);
	Send(Msg);
}

// ---------------------------------------------------------------------------
// receiving

void UScenarioSyncSubsystem::ReceiveAll()
{
	uint8 Buffer[2048];
	uint32 Pending = 0;
	const TSharedRef<FInternetAddr> From = ISocketSubsystem::Get(PLATFORM_SOCKETSUBSYSTEM)->CreateInternetAddr();
	int32 Guard = 0;
	while (Socket->HasPendingData(Pending) && Pending > 0 && Guard++ < 4096)
	{
		int32 Read = 0;
		if (!Socket->RecvFrom(Buffer, sizeof(Buffer), Read, *From) || Read <= 0)
			break;
		HandleDatagram(Buffer, Read);
	}
}

void UScenarioSyncSubsystem::HandleDatagram(const uint8* Data, int32 Size)
{
	FScenarioSyncReader R(Data, Size);
	if (R.Get<uint32>() != ScenarioSync_Magic || R.Get<uint8>() != ScenarioSync_Version)
		return;
	const uint8 Type = R.Get<uint8>();
	R.Get<uint16>(); // flags
	R.Get<uint32>(); // sequence
	const double SimTime = R.Get<double>();
	const FString Source = R.Str8();
	if (!R.bOk || Source.IsEmpty() || Source == ParticipantId)
		return;

	++ReceivedCount;
	const double Now = FPlatformTime::Seconds();
	FParticipant& Participant = Participants.FindOrAdd(Source);
	Participant.LastSeen = Now;

	switch (Type)
	{
	case MsgHeartbeat:
	{
		const FString HeartbeatRole = R.Str8();
		if (R.bOk)
			Participant.Role = HeartbeatRole;
		break;
	}

	case MsgEntityState:
	{
		FScenarioForeignEntity E;
		E.EntityId = R.Str8();
		E.EntityType = R.Str8();
		E.EntitySeq = R.Get<uint32>();
		E.Lat = R.Get<double>();
		E.Lon = R.Get<double>();
		E.Alt = R.Get<double>();
		E.HeadingDeg = R.Get<float>();
		E.PitchDeg = R.Get<float>();
		E.RollDeg = R.Get<float>();
		E.SpeedMps = R.Get<float>();
		const float VE = R.Get<float>();
		const float VN = R.Get<float>();
		const float VU = R.Get<float>();
		E.VelEnu = FVector(VE, VN, VU);
		E.DrModel = R.Get<uint8>();
		const uint8 Flags = R.Get<uint8>();
		if (!R.bOk || E.EntityId.IsEmpty())
			return;

		E.bBlocked = (Flags & 1) != 0;
		E.OwnerId = Source;
		E.SimTime = SimTime;
		E.ReceivedAt = Now;

		const FString Key = Source + TEXT("/") + E.EntityId;
		if (const FForeignInfo* Info = Infos.Find(Key))
		{
			E.bHasBody = true;
			E.BodyMinM = Info->MinM;
			E.BodyMaxM = Info->MaxM;
			E.Model = Info->Model;
		}
		else
		{
			DefaultBodyForType(E.EntityType, E.BodyMinM, E.BodyMaxM);
		}
		if (const FScenarioForeignEntity* Existing = Foreign.Find(Key))
		{
			// newer only (allow a restart of the sender: a big jump back resets)
			const int64 Delta = static_cast<int64>(E.EntitySeq) - static_cast<int64>(Existing->EntitySeq);
			if (Delta <= 0 && Delta > -1000)
				return;
		}
		else
		{
			UE_LOG(LogScenarioSync, Log, TEXT("Sync bus: new foreign entity %s from %s"), *E.EntityId, *Source);
		}
		Foreign.Add(Key, E);
		break;
	}

	case MsgEntityRemove:
	{
		const FString Id = R.Str8();
		if (R.bOk)
		{
			Foreign.Remove(Source + TEXT("/") + Id);
			Infos.Remove(Source + TEXT("/") + Id);
		}
		break;
	}

	case MsgEntityInfo:
	{
		const FString Id = R.Str8();
		FForeignInfo Info;
		Info.EntityType = R.Str8();
		Info.Model = R.Str8();
		const float MinX = R.Get<float>(), MinY = R.Get<float>(), MinZ = R.Get<float>();
		const float MaxX = R.Get<float>(), MaxY = R.Get<float>(), MaxZ = R.Get<float>();
		if (!R.bOk || Id.IsEmpty() || MaxX <= MinX || MaxY <= MinY || MaxZ <= MinZ)
			return;
		Info.MinM = FVector(MinX, MinY, MinZ);
		Info.MaxM = FVector(MaxX, MaxY, MaxZ);

		const FString Key = Source + TEXT("/") + Id;
		FForeignInfo* Existing = Infos.Find(Key);
		const bool bChanged = !Existing || !Existing->MinM.Equals(Info.MinM, 0.01) || !Existing->MaxM.Equals(Info.MaxM, 0.01) || Existing->Model != Info.Model;
		if (!bChanged)
			return;
		Info.Version = Existing ? Existing->Version + 1 : 1;
		Infos.Add(Key, Info);
		if (FScenarioForeignEntity* Entity = Foreign.Find(Key))
		{
			Entity->bHasBody = true;
			Entity->BodyMinM = Info.MinM;
			Entity->BodyMaxM = Info.MaxM;
			Entity->Model = Info.Model;
		}
		UE_LOG(LogScenarioSync, Log, TEXT("Sync bus: %s body %.1f x %.1f x %.1f m%s%s"), *Key,
			MaxX - MinX, MaxY - MinY, MaxZ - MinZ, Info.Model.IsEmpty() ? TEXT("") : TEXT(", model "), *Info.Model);
		break;
	}

	default:
		break; // ClockSync / Event / Command: handled in later steps (4.4)
	}
}

void UScenarioSyncSubsystem::Expire(double Now)
{
	for (auto It = Foreign.CreateIterator(); It; ++It)
	{
		const double Age = Now - It.Value().ReceivedAt;
		if (Age > ScenarioSync_DropAfter)
		{
			UE_LOG(LogScenarioSync, Log, TEXT("Sync bus: dropped %s (silent %.0f s)"), *It.Key(), Age);
			Infos.Remove(It.Key());
			It.RemoveCurrent();
		}
		else
		{
			It.Value().bStale = Age > ScenarioSync_StaleAfter;
		}
	}
	for (auto It = Participants.CreateIterator(); It; ++It)
	{
		if (Now - It.Value().LastSeen > 60.0)
			It.RemoveCurrent();
	}
}

// ---------------------------------------------------------------------------
// queries

TArray<FScenarioForeignEntity> UScenarioSyncSubsystem::GetForeignEntities() const
{
	TArray<FScenarioForeignEntity> Out;
	Foreign.GenerateValueArray(Out);
	return Out;
}

bool UScenarioSyncSubsystem::GetForeignWorldLocation(const FScenarioForeignEntity& Entity, FVector& OutWorld) const
{
	if (!URealscapeGeoLibrary::GeoToWorld(this, Entity.Lat, Entity.Lon, Entity.Alt, OutWorld))
		return false;
	if (Entity.DrModel == 1 && !Entity.bStale)
	{
		const double Dt = FMath::Clamp(FPlatformTime::Seconds() - Entity.ReceivedAt, 0.0, ScenarioSync_MaxExtrapolation);
		OutWorld += FVector(Entity.VelEnu.X, -Entity.VelEnu.Y, Entity.VelEnu.Z) * (100.0 * Dt);
	}
	return true;
}

bool UScenarioSyncSubsystem::GetForeignGeo(const FScenarioForeignEntity& Entity, double& OutLat, double& OutLon, double& OutAlt) const
{
	FVector World;
	if (!GetForeignWorldLocation(Entity, World))
		return false;
	return URealscapeGeoLibrary::WorldToGeo(this, World, OutLat, OutLon, OutAlt);
}

bool UScenarioSyncSubsystem::ForeignWithin(const FVector& World, double RadiusCm, double /*Now*/) const
{
	for (const TPair<FString, FScenarioForeignEntity>& Pair : Foreign)
	{
		if (Pair.Value.bStale)
			continue;
		FVector Other;
		if (GetForeignWorldLocation(Pair.Value, Other) && FVector::Dist2D(Other, World) < RadiusCm)
			return true;
	}
	return false;
}

int32 UScenarioSyncSubsystem::GetParticipantCount() const
{
	const double Now = FPlatformTime::Seconds();
	int32 Count = 0;
	for (const TPair<FString, FParticipant>& Pair : Participants)
	{
		if (Now - Pair.Value.LastSeen < ScenarioSync_StaleAfter)
			++Count;
	}
	return Count;
}

FString UScenarioSyncSubsystem::GetStatusText() const
{
	if (!Socket)
		return TEXT("Bus: off");
	return FString::Printf(TEXT("Bus: %s   %d peer%s   %d foreign%s   out %.0f/s  in %.0f/s"),
		*ParticipantId, GetParticipantCount(), GetParticipantCount() == 1 ? TEXT("") : TEXT("s"), Foreign.Num(),
		bGhosts ? TEXT("") : TEXT(" (no ghosts)"), SentPerSecond, ReceivedPerSecond);
}

// ---------------------------------------------------------------------------
// ghosts (step 4.2)

void UScenarioSyncSubsystem::DefaultBodyForType(const FString& EntityType, FVector& OutMinM, FVector& OutMaxM)
{
	// box around the reported position (m, X forward, Y right, Z up from the pivot)
	if (EntityType.Contains(TEXT("Person"), ESearchCase::IgnoreCase) || EntityType.Contains(TEXT("Human"), ESearchCase::IgnoreCase))
	{
		OutMinM = FVector(-0.3, -0.3, 0.0);
		OutMaxM = FVector(0.3, 0.3, 1.8);
	}
	else if (EntityType.Contains(TEXT("Drone"), ESearchCase::IgnoreCase) || EntityType.Contains(TEXT("Air"), ESearchCase::IgnoreCase))
	{
		OutMinM = FVector(-0.5, -0.5, -0.2);
		OutMaxM = FVector(0.5, 0.5, 0.2);
	}
	else // GroundVehicle and anything unknown: a car
	{
		OutMinM = FVector(-2.25, -0.95, -0.5);
		OutMaxM = FVector(2.25, 0.95, 1.0);
	}
}

void UScenarioSyncSubsystem::PublishInfo(double Now)
{
	if (Now - LastInfo < ScenarioSync_InfoInterval)
		return;
	LastInfo = Now;

	const UScenarioClockSubsystem* Clock = GetWorld()->GetSubsystem<UScenarioClockSubsystem>();
	if (!Clock)
		return;

	TArray<uint8> Msg;
	for (const UScenarioEntityComponent* Entity : Clock->GetEntities())
	{
		const AActor* Owner = Entity ? Entity->GetOwner() : nullptr;
		if (!Owner)
			continue;

		// model hint: the first static mesh of the entity actor (another instance of this project can load it)
		FString Model;
		TInlineComponentArray<UStaticMeshComponent*> Meshes(Owner);
		for (const UStaticMeshComponent* MeshComp : Meshes)
		{
			if (MeshComp && MeshComp->GetStaticMesh())
			{
				Model = MeshComp->GetStaticMesh()->GetPathName();
				break;
			}
		}
		if (Model.Len() > 255)
			Model.Reset();

		const FBox Box = Entity->GetBodyBoxTravel();
		BeginMessage(Msg, MsgEntityInfo);
		ScenarioSync_PutStr8(Msg, Entity->GetResolvedEntityId());
		ScenarioSync_PutStr8(Msg, Entity->GetEntityState().EntityType);
		ScenarioSync_PutStr8(Msg, Model);
		ScenarioSync_Put<float>(Msg, static_cast<float>(Box.Min.X / 100.0));
		ScenarioSync_Put<float>(Msg, static_cast<float>(Box.Min.Y / 100.0));
		ScenarioSync_Put<float>(Msg, static_cast<float>(Box.Min.Z / 100.0));
		ScenarioSync_Put<float>(Msg, static_cast<float>(Box.Max.X / 100.0));
		ScenarioSync_Put<float>(Msg, static_cast<float>(Box.Max.Y / 100.0));
		ScenarioSync_Put<float>(Msg, static_cast<float>(Box.Max.Z / 100.0));
		Send(Msg);
	}
}

UStaticMesh* UScenarioSyncSubsystem::ResolveGhostMesh(const FScenarioForeignEntity& Entity, float& OutYawDeg)
{
	OutYawDeg = 0.f;
	FString Path;
	for (const FGhostMeshRule& Rule : GhostMeshRules)
	{
		if (Rule.EntityType.Equals(Entity.EntityType, ESearchCase::IgnoreCase) || Rule.EntityType == TEXT("*"))
		{
			Path = Rule.MeshPath;
			OutYawDeg = Rule.YawDeg;
			break;
		}
	}
	if (Path.IsEmpty() && bUseSenderModels && (Entity.Model.StartsWith(TEXT("/Game/")) || Entity.Model.StartsWith(TEXT("/Engine/"))))
		Path = Entity.Model;
	if (Path.IsEmpty())
		return nullptr;

	if (const TObjectPtr<UStaticMesh>* Cached = MeshCache.Find(Path))
		return Cached->Get();

	UStaticMesh* Mesh = Cast<UStaticMesh>(FSoftObjectPath(Path).TryLoad());
	MeshCache.Add(Path, Mesh);
	UE_LOG(LogScenarioSync, Log, TEXT("Sync bus: ghost model %s %s"), *Path, Mesh ? TEXT("loaded") : TEXT("not found - using a box"));
	return Mesh;
}

void UScenarioSyncSubsystem::UpdateGhosts(float DeltaTime)
{
	UWorld* World = GetWorld();
	if (!World)
		return;
	if (!bGhosts)
	{
		if (Ghosts.Num() > 0)
			DestroyGhosts();
		return;
	}

	for (const TPair<FString, FScenarioForeignEntity>& Pair : Foreign)
	{
		const FScenarioForeignEntity& F = Pair.Value;
		FVector Location;
		if (!GetForeignWorldLocation(F, Location))
			continue;

		FGhostSlot& Slot = Ghosts.FindOrAdd(Pair.Key);
		AScenarioGhostActor* Ghost = Slot.Actor.Get();
		if (!Ghost)
		{
			FActorSpawnParameters Params;
			Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			Params.ObjectFlags |= RF_Transient;
			Ghost = World->SpawnActor<AScenarioGhostActor>(AScenarioGhostActor::StaticClass(), FTransform(Location), Params);
			if (!Ghost)
				continue;
			Ghost->Init(F.EntityId, F.OwnerId, F.EntityType);
#if WITH_EDITOR
			Ghost->SetActorLabel(FString::Printf(TEXT("Ghost_%s"), *F.EntityId));
#endif
			Slot.Actor = Ghost;
			Slot.BodyVersion = MAX_uint32;
			Slot.LastEntitySeq = F.EntitySeq;
			UE_LOG(LogScenarioSync, Log, TEXT("Sync bus: ghost for %s"), *Pair.Key);
		}

		const FForeignInfo* Info = Infos.Find(Pair.Key);
		const uint32 BodyVersion = Info ? Info->Version : 0;
		if (BodyVersion != Slot.BodyVersion)
		{
			Slot.BodyVersion = BodyVersion;
			float YawDeg = 0.f;
			UStaticMesh* Mesh = ResolveGhostMesh(F, YawDeg);
			Ghost->SetBody(FBox(F.BodyMinM * 100.0, F.BodyMaxM * 100.0), Mesh, YawDeg);
		}

		if (bSnapGhostsToGround && !F.EntityType.Contains(TEXT("Drone"), ESearchCase::IgnoreCase) && !F.EntityType.Contains(TEXT("Air"), ESearchCase::IgnoreCase))
			SnapGhostToGround(Location, F.BodyMinM.Z * 100.0);

		const bool bNewState = F.EntitySeq != Slot.LastEntitySeq;
		Slot.LastEntitySeq = F.EntitySeq;
		const FRotator Rotation(F.PitchDeg, F.HeadingDeg - 90.f, F.RollDeg); // compass -> UE yaw
		Ghost->SetPose(Location, Rotation, DeltaTime, bNewState);
		Ghost->SetStatus(F.bStale, F.bBlocked);
	}

	// entities gone from the bus
	for (auto It = Ghosts.CreateIterator(); It; ++It)
	{
		if (!Foreign.Contains(It.Key()) || !It.Value().Actor.IsValid())
		{
			if (AScenarioGhostActor* Ghost = It.Value().Actor.Get())
				Ghost->Destroy();
			UE_LOG(LogScenarioSync, Log, TEXT("Sync bus: ghost removed %s"), *It.Key());
			It.RemoveCurrent();
		}
	}
}

void UScenarioSyncSubsystem::SnapGhostToGround(FVector& Location, double BodyBottomCm) const
{
	// A ground entity whose reported altitude does not match this terrain (another terrain build,
	// a simulator without terrain) would float or sink - and the obstacle sweep of the local
	// entities would miss it. Put the bottom of its box on the local ground if it is off by > 1 m.
	UWorld* World = GetWorld();
	FCollisionQueryParams Params(SCENE_QUERY_STAT(ScenarioGhostGround), /*bTraceComplex=*/false);
	IgnoreGhosts(Params);
	if (const UScenarioClockSubsystem* Clock = World->GetSubsystem<UScenarioClockSubsystem>())
	{
		for (const UScenarioEntityComponent* Entity : Clock->GetEntities())
		{
			if (AActor* EntityOwner = Entity ? Entity->GetOwner() : nullptr)
			{
				Params.AddIgnoredActor(EntityOwner);
				TArray<AActor*> Attached;
				EntityOwner->GetAttachedActors(Attached, /*bResetArray=*/true, /*bRecursivelyIncludeAttachedActors=*/true);
				Params.AddIgnoredActors(Attached);
			}
		}
	}

	FHitResult Hit;
	const FVector Top(Location.X, Location.Y, Location.Z + 5000.0);
	const FVector Bottom(Location.X, Location.Y, Location.Z - 20000.0);
	if (!World->LineTraceSingleByChannel(Hit, Top, Bottom, ECC_Visibility, Params))
		return;
	const double WantedZ = Hit.ImpactPoint.Z - BodyBottomCm;
	if (FMath::Abs(Location.Z - WantedZ) > 100.0)
		Location.Z = WantedZ;
}

void UScenarioSyncSubsystem::DestroyGhosts()
{
	for (TPair<FString, FGhostSlot>& Pair : Ghosts)
	{
		if (AScenarioGhostActor* Ghost = Pair.Value.Actor.Get())
			Ghost->Destroy();
	}
	Ghosts.Empty();
}

void UScenarioSyncSubsystem::IgnoreGhosts(FCollisionQueryParams& Params) const
{
	for (const TPair<FString, FGhostSlot>& Pair : Ghosts)
	{
		if (const AScenarioGhostActor* Ghost = Pair.Value.Actor.Get())
			Params.AddIgnoredActor(Ghost);
	}
}
