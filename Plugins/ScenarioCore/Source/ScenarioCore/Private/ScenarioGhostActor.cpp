#include "ScenarioGhostActor.h"

#include "Camera/PlayerCameraManager.h"
#include "Components/BoxComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/TextRenderComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "UObject/ConstructorHelpers.h"

namespace
{
	const FLinearColor ScenarioGhost_Color(0.75f, 0.2f, 1.f);
	const FLinearColor ScenarioGhost_StaleColor(0.45f, 0.45f, 0.5f);
	const FLinearColor ScenarioGhost_BlockedColor(1.f, 0.25f, 0.45f);
	constexpr double ScenarioGhost_BlendSeconds = 0.15;
	constexpr double ScenarioGhost_SnapCm = 300.0; // bigger jumps teleport the visual too
}

AScenarioGhostActor::AScenarioGhostActor()
{
	PrimaryActorTick.bCanEverTick = false; // moved by UScenarioSyncSubsystem
	SetCanBeDamaged(false);

	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	Root->SetMobility(EComponentMobility::Movable);
	RootComponent = Root;

	// collision: blocks queries on all channels (the entity obstacle sweep uses Visibility),
	// no physics, never part of the NavMesh
	Collision = CreateDefaultSubobject<UBoxComponent>(TEXT("Collision"));
	Collision->SetupAttachment(Root);
	Collision->SetMobility(EComponentMobility::Movable);
	Collision->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	Collision->SetCollisionObjectType(ECC_WorldDynamic);
	Collision->SetCollisionResponseToAllChannels(ECR_Block);
	Collision->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
	Collision->SetGenerateOverlapEvents(false);
	Collision->SetCanEverAffectNavigation(false);
	Collision->SetHiddenInGame(true);

	Visual = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Visual"));
	Visual->SetupAttachment(Root);
	Visual->SetMobility(EComponentMobility::Movable);
	Visual->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Visual->SetCanEverAffectNavigation(false);
	Visual->SetCastShadow(false);

	Label = CreateDefaultSubobject<UTextRenderComponent>(TEXT("Label"));
	Label->SetupAttachment(Root);
	Label->SetMobility(EComponentMobility::Movable);
	Label->SetHorizontalAlignment(EHTA_Center);
	Label->SetVerticalAlignment(EVRTA_TextBottom);
	Label->SetWorldSize(70.f);
	Label->SetTextRenderColor(FColor(220, 140, 255));
	Label->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Label->SetCanEverAffectNavigation(false);
	Label->SetCastShadow(false);

	static ConstructorHelpers::FObjectFinder<UStaticMesh> Cube(TEXT("/Engine/BasicShapes/Cube.Cube"));
	CubeMesh = Cube.Object;
}

