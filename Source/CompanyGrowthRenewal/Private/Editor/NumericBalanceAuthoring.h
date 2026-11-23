#pragma once

#include "CoreMinimal.h"

#if WITH_EDITOR

class FNumericProperty;

// 에디터 숫자 열 동기화 도구들이 함께 쓰는 CSV 칸 검증.
// 콘솔: CGR.Balance.SyncNumericColumns check|apply TableName Column [Column...]
namespace NumericBalanceAuthoring
{
	// CSV 원문 칸(Cell)이 그 숫자 열에 정확히 들어갔는지. ValuePtr = 임시 표에 임포트된 값.
	// 온전한 십진수가 아니거나(오타·천 단위 쉼표·16진수) 정수 범위에서 잘렸으면 false. 빈칸은 구조체 기본값이라 true.
	bool CellImportedExactly(const FNumericProperty& Numeric, const TCHAR* Cell, const void* ValuePtr);
}

#endif
