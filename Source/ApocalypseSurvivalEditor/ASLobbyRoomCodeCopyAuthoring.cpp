#include "Core/UI/ASLobbyWidget.h"
#include "Core/UI/ViewModels/ASLobbyPartyViewModel.h"
#include "Items/UI/ASMenuStyle.h"
#include "WidgetBlueprint.h"
#include "Blueprint/WidgetTree.h"
#include "Blueprint/WidgetBlueprintGeneratedClass.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Components/Button.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/PanelWidget.h"
#include "Components/TextBlock.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "MVVMWidgetBlueprintExtension_View.h"
#include "MVVMBlueprintView.h"
#include "MVVMBlueprintViewModelContext.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/PackageName.h"
#include "UObject/SavePackage.h"

namespace
{
const TCHAR* RoomLobbyConfigSection = TEXT("/Script/ApocalypseSurvival.ASFrontendSettings");
const TCHAR* RoomLobbySearchRoot = TEXT("/Game/ApocalypseSurvival/Core/UI");

bool IsRoomLobbyCandidate(const UWidgetBlueprint* Blueprint)
{
	return Blueprint
		&& Blueprint->ParentClass
		&& Blueprint->ParentClass->IsChildOf(UASLobbyWidget::StaticClass())
		&& Blueprint->WidgetTree
		&& Blueprint->WidgetTree->FindWidget(TEXT("PlayerList"))
		&& Blueprint->WidgetTree->FindWidget(TEXT("RoomCodeText"));
}

UWidgetBlueprint* FindConfiguredRoomLobby()
{
	FString ConfiguredClass;
	if (!GConfig || !GConfig->GetString(RoomLobbyConfigSection, TEXT("RoomLobbyWidgetClass"), ConfiguredClass, GGameIni))
	{
		UE_LOG(LogTemp, Error, TEXT("Could not read RoomLobbyWidgetClass from DefaultGame.ini."));
		return nullptr;
	}

	FString AssetPath = ConfiguredClass;
	int32 ObjectSeparator = INDEX_NONE;
	if (AssetPath.FindLastChar(TEXT('.'), ObjectSeparator)) AssetPath.LeftInline(ObjectSeparator);
	UWidgetBlueprint* Configured = LoadObject<UWidgetBlueprint>(nullptr, *AssetPath);
	if (IsRoomLobbyCandidate(Configured)) return Configured;

	UE_LOG(LogTemp, Warning, TEXT("Configured room lobby WBP is missing required parent/widgets: %s. Searching lobby UI assets."), *AssetPath);
	FAssetRegistryModule& AssetRegistry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry"));
	TArray<FAssetData> Assets;
	AssetRegistry.Get().GetAssetsByPath(FName(RoomLobbySearchRoot), Assets, true);
	for (const FAssetData& Asset : Assets)
	{
		if (Asset.AssetClassPath != UWidgetBlueprint::StaticClass()->GetClassPathName()) continue;
		auto* Candidate = Cast<UWidgetBlueprint>(Asset.GetAsset());
		if (IsRoomLobbyCandidate(Candidate)) return Candidate;
	}
	return nullptr;
}

UMVVMBlueprintView* GetOrCreatePartyView(UWidgetBlueprint* Blueprint, FGuid& ModelId)
{
	UMVVMWidgetBlueprintExtension_View* Extension = nullptr;
	for (const auto& ExistingExtension : Blueprint->GetExtensions())
		if (auto* ViewExtension = Cast<UMVVMWidgetBlueprintExtension_View>(ExistingExtension)) Extension = ViewExtension;
	if (!Extension)
	{
		Extension = NewObject<UMVVMWidgetBlueprintExtension_View>(Blueprint);
		Blueprint->AddExtension(Extension);
		Extension->CreateBlueprintViewInstance();
	}

	UMVVMBlueprintView* View = Extension->GetBlueprintView();
	if (!View) return nullptr;
	for (const FMVVMBlueprintViewModelContext& Context : View->GetViewModels())
	{
		if (Context.GetViewModelClass() == UASLobbyPartyViewModel::StaticClass())
		{
			ModelId = Context.GetViewModelId();
			return View;
		}
	}

	FMVVMBlueprintViewModelContext Context(UASLobbyPartyViewModel::StaticClass(), TEXT("LobbyPartyVM"));
	Context.CreationType = EMVVMBlueprintViewModelContextCreationType::Manual;
	Context.bOptional = true;
	Context.bCreateSetterFunction = true;
	ModelId = Context.GetViewModelId();
	View->AddViewModel(Context);
	return View;
}

void BindCopyFeedback(UWidgetBlueprint* Blueprint, UMVVMBlueprintView* View, const FGuid& ModelId, UTextBlock* Feedback)
{
	for (const auto& ExistingBinding : View->GetBindings())
	{
		if (ExistingBinding.DestinationPath.GetWidgetName() == Feedback->GetFName())
		{
			return;
		}
	}

	auto& Binding = View->AddDefaultBinding();
	Binding.BindingId = FGuid::NewGuid();
	Binding.SourcePath.SetViewModelId(ModelId);
	UStruct* Owner = UASLobbyPartyViewModel::StaticClass();
	for (const TCHAR* Name : { TEXT("Presentation"), TEXT("CopyFeedback") })
	{
		FProperty* Property = FindFProperty<FProperty>(Owner, Name);
		checkf(Property, TEXT("Missing party presentation property: %s"), Name);
		Binding.SourcePath.AppendPropertyPath(Blueprint, UE::MVVM::FMVVMConstFieldVariant(Property));
		if (const auto* StructProperty = CastField<FStructProperty>(Property)) Owner = StructProperty->Struct;
	}
	Binding.DestinationPath.SetWidgetName(Feedback->GetFName());
	FProperty* TextProperty = FindFProperty<FProperty>(Feedback->GetClass(), TEXT("Text"));
	check(TextProperty);
	Binding.DestinationPath.SetPropertyPath(Blueprint, UE::MVVM::FMVVMConstFieldVariant(TextProperty));
}

bool Save(UWidgetBlueprint* Blueprint)
{
	Blueprint->ForEachSourceWidget([Blueprint](UWidget* Widget)
	{
		Blueprint->WidgetVariableNameToGuidMap.Add(Widget->GetFName(), FGuid::NewDeterministicGuid(Widget->GetPathName()));
	});
	FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(Blueprint);
	FKismetEditorUtilities::CompileBlueprint(Blueprint);
	if (Blueprint->Status == BS_Error)
	{
		UE_LOG(LogTemp, Error, TEXT("Room-code copy WBP compile failed: %s"), *Blueprint->GetPathName());
		return false;
	}

	FSavePackageArgs Args;
	Args.TopLevelFlags = RF_Public | RF_Standalone;
	Args.SaveFlags = SAVE_NoError;
	const FString Filename = FPackageName::LongPackageNameToFilename(Blueprint->GetOutermost()->GetName(), FPackageName::GetAssetPackageExtension());
	return UPackage::SavePackage(Blueprint->GetOutermost(), Blueprint, *Filename, Args);
}
}

