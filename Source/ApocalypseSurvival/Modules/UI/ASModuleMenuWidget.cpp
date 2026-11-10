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
#include "Modules/Persistence/ASPlayerProfileComponent.h"
#include "Modules/UI/ASModuleMenuSubsystem.h"
#include "Modules/UI/ASModuleLoadoutWidget.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SScaleBox.h"
#include "Widgets/Layout/SUniformGridPanel.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"
#include "Styling/CoreStyle.h"
#include "Engine/Texture2D.h"

namespace
{
const FSlateBrush* WhiteBrush() { return FCoreStyle::Get().GetBrush(TEXT("WhiteBrush")); }

TSharedRef<STextBlock> Label(const FText& Text, int32 Size = 14, FLinearColor Color = ASMenuStyle::Text, bool bBold = false)
{
	return SNew(STextBlock).Text(Text).Font(FCoreStyle::GetDefaultFontStyle(bBold ? "Bold" : "Regular", Size))
		.ColorAndOpacity(Color).AutoWrapText(true);
}

FText CategoryName(EASModuleCategory Category)
{
	switch (Category)
	{
	case EASModuleCategory::Attack: return NSLOCTEXT("Modules", "AttackCategory", "공격");
	case EASModuleCategory::Skill: return NSLOCTEXT("Modules", "SkillCategory", "스킬");
	case EASModuleCategory::Survival: return NSLOCTEXT("Modules", "SurvivalCategory", "생존");
	default: return NSLOCTEXT("Modules", "UtilityCategory", "유틸리티");
	}
}

const FButtonStyle& ModuleButtonStyle()
{
	static const FButtonStyle Style = []()
	{
		FButtonStyle Result;
		const auto Brush = [](FLinearColor Color) { FSlateBrush Value = *WhiteBrush(); Value.TintColor = Color; return Value; };
		Result.SetNormal(Brush(ASMenuStyle::Surface));
		Result.SetHovered(Brush(FLinearColor(.09f, .1f, .085f)));
		Result.SetPressed(Brush(FLinearColor(.14f, .13f, .09f)));
		Result.SetDisabled(Brush(ASMenuStyle::Background));
		Result.SetNormalForeground(ASMenuStyle::Text);
		Result.SetHoveredForeground(ASMenuStyle::Text);
		Result.SetPressedForeground(ASMenuStyle::Accent);
		Result.SetDisabledForeground(ASMenuStyle::Muted);
		return Result;
	}();
	return Style;
}

TSharedRef<SWidget> Panel(const TSharedRef<SWidget>& Child, FMargin Padding = FMargin(20))
{
	return SNew(SBorder).BorderImage(WhiteBrush()).BorderBackgroundColor(ASMenuStyle::Line).Padding(1)
		[ SNew(SBorder).BorderImage(WhiteBrush()).BorderBackgroundColor(ASMenuStyle::Background).Padding(Padding)[Child] ];
}
}

UASModuleMenuWidget::UASModuleMenuWidget(const FObjectInitializer& Initializer) : Super(Initializer)
{
	SetIsFocusable(true);
}

TSharedRef<SWidget> UASModuleMenuWidget::RebuildWidget()
{
	return SNew(SBorder).BorderImage(WhiteBrush()).BorderBackgroundColor(FLinearColor(0, 0, 0, .78f)).Padding(24)
		.HAlign(HAlign_Fill).VAlign(VAlign_Fill)
		[
			SNew(SScaleBox).Stretch(EStretch::ScaleToFit).StretchDirection(EStretchDirection::DownOnly)
			.HAlign(HAlign_Center).VAlign(VAlign_Center)
			[
				SNew(SBox).WidthOverride(1480).HeightOverride(900)
				[
					SNew(SBorder).BorderImage(WhiteBrush()).BorderBackgroundColor(ASMenuStyle::Background).Padding(28)
					[ SAssignNew(Content, SVerticalBox) ]
				]
			]
		];
}

