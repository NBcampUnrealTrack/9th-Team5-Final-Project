#include "Characters/Player/ASOverheadHealthBarComponent.h"

#include "Characters/Player/ASOverheadHealthBarSettings.h"
#include "Characters/Player/UI/ASOverheadHealthBarWidget.h"
#include "Characters/Player/UI/ViewModels/ASOverheadHealthBarViewModel.h"
#include "Components/PrimitiveComponent.h"
#include "Components/WidgetComponent.h"
#include "GameFramework/Character.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "GAS/Attributes/ASHealthAttributeSet.h"
#include "TimerManager.h"

UASOverheadHealthBarComponent::UASOverheadHealthBarComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
}

void UASOverheadHealthBarComponent::BeginPlay()
{
	Super::BeginPlay();
	if (!GetWorld() || GetWorld()->GetNetMode() == NM_DedicatedServer) return;

	CreateHealthBarWidget();
	if (AbilitySystem.IsValid())
	{
		BindDelegates();
		RefreshFromAbilitySystem();
	}
	const UASOverheadHealthBarSettings* Settings = GetDefault<UASOverheadHealthBarSettings>();
	const float Interval = Settings ? FMath::Max(Settings->VisibilityCheckInterval, 0.05f) : 0.2f;
	GetWorld()->GetTimerManager().SetTimer(VisibilityTimerHandle, this,
		&UASOverheadHealthBarComponent::UpdateVisibilityAndAnchor, Interval, true);
	UpdateVisibilityAndAnchor();
}

void UASOverheadHealthBarComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	Unbind();
	if (GetWorld()) GetWorld()->GetTimerManager().ClearTimer(VisibilityTimerHandle);
	if (WidgetComponent) WidgetComponent->DestroyComponent();
	WidgetComponent = nullptr;
	Super::EndPlay(EndPlayReason);
}

void UASOverheadHealthBarComponent::CreateHealthBarWidget()
{
	const UASOverheadHealthBarSettings* Settings = GetDefault<UASOverheadHealthBarSettings>();
	UClass* WidgetClass = Settings ? Settings->WidgetClass.LoadSynchronous() : nullptr;
	if (!WidgetClass)
	{
		UE_LOG(LogTemp, Warning, TEXT("Overhead health bar widget class is not configured."));
		return;
	}
	AActor* Owner = GetOwner();
	if (!Owner) return;
	WidgetComponent = NewObject<UWidgetComponent>(Owner, TEXT("OverheadHealthBarWidget"));
	if (!WidgetComponent) return;
	WidgetComponent->SetupAttachment(Owner->GetRootComponent());
	WidgetComponent->SetWidgetSpace(EWidgetSpace::Screen);
	WidgetComponent->SetDrawAtDesiredSize(false);
	WidgetComponent->SetDrawSize(Settings->BarSize);
	WidgetComponent->SetPivot(FVector2D(0.5f, 1.f));
	WidgetComponent->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	WidgetComponent->SetGenerateOverlapEvents(false);
	WidgetComponent->SetCanEverAffectNavigation(false);
	WidgetComponent->SetWindowFocusable(false);
	WidgetComponent->SetTickWhenOffscreen(false);
	WidgetComponent->SetUsingAbsoluteScale(true);
	WidgetComponent->SetWidgetClass(WidgetClass);
	WidgetComponent->RegisterComponent();
	WidgetComponent->InitWidget();
	if (UASOverheadHealthBarWidget* Widget = Cast<UASOverheadHealthBarWidget>(WidgetComponent->GetUserWidgetObject()))
	{
		ViewModel = NewObject<UASOverheadHealthBarViewModel>(this);
		ViewModel->SetBaseColor(Settings->BaseFillColor);
		ViewModel->SetHealthAnimationDuration(Settings->HealthAnimationDuration);
		Widget->SetHealthBarViewModel(ViewModel);
	}
}

