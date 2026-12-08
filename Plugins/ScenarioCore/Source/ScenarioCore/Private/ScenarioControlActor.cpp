#include "ScenarioControlActor.h"

#include "Blueprint/UserWidget.h"
#include "CoreGlobals.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Math/RotationMatrix.h"
#include "DrawDebugHelpers.h"
#include "Engine/Engine.h"
#include "Components/TextRenderComponent.h"
#include "Components/MeshComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "EngineUtils.h"
#include "ScenarioGhostActor.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "RealscapeGeoLibrary.h"
#include "Blueprint/WidgetBlueprintLibrary.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "InputCoreTypes.h"
#include "Kismet/GameplayStatics.h"
#include "ScenarioClockSubsystem.h"
#include "ScenarioEntityComponent.h"
#include "ScenarioPanelWidget.h"
#include "ScenarioSyncSubsystem.h"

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
	UpdateLabels();
}

// ---------------------------------------------------------------------------
// Entity names on screen: a text above each entity, turned to the camera and sized by distance so
// it reads the same near and far. Ghosts (entities of other simulators) are labelled too.

namespace
{
	/**
	 * Where an entity's name goes: 30 cm above the top of its own visible meshes (each up to 8 m
	 * across). The whole-actor bounds can include large helpers, which put the name far above it.
	 */
	FVector ScenarioLabelAnchor(const AActor* Actor)
	{
		const FVector Base = Actor->GetActorLocation();
		double Top = -DBL_MAX;
		// the entity's own meshes (vehicle, person, drone), not helpers such as route lines or sensor shapes
		Actor->ForEachComponent<UMeshComponent>(/*bIncludeFromChildActors=*/true, [&Top](const UMeshComponent* Mesh)
		{
			if (!Mesh || !Mesh->IsRegistered() || !Mesh->IsVisible() || Mesh->bHiddenInGame)
				return;
			const FBoxSphereBounds& B = Mesh->Bounds;
			if (B.BoxExtent.GetMax() > 800.0)
				return;
			Top = FMath::Max(Top, B.Origin.Z + B.BoxExtent.Z);
		});
		if (Top == -DBL_MAX || Top < Base.Z - 300.0)
			Top = Base.Z + 180.0;
		Top = FMath::Min(Top, Base.Z + 500.0);
		return FVector(Base.X, Base.Y, Top + 30.0);
	}
}

