// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "CommonUserWidget.h"
#include "GoogleLinkBannerWidget.generated.h"

class UButtonWidget;
struct FMissionTable;

/**
 * Google 계정 연결 유도 배너(UIE_GoogleLinkBanner) ― 도시 HUD 왼쪽 위(UI_InGameLayer.TrackerColumn, 자원 칩 바로 아래)에 박혀 있다.
 * 보임 = 인증 매니저의 ShouldOfferGoogleLinkBanner(게스트 · Android Google 지원 · 게스트를 만든 지 3일 안)
 *       && 이번 실행에서 「나중에」를 누르지 않음 && 첫 튜토리얼을 마침(안내 구멍·퀘스트 카드 자리를 밀지 않게).
 * 연결에 성공하면 계정이 Google 이 되어 다음 갱신에서 저절로 접힌다.
 */
UCLASS()
class COMPANYGROWTHRENEWAL_API UGoogleLinkBannerWidget : public UCommonUserWidget
{
	GENERATED_BODY()

public:
	/** 시험·캡처 전용 ― 매니저 상태 대신 보이기/숨기기를 정한다 */
	void SetOfferedForTest(bool bOffered);

protected:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;

	UPROPERTY(meta = (BindWidgetOptional))
	UButtonWidget* LinkButton = nullptr;

	// 「나중에」 ― 이번 실행 동안만 접는다. 닫기 X(UCloseButtonWidget)를 쓰지 않는 것은 HUD 의 뒤로가기가
	// 배치 편집 취소보다 이 배너를 먼저 누르게 되기 때문이다(CGBackNav 는 바닥 화면의 X 를 우선한다)
	UPROPERTY(meta = (BindWidgetOptional))
	UButtonWidget* LaterButton = nullptr;

private:
	void Refresh();
	void ApplyOffered(bool bOffered);
	void HandleAuthReady(bool bReady);
	void HandleAccountChanged();
	void HandleMissionCompleted(FName MissionId, const FMissionTable& Row);
	void HandleLinkClicked();
	void HandleLaterClicked();

	bool bLinkInFlight = false;
};
