#include "GeoPositionWidget.h"

#include "Blueprint/WidgetTree.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/EditableTextBox.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"
#include "GeoreferenceActor.h"
#include "Kismet/GameplayStatics.h"

namespace
{
	UTextBlock* MakeLabel(UWidgetTree* Tree, const TCHAR* Text, int32 FontSize)
	{
		UTextBlock* Label = Tree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass());
		Label->SetText(FText::FromString(Text));
		FSlateFontInfo Font = Label->GetFont();
		Font.Size = FontSize;
		Label->SetFont(Font);
		Label->SetColorAndOpacity(FSlateColor(FLinearColor::White));
		return Label;
	}
}

TSharedRef<SWidget> UGeoPositionWidget::RebuildWidget()
{
	if (WidgetTree && !WidgetTree->RootWidget)
	{
		UCanvasPanel* Root = WidgetTree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(), TEXT("Root"));
		WidgetTree->RootWidget = Root;

		// semi-transparent dark panel in the top-left corner
		UBorder* Panel = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass());
		Panel->SetBrushColor(FLinearColor(0.f, 0.f, 0.f, 0.6f));
		Panel->SetPadding(FMargin(10.f));

		UCanvasPanelSlot* PanelSlot = Root->AddChildToCanvas(Panel);
		PanelSlot->SetAnchors(FAnchors(0.f, 0.f));
		PanelSlot->SetPosition(FVector2D(20.f, 20.f));
		PanelSlot->SetAutoSize(true);

		UVerticalBox* Column = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
		Panel->SetContent(Column);

		const auto addRow = [this, Column](UWidget* Widget, float TopPad)
		{
			UVerticalBoxSlot* RowSlot = Column->AddChildToVerticalBox(Widget);
			RowSlot->SetPadding(FMargin(0.f, TopPad, 0.f, 0.f));
		};

		const auto makeField = [this](const TCHAR* Name) -> TPair<USizeBox*, UEditableTextBox*>
		{
			UEditableTextBox* Field = WidgetTree->ConstructWidget<UEditableTextBox>(UEditableTextBox::StaticClass(), Name);
			USizeBox* Sizer = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass());
			Sizer->SetWidthOverride(240.f);
			Sizer->AddChild(Field);
			return TPair<USizeBox*, UEditableTextBox*>(Sizer, Field);
		};

		addRow(MakeLabel(WidgetTree, TEXT("Latitude"), 12), 0.f);
		TPair<USizeBox*, UEditableTextBox*> Lat = makeField(TEXT("LatBox"));
		LatBox = Lat.Value;
		addRow(Lat.Key, 2.f);

		addRow(MakeLabel(WidgetTree, TEXT("Longitude"), 12), 8.f);
		TPair<USizeBox*, UEditableTextBox*> Lon = makeField(TEXT("LonBox"));
		LonBox = Lon.Value;
		addRow(Lon.Key, 2.f);

		GoButton = WidgetTree->ConstructWidget<UButton>(UButton::StaticClass(), TEXT("GoButton"));
		GoButton->AddChild(MakeLabel(WidgetTree, TEXT("Go"), 14));
		addRow(GoButton, 10.f);
	}

	return Super::RebuildWidget();
}

void UGeoPositionWidget::NativeConstruct()
{
	Super::NativeConstruct();

	if (GoButton)
		GoButton->OnClicked.AddUniqueDynamic(this, &UGeoPositionWidget::OnGoClicked);
}

void UGeoPositionWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);

	AGeoreferenceActor* Geo = GetGeoreference();
	APlayerCameraManager* Camera = UGameplayStatics::GetPlayerCameraManager(GetWorld(), 0);
	if (!Geo || !Camera || !LatBox || !LonBox)
		return;

	// Rewrite the fields ONLY when the camera has moved in X/Y (> 1 cm). While the
	// camera is still - which includes while the user is typing - the text is never
	// touched, so the Go button can read the entered values directly with no race.
	// (Lat/lon do not depend on height, so X/Y is the complete trigger.)
	const FVector CamLoc = Camera->GetCameraLocation();
	const FVector2D CamXY(CamLoc.X, CamLoc.Y);
	if (LastCameraXY.IsSet() && FVector2D::DistSquared(LastCameraXY.GetValue(), CamXY) < 1.0)
		return;
	LastCameraXY = CamXY;

	double Lat, Lon, Alt;
	Geo->WorldToGeo(CamLoc, Lat, Lon, Alt);

	// extra safety: never overwrite a field mid-typing even if the camera does move
	if (!LatBox->HasKeyboardFocus())
		LatBox->SetText(FText::FromString(FString::Printf(TEXT("%.6f"), Lat)));
	if (!LonBox->HasKeyboardFocus())
		LonBox->SetText(FText::FromString(FString::Printf(TEXT("%.6f"), Lon)));
}

bool UGeoPositionWidget::ParseDouble(const FText& Text, double& OutValue)
{
	const FString S = Text.ToString().TrimStartAndEnd();
	if (S.IsEmpty() || !S.IsNumeric())
		return false;
	OutValue = FCString::Atod(*S);
	return true;
}

void UGeoPositionWidget::OnGoClicked()
{
	AGeoreferenceActor* Geo = GetGeoreference();
	UWorld* World = GetWorld();
	if (!Geo || !World || !LatBox || !LonBox)
		return;

	// the fields hold the user's text (the tick has not touched it - camera was still)
	double Lat, Lon;
	if (!ParseDouble(LatBox->GetText(), Lat) || !ParseDouble(LonBox->GetText(), Lon))
		return;

	// XY of the destination; Z is found by tracing down onto the terrain
	const FVector Target = Geo->GeoToWorld(Lat, Lon, Geo->OriginAlt);

	double DestZ = Target.Z;
	FHitResult Hit;
	const FVector TraceStart(Target.X, Target.Y, 1.0e6);
	const FVector TraceEnd(Target.X, Target.Y, -1.0e6);
	if (World->LineTraceSingleByChannel(Hit, TraceStart, TraceEnd, ECC_Visibility))
		DestZ = Hit.ImpactPoint.Z;

	if (APawn* Pawn = UGameplayStatics::GetPlayerPawn(World, 0))
	{
		const double HeightAboveGround = 300.0;   // 3 m over the landscape
		Pawn->SetActorLocation(FVector(Target.X, Target.Y, DestZ + HeightAboveGround),
			/*bSweep=*/false, /*OutHit=*/nullptr, ETeleportType::TeleportPhysics);
	}
}

AGeoreferenceActor* UGeoPositionWidget::GetGeoreference()
{
	if (CachedGeo.IsValid())
		return CachedGeo.Get();

	if (UWorld* World = GetWorld())
	{
		for (TActorIterator<AGeoreferenceActor> It(World); It; ++It)
		{
			CachedGeo = *It;
			return *It;
		}
	}
	return nullptr;
}
