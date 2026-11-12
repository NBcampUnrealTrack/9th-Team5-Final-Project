#include "GAS/GameplayCues/BossSpider/ASBossSpiderMeleeTrailGameplayCue.h"

#include "Components/SkeletalMeshComponent.h"
#include "GameFramework/Character.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"

AASBossSpiderMeleeTrailGameplayCue::AASBossSpiderMeleeTrailGameplayCue()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = false;
	PrimaryActorTick.TickGroup = TG_PostUpdateWork;
	bAutoDestroyOnRemove = true;
	bAutoAttachToOwner = false;
	bUniqueInstancePerInstigator = false;
	bUniqueInstancePerSourceObject = false;
}

void AASBossSpiderMeleeTrailGameplayCue::Tick(const float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	UpdateTrailTransforms();
}

bool AASBossSpiderMeleeTrailGameplayCue::OnActive_Implementation(AActor* MyTarget,
	const FGameplayCueParameters& Parameters)
{
	(void)Parameters;
	return StartTrail(MyTarget);
}

bool AASBossSpiderMeleeTrailGameplayCue::WhileActive_Implementation(AActor* MyTarget,
	const FGameplayCueParameters& Parameters)
{
	(void)Parameters;
	return StartTrail(MyTarget);
}

bool AASBossSpiderMeleeTrailGameplayCue::OnRemove_Implementation(AActor* MyTarget,
	const FGameplayCueParameters& Parameters)
{
	(void)MyTarget;
	(void)Parameters;
	StopTrail();
	return true;
}

bool AASBossSpiderMeleeTrailGameplayCue::Recycle()
{
	StopTrail();
	return Super::Recycle();
}

bool AASBossSpiderMeleeTrailGameplayCue::StartTrail(AActor* MyTarget)
{
	if (!IsValid(MyTarget) || !TrailSystem || MyTarget->GetNetMode() == NM_DedicatedServer)
	{
		UE_LOG(LogTemp, Warning,
			TEXT("[BossSpiderMeleeVFX] Trail Cue rejected. Target=%s System=%s NetMode=%d"),
			*GetNameSafe(MyTarget), *GetNameSafe(TrailSystem),
			IsValid(MyTarget) ? static_cast<int32>(MyTarget->GetNetMode()) : -1);
		return false;
	}

	if (!ActiveTrailComponents.IsEmpty())
	{
		return true;
	}

	const ACharacter* Character = Cast<ACharacter>(MyTarget);
	USkeletalMeshComponent* Mesh = Character
		? Character->GetMesh()
		: MyTarget->FindComponentByClass<USkeletalMeshComponent>();
	if (!IsValid(Mesh))
	{
		UE_LOG(LogTemp, Warning,
			TEXT("[BossSpiderMeleeVFX] Trail Cue found no SkeletalMeshComponent. Target=%s"),
			*GetNameSafe(MyTarget));
		return false;
	}

	TArray<TPair<FName, FName>, TInlineAllocator<2>> AttachmentSpans;
	if (bUseAttachmentSpan)
	{
		AttachmentSpans.Emplace(LeftSpanStartPoint, LeftSpanEndPoint);
		AttachmentSpans.Emplace(RightSpanStartPoint, RightSpanEndPoint);
	}
	else
	{
		AttachmentSpans.Emplace(LeftAttachPoint, LeftAttachPoint);
		AttachmentSpans.Emplace(RightAttachPoint, RightAttachPoint);
	}

	ActiveMesh = Mesh;
	TArray<FString, TInlineAllocator<2>> SpawnedSpanDescriptions;
	for (const TPair<FName, FName>& Span : AttachmentSpans)
	{
		if (!IsValidAttachment(*Mesh, Span.Key) || !IsValidAttachment(*Mesh, Span.Value))
		{
			UE_LOG(LogTemp, Warning,
				TEXT("[BossSpiderMeleeVFX] Trail span attachment does not exist. Target=%s Start=%s End=%s"),
				*GetNameSafe(MyTarget), *Span.Key.ToString(), *Span.Value.ToString());
			continue;
		}

		const FVector StartLocation = Mesh->GetSocketLocation(Span.Key);
		const FVector EndLocation = Mesh->GetSocketLocation(Span.Value);
		const FVector SpawnLocation = (StartLocation + EndLocation) * 0.5f;
		UNiagaraComponent* Component = UNiagaraFunctionLibrary::SpawnSystemAtLocation(
			GetWorld(), TrailSystem, SpawnLocation, FRotator::ZeroRotator,
			FVector::OneVector, false, false, ENCPoolMethod::None, true);
		if (!IsValid(Component))
		{
			continue;
		}

		ConfigureTrailComponent(*Component);
		if (bUseAttachmentSpan)
		{
			Component->SetVariableFloat(
				TEXT("User.Trail Width"),
				FMath::Max(TrailWidth, FVector::Distance(StartLocation, EndLocation) * SpanWidthScale));
		}
		Component->Activate(true);
		ActiveTrailComponents.Add(Component);
		ActiveSpanStartPoints.Add(Span.Key);
		ActiveSpanEndPoints.Add(Span.Value);
		SpawnedSpanDescriptions.Add(FString::Printf(TEXT("%s->%s"),
			*Span.Key.ToString(), *Span.Value.ToString()));
	}
	SetActorTickEnabled(!ActiveTrailComponents.IsEmpty());

	UE_LOG(LogTemp, Log,
		TEXT("[BossSpiderMeleeVFX] Trail Cue started. Target=%s System=%s Components=%d Spans=%s"),
		*GetNameSafe(MyTarget), *GetNameSafe(TrailSystem), ActiveTrailComponents.Num(),
		*FString::JoinBy(SpawnedSpanDescriptions, TEXT(","),
			[](const FString& Description) { return Description; }));
	return !ActiveTrailComponents.IsEmpty();
}

