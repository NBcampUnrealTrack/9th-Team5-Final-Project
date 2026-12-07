#include "MapSystem/Vision/ASVisibilityComponent.h"

#include "AbilitySystemComponent.h"
#include "Abilities/GameplayAbility.h"
#include "Characters/Enemy/ASMonsterCharacter.h"
#include "Components/MeshComponent.h"
#include "Components/PrimitiveComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "GameFramework/PlayerState.h"
#include "GameplayEffect.h"
#include "GameplayEffectExtension.h"
#include "GAS/Attributes/ASHealthAttributeSet.h"
#include "MapSystem/Shared/ASMapAbilityUtils.h"
#include "MapSystem/Vision/ASVisionDefinition.h"
#include "MapSystem/Vision/ASFogMaterialBinding.h"
#include "MapSystem/Vision/ASFogOfWarManager.h"
#include "MapSystem/Vision/ASVisionFunctionLibrary.h"
#include "MapSystem/Vision/ASVisionWorldSubsystem.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Net/UnrealNetwork.h"

namespace
{
	const FName FogExploredCutoffParameter(TEXT("FogExploredCutoff"));

	bool BindFogMesh(UMeshComponent& Mesh, AActor& Owner, bool bBypassFog, float FogExploredCutoff)
	{
		const int32 MaterialCount = Mesh.GetNumMaterials();
		UMaterialInterface* Overlay = Mesh.GetOverlayMaterial();
		if (MaterialCount == 0 || (Overlay && !ASFogMaterialBinding::SupportsFog(Overlay)))
		{
			return false;
		}
		for (int32 Index = 0; Index < MaterialCount; ++Index)
		{
			if (!ASFogMaterialBinding::SupportsFog(Mesh.GetMaterial(Index)))
			{
				return false;
			}
		}

		for (int32 Index = 0; Index < MaterialCount; ++Index)
		{
			UMaterialInstanceDynamic* Material = Cast<UMaterialInstanceDynamic>(Mesh.GetMaterial(Index));
			if (!Material)
			{
				Material = Mesh.CreateDynamicMaterialInstance(Index);
			}
			if (!Material)
			{
				return false;
			}
			ASFogMaterialBinding::Register(Owner, *Material, bBypassFog);
			Material->SetScalarParameterValue(FogExploredCutoffParameter, FogExploredCutoff);
		}

		if (Overlay)
		{
			UMaterialInstanceDynamic* Material = Cast<UMaterialInstanceDynamic>(Overlay);
			if (!Material)
			{
				Material = UMaterialInstanceDynamic::Create(Overlay, &Mesh);
				if (!Material)
				{
					return false;
				}
				Mesh.SetOverlayMaterial(Material);
			}
			ASFogMaterialBinding::Register(Owner, *Material, bBypassFog);
			Material->SetScalarParameterValue(FogExploredCutoffParameter, FogExploredCutoff);
		}
		return true;
	}
}

UASVisibilityComponent::UASVisibilityComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	SetIsReplicatedByDefault(true);
}

void UASVisibilityComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME(UASVisibilityComponent, VisibleTeamMask);
	DOREPLIFETIME(UASVisibilityComponent, MarkerType);
}

void UASVisibilityComponent::SetMarkerType(EASMapMarkerType NewMarkerType)
{
	if (MarkerType != NewMarkerType && GetOwner() && GetOwner()->HasAuthority())
	{
		MarkerType = NewMarkerType;
		OnRep_MarkerType();
	}
}

