#pragma once

#include "CoreMinimal.h"
#include "Enum/CompanyType.h"
#include "Enum/CountryType.h"
#include "Enum/QualityGrade.h"
#include "Enum/RawMaterialType.h"
#include "Data/ProductionOrderData.h"
#include "WorldMapTypes.generated.h"

/**
 * WorldMapTypes
 * 월드맵 무역·시장·완성품 판매에서 사용하는 공용 타입 모음.
 * 채광 상태는 MineManager, 공장 라인 상태는 WorldFactoryManager 쪽 데이터가 맡는다.
 */

// ─────────────────────────────────────────────
// 무역 주문서 카테고리
// ─────────────────────────────────────────────
UENUM(BlueprintType)
enum class ETradeOrderTier : uint8
{
	Normal   UMETA(DisplayName = "일반"),     // 6~12시간, x1.3~1.8
	Urgent   UMETA(DisplayName = "긴급"),     // 1~3시간, x2.0~3.0
	VIP      UMETA(DisplayName = "VIP")       // 24시간, x3.0+ + Diamond
};

// ─────────────────────────────────────────────
// 무역 주문서
// ─────────────────────────────────────────────
USTRUCT(BlueprintType)
struct FTradeOrder
{
	GENERATED_BODY()

	UPROPERTY(SaveGame, BlueprintReadOnly, Category = "Trade")
	int32 OrderId = INDEX_NONE;

	UPROPERTY(SaveGame, BlueprintReadOnly, Category = "Trade")
	ETradeOrderTier Tier = ETradeOrderTier::Normal;

	UPROPERTY(SaveGame, BlueprintReadOnly, Category = "Trade")
	ECompanyType CompanyType = ECompanyType::None;

	UPROPERTY(SaveGame, BlueprintReadOnly, Category = "Trade")
	int32 ProjectIndex = 0;

	UPROPERTY(SaveGame, BlueprintReadOnly, Category = "Trade")
	int64 RequestedQuantity = 0;

	UPROPERTY(SaveGame, BlueprintReadOnly, Category = "Trade")
	int64 RemainingQuantity = 0;

	/** 보상 배율 (Normal 1.3~1.8, Urgent 2.0~3.0, VIP 3.0+) */
	UPROPERTY(SaveGame, BlueprintReadOnly, Category = "Trade")
	float RewardMultiplier = 1.0f;

	/** VIP 전용: 달성 시 추가 Diamond 보상 */
	UPROPERTY(SaveGame, BlueprintReadOnly, Category = "Trade")
	int32 DiamondBonus = 0;

	UPROPERTY(SaveGame, BlueprintReadOnly, Category = "Trade")
	FDateTime ExpireTime;

	// 미검증 경제 시각(서버 시각 동기 전·포그라운드 복귀 뒤 첫 샘플 전)에 만든 주문 ― 드러난 공백 뒤에 생겼으므로
	// 시계가 건너뛸 때 만료 시각도 건너뛴 폭 전체만큼 옮겨 남은 기간을 지킨다. 시각이 검증되면 내린다. 검증 전에 껐다 켜도 이어지도록 저장한다
	UPROPERTY(SaveGame)
	bool bCreatedOnUnverifiedTime = false;

	/** 플레이어가 수락한 주문인지 여부 (수락 슬롯 최대 3개) */
	UPROPERTY(SaveGame, BlueprintReadOnly, Category = "Trade")
	bool bAccepted = false;

	/** 보드에서 최소 한 번 이상 렌더링(확인)된 적 있는지. [신규] 뱃지 토글용. */
	UPROPERTY(SaveGame, BlueprintReadOnly, Category = "Trade")
	bool bViewed = false;

	bool IsExpired(const FDateTime& Now) const { return Now >= ExpireTime; }
	bool IsFulfilled() const { return RemainingQuantity <= 0; }

	FTradeOrder() = default;
};

// ─────────────────────────────────────────────
// 국가별 산업 수요 게이지 상태 (Country × Industry 조합마다 1개 인스턴스)
// 판매 시 Current 차감, 매분 RecoveryPerMin만큼 회복.
// DemandMul 곡선: 0.4 + 0.8 × (Current/Capacity) → 0.4× ~ 1.2×
// ─────────────────────────────────────────────
USTRUCT(BlueprintType)
struct FCountryMarketState
{
	GENERATED_BODY()

	UPROPERTY(SaveGame, BlueprintReadOnly, Category = "Market")
	ECountryType Country = ECountryType::Korea;

