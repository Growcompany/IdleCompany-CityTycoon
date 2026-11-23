#pragma once

#include "CoreMinimal.h"
#include "CommonActivatableWidget.h"
#include "Engine/TimerHandle.h"
#include "Utils/FWidgetAnimationUtils.h"
#include "CityCompanyManageWidget.generated.h"

class UTextBlock;
class UImage;
class UOverlay;
class UCanvasPanel;
class UHorizontalBox;
class UButton;
class UPanelHeaderWidget;
class UCityAcquisitionManager;
class UCoinFlyoutContainerWidget;
class UCostActionButtonWidget;
class UCommonButtonStyle;
class UTexture2D;

/**
 * 스카이라인 입주 회사 관리 패널 (우측 도킹).
 * UCityAcquisitionManager::OnCompanyClicked(Milking/Depleted) 에서 PushBottomClass 로 열림.
 * 어두운 PanelHeader 띠 + 밝은 본문: 회사 줄 / 금고 카드(금고 금액 + 본전선 막대 + 아래 줄) / 요약 3칸 / 돈 받는 방법 / 상태별 버튼.
 * 드립 코인은 로고 → 금고 금액 숫자로 날아간다.
 */
UCLASS()
class COMPANYGROWTHRENEWAL_API UCityCompanyManageWidget : public UCommonActivatableWidget
{
	GENERATED_BODY()

public:
	UWidget* GetCloseButtonWidget() const;
	// Push 직후 호출 — 회사 키 세팅 + UI 채우기
	void ConfigureForCompany(int32 InKey);

	// M20 미션 가이드 — [철거] 버튼 하이라이트 타겟
	UWidget* GetDemolishButtonWidget() const;

	// 튜토리얼 M26 — [보석] 즉시 완료 버튼 (고갈이면 Collapsed 라 가이드가 알아서 비켜 간다)
	UWidget* GetSkipRecoveryButtonWidget() const;

	// 이 패널이 띄운 확인 모달(PromptStack 최상단 UConfirmCancelWidget)의 [확인] — 풀 재사용 위젯이라 아직 이 패널 소유일 때만 반환
	UWidget* GetSkipConfirmButtonWidget() const;
	UWidget* GetDemolishConfirmButtonWidget() const;

	// 가이드가 "지목한 회사의 패널인가" 를 판정 — 다른 회사 패널이면 [닫기]부터 안내한다
	int32 GetCompanyKey() const { return CompanyKey; }

protected:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	virtual void NativeOnActivated() override;
	virtual void NativeOnDeactivated() override;

	// 최초 진입 코치마크 (DT_PanelIntro PanelKey="CityCompanyManage")
	void TryPlayPanelIntro();
	void HandlePanelIntroFinished();
	FTimerHandle PanelIntroTimer;
	TWeakObjectPtr<class UPanelIntroOverlayWidget> PanelIntroOverlay;
	// 금고 금액·막대 부드러운 채움 — TargetPct 로 DisplayedPct 를 매 프레임 따라감 + 금고 금액 펀치
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;

	// ── 회사 줄 ──
	// 로고 칩 아이콘 (FCityCompanyData::CompanyIcon 로드). 없으면 Collapsed.
	UPROPERTY(BlueprintReadWrite, meta = (BindWidgetOptional))
	UImage* Image_CompanyIcon;

	UPROPERTY(BlueprintReadWrite, meta = (BindWidget))
	UTextBlock* Text_CompanyName;

	// 「회수 중」(파랑) / 「회수 완료」(금색) — 색만으로 상태를 말하지 않게 글자가 함께 바뀐다
	UPROPERTY(BlueprintReadWrite, meta = (BindWidget))
	UTextBlock* Text_StateTag;

	// 상태 줄 속도 「분당 +4.89만」. 고갈이면 Collapsed.
	UPROPERTY(BlueprintReadWrite, meta = (BindWidget))
	UTextBlock* Text_DripRate;

	// 드립 코인 시작 앵커 (회사 로고 오버레이 중심)
	UPROPERTY(BlueprintReadWrite, meta = (BindWidget))
	UOverlay* LogoOverlay;

	// ── 금고 카드 ──
	// 「다 받으면 16.3만」
	UPROPERTY(BlueprintReadWrite, meta = (BindWidget))
	UTextBlock* Text_PotTotal;

	// 금고 금액(큰 숫자) — 드립 코인 도착지 겸 착지 펀치 대상
	UPROPERTY(BlueprintReadWrite, meta = (BindWidget))
	UTextBlock* Text_Earned;

	// 막대 — 캔버스 안 절대 배치. 비율 → 픽셀은 ApplyGauge 가 매번 다시 잰다
	UPROPERTY(BlueprintReadWrite, meta = (BindWidget))
	UCanvasPanel* GaugeCanvas;

	UPROPERTY(BlueprintReadWrite, meta = (BindWidget))
	UImage* GaugeTrack;