void UASVisibilityComponent::BeginPlay()
{
	Super::BeginPlay();

	if (UASVisionWorldSubsystem* Subsystem = UASVisionWorldSubsystem::Get(this))
	{
		Subsystem->RegisterVisibilityTarget(this);
	}

	if (AActor* Owner = GetOwner(); Owner && Owner->HasAuthority())
	{
		// 소유자의 인터페이스 포인터 초기화 전에도 직접 소유한 ASC 컴포넌트를 찾아 공격과 체력 변경을 바인딩한다.
		// PlayerState의 ASC가 나중에 생기는 액터는 바인딩하지 않으며,
		// NotifyAttackStarted를 직접 호출할 수 있다.
		if (UAbilitySystemComponent* ASC = ASMapAbilityUtils::FindAbilitySystemComponent(GetOwner()))
		{
			BoundAbilitySystemComponent = ASC;
			AbilityActivatedDelegateHandle = ASC->AbilityActivatedCallbacks.AddUObject(this, &UASVisibilityComponent::HandleAbilityActivated);
			HealthChangedDelegateHandle = ASC->GetGameplayAttributeValueChangeDelegate(UASHealthAttributeSet::GetHealthAttribute()).AddUObject(this, &UASVisibilityComponent::HandleHealthChanged);
		}

		bOwnerAlwaysRelevantByDefault = Owner->bAlwaysRelevant;
		if (bAlwaysVisible)
		{
			VisibleTeamMask = 0xFF;
			if (bRelevantWhileTeamVisible)
			{
				Owner->bAlwaysRelevant = true;
			}
		}
	}

	UpdateLocalPresentation(true);
}

void UASVisibilityComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UAbilitySystemComponent* ASC = BoundAbilitySystemComponent.Get())
	{
		ASC->AbilityActivatedCallbacks.Remove(AbilityActivatedDelegateHandle);
		ASC->GetGameplayAttributeValueChangeDelegate(UASHealthAttributeSet::GetHealthAttribute()).Remove(HealthChangedDelegateHandle);
	}
	AbilityActivatedDelegateHandle.Reset();
	HealthChangedDelegateHandle.Reset();
	BoundAbilitySystemComponent.Reset();

	if (UASVisionWorldSubsystem* Subsystem = UASVisionWorldSubsystem::Get(this))
	{
		Subsystem->UnregisterVisibilityTarget(this);
	}

	Super::EndPlay(EndPlayReason);
}

void UASVisibilityComponent::ServerSetVisibleTeamMask(uint8 NewMask)
{
	if (!GetOwner() || !GetOwner()->HasAuthority())
	{
		return;
	}

	if (bAlwaysVisible)
	{
		NewMask = 0xFF;
	}

	if (VisibleTeamMask != NewMask)
	{
		VisibleTeamMask = NewMask;

		// 팀 시야는 공유된다. 팀원 한 명이 보는 대상은 모든 팀원에게 복제되어야 한다.
		if (bRelevantWhileTeamVisible)
		{
			GetOwner()->bAlwaysRelevant = bOwnerAlwaysRelevantByDefault || NewMask != 0;
		}

		// 서버에서는 OnRep가 실행되지 않는다. 리슨 서버 호스트도 갱신이 필요하다.
		UpdateLocalPresentation(false);
	}
}

void UASVisibilityComponent::HandleAbilityActivated(UGameplayAbility* Ability)
{
	const UASVisionWorldSubsystem* Subsystem = UASVisionWorldSubsystem::Get(this);
	const AASFogOfWarManager* Manager = Subsystem ? Subsystem->GetFogOfWarManager() : nullptr;
	const UASVisionDefinition* Definition = Manager ? Manager->GetVisionDefinition() : nullptr;
	if (IsValid(Ability) && Definition && Ability->GetAssetTags().HasAny(Definition->AttackRevealAbilityTags))
	{
		NotifyAttackStarted();
	}
}

void UASVisibilityComponent::HandleHealthChanged(const FOnAttributeChangeData& Data)
{
	if (Data.NewValue < Data.OldValue && Data.GEModData)
	{
		// 플레이어의 PlayerState가 가한 피해만 수풀 은폐를 해제한다.
		const FGameplayEffectContextHandle& Context = Data.GEModData->EffectSpec.GetEffectContext();
		if (Cast<APlayerState>(Context.GetOriginalInstigator()))
		{
			NotifyAttackStarted();
		}
	}
}

