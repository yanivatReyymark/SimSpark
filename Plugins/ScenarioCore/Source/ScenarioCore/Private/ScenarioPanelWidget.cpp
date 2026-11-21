#include "ScenarioPanelWidget.h"

#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/ComboBoxString.h"
#include "Components/EditableTextBox.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "ScenarioClockSubsystem.h"
#include "ScenarioControlActor.h"
#include "ScenarioEntityComponent.h"
#include "ScenarioFileLibrary.h"
#include "Blueprint/WidgetLayoutLibrary.h"
#include "Misc/DefaultValueHelper.h"
#include "RealscapeGeoLibrary.h"

namespace
{
	const FLinearColor ScenarioUI_Accent(1.f, 0.67f, 0.f);
	const FLinearColor ScenarioUI_Dim(0.7f, 0.7f, 0.7f);

	UTextBlock* ScenarioUI_Text(UWidgetTree* Tree, const FString& Text, int32 FontSize, const FLinearColor& Color)
	{
		UTextBlock* Label = Tree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass());
		Label->SetText(FText::FromString(Text));
		FSlateFontInfo Font = Label->GetFont();
		Font.Size = FontSize;
		Label->SetFont(Font);
		Label->SetColorAndOpacity(FSlateColor(Color));
		return Label;
	}

	UButton* ScenarioUI_Button(UWidgetTree* Tree, const FString& Text, UTextBlock** OutLabel = nullptr)
	{
		UButton* Button = Tree->ConstructWidget<UButton>(UButton::StaticClass());
		Button->SetBackgroundColor(FLinearColor(0.12f, 0.22f, 0.35f));
		UTextBlock* Label = ScenarioUI_Text(Tree, Text, 15, FLinearColor::White);
		Button->AddChild(Label);
		if (OutLabel)
			*OutLabel = Label;
		return Button;
	}

	void ScenarioUI_AddToRow(UHorizontalBox* Row, UWidget* Widget, float RightPad = 6.f)
	{
		UHorizontalBoxSlot* RowSlot = Row->AddChildToHorizontalBox(Widget);
		RowSlot->SetPadding(FMargin(0.f, 0.f, RightPad, 0.f));
		RowSlot->SetVerticalAlignment(VAlign_Center);
	}

	const TCHAR* ScenarioUI_StateName(EScenarioRunState State)
	{
		switch (State)
		{
		case EScenarioRunState::Running: return TEXT("RUNNING");
		case EScenarioRunState::Paused:  return TEXT("PAUSED");
		default:                         return TEXT("STOPPED");
		}
	}
}

void UScenarioPanelWidget::InitPanel(AScenarioControlActor* InControl)
{
	Control = InControl;
}

