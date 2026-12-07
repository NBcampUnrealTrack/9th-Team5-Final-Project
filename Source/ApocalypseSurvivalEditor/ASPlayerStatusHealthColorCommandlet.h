#pragma once

#include "CoreMinimal.h"
#include "Commandlets/Commandlet.h"
#include "ASPlayerStatusHealthColorCommandlet.generated.h"

/** WBP_PlayerStatusPanel의 체력바 채움 색을 확인하거나(-dump) 흰색으로 바꾼다. */
UCLASS()
class UASPlayerStatusHealthColorCommandlet : public UCommandlet
{
	GENERATED_BODY()

public:
	UASPlayerStatusHealthColorCommandlet();
	virtual int32 Main(const FString& Params) override;
};
