// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "UI/Element/Common/ConfirmCancelWidget.h"
#include "UI/AccountUIRules.h"
#include "AccountNoticeModalWidget.generated.h"

class UButton;
class UButtonWidget;
class UCommonButtonStyle;
class UFirebaseAuthSubsystem;
class UTextBlock;
class UVerticalBox;
class UWidget;

/**
 * 계정 안내 창 — 공용 확인/취소 창(ConfirmCancelWidget)의 변형 WBP(UI_AccountNoticeModal).
 * 두 가지로 쓴다:
 *  ① 인증 매니저의 안내 표시자 ― UIManager 가 UIBase 와 함께 화면에 숨겨 두고, OnAuthNotice 가 오면 그린다. 버튼은 ResolveNotice 하나뿐
 *  ② 설정 「계정 삭제」 2단 확인 ― 설정창이 따로 띄우고 ShowContent 로 그린다
 * 바깥 딤(BackgroundBtn)은 눌러도 아무 일도 하지 않는다. 뒤로가기도 결국 이 딤을 누르게 되어
 * 진행 표시·다시 시작·결정 창이 실수로 닫히지 않고, 아래 창으로 뒤로가기가 새지도 않는다.
 */
UCLASS()
class COMPANYGROWTHRENEWAL_API UAccountNoticeModalWidget : public UConfirmCancelWidget
{
	GENERATED_BODY()

public:
	UAccountNoticeModalWidget();

	// 공용 확인 창·보상 띠(10000) 위, 레벨 전환 막(100000) 아래 ― 계정 안내는 다른 대화상자보다 먼저 답을 받아야 한다
	static constexpr int32 PresenterZOrder = 10500;
	// 설정창 위 하위 확인(쿠폰 입력 창과 같은 층)
	static constexpr int32 LocalZOrder = 9000;

	/** 인증 안내 표시자로 붙는다 ― 뷰포트에 올리기 전에 켠다(NativeConstruct 가 등록, NativeDestruct 가 해제) */
	void SetPresentsAuthNotices(bool bEnable) { bPresentsAuthNotices = bEnable; }

	/** 표시자가 아닌 창이 내용을 직접 그린다. 버튼은 창을 닫지 않고 콜백만 부른다(닫기·다음 단계는 호출자 몫) */
	void ShowContent(const FAccountModalContent& Content, TFunction<void()> InOnConfirm, TFunction<void()> InOnSecond);

	/** 스택 밖 오버레이라 비활성화가 아니라 뷰포트에서 뗀다 */
	void ClosePanel();

	bool IsShowingForTest() const;
	bool IsDangerConfirmForTest() const;
	const FAccountModalContent& GetShownContentForTest() const { return ShownContent; }

protected:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;

	UPROPERTY(meta = (BindWidgetOptional))
	UButton* BackgroundBtn = nullptr;

	// 결정형 두 번째 버튼(「이 기기 진행 유지」 등) ― 뒤로가기가 누르는 이름 목록에 없다
	UPROPERTY(meta = (BindWidgetOptional))
	UButtonWidget* ChoiceButton = nullptr;

	UPROPERTY(meta = (BindWidgetOptional))
	UWidget* ProgressRow = nullptr;

	UPROPERTY(meta = (BindWidgetOptional))
	UWidget* SummarySection = nullptr;

	UPROPERTY(meta = (BindWidgetOptional))
	UTextBlock* SummaryTitleText = nullptr;

	UPROPERTY(meta = (BindWidgetOptional))
	UVerticalBox* SummaryList = nullptr;

	// 디자인 타임 견본 줄 ― 런타임 줄이 이 글꼴·잉크를 따른다(첫 구성 때 읽고 목록에서 뺀다)
	UPROPERTY(meta = (BindWidgetOptional))
	UTextBlock* SummarySampleLabel = nullptr;

	UPROPERTY(meta = (BindWidgetOptional))
	UTextBlock* SummarySampleValue = nullptr;

	UPROPERTY(meta = (BindWidgetOptional))
	UTextBlock* FootnoteText = nullptr;

	// 되돌릴 수 없는 확인(진행이 사라지는 계정 불러오기·계정 삭제)의 확인 버튼 면과 글자
	UPROPERTY(EditAnywhere, Category = "AccountNotice|Style")
	TSubclassOf<UCommonButtonStyle> DangerConfirmStyle;

	UPROPERTY(EditAnywhere, Category = "AccountNotice|Style")
	FLinearColor DangerConfirmInk = FLinearColor::White;

private:
	void HandleAuthNotice(const FAuthNoticeView& View);
	void HandleConfirm();
	void HandleCancel();
	void HandleChoice();

	UFUNCTION()
	void HandleBackdropClicked();

	void Resolve(bool bConfirm);
	void ApplyContent(const FAccountModalContent& Content);
	void Reveal();
	void HideNotice();
	bool IsShown() const;
	void CacheAuthoredLooks();
	void RebuildFacts(const TArray<FAccountFact>& Facts);
	UFirebaseAuthSubsystem* GetAuth() const;

	bool bPresentsAuthNotices = false;
	bool bLocalMode = false;
	bool bHasAppeared = false;
	int32 ShownNoticeId = 0;
	bool bShownIsRestart = false;
	TFunction<void()> LocalOnConfirm;
	TFunction<void()> LocalOnSecond;
	FAccountModalContent ShownContent;

	bool bAuthoredLooksCached = false;
	TSubclassOf<UCommonButtonStyle> AuthoredConfirmStyle;
	FSlateColor AuthoredConfirmInk;
	bool bHasAuthoredConfirmInk = false;
	FSlateFontInfo FactLabelFont;
	FSlateFontInfo FactValueFont;
	FSlateColor FactLabelInk;
	FSlateColor FactValueInk;
};