TSharedRef<SWidget> UScenarioPanelWidget::RebuildWidget()
{
	if (WidgetTree && !WidgetTree->RootWidget)
	{
		UWidgetTree* Tree = WidgetTree;

		UCanvasPanel* Root = Tree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(), TEXT("Root"));
		Tree->RootWidget = Root;

		// dark panel, top-right corner (the geo position panel sits top-left)
		UBorder* Panel = Tree->ConstructWidget<UBorder>(UBorder::StaticClass());
		Panel->SetBrushColor(FLinearColor(0.f, 0.f, 0.f, 0.65f));
		Panel->SetPadding(FMargin(12.f));

		UCanvasPanelSlot* PanelSlot = Root->AddChildToCanvas(Panel);
		PanelSlot->SetAnchors(FAnchors(1.f, 0.f));
		PanelSlot->SetAlignment(FVector2D(1.f, 0.f));
		PanelSlot->SetPosition(FVector2D(-20.f, 20.f));
		PanelSlot->SetAutoSize(true);

		USizeBox* Width = Tree->ConstructWidget<USizeBox>(USizeBox::StaticClass());
		Width->SetMinDesiredWidth(520.f);
		Panel->SetContent(Width);

		UVerticalBox* Column = Tree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
		Width->AddChild(Column);

		const auto AddLine = [Column](UWidget* Widget, float TopPad)
		{
			UVerticalBoxSlot* LineSlot = Column->AddChildToVerticalBox(Widget);
			LineSlot->SetPadding(FMargin(0.f, TopPad, 0.f, 0.f));
		};

		AddLine(ScenarioUI_Text(Tree, TEXT("SCENARIO"), 20, ScenarioUI_Accent), 0.f);

		// entity selection
		UHorizontalBox* EntityRow = Tree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
		UTextBlock* EntityLabel = ScenarioUI_Text(Tree, TEXT("Entity"), 15, FLinearColor::White);
		EntityCombo = Tree->ConstructWidget<UComboBoxString>(UComboBoxString::StaticClass(), TEXT("EntityCombo"));
		USizeBox* ComboSizer = Tree->ConstructWidget<USizeBox>(USizeBox::StaticClass());
		ComboSizer->SetWidthOverride(220.f);
		ComboSizer->AddChild(EntityCombo);
		NextBtn = ScenarioUI_Button(Tree, TEXT("Next"));
		EntityText = ScenarioUI_Text(Tree, TEXT(""), 13, ScenarioUI_Dim);
		ScenarioUI_AddToRow(EntityRow, EntityLabel, 8.f);
		ScenarioUI_AddToRow(EntityRow, ComboSizer, 8.f);
		ScenarioUI_AddToRow(EntityRow, NextBtn, 10.f);
		ScenarioUI_AddToRow(EntityRow, EntityText);
		AddLine(EntityRow, 8.f);

		ClockText = ScenarioUI_Text(Tree, TEXT("STOPPED"), 15, FLinearColor::White);
		AddLine(ClockText, 6.f);
		GeoText = ScenarioUI_Text(Tree, TEXT("-"), 14, ScenarioUI_Dim);
		AddLine(GeoText, 2.f);
		MotionText = ScenarioUI_Text(Tree, TEXT("-"), 14, ScenarioUI_Dim);
		AddLine(MotionText, 2.f);

		// run controls
		UHorizontalBox* RunRow = Tree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
		PlayBtn = ScenarioUI_Button(Tree, TEXT("Play"));
		PauseBtn = ScenarioUI_Button(Tree, TEXT("Pause"));
		StopBtn = ScenarioUI_Button(Tree, TEXT("Stop / Reset"));
		ScenarioUI_AddToRow(RunRow, PlayBtn);
		ScenarioUI_AddToRow(RunRow, PauseBtn);
		ScenarioUI_AddToRow(RunRow, StopBtn);
		AddLine(RunRow, 10.f);

		// entity speed
		UHorizontalBox* SpeedRow = Tree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
		SpeedDownBtn = ScenarioUI_Button(Tree, TEXT(" - "));
		SpeedUpBtn = ScenarioUI_Button(Tree, TEXT(" + "));
		SpeedValueText = ScenarioUI_Text(Tree, TEXT("Speed 0 m/s"), 15, FLinearColor::White);
		ScenarioUI_AddToRow(SpeedRow, SpeedDownBtn);
		ScenarioUI_AddToRow(SpeedRow, SpeedUpBtn, 10.f);
		ScenarioUI_AddToRow(SpeedRow, SpeedValueText);
		AddLine(SpeedRow, 8.f);

		// clock time scale
		UHorizontalBox* TimeRow = Tree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
		TimeDownBtn = ScenarioUI_Button(Tree, TEXT(" / 2 "));
		TimeUpBtn = ScenarioUI_Button(Tree, TEXT(" x 2 "));
		TimeValueText = ScenarioUI_Text(Tree, TEXT("Time x1"), 15, FLinearColor::White);
		ScenarioUI_AddToRow(TimeRow, TimeDownBtn);
		ScenarioUI_AddToRow(TimeRow, TimeUpBtn, 10.f);
		ScenarioUI_AddToRow(TimeRow, TimeValueText);
		AddLine(TimeRow, 4.f);

		// route editing + camera
		UHorizontalBox* RouteRow = Tree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
		UTextBlock* RouteLabel = nullptr;
		RouteEditBtn = ScenarioUI_Button(Tree, TEXT("Edit route: OFF"), &RouteLabel);
		RouteEditLabel = RouteLabel;
		ClearRouteBtn = ScenarioUI_Button(Tree, TEXT("Clear route"));
		FocusBtn = ScenarioUI_Button(Tree, TEXT("Focus"));
		ScenarioUI_AddToRow(RouteRow, RouteEditBtn);
		ScenarioUI_AddToRow(RouteRow, ClearRouteBtn);
		ScenarioUI_AddToRow(RouteRow, FocusBtn);
		AddLine(RouteRow, 10.f);

		// navigation mode
		UHorizontalBox* NavRow = Tree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
		UTextBlock* PathLabel = nullptr;
		PathModeBtn = ScenarioUI_Button(Tree, TEXT("Path: NavMesh"), &PathLabel);
		PathModeLabel = PathLabel;
		PathStatusText = ScenarioUI_Text(Tree, TEXT(""), 13, ScenarioUI_Dim);
		UTextBlock* NavLabel = nullptr;
		NavViewBtn = ScenarioUI_Button(Tree, TEXT("NavMesh: Hidden"), &NavLabel);
		NavViewLabel = NavLabel;
		ScenarioUI_AddToRow(NavRow, PathModeBtn, 6.f);
		ScenarioUI_AddToRow(NavRow, NavViewBtn, 10.f);
		ScenarioUI_AddToRow(NavRow, PathStatusText);
		AddLine(NavRow, 8.f);

		HintText = ScenarioUI_Text(Tree, TEXT(""), 14, ScenarioUI_Accent);
		AddLine(HintText, 6.f);

		// scenario file
		UHorizontalBox* FileRow = Tree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
		ScenarioNameBox = Tree->ConstructWidget<UEditableTextBox>(UEditableTextBox::StaticClass(), TEXT("ScenarioName"));
		ScenarioNameBox->SetText(FText::FromString(TEXT("scenario_01")));
		USizeBox* NameSizer = Tree->ConstructWidget<USizeBox>(USizeBox::StaticClass());
		NameSizer->SetWidthOverride(220.f);
		NameSizer->AddChild(ScenarioNameBox);
		SaveBtn = ScenarioUI_Button(Tree, TEXT("Save"));
		LoadBtn = ScenarioUI_Button(Tree, TEXT("Load"));
		ScenarioUI_AddToRow(FileRow, NameSizer, 8.f);
		ScenarioUI_AddToRow(FileRow, SaveBtn);
		ScenarioUI_AddToRow(FileRow, LoadBtn);
		AddLine(FileRow, 10.f);

		FileStatusText = ScenarioUI_Text(Tree, TEXT("Scenarios: Saved/Scenarios/"), 13, ScenarioUI_Dim);
		AddLine(FileStatusText, 4.f);

		// ---- waypoint hover tooltip
		WaypointTip = Tree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("WaypointTip"));
		WaypointTip->SetBrushColor(FLinearColor(0.f, 0.f, 0.f, 0.8f));
		WaypointTip->SetPadding(FMargin(8.f, 5.f));
		WaypointTip->SetVisibility(ESlateVisibility::Collapsed);
		WaypointTipText = ScenarioUI_Text(Tree, TEXT(""), 14, FLinearColor::White);
		WaypointTip->SetContent(WaypointTipText);
		WaypointTipSlot = Root->AddChildToCanvas(WaypointTip);
		WaypointTipSlot->SetAutoSize(true);
		WaypointTipSlot->SetZOrder(5);

		// ---- waypoint coordinate editor (right-click)
		WaypointEditor = Tree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("WaypointEditor"));
		WaypointEditor->SetBrushColor(FLinearColor(0.02f, 0.04f, 0.08f, 0.92f));
		WaypointEditor->SetPadding(FMargin(10.f));
		WaypointEditor->SetVisibility(ESlateVisibility::Collapsed);
		UVerticalBox* EdColumn = Tree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
		WaypointEditor->SetContent(EdColumn);

		WaypointEditorTitle = ScenarioUI_Text(Tree, TEXT("Waypoint"), 16, ScenarioUI_Accent);
		EdColumn->AddChildToVerticalBox(WaypointEditorTitle);

		const auto AddCoordRow = [Tree, EdColumn](const TCHAR* Label, TObjectPtr<UEditableTextBox>& OutBox)
		{
			UHorizontalBox* Row = Tree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
			USizeBox* LabelSizer = Tree->ConstructWidget<USizeBox>(USizeBox::StaticClass());
			LabelSizer->SetWidthOverride(44.f);
			LabelSizer->AddChild(ScenarioUI_Text(Tree, Label, 15, FLinearColor::White));
			OutBox = Tree->ConstructWidget<UEditableTextBox>(UEditableTextBox::StaticClass());
			USizeBox* BoxSizer = Tree->ConstructWidget<USizeBox>(USizeBox::StaticClass());
			BoxSizer->SetWidthOverride(200.f);
			BoxSizer->AddChild(OutBox);
			ScenarioUI_AddToRow(Row, LabelSizer, 4.f);
			ScenarioUI_AddToRow(Row, BoxSizer, 0.f);
			UVerticalBoxSlot* RowSlot = EdColumn->AddChildToVerticalBox(Row);
			RowSlot->SetPadding(FMargin(0.f, 6.f, 0.f, 0.f));
		};
		AddCoordRow(TEXT("Lat"), WaypointLatBox);
		AddCoordRow(TEXT("Lon"), WaypointLonBox);

		UHorizontalBox* EdButtons = Tree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
		WaypointApplyBtn = ScenarioUI_Button(Tree, TEXT("Apply"));
		WaypointDeleteBtn = ScenarioUI_Button(Tree, TEXT("Delete point"));
		WaypointCloseBtn = ScenarioUI_Button(Tree, TEXT("Close"));
		ScenarioUI_AddToRow(EdButtons, WaypointApplyBtn);
		ScenarioUI_AddToRow(EdButtons, WaypointDeleteBtn);
		ScenarioUI_AddToRow(EdButtons, WaypointCloseBtn);
		UVerticalBoxSlot* EdButtonsSlot = EdColumn->AddChildToVerticalBox(EdButtons);
		EdButtonsSlot->SetPadding(FMargin(0.f, 8.f, 0.f, 0.f));

		WaypointEditorStatus = ScenarioUI_Text(Tree, TEXT(""), 13, ScenarioUI_Dim);
		UVerticalBoxSlot* EdStatusSlot = EdColumn->AddChildToVerticalBox(WaypointEditorStatus);
		EdStatusSlot->SetPadding(FMargin(0.f, 4.f, 0.f, 0.f));

		WaypointEditorSlot = Root->AddChildToCanvas(WaypointEditor);
		WaypointEditorSlot->SetAutoSize(true);
		WaypointEditorSlot->SetZOrder(10);
	}

	return Super::RebuildWidget();
}