void AASBossSpiderMeleeTrailGameplayCue::UpdateTrailTransforms()
{
	USkeletalMeshComponent* Mesh = ActiveMesh.Get();
	if (!IsValid(Mesh))
	{
		StopTrail();
		return;
	}

	const int32 TrailCount = FMath::Min3(
		ActiveTrailComponents.Num(), ActiveSpanStartPoints.Num(), ActiveSpanEndPoints.Num());
	for (int32 Index = 0; Index < TrailCount; ++Index)
	{
		UNiagaraComponent* Component = ActiveTrailComponents[Index];
		if (!IsValid(Component))
		{
			continue;
		}

		const FVector StartLocation = Mesh->GetSocketLocation(ActiveSpanStartPoints[Index]);
		const FVector EndLocation = Mesh->GetSocketLocation(ActiveSpanEndPoints[Index]);
		Component->SetWorldLocation((StartLocation + EndLocation) * 0.5f);
		if (bUseAttachmentSpan)
		{
			Component->SetVariableFloat(
				TEXT("User.Trail Width"),
				FMath::Max(TrailWidth, FVector::Distance(StartLocation, EndLocation) * SpanWidthScale));
		}
	}
}

void AASBossSpiderMeleeTrailGameplayCue::StopTrail()
{
	SetActorTickEnabled(false);
	for (UNiagaraComponent* Component : ActiveTrailComponents)
	{
		if (IsValid(Component))
		{
			Component->SetAutoDestroy(true);
			Component->Deactivate();
		}
	}
	ActiveTrailComponents.Reset();
	ActiveSpanStartPoints.Reset();
	ActiveSpanEndPoints.Reset();
	ActiveMesh.Reset();
}

void AASBossSpiderMeleeTrailGameplayCue::ConfigureTrailComponent(UNiagaraComponent& Component) const
{
	Component.SetVariableLinearColor(TEXT("User.Color_"), TrailColor);
	Component.SetVariableFloat(TEXT("User.Lifetime_SlashTrail"), FMath::Max(0.01f, ParticleLifetime));
	Component.SetVariableFloat(TEXT("User.SpawnRate_SlashTrail"), FMath::Max(1.0f, SpawnRate));
	Component.SetVariableFloat(TEXT("User.Trail Width"), FMath::Max(1.0f, TrailWidth));
}

bool AASBossSpiderMeleeTrailGameplayCue::IsValidAttachment(
	const USkeletalMeshComponent& Mesh, const FName Attachment) const
{
	return Attachment != NAME_None
		&& (Mesh.GetBoneIndex(Attachment) != INDEX_NONE || Mesh.DoesSocketExist(Attachment));
}