void UASVisibilityComponent::NotifyAttackStarted(float RevealSeconds)
{
	const UWorld* World = GetWorld();
	if (!World || !GetOwner() || !GetOwner()->HasAuthority())
	{
		return;
	}

	if (RevealSeconds < 0.0f)
	{
		const UASVisionWorldSubsystem* Subsystem = UASVisionWorldSubsystem::Get(this);
		const AASFogOfWarManager* Manager = Subsystem ? Subsystem->GetFogOfWarManager() : nullptr;
		const UASVisionDefinition* Definition = Manager ? Manager->GetVisionDefinition() : nullptr;
		RevealSeconds = Definition ? Definition->Settings.AttackRevealSeconds : FASVisionSettings().AttackRevealSeconds;
	}

	const double Now = UASVisionFunctionLibrary::GetServerTimeSeconds(this);
	RevealEndServerTime = FMath::Max(RevealEndServerTime, Now + RevealSeconds);
}

bool UASVisibilityComponent::IsVisibleToTeam(int32 TeamId) const
{
	if (bAlwaysVisible)
	{
		return true;
	}

	return TeamId >= 0 && TeamId < 8 && (VisibleTeamMask & (1 << TeamId)) != 0;
}

bool UASVisibilityComponent::IsVisibleToLocalTeam() const
{
	return bBossIntroVisible || IsVisibleToTeam(UASVisionFunctionLibrary::GetLocalTeamId(this));
}

void UASVisibilityComponent::SetBossIntroVisible(bool bVisible)
{
	bBossIntroVisible = bVisible;
	RefreshLocalPresentation();
}

void UASVisibilityComponent::RefreshLocalPresentation()
{
	UpdateLocalPresentation(true);
}

void UASVisibilityComponent::RefreshFogPresentation()
{
	if (GetOwner() && GetOwner()->IsA<AASMonsterCharacter>())
	{
		// 부착 메시와 Blueprint에서 교체한 재질은 팀 비트가 바뀌지 않아도 갱신한다.
		UpdateLocalPresentation(true);
	}
}

void UASVisibilityComponent::OnRep_VisibleTeamMask()
{
	UpdateLocalPresentation(false);
}

void UASVisibilityComponent::OnRep_MarkerType()
{
	if (HasBegunPlay())
	{
		RefreshFogPresentation();
	}
}

void UASVisibilityComponent::UpdateLocalPresentation(bool bForce)
{
	// 전용 서버의 화면을 보는 사람은 없다.
	if (GetNetMode() == NM_DedicatedServer)
	{
		return;
	}

	const bool bVisible = IsVisibleToLocalTeam();
	if (!bForce && bPresentationInitialized && bVisible == bLocallyVisible)
	{
		return;
	}

	bLocallyVisible = bVisible;
	bPresentationInitialized = true;

	if (bHideOwnerWhenNotVisible)
	{
		const UASVisionWorldSubsystem* Subsystem = UASVisionWorldSubsystem::Get(this);
		const AASFogOfWarManager* Manager = Subsystem ? Subsystem->GetFogOfWarManager() : nullptr;
		const AActor* Owner = GetOwner();
		float FogExploredCutoff = 0.0f;
		if (const UASVisionDefinition* Definition = Manager ? Manager->GetVisionDefinition() : nullptr;
			MarkerType == EASMapMarkerType::Boss && Definition && Definition->UnexploredAlpha > Definition->ExploredAlpha)
		{
			// 보스 픽셀은 회색 탐색 영역과 검은 미탐색 영역의 중간 알파에서 잘린다.
			FogExploredCutoff = (Definition->ExploredAlpha + Definition->UnexploredAlpha) * (0.5f / 255.0f);
		}
		// 일반 적은 수풀 은폐를 적용하고, 보스의 몸체는 탐색 경계 마스크로 표시한다.
		const bool bAllowClippedMeshes = Owner && Owner->IsA<AASMonsterCharacter>() && Manager
			&& (bVisible || FogExploredCutoff > 0.0f || !Manager->IsLocationConcealedByBushLocally(Owner->GetActorLocation()));
		SetOwnerPresentationVisible(bVisible, bAllowClippedMeshes, FogExploredCutoff, Manager);
	}
}