void UScenarioPanelWidget::NativeConstruct()
{
	Super::NativeConstruct();

	if (NextBtn)       NextBtn->OnClicked.AddUniqueDynamic(this, &UScenarioPanelWidget::OnNextEntity);
	if (EntityCombo)   EntityCombo->OnSelectionChanged.AddUniqueDynamic(this, &UScenarioPanelWidget::OnEntityChosen);
	if (PlayBtn)       PlayBtn->OnClicked.AddUniqueDynamic(this, &UScenarioPanelWidget::OnPlay);
	if (PauseBtn)      PauseBtn->OnClicked.AddUniqueDynamic(this, &UScenarioPanelWidget::OnPause);
	if (StopBtn)       StopBtn->OnClicked.AddUniqueDynamic(this, &UScenarioPanelWidget::OnStop);
	if (SpeedDownBtn)  SpeedDownBtn->OnClicked.AddUniqueDynamic(this, &UScenarioPanelWidget::OnSpeedDown);
	if (SpeedUpBtn)    SpeedUpBtn->OnClicked.AddUniqueDynamic(this, &UScenarioPanelWidget::OnSpeedUp);
	if (TimeDownBtn)   TimeDownBtn->OnClicked.AddUniqueDynamic(this, &UScenarioPanelWidget::OnTimeDown);
	if (TimeUpBtn)     TimeUpBtn->OnClicked.AddUniqueDynamic(this, &UScenarioPanelWidget::OnTimeUp);
	if (RouteEditBtn)  RouteEditBtn->OnClicked.AddUniqueDynamic(this, &UScenarioPanelWidget::OnToggleRouteEdit);
	if (ClearRouteBtn) ClearRouteBtn->OnClicked.AddUniqueDynamic(this, &UScenarioPanelWidget::OnClearRoute);
	if (FocusBtn)      FocusBtn->OnClicked.AddUniqueDynamic(this, &UScenarioPanelWidget::OnFocus);
	if (PathModeBtn)   PathModeBtn->OnClicked.AddUniqueDynamic(this, &UScenarioPanelWidget::OnTogglePathPlanning);
	if (NavViewBtn)    NavViewBtn->OnClicked.AddUniqueDynamic(this, &UScenarioPanelWidget::OnToggleNavMeshView);
	if (SaveBtn)       SaveBtn->OnClicked.AddUniqueDynamic(this, &UScenarioPanelWidget::OnSaveScenario);
	if (LoadBtn)       LoadBtn->OnClicked.AddUniqueDynamic(this, &UScenarioPanelWidget::OnLoadScenario);
	if (WaypointApplyBtn)  WaypointApplyBtn->OnClicked.AddUniqueDynamic(this, &UScenarioPanelWidget::OnWaypointApply);
	if (WaypointDeleteBtn) WaypointDeleteBtn->OnClicked.AddUniqueDynamic(this, &UScenarioPanelWidget::OnWaypointDelete);
	if (WaypointCloseBtn)  WaypointCloseBtn->OnClicked.AddUniqueDynamic(this, &UScenarioPanelWidget::OnWaypointClose);
}

void UScenarioPanelWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);

	AScenarioControlActor* Ctrl = Control.Get();
	if (!Ctrl || !EntityText)
		return;

	Ctrl->UpdateFrame();
	UpdateWaypointOverlays();

	const UScenarioClockSubsystem* Clock = Ctrl->GetClock();
	const UScenarioEntityComponent* Entity = Ctrl->GetSelectedEntity();

	if (Clock)
	{
		ClockText->SetText(FText::FromString(FString::Printf(TEXT("%s   T = %.1f s   (step %.0f Hz)"),
			ScenarioUI_StateName(Clock->GetRunState()), Clock->GetSimTime(), 1.0 / Clock->GetFixedStep())));
		TimeValueText->SetText(FText::FromString(FString::Printf(TEXT("Time x%g"), Clock->GetTimeScale())));
	}

	if (!Entity)
	{
		EntityText->SetText(FText::FromString(TEXT("(no entity in level)")));
		GeoText->SetText(FText::FromString(TEXT("Add a ScenarioEntity component to an actor.")));
		MotionText->SetText(FText::GetEmpty());
		return;
	}

	const FScenarioEntityState State = Entity->GetEntityState();
	RefreshEntityCombo();
	if (EntityCombo && EntityCombo->GetSelectedOption() != State.EntityId)
		EntityCombo->SetSelectedOption(State.EntityId);
	EntityText->SetText(FText::FromString(FString::Printf(TEXT("[%s]"), *State.EntityType)));

	if (State.bGeoValid)
		GeoText->SetText(FText::FromString(FString::Printf(TEXT("Lat %.6f   Lon %.6f   Alt %.1f m"), State.Lat, State.Lon, State.Alt)));
	else
		GeoText->SetText(FText::FromString(TEXT("No GeoreferenceActor in level")));

	const FString RouteInfo = State.WaypointCount == 0
		? FString(TEXT("no route"))
		: State.bRouteComplete
			? FString::Printf(TEXT("route complete (%d wp)"), State.WaypointCount)
			: FString::Printf(TEXT("wp %d / %d"), State.WaypointIndex + 1, State.WaypointCount);
	FString ObstacleInfo;
	if (State.bBlocked)
		ObstacleInfo = FString::Printf(TEXT("   BLOCKED by %s"), *State.BlockedBy);
	else if (State.ObstacleDistanceM >= 0.f)
		ObstacleInfo = FString::Printf(TEXT("   obstacle %.1f m"), State.ObstacleDistanceM);
	MotionText->SetText(FText::FromString(FString::Printf(TEXT("Speed %.1f m/s   Heading %03.0f   %s%s"),
		State.SpeedMps, State.HeadingDeg, *RouteInfo, *ObstacleInfo)));
	MotionText->SetColorAndOpacity(FSlateColor(State.bBlocked ? FLinearColor(1.f, 0.35f, 0.3f) : ScenarioUI_Dim));

	SpeedValueText->SetText(FText::FromString(FString::Printf(TEXT("Cruise %.0f m/s (%.0f km/h)"), Entity->SpeedMps, Entity->SpeedMps * 3.6f)));

	if (PathModeLabel && PathStatusText)
	{
		PathModeLabel->SetText(FText::FromString(Entity->bUsePathPlanning ? TEXT("Path: NavMesh") : TEXT("Path: Direct")));
		PathStatusText->SetText(FText::FromString(Entity->GetPathStatus()));
	}

	if (NavViewLabel)
		NavViewLabel->SetText(FText::FromString(Ctrl->IsNavMeshVisible() ? TEXT("NavMesh: Shown") : TEXT("NavMesh: Hidden")));

	const bool bEditing = Ctrl->IsRouteEditMode();
	RouteEditLabel->SetText(FText::FromString(bEditing ? TEXT("Edit route: ON") : TEXT("Edit route: OFF")));
	HintText->SetText(FText::FromString(bEditing
		? TEXT("Click terrain: add point.  Drag point: move.  Right-click point: edit")
		: (Entity->Route.Num() > 0 ? TEXT("Drag a waypoint to move it, right-click it to edit") : TEXT(""))));
}

