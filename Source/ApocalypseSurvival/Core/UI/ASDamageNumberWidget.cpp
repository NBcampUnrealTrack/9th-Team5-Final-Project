#include "Core/UI/ASDamageNumberWidget.h"

#include "Animation/WidgetAnimation.h"
#include "Blueprint/WidgetLayoutLibrary.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/TextBlock.h"
#include "Core/Framework/ASPlayerController.h"
#include "Core/Settings/ASLocalSettingsSubsystem.h"
#include "Core/UI/ViewModels/ASDamageNumberViewModel.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"

void UASDamageNumberEntryWidget::ShowNumber(const FASDamageNumberPresentation& Number, const float Age, const float Duration)
{
	DamageText->SetText(Number.Text);
	DamageText->SetColorAndOpacity(Number.bOwnDamage ? OwnDamageColor : OtherDamageColor);
	SetVisibility(ESlateVisibility::HitTestInvisible);
	const float AnimationDuration = PopupAnimation->GetEndTime() - PopupAnimation->GetStartTime();
	if (AnimationDuration > 0.0f)
	{
		const float Speed = AnimationDuration / Duration;
		PlayAnimation(PopupAnimation, Age * Speed, 1, EUMGSequencePlayMode::Forward, Speed, true);
	}
}

void UASDamageNumberEntryWidget::Recycle()
{
	StopAllAnimations();
	SetVisibility(ESlateVisibility::Collapsed);
}

void UASDamageNumberLayerWidget::NativeConstruct()
{
	Super::NativeConstruct();
	AASPlayerController* Controller = GetOwningPlayer<AASPlayerController>();
	ULocalPlayer* LocalPlayer = GetOwningLocalPlayer();
	if (!Controller || !LocalPlayer || !DamageNumberCanvas || !EntryWidgetClass)
	{
		return;
	}

	ViewModel = NewObject<UASDamageNumberViewModel>(this);
	NumbersChangedHandle = ViewModel->AddFieldValueChangedDelegate(
		UASDamageNumberViewModel::FFieldNotificationClassDescriptor::Numbers,
		INotifyFieldValueChanged::FFieldValueChangedDelegate::CreateWeakLambda(this,
			[this](UObject*, UE::FieldNotification::FFieldId)
	{
		if (UWorld* World = GetWorld())
		{
			RenderNumbers(GetCachedGeometry(), World->GetRealTimeSeconds());
		}
	}));
	Settings = LocalPlayer->GetSubsystem<UASLocalSettingsSubsystem>();
	if (UASLocalSettingsSubsystem* LocalSettings = Settings.Get())
	{
		ViewModel->SetMode(LocalSettings->GetDamageNumberMode());
		LocalSettings->OnDamageNumberModeChanged.AddUObject(ViewModel.Get(), &UASDamageNumberViewModel::SetMode);
	}
	BoundController = Controller;
	Controller->OnDamageNumberBatch.AddUObject(this, &UASDamageNumberLayerWidget::ReceiveNumbers);
}

void UASDamageNumberLayerWidget::NativeDestruct()
{
	if (AASPlayerController* Controller = BoundController.Get())
	{
		Controller->OnDamageNumberBatch.RemoveAll(this);
	}
	if (UASLocalSettingsSubsystem* LocalSettings = Settings.Get())
	{
		if (ViewModel)
		{
			LocalSettings->OnDamageNumberModeChanged.RemoveAll(ViewModel.Get());
		}
	}
	if (ViewModel)
	{
		ViewModel->RemoveFieldValueChangedDelegate(UASDamageNumberViewModel::FFieldNotificationClassDescriptor::Numbers,
			NumbersChangedHandle);
	}
	for (const TPair<int64, TObjectPtr<UASDamageNumberEntryWidget>>& Entry : ActiveWidgets)
	{
		Entry.Value->Recycle();
	}
	if (DamageNumberCanvas)
	{
		DamageNumberCanvas->ClearChildren();
	}
	ActiveWidgets.Reset();
	InactiveWidgets.Reset();
	ViewModel = nullptr;
	BoundController.Reset();
	Settings.Reset();
	NumbersChangedHandle.Reset();
	Super::NativeDestruct();
}