	UPROPERTY(BlueprintReadWrite, meta = (BindWidget))
	UImage* GaugeTrackShade;

	// 10칸 눈금 — 칸은 WBP 에 고정, 이 줄의 폭만 받을 총액 길이에 맞춘다
	UPROPERTY(BlueprintReadWrite, meta = (BindWidget))
	UHorizontalBox* GaugeTickRow;

	// 손해 결과면 총액~본전 구간 빗금
	UPROPERTY(BlueprintReadWrite, meta = (BindWidget))
	UOverlay* GaugeGap;

	// 채움: 본전 전 = 파랑 알약 하나, 본전 넘음 = 금색 알약 위에 왼쪽만 둥근 파랑(본전까지)
	UPROPERTY(BlueprintReadWrite, meta = (BindWidget))
	UImage* GaugeFillGold;

	UPROPERTY(BlueprintReadWrite, meta = (BindWidget))
	UImage* GaugeFillBlue;

	UPROPERTY(BlueprintReadWrite, meta = (BindWidget))
	UImage* GaugeFillBlueLeft;

	UPROPERTY(BlueprintReadWrite, meta = (BindWidget))
	UImage* GaugeFillGloss;

	// 본전 세로선(흰 테 + 선)과 위 라벨
	UPROPERTY(BlueprintReadWrite, meta = (BindWidget))
	UImage* GaugeBreakEvenRim;

	UPROPERTY(BlueprintReadWrite, meta = (BindWidget))
	UImage* GaugeBreakEven;

	UPROPERTY(BlueprintReadWrite, meta = (BindWidget))
	UTextBlock* Text_BreakEven;

	// 막대 아래 왼쪽 — 본전까지 남은 돈 / 본전 초과분 / 고갈 판정
	UPROPERTY(BlueprintReadWrite, meta = (BindWidget))
	UTextBlock* Text_BreakEvenNote;

	// 막대 아래 오른쪽 (시계 + Text_Eta). 고갈이면 통째로 Collapsed.
	UPROPERTY(BlueprintReadWrite, meta = (BindWidget))
	UHorizontalBox* EtaRow;

	// 「다 모이기까지 2분 8초」
	UPROPERTY(BlueprintReadWrite, meta = (BindWidget))
	UTextBlock* Text_Eta;

	// ── 요약 3칸 ── 1칸 = 인수 비용(라벨 고정) / 2칸 = 모이는 속도·받을 돈 / 3칸 = 아직 남은 돈·이익·손해
	UPROPERTY(BlueprintReadWrite, meta = (BindWidget))
	UTextBlock* Text_Cost;

	UPROPERTY(BlueprintReadWrite, meta = (BindWidget))
	UTextBlock* Text_SumLabel2;

	UPROPERTY(BlueprintReadWrite, meta = (BindWidget))
	UTextBlock* Text_SumValue2;

	UPROPERTY(BlueprintReadWrite, meta = (BindWidget))
	UTextBlock* Text_SumLabel3;

	UPROPERTY(BlueprintReadWrite, meta = (BindWidget))
	UTextBlock* Text_Remaining;

	// ── 돈 받는 방법 상자 ── 2번 줄은 굵은 구간 때문에 세 조각
	UPROPERTY(BlueprintReadWrite, meta = (BindWidget))
	UTextBlock* Text_How1;

	UPROPERTY(BlueprintReadWrite, meta = (BindWidget))
	UTextBlock* Text_How2Lead;

	UPROPERTY(BlueprintReadWrite, meta = (BindWidget))
	UTextBlock* Text_How2Bold;

	UPROPERTY(BlueprintReadWrite, meta = (BindWidget))
	UTextBlock* Text_How2Tail;

	// 드립 코인 연출 레이어 — 루트 최상단 풀스트레치 (팝업 위 그려지는 AddToViewport 금지 → 패널 내부 오버레이)
	UPROPERTY(BlueprintReadWrite, meta = (BindWidget))
	UCanvasPanel* EffectCanvas;

	// 철거 = 금고 수령. 칩은 받는 금액이라 비용 게이트를 끈다(SetEnabled(true) + bCheckAfford=false).
	// 회수 중이면 확인 모달을 거친다
	UPROPERTY(BlueprintReadWrite, meta = (BindWidget))
	UCostActionButtonWidget* Button_Demolish;

	// [보석] 남은 회수 즉시 완료 — 공용 부품 UIE_CostActionButton 재사용(가격 칩·afford·부족 토스트 내장).
	// Milking 에서만 노출(고갈이면 살 게 없다).
	UPROPERTY(BlueprintReadWrite, meta = (BindWidget))
	UCostActionButtonWidget* Button_SkipRecovery;

	// 철거 버튼 판 색 — 회수 중 회색 / 고갈 초록. 값은 WBP 기본값(정적 스타일은 WBP 가 소유)
	UPROPERTY(EditDefaultsOnly, Category = "CityCompanyManage")
	TSubclassOf<UCommonButtonStyle> DemolishStyleMilking;

