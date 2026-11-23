#pragma once

#include "CoreMinimal.h"
#include "Enum/ItemType.h"

/**
 * 아이템 해금 판정 (순수 ― 자동화가 월드 없이 부른다).
 * 해금 행 = 아이템 enum 이름과 같은 DT_MenuUnlock 행. 그 본사 레벨부터 아이템을 쓰고 상점에서 산다(보상 수령은 막지 않는다).
 */
namespace ItemUnlockRules
{
	// 기능 코드가 해금 행을 전제하는 아이템 ― 행이 빠지면(재임포트 누락) 열지 않고 잠금으로 드러낸다.
	// 여기 없는 아이템은 행이 없으면 해금 대상이 아닌 일반 상품이다.
	inline bool RequiresUnlockRow(EItemType Item)
	{
		return Item == EItemType::RerunTicket;
	}

	// bRowFound = 해금 행이 있는가, RequiredHQLevel = 그 행의 레벨(0 이하는 늘 열림), HQLevel = 지금 본사 레벨
	inline bool IsUnlocked(EItemType Item, bool bRowFound, int32 RequiredHQLevel, int32 HQLevel)
	{
		if (!bRowFound)
		{
			return !RequiresUnlockRow(Item);
		}
		return RequiredHQLevel <= 0 || HQLevel >= RequiredHQLevel;
	}
}
