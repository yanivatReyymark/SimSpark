#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "ScenarioPanelWidget.generated.h"

class AScenarioControlActor;
class UButton;
class UEditableTextBox;
class UComboBoxString;
class UTextBlock;
class UBorder;
class UCanvasPanelSlot;
class UScenarioEntityComponent;

/**
 * Scenario run-control panel, built entirely in C++ (no Widget Blueprint).
 * Top-right corner: selected entity, clock state, entity geo state, run controls,
 * speed / time-scale, route editing and camera focus.
 * Created by AScenarioControlActor.
 */
UCLASS()
class SCENARIOCORE_API UScenarioPanelWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	void InitPanel(AScenarioControlActor* InControl);

	/** Opens the waypoint coordinate editor next to the mouse (right-click on a waypoint). */
	void OpenWaypointEditor(UScenarioEntityComponent* Entity, int32 Index);

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;
	virtual void NativeConstruct() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;

	UFUNCTION() void OnNextEntity();
	UFUNCTION() void OnEntityChosen(FString SelectedItem, ESelectInfo::Type SelectionType);
	UFUNCTION() void OnPlay();
	UFUNCTION() void OnPause();
	UFUNCTION() void OnStop();
	UFUNCTION() void OnSpeedDown();
	UFUNCTION() void OnSpeedUp();
	UFUNCTION() void OnTimeDown();
	UFUNCTION() void OnTimeUp();
	UFUNCTION() void OnToggleRouteEdit();
	UFUNCTION() void OnClearRoute();
	UFUNCTION() void OnFocus();
	UFUNCTION() void OnTogglePathPlanning();
	UFUNCTION() void OnToggleNavMeshView();
	UFUNCTION() void OnSaveScenario();
	UFUNCTION() void OnLoadScenario();
	UFUNCTION() void OnWaypointApply();
	UFUNCTION() void OnWaypointDelete();
	UFUNCTION() void OnWaypointClose();

private:
	TWeakObjectPtr<AScenarioControlActor> Control;

	UPROPERTY() TObjectPtr<UTextBlock> EntityText;
	UPROPERTY() TObjectPtr<UTextBlock> ClockText;
	UPROPERTY() TObjectPtr<UTextBlock> GeoText;
	UPROPERTY() TObjectPtr<UTextBlock> MotionText;
	UPROPERTY() TObjectPtr<UTextBlock> SpeedValueText;
	UPROPERTY() TObjectPtr<UTextBlock> TimeValueText;
	UPROPERTY() TObjectPtr<UTextBlock> RouteEditLabel;
	UPROPERTY() TObjectPtr<UTextBlock> HintText;

	UPROPERTY() TObjectPtr<UButton> NextBtn;
	UPROPERTY() TObjectPtr<UComboBoxString> EntityCombo;
	/** Entity ids currently listed in the combo (rebuilt when the set changes). */
	TArray<FString> ListedEntityIds;
	void RefreshEntityCombo();
	UPROPERTY() TObjectPtr<UButton> PlayBtn;
	UPROPERTY() TObjectPtr<UButton> PauseBtn;
	UPROPERTY() TObjectPtr<UButton> StopBtn;
	UPROPERTY() TObjectPtr<UButton> SpeedDownBtn;
	UPROPERTY() TObjectPtr<UButton> SpeedUpBtn;
	UPROPERTY() TObjectPtr<UButton> TimeDownBtn;
	UPROPERTY() TObjectPtr<UButton> TimeUpBtn;
	UPROPERTY() TObjectPtr<UButton> RouteEditBtn;
	UPROPERTY() TObjectPtr<UButton> ClearRouteBtn;
	UPROPERTY() TObjectPtr<UButton> FocusBtn;
	UPROPERTY() TObjectPtr<UButton> PathModeBtn;
	UPROPERTY() TObjectPtr<UTextBlock> PathModeLabel;
	UPROPERTY() TObjectPtr<UTextBlock> PathStatusText;
	UPROPERTY() TObjectPtr<UButton> NavViewBtn;
	UPROPERTY() TObjectPtr<UTextBlock> NavViewLabel;
	UPROPERTY() TObjectPtr<UButton> SaveBtn;
	UPROPERTY() TObjectPtr<UButton> LoadBtn;
	UPROPERTY() TObjectPtr<UEditableTextBox> ScenarioNameBox;
	UPROPERTY() TObjectPtr<UTextBlock> FileStatusText;

	// hover tooltip (follows the mouse over a waypoint)
	UPROPERTY() TObjectPtr<UBorder> WaypointTip;
	UPROPERTY() TObjectPtr<UTextBlock> WaypointTipText;
	UPROPERTY() TObjectPtr<UCanvasPanelSlot> WaypointTipSlot;

	// right-click coordinate editor
	UPROPERTY() TObjectPtr<UBorder> WaypointEditor;
	UPROPERTY() TObjectPtr<UCanvasPanelSlot> WaypointEditorSlot;
	UPROPERTY() TObjectPtr<UTextBlock> WaypointEditorTitle;
	UPROPERTY() TObjectPtr<UEditableTextBox> WaypointLatBox;
	UPROPERTY() TObjectPtr<UEditableTextBox> WaypointLonBox;
	UPROPERTY() TObjectPtr<UTextBlock> WaypointEditorStatus;
	UPROPERTY() TObjectPtr<UButton> WaypointApplyBtn;
	UPROPERTY() TObjectPtr<UButton> WaypointDeleteBtn;
	UPROPERTY() TObjectPtr<UButton> WaypointCloseBtn;
	TWeakObjectPtr<UScenarioEntityComponent> EditEntity;
	int32 EditIndex = INDEX_NONE;
	void FillWaypointEditor();
	void UpdateWaypointOverlays();
};