void AScenarioGhostActor::Init(const FString& InEntityId, const FString& InOwnerId, const FString& InEntityType)
{
	EntityId = InEntityId;
	OwnerId = InOwnerId;
	EntityType = InEntityType;

	if (UMaterialInterface* Base = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial")))
	{
		Material = UMaterialInstanceDynamic::Create(Base, this);
		Material->SetVectorParameterValue(TEXT("Color"), ScenarioGhost_Color);
	}
	SetBody(Body, nullptr, 0.f);
	UpdateLabel();
}

void AScenarioGhostActor::SetBody(const FBox& BodyCm, UStaticMesh* Model, float ModelYawDeg)
{
	if (BodyCm.IsValid)
		Body = BodyCm;
	const FVector Size = Body.GetSize().ComponentMax(FVector(10.0));
	const FVector Center = Body.GetCenter();

	Collision->SetBoxExtent(Size * 0.5, /*bUpdateOverlaps=*/false);
	Collision->SetRelativeLocation(Center);

	bUsingModel = false;
	if (Model)
	{
		// fit the mesh's bounds into the body box (per-axis scale; a 90/270 deg yaw swaps X and Y)
		const FBox MeshBox = Model->GetBoundingBox();
		const FVector MeshSize = MeshBox.GetSize();
		if (MeshSize.X > 1.0 && MeshSize.Y > 1.0 && MeshSize.Z > 1.0)
		{
			const FRotator Yaw(0.0, ModelYawDeg, 0.0);
			const bool bSwap = FMath::Abs(FMath::Sin(FMath::DegreesToRadians(ModelYawDeg))) > 0.7f;
			const FVector WantedLocal = bSwap ? FVector(Size.Y, Size.X, Size.Z) : Size; // in mesh axes
			const FVector Scale(WantedLocal.X / MeshSize.X, WantedLocal.Y / MeshSize.Y, WantedLocal.Z / MeshSize.Z);
			const FVector MeshCenterInBody = Yaw.RotateVector(MeshBox.GetCenter() * Scale);

			Visual->SetStaticMesh(Model);
			Visual->SetRelativeRotation(Yaw);
			Visual->SetRelativeScale3D(Scale);
			VisualBaseOffset = Center - MeshCenterInBody;
			bUsingModel = true;
		}
	}
	if (!bUsingModel)
	{
		Visual->SetStaticMesh(CubeMesh); // engine cube: 100 cm, pivot at the centre
		Visual->SetRelativeRotation(FRotator::ZeroRotator);
		Visual->SetRelativeScale3D(Size / 100.0);
		VisualBaseOffset = Center;
		if (Material)
			Visual->SetMaterial(0, Material);
	}
	Visual->SetRelativeLocation(VisualBaseOffset);
	Label->SetRelativeLocation(FVector(Center.X, Center.Y, Body.Max.Z + 60.0));
}

void AScenarioGhostActor::SetPose(const FVector& Location, const FRotator& Rotation, float DeltaSeconds, bool bNewState)
{
	const double Dt = FMath::Max(0.0, static_cast<double>(DeltaSeconds));
	if (!bHasPose)
	{
		bHasPose = true;
		BlendError = FVector::ZeroVector;
	}
	else
	{
		if (bNewState)
		{
			// the prediction jumped: keep the visual where it was heading, then blend it in
			const FVector Expected = LastLocation + LastVelocity * Dt;
			const FVector Jump = Location - Expected;
			BlendError = Jump.Size() > ScenarioGhost_SnapCm ? FVector::ZeroVector : BlendError - Jump;
		}
		BlendError *= FMath::Exp(-Dt / ScenarioGhost_BlendSeconds);
		if (Dt > 0.0)
			LastVelocity = (Location - LastLocation) / Dt;
	}
	LastLocation = Location;

	SetActorLocationAndRotation(Location, Rotation, /*bSweep=*/false, /*OutSweepHitResult=*/nullptr, ETeleportType::TeleportPhysics);
	Visual->SetRelativeLocation(VisualBaseOffset + Rotation.UnrotateVector(BlendError));

	// label faces the viewer
	if (const UWorld* World = GetWorld())
	{
		if (const APlayerController* PC = World->GetFirstPlayerController())
		{
			if (PC->PlayerCameraManager)
			{
				const FVector ToCamera = PC->PlayerCameraManager->GetCameraLocation() - Label->GetComponentLocation();
				Label->SetWorldRotation(FRotator(0.0, ToCamera.Rotation().Yaw, 0.0));
			}
		}
	}
}

void AScenarioGhostActor::SetStatus(bool bStale, bool bBlocked)
{
	if (bStale == bStaleShown && bBlocked == bBlockedShown)
		return;
	bStaleShown = bStale;
	bBlockedShown = bBlocked;
	if (Material && !bUsingModel)
		Material->SetVectorParameterValue(TEXT("Color"), bStale ? ScenarioGhost_StaleColor : bBlocked ? ScenarioGhost_BlockedColor : ScenarioGhost_Color);
	UpdateLabel();
}

void AScenarioGhostActor::UpdateLabel()
{
	FString Text = EntityId + TEXT("  (") + OwnerId + TEXT(")");
	if (bStaleShown)
		Text += TEXT("  STALE");
	else if (bBlockedShown)
		Text += TEXT("  BLOCKED");
	Label->SetText(FText::FromString(Text));
	Label->SetTextRenderColor(bStaleShown ? FColor(160, 160, 170) : FColor(220, 140, 255));
}