void UASModuleMenuWidget::ReleaseSlateResources(bool bReleaseChildren)
{
	Super::ReleaseSlateResources(bReleaseChildren);
	Content.Reset();
	InventoryScroll.Reset();
	IconBrushes.Reset();
	IconTextures.Reset();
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
	if (Profile.IsValid()) Profile->OnProfileChanged.RemoveDynamic(this, &ThisClass::Refresh);
	Collection.Reset(); Modules.Reset(); Lobby.Reset(); Profile.Reset();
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
	UASPlayerProfileComponent* NewProfile = Player && Player->PlayerState ? Player->PlayerState->FindComponentByClass<UASPlayerProfileComponent>() : nullptr;
	bool bChanged = false;
	if (Profile.Get() != NewProfile)
	{
		if (Profile.IsValid()) Profile->OnProfileChanged.RemoveDynamic(this, &ThisClass::Refresh);
		Profile = NewProfile;
		if (NewProfile) NewProfile->OnProfileChanged.AddUniqueDynamic(this, &ThisClass::Refresh);
		bChanged = true;
	}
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

TArray<FASModuleInstanceData> UASModuleMenuWidget::GetDisplayedLoadout() const
{
	if (UASModuleMenuSubsystem::CanEditLoadout(GetOwningPlayer()) && Collection.IsValid())
	{
		if (Profile.IsValid() && Profile->GetModuleSyncState() == EASModuleLoadoutSyncState::Failed)
			return Profile->GetLobbyDisplayModules();
		return Collection->GetEquippedModules();
	}
	return Modules.IsValid() ? Modules->GetEquippedModules() : TArray<FASModuleInstanceData>();
}

const FSlateBrush* UASModuleMenuWidget::GetModuleIcon(FName ModuleId)
{
	if (const TSharedPtr<FSlateBrush>* Existing = IconBrushes.Find(ModuleId)) return Existing->Get();
	FString LookupError;
	const FASModuleBalanceRow* Row = GetDefault<UASModuleSettings>()->FindModule(ModuleId, LookupError);
	UTexture2D* Texture = Row ? Row->Icon.LoadSynchronous() : nullptr;
	if (!Texture) return nullptr;
	IconTextures.Add(ModuleId, Texture);
	TSharedPtr<FSlateBrush> Brush = MakeShared<FSlateBrush>();
	Brush->SetResourceObject(Texture);
	Brush->ImageSize = FVector2D(64);
	Brush->DrawAs = ESlateBrushDrawType::Image;
	IconBrushes.Add(ModuleId, Brush);
	return Brush.Get();
}

void UASModuleMenuWidget::SelectModule(FGuid InstanceId)
{
	SelectedModuleId = InstanceId;
	Error = FText();
	Refresh();
	SetUserFocus(GetOwningPlayer());
}

void UASModuleMenuWidget::SelectSlot(int32 SlotIndex)
{
	if (!UASModuleMenuSubsystem::CanEditLoadout(GetOwningPlayer())
		|| SlotIndex < 0 || SlotIndex >= GetDefault<UASModuleSettings>()->GetSlotCount()) return;
	SelectedSlot = SlotIndex;
	const auto Equipped = GetDisplayedLoadout();
	if (Equipped.IsValidIndex(SlotIndex) && !Equipped[SlotIndex].IsEmpty()) SelectedModuleId = Equipped[SlotIndex].InstanceId;
	Error = FText();
	Refresh();
	SetUserFocus(GetOwningPlayer());
}

bool UASModuleMenuWidget::CanEquipSelectedModule() const
{
	if (!UASModuleMenuSubsystem::CanEditLoadout(GetOwningPlayer()) || !Profile.IsValid()
		|| !Collection.IsValid() || !Collection->IsProfileLoaded() || !SelectedModuleId.IsValid()) return false;
	const auto SyncState = Profile->GetModuleSyncState();
	if (SyncState == EASModuleLoadoutSyncState::NotReady || SyncState == EASModuleLoadoutSyncState::Pending) return false;
	const auto Owned = Collection->GetOwnedModules();
	const auto* Selected = Owned.FindByPredicate([this](const auto& Item) { return Item.InstanceId == SelectedModuleId; });
	if (!Selected) return false;
	const UASModuleSettings* Settings = GetDefault<UASModuleSettings>();
	if (SelectedSlot < 0 || SelectedSlot >= Settings->GetSlotCount()) return false;
	FString LookupError;
	const auto* SelectedRow = Settings->FindModule(Selected->ModuleId, LookupError);
	if (!SelectedRow) return false;
	const auto Equipped = GetDisplayedLoadout();
	for (int32 Index = 0; Index < Equipped.Num(); ++Index)
	{
		if (Equipped[Index].IsEmpty()) continue;
		if (Equipped[Index].InstanceId == SelectedModuleId) return false;
		const auto* Other = Settings->FindModule(Equipped[Index].ModuleId, LookupError);
		if (Index != SelectedSlot && Other && Other->GetCoreEffectIdentity() == SelectedRow->GetCoreEffectIdentity()) return false;
	}
	return true;
}

void UASModuleMenuWidget::EquipSelectedModule()
{
	if (CanEquipSelectedModule()) Equip(SelectedModuleId);
}

void UASModuleMenuWidget::Refresh()
{
	if (!Content) return;
	if (!LoadoutWidget) LoadoutWidget = CreateWidget<UASModuleLoadoutWidget>(GetOwningPlayer());
	if (!LoadoutWidget) return;
	LoadoutWidget->OnSlotSelected.BindUObject(this, &ThisClass::SelectSlot);
	const TSharedRef<SWidget> LoadoutSlate = LoadoutWidget->TakeWidget();
	const float PreviousScroll = InventoryScroll ? InventoryScroll->GetScrollOffset() : 0.f;
	Content->ClearChildren();
	InventoryScroll.Reset();

	const bool bEditable = UASModuleMenuSubsystem::CanEditLoadout(GetOwningPlayer());
	const auto SyncState = Profile.IsValid() ? Profile->GetModuleSyncState() : EASModuleLoadoutSyncState::NotReady;
	const bool bCanSubmit = bEditable && SyncState != EASModuleLoadoutSyncState::NotReady
		&& SyncState != EASModuleLoadoutSyncState::Pending && Collection.IsValid() && Collection->IsProfileLoaded();
	const auto Equipped = GetDisplayedLoadout();
	const int32 SlotCount = GetDefault<UASModuleSettings>()->GetSlotCount();
	SelectedSlot = FMath::Clamp(SelectedSlot, 0, SlotCount - 1);
	LoadoutWidget->SetSidebarLayout(true, bEditable ? SelectedSlot : INDEX_NONE);
	if (bEditable) LoadoutWidget->ShowLobbyLoadout(Equipped);
	else LoadoutWidget->ShowAppliedLoadout();

	TArray<FASModuleInstanceData> Available = bEditable && Collection.IsValid() ? Collection->GetOwnedModules() : Equipped;
	Available.RemoveAll([](const FASModuleInstanceData& Item) { return Item.IsEmpty(); });
	const FASModuleInstanceData* Selected = Available.FindByPredicate([this](const auto& Item) { return Item.InstanceId == SelectedModuleId; });
	if (!Selected && !Available.IsEmpty()) { SelectedModuleId = Available[0].InstanceId; Selected = &Available[0]; }
	if (!Selected) SelectedModuleId.Invalidate();
	const UASModuleSettings* Settings = GetDefault<UASModuleSettings>();
	FString LookupError;
	const FASModuleBalanceRow* SelectedRow = Selected ? Settings->FindModule(Selected->ModuleId, LookupError) : nullptr;
	const bool bSelectedEquipped = Selected && Equipped.ContainsByPredicate([this](const auto& Item) { return Item.InstanceId == SelectedModuleId; });
	bool bDuplicateCore = false;
	if (SelectedRow) for (int32 Index = 0; Index < Equipped.Num(); ++Index)
	{
		if (Index == SelectedSlot || Equipped[Index].IsEmpty()) continue;
		const FASModuleBalanceRow* Other = Settings->FindModule(Equipped[Index].ModuleId, LookupError);
		bDuplicateCore |= Other && Other->GetCoreEffectIdentity() == SelectedRow->GetCoreEffectIdentity();
	}

	Content->AddSlot().AutoHeight().Padding(0, 0, 0, 22)
	[
		SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().FillWidth(1)
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight()[Label(NSLOCTEXT("Modules", "LayoutTitle", "모듈 장착"), 28, ASMenuStyle::Text, true)]
			+ SVerticalBox::Slot().AutoHeight().Padding(0, 6, 0, 0)
			[Label(bEditable ? NSLOCTEXT("Modules", "LayoutSubtitle", "장착 슬롯과 보유 모듈을 비교해 출격을 준비하세요.")
				: NSLOCTEXT("Modules", "LayoutLockedSubtitle", "이번 출격에 적용된 모듈과 효과를 확인하세요."), 14, ASMenuStyle::Muted)]
		]
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Top)
		[SNew(SButton).ButtonStyle(&ModuleButtonStyle()).ContentPadding(FMargin(18, 12))
			.Text(NSLOCTEXT("Modules", "Close", "닫기 · Esc"))
			.OnClicked_Lambda([this]() { Close(); return FReply::Handled(); })]
	];

	TSharedRef<SVerticalBox> Left = SNew(SVerticalBox);
	if (bEditable)
	{
		Left->AddSlot().AutoHeight().Padding(0, 0, 0, 12)
			[Label(NSLOCTEXT("Modules", "ChooseSocketCard", "교체할 모듈칸을 클릭하세요."), 13, ASMenuStyle::Accent)];
	}
	Left->AddSlot().FillHeight(1)[LoadoutSlate];
	if (bEditable)
	{
		Left->AddSlot().AutoHeight().Padding(0, 16, 0, 0)
		[SNew(SButton).ButtonStyle(&ModuleButtonStyle()).ContentPadding(12)
			.Text(NSLOCTEXT("Modules", "Unequip", "선택한 슬롯 해제"))
			.IsEnabled(bCanSubmit && Equipped.IsValidIndex(SelectedSlot) && !Equipped[SelectedSlot].IsEmpty())
			.OnClicked_Lambda([this]() { Equip(FGuid()); return FReply::Handled(); })];
	}

	TSharedRef<SVerticalBox> Right = SNew(SVerticalBox);
	TSharedRef<STextBlock> CountLabel = Label(FText::Format(NSLOCTEXT("Modules", "OwnedCount", "{0}개"), FText::AsNumber(Available.Num())), 13, ASMenuStyle::Muted);
	CountLabel->SetAutoWrapText(false);
	Right->AddSlot().AutoHeight().Padding(0, 0, 0, 12)
	[
		SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().FillWidth(1)[Label(bEditable ? NSLOCTEXT("Modules", "OwnedGrid", "보유 모듈") : NSLOCTEXT("Modules", "RunGrid", "이번 출격 모듈"), 18, ASMenuStyle::Text, true)]
		+ SHorizontalBox::Slot().AutoWidth()[CountLabel]
	];
	TSharedRef<SUniformGridPanel> Grid = SNew(SUniformGridPanel).SlotPadding(FMargin(5));
	const int32 Columns = 8;
	const int32 VisibleCells = FMath::Max(32, FMath::DivideAndRoundUp(Available.Num(), Columns) * Columns);
	for (int32 Index = 0; Index < VisibleCells; ++Index)
	{
		if (!Available.IsValidIndex(Index))
		{
			Grid->AddSlot(Index % Columns, Index / Columns)
			[SNew(SBox).WidthOverride(88).HeightOverride(106)
				[SNew(SBorder).BorderImage(WhiteBrush()).BorderBackgroundColor(FLinearColor(.032f, .035f, .032f)).Padding(1)
					[SNew(SBorder).BorderImage(WhiteBrush()).BorderBackgroundColor(FLinearColor(.023f, .026f, .024f))]]];
			continue;
		}
		const auto& Instance = Available[Index];
		const auto* Row = Settings->FindModule(Instance.ModuleId, LookupError);
		const FText Name = Row ? Row->DisplayName : FText::FromName(Instance.ModuleId);
		const FSlateBrush* Icon = GetModuleIcon(Instance.ModuleId);
		const bool bEquipped = Equipped.ContainsByPredicate([&Instance](const auto& Item) { return Item.InstanceId == Instance.InstanceId; });
		const bool bSelected = Instance.InstanceId == SelectedModuleId;
		TSharedRef<SVerticalBox> Tile = SNew(SVerticalBox);
		Tile->AddSlot().AutoHeight().HAlign(HAlign_Right)
			[Label(bEquipped ? NSLOCTEXT("Modules", "EquippedBadge", "장착") : FText::GetEmpty(), 10, ASMenuStyle::Accent)];
		TSharedRef<SBox> IconBox = SNew(SBox).WidthOverride(54).HeightOverride(48).HAlign(HAlign_Center).VAlign(VAlign_Center);
		if (Icon) IconBox->SetContent(SNew(SImage).Image(Icon));
		else IconBox->SetContent(Label(Row ? ::CategoryName(Row->Category) : FText::FromString(TEXT("?")), 15, ASMenuStyle::Accent, true));
		Tile->AddSlot().FillHeight(1).HAlign(HAlign_Center).VAlign(VAlign_Center)[IconBox];
		TSharedRef<STextBlock> TileName = Label(Name, 11, ASMenuStyle::Text);
		TileName->SetJustification(ETextJustify::Center);
		TileName->SetWrapTextAt(70.f);
		Tile->AddSlot().AutoHeight().HAlign(HAlign_Center)
			[TileName];
		Grid->AddSlot(Index % Columns, Index / Columns)
		[SNew(SBox).WidthOverride(88).HeightOverride(106)
			[SNew(SBorder).BorderImage(WhiteBrush()).BorderBackgroundColor(bSelected ? ASMenuStyle::Accent : ASMenuStyle::Line).Padding(bSelected ? 2.f : 1.f)
				[SNew(SButton).ButtonStyle(&ModuleButtonStyle()).ContentPadding(7).ToolTipText(Describe(Instance))
					.OnClicked_Lambda([this, Id = Instance.InstanceId]() { SelectModule(Id); return FReply::Handled(); })[Tile]]]];
	}
	Right->AddSlot().FillHeight(1).Padding(0, 0, 0, 16)
		[Panel(SAssignNew(InventoryScroll, SScrollBox).ScrollBarAlwaysVisible(true) + SScrollBox::Slot()[Grid], FMargin(6))];
	InventoryScroll->SetScrollOffset(PreviousScroll);

	TSharedRef<SVerticalBox> Details = SNew(SVerticalBox);
	if (Selected)
	{
		Details->AddSlot().AutoHeight().Padding(0, 0, 0, 6)
			[Label(SelectedRow ? ::CategoryName(SelectedRow->Category) : NSLOCTEXT("Modules", "UnknownModule", "모듈 정보 없음"), 12, ASMenuStyle::Accent)];
		Details->AddSlot().AutoHeight().Padding(0, 0, 0, 14)
			[Label(SelectedRow ? SelectedRow->DisplayName : FText::FromName(Selected->ModuleId), 22, ASMenuStyle::Text, true)];
		TSharedRef<SVerticalBox> Effects = SNew(SVerticalBox);
		Effects->AddSlot().AutoHeight().Padding(0, 0, 0, 8)
			[Label(SelectedRow ? SelectedRow->Description : FText::GetEmpty(), 15)];
		for (const auto& Option : Selected->Options)
		{
			const auto* Definition = Settings->FindOption(Option.OptionId, LookupError);
			Effects->AddSlot().AutoHeight().Padding(0, 3)
				[Label(FText::Format(NSLOCTEXT("Modules", "DetailOption", "{0}  {1}{2}"), Definition ? Definition->DisplayName : FText::FromName(Option.OptionId),
					FText::FromString(Option.Value >= 0 ? TEXT("+") : TEXT("")), FText::AsNumber(Option.Value)), 14, ASMenuStyle::Accent)];
		}
		Details->AddSlot().FillHeight(1)[SNew(SScrollBox) + SScrollBox::Slot()[Effects]];
		if (bEditable)
		{
			Details->AddSlot().AutoHeight().Padding(0, 14, 0, 0)
			[SNew(SButton).ButtonStyle(&ModuleButtonStyle()).ContentPadding(FMargin(18, 12))
				.IsEnabled(CanEquipSelectedModule())
				.Text(bSelectedEquipped ? NSLOCTEXT("Modules", "AlreadyEquipped", "이미 장착 중")
					: bDuplicateCore ? NSLOCTEXT("Modules", "DuplicateCore", "동일 효과 모듈은 중복 장착할 수 없습니다")
					: FText::Format(NSLOCTEXT("Modules", "EquipSelectedShortcut", "[F] 슬롯 {0}에 장착"), FText::AsNumber(SelectedSlot + 1)))
				.OnClicked_Lambda([this]() { EquipSelectedModule(); return FReply::Handled(); })];
		}
	}
	else
	{
		Details->AddSlot().FillHeight(1).VAlign(VAlign_Center)
			[Label(bEditable ? NSLOCTEXT("Modules", "NoOwnedModules", "보유한 모듈이 없습니다.\n모듈을 획득하면 이곳에서 효과를 확인하고 장착할 수 있습니다.")
				: NSLOCTEXT("Modules", "NoEquippedModules", "이번 출격에 장착한 모듈이 없습니다."), 16, ASMenuStyle::Muted)];
	}
	Right->AddSlot().AutoHeight()[SNew(SBox).HeightOverride(270)[Panel(Details)]];
	Content->AddSlot().FillHeight(1)
	[
		SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().FillWidth(.34f).Padding(0, 0, 20, 0)[Panel(Left)]
		+ SHorizontalBox::Slot().FillWidth(.66f)[Right]
	];
	const FText Status = !Error.IsEmpty() ? Error
		: bEditable && Profile.IsValid() ? Profile->GetModuleSyncMessage() : FText::GetEmpty();
	TSharedRef<STextBlock> Controls = Label(bEditable ? NSLOCTEXT("Modules", "CardControls", "왼쪽 모듈칸 선택  →  모듈 선택  →  F 장착       U / Esc · 닫기")
		: NSLOCTEXT("Modules", "LayoutReadOnly", "장착 변경은 로비에서만 가능합니다.       U / Esc · 닫기"), 12, ASMenuStyle::Muted);
	Controls->SetAutoWrapText(false);
	Content->AddSlot().AutoHeight().Padding(0, 16, 0, 0)
	[
		SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().FillWidth(1)[Label(Status, 12, !Error.IsEmpty() || SyncState == EASModuleLoadoutSyncState::Failed ? ASMenuStyle::Danger : ASMenuStyle::Muted)]
		+ SHorizontalBox::Slot().AutoWidth()[Controls]
	];
}
void UASModuleMenuWidget::Equip(FGuid InstanceId)
{
	if (!UASModuleMenuSubsystem::CanEditLoadout(GetOwningPlayer()) || !Profile.IsValid()) { Refresh(); return; }
	FString Message;
	Error = FText();
	if (!Profile->RequestEquipModule(SelectedSlot, InstanceId, Message)) Error = FText::FromString(Message);
	Refresh();
	SetUserFocus(GetOwningPlayer());
}

void UASModuleMenuWidget::Close()
{
	if (ULocalPlayer* Local = GetOwningLocalPlayer()) Local->GetSubsystem<UASModuleMenuSubsystem>()->CloseModuleMenu();
}

FReply UASModuleMenuWidget::NativeOnPreviewKeyDown(const FGeometry& Geometry, const FKeyEvent& Event)
{
	if (Event.GetKey() == EKeys::Escape && !Event.IsRepeat()) { Close(); return FReply::Handled(); }
	if (Event.GetKey() == EKeys::F && !Event.IsControlDown() && !Event.IsAltDown() && !Event.IsShiftDown() && !Event.IsCommandDown())
	{
		if (!Event.IsRepeat()) EquipSelectedModule();
		return FReply::Handled();
	}
	return Super::NativeOnPreviewKeyDown(Geometry, Event);
}
