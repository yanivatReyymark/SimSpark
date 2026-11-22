#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "ScenarioTypes.h"
#include "ScenarioSyncSubsystem.generated.h"

class FSocket;
class FInternetAddr;
class UScenarioEntityComponent;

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

	struct FParticipant
	{
		FString Role;
		double LastSeen = 0.0;
	};

	void ReceiveAll();
	void HandleDatagram(const uint8* Data, int32 Size);
	void PublishEntities(double Now);
	void PublishHeartbeat(double Now);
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

	// rates for the status line
	int32 SentCount = 0;
	int32 ReceivedCount = 0;
	double RateWindowStart = 0.0;
	float SentPerSecond = 0.f;
	float ReceivedPerSecond = 0.f;
};
