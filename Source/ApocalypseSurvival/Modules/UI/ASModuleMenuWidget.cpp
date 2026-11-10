#include "Modules/UI/ASModuleMenuWidget.h"

#include "Core/Framework/ASLobbyGameState.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "Items/UI/ASMenuStyle.h"
#include "Modules/ASModuleComponent.h"
#include "Modules/Data/ASModuleSettings.h"
#include "Modules/Persistence/ASModuleCollectionSubsystem.h"
#include "Modules/UI/ASModuleMenuSubsystem.h"
#include "Modules/UI/ASModuleLoadoutWidget.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"
#include "Styling/CoreStyle.h"

UASModuleMenuWidget::UASModuleMenuWidget(const FObjectInitializer& Initializer) : Super(Initializer)
{
	SetIsFocusable(true);
}

TSharedRef<SWidget> UASModuleMenuWidget::RebuildWidget()
{
	const FSlateBrush* WhiteBrush = FCoreStyle::Get().GetBrush(TEXT("WhiteBrush"));
	return SNew(SBorder).BorderImage(WhiteBrush).BorderBackgroundColor(FLinearColor(0, 0, 0, .65f)).Padding(40)
		.HAlign(HAlign_Center).VAlign(VAlign_Center)
		[
			SNew(SBox).WidthOverride(1040).HeightOverride(760)
			[
				SNew(SBorder).BorderImage(WhiteBrush).BorderBackgroundColor(ASMenuStyle::Background).Padding(24)
				[ SNew(SScrollBox) + SScrollBox::Slot()[ SAssignNew(Content, SVerticalBox) ] ]
			]
		];
}

void UASModuleMenuWidget::ReleaseSlateResources(bool bReleaseChildren)
{
	Super::ReleaseSlateResources(bReleaseChildren);
	Content.Reset();
	if (LoadoutWidget) LoadoutWidget->ReleaseSlateResources(bReleaseChildren);
}

void UASModuleMenuWidget::NativeConstruct()
{
	Super::NativeConstruct();
	ObserveSources();
	Refresh();
}

void UASModuleMenuWidget::NativeDestruct()
{
	if (Collection.IsValid()) Collection->OnCollectionChanged.RemoveDynamic(this, &ThisClass::Refresh);
	if (Modules.IsValid()) Modules->OnLoadoutChanged.RemoveDynamic(this, &ThisClass::Refresh);
	if (Lobby.IsValid()) Lobby->OnLobbyStateChanged.RemoveDynamic(this, &ThisClass::Refresh);
	Collection.Reset(); Modules.Reset(); Lobby.Reset();
	if (Content) Content->ClearChildren();
	Super::NativeDestruct();
}

void UASModuleMenuWidget::NativeTick(const FGeometry& Geometry, float DeltaTime)
{
	Super::NativeTick(Geometry, DeltaTime);
	// PlayerState may arrive after the menu opens on a joining client.
	ObserveSources();
}

void UASModuleMenuWidget::ObserveSources()
{
	const APlayerController* Player = GetOwningPlayer();
	UASModuleCollectionSubsystem* NewCollection = UASModuleCollectionSubsystem::Get(Player);
	UASModuleComponent* NewModules = Player && Player->PlayerState ? Player->PlayerState->FindComponentByClass<UASModuleComponent>() : nullptr;
	AASLobbyGameState* NewLobby = GetWorld() ? GetWorld()->GetGameState<AASLobbyGameState>() : nullptr;
	bool bChanged = false;
	if (Collection.Get() != NewCollection)
	{
		if (Collection.IsValid()) Collection->OnCollectionChanged.RemoveDynamic(this, &ThisClass::Refresh);
		Collection = NewCollection;
		if (NewCollection) NewCollection->OnCollectionChanged.AddUniqueDynamic(this, &ThisClass::Refresh);
		bChanged = true;
	}
	if (Modules.Get() != NewModules)
	{
		if (Modules.IsValid()) Modules->OnLoadoutChanged.RemoveDynamic(this, &ThisClass::Refresh);
		Modules = NewModules;
		if (NewModules) NewModules->OnLoadoutChanged.AddUniqueDynamic(this, &ThisClass::Refresh);
		bChanged = true;
	}
	if (Lobby.Get() != NewLobby)
	{
		if (Lobby.IsValid()) Lobby->OnLobbyStateChanged.RemoveDynamic(this, &ThisClass::Refresh);
		Lobby = NewLobby;
		if (NewLobby) NewLobby->OnLobbyStateChanged.AddUniqueDynamic(this, &ThisClass::Refresh);
		bChanged = true;
	}
	if (bChanged) Refresh();
}

