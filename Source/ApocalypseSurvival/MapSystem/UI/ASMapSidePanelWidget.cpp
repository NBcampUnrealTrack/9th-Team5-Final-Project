#include "MapSystem/UI/ASMapSidePanelWidget.h"

#include "Components/BackgroundBlur.h"
#include "Components/Border.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/Image.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/UniformGridPanel.h"
#include "Components/VerticalBox.h"
#include "Engine/AssetManager.h"
#include "Engine/StreamableManager.h"
#include "Engine/Texture2D.h"
#include "MapSystem/UI/ASMapEventLegendRowWidget.h"
#include "MapSystem/UI/ASMapViewModel.h"
#include "MapSystem/UI/ASMapViewModelSubsystem.h"
#include "MapSystem/UI/ASMapZoneEventRowWidget.h"

UASMapSidePanelWidget::UASMapSidePanelWidget(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
	, CountFormat(NSLOCTEXT("ASMapSidePanelWidget", "CountFormat", "남은 적 : {Remaining} / 등장한 적 : {Spawned}({Camp})"))
	, ReviveFormat(NSLOCTEXT("ASMapSidePanelWidget", "ReviveFormat", "팀 부활 {Revives}회 남음"))
	, CampFormat(NSLOCTEXT("ASMapSidePanelWidget", "CampFormat", "발견한 캠프 {Camps}곳 · 재생성 대기 {Respawning}"))
	, ChestFormat(NSLOCTEXT("ASMapSidePanelWidget", "ChestFormat", "남은 상자 {Chests}개"))
{
}

void UASMapSidePanelWidget::SetViewModel(UASMapViewModel* InViewModel)
{
	if (ViewModel == InViewModel)
	{
		return;
	}
	if (ViewModel)
	{
		ViewModel->RemoveAllFieldValueChangedDelegates(this);
	}

	ViewModel = InViewModel;
	if (ViewModel)
	{
		using FFields = UASMapViewModel::FFieldNotificationClassDescriptor;
		using FDelegate = INotifyFieldValueChanged::FFieldValueChangedDelegate;
		const FDelegate VisibilityChanged = FDelegate::CreateWeakLambda(this,
			[this](UObject*, UE::FieldNotification::FFieldId) { RenderVisibility(); });
		ViewModel->AddFieldValueChangedDelegate(FFields::GetMapSidePanelVisibility, VisibilityChanged);
		ViewModel->AddFieldValueChangedDelegate(FFields::GetNightWaveVisibility, VisibilityChanged);
		ViewModel->AddFieldValueChangedDelegate(FFields::GetZoneEventSectionVisibility, VisibilityChanged);
		const FDelegate CountsChanged = FDelegate::CreateWeakLambda(this,
			[this](UObject*, UE::FieldNotification::FFieldId) { RenderCounts(); });
		ViewModel->AddFieldValueChangedDelegate(FFields::GetNightWaveRemaining, CountsChanged);
		ViewModel->AddFieldValueChangedDelegate(FFields::NightWaveCamp, CountsChanged);
		const FDelegate MapStatusChanged = FDelegate::CreateWeakLambda(this,
			[this](UObject*, UE::FieldNotification::FFieldId) { RenderMapStatus(); });
		ViewModel->AddFieldValueChangedDelegate(FFields::TeamRevivesRemaining, MapStatusChanged);
		ViewModel->AddFieldValueChangedDelegate(FFields::DiscoveredCampCount, MapStatusChanged);
		ViewModel->AddFieldValueChangedDelegate(FFields::RespawningCampCount, MapStatusChanged);
		ViewModel->AddFieldValueChangedDelegate(FFields::KnownChestCount, MapStatusChanged);
		const FDelegate ToggleMapKeyChanged = FDelegate::CreateWeakLambda(this,
			[this](UObject*, UE::FieldNotification::FFieldId) { RenderToggleMapKey(); });
		ViewModel->AddFieldValueChangedDelegate(FFields::ToggleMapKey, ToggleMapKeyChanged);
		ViewModel->AddFieldValueChangedDelegate(FFields::ToggleMapKeyText, ToggleMapKeyChanged);
		ViewModel->AddFieldValueChangedDelegate(FFields::ZoneEventTitle, FDelegate::CreateWeakLambda(this,
			[this](UObject*, UE::FieldNotification::FFieldId) { RenderZoneEventTitle(); }));
		ViewModel->AddFieldValueChangedDelegate(FFields::ZoneEvents, FDelegate::CreateWeakLambda(this,
			[this](UObject*, UE::FieldNotification::FFieldId) { RenderZoneEvents(); }));
		ViewModel->AddFieldValueChangedDelegate(FFields::ZoneEventLegend, FDelegate::CreateWeakLambda(this,
			[this](UObject*, UE::FieldNotification::FFieldId) { RenderEventLegend(); }));
	}
	RenderCounts();
	RenderMapStatus();
	RenderToggleMapKey();
	RenderZoneEventTitle();
	RenderZoneEvents();
	RenderEventLegend();
	RenderVisibility();
}

void UASMapSidePanelWidget::NativeConstruct()
{
	Super::NativeConstruct();
	if (const UASMapEventLegendRowWidget* RowDefaults = EventLegendRowClass.GetDefaultObject(); !IsDesignTime() && RowDefaults)
	{
		const FSoftObjectPath MaterialPath = RowDefaults->GetPatternMaterialPath();
		if (!MaterialPath.IsNull())
		{
			LegendPatternLoad = UAssetManager::GetStreamableManager().RequestAsyncLoad(MaterialPath,
				FStreamableDelegate::CreateUObject(this, &UASMapSidePanelWidget::RenderEventLegend));
		}
	}
	if (!ViewModel)
	{
		const UASMapViewModelSubsystem* Subsystem = UASMapViewModelSubsystem::Get(this);
		if (UASMapViewModel* MapViewModel = Subsystem ? Subsystem->GetMapViewModel() : nullptr)
		{
			SetViewModel(MapViewModel);
			return;
		}
	}
	RenderCounts();
	RenderMapStatus();
	RenderToggleMapKey();
	RenderZoneEventTitle();
	RenderZoneEvents();
	RenderEventLegend();
	RenderVisibility();
}

void UASMapSidePanelWidget::NativeDestruct()
{
	if (LegendPatternLoad)
	{
		LegendPatternLoad->CancelHandle();
		LegendPatternLoad.Reset();
	}
	SetViewModel(nullptr);
	Super::NativeDestruct();
}

void UASMapSidePanelWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);
	if (IsVisible())
	{
		RenderPanelPosition(MyGeometry.GetLocalSize().Y);
		RenderPanelWidth();
	}
}

