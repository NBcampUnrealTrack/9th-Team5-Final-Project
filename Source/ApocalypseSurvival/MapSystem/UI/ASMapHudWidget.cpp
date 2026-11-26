#include "MapSystem/UI/ASMapHudWidget.h"

#include "Blueprint/WidgetTree.h"
#include "Components/SizeBox.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Core/Framework/ASPlayerController.h"
#include "Core/UI/ASUIManagerSubsystem.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "Items/Crafting/ASCraftingComponent.h"
#include "Items/Interaction/ASItemInteractionComponent.h"
#include "MapSystem/UI/ASMapSidePanelWidget.h"
#include "MapSystem/UI/ASMapViewModel.h"
#include "MapSystem/UI/ASMapViewModelSubsystem.h"
#include "MapSystem/UI/ASZoneEffectHudWidget.h"
#include "MapSystem/Zone/ASMapFunctionLibrary.h"

DEFINE_LOG_CATEGORY_STATIC(LogASMapHudWidget, Log, All);

namespace
{
	// 뷰포트 레이어 맵 아래에 그려지는 플레이어 레이어 화면들.
	const FName PlayerLayerScreenNames[] = { TEXT("InGameMenu"), TEXT("ModuleMenu"), TEXT("GameResult") };

	bool HasOpenPlayerLayerScreen(const UUserWidget& Widget)
	{
		ULocalPlayer* LocalPlayer = Widget.GetOwningLocalPlayer();
		const UASUIManagerSubsystem* UIManager = LocalPlayer ? LocalPlayer->GetSubsystem<UASUIManagerSubsystem>() : nullptr;
		if (!UIManager)
		{
			return false;
		}
		for (const FName ScreenName : PlayerLayerScreenNames)
		{
			if (UIManager->GetScreen(ScreenName))
			{
				return true;
			}
		}
		return false;
	}

	// 맵 아래에 그려지는 메뉴나 패널이 열리면 맵을 닫아 입력을 가로채지 않게 한다.
	bool ShouldCloseExpandedMap(const UUserWidget& Widget)
	{
		if (HasOpenPlayerLayerScreen(Widget))
		{
			return true;
		}

		const AASPlayerController* Controller = Cast<AASPlayerController>(Widget.GetOwningPlayer());
		if (!Controller)
		{
			return false;
		}

		// 퀘스트 일지도 인벤토리 패널의 탭이다.
		const UASItemInteractionComponent* ItemInteraction = Controller->GetItemInteractionComponent();
		if (ItemInteraction && (ItemInteraction->IsInventoryOpen() || ItemInteraction->IsLootOpen()))
		{
			return true;
		}

		const UASCraftingComponent* Crafting = Controller->GetCraftingComponent();
		return Crafting && Crafting->IsCraftingOpen();
	}
}

TSharedRef<SWidget> UASMapHudWidget::RebuildWidget()
{
	if (WidgetTree && !WidgetTree->RootWidget)
	{
		UVerticalBox* Root = WidgetTree->ConstructWidget<UVerticalBox>();
		Root->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
		WidgetTree->RootWidget = Root;

		if (UClass* MinimapClass = MinimapWidgetClass.LoadSynchronous())
		{
			if (UUserWidget* Minimap = WidgetTree->ConstructWidget<UUserWidget>(MinimapClass))
			{
				// 미니맵 자체 설정은 유지하고 바깥 상자로 크기만 고정한다.
				USizeBox* MinimapBox = WidgetTree->ConstructWidget<USizeBox>();
				MinimapBox->SetWidthOverride(MinimapSize);
				MinimapBox->SetHeightOverride(MinimapSize);
				MinimapBox->SetContent(Minimap);
				Root->AddChildToVerticalBox(MinimapBox)->SetHorizontalAlignment(HAlign_Right);
			}
		}

		if (bShowZoneEffects)
		{
			UClass* ZoneHudClass = ZoneHudWidgetClass.LoadSynchronous();
			if (!ZoneHudClass)
			{
				ZoneHudClass = UASZoneEffectHudWidget::StaticClass();
			}
			if (UASZoneEffectHudWidget* ZoneEffects = WidgetTree->ConstructWidget<UASZoneEffectHudWidget>(
				ZoneHudClass, TEXT("ASZoneEffectHud")))
			{
				UVerticalBoxSlot* ZoneEffectsSlot = Root->AddChildToVerticalBox(ZoneEffects);
				ZoneEffectsSlot->SetPadding(FMargin(0.0f, 4.0f, 0.0f, 0.0f));
				ZoneEffectsSlot->SetHorizontalAlignment(HAlign_Fill);
			}
		}
	}
	return Super::RebuildWidget();
}

