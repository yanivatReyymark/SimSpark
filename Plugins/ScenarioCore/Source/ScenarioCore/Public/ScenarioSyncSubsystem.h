#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "ScenarioTypes.h"
#include "ScenarioSyncSubsystem.generated.h"

class AScenarioGhostActor;
class FSocket;
struct FCollisionQueryParams;
class FInternetAddr;
class UScenarioEntityComponent;
class UStaticMesh;

/** An entity owned by another participant on the sync bus (Docs/SyncBus.md). */
USTRUCT(BlueprintType)
struct SCENARIOCORE_API FScenarioForeignEntity
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Scenario|Sync") FString EntityId;
	UPROPERTY(BlueprintReadOnly, Category = "Scenario|Sync") FString OwnerId;
	UPROPERTY(BlueprintReadOnly, Category = "Scenario|Sync") FString EntityType;
	/** As last received (not extrapolated). */
	UPROPERTY(BlueprintReadOnly, Category = "Scenario|Sync") double Lat = 0.0;
	UPROPERTY(BlueprintReadOnly, Category = "Scenario|Sync") double Lon = 0.0;
	UPROPERTY(BlueprintReadOnly, Category = "Scenario|Sync") double Alt = 0.0;
	UPROPERTY(BlueprintReadOnly, Category = "Scenario|Sync") float HeadingDeg = 0.f;
	UPROPERTY(BlueprintReadOnly, Category = "Scenario|Sync") float PitchDeg = 0.f;
	UPROPERTY(BlueprintReadOnly, Category = "Scenario|Sync") float RollDeg = 0.f;
	UPROPERTY(BlueprintReadOnly, Category = "Scenario|Sync") float SpeedMps = 0.f;
	/** East, north, up (m/s). */
	UPROPERTY(BlueprintReadOnly, Category = "Scenario|Sync") FVector VelEnu = FVector::ZeroVector;
	/** 0 static, 1 constant velocity (FVW). */
	UPROPERTY(BlueprintReadOnly, Category = "Scenario|Sync") uint8 DrModel = 1;
	UPROPERTY(BlueprintReadOnly, Category = "Scenario|Sync") bool bBlocked = false;
	/** No update for 5 s. */
	UPROPERTY(BlueprintReadOnly, Category = "Scenario|Sync") bool bStale = false;
	/** Sender's simulation time of the state. */
	UPROPERTY(BlueprintReadOnly, Category = "Scenario|Sync") double SimTime = 0.0;
	/** Body box from EntityInfo (true) or the default for the entity type (false). */
	UPROPERTY(BlueprintReadOnly, Category = "Scenario|Sync") bool bHasBody = false;
	/** Body box in the travel frame relative to the reported position (m: X forward, Y right, Z up). */
	UPROPERTY(BlueprintReadOnly, Category = "Scenario|Sync") FVector BodyMinM = FVector(-2.25, -0.95, -0.5);
	UPROPERTY(BlueprintReadOnly, Category = "Scenario|Sync") FVector BodyMaxM = FVector(2.25, 0.95, 1.0);
	/** Model hint from the sender (asset path or name), may be empty. */
	UPROPERTY(BlueprintReadOnly, Category = "Scenario|Sync") FString Model;

	uint32 EntitySeq = 0;
	/** FPlatformTime::Seconds() at reception. */
	double ReceivedAt = 0.0;
};

/**
 * Sync bus participant (Docs/SyncBus.md, step 4.1).
 *
 * UDP multicast on the LAN: publishes the state of every ScenarioEntity of this world with the
 * dead-reckoning send rules (0.3 m / 2 deg / 1 s, every step when a foreign entity is within
 * 25 m), a heartbeat, and - as clock master - the clock; receives the entities of the other
 * participants and extrapolates them to "now".
 *
 * Config ([/Script/ScenarioCore.ScenarioSync] in DefaultGame.ini) or command line:
 *   Enabled=True             -SyncOff
 *   ParticipantId=           -SyncId=<id>      (empty: generator-<computer>-<pid>)
 *   Role=generator
 *   ClockMaster=True         -SyncClockMaster=0|1
 *   Group=239.192.77.1       -SyncGroup=
 *   Port=7781                -SyncPort=
 *   Ghosts=True              -SyncNoGhosts     (step 4.2: local stand-ins with collision)
 *   UseSenderModels=True     load the sender's mesh path when this project has it
 *   SnapGhostsToGround=True  ground entities off the local terrain by > 1 m are put on it
 *   +GhostMesh=GroundVehicle,/Game/Path/SM_Car.SM_Car,0   (type, mesh, yaw deg) - overrides
 */
