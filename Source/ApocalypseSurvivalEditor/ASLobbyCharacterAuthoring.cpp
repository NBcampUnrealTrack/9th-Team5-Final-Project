#include "Core/UI/ASPrivateLobbyPanelWidget.h"
#include "Core/UI/ASLobbyCharacterEntryWidget.h"
#include "Items/UI/ASMenuStyle.h"
#include "WidgetBlueprint.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/ButtonSlot.h"
#include "Components/TextBlock.h"
#include "Components/SizeBox.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/ScaleBox.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Components/ScrollBox.h"
#include "Components/ScrollBoxSlot.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Misc/PackageName.h"
#include "UObject/SavePackage.h"

namespace
{
struct FCharacterUIAuthor
{
	UWidgetBlueprint* BP;
	FCharacterUIAuthor(const TCHAR* Path, UClass* Parent)
	{
		BP = LoadObject<UWidgetBlueprint>(nullptr, Path);
		if (!BP)
			BP = Cast<UWidgetBlueprint>(FKismetEditorUtilities::CreateBlueprint(Parent, CreatePackage(Path),
				FName(*FPackageName::GetShortName(Path)), BPTYPE_Normal, UWidgetBlueprint::StaticClass(), UWidgetBlueprintGeneratedClass::StaticClass()));
		if (BP->WidgetTree) BP->WidgetTree->Rename(nullptr, GetTransientPackage(), REN_DontCreateRedirectors | REN_NonTransactional);
		BP->WidgetTree = NewObject<UWidgetTree>(BP, TEXT("WidgetTree"), RF_Transactional);
	}
	template<class T> T* Node(FName Name = NAME_None)
	{
		auto* Result = BP->WidgetTree->ConstructWidget<T>(T::StaticClass(), Name);
		BP->OnVariableRemoved(Result->GetFName());
		BP->OnVariableAdded(Result->GetFName());
		Result->bIsVariable = !Name.IsNone(); return Result;
	}
	UTextBlock* Text(FName Name, const TCHAR* Value, int32 Size, FLinearColor Color = ASMenuStyle::Text, bool bBold = false)
	{
		auto* Label = Node<UTextBlock>(Name); Label->SetText(FText::FromString(Value));
		ASMenuStyle::StyleText(Label, Size, Color, bBold); Label->SetAutoWrapText(true);
		Label->SetVisibility(ESlateVisibility::HitTestInvisible); return Label;
	}
	UBorder* Border(FName Name, FLinearColor Color, FMargin Padding = FMargin(0))
	{
		auto* Result = Node<UBorder>(Name); Result->SetBrushColor(Color); Result->SetPadding(Padding); return Result;
	}
	UButton* Button(FName Name, const TCHAR* Label, bool bPrimary = false)
	{
		auto* Result = Node<UButton>(Name); ASMenuStyle::StyleButton(Result, bPrimary);
		if (Label) Result->SetContent(Text(NAME_None, Label, 16, ASMenuStyle::Text, bPrimary));
		return Result;
	}
	void Rule(UVerticalBox* Layout, FMargin Margin)
	{
		auto* Size = Node<USizeBox>(); Size->SetHeightOverride(1);
		Size->SetContent(Border(NAME_None, ASMenuStyle::Line)); Layout->AddChildToVerticalBox(Size)->SetPadding(Margin);
	}
	bool Save()
	{
		FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(BP);
		FKismetEditorUtilities::CompileBlueprint(BP);
		BP->MarkPackageDirty(); FAssetRegistryModule::AssetCreated(BP);
		FSavePackageArgs Args; Args.TopLevelFlags = RF_Public | RF_Standalone;
		return UPackage::SavePackage(BP->GetPackage(), BP,
			*FPackageName::LongPackageNameToFilename(BP->GetPackage()->GetName(), FPackageName::GetAssetPackageExtension()), Args);
	}
};
}