void UScenarioPanelWidget::OnNextEntity()
{
	if (AScenarioControlActor* Ctrl = Control.Get())
	{
		Ctrl->SelectNextEntity();
		Ctrl->FocusOnSelected(10.f);
	}
}

void UScenarioPanelWidget::OnPlay()
{
	if (AScenarioControlActor* Ctrl = Control.Get())
		if (UScenarioClockSubsystem* Clock = Ctrl->GetClock())
			Clock->Play();
}

void UScenarioPanelWidget::OnPause()
{
	if (AScenarioControlActor* Ctrl = Control.Get())
		if (UScenarioClockSubsystem* Clock = Ctrl->GetClock())
			Clock->Pause();
}

void UScenarioPanelWidget::OnStop()
{
	if (AScenarioControlActor* Ctrl = Control.Get())
		if (UScenarioClockSubsystem* Clock = Ctrl->GetClock())
			Clock->Stop();
}

void UScenarioPanelWidget::OnSpeedDown()
{
	if (AScenarioControlActor* Ctrl = Control.Get())
		if (UScenarioEntityComponent* Entity = Ctrl->GetSelectedEntity())
			Entity->SpeedMps = FMath::Max(0.f, Entity->SpeedMps - 1.f);
}

void UScenarioPanelWidget::OnSpeedUp()
{
	if (AScenarioControlActor* Ctrl = Control.Get())
		if (UScenarioEntityComponent* Entity = Ctrl->GetSelectedEntity())
			Entity->SpeedMps = FMath::Min(100.f, Entity->SpeedMps + 1.f);
}

