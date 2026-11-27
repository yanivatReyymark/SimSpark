#include "ScenarioPanelWidget.h"

#include "Blueprint/WidgetTree.h"
#include "Brushes/SlateColorBrush.h"
#include "Dom/JsonObject.h"
#include "HAL/PlatformProcess.h"
#include "HAL/PlatformTime.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/ComboBoxString.h"
#include "Components/EditableTextBox.h"
#include "Components/ScrollBox.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "ScenarioClockSubsystem.h"
#include "ScenarioControlActor.h"
#include "ScenarioTerrainExport.h"
#include "ScenarioEntityComponent.h"
#include "ScenarioFileLibrary.h"
#include "ScenarioApiSubsystem.h"
#include "ScenarioSyncSubsystem.h"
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
		{
			// dropdown rows: light text on the dark list, dark text on the orange highlight
			FTableRowStyle RowStyle = EntityCombo->GetItemStyle();
			const FSlateColorBrush RowBrush(FLinearColor(0.06f, 0.08f, 0.11f, 1.f));
			const FSlateColorBrush HoverBrush(FLinearColor(0.16f, 0.24f, 0.34f, 1.f));
			const FSlateColorBrush SelectedBrush(ScenarioUI_Accent);
			RowStyle.SetEvenRowBackgroundBrush(RowBrush);
			RowStyle.SetOddRowBackgroundBrush(RowBrush);
			RowStyle.SetEvenRowBackgroundHoveredBrush(HoverBrush);
			RowStyle.SetOddRowBackgroundHoveredBrush(HoverBrush);
			RowStyle.SetActiveBrush(SelectedBrush);
			RowStyle.SetActiveHoveredBrush(SelectedBrush);
			RowStyle.SetInactiveBrush(SelectedBrush);
			RowStyle.SetInactiveHoveredBrush(SelectedBrush);
			RowStyle.SetTextColor(FSlateColor(FLinearColor::White));
			RowStyle.SetSelectedTextColor(FSlateColor(FLinearColor::Black));
			EntityCombo->SetItemStyle(RowStyle);
		}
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
		UTextBlock* TableLabel = nullptr;
		RouteTableBtn = ScenarioUI_Button(Tree, TEXT("Points table"), &TableLabel);
		RouteTableLabel = TableLabel;
		ScenarioUI_AddToRow(RouteRow, RouteTableBtn);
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
		UTextBlock* ObsLabel = nullptr;
		ObstaclesBtn = ScenarioUI_Button(Tree, TEXT("Obstacles: ON"), &ObsLabel);
		ObstaclesLabel = ObsLabel;
		ScenarioUI_AddToRow(NavRow, ObstaclesBtn, 6.f);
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
		// Web interface (gateway): start it from here, open it in the browser
		UHorizontalBox* WebRow = Tree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
		WebStartBtn = ScenarioUI_Button(Tree, TEXT("Web: Start"));
		WebOpenBtn = ScenarioUI_Button(Tree, TEXT("Open in browser"));
		WebStopBtn = ScenarioUI_Button(Tree, TEXT("Stop"));
		WebStatusText = ScenarioUI_Text(Tree, TEXT(""), 13, ScenarioUI_Dim);
		ScenarioUI_AddToRow(WebRow, WebStartBtn);
		ScenarioUI_AddToRow(WebRow, WebOpenBtn);
		ScenarioUI_AddToRow(WebRow, WebStopBtn);
		WebExportBtn = ScenarioUI_Button(Tree, TEXT("Export 3D"));
		ScenarioUI_AddToRow(WebRow, WebExportBtn, 10.f);
		ScenarioUI_AddToRow(WebRow, WebStatusText);
		AddLine(WebRow, 4.f);

		// fake UUT on the sync bus (Tools/syncbus/sim-participant.js)
		UHorizontalBox* TestRow = Tree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
		TestCircleBtn = ScenarioUI_Button(Tree, TEXT("UUT test: Circle"));
		TestBlockBtn = ScenarioUI_Button(Tree, TEXT("Block selected"));
		TestStopBtn = ScenarioUI_Button(Tree, TEXT("Stop"));
		TestStatusText = ScenarioUI_Text(Tree, TEXT(""), 13, ScenarioUI_Dim);
		ScenarioUI_AddToRow(TestRow, TestCircleBtn);
		ScenarioUI_AddToRow(TestRow, TestBlockBtn);
		ScenarioUI_AddToRow(TestRow, TestStopBtn, 10.f);
		ScenarioUI_AddToRow(TestRow, TestStatusText);
		AddLine(TestRow, 10.f);

		ApiStatusText = ScenarioUI_Text(Tree, TEXT("API: -"), 13, ScenarioUI_Dim);
		AddLine(ApiStatusText, 2.f);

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
		WaypointTableBtn = ScenarioUI_Button(Tree, TEXT("Table"));
		ScenarioUI_AddToRow(EdButtons, WaypointTableBtn);
		ScenarioUI_AddToRow(EdButtons, WaypointCloseBtn);
		UVerticalBoxSlot* EdButtonsSlot = EdColumn->AddChildToVerticalBox(EdButtons);
		EdButtonsSlot->SetPadding(FMargin(0.f, 8.f, 0.f, 0.f));

		WaypointEditorStatus = ScenarioUI_Text(Tree, TEXT(""), 13, ScenarioUI_Dim);
		UVerticalBoxSlot* EdStatusSlot = EdColumn->AddChildToVerticalBox(WaypointEditorStatus);
		EdStatusSlot->SetPadding(FMargin(0.f, 4.f, 0.f, 0.f));

		WaypointEditorSlot = Root->AddChildToCanvas(WaypointEditor);
		WaypointEditorSlot->SetAutoSize(true);
		WaypointEditorSlot->SetZOrder(10);

		// ---- route points table (left of the main panel)
		RouteTable = Tree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("RouteTable"));
		RouteTable->SetBrushColor(FLinearColor(0.f, 0.f, 0.f, 0.7f));
		RouteTable->SetPadding(FMargin(12.f));
		RouteTable->SetVisibility(ESlateVisibility::Collapsed);
		UVerticalBox* TableColumn = Tree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
		RouteTable->SetContent(TableColumn);

		UHorizontalBox* TableTop = Tree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
		RouteTableTitle = ScenarioUI_Text(Tree, TEXT("ROUTE"), 18, ScenarioUI_Accent);
		RouteTableCloseBtn = ScenarioUI_Button(Tree, TEXT("Close"));
		UHorizontalBoxSlot* TitleSlot = TableTop->AddChildToHorizontalBox(RouteTableTitle);
		TitleSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		TitleSlot->SetVerticalAlignment(VAlign_Center);
		ScenarioUI_AddToRow(TableTop, RouteTableCloseBtn, 0.f);
		TableColumn->AddChildToVerticalBox(TableTop);

		// column headers
		UHorizontalBox* HeaderRow = Tree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
		const auto AddHeader = [Tree, HeaderRow](const TCHAR* Text, float Width)
		{
			USizeBox* Cell = Tree->ConstructWidget<USizeBox>(USizeBox::StaticClass());
			Cell->SetWidthOverride(Width);
			Cell->AddChild(ScenarioUI_Text(Tree, Text, 14, ScenarioUI_Dim));
			ScenarioUI_AddToRow(HeaderRow, Cell, 6.f);
		};
		AddHeader(TEXT("#"), 34.f);
		AddHeader(TEXT("Lat"), 150.f);
		AddHeader(TEXT("Lon"), 150.f);
		AddHeader(TEXT("Alt m"), 64.f);
		UVerticalBoxSlot* HeaderSlot = TableColumn->AddChildToVerticalBox(HeaderRow);
		HeaderSlot->SetPadding(FMargin(0.f, 8.f, 0.f, 2.f));

		USizeBox* ScrollSizer = Tree->ConstructWidget<USizeBox>(USizeBox::StaticClass());
		ScrollSizer->SetMaxDesiredHeight(440.f);
		UScrollBox* Scroll = Tree->ConstructWidget<UScrollBox>(UScrollBox::StaticClass());
		ScrollSizer->AddChild(Scroll);
		RouteRowsBox = Tree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
		Scroll->AddChild(RouteRowsBox);
		TableColumn->AddChildToVerticalBox(ScrollSizer);

		RouteTableStatus = ScenarioUI_Text(Tree, TEXT("Edit a cell and press Enter. \"lat, lon\" in Lat sets both."), 13, ScenarioUI_Dim);
		UVerticalBoxSlot* TableStatusSlot = TableColumn->AddChildToVerticalBox(RouteTableStatus);
		TableStatusSlot->SetPadding(FMargin(0.f, 6.f, 0.f, 0.f));

		UCanvasPanelSlot* TableSlot = Root->AddChildToCanvas(RouteTable);
		TableSlot->SetAnchors(FAnchors(1.f, 0.f));
		TableSlot->SetAlignment(FVector2D(1.f, 0.f));
		TableSlot->SetPosition(FVector2D(-574.f, 20.f));
		TableSlot->SetAutoSize(true);
		TableSlot->SetZOrder(3);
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
	if (ObstaclesBtn)  ObstaclesBtn->OnClicked.AddUniqueDynamic(this, &UScenarioPanelWidget::OnToggleObstacles);
	if (SaveBtn)       SaveBtn->OnClicked.AddUniqueDynamic(this, &UScenarioPanelWidget::OnSaveScenario);
	if (LoadBtn)       LoadBtn->OnClicked.AddUniqueDynamic(this, &UScenarioPanelWidget::OnLoadScenario);
	if (WebStartBtn)   WebStartBtn->OnClicked.AddUniqueDynamic(this, &UScenarioPanelWidget::OnWebStart);
	if (WebOpenBtn)    WebOpenBtn->OnClicked.AddUniqueDynamic(this, &UScenarioPanelWidget::OnWebOpen);
	if (WebStopBtn)    WebStopBtn->OnClicked.AddUniqueDynamic(this, &UScenarioPanelWidget::OnWebStop);
	if (WebExportBtn)  WebExportBtn->OnClicked.AddUniqueDynamic(this, &UScenarioPanelWidget::OnWebExport3D);
	if (TestCircleBtn) TestCircleBtn->OnClicked.AddUniqueDynamic(this, &UScenarioPanelWidget::OnTestCircle);
	if (TestBlockBtn)  TestBlockBtn->OnClicked.AddUniqueDynamic(this, &UScenarioPanelWidget::OnTestBlock);
	if (TestStopBtn)   TestStopBtn->OnClicked.AddUniqueDynamic(this, &UScenarioPanelWidget::OnTestStop);
	if (WaypointApplyBtn)  WaypointApplyBtn->OnClicked.AddUniqueDynamic(this, &UScenarioPanelWidget::OnWaypointApply);
	if (WaypointDeleteBtn) WaypointDeleteBtn->OnClicked.AddUniqueDynamic(this, &UScenarioPanelWidget::OnWaypointDelete);
	if (WaypointCloseBtn)  WaypointCloseBtn->OnClicked.AddUniqueDynamic(this, &UScenarioPanelWidget::OnWaypointClose);
	if (WaypointTableBtn)  WaypointTableBtn->OnClicked.AddUniqueDynamic(this, &UScenarioPanelWidget::OnWaypointShowTable);
	if (RouteTableBtn)     RouteTableBtn->OnClicked.AddUniqueDynamic(this, &UScenarioPanelWidget::OnToggleRouteTable);
	if (RouteTableCloseBtn) RouteTableCloseBtn->OnClicked.AddUniqueDynamic(this, &UScenarioPanelWidget::OnRouteTableClose);
}

void UScenarioPanelWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);

	AScenarioControlActor* Ctrl = Control.Get();
	if (!Ctrl || !EntityText)
		return;

	Ctrl->UpdateFrame();
	UpdateWebStatus();
	UpdateTestStatus();
	if (ApiStatusText && GetWorld())
	{
		FString Status;
		if (const UScenarioApiSubsystem* Api = GetWorld()->GetSubsystem<UScenarioApiSubsystem>())
			Status = Api->GetStatusText();
		if (const UScenarioSyncSubsystem* Sync = GetWorld()->GetSubsystem<UScenarioSyncSubsystem>())
			Status += TEXT("\n") + Sync->GetStatusText();
		ApiStatusText->SetText(FText::FromString(Status));
	}
	UpdateWaypointOverlays();
	UpdateRouteTable();
	if (RouteTableLabel)
		RouteTableLabel->SetText(FText::FromString(IsRouteTableVisible() ? TEXT("Hide table") : TEXT("Points table")));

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

	if (ObstaclesLabel)
		ObstaclesLabel->SetText(FText::FromString(Entity->bAvoidObstacles ? TEXT("Obstacles: ON") : TEXT("Obstacles: OFF")));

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

// ---------------------------------------------------------------------------
// route points table

void UScenarioRouteRowHandler::OnGo()
{
	if (UScenarioPanelWidget* P = Panel.Get())
		P->RouteTableGo(Index);
}

