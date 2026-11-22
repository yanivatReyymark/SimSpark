#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "ScenarioGhostActor.generated.h"

class UBoxComponent;
class UMaterialInstanceDynamic;
class UStaticMesh;
class UStaticMeshComponent;
class UTextRenderComponent;

/**
 * Local stand-in for an entity owned by another simulator on the sync bus (step 4.2).
 *
 * Spawned and moved by UScenarioSyncSubsystem. It has a collision box the size of the remote
 * body (blocks queries on every channel, so the obstacle sweep of the local entities sees it),
 * a visual (a mesh fitted into the box, or a translucent box) and a name label.
 *
 * The collision box sits at the dead-reckoned position. When a new state arrives and the
 * prediction jumps, only the visual is blended to the new position (about 0.15 s), so what the
 * sensors and the obstacle sweep see is never behind the best estimate.
 */
UCLASS(NotPlaceable, Transient)
class SCENARIOCORE_API AScenarioGhostActor : public AActor
{
	GENERATED_BODY()

public:
	AScenarioGhostActor();

	void Init(const FString& InEntityId, const FString& InOwnerId, const FString& InEntityType);

	/** Body box in the travel frame relative to the reported position (cm, X forward, Y right, Z up).
	 *  Model: optional static mesh fitted into the box (YawDeg turns the mesh's forward to X). */
	void SetBody(const FBox& BodyCm, UStaticMesh* Model, float ModelYawDeg);

	/** Dead-reckoned pose, every frame. bNewState: a state message arrived since the last call. */
	void SetPose(const FVector& Location, const FRotator& Rotation, float DeltaSeconds, bool bNewState);

	void SetStatus(bool bStale, bool bBlocked);

	FString GetEntityId() const { return EntityId; }
	FString GetOwnerParticipant() const { return OwnerId; }

	/** "UUT_01 @ uut-test" - used as the obstacle name in Blocked events. */
	FString GetDisplayName() const { return EntityId + TEXT(" @ ") + OwnerId; }

private:
	void UpdateLabel();

	UPROPERTY() TObjectPtr<USceneComponent> Root;
	UPROPERTY() TObjectPtr<UBoxComponent> Collision;
	UPROPERTY() TObjectPtr<UStaticMeshComponent> Visual;
	UPROPERTY() TObjectPtr<UTextRenderComponent> Label;
	UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> Material;
	UPROPERTY() TObjectPtr<UStaticMesh> CubeMesh;

	FString EntityId;
	FString OwnerId;
	FString EntityType;
	FBox Body = FBox(FVector(-225.0, -95.0, -50.0), FVector(225.0, 95.0, 100.0));
	FVector VisualBaseOffset = FVector::ZeroVector; // visual relative location without the blend error
	bool bUsingModel = false;

	bool bHasPose = false;
	FVector LastLocation = FVector::ZeroVector;
	FVector LastVelocity = FVector::ZeroVector;
	FVector BlendError = FVector::ZeroVector; // world cm, visual = true + error, decays to 0
	bool bStaleShown = false;
	bool bBlockedShown = false;
};