int32 RedesignLobbyCharacters()
{
	FCharacterUIAuthor Row(TEXT("/Game/ApocalypseSurvival/Core/UI/PrivateLobby/WBP_LobbyCharacterEntry"), UASLobbyCharacterEntryWidget::StaticClass());
	auto* RowSize = Row.Node<USizeBox>(); RowSize->SetHeightOverride(100); Row.BP->WidgetTree->RootWidget = RowSize;
	auto* Select = Row.Button(TEXT("SelectButton"), nullptr); RowSize->SetContent(Select);
	auto* RowLayout = Row.Node<UHorizontalBox>(); Select->SetContent(RowLayout);
	CastChecked<UButtonSlot>(RowLayout->Slot)->SetHorizontalAlignment(HAlign_Fill);
	CastChecked<UButtonSlot>(RowLayout->Slot)->SetVerticalAlignment(VAlign_Fill);
	auto* MarkerSize = Row.Node<USizeBox>(); MarkerSize->SetWidthOverride(3);
	MarkerSize->SetContent(Row.Border(TEXT("SelectionMarker"), ASMenuStyle::Accent));
	RowLayout->AddChildToHorizontalBox(MarkerSize);
	auto* Names = Row.Node<UVerticalBox>();
	auto* NamesSlot = RowLayout->AddChildToHorizontalBox(Names);
	NamesSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill)); NamesSlot->SetPadding(FMargin(18, 14)); NamesSlot->SetVerticalAlignment(VAlign_Center);
	auto* RowName = Row.Text(TEXT("NameText"), TEXT(""), 22, ASMenuStyle::Text, true); RowName->SetAutoWrapText(false);
	Names->AddChildToVerticalBox(RowName)->SetPadding(FMargin(0, 0, 0, 5));
	auto* RowRole = Row.Text(TEXT("RoleText"), TEXT(""), 13, ASMenuStyle::Muted); RowRole->SetAutoWrapText(false);
	Names->AddChildToVerticalBox(RowRole);
	auto* Equipped = Row.Text(TEXT("EquippedText"), TEXT("사용 중"), 12, ASMenuStyle::Accent);
	Equipped->SetAutoWrapText(false);
	auto* EquippedSlot = RowLayout->AddChildToHorizontalBox(Equipped); EquippedSlot->SetPadding(FMargin(0, 14, 16, 0));
	EquippedSlot->SetVerticalAlignment(VAlign_Top);
	if (!Row.Save()) return 1;

	FCharacterUIAuthor UI(TEXT("/Game/ApocalypseSurvival/Core/UI/PrivateLobby/WBP_PrivateCharacterSelection"), UASPrivateLobbyPanelWidget::StaticClass());
	auto* Canvas = UI.Node<UCanvasPanel>(); Canvas->SetVisibility(ESlateVisibility::SelfHitTestInvisible); UI.BP->WidgetTree->RootWidget = Canvas;
	auto* Fit = UI.Node<UScaleBox>(); Fit->SetStretch(EStretch::ScaleToFit); Fit->SetStretchDirection(EStretchDirection::DownOnly);
	auto* FitSlot = Canvas->AddChildToCanvas(Fit); FitSlot->SetAnchors(FAnchors(.05f, .06f, .95f, .94f)); FitSlot->SetOffsets(FMargin(0));
	auto* Size = UI.Node<USizeBox>(TEXT("WindowSize")); Size->SetWidthOverride(1220); Size->SetHeightOverride(780); Fit->SetContent(Size);
	auto* Frame = UI.Border(TEXT("WindowFrame"), ASMenuStyle::Line, FMargin(1)); Size->SetContent(Frame);
	auto* Surface = UI.Border(NAME_None, ASMenuStyle::Background, FMargin(30, 24)); Frame->SetContent(Surface);
	auto* Layout = UI.Node<UVerticalBox>(); Surface->SetContent(Layout);
	auto* Header = UI.Node<UHorizontalBox>(); Layout->AddChildToVerticalBox(Header);
	auto* TitleSlot = Header->AddChildToHorizontalBox(UI.Text(NAME_None, TEXT("캐릭터"), 27, ASMenuStyle::Text, true));
	TitleSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill)); TitleSlot->SetVerticalAlignment(VAlign_Center);
	auto* Current = UI.Text(TEXT("CurrentCharacterText"), TEXT(""), 14, ASMenuStyle::Muted);
	Current->SetAutoWrapText(false);
	auto* CurrentSlot = Header->AddChildToHorizontalBox(Current); CurrentSlot->SetVerticalAlignment(VAlign_Center); CurrentSlot->SetPadding(FMargin(0, 0, 24, 0));
	Header->AddChildToHorizontalBox(UI.Button(TEXT("CloseButton"), TEXT("닫기  ×")))->SetVerticalAlignment(VAlign_Center);
	UI.Rule(Layout, FMargin(0, 20, 0, 24));
	auto* Body = UI.Node<UHorizontalBox>(); Layout->AddChildToVerticalBox(Body)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	auto* LeftSize = UI.Node<USizeBox>(); LeftSize->SetWidthOverride(300);
	Body->AddChildToHorizontalBox(LeftSize)->SetPadding(FMargin(0, 0, 28, 0));
	auto* Left = UI.Node<UVerticalBox>(); LeftSize->SetContent(Left);
	Left->AddChildToVerticalBox(UI.Text(NAME_None, TEXT("캐릭터 목록"), 13, ASMenuStyle::Muted))->SetPadding(FMargin(0, 0, 0, 16));
	auto* RosterScroll = UI.Node<UScrollBox>(); Left->AddChildToVerticalBox(RosterScroll)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	RosterScroll->AddChild(UI.Node<UVerticalBox>(TEXT("CharacterList")));
	auto* Divider = UI.Node<USizeBox>(); Divider->SetWidthOverride(1); Divider->SetContent(UI.Border(NAME_None, ASMenuStyle::Line));
	Body->AddChildToHorizontalBox(Divider)->SetPadding(FMargin(0, 0, 28, 0));
	auto* Right = UI.Node<UVerticalBox>(); Body->AddChildToHorizontalBox(Right)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	Right->AddChildToVerticalBox(UI.Text(TEXT("CharacterTitleText"), TEXT(""), 16, ASMenuStyle::Accent))->SetPadding(FMargin(0, 0, 0, 8));
	Right->AddChildToVerticalBox(UI.Text(TEXT("CharacterNameText"), TEXT(""), 44, ASMenuStyle::Text, true))->SetPadding(FMargin(0, 0, 0, 12));
	Right->AddChildToVerticalBox(UI.Text(TEXT("CharacterMetaText"), TEXT(""), 14, ASMenuStyle::Muted))->SetPadding(FMargin(0, 0, 0, 20));
	Right->AddChildToVerticalBox(UI.Text(TEXT("DescriptionText"), TEXT(""), 16))->SetPadding(FMargin(0, 0, 0, 8));
	UI.Rule(Right, FMargin(0, 18, 0, 18));
	Right->AddChildToVerticalBox(UI.Text(NAME_None, TEXT("고유 능력"), 12, ASMenuStyle::Muted))->SetPadding(FMargin(0, 0, 0, 6));
	Right->AddChildToVerticalBox(UI.Text(TEXT("AbilityNameText"), TEXT(""), 20, ASMenuStyle::Text, true))->SetPadding(FMargin(0, 0, 0, 18));
	auto* Skills = UI.Node<UScrollBox>(); Right->AddChildToVerticalBox(Skills)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	Skills->AddChild(UI.Text(TEXT("SkillDetailsText"), TEXT(""), 15));
	UI.Rule(Layout, FMargin(0, 24, 0, 18));
	auto* Footer = UI.Node<UHorizontalBox>(); Layout->AddChildToVerticalBox(Footer);
	auto* Status = Footer->AddChildToHorizontalBox(UI.Text(TEXT("StatusText"), TEXT(""), 14, ASMenuStyle::Muted));
	Status->SetSize(FSlateChildSize(ESlateSizeRule::Fill)); Status->SetVerticalAlignment(VAlign_Center);
	auto* ApplySize = UI.Node<USizeBox>(); ApplySize->SetWidthOverride(168); ApplySize->SetHeightOverride(46);
	Footer->AddChildToHorizontalBox(ApplySize);
	auto* Apply = UI.Button(TEXT("ApplyButton"), nullptr, true); ApplySize->SetContent(Apply);
	auto* ApplyLabel = UI.Text(TEXT("ApplyLabel"), TEXT("선택 적용"), 16, ASMenuStyle::Text, true);
	ApplyLabel->SetAutoWrapText(false); Apply->SetContent(ApplyLabel);
	return UI.Save() ? 0 : 1;
}