void UScenarioRouteRowHandler::OnDelete()
{
	if (UScenarioPanelWidget* P = Panel.Get())
		P->RouteTableDelete(Index);
}

bool UScenarioPanelWidget::IsRouteTableVisible() const
{
	return RouteTable && RouteTable->GetVisibility() != ESlateVisibility::Collapsed;
}

void UScenarioPanelWidget::SetRouteTableVisible(bool bVisible)
{
	if (!RouteTable)
		return;
	RouteTable->SetVisibility(bVisible ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
	if (bVisible)
	{
		TableEntity.Reset(); // force a rebuild for the current selection
		UpdateRouteTable();
	}
}

void UScenarioPanelWidget::OnToggleRouteTable()
{
	SetRouteTableVisible(!IsRouteTableVisible());
}

void UScenarioPanelWidget::OnWaypointShowTable()
{
	SetRouteTableVisible(true);
}

void UScenarioPanelWidget::OnRouteTableClose()
{
	SetRouteTableVisible(false);
}

void UScenarioPanelWidget::SetRouteTableStatus(const FString& Text, const FLinearColor& Color)
{
	if (RouteTableStatus)
	{
		RouteTableStatus->SetText(FText::FromString(Text));
		RouteTableStatus->SetColorAndOpacity(FSlateColor(Color));
	}
}

void UScenarioPanelWidget::RebuildRouteRows(UScenarioEntityComponent* Entity)
{
	TableEntity = Entity;
	RouteRowsBox->ClearChildren();
	RowIndexTexts.Reset();
	RowLatBoxes.Reset();
	RowLonBoxes.Reset();
	RowAltTexts.Reset();
	RowHandlers.Reset();

	if (!Entity)
		return;

	UWidgetTree* Tree = WidgetTree;
	for (int32 Index = 0; Index < Entity->Route.Num(); ++Index)
	{
		UHorizontalBox* Row = Tree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
		const auto AddCell = [Tree, Row](UWidget* Content, float Width)
		{
			USizeBox* Cell = Tree->ConstructWidget<USizeBox>(USizeBox::StaticClass());
			Cell->SetWidthOverride(Width);
			Cell->AddChild(Content);
			ScenarioUI_AddToRow(Row, Cell, 6.f);
		};

		UTextBlock* IndexText = ScenarioUI_Text(Tree, FString::FromInt(Index + 1), 15, FLinearColor::White);
		UEditableTextBox* LatBox = Tree->ConstructWidget<UEditableTextBox>(UEditableTextBox::StaticClass());
		UEditableTextBox* LonBox = Tree->ConstructWidget<UEditableTextBox>(UEditableTextBox::StaticClass());
		UTextBlock* AltText = ScenarioUI_Text(Tree, TEXT("-"), 14, ScenarioUI_Dim);
		LatBox->OnTextCommitted.AddUniqueDynamic(this, &UScenarioPanelWidget::OnRouteCellCommitted);
		LonBox->OnTextCommitted.AddUniqueDynamic(this, &UScenarioPanelWidget::OnRouteCellCommitted);

		UScenarioRouteRowHandler* Handler = NewObject<UScenarioRouteRowHandler>(this);
		Handler->Panel = this;
		Handler->Index = Index;
		UButton* GoBtn = ScenarioUI_Button(Tree, TEXT("Go"));
		UButton* DelBtn = ScenarioUI_Button(Tree, TEXT("Del"));
		GoBtn->OnClicked.AddUniqueDynamic(Handler, &UScenarioRouteRowHandler::OnGo);
		DelBtn->OnClicked.AddUniqueDynamic(Handler, &UScenarioRouteRowHandler::OnDelete);

		AddCell(IndexText, 34.f);
		AddCell(LatBox, 150.f);
		AddCell(LonBox, 150.f);
		AddCell(AltText, 64.f);
		ScenarioUI_AddToRow(Row, GoBtn, 4.f);
		ScenarioUI_AddToRow(Row, DelBtn, 0.f);

		UVerticalBoxSlot* RowSlot = RouteRowsBox->AddChildToVerticalBox(Row);
		RowSlot->SetPadding(FMargin(0.f, 3.f, 0.f, 0.f));

		RowIndexTexts.Add(IndexText);
		RowLatBoxes.Add(LatBox);
		RowLonBoxes.Add(LonBox);
		RowAltTexts.Add(AltText);
		RowHandlers.Add(Handler);
	}
}

void UScenarioPanelWidget::UpdateRouteTable()
{
	if (!IsRouteTableVisible() || !RouteRowsBox)
		return;

	AScenarioControlActor* Ctrl = Control.Get();
	UScenarioEntityComponent* Entity = Ctrl ? Ctrl->GetSelectedEntity() : nullptr;

	// the table follows the selected entity and its point count
	if (Entity != TableEntity.Get() || (Entity && Entity->Route.Num() != RowLatBoxes.Num()) || (!Entity && RowLatBoxes.Num() > 0))
		RebuildRouteRows(Entity);

	if (!Entity)
	{
		RouteTableTitle->SetText(FText::FromString(TEXT("ROUTE  (no entity)")));
		return;
	}

	const FScenarioEntityState State = Entity->GetEntityState();
	RouteTableTitle->SetText(FText::FromString(FString::Printf(TEXT("ROUTE  %s   %d point(s)%s"),
		*State.EntityId, Entity->Route.Num(), Entity->bLoopRoute ? TEXT("   loop") : TEXT(""))));

	UScenarioEntityComponent* HoverEntity = nullptr;
	int32 HoverIndex = INDEX_NONE;
	Ctrl->GetHoveredWaypoint(HoverEntity, HoverIndex);

	for (int32 Index = 0; Index < RowLatBoxes.Num(); ++Index)
	{
		double Lat, Lon, Alt;
		if (!ScenarioUI_WaypointGeo(Entity, Index, Lat, Lon, Alt))
			continue;

		// never overwrite a cell the user is typing in
		const FString LatStr = FString::Printf(TEXT("%.7f"), Lat);
		const FString LonStr = FString::Printf(TEXT("%.7f"), Lon);
		if (!RowLatBoxes[Index]->HasKeyboardFocus() && RowLatBoxes[Index]->GetText().ToString() != LatStr)
			RowLatBoxes[Index]->SetText(FText::FromString(LatStr));
		if (!RowLonBoxes[Index]->HasKeyboardFocus() && RowLonBoxes[Index]->GetText().ToString() != LonStr)
			RowLonBoxes[Index]->SetText(FText::FromString(LonStr));
		RowAltTexts[Index]->SetText(FText::FromString(FString::Printf(TEXT("%.1f"), Alt)));

		// white = under the mouse in the world, green = current target
		const bool bHovered = (HoverEntity == Entity && HoverIndex == Index);
		const bool bTarget = (Index == State.WaypointIndex && !State.bRouteComplete);
		RowIndexTexts[Index]->SetText(FText::FromString(FString::Printf(TEXT("%s%d"), bTarget ? TEXT(">") : TEXT(""), Index + 1)));
		RowIndexTexts[Index]->SetColorAndOpacity(FSlateColor(bHovered ? ScenarioUI_Accent : (bTarget ? FLinearColor(0.3f, 1.f, 0.4f) : FLinearColor::White)));
	}
}

void UScenarioPanelWidget::OnRouteCellCommitted(const FText& Text, ETextCommit::Type CommitMethod)
{
	UScenarioEntityComponent* Entity = TableEntity.Get();
	if (!Entity || CommitMethod == ETextCommit::OnCleared)
		return;

	int32 Changed = 0;
	bool bBad = false;
	for (int32 Index = 0; Index < RowLatBoxes.Num() && Entity->Route.IsValidIndex(Index); ++Index)
	{
		FString LatText = RowLatBoxes[Index]->GetText().ToString();
		FString LonText = RowLonBoxes[Index]->GetText().ToString();
		FString Left, Right;
		if (LatText.Split(TEXT(","), &Left, &Right))
		{
			LatText = Left;
			LonText = Right;
		}

		double Lat, Lon;
		const FScenarioGeoPoint& Current = Entity->Route[Index];
		if (!ScenarioUI_ParseDouble(LatText, Lat) || !ScenarioUI_ParseDouble(LonText, Lon))
		{
			bBad = true;
			RowLatBoxes[Index]->SetText(FText::FromString(FString::Printf(TEXT("%.7f"), Current.Lat)));
			RowLonBoxes[Index]->SetText(FText::FromString(FString::Printf(TEXT("%.7f"), Current.Lon)));
			continue;
		}
		if (FMath::Abs(Lat - Current.Lat) < 1e-9 && FMath::Abs(Lon - Current.Lon) < 1e-9)
			continue;

		if (Entity->SetWaypointGeo(Index, Lat, Lon, /*bReplan=*/true))
		{
			++Changed;
			if (EditEntity.Get() == Entity && EditIndex == Index)
				FillWaypointEditor();
		}
		else
		{
			bBad = true;
		}
	}

	if (bBad)
		SetRouteTableStatus(TEXT("Invalid coordinates - restored (decimal degrees)"), FLinearColor(1.f, 0.4f, 0.4f));
	else if (Changed > 0)
		SetRouteTableStatus(FString::Printf(TEXT("Updated %d point(s)"), Changed), FLinearColor(0.4f, 1.f, 0.4f));
}

void UScenarioPanelWidget::RouteTableGo(int32 Index)
{
	AScenarioControlActor* Ctrl = Control.Get();
	const UScenarioEntityComponent* Entity = TableEntity.Get();
	FVector Point;
	if (Ctrl && Entity && Entity->GetWaypointWorld(Index, Point))
		Ctrl->FocusOnLocation(Point, 30.f);
}

void UScenarioPanelWidget::RouteTableDelete(int32 Index)
{
	UScenarioEntityComponent* Entity = TableEntity.Get();
	if (!Entity || !Entity->RemoveWaypoint(Index))
		return;

	// the editor's index may now point at a different waypoint
	if (EditEntity.Get() == Entity)
		OnWaypointClose();
	SetRouteTableStatus(FString::Printf(TEXT("Deleted point %d"), Index + 1), ScenarioUI_Dim);
	RebuildRouteRows(Entity);
}

void UScenarioPanelWidget::OnToggleObstacles()
{
	if (AScenarioControlActor* Ctrl = Control.Get())
		if (UScenarioEntityComponent* Entity = Ctrl->GetSelectedEntity())
			Entity->bAvoidObstacles = !Entity->bAvoidObstacles;
}

// ---------------------------------------------------------------------------
// Web interface (the gateway in <Project>/Gateway, Node.js)

namespace
{
	/** The gateway process started from this panel (kept across Play sessions of the editor). */
	FProcHandle GScenarioGatewayProc;
	FString GScenarioGatewayError;
	double GScenarioGatewayErrorAt = 0.0;
	FString GScenarioWebInfo;       // e.g. the 3D export result, shown for a while
	double GScenarioWebInfoAt = 0.0;
	FString GScenarioGatewayUrl; // cached: read from the gateway config on first use / on Start

	void ScenarioWeb_SetError(const FString& Error)
	{
		GScenarioGatewayError = Error;
		GScenarioGatewayErrorAt = FPlatformTime::Seconds();
	}

	FString ScenarioWeb_Dir()
	{
		return FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectDir(), TEXT("Gateway")));
	}

	/** https://localhost:<port> from the gateway config (https when a certificate is installed). */
	FString ScenarioWeb_ReadUrl()
	{
		const FString Dir = ScenarioWeb_Dir();
		int32 Port = 8443;
		static const TCHAR* const ConfigNames[] = { TEXT("config.json"), TEXT("config.example.json") };
		for (const TCHAR* Name : ConfigNames)
		{
			FString Text;
			if (!FFileHelper::LoadFileToString(Text, *FPaths::Combine(Dir, Name)))
				continue;
			TSharedPtr<FJsonObject> Root;
			const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Text);
			const TSharedPtr<FJsonObject>* Listen = nullptr;
			if (FJsonSerializer::Deserialize(Reader, Root) && Root.IsValid() && Root->TryGetObjectField(TEXT("listen"), Listen))
				(*Listen)->TryGetNumberField(TEXT("port"), Port);
			break;
		}
		const bool bTls = FPaths::FileExists(FPaths::Combine(Dir, TEXT("certs/server.pfx")))
			|| FPaths::FileExists(FPaths::Combine(Dir, TEXT("certs/server.crt")));
		return FString::Printf(TEXT("%s://localhost:%d"), bTls ? TEXT("https") : TEXT("http"), Port);
	}

	FString ScenarioWeb_Url()
	{
		if (GScenarioGatewayUrl.IsEmpty())
			GScenarioGatewayUrl = ScenarioWeb_ReadUrl();
		return GScenarioGatewayUrl;
	}

	bool ScenarioWeb_OwnProcessRunning()
	{
		return GScenarioGatewayProc.IsValid() && FPlatformProcess::IsProcRunning(GScenarioGatewayProc);
	}
}

