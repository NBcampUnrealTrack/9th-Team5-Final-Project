#pragma once

#include "CoreMinimal.h"
#include "Engine/DataTable.h"

/** Day 열로 날짜별 규칙을 고르는 테이블(위험도 일정, 밤 웨이브)의 공통 조회와 검사. */
namespace ASMapDayRows
{
	/** 요청 날짜 이하에서 가장 큰 Day의 행. 마지막 행은 이후 날짜에도 쓴다. 테이블이 없거나 행 형식이 다르면 nullptr. */
	template <typename RowType>
	const RowType* FindForDay(const UDataTable* Table, int32 Day)
	{
		if (!IsValid(Table) || Table->GetRowStruct() != RowType::StaticStruct())
		{
			return nullptr;
		}
		const RowType* Found = nullptr;
		for (const auto& Pair : Table->GetRowMap())
		{
			const RowType* Row = reinterpret_cast<const RowType*>(Pair.Value);
			if (Row && Row->Day <= Day && (!Found || Row->Day > Found->Day))
			{
				Found = Row;
			}
		}
		return Found;
	}

	/** Day가 1 이상이고 같은 테이블 안에서 겹치지 않는지 검사한다. */
	inline void CheckDay(int32 Day, const FString& RowPath, TSet<int32>& InOutDays, TArray<FString>& OutErrors)
	{
		if (Day < 1)
		{
			OutErrors.Add(RowPath + TEXT(" Day must be >= 1."));
		}
		if (InOutDays.Contains(Day))
		{
			OutErrors.Add(RowPath + TEXT(" has duplicate Day."));
		}
		InOutDays.Add(Day);
	}
}
