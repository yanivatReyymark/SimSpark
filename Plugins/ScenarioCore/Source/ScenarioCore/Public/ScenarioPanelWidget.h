#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "ScenarioPanelWidget.generated.h"

class AScenarioControlActor;
class UButton;
class UEditableTextBox;
class UTextBlock;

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

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;
	virtual void NativeConstruct() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;

	UFUNCTION() void OnNextEntity();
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
	UFUNCTION() void OnSaveScenario();
	UFUNCTION() void OnLoadScenario();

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
	UPROPERTY() TObjectPtr<UButton> SaveBtn;
	UPROPERTY() TObjectPtr<UButton> LoadBtn;
	UPROPERTY() TObjectPtr<UEditableTextBox> ScenarioNameBox;
	UPROPERTY() TObjectPtr<UTextBlock> FileStatusText;
};
