#include "ASTeamHUDCommandlet.h"

#include "Blueprint/WidgetBlueprintGeneratedClass.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/ProgressBar.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Core/UI/ASTeamStatusWidget.h"
#include "Engine/Font.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Misc/PackageName.h"
#include "UObject/SavePackage.h"
#include "WidgetBlueprint.h"

namespace
{
UWidgetBlueprint* CreateTeamAsset(const FString& Path, UClass* Parent)
{
	return Cast<UWidgetBlueprint>(FKismetEditorUtilities::CreateBlueprint(Parent, CreatePackage(*Path),
		*FPackageName::GetShortName(Path), BPTYPE_Normal, UWidgetBlueprint::StaticClass(), UWidgetBlueprintGeneratedClass::StaticClass()));
}

bool SaveTeamAsset(UWidgetBlueprint* BP)
{
	BP->WidgetTree->ForEachWidget([BP](UWidget* Widget)
	{
		if (!BP->WidgetVariableNameToGuidMap.Contains(Widget->GetFName()))
			BP->WidgetVariableNameToGuidMap.Add(Widget->GetFName(), FGuid::NewDeterministicGuid(Widget->GetPathName()));
	});
	FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(BP);
	FKismetEditorUtilities::CompileBlueprint(BP);
	if (BP->Status == BS_Error) return false;
	FSavePackageArgs Args;
	Args.TopLevelFlags = RF_Public | RF_Standalone;
	const FString Filename = FPackageName::LongPackageNameToFilename(BP->GetOutermost()->GetName(), FPackageName::GetAssetPackageExtension());
	return UPackage::SavePackage(BP->GetOutermost(), BP, *Filename, Args);
}
}

UASTeamHUDCommandlet::UASTeamHUDCommandlet()
{
	IsClient = false;
	IsServer = false;
	IsEditor = true;
	LogToConsole = true;
}

int32 UASTeamHUDCommandlet::Main(const FString& Params)
{
	const FString RowPath(TEXT("/Game/ApocalypseSurvival/Core/UI/HUD/WBP_TeamMember"));
	UWidgetBlueprint* RowBP = LoadObject<UWidgetBlueprint>(nullptr, *RowPath, nullptr, LOAD_NoWarn);
	if (!RowBP)
	{
		RowBP = CreateTeamAsset(RowPath, UASTeamMemberWidget::StaticClass());
		UWidgetTree* Tree = RowBP->WidgetTree;
		UBorder* Frame = Tree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("Frame"));
		Frame->SetBrushColor(FLinearColor(0.025f, 0.035f, 0.05f, 0.9f));
		Frame->SetPadding(FMargin(12.0f, 8.0f));
		Frame->SetVisibility(ESlateVisibility::HitTestInvisible);
		Tree->RootWidget = Frame;
		USizeBox* Size = Tree->ConstructWidget<USizeBox>();
		Size->SetWidthOverride(240.0f);
		Frame->SetContent(Size);
		UVerticalBox* Body = Tree->ConstructWidget<UVerticalBox>();
		Size->SetContent(Body);
		const auto AddText = [Tree, Body](FName Name, const TCHAR* Preview, int32 FontSize)
		{
			UTextBlock* Text = Tree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), Name);
			Text->bIsVariable = true;
			Text->SetFont(FSlateFontInfo(LoadObject<UFont>(nullptr, TEXT("/Engine/EngineFonts/Roboto.Roboto")), FontSize, TEXT("Regular")));
			Text->SetColorAndOpacity(FLinearColor::White);
			Text->SetText(FText::FromString(Preview));
			Text->SetAutoWrapText(true);
			Body->AddChildToVerticalBox(Text)->SetPadding(FMargin(0.0f, 0.0f, 0.0f, 3.0f));
		};
		AddText(TEXT("PlayerNameText"), TEXT("팀원"), 16);
		UProgressBar* Health = Tree->ConstructWidget<UProgressBar>(UProgressBar::StaticClass(), TEXT("HealthBar"));
		Health->bIsVariable = true;
		Health->SetPercent(1.0f);
		Health->SetFillColorAndOpacity(FLinearColor(0.3f, 0.8f, 0.4f));
		USizeBox* BarSize = Tree->ConstructWidget<USizeBox>();
		BarSize->SetHeightOverride(8.0f);
		BarSize->SetContent(Health);
		Body->AddChildToVerticalBox(BarSize)->SetPadding(FMargin(0.0f, 2.0f, 0.0f, 4.0f));
		AddText(TEXT("HealthText"), TEXT("100 / 100"), 12);
		AddText(TEXT("StatusText"), TEXT("생존"), 13);
		if (!SaveTeamAsset(RowBP)) return 1;
	}
	bool bFontChanged = false;
	RowBP->WidgetTree->ForEachWidget([&bFontChanged](UWidget* Widget)
	{
		UTextBlock* Text = Cast<UTextBlock>(Widget);
		if (!Text || Text->GetFont().FontObject) return;
		// Slate's shared composite font is not serialized into the widget asset.
		FSlateFontInfo Font = Text->GetFont();
		Font.FontObject = LoadObject<UFont>(nullptr, TEXT("/Engine/EngineFonts/Roboto.Roboto"));
		Text->SetFont(Font);
		bFontChanged = true;
	});
	if (bFontChanged && !SaveTeamAsset(RowBP)) return 1;

	const FString TeamPath(TEXT("/Game/ApocalypseSurvival/Core/UI/HUD/WBP_TeamStatus"));
	UWidgetBlueprint* TeamBP = LoadObject<UWidgetBlueprint>(nullptr, *TeamPath, nullptr, LOAD_NoWarn);
	if (!TeamBP)
	{
		TeamBP = CreateTeamAsset(TeamPath, UASTeamStatusWidget::StaticClass());
		UVerticalBox* List = TeamBP->WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("TeamList"));
		List->bIsVariable = true;
		TeamBP->WidgetTree->RootWidget = List;
		FKismetEditorUtilities::CompileBlueprint(TeamBP);
		if (TeamBP->Status == BS_Error) return 1;
		TeamBP->GeneratedClass->GetDefaultObject<UASTeamStatusWidget>()->MemberWidgetClass = RowBP->GeneratedClass;
		if (!SaveTeamAsset(TeamBP)) return 1;
	}

	UWidgetBlueprint* HUD = LoadObject<UWidgetBlueprint>(nullptr, TEXT("/Game/ApocalypseSurvival/Core/UI/WBP_GameHUD"));
	UCanvasPanel* Canvas = HUD && HUD->WidgetTree ? Cast<UCanvasPanel>(HUD->WidgetTree->RootWidget) : nullptr;
	if (!Canvas) return 1;
	if (!HUD->WidgetTree->FindWidget(TEXT("TeamStatusPanel")))
	{
		UUserWidget* Panel = HUD->WidgetTree->ConstructWidget<UUserWidget>(TeamBP->GeneratedClass.Get(), TEXT("TeamStatusPanel"));
		Panel->SetVisibility(ESlateVisibility::HitTestInvisible);
		UCanvasPanelSlot* Slot = Canvas->AddChildToCanvas(Panel);
		Slot->SetAnchors(FAnchors(0.0f, 0.0f));
		Slot->SetPosition(FVector2D(24.0f, 120.0f));
		Slot->SetAutoSize(true);
		if (!SaveTeamAsset(HUD)) return 1;
	}
	UE_LOG(LogTemp, Display, TEXT("TEAM_HUD_READY: row, roster and WBP_GameHUD integration saved"));
	return 0;
}
