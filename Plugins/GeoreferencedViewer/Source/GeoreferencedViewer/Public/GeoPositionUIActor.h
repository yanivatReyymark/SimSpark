#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "GeoPositionUIActor.generated.h"

class UGeoPositionWidget;

/**
 * Drop this actor into the level (Place Actors panel -> search "Geo Position UI").
 * On Play it creates the geo position widget on screen and enables the mouse
 * cursor - the closest Unreal equivalent to a Unity scene Canvas.
 */
UCLASS()
class GEOREFERENCEDVIEWER_API AGeoPositionUIActor : public AActor
{
	GENERATED_BODY()

public:
	AGeoPositionUIActor();

protected:
	virtual void BeginPlay() override;

private:
	UPROPERTY() TObjectPtr<UGeoPositionWidget> Widget;
};
