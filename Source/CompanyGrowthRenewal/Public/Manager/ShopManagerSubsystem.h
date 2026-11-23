#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Data/ShopSaveData.h"
#include "Data/ShopPurchaseTransaction.h"
#include "Enum/ShopTypes.h"
#include "Enum/ItemType.h"
#include "Engine/TimerHandle.h"
#include "ShopManagerSubsystem.generated.h"

struct FCloudOpResult;
struct FShopItemTable;

/**
 * 서버 경제 상점 구매 1건의 결과 (`UShopManagerSubsystem::OnPurchaseCompleted`).
 * 처리 여부를 모르는 첫 실패는 bPending=true 로 한 번 알리고, 저널 재전송이 확정되면 한 번 더 알린다.
 */
struct FShopPurchaseOutcome
{
	FName RowName;
	bool bOk = false;

	// 서버 처리 여부를 아직 모른다 ― 저널을 남기고 같은 opId 로 재전송 중
	bool bPending = false;

	// 같은 opId 영수증 리플레이였다(직전 응답 유실)
	bool bReplayed = false;

	// 실패 원인(`CloudErr::*`, DT_CloudErrorText 행). 성공이면 NAME_None
	FName Code;

	TMap<EItemType, int32> Granted;
	EShopCurrency SpentCurrency = EShopCurrency::Money;
	int64 SpentAmount = 0;

	// -1 = 무제한
	int32 RemainingCount = -1;
};

/**
 * 상점 구매/한도/리셋 매니저
 * - 상품 정의 = DT_ShopItem(TableManagerSubsystem) 단일 진실
 * - 리셋 기준: UGameClockSubsystem 의 KST 하루/주 키 (서버 시간 권위, 미동기 시 로컬 폴백)
 * - 로컬 경제: `PurchaseItem`/`PurchaseEquipmentTickets` 동기 구매
 * - 서버 경제: `RequestPurchase` → `POST /shop/purchase` (지갑·인벤토리·한도는 응답 state, Money 는 응답 spent 로 기기 차감)
 */
UCLASS()
class COMPANYGROWTHRENEWAL_API UShopManagerSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	virtual void Deinitialize() override;

	/** 로컬 경제 전용 동기 구매 — 리셋 체크 → 한도/재화 검증 → 차감+지급+세이브. 실패 시 false (차감 없음) */
	UFUNCTION(BlueprintCallable, Category = "Shop")
	bool PurchaseItem(FName RowName);

	bool QuoteEquipmentTickets(FName RowName, FEquipmentTicketShopQuote& OutQuote, FName& OutError) const;
	bool PrepareEquipmentTicketPurchase(FName RowName, FEquipmentTicketShopRequest& OutRequest, FEquipmentTicketShopQuote& OutQuote, FName& OutError) const;
	FEquipmentTicketShopResult PurchaseEquipmentTickets(const FEquipmentTicketShopRequest& Request);

	// ===== 서버 경제 구매 (설계 1-C) =====

	/**
	 * `POST /shop/purchase` 비동기 구매(장비권 행 포함). 저널을 디스크에 남긴 뒤 보낸다.
	 * true = 보냈다(결과는 OnPurchaseCompleted). false = 보내지 않았다 ― OutRejectCode 가 이유
	 * (`NAME_None` = 앞 구매가 아직 확정되지 않음). 서버 경제가 아니면 false.
	 */
	bool RequestPurchase(FName RowName, FName& OutRejectCode);

	/**
	 * 확정되지 않은 서버 구매가 있는가(현재 계정). 상점은 한 번에 한 건만 보낸다 ―
	 * 서버는 Money 를 검사하지 않으므로 겹쳐 보내면 기기 잔액 확인이 서로를 못 본다.
	 */
	bool IsPurchasePending() const { return UnresolvedPurchases.Num() > 0; }
	bool IsRowPurchasePending(FName RowName) const;

	/** 저널 재전송. 경제가 준비되면 UCloudEconomySubsystem 이 부른다 */
	void ResumePendingPurchases();

	DECLARE_MULTICAST_DELEGATE_OneParam(FOnShopPurchaseCompleted, const FShopPurchaseOutcome&);
	FOnShopPurchaseCompleted OnPurchaseCompleted;

	/** 해당 행 결제 재화를 감당 가능한지 */
	UFUNCTION(BlueprintPure, Category = "Shop")
	bool CanAfford(FName RowName) const;

	/**
	 * 이 행이 파는 아이템이 해금됐는가 ― 진열 필터(`UTableManagerSubsystem::GetShopItemRowsForTab`)와 같은 `IsShopRowUnlocked` 판정.
	 * 구매 경로가 다시 본다(진열 뒤 남은 카드·직접 호출로 잠긴 상품을 사지 않게). 행이 없으면 false
	 */
	bool IsRowUnlocked(FName RowName) const;

	/** 남은 구매 가능 횟수 (-1 = 무제한, 행 없으면 0) */
	UFUNCTION(BlueprintPure, Category = "Shop")
	int32 GetRemainingCount(FName RowName) const;

	/** 자정/월요일 경과 시 한도 리셋 (패널 오픈·구매 시 호출) */
	UFUNCTION(BlueprintCallable, Category = "Shop")
	void CheckAndPerformResets();

	/** 다음 일일 리셋까지 남은 시간 */
	FTimespan GetTimeUntilDailyReset() const;

	// 한도/리셋 변경 브로드캐스트 (UI 갱신용)
	DECLARE_MULTICAST_DELEGATE(FOnShopStockChanged);
	FOnShopStockChanged OnShopStockChanged;

	// SaveLoadManager 연동용 (가챠 패턴과 동일한 평구조체 핸드오프)
	const FShopSaveData& GetShopData() const { return ShopData; }
	void SetShopData(const FShopSaveData& InData) { ShopData = InData; }

private:
	void ResetTabCounts(EShopTab Tab);
	void SaveGameData();

	/** 서버가 준 카운트(PurchaseCounts) 기준 남은 횟수 ― 장비권 행도 서버 경제에서는 이 규칙이다 */
	int32 RemainingFromCounts(FName RowName, const FShopItemTable& Row) const;

	void DispatchPurchase(const FShopPurchaseTransaction& Transaction);
	void FinishPurchase(const FString& OpId, const FCloudOpResult& Result);
	void SchedulePurchaseRetry();

	FShopSaveData ShopData;
	bool bTicketPurchaseExecuting = false;

	// 확정 전 서버 구매(opId → 행). 저널의 메모리 거울 ― UI 갱신이 세이브를 읽지 않게 한다
	TMap<FString, FName> UnresolvedPurchases;
	TSet<FString> PurchaseOpsInFlight;
	// 미확정 안내를 opId 당 한 번만 낸다 ― 재시도마다 토스트가 뜨면 시끄럽다
	TSet<FString> PendingNoticeSent;
	TSet<FString> ForeignJournalLogged;
	int32 PurchaseRetryAttempt = 0;
	FTimerHandle PurchaseRetryTimer;
};
