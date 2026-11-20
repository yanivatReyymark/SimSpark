#include "ScenarioControlActor.h"

#include "Blueprint/UserWidget.h"
#include "CoreGlobals.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Math/RotationMatrix.h"
#include "DrawDebugHelpers.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "InputCoreTypes.h"
#include "Kismet/GameplayStatics.h"
#include "ScenarioClockSubsystem.h"
#include "ScenarioEntityComponent.h"
#include "ScenarioPanelWidget.h"

AScenarioControlActor::AScenarioControlActor()
{
	PrimaryActorTick.bCanEverTick = true;
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetActorEnableCollision(false);
}

UScenarioClockSubsystem* AScenarioControlActor::GetClock() const
{
	const UWorld* World = GetWorld();
	return World ? World->GetSubsystem<UScenarioClockSubsystem>() : nullptr;
}

void AScenarioControlActor::BeginPlay()
{
	Super::BeginPlay();

	InitMarkerAssets();

	APlayerController* PC = UGameplayStatics::GetPlayerController(GetWorld(), 0);
	if (!PC)
		return;

	Panel = CreateWidget<UScenarioPanelWidget>(PC, UScenarioPanelWidget::StaticClass());
	if (Panel)
	{
		Panel->InitPanel(this);
		Panel->AddToViewport(/*ZOrder=*/20);
	}

	// cursor visible, clicks on the panel go to the UI, clicks on the world go to the game
	PC->bShowMouseCursor = true;
	FInputModeGameAndUI InputMode;
	InputMode.SetHideCursorDuringCapture(false);
	InputMode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
	PC->SetInputMode(InputMode);
}

void AScenarioControlActor::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	if (!bLoggedTick)
	{
		bLoggedTick = true;
		UE_LOG(LogTemp, Log, TEXT("ScenarioControlActor: actor tick is running"));
	}
	UpdateFrame();
}

void AScenarioControlActor::UpdateFrame()
{
	if (LastUpdateFrame == GFrameCounter)
		return;
	LastUpdateFrame = GFrameCounter;

	// entities register on their own BeginPlay; pick the first one once available
	if (!Selected.IsValid())
	{
		if (UScenarioClockSubsystem* Clock = GetClock())
		{
			const TArray<UScenarioEntityComponent*> Entities = Clock->GetEntities();
			if (Entities.Num() > 0)
				Selected = Entities[0];
		}
	}

	if (APlayerController* PC = UGameplayStatics::GetPlayerController(GetWorld(), 0))
		HandleRouteClick(PC);

	if (bDrawRoutes)
		DrawRoutes();
}

void AScenarioControlActor::SelectNextEntity()
{
	UScenarioClockSubsystem* Clock = GetClock();
	if (!Clock)
		return;

	const TArray<UScenarioEntityComponent*> Entities = Clock->GetEntities();
	if (Entities.Num() == 0)
	{
		Selected.Reset();
		return;
	}

	const int32 Current = Entities.IndexOfByKey(Selected.Get());
	Selected = Entities[(Current + 1) % Entities.Num()];
}

void AScenarioControlActor::SetRouteEditMode(bool bEnable)
{
	bRouteEditMode = bEnable;
}

void AScenarioControlActor::HandleRouteClick(APlayerController* PC)
{
	UScenarioEntityComponent* Entity = Selected.Get();
	if (!bRouteEditMode || !Entity)
		return;

	// clicks over the panel are consumed by the UI and never reach the player input
	if (!PC->WasInputKeyJustPressed(EKeys::LeftMouseButton))
		return;

	FHitResult Hit;
	if (PC->GetHitResultUnderCursor(ECC_Visibility, /*bTraceComplex=*/false, Hit))
		Entity->AddWaypointWorld(Hit.ImpactPoint);
}

void AScenarioControlActor::FocusOnSelected()
{
	const UScenarioEntityComponent* Entity = Selected.Get();
	APlayerController* PC = UGameplayStatics::GetPlayerController(GetWorld(), 0);
	if (!Entity || !Entity->GetOwner() || !PC)
		return;

	const FVector Target = Entity->GetOwner()->GetActorLocation();
	const FVector Eye = Target + FVector(-2500.0, 0.0, 1500.0);

	if (APawn* Pawn = PC->GetPawn())
		Pawn->SetActorLocation(Eye, /*bSweep=*/false, /*OutSweepHitResult=*/nullptr, ETeleportType::TeleportPhysics);
	PC->SetControlRotation((Target - Eye).Rotation());
}