void UASMapSidePanelWidget::RenderVisibility()
{
	SetVisibility(ViewModel ? ViewModel->GetMapSidePanelVisibility() : ESlateVisibility::Collapsed);
	if (NightWaveBox)
	{
		NightWaveBox->SetVisibility(ViewModel ? ViewModel->GetNightWaveVisibility() : ESlateVisibility::Collapsed);
	}
	if (ZoneEventSection)
	{
		ZoneEventSection->SetVisibility(ViewModel ? ViewModel->GetZoneEventSectionVisibility() : ESlateVisibility::Collapsed);
	}
}

void UASMapSidePanelWidget::RenderCounts()
{
	if (CountText && ViewModel)
	{
		CountText->SetText(FText::FormatNamed(CountFormat,
			TEXT("Remaining"), ViewModel->GetNightWaveRemaining(),
			TEXT("Killed"), ViewModel->GetNightWaveKilled(),
			TEXT("Spawned"), ViewModel->GetNightWaveSpawned(),
			TEXT("Camp"), ViewModel->GetNightWaveCamp()));
	}
}

void UASMapSidePanelWidget::RenderMapStatus()
{
	if (!ViewModel)
	{
		return;
	}

	if (ReviveText)
	{
		ReviveText->SetText(FText::FormatNamed(ReviveFormat,
			TEXT("Revives"), ViewModel->GetTeamRevivesRemaining()));
	}
	if (CampText)
	{
		CampText->SetText(FText::FormatNamed(CampFormat,
			TEXT("Camps"), ViewModel->GetDiscoveredCampCount(),
			TEXT("Respawning"), ViewModel->GetRespawningCampCount()));
	}
	if (ChestText)
	{
		ChestText->SetText(FText::FormatNamed(ChestFormat,
			TEXT("Chests"), ViewModel->GetKnownChestCount()));
	}
}