void UScenarioPanelWidget::OnWebStart()
{
	GScenarioGatewayError.Reset();
	GScenarioGatewayUrl.Reset(); // re-read the config
	const UScenarioApiSubsystem* Api = GetWorld() ? GetWorld()->GetSubsystem<UScenarioApiSubsystem>() : nullptr;
	if ((Api && Api->IsGatewayConnected()) || ScenarioWeb_OwnProcessRunning())
		return; // already running (from here, a console or the background task)

	const FString Dir = ScenarioWeb_Dir();
	if (!FPaths::FileExists(FPaths::Combine(Dir, TEXT("server.js"))))
	{
		ScenarioWeb_SetError(TEXT("Gateway folder not found"));
		return;
	}

	// node.exe from PATH; hidden, detached - its output goes to Gateway/data/gateway.log
	uint32 ProcessId = 0;
	GScenarioGatewayProc = FPlatformProcess::CreateProc(TEXT("node.exe"), TEXT("server.js"),
		/*bLaunchDetached=*/true, /*bLaunchHidden=*/true, /*bLaunchReallyHidden=*/true, &ProcessId, 0, *Dir, nullptr);
	if (!GScenarioGatewayProc.IsValid())
		ScenarioWeb_SetError(TEXT("cannot start node.exe - install Node.js 22 or later"));
	else
		UE_LOG(LogTemp, Log, TEXT("Web gateway started (pid %u) in %s"), ProcessId, *Dir);
}

