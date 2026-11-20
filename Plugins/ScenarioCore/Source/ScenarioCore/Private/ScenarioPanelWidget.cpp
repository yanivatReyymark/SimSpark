#include "ScenarioPanelWidget.h"

#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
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
		EntityText = ScenarioUI_Text(Tree, TEXT("Entity: -"), 15, FLinearColor::White);
		NextBtn = ScenarioUI_Button(Tree, TEXT("Next"));
		ScenarioUI_AddToRow(EntityRow, EntityText, 10.f);
		ScenarioUI_AddToRow(EntityRow, NextBtn);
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
	}

	return Super::RebuildWidget();
}

void UScenarioPanelWidget::NativeConstruct()
{
	Super::NativeConstruct();

	if (NextBtn)       NextBtn->OnClicked.AddUniqueDynamic(this, &UScenarioPanelWidget::OnNextEntity);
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
	if (SaveBtn)       SaveBtn->OnClicked.AddUniqueDynamic(this, &UScenarioPanelWidget::OnSaveScenario);
	if (LoadBtn)       LoadBtn->OnClicked.AddUniqueDynamic(this, &UScenarioPanelWidget::OnLoadScenario);
}

void UScenarioPanelWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);

	AScenarioControlActor* Ctrl = Control.Get();
	if (!Ctrl || !EntityText)
		return;

	Ctrl->UpdateFrame();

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
		EntityText->SetText(FText::FromString(TEXT("Entity: (none in level)")));
		GeoText->SetText(FText::FromString(TEXT("Add a ScenarioEntity component to an actor.")));
		MotionText->SetText(FText::GetEmpty());
		return;
	}

	const FScenarioEntityState State = Entity->GetEntityState();
	EntityText->SetText(FText::FromString(FString::Printf(TEXT("Entity: %s  [%s]"), *State.EntityId, *State.EntityType)));

	if (State.bGeoValid)
		GeoText->SetText(FText::FromString(FString::Printf(TEXT("Lat %.6f   Lon %.6f   Alt %.1f m"), State.Lat, State.Lon, State.Alt)));
	else
		GeoText->SetText(FText::FromString(TEXT("No GeoreferenceActor in level")));

	const FString RouteInfo = State.WaypointCount == 0
		? FString(TEXT("no route"))
		: State.bRouteComplete
			? FString::Printf(TEXT("route complete (%d wp)"), State.WaypointCount)
			: FString::Printf(TEXT("wp %d / %d"), State.WaypointIndex + 1, State.WaypointCount);
	MotionText->SetText(FText::FromString(FString::Printf(TEXT("Speed %.1f m/s   Heading %03.0f   %s"),
		State.SpeedMps, State.HeadingDeg, *RouteInfo)));

	SpeedValueText->SetText(FText::FromString(FString::Printf(TEXT("Cruise %.0f m/s (%.0f km/h)"), Entity->SpeedMps, Entity->SpeedMps * 3.6f)));

	const bool bEditing = Ctrl->IsRouteEditMode();
	RouteEditLabel->SetText(FText::FromString(bEditing ? TEXT("Edit route: ON") : TEXT("Edit route: OFF")));
	HintText->SetText(FText::FromString(bEditing ? TEXT("Left-click on the terrain to add waypoints") : TEXT("")));
}

void UScenarioPanelWidget::OnNextEntity()
{
	if (AScenarioControlActor* Ctrl = Control.Get())
		Ctrl->SelectNextEntity();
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
		Ctrl->FocusOnSelected();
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