void UASVisibilityComponent::SetOwnerPresentationVisible(bool bVisible, bool bAllowClippedMeshes, float FogExploredCutoff,
	const AASFogOfWarManager* Manager)
{
	AActor* Owner = GetOwner();
	if (!Owner)
	{
		return;
	}

	if (bVisible)
	{
		for (const TWeakObjectPtr<UPrimitiveComponent>& Primitive : HiddenPrimitives)
		{
			if (UPrimitiveComponent* Resolved = Primitive.Get())
			{
				Resolved->SetVisibility(true, false);
			}
		}
		HiddenPrimitives.Reset();
	}
	else
	{
		HiddenPrimitives.RemoveAllSwap([](const TWeakObjectPtr<UPrimitiveComponent>& Primitive) { return !Primitive.IsValid(); });
	}
	const AASMonsterCharacter* Monster = Cast<AASMonsterCharacter>(Owner);
	const bool bClipMonsterMeshes = Monster != nullptr;
	const bool bUseLegacyHiddenBoneUpdates = !bVisible && Owner->HasAuthority() && (!Monster || !Monster->IsEliteSpider());
	if (bVisible && !bClipMonsterMeshes)
	{
		return;
	}
	const bool bBypassFog = bAlwaysVisible || bBossIntroVisible;
	const UPrimitiveComponent* FogAttachment = Monster ? Monster->GetFogPresentationAttachment() : nullptr;
	const bool bShowFogAttachment = FogAttachment && (bBypassFog || (bVisible
		&& (!Manager || Manager->IsLocationVisibleLocally(FogAttachment->Bounds.Origin))));

	TArray<AActor*> Actors;
	Owner->GetAttachedActors(Actors, true, true);
	Actors.Add(Owner);

	for (AActor* Actor : Actors)
	{
		if (!IsValid(Actor))
		{
			continue;
		}
		TInlineComponentArray<UPrimitiveComponent*> Primitives(Actor);

		for (UPrimitiveComponent* Primitive : Primitives)
		{
			if (!Primitive)
			{
				continue;
			}
			if (bUseLegacyHiddenBoneUpdates)
			{
				if (USkeletalMeshComponent* SkeletalMesh = Cast<USkeletalMeshComponent>(Primitive))
				{
					// 정예 거미는 캐릭터에서 공격 중에만 본 갱신을 활성화한다.
					SkeletalMesh->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
				}
			}
			UMeshComponent* Mesh = bClipMonsterMeshes ? Cast<UMeshComponent>(Primitive) : nullptr;
			const bool bHasFogMaterial = Mesh && BindFogMesh(*Mesh, *Owner, bBypassFog, FogExploredCutoff);
			if (FogAttachment && (Primitive == FogAttachment || Primitive->IsAttachedTo(FogAttachment)))
			{
				// Pose updates own equipment readiness through SetVisibility.
				Primitive->SetHiddenInGame(!bShowFogAttachment && !(bHasFogMaterial && bAllowClippedMeshes));
				continue;
			}
			if (bVisible || (bHasFogMaterial && bAllowClippedMeshes))
			{
				if (HiddenPrimitives.RemoveSingleSwap(Primitive) > 0)
				{
					Primitive->SetVisibility(true, false);
				}
				continue;
			}
			// 현재 표시된 것만 숨겨 복원 시 의도적으로 숨긴 부분이 드러나지 않게 한다.
			if (!Primitive->IsVisible())
			{
				continue;
			}

			Primitive->SetVisibility(false, false);
			HiddenPrimitives.AddUnique(Primitive);
		}
	}
}