UCLASS()
class SCENARIOCORE_API UScenarioSyncSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;
	virtual void Deinitialize() override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;

	UFUNCTION(BlueprintPure, Category = "Scenario|Sync")
	bool IsActive() const { return Socket != nullptr; }

	UFUNCTION(BlueprintPure, Category = "Scenario|Sync")
	FString GetParticipantId() const { return ParticipantId; }

	/** Foreign entities as last received (use GetForeignWorldLocation for the extrapolated position). */
	UFUNCTION(BlueprintPure, Category = "Scenario|Sync")
	TArray<FScenarioForeignEntity> GetForeignEntities() const;

	/** Dead-reckoned world position of a foreign entity, now. False without a georeference. */
	bool GetForeignWorldLocation(const FScenarioForeignEntity& Entity, FVector& OutWorld) const;

	/** Dead-reckoned lat / lon / alt of a foreign entity, now. */
	bool GetForeignGeo(const FScenarioForeignEntity& Entity, double& OutLat, double& OutLon, double& OutAlt) const;

	/** Other participants heard within the last 5 s. */
	UFUNCTION(BlueprintPure, Category = "Scenario|Sync")
	int32 GetParticipantCount() const;

	UFUNCTION(BlueprintPure, Category = "Scenario|Sync")
	FString GetStatusText() const;

	/** Adds every ghost to the ignore list (ground probes, cursor picking). */
	void IgnoreGhosts(FCollisionQueryParams& Params) const;

	UFUNCTION(BlueprintPure, Category = "Scenario|Sync")
	int32 GetGhostCount() const { return Ghosts.Num(); }

	/** Default body (m) for an entity type when no EntityInfo arrived. */
	static void DefaultBodyForType(const FString& EntityType, FVector& OutMinM, FVector& OutMaxM);

private:
	struct FSentState
	{
		FVector Location = FVector::ZeroVector; // world cm
		FVector Velocity = FVector::ZeroVector; // world cm/s
		float HeadingDeg = 0.f;
		bool bMoving = false;
		double At = -1.0;
		uint32 Seq = 0;
	};

	struct FForeignInfo
	{
		FString EntityType;
		FString Model;
		FVector MinM = FVector::ZeroVector;
		FVector MaxM = FVector::ZeroVector;
		uint32 Version = 0;
	};

	struct FGhostSlot
	{
		TWeakObjectPtr<AScenarioGhostActor> Actor;
		uint32 BodyVersion = MAX_uint32;
		uint32 LastEntitySeq = 0;
	};

	struct FGhostMeshRule
	{
		FString EntityType;
		FString MeshPath;
		float YawDeg = 0.f;
	};

	struct FParticipant
	{
		FString Role;
		double LastSeen = 0.0;
	};

	void ReceiveAll();
	void HandleDatagram(const uint8* Data, int32 Size);
	void PublishEntities(double Now);
	void PublishHeartbeat(double Now);
	void PublishInfo(double Now);
	void UpdateGhosts(float DeltaTime);
	void DestroyGhosts();
	void SnapGhostToGround(FVector& Location, double BodyBottomCm) const;
	UStaticMesh* ResolveGhostMesh(const FScenarioForeignEntity& Entity, float& OutYawDeg);
	void PublishClock(double Now, bool bForce);
	void Expire(double Now);
	bool ForeignWithin(const FVector& World, double RadiusCm, double Now) const;

	void BeginMessage(TArray<uint8>& Out, uint8 Type) ;
	void Send(const TArray<uint8>& Data);

	FSocket* Socket = nullptr;
	TSharedPtr<FInternetAddr> GroupAddr;
	FString ParticipantId;
	FString Role = TEXT("generator");
	FString GroupText = TEXT("239.192.77.1");
	int32 Port = 7781;
	bool bClockMaster = true;

	uint32 Seq = 0;
	double LastHeartbeat = 0.0;
	double LastClock = 0.0;
	EScenarioRunState LastClockState = EScenarioRunState::Stopped;
	float LastTimeScale = 1.f;

	TMap<FString, FSentState> Sent;                 // by own entity id
	TMap<FString, FScenarioForeignEntity> Foreign;  // by "owner/entity"
	TMap<FString, FParticipant> Participants;       // by participant id
	TMap<FString, FForeignInfo> Infos;              // by "owner/entity"
	TMap<FString, FGhostSlot> Ghosts;               // by "owner/entity"
	/** Mesh path -> mesh; null marks a path that did not load (not retried). */
	UPROPERTY() TMap<FString, TObjectPtr<UStaticMesh>> MeshCache;
	TArray<FGhostMeshRule> GhostMeshRules;
	bool bGhosts = true;
	bool bUseSenderModels = true;
	bool bSnapGhostsToGround = true;
	double LastInfo = -100.0;

	// rates for the status line
	int32 SentCount = 0;
	int32 ReceivedCount = 0;
	double RateWindowStart = 0.0;
	float SentPerSecond = 0.f;
	float ReceivedPerSecond = 0.f;
};
