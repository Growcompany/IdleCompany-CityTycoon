#pragma once

#include "CoreMinimal.h"

#if WITH_EDITOR

class UDataTable;

// FObjectFinder 로 붙잡힌 DataTable 의 행 이름·칸을 표 객체를 바꾸지 않고 고친다.
// 콘솔: CGR.DataTable.ApplyEdits <TableObjectPath> <JsonAbsPath>
namespace CGRDataTableEdit
{
	struct FCellEdit
	{
		FName Row;
		FName Column;
		FString Value;
	};

	struct FEditSet
	{
		TArray<TPair<FName, FName>> Renames;
		// Row 는 Renames 를 적용한 뒤의 이름이다.
		TArray<FCellEdit> Cells;
	};

	// {"rename":[["Old","New"],...],"set":[{"row":"R","column":"C","value":"ImportText 문자열"},...]}
	bool ParseEdits(const FString& Json, FEditSet& Out, FString& OutError);

	// 전부 적용하거나 하나도 적용하지 않는다. 이름 바꾼 행은 원래 순서 자리를 지킨다.
	bool ApplyEdits(UDataTable& Table, const FEditSet& Edits, FString& OutError);
}

#endif