void UASMapSidePanelWidget::RenderToggleMapKey()
{
	UTexture2D* Icon = nullptr;
	if (ToggleMapKeyIcon && ViewModel)
	{
		if (const TSoftObjectPtr<UTexture2D>* Texture = KeyIcons.Find(ViewModel->GetToggleMapKey()))
		{
			Icon = Texture->LoadSynchronous();
		}
	}
	if (ToggleMapKeyIcon)
	{
		ToggleMapKeyIcon->SetBrushFromTexture(Icon);
		ToggleMapKeyIcon->SetVisibility(Icon ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	}
	if (ToggleMapKeyChip)
	{
		ToggleMapKeyChip->SetVisibility(Icon ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
	}
	if (ToggleMapKeyText && ViewModel)
	{
		ToggleMapKeyText->SetText(ViewModel->GetToggleMapKeyText());
	}
}

void UASMapSidePanelWidget::RenderZoneEventTitle()
{
	if (ZoneEventTitleText)
	{
		ZoneEventTitleText->SetText(ViewModel ? ViewModel->GetZoneEventTitle() : FText::GetEmpty());
	}
}

void UASMapSidePanelWidget::RenderZoneEvents()
{
	const TArray<FASZoneEventPanelEntry>* Entries = ViewModel ? &ViewModel->GetZoneEvents() : nullptr;
	const int32 Count = Entries ? Entries->Num() : 0;
	if (ZoneEventEmptyText)
	{
		ZoneEventEmptyText->SetVisibility(Count == 0 ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	}
	if (!ZoneEventList)
	{
		return;
	}

	// 초 단위 상태 갱신에는 기존 행을 그대로 쓴다.
	if (ZoneEventList->GetChildrenCount() != Count)
	{
		ZoneEventList->ClearChildren();
		if (ZoneEventRowClass)
		{
			for (int32 Index = 0; Index < Count; ++Index)
			{
				UASMapZoneEventRowWidget* Row = CreateWidget<UASMapZoneEventRowWidget>(this, ZoneEventRowClass);
				if (!Row)
				{
					break;
				}
				ZoneEventList->AddChildToVerticalBox(Row);
			}
		}
	}
	for (int32 Index = 0; Index < Count; ++Index)
	{
		if (UASMapZoneEventRowWidget* Row = Cast<UASMapZoneEventRowWidget>(ZoneEventList->GetChildAt(Index)))
		{
			Row->SetEntry((*Entries)[Index]);
		}
	}
}

void UASMapSidePanelWidget::RenderEventLegend()
{
	const TArray<FASZoneEventLegendEntry>* Entries = ViewModel ? &ViewModel->GetZoneEventLegend() : nullptr;
	const int32 Count = Entries ? Entries->Num() : 0;
	if (EventLegendSection)
	{
		EventLegendSection->SetVisibility(Count == 0 ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
	}
	if (!EventLegendList)
	{
		return;
	}

	if (EventLegendList->GetChildrenCount() != Count)
	{
		EventLegendList->ClearChildren();
		if (!EventLegendRowClass)
		{
			return;
		}
		constexpr int32 Columns = 2;
		for (int32 Index = 0; Index < Count; ++Index)
		{
			UASMapEventLegendRowWidget* Row = CreateWidget<UASMapEventLegendRowWidget>(this, EventLegendRowClass);
			if (!Row)
			{
				break;
			}
			EventLegendList->AddChildToUniformGrid(Row, Index / Columns, Index % Columns);
		}
	}
	for (int32 Index = 0; Index < EventLegendList->GetChildrenCount(); ++Index)
	{
		if (UASMapEventLegendRowWidget* Row = Cast<UASMapEventLegendRowWidget>(EventLegendList->GetChildAt(Index)))
		{
			Row->SetEntry((*Entries)[Index]);
		}
	}
}

void UASMapSidePanelWidget::RenderPanelPosition(double CanvasHeight)
{
	if (!ViewModel || ViewModel->GetExpandedMapContentWidth() <= 0.0f || ViewModel->GetExpandedMapContentHeight() <= 0.0f)
	{
		return;
	}

	// 맵이 세로로 덜 채워지면 위아래 패널을 각각 맵 가장자리까지 옮긴다.
	const double InsetY = FMath::Max(0.0, CanvasHeight - ViewModel->GetExpandedMapContentHeight()) * 0.5;
	const double PanelX = -(ViewModel->GetExpandedMapContentWidth() * 0.5 + MapGap);
	UWidget* const Panels[] = { Panel, StatusPanel.Get() };
	for (UWidget* SidePanel : Panels)
	{
		UWidget* PositionedPanel = SidePanel;
		if (UBackgroundBlur* Blur = SidePanel ? Cast<UBackgroundBlur>(SidePanel->GetParent()) : nullptr)
		{
			PositionedPanel = Blur;
		}
		if (UCanvasPanelSlot* PanelSlot = PositionedPanel ? Cast<UCanvasPanelSlot>(PositionedPanel->Slot) : nullptr)
		{
			const FVector2D Position(PanelX, SidePanel == Panel ? InsetY : -InsetY);
			if (PanelSlot->GetPosition() != Position)
			{
				PanelSlot->SetPosition(Position);
			}
		}
	}
}

void UASMapSidePanelWidget::RenderPanelWidth()
{
	if (!PanelWidthBox || !StatusWidthBox || !Body || !StatusBody)
	{
		return;
	}

	// 폭이 줄어들 때도 반영되도록 SizeBox 안쪽의 콘텐츠를 잰다.
	const float ContentWidth = FMath::Max3(MinPanelContentWidth,
		static_cast<float>(Body->GetDesiredSize().X), static_cast<float>(StatusBody->GetDesiredSize().X));
	USizeBox* const WidthBoxes[] = { PanelWidthBox.Get(), StatusWidthBox.Get() };
	for (USizeBox* WidthBox : WidthBoxes)
	{
		if (!WidthBox->IsMinDesiredWidthOverride() || WidthBox->GetMinDesiredWidth() != ContentWidth)
		{
			WidthBox->SetMinDesiredWidth(ContentWidth);
		}
	}
}