void UASOverheadHealthBarComponent::BindAbilitySystem(UAbilitySystemComponent* InAbilitySystem)
{
	if (GetWorld() && GetWorld()->GetNetMode() == NM_DedicatedServer) return;
	if (AbilitySystem.Get() == InAbilitySystem && HealthChangedHandle.IsValid()) return;
	Unbind();
	AbilitySystem = InAbilitySystem;
	if (!AbilitySystem.IsValid()) return;
	BindDelegates();
	RefreshFromAbilitySystem();
}

void UASOverheadHealthBarComponent::Unbind()
{
	if (UAbilitySystemComponent* ASC = AbilitySystem.Get())
	{
		if (HealthChangedHandle.IsValid())
			ASC->GetGameplayAttributeValueChangeDelegate(UASHealthAttributeSet::GetHealthAttribute()).Remove(HealthChangedHandle);
		if (MaxHealthChangedHandle.IsValid())
			ASC->GetGameplayAttributeValueChangeDelegate(UASHealthAttributeSet::GetMaxHealthAttribute()).Remove(MaxHealthChangedHandle);
		for (const FStatusTagDelegate& Entry : StatusTagDelegates)
		{
			if (Entry.Handle.IsValid()) ASC->RegisterGameplayTagEvent(Entry.Tag, EGameplayTagEventType::NewOrRemoved).Remove(Entry.Handle);
		}
	}
	HealthChangedHandle.Reset();
	MaxHealthChangedHandle.Reset();
	StatusTagDelegates.Reset();
	AbilitySystem.Reset();
}

FLinearColor UASOverheadHealthBarComponent::ResolveFillColor(const TConstArrayView<FASOverheadHealthStatusColor> Rows,
	const FGameplayTagContainer& OwnedTags, const FLinearColor& Base)
{
	const FASOverheadHealthStatusColor* BestMatch = nullptr;
	for (const FASOverheadHealthStatusColor& Row : Rows)
	{
		if (!Row.StatusTag.IsValid() || !OwnedTags.HasTagExact(Row.StatusTag)) continue;
		if (!BestMatch || Row.Priority > BestMatch->Priority) BestMatch = &Row;
	}
	return BestMatch ? BestMatch->Color : Base;
}

void UASOverheadHealthBarComponent::BindDelegates()
{
	UAbilitySystemComponent* ASC = AbilitySystem.Get();
	if (!ASC || HealthChangedHandle.IsValid()) return;
	HealthChangedHandle = ASC->GetGameplayAttributeValueChangeDelegate(UASHealthAttributeSet::GetHealthAttribute())
		.AddUObject(this, &UASOverheadHealthBarComponent::HandleHealthChanged);
	MaxHealthChangedHandle = ASC->GetGameplayAttributeValueChangeDelegate(UASHealthAttributeSet::GetMaxHealthAttribute())
		.AddUObject(this, &UASOverheadHealthBarComponent::HandleMaxHealthChanged);
	if (const UASOverheadHealthBarSettings* Settings = GetDefault<UASOverheadHealthBarSettings>())
	{
		for (const FASOverheadHealthStatusColor& Row : Settings->StatusColors)
		{
			if (!Row.StatusTag.IsValid()) continue;
			FStatusTagDelegate& Entry = StatusTagDelegates.AddDefaulted_GetRef();
			Entry.Tag = Row.StatusTag;
			Entry.Handle = ASC->RegisterGameplayTagEvent(Row.StatusTag, EGameplayTagEventType::NewOrRemoved)
				.AddUObject(this, &UASOverheadHealthBarComponent::HandleStatusTagChanged);
		}
	}
}

void UASOverheadHealthBarComponent::RefreshFromAbilitySystem()
{
	UAbilitySystemComponent* ASC = AbilitySystem.Get();
	if (!ASC) return;
	const UASHealthAttributeSet* HealthSet = ASC->GetSet<UASHealthAttributeSet>();
	if (ViewModel && HealthSet) ViewModel->SetHealth(HealthSet->GetHealth(), HealthSet->GetMaxHealth());
	RefreshStatusColor();
}

