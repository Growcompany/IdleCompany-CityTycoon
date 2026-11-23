#pragma once

#include "CoreMinimal.h"

// 세 뽑기 화면이 횟수와 보유량을 같은 문구로 구분한다.
namespace GachaPullLabels
{
	inline FText ActionText(int32 PullCount, bool bInFlight = false)
	{
		return bInFlight
			? NSLOCTEXT("GachaPullLabels", "Pending", "처리 중입니다")
			: FText::Format(NSLOCTEXT("GachaPullLabels", "Action", "{0}회 뽑기"), FText::AsNumber(PullCount));
	}

	inline FText OwnedText(int32 Have, int32 Need)
	{
		return FText::Format(NSLOCTEXT("GachaPullLabels", "Owned", "보유 {0}/{1}"),
			FText::AsNumber(Have), FText::AsNumber(Need));
	}
}