FText UASModuleMenuWidget::Describe(const FASModuleInstanceData& Instance) const
{
	if (Instance.IsEmpty()) return NSLOCTEXT("Modules", "EmptySlot", "장착 없음");
	const UASModuleSettings* Settings = GetDefault<UASModuleSettings>();
	FString LookupError;
	const FASModuleBalanceRow* Row = Settings->FindModule(Instance.ModuleId, LookupError);
	FString Text = Row ? Row->DisplayName.ToString() + TEXT("\n") + Row->Description.ToString() : Instance.ModuleId.ToString();
	for (const FASModuleOptionRoll& Option : Instance.Options)
	{
		const FASModuleOptionBalanceRow* Definition = Settings->FindOption(Option.OptionId, LookupError);
		const FString Name = Definition ? Definition->DisplayName.ToString() : Option.OptionId.ToString();
		Text += FString::Printf(TEXT("\n%s %s%s"), *Name, Option.Value >= 0 ? TEXT("+") : TEXT(""), *FText::AsNumber(Option.Value).ToString());
	}
	return FText::FromString(Text);
}

void UASModuleMenuWidget::Refresh()
{
	if (!Content) return;
	if (!LoadoutWidget) LoadoutWidget = CreateWidget<UASModuleLoadoutWidget>(GetOwningPlayer());
	if (!LoadoutWidget) return;
	// Keep the shared child alive while rebuilding the surrounding lobby controls.
	const TSharedRef<SWidget> LoadoutSlate = LoadoutWidget->TakeWidget();
	Content->ClearChildren();
	const bool bEditable = UASModuleMenuSubsystem::CanEditLoadout(GetOwningPlayer());
	const auto AddText = [this](const FText& Text, FLinearColor Color)
	{
		Content->AddSlot().AutoHeight().Padding(0, 0, 0, 12)
		[ SNew(STextBlock).Text(Text).Font(FCoreStyle::GetDefaultFontStyle("Regular", 14)).ColorAndOpacity(Color).AutoWrapText(true) ];
	};
	Content->AddSlot().AutoHeight().Padding(0, 0, 0, 18)
	[
		SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().FillWidth(1)[ SNew(STextBlock).Text(NSLOCTEXT("Modules", "MenuTitle", "모듈 · U"))
			.Font(FCoreStyle::GetDefaultFontStyle("Bold", 20)).ColorAndOpacity(ASMenuStyle::Text) ]
		+ SHorizontalBox::Slot().AutoWidth()[ SNew(SButton).Text(NSLOCTEXT("Modules", "Close", "닫기 · Esc"))
			.OnClicked_Lambda([this]() { Close(); return FReply::Handled(); }) ]
	];
	AddText(bEditable ? NSLOCTEXT("Modules", "EditHint", "슬롯을 선택한 뒤 보유 모듈을 눌러 장착하세요. 변경 내용은 즉시 저장됩니다.")
		: NSLOCTEXT("Modules", "LockedHint", "현재 장착 모듈입니다. 게임 시작 후에는 변경할 수 없습니다."), ASMenuStyle::Muted);
	const TArray<FASModuleInstanceData> Equipped = bEditable && Collection.IsValid() ? Collection->GetEquippedModules()
		: Modules.IsValid() ? Modules->GetEquippedModules() : TArray<FASModuleInstanceData>();
	const int32 SlotCount = GetDefault<UASModuleSettings>()->GetSlotCount();
	SelectedSlot = FMath::Clamp(SelectedSlot, 0, SlotCount - 1);
	if (bEditable) LoadoutWidget->ShowLobbyLoadout(Equipped);
	else LoadoutWidget->ShowAppliedLoadout();
	Content->AddSlot().AutoHeight().Padding(0, 0, 0, 20)
	[ SNew(SBox).HeightOverride(bEditable ? 280.f : 460.f)[ LoadoutSlate ] ];
	if (bEditable)
	{
		TSharedRef<SHorizontalBox> SlotSelection = SNew(SHorizontalBox);
		Content->AddSlot().AutoHeight().Padding(0, 0, 0, 12)[ SlotSelection ];
		for (int32 Index = 0; Index < SlotCount; ++Index)
		{
			SlotSelection->AddSlot().FillWidth(1).Padding(0, 0, 10, 0)
			[ SNew(SButton).ContentPadding(10)
				.ButtonColorAndOpacity(Index == SelectedSlot ? ASMenuStyle::Accent : ASMenuStyle::Surface)
				.Text(FText::Format(NSLOCTEXT("Modules", "SelectSocket", "슬롯 {0} 선택"), FText::AsNumber(Index + 1)))
				.OnClicked_Lambda([this, Index]() { SelectedSlot = Index; Error = FText(); Refresh(); return FReply::Handled(); }) ];
		}
		Content->AddSlot().AutoHeight().Padding(0, 0, 0, 14)
		[ SNew(SButton).Text(NSLOCTEXT("Modules", "Unequip", "선택한 슬롯 해제"))
			.IsEnabled(Collection.IsValid() && Collection->IsProfileLoaded())
			.OnClicked_Lambda([this]() { Equip(FGuid()); return FReply::Handled(); }) ];
		AddText(NSLOCTEXT("Modules", "Owned", "보유 모듈"), ASMenuStyle::Accent);
		const TArray<FASModuleInstanceData> Owned = Collection.IsValid() ? Collection->GetOwnedModules() : TArray<FASModuleInstanceData>();
		if (Owned.IsEmpty()) AddText(NSLOCTEXT("Modules", "NoOwned", "보유한 모듈이 없습니다. 모듈을 획득하면 이곳에서 장착할 수 있습니다."), ASMenuStyle::Muted);
		for (const FASModuleInstanceData& Instance : Owned)
		{
			bool bEquipped = Equipped.ContainsByPredicate([&Instance](const auto& Item) { return Item.InstanceId == Instance.InstanceId; });
			Content->AddSlot().AutoHeight().Padding(0, 0, 0, 8)
			[ SNew(SButton).ContentPadding(12).IsEnabled(!bEquipped)
				.OnClicked_Lambda([this, Id = Instance.InstanceId]() { Equip(Id); return FReply::Handled(); })
				[ SNew(STextBlock).Text(bEquipped ? FText::Format(NSLOCTEXT("Modules", "EquippedEntry", "[장착 중] {0}"), Describe(Instance)) : Describe(Instance))
					.AutoWrapText(true).ColorAndOpacity(ASMenuStyle::Text) ] ];
		}
	}
	if (!Error.IsEmpty()) AddText(Error, ASMenuStyle::Danger);
}

void UASModuleMenuWidget::Equip(FGuid InstanceId)
{
	if (!UASModuleMenuSubsystem::CanEditLoadout(GetOwningPlayer()) || !Collection.IsValid()) { Refresh(); return; }
	FString Message;
	Error = FText();
	if (!Collection->EquipModule(SelectedSlot, InstanceId, Message)) Error = FText::FromString(Message);
	Refresh();
}

void UASModuleMenuWidget::Close()
{
	if (ULocalPlayer* Local = GetOwningLocalPlayer()) Local->GetSubsystem<UASModuleMenuSubsystem>()->CloseModuleMenu();
}

FReply UASModuleMenuWidget::NativeOnPreviewKeyDown(const FGeometry& Geometry, const FKeyEvent& Event)
{
	if (Event.GetKey() == EKeys::Escape && !Event.IsRepeat()) { Close(); return FReply::Handled(); }
	return Super::NativeOnPreviewKeyDown(Geometry, Event);
}
