#include "ASPlayerStatusHealthColorCommandlet.h"

#include "Blueprint/WidgetTree.h"
#include "Core/UI/ViewModels/ASPlayerStatusViewModel.h"
#include "MVVMBlueprintView.h"
#include "MVVMBlueprintViewBinding.h"
#include "MVVMBlueprintViewModelContext.h"
#include "MVVMWidgetBlueprintExtension_View.h"
#include "Components/ProgressBar.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "UObject/SavePackage.h"
#include "WidgetBlueprint.h"

namespace
{
const TCHAR* PanelPath = TEXT("/Game/ApocalypseSurvival/Core/UI/HUD/WBP_PlayerStatusPanel.WBP_PlayerStatusPanel");

void Dump(const TCHAR* Label, const UProgressBar* Bar)
{
	const FProgressBarStyle& Style = Bar->GetWidgetStyle();
	UE_LOG(LogTemp, Display, TEXT("HEALTHCOLOR %s fill=%s fillImageTint=%s bgTint=%s markerTint=%s"), Label,
		*Bar->GetFillColorAndOpacity().ToString(), *Style.FillImage.TintColor.GetSpecifiedColor().ToString(),
		*Style.BackgroundImage.TintColor.GetSpecifiedColor().ToString(), *Style.MarqueeImage.TintColor.GetSpecifiedColor().ToString());
}
}

UASPlayerStatusHealthColorCommandlet::UASPlayerStatusHealthColorCommandlet()
{
	IsClient = false;
	IsServer = false;
	IsEditor = true;
	LogToConsole = true;
}

int32 UASPlayerStatusHealthColorCommandlet::Main(const FString& Params)
{
	UWidgetBlueprint* Blueprint = LoadObject<UWidgetBlueprint>(nullptr, PanelPath);
	if (!Blueprint || !Blueprint->WidgetTree) return 1;
	UProgressBar* Health = Cast<UProgressBar>(Blueprint->WidgetTree->FindWidget(TEXT("HealthBar")));
	UProgressBar* Trail = Cast<UProgressBar>(Blueprint->WidgetTree->FindWidget(TEXT("HealthTrailBar")));
	if (!Health) return 1;
	Dump(TEXT("HealthBar"), Health);
	if (Trail) Dump(TEXT("HealthTrailBar"), Trail);
	UMVVMBlueprintView* View = nullptr;
	for (const auto& Extension : Blueprint->GetExtensions())
	{
		if (UMVVMWidgetBlueprintExtension_View* ViewExtension = Cast<UMVVMWidgetBlueprintExtension_View>(Extension))
		{
			View = ViewExtension->GetBlueprintView();
			break;
		}
	}
	if (!View) return 1;
	FGuid ModelId;
	for (const FMVVMBlueprintViewModelContext& Context : View->GetViewModels())
	{
		UE_LOG(LogTemp, Display, TEXT("HEALTHCOLOR context %s class=%s"), *Context.GetViewModelName().ToString(), *GetNameSafe(Context.GetViewModelClass()));
		if (Context.GetViewModelClass() == UASPlayerStatusViewModel::StaticClass()) ModelId = Context.GetViewModelId();
	}
	if (!ModelId.IsValid()) return 1;

	for (const FMVVMBlueprintViewBinding& Existing : View->GetBindings())
	{
		if (Existing.DestinationPath.GetWidgetName() == Health->GetFName())
		{
			UE_LOG(LogTemp, Display, TEXT("HEALTHCOLOR existing binding on HealthBar dest=%s"), *Existing.DestinationPath.GetPropertyPath(Blueprint->GeneratedClass));
		}
	}
	if (Params.Contains(TEXT("-dump"))) return 0;

	// 기존 FillColorAndOpacity 바인딩이 있으면 지우고 새로 건다.
	TArray<FGuid> OldBindings;
	for (const FMVVMBlueprintViewBinding& Existing : View->GetBindings())
	{
		if (Existing.DestinationPath.GetWidgetName() == Health->GetFName()
			&& Existing.DestinationPath.GetPropertyPath(Blueprint->GeneratedClass) == TEXT("FillColorAndOpacity"))
		{
			OldBindings.Add(Existing.BindingId);
		}
	}
	for (const FGuid& Id : OldBindings) View->RemoveBinding(View->GetBinding(Id));
	FProperty* SourceProperty = FindFProperty<FProperty>(UASPlayerStatusViewModel::StaticClass(), TEXT("HealthFillColor"));
	FProperty* DestinationProperty = FindFProperty<FProperty>(Health->GetClass(), TEXT("FillColorAndOpacity"));
	if (!SourceProperty || !DestinationProperty) return 1;
	FMVVMBlueprintViewBinding& Binding = View->AddDefaultBinding();
	Binding.BindingId = FGuid::NewGuid();
	Binding.SourcePath.SetViewModelId(ModelId);
	Binding.SourcePath.AppendPropertyPath(Blueprint, UE::MVVM::FMVVMConstFieldVariant(SourceProperty));
	Binding.DestinationPath.SetWidgetName(Health->GetFName());
	Binding.DestinationPath.SetPropertyPath(Blueprint, UE::MVVM::FMVVMConstFieldVariant(DestinationProperty));

	Health->SetFillColorAndOpacity(FLinearColor::White);
	FProgressBarStyle Style = Health->GetWidgetStyle();
	Style.FillImage.TintColor = FSlateColor(FLinearColor::White);
	Health->SetWidgetStyle(Style);
	FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(Blueprint);
	FKismetEditorUtilities::CompileBlueprint(Blueprint);
	if (Blueprint->Status == BS_Error) return 1;

	FSavePackageArgs Args;
	Args.TopLevelFlags = RF_Public | RF_Standalone;
	Args.SaveFlags = SAVE_NoError;
	const FString Filename = FPackageName::LongPackageNameToFilename(Blueprint->GetOutermost()->GetName(), FPackageName::GetAssetPackageExtension());
	if (!UPackage::SavePackage(Blueprint->GetOutermost(), Blueprint, *Filename, Args)) return 1;
	UE_LOG(LogTemp, Display, TEXT("PLAYER_STATUS_HEALTH_WHITE_READY"));
	return 0;
}
