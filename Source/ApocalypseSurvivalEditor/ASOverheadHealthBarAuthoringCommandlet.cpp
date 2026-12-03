#include "ASOverheadHealthBarAuthoringCommandlet.h"

#include "Blueprint/WidgetTree.h"
#include "Components/Image.h"
#include "Engine/Font.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Components/ProgressBar.h"
#include "Components/SizeBox.h"
#include "Components/SizeBoxSlot.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Characters/Player/UI/ASOverheadHealthBarWidget.h"
#include "Characters/Player/UI/ViewModels/ASOverheadHealthBarViewModel.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "MVVMBlueprintView.h"
#include "MVVMBlueprintViewBinding.h"
#include "MVVMBlueprintViewModelContext.h"
#include "MVVMWidgetBlueprintExtension_View.h"
#include "Misc/PackageName.h"
#include "Styling/CoreStyle.h"
#include "UObject/SavePackage.h"
#include "WidgetBlueprint.h"
#include "Blueprint/WidgetBlueprintGeneratedClass.h"

namespace
{
const TCHAR* WidgetAssetPath = TEXT("/Game/ApocalypseSurvival/Core/UI/World/WBP_OverheadHealthBar");
const TCHAR* HealthContextName = TEXT("HealthBarVM");

template<typename T>
T* GetOrCreateWidget(UWidgetBlueprint* Blueprint, FName Name)
{
	UWidget* Existing = Blueprint->WidgetTree->FindWidget(Name);
	if (Existing)
	{
		T* TypedWidget = Cast<T>(Existing);
		if (!TypedWidget)
		{
			UE_LOG(LogTemp, Error, TEXT("Widget %s has the wrong type in %s."), *Name.ToString(), *Blueprint->GetPathName());
			return nullptr;
		}
		TypedWidget->RemoveFromParent();
		return TypedWidget;
	}
	return Blueprint->WidgetTree->ConstructWidget<T>(T::StaticClass(), Name);
}

void PrepareWidgetGuids(UWidgetBlueprint* Blueprint)
{
	TSet<UWidget*> LiveWidgets;
	Blueprint->WidgetTree->ForEachWidget([&LiveWidgets](UWidget* Widget) { LiveWidgets.Add(Widget); });
	TArray<UObject*> TreeObjects;
	GetObjectsWithOuter(Blueprint->WidgetTree, TreeObjects, EGetObjectsFlags::None);
	for (UObject* Object : TreeObjects)
	{
		if (UWidget* Widget = Cast<UWidget>(Object); Widget && !LiveWidgets.Contains(Widget))
		{
			Widget->Rename(nullptr, GetTransientPackage(), REN_DontCreateRedirectors | REN_NonTransactional);
		}
	}

	TMap<FName, FGuid> CurrentGuids;
	Blueprint->ForEachSourceWidget([Blueprint, &CurrentGuids](UWidget* Widget)
	{
		const FGuid* ExistingGuid = Blueprint->WidgetVariableNameToGuidMap.Find(Widget->GetFName());
		CurrentGuids.Add(Widget->GetFName(), ExistingGuid ? *ExistingGuid : FGuid::NewDeterministicGuid(Widget->GetPathName()));
	});
	Blueprint->WidgetVariableNameToGuidMap = MoveTemp(CurrentGuids);
}

UMVVMBlueprintView* GetOrCreateView(UWidgetBlueprint* Blueprint, FGuid& ModelId)
{
	UMVVMWidgetBlueprintExtension_View* Extension = nullptr;
	for (const auto& Existing : Blueprint->GetExtensions())
	{
		if (UMVVMWidgetBlueprintExtension_View* ViewExtension = Cast<UMVVMWidgetBlueprintExtension_View>(Existing))
		{
			Extension = ViewExtension;
			break;
		}
	}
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
		if (Context.GetViewModelName() == FName(HealthContextName))
		{
			if (Context.GetViewModelClass() != UASOverheadHealthBarViewModel::StaticClass())
			{
				UE_LOG(LogTemp, Error, TEXT("MVVM context %s has an unexpected class in %s."), HealthContextName, *Blueprint->GetPathName());
				return nullptr;
			}
			ModelId = Context.GetViewModelId();
			return View;
		}
	}

	FMVVMBlueprintViewModelContext Context(UASOverheadHealthBarViewModel::StaticClass(), FName(HealthContextName));
	Context.CreationType = EMVVMBlueprintViewModelContextCreationType::Manual;
	Context.bOptional = true;
	Context.bCreateSetterFunction = true;
	ModelId = Context.GetViewModelId();
	View->AddViewModel(Context);
	return View;
}