void UASOverheadHealthBarComponent::RefreshStatusColor()
{
	const UASOverheadHealthBarSettings* Settings = GetDefault<UASOverheadHealthBarSettings>();
	UAbilitySystemComponent* ASC = AbilitySystem.Get();
	if (!Settings || !ViewModel) return;
	FGameplayTagContainer OwnedTags;
	if (ASC) ASC->GetOwnedGameplayTags(OwnedTags);
	ViewModel->SetStatusColor(ResolveFillColor(Settings->StatusColors, OwnedTags, Settings->BaseFillColor));
}

void UASOverheadHealthBarComponent::HandleHealthChanged(const FOnAttributeChangeData& Data)
{
	if (!ViewModel) return;
	const UASHealthAttributeSet* HealthSet = AbilitySystem.IsValid() ? AbilitySystem->GetSet<UASHealthAttributeSet>() : nullptr;
	ViewModel->SetHealth(Data.NewValue, HealthSet ? HealthSet->GetMaxHealth() : 0.f);
}

void UASOverheadHealthBarComponent::HandleMaxHealthChanged(const FOnAttributeChangeData& Data)
{
	if (!ViewModel) return;
	const UASHealthAttributeSet* HealthSet = AbilitySystem.IsValid() ? AbilitySystem->GetSet<UASHealthAttributeSet>() : nullptr;
	ViewModel->SetHealth(HealthSet ? HealthSet->GetHealth() : 0.f, Data.NewValue);
}

void UASOverheadHealthBarComponent::HandleStatusTagChanged(const FGameplayTag, const int32)
{
	RefreshStatusColor();
}

void UASOverheadHealthBarComponent::UpdateVisibilityAndAnchor()
{
	if (!WidgetComponent || !GetWorld() || !GetOwner()) return;
	const UASOverheadHealthBarSettings* Settings = GetDefault<UASOverheadHealthBarSettings>();
	if (!Settings) return;
	if (ACharacter* Character = Cast<ACharacter>(GetOwner()))
	{
		if (UPrimitiveComponent* Mesh = Character->GetMesh())
		{
			Mesh->UpdateBounds();
			WidgetComponent->SetWorldLocation(Mesh->Bounds.Origin + FVector(0.f, 0.f,
				Mesh->Bounds.BoxExtent.Z + Settings->HeightAboveHead));
		}
	}
	bool bShouldShow = true;
	if (const ACharacter* Character = Cast<ACharacter>(GetOwner()); Character && Character->IsLocallyControlled() && !Settings->bShowForLocalPlayer)
		bShouldShow = false;
	if (bShouldShow && Settings->MaxVisibleDistance > 0.f)
	{
		const float MaxDistanceSq = FMath::Square(Settings->MaxVisibleDistance);
		bShouldShow = false;
		for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
		{
			const APlayerController* Controller = It->Get();
			// 관전 중에는 Pawn이 없거나 죽어 있으므로 현재 보고 있는 대상(ViewTarget)을 기준으로 거리를 잰다.
				const AActor* Reference = Controller ? Controller->GetViewTarget() : nullptr;
				if (Controller && !Reference) Reference = Controller->GetPawn();
				if (Controller && Controller->IsLocalController() && Reference
				&& FVector::DistSquared(Reference->GetActorLocation(), GetOwner()->GetActorLocation()) <= MaxDistanceSq)
			{
				bShouldShow = true;
				break;
			}
		}
	}
	if (ViewModel)
	{
		if (Settings->bHideWhenDead && ViewModel->GetCurrentHealth() <= 0.f) bShouldShow = false;
		if (Settings->bHideWhenFullHealth && ViewModel->GetMaxHealth() > 0.f
			&& ViewModel->GetCurrentHealth() >= ViewModel->GetMaxHealth()) bShouldShow = false;
		ViewModel->SetVisible(bShouldShow);
		if (const APawn* OwnerPawn = Cast<APawn>(GetOwner()))
		{
			if (const APlayerState* PlayerState = OwnerPawn->GetPlayerState())
			{
				ViewModel->SetPlayerName(FText::FromString(PlayerState->GetPlayerName()));
			}
		}
	}
	WidgetComponent->SetVisibility(bShouldShow, true);
}