void AScenarioControlActor::InitMarkerAssets()
{
	SphereMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	CylinderMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));

	UMaterialInterface* Base = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
	if (Base)
	{
		const auto MakeMat = [this, Base](const FLinearColor& Color)
		{
			UMaterialInstanceDynamic* Mat = UMaterialInstanceDynamic::Create(Base, this);
			Mat->SetVectorParameterValue(TEXT("Color"), Color);
			return Mat;
		};
		RouteMaterial = MakeMat(FLinearColor(1.f, 0.45f, 0.f));
		OtherRouteMaterial = MakeMat(FLinearColor(0.2f, 0.4f, 1.f));
		TargetMaterial = MakeMat(FLinearColor(0.f, 1.f, 0.2f));
	}

	UE_LOG(LogTemp, Log, TEXT("ScenarioControlActor: marker assets sphere=%d cylinder=%d material=%d"),
		SphereMesh != nullptr, CylinderMesh != nullptr, Base != nullptr);
}

void AScenarioControlActor::PlaceMarker(UStaticMesh* Mesh, UMaterialInstanceDynamic* Material, const FVector& Location, const FRotator& Rotation, const FVector& Scale)
{
	if (!Mesh)
		return;

	UStaticMeshComponent* Marker = nullptr;
	if (MarkersUsed < MarkerPool.Num())
	{
		Marker = MarkerPool[MarkersUsed];
	}
	else
	{
		Marker = NewObject<UStaticMeshComponent>(this);
		Marker->SetMobility(EComponentMobility::Movable);
		Marker->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Marker->SetCastShadow(false);
		Marker->SetupAttachment(RootComponent);
		Marker->RegisterComponent();
		MarkerPool.Add(Marker);
	}
	++MarkersUsed;

	if (Marker->GetStaticMesh() != Mesh)
		Marker->SetStaticMesh(Mesh);
	if (Material && Marker->GetMaterial(0) != Material)
		Marker->SetMaterial(0, Material);
	Marker->SetWorldLocationAndRotation(Location, Rotation);
	Marker->SetWorldScale3D(Scale);
	Marker->SetVisibility(true);
}

void AScenarioControlActor::PlaceSegment(const FVector& From, const FVector& To, UMaterialInstanceDynamic* Material, float Diameter)
{
	const FVector Delta = To - From;
	const double Length = Delta.Size();
	if (Length < 1.0)
		return;

	// engine cylinder: 100 cm tall along Z, 100 cm diameter, pivot at centre
	const FRotator Rotation = FRotationMatrix::MakeFromZ(Delta / Length).Rotator();
	PlaceMarker(CylinderMesh, Material, (From + To) * 0.5, Rotation, FVector(Diameter / 100.0, Diameter / 100.0, Length / 100.0));
}

void AScenarioControlActor::DrawRoutes()
{
	UScenarioClockSubsystem* Clock = GetClock();
	MarkersUsed = 0;

	if (Clock)
	{
		const FVector Lift(0.0, 0.0, 80.0);
		int32 PointCount = 0;

		for (const UScenarioEntityComponent* Entity : Clock->GetEntities())
		{
			const bool bIsSelected = (Entity == Selected.Get());
			UMaterialInstanceDynamic* Mat = bIsSelected ? RouteMaterial.Get() : OtherRouteMaterial.Get();
			const FScenarioEntityState State = Entity->GetEntityState();

			FVector Prev = FVector::ZeroVector;
			bool bHavePrev = false;
			for (int32 Index = 0; Index < Entity->Route.Num(); ++Index)
			{
				FVector Point;
				if (!Entity->GetWaypointWorld(Index, Point))
					continue;
				++PointCount;

				const bool bIsTarget = (Index == State.WaypointIndex) && !State.bRouteComplete;
				const double Size = bIsTarget ? 1.6 : 1.0; // metres
				PlaceMarker(SphereMesh, bIsTarget ? TargetMaterial.Get() : Mat, Point + Lift, FRotator::ZeroRotator, FVector(Size));
				if (bHavePrev)
					PlaceSegment(Prev + Lift, Point + Lift, Mat, 25.f);

				Prev = Point;
				bHavePrev = true;
			}

			// closing segment for looping routes
			FVector First;
			if (Entity->bLoopRoute && Entity->Route.Num() > 2 && bHavePrev && Entity->GetWaypointWorld(0, First))
				PlaceSegment(Prev + Lift, First + Lift, Mat, 15.f);

			// entity -> current target
			FVector Target;
			if (!State.bRouteComplete && Entity->GetOwner() && Entity->GetWaypointWorld(State.WaypointIndex, Target))
				PlaceSegment(Entity->GetOwner()->GetActorLocation() + Lift, Target + Lift, TargetMaterial.Get(), 12.f);
		}

		if (!bLoggedDraw && PointCount > 0)
		{
			bLoggedDraw = true;
			UE_LOG(LogTemp, Log, TEXT("ScenarioControlActor: drawing routes, %d waypoint(s), %d marker(s)"), PointCount, MarkersUsed);
		}
	}

	// hide markers not used this frame
	for (int32 Index = MarkersUsed; Index < MarkerPool.Num(); ++Index)
	{
		if (MarkerPool[Index])
			MarkerPool[Index]->SetVisibility(false);
	}
}