// Run with: UnrealEditor-Cmd.exe <uproject> -run=ASLobbyAuthoring -AddRoomCodeCopyButton -unattended -nullrhi
// The configured RoomLobbyWidgetClass is checked first; candidates must derive from UASLobbyWidget and contain PlayerList and RoomCodeText.
int32 AddRoomCodeCopyButton()
{
	UWidgetBlueprint* Blueprint = FindConfiguredRoomLobby();
	if (!Blueprint)
	{
		UE_LOG(LogTemp, Error, TEXT("No UASLobbyWidget WBP with PlayerList and RoomCodeText was found."));
		return 1;
	}
	UE_LOG(LogTemp, Display, TEXT("Authoring room-code copy controls in %s."), *Blueprint->GetPathName());

	if (Blueprint->WidgetTree->FindWidget(TEXT("CopyRoomCodeButton"))) return 0;

	auto* RoomCode = Cast<UTextBlock>(Blueprint->WidgetTree->FindWidget(TEXT("RoomCodeText")));
	auto* Parent = RoomCode ? Cast<UPanelWidget>(RoomCode->GetParent()) : nullptr;
	if (!Parent)
	{
		UE_LOG(LogTemp, Error, TEXT("RoomCodeText must be a child of a panel so copy controls can be inserted without changing the existing layout."));
		return 1;
	}
	const int32 RoomCodeIndex = Parent->GetChildIndex(RoomCode);
	if (RoomCodeIndex == INDEX_NONE) return 1;
	auto* CanvasParent = Cast<UCanvasPanel>(Parent);
	auto* RoomCodeCanvasSlot = CanvasParent ? Cast<UCanvasPanelSlot>(RoomCode->Slot) : nullptr;
	if (CanvasParent && !RoomCodeCanvasSlot)
	{
		UE_LOG(LogTemp, Error, TEXT("RoomCodeText has no canvas slot."));
		return 1;
	}

	auto* Button = Blueprint->WidgetTree->ConstructWidget<UButton>(UButton::StaticClass(), TEXT("CopyRoomCodeButton"));
	Button->bIsVariable = true;
	ASMenuStyle::StyleButton(Button);
	auto* Label = Blueprint->WidgetTree->ConstructWidget<UTextBlock>();
	Label->SetText(FText::FromString(TEXT("복사")));
	ASMenuStyle::StyleText(Label, 14, ASMenuStyle::Text);
	Button->SetContent(Label);
	if (!Parent->InsertChildAt(RoomCodeIndex + 1, Button)) return 1;
	if (CanvasParent)
	{
		auto* ButtonSlot = Cast<UCanvasPanelSlot>(Button->Slot);
		ButtonSlot->SetAnchors(RoomCodeCanvasSlot->GetAnchors());
		ButtonSlot->SetPosition(RoomCodeCanvasSlot->GetPosition() + FVector2D(0.f, RoomCodeCanvasSlot->GetSize().Y + 8.f));
		ButtonSlot->SetAutoSize(true);
	}

	auto* Feedback = Blueprint->WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("CopyFeedbackText"));
	Feedback->bIsVariable = true;
	Feedback->SetText(FText::GetEmpty());
	Feedback->SetVisibility(ESlateVisibility::HitTestInvisible);
	ASMenuStyle::StyleText(Feedback, 12, ASMenuStyle::Accent);
	if (!Parent->InsertChildAt(RoomCodeIndex + 2, Feedback)) return 1;
	if (CanvasParent)
	{
		auto* FeedbackSlot = Cast<UCanvasPanelSlot>(Feedback->Slot);
		FeedbackSlot->SetAnchors(RoomCodeCanvasSlot->GetAnchors());
		FeedbackSlot->SetPosition(RoomCodeCanvasSlot->GetPosition() + FVector2D(100.f, RoomCodeCanvasSlot->GetSize().Y + 8.f));
		FeedbackSlot->SetAutoSize(true);
	}

	// MVVM 뷰 생성 과정의 컴파일 전에 새 위젯 GUID가 필요하다.
	Blueprint->ForEachSourceWidget([Blueprint](UWidget* Widget)
	{
		Blueprint->WidgetVariableNameToGuidMap.Add(Widget->GetFName(), FGuid::NewDeterministicGuid(Widget->GetPathName()));
	});
	FGuid ModelId;
	UMVVMBlueprintView* View = GetOrCreatePartyView(Blueprint, ModelId);
	if (!View)
	{
		UE_LOG(LogTemp, Error, TEXT("Could not create or find the WBP MVVM view."));
		return 1;
	}
	BindCopyFeedback(Blueprint, View, ModelId, Feedback);
	return Save(Blueprint) ? 0 : 1;
}
