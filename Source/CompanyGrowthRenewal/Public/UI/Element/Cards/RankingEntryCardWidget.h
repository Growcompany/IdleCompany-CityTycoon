#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Data/RankingData.h"
#include "UI/Element/Common/ListIntroStagger.h"
#include "RankingEntryCardWidget.generated.h"

class UTextBlock;
class UCommonButtonBase;
class UImage;

/**
 * 랭킹 리스트의 개별 항목 카드
 * - 순위, 이름, HQ레벨, 매출 표시
 * - 방문 버튼 클릭 시 상세 팝업/방문 진입
 */
UCLASS()
class COMPANYGROWTHRENEWAL_API URankingEntryCardWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	// 방문 버튼 클릭 시 브로드캐스트 (RankingEntry 전달)
	DECLARE_MULTICAST_DELEGATE_OneParam(FOnEntryCardClicked, const FRankingEntry&);
	FOnEntryCardClicked OnEntryCardClicked;

	// 데이터 설정
	void SetEntryData(const FRankingEntry& InEntry);
	void SetVisitEnabled(bool bEnabled);
	// 다른 도시로 가는 중 ― 방문 버튼은 보인 채 꺼 두고 줄 누름도 무시한다(방문 가능 여부는 그대로 기억)
	void SetVisitBusy(bool bBusy);
	void SetScoreAvailable(bool bAvailable);

	// 리스트 채움 시 순차 슬라이드인 시작. OrderIndex = 카드 순번 (Spacer 제외한 루프 인덱스)
	void PlayIntro(int32 OrderIndex);

protected:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;

	// 순위 텍스트
	UPROPERTY(BlueprintReadWrite, meta = (BindWidget))
	TObjectPtr<UTextBlock> RankText = nullptr;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> PlayerNameText = nullptr;
	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UCommonButtonBase> RowButton = nullptr;

	// HQ 레벨 텍스트
	UPROPERTY(BlueprintReadWrite, meta = (BindWidget))
	TObjectPtr<UTextBlock> HQLevelText = nullptr;

	// 매출 텍스트
	UPROPERTY(BlueprintReadWrite, meta = (BindWidget))
	TObjectPtr<UTextBlock> RevenueText = nullptr;

	// 프로필 아이콘 이미지
	UPROPERTY(BlueprintReadWrite, meta = (BindWidgetOptional))
	TObjectPtr<UImage> IconImage = nullptr;

	// 방문 버튼
	UPROPERTY(BlueprintReadWrite, meta = (BindWidget))
	TObjectPtr<UCommonButtonBase> MoveBtn = nullptr;

private:
	FRankingEntry CachedEntry;
	bool bVisitEnabled = true;
	bool bVisitBusy = false;

	UFUNCTION()
	void OnMoveBtnClicked();

	// 슬라이드인 상태 (FloatingNumberWidget 의 NativeTick 수동 보간 패턴)
	FListIntroStagger Intro;
};
