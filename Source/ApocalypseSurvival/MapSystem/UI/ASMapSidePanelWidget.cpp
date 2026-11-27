#include "MapSystem/UI/ASMapSidePanelWidget.h"

#include "Components/CanvasPanelSlot.h"
#include "Components/TextBlock.h"
#include "MapSystem/UI/ASMapViewModel.h"
#include "MapSystem/UI/ASMapViewModelSubsystem.h"

UASMapSidePanelWidget::UASMapSidePanelWidget(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
	, CountFormat(NSLOCTEXT("ASMapSidePanelWidget", "CountFormat", "남은 적 {Remaining}\n처치 {Killed} / 등장 {Spawned}"))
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
		const FDelegate CountsChanged = FDelegate::CreateWeakLambda(this,
			[this](UObject*, UE::FieldNotification::FFieldId) { RenderCounts(); });
		ViewModel->AddFieldValueChangedDelegate(FFields::GetNightWaveRemaining, CountsChanged);
		const FDelegate MapStatusChanged = FDelegate::CreateWeakLambda(this,
			[this](UObject*, UE::FieldNotification::FFieldId) { RenderMapStatus(); });
		ViewModel->AddFieldValueChangedDelegate(FFields::TeamRevivesRemaining, MapStatusChanged);
		ViewModel->AddFieldValueChangedDelegate(FFields::DiscoveredCampCount, MapStatusChanged);
		ViewModel->AddFieldValueChangedDelegate(FFields::RespawningCampCount, MapStatusChanged);
		ViewModel->AddFieldValueChangedDelegate(FFields::KnownChestCount, MapStatusChanged);
		ViewModel->AddFieldValueChangedDelegate(FFields::ToggleMapKeyText, FDelegate::CreateWeakLambda(this,
			[this](UObject*, UE::FieldNotification::FFieldId) { RenderToggleMapKey(); }));
	}
	RenderCounts();
	RenderMapStatus();
	RenderToggleMapKey();
	RenderVisibility();
}

void UASMapSidePanelWidget::NativeConstruct()
{
	Super::NativeConstruct();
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
	RenderVisibility();
}

void UASMapSidePanelWidget::NativeDestruct()
{
	SetViewModel(nullptr);
	Super::NativeDestruct();
}

void UASMapSidePanelWidget::RenderVisibility()
{
	RenderPanelPosition();
	SetVisibility(ViewModel ? ViewModel->GetMapSidePanelVisibility() : ESlateVisibility::Collapsed);
	if (NightWaveBox)
	{
		NightWaveBox->SetVisibility(ViewModel ? ViewModel->GetNightWaveVisibility() : ESlateVisibility::Collapsed);
	}
}

void UASMapSidePanelWidget::RenderCounts()
{
	if (CountText && ViewModel)
	{
		CountText->SetText(FText::FormatNamed(CountFormat,
			TEXT("Remaining"), ViewModel->GetNightWaveRemaining(),
			TEXT("Killed"), ViewModel->GetNightWaveKilled(),
			TEXT("Spawned"), ViewModel->GetNightWaveSpawned()));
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
	if (ToggleMapKeyText && ViewModel)
	{
		ToggleMapKeyText->SetText(ViewModel->GetToggleMapKeyText());
	}
}

void UASMapSidePanelWidget::RenderPanelPosition()
{
	const float ContentWidth = ViewModel ? ViewModel->GetExpandedMapContentWidth() : 0.0f;
	if (ContentWidth <= 0.0f || !Panel)
	{
		return;
	}

	if (UCanvasPanelSlot* PanelSlot = Cast<UCanvasPanelSlot>(Panel->Slot))
	{
		FVector2D Position = PanelSlot->GetPosition();
		Position.X = -(ContentWidth * 0.5f + MapGap);
		PanelSlot->SetPosition(Position);
	}
}