void UASDamageNumberLayerWidget::ReceiveNumbers(const TArray<FASDamageNumberEntry>& Batch)
{
	if (ViewModel && GetWorld())
	{
		ViewModel->AddNumbers(*GetWorld(), Batch, FMath::Clamp(MaxActiveNumbers, 1, 64),
			FMath::Clamp(DisplayDuration, 0.1f, 5.0f));
	}
}

void UASDamageNumberLayerWidget::NativeTick(const FGeometry& MyGeometry, const float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);
	if (ViewModel && GetWorld() && !ViewModel->GetNumbers().IsEmpty())
	{
		const double Now = GetWorld()->GetRealTimeSeconds();
		ViewModel->ExpireNumbers(Now);
		RenderNumbers(MyGeometry, Now);
	}
}

void UASDamageNumberLayerWidget::RenderNumbers(const FGeometry& Geometry, const double Now)
{
	AASPlayerController* Controller = BoundController.Get();
	if (!Controller || !ViewModel)
	{
		return;
	}
	const TArray<FASDamageNumberPresentation>& Numbers = ViewModel->GetNumbers();
	for (auto It = ActiveWidgets.CreateIterator(); It; ++It)
	{
		const int64 Id = It.Key();
		if (!Numbers.ContainsByPredicate([Id](const FASDamageNumberPresentation& Number) { return Number.Id == Id; }))
		{
			ReleaseEntry(*It.Value());
			It.RemoveCurrent();
		}
	}

	const FVector2D Size = Geometry.GetLocalSize();
	if (Size.X <= 0.0 || Size.Y <= 0.0)
	{
		return;
	}
	const float Duration = FMath::Clamp(DisplayDuration, 0.1f, 5.0f);
	for (const FASDamageNumberPresentation& Number : Numbers)
	{
		FVector2D Position;
		const bool bInViewport = UWidgetLayoutLibrary::ProjectWorldLocationToWidgetPosition(
			Controller, Number.WorldAnchor, Position, true)
			&& Position.X >= 0.0 && Position.X <= Size.X && Position.Y >= 0.0 && Position.Y <= Size.Y;
		UASDamageNumberEntryWidget* Entry = ActiveWidgets.FindRef(Number.Id);
		if (!bInViewport)
		{
			if (Entry)
			{
				ReleaseEntry(*Entry);
				ActiveWidgets.Remove(Number.Id);
			}
			continue;
		}
		if (!Entry)
		{
			if (!InactiveWidgets.IsEmpty())
			{
				Entry = InactiveWidgets.Pop(EAllowShrinking::No);
			}
			else if (ActiveWidgets.Num() < FMath::Clamp(MaxActiveNumbers, 1, 64))
			{
				Entry = CreateWidget<UASDamageNumberEntryWidget>(Controller, EntryWidgetClass);
				if (Entry)
				{
					UCanvasPanelSlot* EntrySlot = DamageNumberCanvas->AddChildToCanvas(Entry);
					EntrySlot->SetAutoSize(true);
					EntrySlot->SetAlignment(FVector2D(0.5, 1.0));
				}
			}
			if (!Entry)
			{
				continue;
			}
			ActiveWidgets.Add(Number.Id, Entry);
			Entry->ShowNumber(Number, FMath::Clamp(Duration - static_cast<float>(Number.EndTime - Now), 0.0f, Duration), Duration);
		}
		CastChecked<UCanvasPanelSlot>(Entry->Slot)->SetPosition(Position);
	}
}

void UASDamageNumberLayerWidget::ReleaseEntry(UASDamageNumberEntryWidget& Entry)
{
	Entry.Recycle();
	InactiveWidgets.Add(&Entry);
}