void UScenarioPanelWidget::OnWebOpen()
{
	FString Error;
	FPlatformProcess::LaunchURL(*ScenarioWeb_Url(), nullptr, &Error);
	if (!Error.IsEmpty())
		ScenarioWeb_SetError(Error);
}

void UScenarioPanelWidget::OnWebStop()
{
	if (ScenarioWeb_OwnProcessRunning())
	{
		FPlatformProcess::TerminateProc(GScenarioGatewayProc, /*KillTree=*/true);
		FPlatformProcess::CloseProc(GScenarioGatewayProc);
		GScenarioGatewayProc.Reset();
	}
	else
	{
		// started elsewhere (console window, background task, an earlier editor session):
		// Gateway/tools/stop.js ends it by the process id the gateway recorded
		const FString Dir = ScenarioWeb_Dir();
		FProcHandle Stopper = FPlatformProcess::CreateProc(TEXT("node.exe"), TEXT("tools/stop.js"),
			/*bLaunchDetached=*/true, /*bLaunchHidden=*/true, /*bLaunchReallyHidden=*/true, nullptr, 0, *Dir, nullptr);
		if (Stopper.IsValid())
		{
			FPlatformProcess::CloseProc(Stopper);
			GScenarioWebInfo = TEXT("stopping the gateway...");
			GScenarioWebInfoAt = FPlatformTime::Seconds();
		}
		else
		{
			ScenarioWeb_SetError(TEXT("cannot start node.exe - install Node.js 22 or later"));
		}
	}
}

