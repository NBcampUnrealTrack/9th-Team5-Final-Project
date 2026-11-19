#include "Core/UI/ASLobbyPartyHUDWidget.h"
#include "Items/UI/ASMenuStyle.h"
#include "WidgetBlueprint.h"
#include "Blueprint/WidgetTree.h"
#include "Blueprint/WidgetBlueprintGeneratedClass.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/Image.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Engine/Font.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Misc/PackageName.h"
#include "UObject/SavePackage.h"

namespace
{
const FString Root = TEXT("/Game/ApocalypseSurvival/Core/UI/PrivateLobby/");
template<class T> T* Node(UWidgetBlueprint* BP, FName Name = NAME_None)
{
	auto* Widget = BP->WidgetTree->ConstructWidget<T>(T::StaticClass(), Name);
	Widget->bIsVariable = !Name.IsNone();
	return Widget;
}
UTextBlock* Text(UWidgetBlueprint* BP, FName Name, const TCHAR* Label, int32 Size = 14, FLinearColor Color = ASMenuStyle::Text)
{
	auto* Widget = Node<UTextBlock>(BP, Name);
	Widget->SetText(FText::FromString(Label));
	Widget->SetFont(FSlateFontInfo(LoadObject<UFont>(nullptr, TEXT("/Engine/EngineFonts/Roboto.Roboto")), Size, Size >= 18 ? TEXT("Bold") : TEXT("Regular")));
	Widget->SetColorAndOpacity(Color);
	Widget->SetVisibility(ESlateVisibility::HitTestInvisible);
	return Widget;
}
UWidgetBlueprint* Create(const FString& Name, UClass* Parent)
{
	return Cast<UWidgetBlueprint>(FKismetEditorUtilities::CreateBlueprint(Parent, CreatePackage(*(Root + Name)), FName(*Name),
		BPTYPE_Normal, UWidgetBlueprint::StaticClass(), UWidgetBlueprintGeneratedClass::StaticClass()));
}
bool RemoveStaleWidgetGuids(UWidgetBlueprint* BP)
{
	TSet<FName> Names;
	BP->ForEachSourceWidget([&Names](UWidget* Widget) { Names.Add(Widget->GetFName()); });
	bool bChanged = false;
	for (auto It = BP->WidgetVariableNameToGuidMap.CreateIterator(); It; ++It)
	{
		if (!Names.Contains(It.Key())) { It.RemoveCurrent(); bChanged = true; }
	}
	return bChanged;
}
bool Save(UWidgetBlueprint* BP)
{
	if (!BP) return false;
	RemoveStaleWidgetGuids(BP);
	BP->ForEachSourceWidget([BP](UWidget* Widget) { BP->WidgetVariableNameToGuidMap.Add(Widget->GetFName(), FGuid::NewDeterministicGuid(Widget->GetPathName())); });
	FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(BP);
	FKismetEditorUtilities::CompileBlueprint(BP);
	if (BP->Status == BS_Error) return false;
	FSavePackageArgs Args; Args.TopLevelFlags = RF_Public | RF_Standalone; Args.SaveFlags = SAVE_NoError;
	return UPackage::SavePackage(BP->GetPackage(), BP, *FPackageName::LongPackageNameToFilename(BP->GetPackage()->GetName(), FPackageName::GetAssetPackageExtension()), Args);
}
UButton* Button(UWidgetBlueprint* BP, FName Name, FName LabelName, const TCHAR* Label, bool bPrimary = false)
{
	auto* Widget = Node<UButton>(BP, Name);
	ASMenuStyle::StyleButton(Widget, bPrimary);
	Widget->SetContent(Text(BP, LabelName, Label, bPrimary ? 20 : 14, bPrimary ? FLinearColor(.035f,.03f,.015f) : ASMenuStyle::Text));
	if (bPrimary)
	{
		FButtonStyle Style = Widget->GetStyle();
		Style.Normal.TintColor = FSlateColor(FLinearColor(1.0f,.72f,.025f));
		Style.Hovered.TintColor = FSlateColor(FLinearColor(1.0f,.83f,.18f));
		Style.Pressed.TintColor = FSlateColor(FLinearColor(.8f,.5f,.01f));
		Widget->SetStyle(Style);
	}
	return Widget;
}
bool AddReadyPortraitOverlay(UWidgetBlueprint* BP)
{
	if (BP->WidgetTree->FindWidget(TEXT("ReadyShade"))) return true;
	auto* Check = Cast<UTextBlock>(BP->WidgetTree->FindWidget(TEXT("ReadyCheck")));
	auto* Layers = Check ? Cast<UOverlay>(Check->GetParent()) : nullptr;
	if (!Layers) return false;
	Check->RemoveFromParent();
	auto* Shade = Node<UImage>(BP,TEXT("ReadyShade"));
	Shade->SetColorAndOpacity(FLinearColor(0,0,0,.32f));
	Shade->SetVisibility(ESlateVisibility::Collapsed);
	auto* ShadeSlot = Layers->AddChildToOverlay(Shade);
	ShadeSlot->SetHorizontalAlignment(HAlign_Fill); ShadeSlot->SetVerticalAlignment(VAlign_Fill);
	FSlateFontInfo Font = Check->GetFont();
	Font.Size = 26; Font.TypefaceFontName = TEXT("Bold");
	Font.OutlineSettings.OutlineSize = 1; Font.OutlineSettings.OutlineColor = FLinearColor::Black;
	Check->SetFont(Font);
	Check->SetColorAndOpacity(FLinearColor(1.f,.82f,.32f));
	Check->SetShadowColorAndOpacity(FLinearColor(0,0,0,.95f)); Check->SetShadowOffset(FVector2D(1,2));
	Check->SetVisibility(ESlateVisibility::Collapsed);
	auto* CheckSlot = Layers->AddChildToOverlay(Check);
	CheckSlot->SetHorizontalAlignment(HAlign_Center); CheckSlot->SetVerticalAlignment(VAlign_Center);
	return true;
}
bool AddExpandArea(UWidgetBlueprint* BP)
{
	if (BP->WidgetTree->FindWidget(TEXT("ExpandPartyButton"))) return true;
	auto* Title = BP->WidgetTree->FindWidget(TEXT("PartyTitleText"));
	auto* Members = BP->WidgetTree->FindWidget(TEXT("MembersPanel"));
	auto* Status = BP->WidgetTree->FindWidget(TEXT("PartyStatusText"));
	auto* Header = Title ? Title->GetParent() : nullptr;
	auto* Body = Members ? Cast<UVerticalBox>(Members->GetParent()) : nullptr;
	if (!Body || !Header || !Status) return false;
	if (auto* OldButton = BP->WidgetTree->FindWidget(TEXT("MatchmakingButton")))
	{
		OldButton->RemoveFromParent();
		BP->WidgetVariableNameToGuidMap.Remove(OldButton->GetFName());
		OldButton->Rename(nullptr, GetTransientPackage(), REN_DontCreateRedirectors | REN_NonTransactional);
	}
	Header->RemoveFromParent(); Members->RemoveFromParent(); Status->RemoveFromParent();
	auto* Summary = Node<UVerticalBox>(BP);
	Summary->AddChildToVerticalBox(Header)->SetPadding(FMargin(0,0,0,10));
	Summary->AddChildToVerticalBox(Members)->SetPadding(FMargin(0,0,0,10));
	Summary->AddChildToVerticalBox(Status)->SetPadding(FMargin(0,0,0,12));
	auto* Expand = Node<UButton>(BP,TEXT("ExpandPartyButton"));
	FButtonStyle Style = Expand->GetStyle();
	Style.Normal.TintColor = FSlateColor(FLinearColor::Transparent);
	Style.Hovered.TintColor = FSlateColor(FLinearColor(1,1,1,.04f));
	Style.Pressed.TintColor = FSlateColor(FLinearColor(1,1,1,.08f));
	Style.NormalPadding = Style.PressedPadding = FMargin(0);
	Expand->SetStyle(Style);
	Expand->SetToolTipText(FText::FromString(TEXT("클릭하여 매칭창 열기")));
	Expand->SetContent(Summary);
	// Actions remain siblings so preparing/starting does not also expand matchmaking.
	return Body->InsertChildAt(0,Expand) != nullptr;
}
}