void UScenarioPanelWidget::OnTimeDown()
{
	if (AScenarioControlActor* Ctrl = Control.Get())
		if (UScenarioClockSubsystem* Clock = Ctrl->GetClock())
			Clock->SetTimeScale(Clock->GetTimeScale() * 0.5f);
}

void UScenarioPanelWidget::OnTimeUp()
{
	if (AScenarioControlActor* Ctrl = Control.Get())
		if (UScenarioClockSubsystem* Clock = Ctrl->GetClock())
			Clock->SetTimeScale(Clock->GetTimeScale() * 2.f);
}

void UScenarioPanelWidget::OnToggleRouteEdit()
{
	if (AScenarioControlActor* Ctrl = Control.Get())
		Ctrl->SetRouteEditMode(!Ctrl->IsRouteEditMode());
}

void UScenarioPanelWidget::OnClearRoute()
{
	if (AScenarioControlActor* Ctrl = Control.Get())
		if (UScenarioEntityComponent* Entity = Ctrl->GetSelectedEntity())
			Entity->ClearRoute();
}

void UScenarioPanelWidget::OnFocus()
{
	if (AScenarioControlActor* Ctrl = Control.Get())
		Ctrl->FocusOnSelected(10.f);
}

void UScenarioPanelWidget::OnSaveScenario()
{
	if (!ScenarioNameBox || !FileStatusText)
		return;

	FString Message;
	const bool bOk = UScenarioFileLibrary::SaveScenario(this, ScenarioNameBox->GetText().ToString(), Message);
	FileStatusText->SetText(FText::FromString(Message));
	FileStatusText->SetColorAndOpacity(FSlateColor(bOk ? FLinearColor(0.4f, 1.f, 0.4f) : FLinearColor(1.f, 0.4f, 0.4f)));
}

void UScenarioPanelWidget::OnLoadScenario()
{
	if (!ScenarioNameBox || !FileStatusText)
		return;

	FString Message;
	const bool bOk = UScenarioFileLibrary::LoadScenario(this, ScenarioNameBox->GetText().ToString(), Message);
	FileStatusText->SetText(FText::FromString(Message));
	FileStatusText->SetColorAndOpacity(FSlateColor(bOk ? FLinearColor(0.4f, 1.f, 0.4f) : FLinearColor(1.f, 0.7f, 0.2f)));
}