	UPROPERTY(EditDefaultsOnly, Category = "CityCompanyManage")
	TSubclassOf<UCommonButtonStyle> DemolishStyleDepleted;

	// 공통 제목·도움말·닫기 영역
	UPROPERTY(BlueprintReadWrite, meta = (BindWidget))
	TObjectPtr<UPanelHeaderWidget> PanelHeader;

	// 배경 딤 버튼 — 패널 밖(딤) 클릭 시 닫기. plain UButton (ProductSellModal/BuildModal 딤 패턴과 동일).
	UPROPERTY(BlueprintReadWrite, meta = (BindWidgetOptional))
	UButton* BackgroundBtn;

private:
	void HandleDemolish();

	// 회수 중 철거 — 되돌릴 수 없고 남은 회수를 버리므로 한 번 되묻는다 (Depleted 는 되물을 게 없어 건너뜀)
	void ShowDemolishConfirm();
	void HandleDemolishConfirmed();

	// [보석] 즉시 완료 — 재화를 쓰는 행동이라 한 번 확인받는다
	void HandleSkipRecovery();
	void HandleSkipConfirmed();

	UWidget* GetPendingConfirmButton(bool bWantSkip) const;
	TWeakObjectPtr<class UConfirmCancelWidget> PendingConfirm;
	bool bPendingConfirmIsSkip = false;

	// 경제 잠금/해제 — 해제 시 서버값으로 정정된 보석 잔액으로 비용 배지 재계산
	void HandleEconomyReady(bool bReady);

	UFUNCTION()
	void HandleCloseClicked();

	// 배경 딤 클릭 → 닫기 (닫기 X 버튼과 동일 동작). UButton::OnClicked(다이나믹 델리게이트)용 UFUNCTION.
	UFUNCTION()
	void HandleBackgroundClicked();

	// 진행도 목표 갱신 + 상태가 정하는 표시(상태 줄·요약 라벨·방법 상자·버튼) — 최초 1회 + 드립 이벤트마다.
	// 금액·막대는 NativeTick 이 보간하며 ApplyDisplay 로 그린다.
	void RefreshFromProgress();

	// DisplayedPct 로 금고 금액·막대·아래 줄·남은 돈을 그린다(NativeTick + 오픈 스냅).
	void ApplyDisplay(float Pct);
	void ApplyGauge(double Pot);

	// 매니저 진행도 이벤트 핸들러 — 현재 패널 키와 일치할 때만 갱신. Earned 증가분은 코인 연출로.
	void HandleProgressChanged(int32 ChangedKey);

	// 드립 코인 1개 발사 (로고→금고 금액). 컨테이너/코인 텍스처는 첫 사용 시 lazy 생성·캐시.
	void SpawnDripCoinFx();

	// 코인 착지 — 금고 금액 펀치만. 돈은 철거 때 한 번에 지갑으로 가므로 머니바 연출은 없다
	void HandleStreamCoinArrived();

	void ApplyDemolishStyle(bool bDepleted);

	int32 CompanyKey = 0;

	// 이 패널이 카메라 가림 고스트의 주인인지 (등록은 여는 쪽 OpenManagePanel 이 대신 건다).
	// 세션 시작(NativeConstruct)에만 리셋 — 풀 재사용 인스턴스가 이전 회사로 고스트를 켜지 않게 한다
	bool bOwnsFocusTarget = false;

	// 데이터(드립)는 Target 만 갱신, NativeTick 이 Displayed 를 따라간다
	float DisplayedPct = 0.f;
	float TargetPct = 0.f;
	int64 CachedTotal = 0;   // Earned + Remaining (회사당 불변 총 회수액)
	int64 CachedCost = 0;    // 인수가(불변)

	// 고갈로 넘어가는 순간(즉시 완료·마지막 드립)은 2초 추격 대신 짧은 고정 시간으로 채운다
	bool bQuickFill = false;
	float QuickFillFrom = 0.f;
	float QuickFillElapsed = 0.f;

	// 드립 표시/연출 상태
	int64 ExpectedPerSec = 0;       // 초당 기대 회수액 (Chunk × 확률)
	FString CachedRateText;         // 「분당 +4.89만」 — 상태 줄과 요약 2칸이 같은 문자열
	bool bDepletedCached = false;
	int64 LastEarnedForFx = 0;      // 코인 연출용 Earned 델타 기준점
	FString DemolishChipLabel;      // 철거 칩에 마지막으로 실은 금고 표시 문자열

	// 상주 드립 코인 컨테이너 (EffectCanvas 자식, 첫 사용 시 생성)
	UPROPERTY()
	UCoinFlyoutContainerWidget* DripCoinFlyout = nullptr;

	UPROPERTY()
	UTexture2D* CachedCoinTexture = nullptr;

	// 금고 금액 착지 펀치 (원 크기 이하로만 움직인다)
	FScalePunchAnimation EarnedPunch;
};