void RemoveBindingsForWidget(UMVVMBlueprintView* View, FName WidgetName)
{
	TArray<FGuid> ExistingBindings;
	for (const FMVVMBlueprintViewBinding& Existing : View->GetBindings())
	{
		if (Existing.DestinationPath.GetWidgetName() == WidgetName)
		{
			ExistingBindings.Add(Existing.BindingId);
		}
	}
	for (const FGuid& BindingId : ExistingBindings)
	{
		View->RemoveBinding(View->GetBinding(BindingId));
	}
}

bool Bind(UWidgetBlueprint* Blueprint, UMVVMBlueprintView* View, const FGuid& ModelId, UWidget* Target,
	const TCHAR* SourceName, const TCHAR* DestinationName)
{
	FProperty* SourceProperty = FindFProperty<FProperty>(UASOverheadHealthBarViewModel::StaticClass(), SourceName);
	FProperty* DestinationProperty = FindFProperty<FProperty>(Target->GetClass(), DestinationName);
	if (!SourceProperty || !DestinationProperty)
	{
		UE_LOG(LogTemp, Error, TEXT("Could not find MVVM fields %s or %s."), SourceName, DestinationName);
		return false;
	}

	FMVVMBlueprintViewBinding& Binding = View->AddDefaultBinding();
	Binding.BindingId = FGuid::NewGuid();
	Binding.SourcePath.SetViewModelId(ModelId);
	Binding.SourcePath.AppendPropertyPath(Blueprint, UE::MVVM::FMVVMConstFieldVariant(SourceProperty));
	Binding.DestinationPath.SetWidgetName(Target->GetFName());
	Binding.DestinationPath.SetPropertyPath(Blueprint, UE::MVVM::FMVVMConstFieldVariant(DestinationProperty));
	return true;
}

bool Save(UWidgetBlueprint* Blueprint)
{
	PrepareWidgetGuids(Blueprint);
	FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(Blueprint);
	FKismetEditorUtilities::CompileBlueprint(Blueprint);
	if (Blueprint->Status == BS_Error)
	{
		UE_LOG(LogTemp, Error, TEXT("Overhead health bar WBP compile failed: %s"), *Blueprint->GetPathName());
		return false;
	}

	FSavePackageArgs Args;
	Args.TopLevelFlags = RF_Public | RF_Standalone;
	Args.SaveFlags = SAVE_NoError;
	const FString Filename = FPackageName::LongPackageNameToFilename(Blueprint->GetOutermost()->GetName(), FPackageName::GetAssetPackageExtension());
	if (!UPackage::SavePackage(Blueprint->GetOutermost(), Blueprint, *Filename, Args))
	{
		UE_LOG(LogTemp, Error, TEXT("Overhead health bar WBP save failed: %s"), *Filename);
		return false;
	}
	UE_LOG(LogTemp, Display, TEXT("OVERHEAD_HEALTH_BAR_READY: %s"), *Blueprint->GetPathName());
	return true;
}

UWidgetBlueprint* LoadOrCreateBlueprint()
{
	if (UWidgetBlueprint* Existing = LoadObject<UWidgetBlueprint>(nullptr, WidgetAssetPath))
	{
		if (Existing->ParentClass != UASOverheadHealthBarWidget::StaticClass())
		{
			UE_LOG(LogTemp, Error, TEXT("Existing asset has the wrong parent class: %s"), *Existing->GetPathName());
			return nullptr;
		}
		return Existing;
	}

	return Cast<UWidgetBlueprint>(FKismetEditorUtilities::CreateBlueprint(UASOverheadHealthBarWidget::StaticClass(),
		CreatePackage(WidgetAssetPath), FName(*FPackageName::GetShortName(WidgetAssetPath)), BPTYPE_Normal,
		UWidgetBlueprint::StaticClass(), UWidgetBlueprintGeneratedClass::StaticClass()));
}