void UASMapHudWidget::NativeConstruct()
{
	Super::NativeConstruct();

	// 디자이너에서는 구역이 없어도 배치를 확인할 수 있게 표시한다.
	const UWorld* World = GetWorld();
	const bool bHideHud = !IsDesignTime() && World && World->IsGameWorld()
		&& !UASMapFunctionLibrary::LevelHasMapZones(this);
	SetVisibility(bHideHud ? ESlateVisibility::Collapsed : ESlateVisibility::SelfHitTestInvisible);

	APlayerController* OwningPlayer = GetOwningPlayer();
	if (!bHideHud && !IsDesignTime() && OwningPlayer && OwningPlayer->IsLocalPlayerController() && !ExpandedMapWidget)
	{
		// 맵 중심을 화면 너비의 58% 지점으로 옮기고, 패널과 같은 앵커를 사용한다.
		const FAnchors ExpandedMapAnchors(0.22f, 0.08f, 0.94f, 0.82f);
		if (UClass* ExpandedMapClass = ExpandedMapWidgetClass.LoadSynchronous())
		{
			ExpandedMapWidget = CreateWidget<UUserWidget>(OwningPlayer, ExpandedMapClass);
			if (ExpandedMapWidget)
			{
				// 팀 HUD(뷰포트 레이어, 인벤토리 바 10)보다 위에 그린다.
				// 맵 아래에 그려지는 메뉴나 패널이 열려 있으면 NativeTick에서 맵을 닫는다.
				ExpandedMapWidget->AddToViewport(15);
				// 위치·크기 설정은 앵커를 좌상단으로 되돌리므로 늘이는 앵커만 지정한다.
				// 위쪽 낮·밤 표시(약 6%)와 아래쪽 초상화·체력 바(약 88%부터)를 비켜 둔다.
				ExpandedMapWidget->SetAnchorsInViewport(ExpandedMapAnchors);
				ExpandedMapWidget->SetVisibility(ESlateVisibility::Collapsed);
			}
		}

		if (ExpandedMapWidget && !bMapSidePanelWidgetClassLoadFailed)
		{
			if (UClass* MapSidePanelClass = MapSidePanelWidgetClass.LoadSynchronous())
			{
				MapSidePanelWidget = CreateWidget<UASMapSidePanelWidget>(OwningPlayer, MapSidePanelClass);
			}
			else
			{
				bMapSidePanelWidgetClassLoadFailed = true;
				UE_LOG(LogASMapHudWidget, Warning, TEXT("Failed to load map side panel widget class: %s"),
					*MapSidePanelWidgetClass.ToString());
			}

			if (MapSidePanelWidget)
			{
				MapSidePanelWidget->SetVisibility(ESlateVisibility::Collapsed);
				MapSidePanelWidget->AddToViewport(16);
				MapSidePanelWidget->SetAnchorsInViewport(ExpandedMapAnchors);
				const UASMapViewModelSubsystem* Subsystem = UASMapViewModelSubsystem::Get(this);
				if (UASMapViewModel* ViewModel = Subsystem ? Subsystem->GetMapViewModel() : nullptr)
				{
					MapSidePanelWidget->SetViewModel(ViewModel);
				}
			}
		}
	}
}

void UASMapHudWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);

	if (ExpandedMapWidget)
	{
		// 뷰모델이 HUD보다 늦게 생성될 수 있어 매 틱 조회한다.
		const UASMapViewModelSubsystem* Subsystem = UASMapViewModelSubsystem::Get(this);
		UASMapViewModel* ViewModel = Subsystem ? Subsystem->GetMapViewModel() : nullptr;
		if (ViewModel && ViewModel->IsExpandedMapOpen() && ShouldCloseExpandedMap(*this))
		{
			ViewModel->SetExpandedMapOpen(false);
		}
		const ESlateVisibility TargetVisibility = ViewModel ? ViewModel->GetExpandedMapVisibility() : ESlateVisibility::Collapsed;
		if (ExpandedMapWidget->GetVisibility() != TargetVisibility)
		{
			ExpandedMapWidget->SetVisibility(TargetVisibility);
		}
		if (ViewModel && MapSidePanelWidget && !MapSidePanelWidget->HasViewModel())
		{
			MapSidePanelWidget->SetViewModel(ViewModel);
		}
	}
}

void UASMapHudWidget::NativeDestruct()
{
	if (MapSidePanelWidget)
	{
		MapSidePanelWidget->RemoveFromParent();
		MapSidePanelWidget = nullptr;
	}
	if (ExpandedMapWidget)
	{
		ExpandedMapWidget->RemoveFromParent();
		ExpandedMapWidget = nullptr;
	}

	Super::NativeDestruct();
}
