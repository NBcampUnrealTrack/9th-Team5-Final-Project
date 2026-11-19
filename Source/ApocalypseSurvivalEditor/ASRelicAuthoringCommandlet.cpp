#include "ASRelicAuthoringCommandlet.h"

#include "AssetRegistry/AssetRegistryModule.h"
#include "Misc/PackageName.h"
#include "Relics/ASRelicTags.h"
#include "Relics/Data/ASRelicDefinition.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"

namespace ASRelicAuthoringPrivate
{
	struct FRelicSeed
	{
		FName RelicId;
		const TCHAR* AssetName;
		const TCHAR* DisplayName;
		const TCHAR* Description;
	};

	const TCHAR* RelicFolder = TEXT("/Game/ApocalypseSurvival/Data/Relics/");
}

UASRelicAuthoringCommandlet::UASRelicAuthoringCommandlet()
{
	IsClient = false;
	IsEditor = true;
	IsServer = false;
	LogToConsole = true;
}

int32 UASRelicAuthoringCommandlet::Main(const FString& Params)
{
	using namespace ASRelicAuthoringPrivate;

	const bool bOverwrite = Params.Contains(TEXT("-Overwrite"), ESearchCase::IgnoreCase);

	const FRelicSeed Seeds[] =
	{
		{ ASRelicIds::LowManaSkillDamage,   TEXT("DA_Relic_LowManaSkillDamage"),   TEXT("고갈된 집중"),     TEXT("마나가 30% 이하일 때 스킬 피해가 30% 증가합니다.") },
		{ ASRelicIds::ThirdHitBonus,        TEXT("DA_Relic_ThirdHitBonus"),        TEXT("세 번째 일격"),    TEXT("기본 공격 3회마다 마지막 공격의 피해가 50% 증가합니다.") },
		{ ASRelicIds::DodgeRestoreMana,     TEXT("DA_Relic_DodgeRestoreMana"),     TEXT("회피의 호흡"),     TEXT("회피할 때마다 최대 마나의 10%를 회복합니다.") },
		{ ASRelicIds::ContinuousMoveDamage, TEXT("DA_Relic_ContinuousMoveDamage"), TEXT("멈추지 않는 발"),  TEXT("1초 이동할 때마다 피해가 3%씩 증가합니다. (최대 10중첩, 멈추면 초기화)") },
		{ ASRelicIds::MultiKillBuff,        TEXT("DA_Relic_MultiKillBuff"),        TEXT("학살자"),          TEXT("3초 안에 적 5마리를 처치하면 5초 동안 피해가 25% 증가합니다.") },
		{ ASRelicIds::NoKillBonusDamage,    TEXT("DA_Relic_NoKillBonusDamage"),    TEXT("인내의 칼날"),     TEXT("적을 처치하지 않은 시간 1초당 피해가 5% 증가합니다. (최대 50%, 처치 시 초기화)") },
		{ ASRelicIds::TakeDamageAoE,        TEXT("DA_Relic_TakeDamageAoE"),        TEXT("반격의 파동"),     TEXT("피격 시 주변 적에게 받은 피해 + 30의 피해를 되돌려줍니다. (재사용 대기시간 30초)") },
		{ ASRelicIds::FarDistanceDamage,    TEXT("DA_Relic_FarDistanceDamage"),    TEXT("저격수의 눈"),     TEXT("7m 이상 떨어진 적에게 주는 피해가 25% 증가합니다.") },
		{ ASRelicIds::CloseDistanceDamage,  TEXT("DA_Relic_CloseDistanceDamage"),  TEXT("맞닿은 칼끝"),     TEXT("3m 이내의 적에게 주는 피해가 25% 증가합니다.") },
		{ ASRelicIds::RandomStatOnKill,     TEXT("DA_Relic_RandomStatOnKill"),     TEXT("변덕스러운 전리품"), TEXT("적 처치 시 5초 동안 피해·이동 속도·피해 감소 중 하나가 무작위로 증가합니다.") },
	};

	int32 Created = 0;
	int32 Updated = 0;
	int32 Skipped = 0;
	bool bFailed = false;

	for (const FRelicSeed& Seed : Seeds)
	{
		const FString PackagePath = FString(RelicFolder) + Seed.AssetName;
		const FString ObjectPath = PackagePath + TEXT(".") + Seed.AssetName;

		UASRelicDefinition* Definition = LoadObject<UASRelicDefinition>(nullptr, *ObjectPath, nullptr, LOAD_NoWarn | LOAD_Quiet);
		const bool bExisted = Definition != nullptr;
		if (bExisted && !bOverwrite)
		{
			UE_LOG(LogTemp, Display, TEXT("[RelicAuthoring] Skip (exists): %s"), *PackagePath);
			++Skipped;
			continue;
		}

		UPackage* Package = bExisted ? Definition->GetOutermost() : CreatePackage(*PackagePath);
		if (!Package)
		{
			UE_LOG(LogTemp, Error, TEXT("[RelicAuthoring] Failed to create package %s"), *PackagePath);
			bFailed = true;
			continue;
		}
		Package->FullyLoad();

		if (!Definition)
		{
			Definition = NewObject<UASRelicDefinition>(Package, FName(Seed.AssetName), RF_Public | RF_Standalone | RF_Transactional);
		}

		Definition->RelicId = Seed.RelicId;
		Definition->DisplayName = FText::FromString(Seed.DisplayName);
		Definition->Description = FText::FromString(Seed.Description);
		// Icon / SynergyTags / AbilitySet 은 비워 둔다. 10종 모두 C++ 로직으로 동작한다.

		Definition->MarkPackageDirty();
		if (!bExisted)
		{
			FAssetRegistryModule::AssetCreated(Definition);
		}

		const FString Filename = FPackageName::LongPackageNameToFilename(PackagePath, FPackageName::GetAssetPackageExtension());
		FSavePackageArgs Args;
		Args.TopLevelFlags = RF_Public | RF_Standalone;
		Args.SaveFlags = SAVE_NoError;
		if (!UPackage::SavePackage(Package, Definition, *Filename, Args))
		{
			UE_LOG(LogTemp, Error, TEXT("[RelicAuthoring] Failed to save %s"), *Filename);
			bFailed = true;
			continue;
		}

		UE_LOG(LogTemp, Display, TEXT("[RelicAuthoring] %s: %s (RelicId=%s)"),
			bExisted ? TEXT("Updated") : TEXT("Created"), *PackagePath, *Seed.RelicId.ToString());
		bExisted ? ++Updated : ++Created;
	}

	UE_LOG(LogTemp, Display, TEXT("[RelicAuthoring] Done. Created=%d Updated=%d Skipped=%d Failed=%s"),
		Created, Updated, Skipped, bFailed ? TEXT("true") : TEXT("false"));
	return bFailed ? 1 : 0;
}