void UScenarioPanelWidget::UpdateWebStatus()
{
	if (!WebStatusText)
		return;

	const UScenarioApiSubsystem* Api = GetWorld() ? GetWorld()->GetSubsystem<UScenarioApiSubsystem>() : nullptr;
	const bool bConnected = Api && Api->IsGatewayConnected();
	const bool bOwn = ScenarioWeb_OwnProcessRunning();
	if (GScenarioGatewayProc.IsValid() && !bOwn)
	{
		// started from here but already exited (port busy, bad config, missing cert passphrase...)
		int32 ReturnCode = 0;
		FPlatformProcess::GetProcReturnCode(GScenarioGatewayProc, &ReturnCode);
		FPlatformProcess::CloseProc(GScenarioGatewayProc);
		GScenarioGatewayProc.Reset();
		ScenarioWeb_SetError(FString::Printf(TEXT("gateway exited (code %d) - see Gateway\\data\\gateway.log"), ReturnCode));
		GScenarioGatewayErrorAt += 9.0; // keep this one visible ~15 s
	}

	if (!GScenarioGatewayError.IsEmpty() && FPlatformTime::Seconds() - GScenarioGatewayErrorAt > 6.0)
		GScenarioGatewayError.Reset();

	FString Text;
	FLinearColor Color = ScenarioUI_Dim;
	if (!GScenarioGatewayError.IsEmpty())
	{
		Text = GScenarioGatewayError;
		Color = FLinearColor(1.f, 0.4f, 0.4f);
	}
	else if (!GScenarioWebInfo.IsEmpty() && FPlatformTime::Seconds() - GScenarioWebInfoAt < 12.0)
	{
		Text = GScenarioWebInfo;
		Color = FLinearColor(0.4f, 1.f, 0.4f);
	}
	else if (bConnected)
	{
		Text = TEXT("running  ") + ScenarioWeb_Url();
		Color = FLinearColor(0.4f, 1.f, 0.4f);
	}
	else if (bOwn)
	{
		Text = TEXT("starting...");
		Color = ScenarioUI_Accent;
	}
	else
	{
		Text = TEXT("not running");
	}
	WebStatusText->SetText(FText::FromString(Text));
	WebStatusText->SetColorAndOpacity(FSlateColor(Color));
	if (WebStartBtn)
		WebStartBtn->SetIsEnabled(!bConnected && !bOwn);
	if (WebStopBtn)
		WebStopBtn->SetIsEnabled(bOwn || bConnected);
	if (WebOpenBtn)
		WebOpenBtn->SetIsEnabled(bConnected);
}

