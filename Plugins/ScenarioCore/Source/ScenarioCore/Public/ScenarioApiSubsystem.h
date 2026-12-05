#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "ScenarioTypes.h"
#include "ScenarioApiSubsystem.generated.h"

class FJsonObject;
class FScenarioWebSocketServer;
class UScenarioClockSubsystem;
class UScenarioEntityComponent;

/**
 * Scenario API server (Docs/ScenarioAPI.md, section 3).
 *
 * A WebSocket endpoint inside the generator: clients (the Web gateway, test tools) send
 * JSON commands and receive the clock and entity states at 10 Hz while running (1 Hz
 * otherwise), events, and the scenario document whenever its structure changes.
 * Commands go through the same entity / clock / file functions the in-game panel uses.
 *
 * Runs in Game and PIE worlds, polled on the game thread.
 * Config ([/Script/ScenarioCore.ScenarioApi] in DefaultGame.ini) or command line:
 *   Port=7780            -ScenarioApiPort=7780
 *   OperatorToken=...    -ScenarioApiToken=...   (empty: any client may take any role)
 *                        -ScenarioApiOff          (do not open the port)
 */
UCLASS()
class SCENARIOCORE_API UScenarioApiSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;
	virtual void Deinitialize() override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;

	UFUNCTION(BlueprintPure, Category = "Scenario|API")
	bool IsServerRunning() const;

	UFUNCTION(BlueprintPure, Category = "Scenario|API")
	int32 GetPort() const { return Port; }

	/** Connected WebSocket clients. */
	UFUNCTION(BlueprintPure, Category = "Scenario|API")
	int32 GetClientCount() const;

	/** One-line status for the panel. */
	UFUNCTION(BlueprintPure, Category = "Scenario|API")
	FString GetStatusText() const;

	/** True while the Web gateway (client "SimSpark gateway") is connected. */
	UFUNCTION(BlueprintPure, Category = "Scenario|API")
	bool IsGatewayConnected() const;

private:
	struct FClientInfo
	{
		FString Role;
		FString Name;
		bool bHello = false;
	};

	struct FEntityTrack
	{
		int32 Seq = 0;
		int32 WaypointIndex = 0;
		bool bComplete = false;
		bool bBlocked = false;
		bool bInitialized = false;
	};

	void HandleMessage(int32 ClientId, const FString& Text);
	/** Returns an error text, or empty on success. OutResult may carry an ack payload. */
	FString ExecuteCommand(const FString& Type, const TSharedPtr<FJsonObject>& Body, const FString& Role, TSharedPtr<FJsonObject>& OutResult);

	void SendEnvelope(int32 ClientId, const FString& Type, const TSharedPtr<FJsonObject>& Body, const FString& ReplyId = FString());
	void BroadcastEnvelope(const FString& Type, const TSharedPtr<FJsonObject>& Body);
	void SendError(int32 ClientId, const FString& ReplyId, const FString& Code, const FString& Message);

	TSharedPtr<FJsonObject> MakeClockJson() const;
	TSharedPtr<FJsonObject> MakeEntityJson(const UScenarioEntityComponent* Entity, bool bAdvanceSeq);
	TSharedPtr<FJsonObject> MakeStateBody(bool bAdvanceSeq);
	TSharedPtr<FJsonObject> MakeScenarioJson() const;

	void EmitEvent(const FString& Type, const FString& EntityId, const TSharedPtr<FJsonObject>& Data);
	void DetectEvents();
	/** Routes, start poses and loop flags of all entities; a change means a new scenario doc. */
	FString ComputeScenarioSignature() const;
	bool HasReadyClients() const;

	UScenarioClockSubsystem* GetClock() const;
	UScenarioEntityComponent* FindEntity(const FString& EntityId) const;
	static int32 RoleRank(const FString& Role);

	TSharedPtr<FScenarioWebSocketServer> Server;
	TMap<int32, FClientInfo> ClientInfo;
	TMap<FString, FEntityTrack> Tracks;
	int32 Port = 7780;
	FString OperatorToken;
	double NextStateTime = 0.0;
	double NextSignatureCheck = 0.0;
	double NextViewTime = 0.0;
	FString LastViewText;
	bool bLoggedNoView = false;
	bool bLastViewHadNames = false;
	bool bStartupScenarioDone = false;
	float StartupScenarioWait = 0.f;
	FString LastSignature;
	EScenarioRunState LastRunState = EScenarioRunState::Stopped;
	float LastTimeScale = 1.f;
	int32 NextEventId = 1;
};
