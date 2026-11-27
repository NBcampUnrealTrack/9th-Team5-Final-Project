#pragma once

#include "CoreMinimal.h"
#include "MVVMViewModelBase.h"
#include "Components/SlateWrapperTypes.h"
#include "ASSkillUpgradeCardViewModel.generated.h"

class UTexture2D;
struct FASSkillUpgradeRow;

/** 스킬 강화 카드 한 장을 표현하는 MVVM 데이터 모델이다. */
UCLASS(BlueprintType)
class APOCALYPSESURVIVAL_API UASSkillUpgradeCardViewModel : public UMVVMViewModelBase
{
	GENERATED_BODY()

public:
	//DT 행 내용으로 카드를 채우고 보이게 함. InStatText = 강화 전후 수치 ("50 + 추가 공격력의 15%\n→ ...")
	void SetFromRow(const FASSkillUpgradeRow& Row, const FText& InStatText = FText::GetEmpty());

	//카드를 비우고 숨김
	void Clear();

	//카드 전체 표시 여부 (CardBox 등의 Visibility에 바로 연결)
	UFUNCTION(BlueprintPure, Category = "HUD|Skill Upgrade")
	ESlateVisibility GetCardVisibility() const { return CardVisibility; }

	UFUNCTION(BlueprintPure, Category = "HUD|Skill Upgrade")
	FText GetNameText() const { return NameText; }

	UFUNCTION(BlueprintPure, Category = "HUD|Skill Upgrade")
	FText GetDescText() const { return DescText; }

	//이름 + 줄바꿈 + 설명 (텍스트 하나로 보여 줄 때)
	UFUNCTION(BlueprintPure, Category = "HUD|Skill Upgrade")
	FText GetCardText() const { return CardText; }

	UFUNCTION(BlueprintPure, Category = "HUD|Skill Upgrade")
	UTexture2D* GetIcon() const { return Icon; }

	//강화 전후 수치 (수치 강화가 없으면 비어 있음)
	UFUNCTION(BlueprintPure, Category = "HUD|Skill Upgrade")
	FText GetStatText() const { return StatText; }

private:
	void SetCardVisibility(ESlateVisibility NewValue);
	void SetTexts(const FText& NewName, const FText& NewDesc);
	void SetIcon(UTexture2D* NewIcon);
	void SetStatText(const FText& NewStatText);

	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "HUD|Skill Upgrade", meta = (AllowPrivateAccess = "true"))
	ESlateVisibility CardVisibility = ESlateVisibility::Collapsed;

	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "HUD|Skill Upgrade", meta = (AllowPrivateAccess = "true"))
	FText NameText;

	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "HUD|Skill Upgrade", meta = (AllowPrivateAccess = "true"))
	FText DescText;

	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "HUD|Skill Upgrade", meta = (AllowPrivateAccess = "true"))
	FText CardText;

	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "HUD|Skill Upgrade", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UTexture2D> Icon = nullptr;

	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "HUD|Skill Upgrade", meta = (AllowPrivateAccess = "true"))
	FText StatText;
};