void UScenarioPanelWidget::RefreshEntityCombo()
{
	AScenarioControlActor* Ctrl = Control.Get();
	UScenarioClockSubsystem* Clock = Ctrl ? Ctrl->GetClock() : nullptr;
	if (!EntityCombo || !Clock)
		return;

	TArray<FString> Ids;
	for (const UScenarioEntityComponent* Entity : Clock->GetEntities())
		Ids.Add(Entity->GetResolvedEntityId());

	if (Ids == ListedEntityIds)
		return;

	ListedEntityIds = Ids;
	EntityCombo->ClearOptions();
	for (const FString& Id : Ids)
		EntityCombo->AddOption(Id);
}

void UScenarioPanelWidget::OnEntityChosen(FString SelectedItem, ESelectInfo::Type SelectionType)
{
	if (SelectionType == ESelectInfo::Direct)
		return; // set from code (keeping the combo in sync), not by the user

	AScenarioControlActor* Ctrl = Control.Get();
	UScenarioClockSubsystem* Clock = Ctrl ? Ctrl->GetClock() : nullptr;
	if (!Clock)
		return;

	for (UScenarioEntityComponent* Entity : Clock->GetEntities())
	{
		if (Entity->GetResolvedEntityId() == SelectedItem)
		{
			Ctrl->SelectEntity(Entity);
			Ctrl->FocusOnSelected(10.f);
			return;
		}
	}
}

void UScenarioPanelWidget::OnTogglePathPlanning()
{
	if (AScenarioControlActor* Ctrl = Control.Get())
		if (UScenarioEntityComponent* Entity = Ctrl->GetSelectedEntity())
			Entity->SetUsePathPlanning(!Entity->bUsePathPlanning);
}

void UScenarioPanelWidget::OnToggleNavMeshView()
{
	if (AScenarioControlActor* Ctrl = Control.Get())
		Ctrl->SetNavMeshVisible(!Ctrl->IsNavMeshVisible());
}

// ---------------------------------------------------------------------------
// waypoint hover tooltip + coordinate editor

namespace
{
	bool ScenarioUI_WaypointGeo(const UScenarioEntityComponent* Entity, int32 Index, double& OutLat, double& OutLon, double& OutAlt)
	{
		FVector World;
		if (!Entity || !Entity->GetWaypointWorld(Index, World))
			return false;
		OutLat = Entity->Route[Index].Lat;
		OutLon = Entity->Route[Index].Lon;
		double Lat, Lon;
		if (!URealscapeGeoLibrary::WorldToGeo(Entity, World, Lat, Lon, OutAlt))
			OutAlt = 0.0;
		return true;
	}

	bool ScenarioUI_ParseDouble(FString Text, double& Out)
	{
		Text.TrimStartAndEndInline();
		return FDefaultValueHelper::ParseDouble(Text, Out);
	}
}

void UScenarioPanelWidget::UpdateWaypointOverlays()
{
	AScenarioControlActor* Ctrl = Control.Get();
	if (!Ctrl || !WaypointTip || !WaypointEditor)
		return;

	// tooltip: follows the mouse while over (or dragging) a waypoint
	UScenarioEntityComponent* HoverEntity = nullptr;
	int32 HoverIndex = INDEX_NONE;
	double Lat, Lon, Alt;
	if (Ctrl->GetHoveredWaypoint(HoverEntity, HoverIndex) && ScenarioUI_WaypointGeo(HoverEntity, HoverIndex, Lat, Lon, Alt))
	{
		WaypointTipText->SetText(FText::FromString(FString::Printf(TEXT("%s  WP %d%s\nLat %.6f\nLon %.6f\nAlt %.1f m"),
			*HoverEntity->GetResolvedEntityId(), HoverIndex + 1, Ctrl->IsDraggingWaypoint() ? TEXT("  (moving)") : TEXT(""), Lat, Lon, Alt)));
		WaypointTipSlot->SetPosition(UWidgetLayoutLibrary::GetMousePositionOnViewport(this) + FVector2D(18.f, 18.f));
		WaypointTip->SetVisibility(ESlateVisibility::HitTestInvisible);

		// keep an open editor in sync while its point is dragged
		if (Ctrl->IsDraggingWaypoint() && HoverEntity == EditEntity.Get() && HoverIndex == EditIndex)
			FillWaypointEditor();
	}
	else
	{
		WaypointTip->SetVisibility(ESlateVisibility::Collapsed);
	}

	// editor: close if its point disappeared (route cleared / loaded)
	if (WaypointEditor->GetVisibility() != ESlateVisibility::Collapsed)
	{
		const UScenarioEntityComponent* Entity = EditEntity.Get();
		if (!Entity || !Entity->Route.IsValidIndex(EditIndex))
			OnWaypointClose();
	}
}

