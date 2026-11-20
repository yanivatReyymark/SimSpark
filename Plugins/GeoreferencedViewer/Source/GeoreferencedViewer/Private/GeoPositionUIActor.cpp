#include "GeoPositionUIActor.h"

#include "Blueprint/UserWidget.h"
#include "GameFramework/PlayerController.h"
#include "GeoPositionWidget.h"
#include "Kismet/GameplayStatics.h"

AGeoPositionUIActor::AGeoPositionUIActor()
{
	PrimaryActorTick.bCanEverTick = false;
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetActorEnableCollision(false);
}

void AGeoPositionUIActor::BeginPlay()
{
	Super::BeginPlay();

	APlayerController* PC = UGameplayStatics::GetPlayerController(GetWorld(), 0);
	if (!PC)
		return;

	Widget = CreateWidget<UGeoPositionWidget>(PC, UGeoPositionWidget::StaticClass());
	if (!Widget)
		return;

	Widget->AddToViewport(/*ZOrder=*/10);

	// mouse usable for the text fields while the game keeps receiving input
	PC->bShowMouseCursor = true;
	FInputModeGameAndUI InputMode;
	InputMode.SetHideCursorDuringCapture(false);
	PC->SetInputMode(InputMode);
}