// ---------------------------------------------------------------------------
// fake UUT simulator (sync bus tests, Tools/syncbus/README.md)

namespace
{
	FProcHandle GScenarioTestProc;
	void* GScenarioTestOutRead = nullptr;  // child's stdout+stderr, read by us
	void* GScenarioTestOutWrite = nullptr;
	void* GScenarioTestInRead = nullptr;   // child's stdin
	void* GScenarioTestInWrite = nullptr;  // "q" asks it to say EntityRemove and exit
	FString GScenarioTestLine;             // last line it printed
	FString GScenarioTestPartial;
	FString GScenarioTestDescription;
	double GScenarioTestStopAt = 0.0;      // > 0: stop requested at this time

	bool ScenarioTest_Running()
	{
		return GScenarioTestProc.IsValid() && FPlatformProcess::IsProcRunning(GScenarioTestProc);
	}

	void ScenarioTest_ClosePipes()
	{
		FPlatformProcess::ClosePipe(GScenarioTestOutRead, GScenarioTestOutWrite);
		FPlatformProcess::ClosePipe(GScenarioTestInRead, GScenarioTestInWrite);
		GScenarioTestOutRead = GScenarioTestOutWrite = GScenarioTestInRead = GScenarioTestInWrite = nullptr;
	}

	void ScenarioTest_ReadOutput()
	{
		if (!GScenarioTestOutRead)
			return;
		const FString Chunk = FPlatformProcess::ReadPipe(GScenarioTestOutRead);
		if (Chunk.IsEmpty())
			return;
		GScenarioTestPartial += Chunk;
		TArray<FString> Lines;
		GScenarioTestPartial.ParseIntoArrayLines(Lines, /*InCullEmpty=*/true);
		const bool bEndsWithNewline = GScenarioTestPartial.EndsWith(TEXT("\n"));
		if (Lines.Num() == 0)
			return;
		for (int32 Index = 0; Index < Lines.Num() - (bEndsWithNewline ? 0 : 1); ++Index)
		{
			GScenarioTestLine = Lines[Index].TrimStartAndEnd();
			UE_LOG(LogTemp, Log, TEXT("UUT test: %s"), *GScenarioTestLine);
		}
		GScenarioTestPartial = bEndsWithNewline ? FString() : Lines.Last();
	}
}

void UScenarioPanelWidget::StartTestParticipant(const FString& ModeArgs, const FString& Description)
{
	if (ScenarioTest_Running())
		return;
	const FString Script = FPaths::Combine(FPaths::ConvertRelativePathToFull(FPaths::ProjectDir()), TEXT("Tools/syncbus/sim-participant.js"));
	if (!FPaths::FileExists(Script))
	{
		GScenarioTestLine = TEXT("Tools/syncbus/sim-participant.js not found");
		return;
	}

	ScenarioTest_ClosePipes();
	FPlatformProcess::CreatePipe(GScenarioTestOutRead, GScenarioTestOutWrite);
	FPlatformProcess::CreatePipe(GScenarioTestInRead, GScenarioTestInWrite, /*bWritePipeLocal=*/true);

	// own participant id, so a copy started from a console (uut-test) does not fight with it
	const FString Args = FString::Printf(TEXT("\"%s\" --id uut-panel %s"), *Script, *ModeArgs);
	uint32 ProcessId = 0;
	GScenarioTestProc = FPlatformProcess::CreateProc(TEXT("node.exe"), *Args,
		/*bLaunchDetached=*/false, /*bLaunchHidden=*/true, /*bLaunchReallyHidden=*/true, &ProcessId, 0,
		*FPaths::GetPath(Script), GScenarioTestOutWrite, GScenarioTestInRead);
	GScenarioTestPartial.Reset();
	GScenarioTestStopAt = 0.0;
	if (!GScenarioTestProc.IsValid())
	{
		ScenarioTest_ClosePipes();
		GScenarioTestLine = TEXT("cannot start node.exe - install Node.js 22 or later");
		return;
	}
	GScenarioTestDescription = Description;
	GScenarioTestLine = TEXT("starting...");
	UE_LOG(LogTemp, Log, TEXT("UUT test started (pid %u): node %s"), ProcessId, *Args);
}

