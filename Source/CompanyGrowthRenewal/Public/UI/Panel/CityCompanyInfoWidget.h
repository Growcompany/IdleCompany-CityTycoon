#pragma once

#include "CoreMinimal.h"
#include "CommonActivatableWidget.h"
#include "Utils/FWidgetAnimationUtils.h"
#include "CityCompanyInfoWidget.generated.h"

class UCommonTextBlock;
class UImage;
class UConfirmCancelWidget;
class UAudioComponent;

/**
 * 스카이라인 입주 회사 인수 확인 모달 — 흰 확인 창 + 「내는 돈 → 받는 돈」.
 * ConfirmCancelWidget 을 외부 프레임으로 사용하고 ContentSlot 에 히어로 + 두 금액 판 + 판정 줄을 표시.
 * UCityAcquisitionManager::OnCompanyClicked(NotAcquired 분기) 에서 PushPromptClass 로 열림.
 *
 * 표시 규약: 확률·% 없이 돈 두 개와 시간만 말한다. 손해 가능 여부는 판정 줄 하나(아이콘 모양 + 문구 + 색)로만 전달한다.
 */
UCLASS()
class COMPANYGROWTHRENEWAL_API UCityCompanyInfoWidget : public UCommonActivatableWidget
{
	GENERATED_BODY()

public:
	// 표시할 회사 키(FCityCompanyData.BuildingKey) 지정 — Push 직후 호출
	void ConfigureForCompany(int32 InKey);

	// M19 미션 가이드 — [인수] 확인 버튼 하이라이트 타겟 (프레임의 ConfirmButton 에 위임)
	UWidget* GetAcquireButtonWidget() const;
	UWidget* GetCloseButtonWidget() const;

	// 인수 후에도 모달은 결과를 띄운 채 남고 같은 버튼이 [회수 현황 보기](→관리 패널)로 바뀐다 — 가이드 문구 분기용
	bool IsAwaitingResultConfirm() const { return bAwaitingResultConfirm; }
	int32 GetCompanyKey() const { return CompanyKey; }

protected:
	virtual void NativePreConstruct() override;
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	virtual void NativeOnActivated() override;
	virtual void NativeOnDeactivated() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;

	// 공통 다이얼로그 프레임 (타이틀 / 확인·취소 버튼 / ContentSlot)
	UPROPERTY(BlueprintReadWrite, meta = (BindWidget))
	UConfirmCancelWidget* ConfirmCancelWidget;

	// 회사 로고 — DT CompanyIcon → 없으면 산업 글리프 → 그것도 없으면 로고 칩째 Collapsed
	UPROPERTY(BlueprintReadWrite, meta = (BindWidgetOptional))
	UImage* Image_CompanyIcon;

	// 회사 표시명 (GetDisplayName — 한/영 컬처 자동 선택)
	UPROPERTY(BlueprintReadWrite, meta = (BindWidgetOptional))
	UCommonTextBlock* Text_CompanyName;

	// "게임 업종" — 글자색은 DT 업종색을 흰 판 위에서 읽히도록 어둡게 낮춘 값
	UPROPERTY(BlueprintReadWrite, meta = (BindWidgetOptional))
	UCommonTextBlock* Chip_Industry;

	// 내는 돈(인수 비용) 숫자부 / 단위부 — 비용이라 올림 표기
	UPROPERTY(BlueprintReadWrite, meta = (BindWidget))
	UCommonTextBlock* Text_CostValue;

	UPROPERTY(BlueprintReadWrite, meta = (BindWidget))
	UCommonTextBlock* Text_CostUnit;

	// 받는 돈 앞 "약" — 견적일 때만. 결과는 확정 금액이라 접는다
	UPROPERTY(BlueprintReadWrite, meta = (BindWidget))
	UCommonTextBlock* Text_ReturnApprox;

	// 받는 돈 숫자부 / 단위부 — 견적 = 예상 회수, 결과 = 0 에서 실제 회수까지 카운트업
	UPROPERTY(BlueprintReadWrite, meta = (BindWidget))
	UCommonTextBlock* Text_ReturnValue;

