// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "UI/Element/Common/ConfirmCancelWidget.h"
#include "Engine/TimerHandle.h"
#include "CouponRedeemPanelWidget.generated.h"

class UEditableTextBox;
class UHorizontalBox;
class UTextBlock;
class UWidget;
class UCloudEconomySubsystem;
struct FCouponRedeemOutcome;
struct FCouponReward;

/**
 * 쿠폰 입력 창 — 설정창 계정 탭의 「쿠폰 입력」 행이 설정창 위에 바로 올린다(스택 밖 오버레이).
 * 공용 확인/취소 창(ConfirmCancelWidget)의 변형 WBP 다: 딤·제목·흰 본문판·확인/닫기 버튼은 원본 구성 그대로,
 * ContentSlot 에 입력칸·결과 한 줄·받은 보상만 더한다.
 * 확인 = UCloudEconomySubsystem::RequestCouponRedeem. 결과 문구는 전부 결과(Message)가 소유하고 이 창은 잉크만 고른다.
 */
UCLASS()
class COMPANYGROWTHRENEWAL_API UCouponRedeemPanelWidget : public UConfirmCancelWidget
{
	GENERATED_BODY()

public:
	UCouponRedeemPanelWidget();

	// 공용 확인창·보상 토스트(10000)와 알림(9999)이 이 창 위에 떠야 한다
	static constexpr int32 ViewportZOrder = 9000;

	/** 사용 결과 1건을 화면에 반영한다. 요청 콜백과 캡처 하네스가 같은 경로를 쓴다 */
	void ApplyRedeemOutcome(const FCouponRedeemOutcome& Outcome);

	/** 스택 밖 오버레이라 비활성화가 아니라 뷰포트에서 뗀다 */
	void ClosePanel();

protected:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;

	UPROPERTY(meta = (BindWidget))
	UEditableTextBox* CodeInput;

	// 입력칸 아래 한 줄 — 확인 중·실패·성공 문구
	UPROPERTY(meta = (BindWidget))
	UTextBlock* StatusText;

	// 성공했을 때만 펴는 받은 보상 묶음
	UPROPERTY(meta = (BindWidget))
	UWidget* RewardSection;

	UPROPERTY(meta = (BindWidget))
	UHorizontalBox* RewardList;

	// 디자인 타임 견본 이름칸 — 런타임 항목이 이 글꼴·잉크·폭을 따른다(첫 구성 때 읽고 견본은 지운다)
	UPROPERTY(meta = (BindWidgetOptional))
	UTextBlock* RewardSampleName;

	// 흰 본문판 위 잉크 (linear). 같은 의미를 문구가 이미 말하므로 색은 보조 신호다
	UPROPERTY(EditAnywhere, Category = "Coupon|Ink")
	FLinearColor PendingInk = FLinearColor(0.1022f, 0.1470f, 0.2051f, 1.0f);   // #5A6B7D

	UPROPERTY(EditAnywhere, Category = "Coupon|Ink")
	FLinearColor FailureInk = FLinearColor(0.5520f, 0.0331f, 0.0284f, 1.0f);   // #C4332F

	UPROPERTY(EditAnywhere, Category = "Coupon|Ink")
	FLinearColor SuccessInk = FLinearColor(0.0130f, 0.2831f, 0.0843f, 1.0f);   // #1E9152

	// 입력 원문 상한 — 서버 normalizeCouponCode 가 1~64자만 받는다
	UPROPERTY(EditAnywhere, Category = "Coupon", meta = (ClampMin = "1"))
	int32 MaxTypedLength = 64;

private:
	enum class EPhase : uint8
	{
		Idle,
		Pending,
		Redeemed
	};

	void HandleConfirm();
	void HandleCancel();

	UFUNCTION()
	void HandleCodeChanged(const FText& Text);

	UFUNCTION()
	void HandleCodeCommitted(const FText& Text, ETextCommit::Type CommitMethod);

	void SubmitCode();
	void SetPhase(EPhase NewPhase);
	void ShowStatus(const FText& Message, const FLinearColor& Ink);
	void HideStatus();
	void CacheRewardSample();
	void RebuildRewardList(const TArray<FCouponReward>& Rewards);

	bool IsAnyCouponRequestInFlight() const;
	void WaitForOtherRequest();
	void PollOtherRequest();
	UCloudEconomySubsystem* GetCloud() const;

	EPhase Phase = EPhase::Idle;

	// 이 창이 보낸 요청이 아니라 앞서 닫힌 창의 요청이 아직 진행 중일 때만 돈다(끝을 알리는 이벤트가 없다)
	FTimerHandle OtherRequestPoll;

	bool bRewardSampleCached = false;
	FSlateFontInfo RewardNameFont;
	FSlateColor RewardNameInk;
	float RewardNameWidth = 170.0f;
};