void AScenarioControlActor::UpdateLabels()
{
	UWorld* World = GetWorld();
	APlayerController* PC = World ? UGameplayStatics::GetPlayerController(World, 0) : nullptr;
	APlayerCameraManager* Camera = PC ? PC->PlayerCameraManager : nullptr;

	// who should have a label, and its text
	// in stream mode the web draws the names over the picture itself (see MakeViewJson)
	TMap<AActor*, FString> Wanted;
	if (bShowEntityLabels && Camera && !bStreamMode)
	{
		if (UScenarioClockSubsystem* Clock = GetClock())
		{
			for (UScenarioEntityComponent* Entity : Clock->GetEntities())
			{
				if (Entity && Entity->GetOwner())
					Wanted.Add(Entity->GetOwner(), Entity->GetResolvedEntityId());
			}
		}
		for (TActorIterator<AScenarioGhostActor> It(World); It; ++It)
			Wanted.Add(*It, It->GetEntityId());
	}

	// drop labels of entities that are gone
	for (auto It = Labels.CreateIterator(); It; ++It)
	{
		AActor* Target = It->Key.Get();
		if (!Target || !Wanted.Contains(Target))
		{
			if (It->Value)
				It->Value->DestroyComponent();
			It.RemoveCurrent();
		}
	}
	if (Wanted.Num() == 0)
		return;

	const FVector CamLoc = Camera->GetCameraLocation();
	const float Fov = FMath::Clamp(Camera->GetFOVAngle(), 5.f, 170.f);
	int32 ViewW = 0, ViewH = 0;
	PC->GetViewportSize(ViewW, ViewH);
	const float ViewHeight = FMath::Max(ViewH, 200);
	// horizontal FOV -> world size of one pixel at 1 cm, from the viewport's aspect
	const float Aspect = ViewW > 0 ? float(ViewW) / ViewHeight : 16.f / 9.f;
	const float TanHalfV = FMath::Tan(FMath::DegreesToRadians(Fov * 0.5f)) / Aspect;

	for (const TPair<AActor*, FString>& Pair : Wanted)
	{
		AActor* Target = Pair.Key;
		TObjectPtr<UTextRenderComponent>& Label = Labels.FindOrAdd(Target);
		if (!Label)
		{
			Label = NewObject<UTextRenderComponent>(this);
			Label->SetMobility(EComponentMobility::Movable);
			Label->SetHorizontalAlignment(EHTA_Center);
			Label->SetVerticalAlignment(EVRTA_TextBottom);
			Label->SetTextRenderColor(FColor::White);
			Label->SetCastShadow(false);
			Label->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Label->SetupAttachment(GetRootComponent());
			Label->RegisterComponent();
		}
		Label->SetText(FText::FromString(Pair.Value));

		const FVector At = ScenarioLabelAnchor(Target);
		const float Distance = FVector::Dist(CamLoc, At);
		Label->SetWorldLocation(At);
		Label->SetWorldRotation((CamLoc - At).Rotation());
		Label->SetWorldSize(FMath::Clamp(2.f * Distance * TanHalfV * LabelHeightPx / ViewHeight, 20.f, 5000.f));
	}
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
		HandleRouteInput(PC);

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

void AScenarioControlActor::SelectEntity(UScenarioEntityComponent* Entity)
{
	if (Entity)
		Selected = Entity;
}

void AScenarioControlActor::SetNavMeshVisible(bool bVisible)
{
	if (bVisible == bNavMeshVisible)
		return;

	// the "show Navigation" console command toggles the flag on the local viewport
	if (APlayerController* PC = UGameplayStatics::GetPlayerController(GetWorld(), 0))
	{
		PC->ConsoleCommand(TEXT("show Navigation"), /*bWriteToLog=*/false);
		bNavMeshVisible = bVisible;
	}
}

void AScenarioControlActor::SetRouteEditMode(bool bEnable)
{
	bRouteEditMode = bEnable;
}

TSharedPtr<FJsonObject> AScenarioControlActor::MakeViewJson() const
{
	UWorld* World = GetWorld();
	APlayerController* PC = World ? UGameplayStatics::GetPlayerController(World, 0) : nullptr;
	APlayerCameraManager* Camera = PC ? PC->PlayerCameraManager : nullptr;
	int32 ViewW = 0, ViewH = 0;
	if (!Camera)
		return nullptr;
	PC->GetViewportSize(ViewW, ViewH);
	if (ViewW <= 0 || ViewH <= 0)
		return nullptr;

	auto GeoJson = [this](const FVector& WorldPoint) -> TSharedPtr<FJsonObject>
	{
		double Lat, Lon, Alt;
		if (!URealscapeGeoLibrary::WorldToGeo(this, WorldPoint, Lat, Lon, Alt))
			return nullptr;
		TSharedPtr<FJsonObject> G = MakeShared<FJsonObject>();
		G->SetNumberField(TEXT("lat"), Lat);
		G->SetNumberField(TEXT("lon"), Lon);
		G->SetNumberField(TEXT("alt"), Alt);
		return G;
	};

	const FVector CamLoc = Camera->GetCameraLocation();
	TSharedPtr<FJsonObject> CamGeo = GeoJson(CamLoc);
	if (!CamGeo.IsValid())
		return nullptr;

	TSharedPtr<FJsonObject> View = MakeShared<FJsonObject>();
	View->SetObjectField(TEXT("cam"), CamGeo);
	View->SetNumberField(TEXT("viewW"), ViewW);
	View->SetNumberField(TEXT("viewH"), ViewH);
	View->SetNumberField(TEXT("hfovDeg"), Camera->GetFOVAngle());

	// footprint: rays through the viewport corners, to the terrain; a ray above the horizon (or that
	// misses) ends 2 km out, at the camera's ground level
	FCollisionQueryParams Params(SCENE_QUERY_STAT(ScenarioViewFootprint), /*bTraceComplex=*/false, this);
	if (APawn* Pawn = PC->GetPawn())
		Params.AddIgnoredActor(Pawn);
	const double MaxDist = 200000.0; // cm
	const FVector2D Corners[4] = { { 0.0, double(ViewH) }, { double(ViewW), double(ViewH) }, { double(ViewW), 0.0 }, { 0.0, 0.0 } };
	FVector Ground[4];
	double GroundZ = CamLoc.Z - 2000.0;
	{
		FHitResult Down;
		if (World->LineTraceSingleByChannel(Down, CamLoc, CamLoc - FVector(0, 0, 1000000.0), ECC_Visibility, Params))
			GroundZ = Down.ImpactPoint.Z;
	}
	TArray<TSharedPtr<FJsonValue>> Footprint;
	for (int32 i = 0; i < 4; ++i)
	{
		FVector Origin, Dir;
		if (!PC->DeprojectScreenPositionToWorld(Corners[i].X, Corners[i].Y, Origin, Dir))
		{
			Footprint.Reset();
			break;
		}
		FHitResult Hit;
		if (World->LineTraceSingleByChannel(Hit, Origin, Origin + Dir * MaxDist, ECC_Visibility, Params))
			Ground[i] = Hit.ImpactPoint;
		else
		{
			FVector Flat(Dir.X, Dir.Y, 0.0);
			if (!Flat.Normalize())
				Flat = FVector(1, 0, 0);
			Ground[i] = FVector(Origin.X, Origin.Y, GroundZ) + Flat * MaxDist;
		}
		if (const TSharedPtr<FJsonObject> G = GeoJson(Ground[i]))
			Footprint.Add(MakeShared<FJsonValueObject>(G));
	}
	if (Footprint.Num() == 4)
		View->SetArrayField(TEXT("footprint"), Footprint);

	// names: above each entity (local and ghosts), where it is on screen
	TArray<TPair<AActor*, FString>> Targets;
	if (const UScenarioClockSubsystem* Clock = GetClock())
		for (UScenarioEntityComponent* Entity : Clock->GetEntities())
			if (Entity && Entity->GetOwner())
				Targets.Emplace(Entity->GetOwner(), Entity->GetResolvedEntityId());
	for (TActorIterator<AScenarioGhostActor> It(World); It; ++It)
		Targets.Emplace(*It, It->GetEntityId());

	TArray<TSharedPtr<FJsonValue>> LabelsJson;
	const FVector Forward = Camera->GetCameraRotation().Vector();
	for (const TPair<AActor*, FString>& Target : Targets)
	{
		const FVector At = ScenarioLabelAnchor(Target.Key);
		if (FVector::DotProduct(At - CamLoc, Forward) <= 0.0)
			continue; // behind the camera
		FVector2D Screen;
		if (!PC->ProjectWorldLocationToScreen(At, Screen, /*bPlayerViewportRelative=*/true))
			continue;
		if (Screen.X < 0 || Screen.Y < 0 || Screen.X > ViewW || Screen.Y > ViewH)
			continue;
		TSharedPtr<FJsonObject> L = MakeShared<FJsonObject>();
		L->SetStringField(TEXT("id"), Target.Value);
		L->SetNumberField(TEXT("x"), FMath::RoundToDouble(Screen.X / ViewW * 10000.0) / 10000.0);
		L->SetNumberField(TEXT("y"), FMath::RoundToDouble(Screen.Y / ViewH * 10000.0) / 10000.0);
		L->SetNumberField(TEXT("dist"), FMath::RoundToDouble(FVector::Dist(CamLoc, At) / 100.0));
		LabelsJson.Add(MakeShared<FJsonValueObject>(L));
	}
	View->SetArrayField(TEXT("labels"), LabelsJson);
	View->SetNumberField(TEXT("entities"), Targets.Num());
	return View;
}

namespace
{
	// markers are drawn this far above the ground point (see DrawRoutes)
	const FVector ScenarioMarkerLift(0.0, 0.0, 80.0);
}

bool AScenarioControlActor::PickWaypoint(APlayerController* PC, UScenarioEntityComponent*& OutEntity, int32& OutIndex) const
{
	OutEntity = nullptr;
	OutIndex = INDEX_NONE;

	const UScenarioClockSubsystem* Clock = GetClock();
	float MouseX, MouseY;
	if (!Clock || !PC->GetMousePosition(MouseX, MouseY))
		return false;

	const FVector2D Mouse(MouseX, MouseY);
	double BestDistSq = FMath::Square(static_cast<double>(WaypointPickRadiusPx));
	for (UScenarioEntityComponent* Entity : Clock->GetEntities())
	{
		for (int32 Index = 0; Index < Entity->Route.Num(); ++Index)
		{
			FVector Point;
			FVector2D Screen;
			if (!Entity->GetWaypointWorld(Index, Point) || !PC->ProjectWorldLocationToScreen(Point + ScenarioMarkerLift, Screen))
				continue;

			// the selected entity wins ties (its markers are drawn on top of overlapping routes)
			const double DistSq = FVector2D::DistSquared(Screen, Mouse) - (Entity == Selected.Get() ? 1.0 : 0.0);
			if (DistSq < BestDistSq)
			{
				BestDistSq = DistSq;
				OutEntity = Entity;
				OutIndex = Index;
			}
		}
	}
	return OutEntity != nullptr;
}

bool AScenarioControlActor::TraceTerrainUnderCursor(APlayerController* PC, FVector& OutPoint) const
{
	FVector Origin, Direction;
	if (!PC->DeprojectMousePositionToWorld(Origin, Direction))
		return false;

	FCollisionQueryParams Params(SCENE_QUERY_STAT(ScenarioWaypointDrag), /*bTraceComplex=*/true, this);
	if (APawn* Pawn = PC->GetPawn())
		Params.AddIgnoredActor(Pawn);
	if (const UScenarioClockSubsystem* Clock = GetClock())
	{
		for (const UScenarioEntityComponent* Entity : Clock->GetEntities())
		{
			if (AActor* EntityOwner = Entity->GetOwner())
			{
				Params.AddIgnoredActor(EntityOwner);
				TArray<AActor*> Attached;
				EntityOwner->GetAttachedActors(Attached, /*bResetArray=*/true, /*bRecursivelyIncludeAttachedActors=*/true);
				Params.AddIgnoredActors(Attached);
			}
		}
	}

	if (const UScenarioSyncSubsystem* Sync = GetWorld()->GetSubsystem<UScenarioSyncSubsystem>())
		Sync->IgnoreGhosts(Params);

	FHitResult Hit;
	if (!GetWorld()->LineTraceSingleByChannel(Hit, Origin, Origin + Direction * 10000000.0, ECC_Visibility, Params))
		return false;
	OutPoint = Hit.ImpactPoint;
	return true;
}

void AScenarioControlActor::EndDrag(APlayerController* PC)
{
	if (UScenarioEntityComponent* Entity = DragEntity.Get())
		Entity->InvalidateRoutePath(); // plan once with the final position
	DragEntity.Reset();
	DragIndex = INDEX_NONE;
	if (PC)
		PC->ResetIgnoreLookInput();
}

void AScenarioControlActor::HandleRouteInput(APlayerController* PC)
{
	// ---- dragging: follow the mouse until the left button is released
	if (DragIndex != INDEX_NONE)
	{
		UScenarioEntityComponent* Entity = DragEntity.Get();
		if (!Entity || !Entity->Route.IsValidIndex(DragIndex) || !PC->IsInputKeyDown(EKeys::LeftMouseButton))
		{
			EndDrag(PC);
		}
		else
		{
			FVector Point;
			if (TraceTerrainUnderCursor(PC, Point))
				Entity->SetWaypointWorld(DragIndex, Point, /*bReplan=*/false);
			HoverEntity = Entity;
			HoverIndex = DragIndex;
			return;
		}
	}

	// ---- hover
	UScenarioEntityComponent* Hovered = nullptr;
	int32 HoveredIndex = INDEX_NONE;
	PickWaypoint(PC, Hovered, HoveredIndex);
	HoverEntity = Hovered;
	HoverIndex = HoveredIndex;

	// clicks over the panel are consumed by the UI and never reach the player input
	if (Hovered && PC->WasInputKeyJustPressed(EKeys::LeftMouseButton))
	{
		// grab an existing point (any entity's; grabbing selects that entity)
		Selected = Hovered;
		DragEntity = Hovered;
		DragIndex = HoveredIndex;
		PC->SetIgnoreLookInput(true); // dragging must not turn the camera
		return;
	}

	if (Hovered && PC->WasInputKeyJustPressed(EKeys::RightMouseButton))
	{
		Selected = Hovered;
		if (Panel)
			Panel->OpenWaypointEditor(Hovered, HoveredIndex);
		return;
	}

	// add a new point on the terrain (route edit mode only)
	UScenarioEntityComponent* Entity = Selected.Get();
	if (bRouteEditMode && Entity && !Hovered && PC->WasInputKeyJustPressed(EKeys::LeftMouseButton))
	{
		FVector Point;
		if (TraceTerrainUnderCursor(PC, Point))
			Entity->AddWaypointWorld(Point);
	}
}

bool AScenarioControlActor::GetHoveredWaypoint(UScenarioEntityComponent*& OutEntity, int32& OutIndex) const
{
	OutEntity = HoverEntity.Get();
	OutIndex = HoverIndex;
	return OutEntity && OutEntity->Route.IsValidIndex(OutIndex);
}

void AScenarioControlActor::EndPlay(const EEndPlayReason::Type Reason)
{
	SetStreamMode(false); // the editor keeps GEngine: give its on-screen messages back
	Super::EndPlay(Reason);
}

void AScenarioControlActor::SetStreamMode(bool bOn)
{
	if (bOn == bStreamMode)
		return;
	bStreamMode = bOn;
	UE_LOG(LogTemp, Log, TEXT("ScenarioControlActor: stream mode %s (the web shows this picture)"), bOn ? TEXT("on") : TEXT("off"));
	if (Panel)
		Panel->SetVisibility(bOn ? ESlateVisibility::Collapsed : ESlateVisibility::Visible);

	// every other top-level widget on screen too (the Lat / Lon box of GeoreferencedViewer, ...)
	if (bOn)
	{
		HiddenForStream.Reset();
		TArray<UUserWidget*> Widgets;
		UWidgetBlueprintLibrary::GetAllWidgetsOfClass(this, Widgets, UUserWidget::StaticClass(), /*TopLevelOnly=*/true);
		for (UUserWidget* Widget : Widgets)
		{
			if (!Widget || Widget == Panel || !Widget->IsInViewport() || Widget->GetVisibility() == ESlateVisibility::Collapsed)
				continue;
			HiddenForStream.Emplace(Widget, Widget->GetVisibility());
			Widget->SetVisibility(ESlateVisibility::Collapsed);
		}
	}
	else
	{
		for (const TPair<TWeakObjectPtr<UUserWidget>, ESlateVisibility>& Entry : HiddenForStream)
		{
			if (UUserWidget* Widget = Entry.Key.Get())
				Widget->SetVisibility(Entry.Value);
		}
		HiddenForStream.Reset();
	}
	if (GEngine)
	{
		if (bOn)
		{
			bScreenMessagesBeforeStream = GEngine->bEnableOnScreenDebugMessages;
			GEngine->bEnableOnScreenDebugMessages = false;
			GEngine->ClearOnScreenDebugMessages();
		}
		else
		{
			GEngine->bEnableOnScreenDebugMessages = bScreenMessagesBeforeStream;
		}
	}
}

void AScenarioControlActor::FocusOnSelected(float DistanceM)
{
	const UScenarioEntityComponent* Entity = Selected.Get();
	APlayerController* PC = UGameplayStatics::GetPlayerController(GetWorld(), 0);
	if (!Entity || !Entity->GetOwner() || !PC)
		return;

	// behind the entity along its direction of travel, ~24 deg above the horizon
	const FVector Target = Entity->GetOwner()->GetActorLocation();
	const float TravelYaw = Entity->GetEntityState().HeadingDeg - 90.f; // compass -> UE yaw
	const FVector Back = -FRotator(0.f, TravelYaw, 0.f).Vector();
	const double Dist = FMath::Max(1.0, static_cast<double>(DistanceM)) * 100.0;
	const FVector Eye = Target + Back * (Dist * 0.915) + FVector(0.0, 0.0, Dist * 0.40);

	if (APawn* Pawn = PC->GetPawn())
		Pawn->SetActorLocation(Eye, /*bSweep=*/false, /*OutSweepHitResult=*/nullptr, ETeleportType::TeleportPhysics);
	PC->SetControlRotation((Target - Eye).Rotation());
}

void AScenarioControlActor::FocusOnLocation(const FVector& Target, float DistanceM)
{
	APlayerController* PC = UGameplayStatics::GetPlayerController(GetWorld(), 0);
	if (!PC)
		return;

	const FVector Back = -FRotator(0.f, PC->GetControlRotation().Yaw, 0.f).Vector();
	const double Dist = FMath::Max(1.0, static_cast<double>(DistanceM)) * 100.0;
	const FVector Eye = Target + Back * (Dist * 0.915) + FVector(0.0, 0.0, Dist * 0.40);

	if (APawn* Pawn = PC->GetPawn())
		Pawn->SetActorLocation(Eye, /*bSweep=*/false, /*OutSweepHitResult=*/nullptr, ETeleportType::TeleportPhysics);
	PC->SetControlRotation((Target - Eye).Rotation());
}

void AScenarioControlActor::InitMarkerAssets()
{
	SphereMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	CylinderMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	CubeMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));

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
		PathMaterial = MakeMat(FLinearColor(0.f, 0.85f, 1.f));
		HoverMaterial = MakeMat(FLinearColor(1.f, 1.f, 1.f));
		ForeignMaterial = MakeMat(FLinearColor(0.75f, 0.2f, 1.f));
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
	NumbersUsed = 0;
	NumberWorldPerPixel = 0.0;
	if (UWorld* World = GetWorld())
		if (APlayerController* PC = UGameplayStatics::GetPlayerController(World, 0))
			if (PC->PlayerCameraManager)
			{
				int32 ViewW = 0, ViewH = 0;
				PC->GetViewportSize(ViewW, ViewH);
				const double Height = FMath::Max(ViewH, 200);
				const double Aspect = ViewW > 0 ? ViewW / Height : 16.0 / 9.0;
				const double Fov = FMath::Clamp(static_cast<double>(PC->PlayerCameraManager->GetFOVAngle()), 5.0, 170.0);
				NumberCamLoc = PC->PlayerCameraManager->GetCameraLocation();
				NumberWorldPerPixel = 2.0 * FMath::Tan(FMath::DegreesToRadians(Fov * 0.5)) / Aspect / Height;
			}

	if (Clock)
	{
		const FVector Lift = ScenarioMarkerLift;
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
				const bool bIsHovered = (Entity == HoverEntity.Get()) && (Index == HoverIndex);
				const double Size = bIsHovered ? 1.8 : (bIsTarget ? 1.6 : 1.0); // metres
				UMaterialInstanceDynamic* PointMat = bIsHovered ? HoverMaterial.Get() : (bIsTarget ? TargetMaterial.Get() : Mat);
				PlaceMarker(SphereMesh, PointMat, Point + Lift, FRotator::ZeroRotator, FVector(Size));
				PlaceNumber(Index + 1, Point + Lift + FVector(0.0, 0.0, Size * 50.0 + 30.0), bIsSelected);
				if (bHavePrev)
					PlaceSegment(Prev + Lift, Point + Lift, Mat, 25.f);

				Prev = Point;
				bHavePrev = true;
			}

			// closing segment for looping routes
			FVector First;
			if (Entity->bLoopRoute && Entity->Route.Num() > 2 && bHavePrev && Entity->GetWaypointWorld(0, First))
				PlaceSegment(Prev + Lift, First + Lift, Mat, 15.f);

			// entity -> current target: along the planned NavMesh path when there is one
			FVector Target;
			if (!State.bRouteComplete && Entity->GetOwner() && Entity->GetWaypointWorld(State.WaypointIndex, Target))
			{
				const TArray<FVector>& Path = Entity->GetPlannedPath();
				if (Entity->HasPlannedPath() && Path.IsValidIndex(Entity->GetPlannedPathIndex()))
				{
					FVector From = Entity->GetOwner()->GetActorLocation();
					for (int32 Index = Entity->GetPlannedPathIndex(); Index < Path.Num(); ++Index)
					{
						PlaceSegment(From + Lift, Path[Index] + Lift, PathMaterial.Get(), 12.f);
						From = Path[Index];
					}
				}
				else
				{
					PlaceSegment(Entity->GetOwner()->GetActorLocation() + Lift, Target + Lift, TargetMaterial.Get(), 12.f);
				}
			}
		}

		if (!bLoggedDraw && PointCount > 0)
		{
			bLoggedDraw = true;
			UE_LOG(LogTemp, Log, TEXT("ScenarioControlActor: drawing routes, %d waypoint(s), %d marker(s)"), PointCount, MarkersUsed);
		}
	}

	// entities of other simulators (sync bus) draw themselves: AScenarioGhostActor (step 4.2)

	// hide markers not used this frame
	for (int32 Index = MarkersUsed; Index < MarkerPool.Num(); ++Index)
	{
		if (MarkerPool[Index])
			MarkerPool[Index]->SetVisibility(false);
	}
	for (int32 Index = NumbersUsed; Index < NumberPool.Num(); ++Index)
	{
		if (NumberPool[Index])
			NumberPool[Index]->SetVisibility(false);
	}
}