	UPROPERTY(SaveGame, BlueprintReadOnly, Category = "Market")
	ECompanyType Industry = ECompanyType::None;

	/** 수요 용량 (시장 크기). DT_CountryDemand에서 초기 로드. */
	UPROPERTY(SaveGame, BlueprintReadOnly, Category = "Market")
	int32 Capacity = 1000;

	/** 현재 수요 (소비되면 감소, 시간 지나면 회복). 0이면 시장 포화. */
	UPROPERTY(SaveGame, BlueprintReadOnly, Category = "Market")
	int32 Current = 1000;

	/** 분당 자동 회복량. */
	UPROPERTY(SaveGame, BlueprintReadOnly, Category = "Market")
	float RecoveryPerMin = 10.0f;

	/** 분수초 누적기 (1단위 미만 회복분 보존) */
	UPROPERTY(SaveGame)
	float AccumulatorSec = 0.0f;

	float GetRatio() const
	{
		return (Capacity > 0) ? FMath::Clamp(static_cast<float>(Current) / static_cast<float>(Capacity), 0.0f, 1.0f) : 0.0f;
	}

	FCountryMarketState() = default;
};

// ─────────────────────────────────────────────
// 완성품 판매 결과
// ─────────────────────────────────────────────
USTRUCT(BlueprintType)
struct FSellResult
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Sell")
	int64 QuantitySold = 0;

	UPROPERTY(BlueprintReadOnly, Category = "Sell")
	int64 MoneyGained = 0;

	UPROPERTY(BlueprintReadOnly, Category = "Sell")
	int64 MarketCapGained = 0;

	UPROPERTY(BlueprintReadOnly, Category = "Sell")
	int32 DiamondGained = 0;

	UPROPERTY(BlueprintReadOnly, Category = "Sell")
	bool bMatchedOrder = false;

	UPROPERTY(BlueprintReadOnly, Category = "Sell")
	int32 MatchedOrderId = INDEX_NONE;

	FSellResult() = default;
};

// ─────────────────────────────────────────────
// 상수 (튜닝값 모음)
// ─────────────────────────────────────────────
namespace WorldMapConstants
{
	// 월드맵 진입·잠금 안내·본사 해금 보상이 공유하는 HQ 레벨.
	constexpr int32 WorldMapRequiredHQLevel = 3;

	// 무역항 보너스
	constexpr float USAPriceBonus      = 1.35f;  // 미국 +35% 단가

	// 일괄 판매 보너스
	constexpr float BulkBonus10  = 1.10f;
	constexpr float BulkBonus50  = 1.25f;
	constexpr float BulkBonus100 = 1.50f;

	// Tick 간격 (초). 모바일 성능 고려.
	constexpr float TickIntervalSec = 1.0f;

	// 오프라인 캐치업 상한 (24시간)
	constexpr float OfflineCatchupMaxSec = 86400.0f;

	// 시장 성장 곡선 파라미터 → DT_MarketBalance ("Default" row, FMarketBalanceData) 참조.
}

/**
 * 제품 키 헬퍼: (CompanyType, ProjectIndex) → FIntPoint
 * TMap<FIntPoint, int64> 완성품 인벤토리의 키로 사용.
 */
FORCEINLINE FIntPoint MakeProductKey(ECompanyType Company, int32 ProjectIndex)
{
	return FIntPoint(static_cast<int32>(Company), ProjectIndex);
}

/**
 * 물품거래소 모달이 다루는 인벤 아이템 1단위.
 * (Industry, ProjectIndex) = TradePort 키 (BasePrice/Recipe lookup용).
 */
USTRUCT(BlueprintType)
struct FSellableItem
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadWrite, Category = "Sellable")
	ECompanyType Industry = ECompanyType::None;

	UPROPERTY(BlueprintReadWrite, Category = "Sellable")
	int32 ProjectIndex = 0;

	UPROPERTY(BlueprintReadWrite, Category = "Sellable")
	int64 Quantity = 0;

	UPROPERTY(BlueprintReadWrite, Category = "Sellable")
	int64 BasePrice = 0;

	UPROPERTY(BlueprintReadWrite, Category = "Sellable")
	FText DisplayName;

	UPROPERTY(BlueprintReadWrite, Category = "Sellable")
	EQualityGrade Grade = EQualityGrade::C;

	bool IsValidItem() const { return Industry != ECompanyType::None && ProjectIndex > 0; }
};
