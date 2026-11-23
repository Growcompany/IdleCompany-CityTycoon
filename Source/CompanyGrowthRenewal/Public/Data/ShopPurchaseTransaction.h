#pragma once

#include "CoreMinimal.h"
#include "Enum/ShopTypes.h"
#include "ShopPurchaseTransaction.generated.h"

/**
 * 서버 경제 상점 구매 1건의 저널 (`POST /shop/purchase`).
 * 요청 전에 세이브에 실린다 ― 응답 유실·재시작 뒤 같은 opId 로 다시 보내 영수증 리플레이를 받는다.
 * 저널이 남아 있다 = 이 구매의 기기 효과(Money 차감·퀘스트 카운터)가 아직 적용되지 않았다.
 */
USTRUCT()
struct FShopPurchaseTransaction
{
	GENERATED_BODY()

	UPROPERTY(SaveGame)
	FString OpId;

	// 요청을 만든 계정 ― 계정이 바뀌면 보내지도, 응답을 적용하지도 않는다
	UPROPERTY(SaveGame)
	FString Pid;

	UPROPERTY(SaveGame)
	FName RowName;

	// 요청 시점 DT 가격. 서버 result 를 읽지 못했을 때만 Money 차감 근거로 쓴다(정상 경로는 응답 spent)
	UPROPERTY(SaveGame)
	EShopCurrency QuotedCurrency = EShopCurrency::Money;

	UPROPERTY(SaveGame)
	int64 QuotedPrice = 0;
};