int32 CreateLobbyPartyHUD()
{
	// Existing designer edits are retained on repeated authoring runs.
	if (!FPackageName::DoesPackageExist(Root + TEXT("WBP_LobbyPartyMember")))
	{
		auto* BP = Create(TEXT("WBP_LobbyPartyMember"), UASLobbyPartyMemberWidget::StaticClass());
		if (!BP) return 1;
		auto* Layout = Node<UHorizontalBox>(BP); BP->WidgetTree->RootWidget = Layout;
		auto* Size = Node<USizeBox>(BP); Size->SetWidthOverride(42); Size->SetHeightOverride(42);
		Layout->AddChildToHorizontalBox(Size)->SetPadding(FMargin(0,5,12,5));
		auto* Frame = Node<UBorder>(BP); Frame->SetBrushColor(ASMenuStyle::Line); Frame->SetPadding(FMargin(2)); Size->SetContent(Frame);
		auto* Layers = Node<UOverlay>(BP); Frame->SetContent(Layers);
		Layers->AddChildToOverlay(Node<UImage>(BP,TEXT("ProfileImage")));
		auto* Initial = Text(BP,TEXT("ProfileFallback"),TEXT("?"),22,ASMenuStyle::Accent);
		auto* InitialSlot = Layers->AddChildToOverlay(Initial); InitialSlot->SetHorizontalAlignment(HAlign_Center); InitialSlot->SetVerticalAlignment(VAlign_Center);
		auto* Check = Text(BP,TEXT("ReadyCheck"),TEXT("✓"),18,ASMenuStyle::Accent);
		Check->SetShadowColorAndOpacity(FLinearColor::Black); Check->SetShadowOffset(FVector2D(1,1));
		auto* CheckSlot = Layers->AddChildToOverlay(Check); CheckSlot->SetHorizontalAlignment(HAlign_Right); CheckSlot->SetVerticalAlignment(VAlign_Bottom);
		auto* Names = Node<UVerticalBox>(BP);
		auto* NameSlot = Layout->AddChildToHorizontalBox(Names); NameSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill)); NameSlot->SetVerticalAlignment(VAlign_Center);
		auto* Name = Text(BP,TEXT("PlayerNameText"),TEXT("플레이어"),14); Name->SetTextOverflowPolicy(ETextOverflowPolicy::Ellipsis); Names->AddChild(Name);
		Names->AddChild(Text(BP,TEXT("ReadyStateText"),TEXT("준비 전"),12,ASMenuStyle::Muted));
		if (!AddReadyPortraitOverlay(BP)) return 1;
		if (!Save(BP)) return 1;
	}
	else
	{
		auto* BP = LoadObject<UWidgetBlueprint>(nullptr, *(Root + TEXT("WBP_LobbyPartyMember.WBP_LobbyPartyMember")));
		if (!BP) return 1;
		if (!BP->WidgetTree->FindWidget(TEXT("ReadyShade")))
		{
			if (!AddReadyPortraitOverlay(BP) || !Save(BP)) return 1;
		}
	}
	if (!FPackageName::DoesPackageExist(Root + TEXT("WBP_LobbyPartyHUD")))
	{
		auto* BP = Create(TEXT("WBP_LobbyPartyHUD"), UASLobbyPartyHUDWidget::StaticClass());
		if (!BP) return 1;
		auto* Canvas = Node<UCanvasPanel>(BP); Canvas->SetVisibility(ESlateVisibility::SelfHitTestInvisible); BP->WidgetTree->RootWidget = Canvas;
		auto* Size = Node<USizeBox>(BP); Size->SetWidthOverride(344);
		auto* Slot = Canvas->AddChildToCanvas(Size); Slot->SetAnchors(FAnchors(1,0)); Slot->SetAlignment(FVector2D(1,0)); Slot->SetPosition(FVector2D(-24,24)); Slot->SetAutoSize(true);
		auto* Frame = Node<UBorder>(BP); Frame->SetBrushColor(FLinearColor(.015f,.018f,.025f,.94f)); Frame->SetPadding(FMargin(16)); Size->SetContent(Frame);
		auto* Body = Node<UVerticalBox>(BP); Frame->SetContent(Body);
		auto* Header = Node<UHorizontalBox>(BP); Body->AddChildToVerticalBox(Header)->SetPadding(FMargin(0,0,0,10));
		auto* Title = Text(BP,TEXT("PartyTitleText"),TEXT("파티"),15,ASMenuStyle::Accent);
		auto* TitleSlot = Header->AddChildToHorizontalBox(Title); TitleSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill)); TitleSlot->SetVerticalAlignment(VAlign_Center);
		Body->AddChildToVerticalBox(Node<UVerticalBox>(BP,TEXT("MembersPanel")))->SetPadding(FMargin(0,0,0,10));
		auto* Status = Text(BP,TEXT("PartyStatusText"),TEXT("파티원의 준비를 기다리고 있습니다."),12,ASMenuStyle::Muted);
		Status->SetAutoWrapText(true); Status->SetWrapTextAt(312); Body->AddChildToVerticalBox(Status)->SetPadding(FMargin(0,0,0,12));
		Body->AddChildToVerticalBox(Button(BP,TEXT("ReadyButton"),TEXT("ReadyLabel"),TEXT("게임 준비")))->SetPadding(FMargin(0,0,0,8));
		Body->AddChild(Button(BP,TEXT("StartGameButton"),NAME_None,TEXT("▶  게임 시작"),true));
		if (!AddExpandArea(BP)) return 1;
		if (!Save(BP)) return 1;
	}
	else
	{
		auto* BP = LoadObject<UWidgetBlueprint>(nullptr, *(Root + TEXT("WBP_LobbyPartyHUD.WBP_LobbyPartyHUD")));
		if (!BP) return 1;
		if (!BP->WidgetTree->FindWidget(TEXT("ExpandPartyButton")))
		{
			if (!AddExpandArea(BP) || !Save(BP)) return 1;
		}
		else if (RemoveStaleWidgetGuids(BP) && !Save(BP)) return 1;
	}
	UE_LOG(LogTemp,Display,TEXT("Party HUD assets are ready: %sWBP_LobbyPartyHUD"),*Root);
	return 0;
}