bool AuthorOverheadHealthBar()
{
	UWidgetBlueprint* Blueprint = LoadOrCreateBlueprint();
	if (!Blueprint || !Blueprint->WidgetTree) return false;

	USizeBox* Root = GetOrCreateWidget<USizeBox>(Blueprint, TEXT("HealthBarRoot"));
	UVerticalBox* Layout = GetOrCreateWidget<UVerticalBox>(Blueprint, TEXT("HealthBarLayout"));
	UTextBlock* NameText = GetOrCreateWidget<UTextBlock>(Blueprint, TEXT("PlayerNameText"));
	USizeBox* BarBox = GetOrCreateWidget<USizeBox>(Blueprint, TEXT("HealthBarSizeBox"));
	UOverlay* Overlay = GetOrCreateWidget<UOverlay>(Blueprint, TEXT("HealthBarOverlay"));
	UImage* Background = GetOrCreateWidget<UImage>(Blueprint, TEXT("HealthBarBackground"));
	UProgressBar* Health = GetOrCreateWidget<UProgressBar>(Blueprint, TEXT("HealthProgressBar"));
	if (!Root || !Layout || !NameText || !BarBox || !Overlay || !Background || !Health) return false;

	Blueprint->WidgetTree->RootWidget = Root;
	Layout->ClearChildren();
	Root->SetContent(Layout);
	UVerticalBoxSlot* NameSlot = Layout->AddChildToVerticalBox(NameText);
	NameSlot->SetSize(FSlateChildSize(ESlateSizeRule::Automatic));
	NameSlot->SetHorizontalAlignment(HAlign_Center);
	UVerticalBoxSlot* BarSlot = Layout->AddChildToVerticalBox(BarBox);
	BarSlot->SetSize(FSlateChildSize(ESlateSizeRule::Automatic));
	BarSlot->SetHorizontalAlignment(HAlign_Fill);
	BarBox->SetContent(Overlay);
	BarBox->SetHeightOverride(6.0f);
	NameText->SetJustification(ETextJustify::Center);
	NameText->SetColorAndOpacity(FSlateColor(FLinearColor::White));
	NameText->SetShadowOffset(FVector2D(1.0, 1.0));
	NameText->SetShadowColorAndOpacity(FLinearColor(0.f, 0.f, 0.f, 0.8f));
	// Slate's shared composite font is not serialized into the widget asset, so reference the Roboto font asset.
	NameText->SetFont(FSlateFontInfo(LoadObject<UFont>(nullptr, TEXT("/Engine/EngineFonts/Roboto.Roboto")), 12, TEXT("Bold")));
	Overlay->ClearChildren();
	UOverlaySlot* BackgroundSlot = Overlay->AddChildToOverlay(Background);
	BackgroundSlot->SetHorizontalAlignment(HAlign_Fill);
	BackgroundSlot->SetVerticalAlignment(VAlign_Fill);
	UOverlaySlot* HealthSlot = Overlay->AddChildToOverlay(Health);
	HealthSlot->SetHorizontalAlignment(HAlign_Fill);
	HealthSlot->SetVerticalAlignment(VAlign_Fill);

	Background->SetBrush(*FCoreStyle::Get().GetBrush(TEXT("WhiteBrush")));
	Background->SetColorAndOpacity(FLinearColor(0.4f, 0.4f, 0.4f, 1.0f));
	Health->bIsVariable = true;
	Health->SetPercent(1.0f);
	Health->SetFillColorAndOpacity(FLinearColor::White);
	FProgressBarStyle Style = Health->GetWidgetStyle();
	Style.SetFillImage(*FCoreStyle::Get().GetBrush(TEXT("WhiteBrush")));
	Style.SetBackgroundImage(*FCoreStyle::Get().GetBrush(TEXT("WhiteBrush")));
	Style.BackgroundImage.TintColor = FSlateColor(FLinearColor::Transparent);
	Health->SetWidgetStyle(Style);
	Health->SetBorderPadding(FVector2D::ZeroVector);

	FGuid ModelId;
	UMVVMBlueprintView* View = GetOrCreateView(Blueprint, ModelId);
	if (!View) return false;
	RemoveBindingsForWidget(View, Health->GetFName());
	RemoveBindingsForWidget(View, NameText->GetFName());
	if (!Bind(Blueprint, View, ModelId, Health, TEXT("DisplayHealthPercent"), TEXT("Percent"))
		|| !Bind(Blueprint, View, ModelId, Health, TEXT("FillColor"), TEXT("FillColorAndOpacity"))
		|| !Bind(Blueprint, View, ModelId, NameText, TEXT("PlayerName"), TEXT("Text")))
	{
		return false;
	}
	return Save(Blueprint);
}
}

UASOverheadHealthBarAuthoringCommandlet::UASOverheadHealthBarAuthoringCommandlet()
{
	IsClient = false;
	IsServer = false;
	IsEditor = true;
	LogToConsole = true;
}

int32 UASOverheadHealthBarAuthoringCommandlet::Main(const FString& Params)
{
	return AuthorOverheadHealthBar() ? 0 : 1;
}