void AScenarioControlActor::PlaceNumber(int32 Number, const FVector& Location, bool bSelected)
{
	if (NumberWorldPerPixel <= 0.0)
		return; // no camera yet
	UTextRenderComponent* Text = nullptr;
	if (NumbersUsed < NumberPool.Num())
		Text = NumberPool[NumbersUsed];
	if (!Text)
	{
		Text = NewObject<UTextRenderComponent>(this);
		Text->SetMobility(EComponentMobility::Movable);
		Text->SetHorizontalAlignment(EHTA_Center);
		Text->SetVerticalAlignment(EVRTA_TextBottom);
		Text->SetCastShadow(false);
		Text->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Text->SetupAttachment(RootComponent);
		Text->RegisterComponent();
		if (NumbersUsed < NumberPool.Num())
			NumberPool[NumbersUsed] = Text;
		else
			NumberPool.Add(Text);
	}
	++NumbersUsed;

	Text->SetText(FText::AsNumber(Number));
	Text->SetTextRenderColor(bSelected ? FColor(255, 200, 60) : FColor(200, 220, 255));
	const double Distance = FVector::Dist(NumberCamLoc, Location);
	const double Pixels = bSelected ? 16.0 : 13.0;
	Text->SetWorldLocation(Location);
	Text->SetWorldRotation((NumberCamLoc - Location).Rotation());
	Text->SetWorldSize(static_cast<float>(FMath::Clamp(Distance * NumberWorldPerPixel * Pixels, 10.0, 3000.0)));
	Text->SetVisibility(true);
}