	UPROPERTY(BlueprintReadWrite, meta = (BindWidget))
	UCommonTextBlock* Text_ReturnUnit;

	// "운에 따라 A ~ B" — 결과 단계에선 자리만 남기고 숨긴다(두 금액 열의 높이가 흔들리지 않게)
	UPROPERTY(BlueprintReadWrite, meta = (BindWidget))
	UCommonTextBlock* Text_Range;

	// "약 N 동안 조금씩 들어옵니다" / 결과 "N 동안 조금씩 들어옵니다"
	UPROPERTY(BlueprintReadWrite, meta = (BindWidget))
	UCommonTextBlock* Text_EstTime;

	// 판정 줄 묶음(아이콘 + 문구) — 결과 단계에선 Text_Verdict 가 이 자리를 쓴다
	UPROPERTY(BlueprintReadWrite, meta = (BindWidget))
	UWidget* JudgeRow;

	// 손해 가능 / 손해 없음 아이콘 — 둘 중 하나만 보인다. 브러시·색은 WBP 저작
	UPROPERTY(BlueprintReadWrite, meta = (BindWidget))
	UImage* Image_JudgeWarn;

	UPROPERTY(BlueprintReadWrite, meta = (BindWidget))
	UImage* Image_JudgeOk;

	UPROPERTY(BlueprintReadWrite, meta = (BindWidget))
	UCommonTextBlock* Text_Judge;

	// "+6.4만 이익" / "-3.5만 손해" — 카운트업 착지 뒤 아래에서 올라오며 나타난다
	UPROPERTY(BlueprintReadWrite, meta = (BindWidget))
	UCommonTextBlock* Text_Verdict;

private:
	// Confirm 클릭 디스패처 — bAwaitingResultConfirm 상태에 따라 "인수 시도" 또는 "관리 패널 전환" 중 하나로 분기
	void HandleAcquireConfirmed();
	// 결과 연출 완료 → Confirm 버튼을 "회수 현황 보기"로 바꿔 보이게 한다. 연출을 못 켠 경우에도 이 경로로 합류한다.
	void HandleRevealFinished();
	void HandleCancelled();

	// 카운트업이 매 프레임 호출
	void ApplyReturnAmount(int64 Amount);
	// 카운트업 착지 — 금액 색 확정 + 판정 문구 상승 시작 + 착지음
	void HandleRevealLanded();
	// 판정 문구 상승 진행도(0~1) 적용 — 크기는 건드리지 않고 이동·투명도만 쓴다
	void ApplyVerdictRise(float T01);

	int32 CompanyKey = 0;

	// 창에 보여 준 인수 금액 — 튜토리얼 첫 인수는 자금이 모자랄 때만 무료라, 창을 연 채 자금이 바뀌면 낼 금액이 달라진다
	int64 ShownPayCost = 0;

	// 결과 연출이 끝나 Confirm 이 "회수 현황 보기" 모드로 전환됐는가 — true 면 다음 Confirm 클릭은 관리 패널行
	bool bAwaitingResultConfirm = false;

	// "회수 현황 보기" 클릭으로 DeactivateWidget() 한 뒤 NativeOnDeactivated 가 관리 패널을 열어야 하는가
	bool bPendingManagePanelOpen = false;

	// ===== 결과 연출 (0 → 실제 회수 카운트업 → 판정 문구 상승) =====
	// NativeTick 은 이 구간에서만 일한다(데이터 폴링 아님) — 연출이 끝나면 더 이상 상태를 만지지 않는다.
	bool bRevealRunning = false;
	int64 RevealToAmount = 0;
	int64 RevealCost = 0;

	// 알파(0→1)만 애니로 굴리고 실값은 int64 를 double 보간 — float 정밀도로는 거액 자릿수가 깨진다 (UResourceWidget 과 동일 패턴)
	FNumberCountUpAnimation RevealCountUp;

	// 판정 문구 상승 경과 시간. 음수 = 상승 중 아님
	float VerdictRiseElapsed = -1.f;
	TWeakObjectPtr<UAudioComponent> AcquisitionResultSound;
};