void UScenarioPanelWidget::OpenWaypointEditor(UScenarioEntityComponent* Entity, int32 Index)
{
	if (!Entity || !Entity->Route.IsValidIndex(Index) || !WaypointEditor)
		return;

	EditEntity = Entity;
	EditIndex = Index;
	FillWaypointEditor();
	WaypointEditorStatus->SetText(FText::FromString(TEXT("Paste \"lat, lon\" into Lat to set both")));
	WaypointEditorStatus->SetColorAndOpacity(FSlateColor(ScenarioUI_Dim));

	// next to the mouse, kept inside the viewport
	const FVector2D ViewSize = UWidgetLayoutLibrary::GetViewportSize(this) / FMath::Max(0.01f, UWidgetLayoutLibrary::GetViewportScale(this));
	FVector2D Pos = UWidgetLayoutLibrary::GetMousePositionOnViewport(this) + FVector2D(16.f, 16.f);
	Pos.X = FMath::Clamp(Pos.X, 0.0, FMath::Max(0.0, ViewSize.X - 360.0));
	Pos.Y = FMath::Clamp(Pos.Y, 0.0, FMath::Max(0.0, ViewSize.Y - 200.0));
	WaypointEditorSlot->SetPosition(Pos);
	WaypointEditor->SetVisibility(ESlateVisibility::Visible);
}

void UScenarioPanelWidget::FillWaypointEditor()
{
	const UScenarioEntityComponent* Entity = EditEntity.Get();
	double Lat, Lon, Alt;
	if (!ScenarioUI_WaypointGeo(Entity, EditIndex, Lat, Lon, Alt))
		return;

	WaypointEditorTitle->SetText(FText::FromString(FString::Printf(TEXT("%s  -  waypoint %d   (Alt %.1f m)"),
		*Entity->GetResolvedEntityId(), EditIndex + 1, Alt)));
	WaypointLatBox->SetText(FText::FromString(FString::Printf(TEXT("%.7f"), Lat)));
	WaypointLonBox->SetText(FText::FromString(FString::Printf(TEXT("%.7f"), Lon)));
}

void UScenarioPanelWidget::OnWaypointApply()
{
	UScenarioEntityComponent* Entity = EditEntity.Get();
	if (!Entity || !Entity->Route.IsValidIndex(EditIndex))
		return OnWaypointClose();

	FString LatText = WaypointLatBox->GetText().ToString();
	FString LonText = WaypointLonBox->GetText().ToString();

	// "lat, lon" pasted into the Lat box
	FString Left, Right;
	if (LatText.Split(TEXT(","), &Left, &Right))
	{
		LatText = Left;
		LonText = Right;
	}

	double Lat, Lon;
	bool bOk = ScenarioUI_ParseDouble(LatText, Lat) && ScenarioUI_ParseDouble(LonText, Lon);
	if (bOk)
		bOk = Entity->SetWaypointGeo(EditIndex, Lat, Lon, /*bReplan=*/true);

	if (bOk)
	{
		FillWaypointEditor();
		WaypointEditorStatus->SetText(FText::FromString(TEXT("Applied")));
		WaypointEditorStatus->SetColorAndOpacity(FSlateColor(FLinearColor(0.4f, 1.f, 0.4f)));
	}
	else
	{
		WaypointEditorStatus->SetText(FText::FromString(TEXT("Invalid coordinates (decimal degrees)")));
		WaypointEditorStatus->SetColorAndOpacity(FSlateColor(FLinearColor(1.f, 0.4f, 0.4f)));
	}
}

void UScenarioPanelWidget::OnWaypointDelete()
{
	if (UScenarioEntityComponent* Entity = EditEntity.Get())
		Entity->RemoveWaypoint(EditIndex);
	OnWaypointClose();
}

void UScenarioPanelWidget::OnWaypointClose()
{
	EditEntity.Reset();
	EditIndex = INDEX_NONE;
	if (WaypointEditor)
		WaypointEditor->SetVisibility(ESlateVisibility::Collapsed);
}