void UScenarioPanelWidget::OnTestCircle()
{
	StartTestParticipant(TEXT(""), TEXT("UUT_01 circling near the pit"));
}

void UScenarioPanelWidget::OnTestBlock()
{
	const AScenarioControlActor* Ctrl = Control.Get();
	const UScenarioEntityComponent* Entity = Ctrl ? Ctrl->GetSelectedEntity() : nullptr;
	if (!Entity)
	{
		GScenarioTestLine = TEXT("select an entity first");
		return;
	}

	// park 20 m along the route the entity will drive (not along its body heading)
	TArray<FVector> Path;
	Entity->GetPathAhead(Path);
	if (Path.Num() < 2)
	{
		GScenarioTestLine = TEXT("the selected entity has no route ahead");
		return;
	}
	double Left = 2000.0; // cm
	FVector Point = Path.Last();
	FVector Dir = (Path.Last() - Path[Path.Num() - 2]).GetSafeNormal2D();
	for (int32 Index = 1; Index < Path.Num(); ++Index)
	{
		const FVector Segment = Path[Index] - Path[Index - 1];
		const double Length = Segment.Size2D();
		if (Length < 1.0)
			continue;
		Dir = Segment.GetSafeNormal2D();
		if (Length >= Left)
		{
			Point = Path[Index - 1] + Dir * Left;
			break;
		}
		Left -= Length;
	}

	double Lat = 0.0, Lon = 0.0, Alt = 0.0;
	if (!URealscapeGeoLibrary::WorldToGeo(this, Point, Lat, Lon, Alt))
	{
		GScenarioTestLine = TEXT("no georeference");
		return;
	}
	// world: X east, Y south -> compass heading of the travel direction; the UUT stands across it
	const double TravelHeading = FMath::RadiansToDegrees(FMath::Atan2(Dir.X, -Dir.Y));
	const double UutHeading = FMath::Fmod(TravelHeading + 90.0 + 360.0, 360.0);

	const FString Target = Entity->GetResolvedEntityId();
	StartTestParticipant(FString::Printf(TEXT("--at-geo %.9f,%.9f --heading %.1f"), Lat, Lon, UutHeading),
		FString::Printf(TEXT("UUT_01 blocking %s, 20 m along its route"), *Target));
}

void UScenarioPanelWidget::OnTestStop()
{
	if (!ScenarioTest_Running())
		return;
	// polite stop first: the script removes its entity from the bus, then exits
	if (GScenarioTestInWrite)
		FPlatformProcess::WritePipe(GScenarioTestInWrite, TEXT("q"));
	GScenarioTestStopAt = FPlatformTime::Seconds();
	GScenarioTestLine = TEXT("stopping...");
}

void UScenarioPanelWidget::UpdateTestStatus()
{
	if (!TestStatusText)
		return;

	ScenarioTest_ReadOutput();
	const bool bRunning = ScenarioTest_Running();
	if (bRunning && GScenarioTestStopAt > 0.0 && FPlatformTime::Seconds() - GScenarioTestStopAt > 2.0)
		FPlatformProcess::TerminateProc(GScenarioTestProc, /*KillTree=*/true); // did not exit by itself
	if (GScenarioTestProc.IsValid() && !bRunning)
	{
		ScenarioTest_ReadOutput();
		FPlatformProcess::CloseProc(GScenarioTestProc);
		GScenarioTestProc.Reset();
		ScenarioTest_ClosePipes();
		if (GScenarioTestStopAt > 0.0)
			GScenarioTestLine = TEXT("stopped");
		else
			GScenarioTestLine = TEXT("exited: ") + GScenarioTestLine;
		GScenarioTestStopAt = 0.0;
	}

	const FString Text = bRunning ? GScenarioTestDescription + TEXT("  |  ") + GScenarioTestLine : GScenarioTestLine;
	FLinearColor Color = ScenarioUI_Dim;
	if (bRunning)
		Color = GScenarioTestLine.StartsWith(TEXT("CONTACT")) ? FLinearColor(1.f, 0.4f, 0.4f) : FLinearColor(0.4f, 1.f, 0.4f);
	TestStatusText->SetText(FText::FromString(Text));
	TestStatusText->SetColorAndOpacity(FSlateColor(Color));
	if (TestCircleBtn)
		TestCircleBtn->SetIsEnabled(!bRunning);
	if (TestBlockBtn)
		TestBlockBtn->SetIsEnabled(!bRunning);
	if (TestStopBtn)
		TestStopBtn->SetIsEnabled(bRunning && GScenarioTestStopAt <= 0.0);
}

void UScenarioPanelWidget::OnWebExport3D()
{
	// terrain heights + model boxes for the web 3D view (Gateway/public/maps/<id>/terrain.*, objects.json)
	FString Message;
	const bool bOk = UScenarioTerrainExport::ExportForWeb(this, 1.0f, Message);
	if (bOk)
	{
		GScenarioWebInfo = Message;
		GScenarioWebInfoAt = FPlatformTime::Seconds();
	}
	else
	{
		ScenarioWeb_SetError(TEXT("3D export: ") + Message);
	}
	UE_LOG(LogTemp, Log, TEXT("Web 3D export: %s"), *Message);
}
