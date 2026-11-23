// Fill out your copyright notice in the Description page of Project Settings.

#include "UI/Panel/AccountNoticeModalWidget.h"

#include "Blueprint/WidgetTree.h"
#include "CommonButtonBase.h"
#include "CommonTextBlock.h"
#include "Components/Button.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Engine/GameInstance.h"

#include "Manager/FirebaseAuthSubsystem.h"
#include "UI/Element/Buttons/ButtonWidget.h"

UAccountNoticeModalWidget::UAccountNoticeModalWidget()
{
	// 버튼이 스스로 창을 지우지 않는다 ― 표시자는 숨기고, 설정의 확인 창은 호출자가 닫는다
	bAutoRemove = false;
}

void UAccountNoticeModalWidget::NativeConstruct()
{
	Super::NativeConstruct();

	// 풀 재사용으로 NativeConstruct 가 다시 와도 한 번만 걸리게 지우고 건다
	OnConfirm.RemoveAll(this);
	OnConfirm.AddUObject(this, &UAccountNoticeModalWidget::HandleConfirm);
	OnCancel.RemoveAll(this);
	OnCancel.AddUObject(this, &UAccountNoticeModalWidget::HandleCancel);
	if (ChoiceButton)
	{
		ChoiceButton->OnClicked().RemoveAll(this);
		ChoiceButton->OnClicked().AddUObject(this, &UAccountNoticeModalWidget::HandleChoice);
	}
	if (BackgroundBtn)
	{
		BackgroundBtn->OnClicked.RemoveDynamic(this, &UAccountNoticeModalWidget::HandleBackdropClicked);
		BackgroundBtn->OnClicked.AddDynamic(this, &UAccountNoticeModalWidget::HandleBackdropClicked);
	}
	else
	{
		UE_LOG(LogTemp, Warning, TEXT("[AccountNotice] %s 에 BackgroundBtn 이 없다 ― 뒤로가기가 아래 창으로 샌다(WBP 확인)"), *GetClass()->GetName());
	}
	CacheAuthoredLooks();

	if (bPresentsAuthNotices)
	{
		// 안내가 올 때까지 숨긴다 ― 숨긴 창은 터치도 뒤로가기도 받지 않는다
		SetVisibility(ESlateVisibility::Collapsed);
		if (UFirebaseAuthSubsystem* Auth = GetAuth())
		{
			Auth->OnAuthNotice.RemoveAll(this);
			Auth->OnAuthNotice.AddUObject(this, &UAccountNoticeModalWidget::HandleAuthNotice);
			// 이미 떠 있던 안내는 이 등록 안에서 바로 방송된다 ― 구독을 먼저 건다
			Auth->SetNoticePresenter(this);
		}
	}
}

void UAccountNoticeModalWidget::NativeDestruct()
{
	OnConfirm.RemoveAll(this);
	OnCancel.RemoveAll(this);
	if (ChoiceButton)
	{
		ChoiceButton->OnClicked().RemoveAll(this);
	}
	if (BackgroundBtn)
	{
		BackgroundBtn->OnClicked.RemoveDynamic(this, &UAccountNoticeModalWidget::HandleBackdropClicked);
	}
	if (bPresentsAuthNotices)
	{
		if (UFirebaseAuthSubsystem* Auth = GetAuth())
		{
			Auth->OnAuthNotice.RemoveAll(this);
			// 떠 있던 안내는 인증 매니저가 다음 화면(새 표시자 또는 공용 확인 창)에 다시 띄운다
			Auth->ClearNoticePresenter(this);
		}
	}
	ShownNoticeId = 0;
	LocalOnConfirm = nullptr;
	LocalOnSecond = nullptr;
	Super::NativeDestruct();
}

void UAccountNoticeModalWidget::ShowContent(const FAccountModalContent& Content, TFunction<void()> InOnConfirm, TFunction<void()> InOnSecond)
{
	bLocalMode = true;
	ShownNoticeId = 0;
	bShownIsRestart = false;
	LocalOnConfirm = MoveTemp(InOnConfirm);
	LocalOnSecond = MoveTemp(InOnSecond);
	ApplyContent(Content);
	Reveal();
}

void UAccountNoticeModalWidget::ClosePanel()
{
	RemoveFromParent();
}

bool UAccountNoticeModalWidget::IsShowingForTest() const
{
	return IsShown();
}

bool UAccountNoticeModalWidget::IsShown() const
{
	return GetVisibility() != ESlateVisibility::Collapsed && GetVisibility() != ESlateVisibility::Hidden;
}

bool UAccountNoticeModalWidget::IsDangerConfirmForTest() const
{
	const UCommonButtonStyle* Current = ConfirmButton ? ConfirmButton->GetStyle() : nullptr;
	return DangerConfirmStyle && Current && Current->GetClass() == DangerConfirmStyle.Get();
}

void UAccountNoticeModalWidget::HandleAuthNotice(const FAuthNoticeView& View)
{
	// 새 방송은 지금 화면의 안내를 대신한다
	bLocalMode = false;
	LocalOnConfirm = nullptr;
	LocalOnSecond = nullptr;
	ShownNoticeId = View.Id;
	bShownIsRestart = View.Kind == EAuthNoticeKind::Restart;
	ApplyContent(FAccountUIRules::BuildNoticeContent(View, FDateTime::UtcNow().ToUnixTimestamp(), FAccountUIRules::LocalUtcOffset()));
	Reveal();
}

void UAccountNoticeModalWidget::HandleConfirm()
{
	Resolve(true);
}

void UAccountNoticeModalWidget::HandleCancel()
{
	Resolve(false);
}

void UAccountNoticeModalWidget::HandleChoice()
{
	Resolve(false);
}

void UAccountNoticeModalWidget::HandleBackdropClicked()
{
	// 의도적으로 아무것도 하지 않는다 ― 바깥 터치·뒤로가기로 결정이 내려지지 않게 삼키기만 한다
}

void UAccountNoticeModalWidget::Resolve(bool bConfirm)
{
	if (bLocalMode)
	{
		// 콜백이 이 창을 닫으면 멤버가 비워지므로 복사본으로 부른다
		const TFunction<void()> Callback = bConfirm ? LocalOnConfirm : LocalOnSecond;
		if (Callback)
		{
			Callback();
		}
		return;
	}
	const int32 NoticeId = ShownNoticeId;
	ShownNoticeId = 0;
	// 먼저 숨긴다 ― ResolveNotice 안에서 다음 안내가 바로 방송되면 그 안내가 다시 그린다.
	// 다시 시작은 앱이 닫힐 때까지 그대로 둔다 ― 숨기면 종료 직전에 게임 화면이 한 번 비친다
	if (!bShownIsRestart)
	{
		HideNotice();
	}
	if (UFirebaseAuthSubsystem* Auth = NoticeId != 0 ? GetAuth() : nullptr)
	{
		Auth->ResolveNotice(NoticeId, bConfirm);
	}
}

void UAccountNoticeModalWidget::ApplyContent(const FAccountModalContent& Content)
{
	CacheAuthoredLooks();
	ShownContent = Content;

	SetTitle(Content.Title);
	SetTitleIconType(Content.Icon);
	SetMessage(Content.Body);
	if (MessageText)
	{
		MessageText->SetVisibility(Content.Body.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
	}

	if (ConfirmButton)
	{
		ConfirmButton->SetVisibility(Content.bShowConfirm ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
		SetConfirmButtonText(Content.ConfirmLabel.IsEmpty() ? DefaultConfirmText : Content.ConfirmLabel);
		const bool bDanger = Content.bDangerConfirm && DangerConfirmStyle;
		if (Content.bDangerConfirm && !DangerConfirmStyle)
		{
			UE_LOG(LogTemp, Warning, TEXT("[AccountNotice] DangerConfirmStyle 미지정 ― 되돌릴 수 없는 확인이 기본 면으로 보인다(WBP CDO 확인)"));
		}
		const TSubclassOf<UCommonButtonStyle> WantedStyle = bDanger ? DangerConfirmStyle : AuthoredConfirmStyle;
		if (WantedStyle)
		{
			ConfirmButton->SetStyle(WantedStyle);
		}
		if (bDanger)
		{
			ConfirmButton->SetTextColor(FSlateColor(DangerConfirmInk));
		}
		else if (bHasAuthoredConfirmInk)
		{
			ConfirmButton->SetTextColor(AuthoredConfirmInk);
		}
	}
	if (CancelButton)
	{
		CancelButton->SetVisibility(Content.bShowCancel ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
		SetCancelButtonText(Content.SecondLabel.IsEmpty() ? DefaultCancelText : Content.SecondLabel);
	}
	if (ChoiceButton)
	{
		ChoiceButton->SetVisibility(Content.bShowChoice ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
		ChoiceButton->SetButtonText(Content.SecondLabel);
	}
	else if (Content.bShowChoice)
	{
		UE_LOG(LogTemp, Warning, TEXT("[AccountNotice] ChoiceButton 이 없어 두 번째 선택지를 보일 수 없다(WBP 확인)"));
	}

	if (ProgressRow)
	{
		ProgressRow->SetVisibility(Content.bShowProgress ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	}
	if (SummarySection)
	{
		SummarySection->SetVisibility(Content.Facts.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
	}
	if (SummaryTitleText)
	{
		SummaryTitleText->SetText(Content.SummaryTitle);
		SummaryTitleText->SetVisibility(Content.SummaryTitle.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
	}
	RebuildFacts(Content.Facts);
	if (FootnoteText)
	{
		FootnoteText->SetText(Content.Footnote);
		FootnoteText->SetVisibility(Content.Footnote.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
	}
}

void UAccountNoticeModalWidget::Reveal()
{
	const bool bWasHidden = !IsShown();
	SetVisibility(ESlateVisibility::SelfHitTestInvisible);
	// 안내끼리 바뀔 때(진행 → 다시 시작)는 내용만 바꾼다 ― 판이 매번 튀면 같은 창이 새로 뜬 것처럼 보인다
	if (bWasHidden || !bHasAppeared)
	{
		bHasAppeared = true;
		PlayOverlayAppear();
	}
}

void UAccountNoticeModalWidget::HideNotice()
{
	ShownNoticeId = 0;
	SetVisibility(ESlateVisibility::Collapsed);
}

void UAccountNoticeModalWidget::CacheAuthoredLooks()
{
	if (bAuthoredLooksCached)
	{
		return;
	}
	bAuthoredLooksCached = true;
	if (ConfirmButton)
	{
		if (const UCommonButtonStyle* Authored = ConfirmButton->GetStyle())
		{
			AuthoredConfirmStyle = Authored->GetClass();
		}
		if (const UTextBlock* Label = Cast<UTextBlock>(ConfirmButton->GetWidgetFromName(TEXT("ButtonText"))))
		{
			AuthoredConfirmInk = Label->GetColorAndOpacity();
			bHasAuthoredConfirmInk = true;
		}
	}
	if (SummarySampleLabel)
	{
		FactLabelFont = SummarySampleLabel->GetFont();
		FactLabelInk = SummarySampleLabel->GetColorAndOpacity();
	}
	if (SummarySampleValue)
	{
		FactValueFont = SummarySampleValue->GetFont();
		FactValueInk = SummarySampleValue->GetColorAndOpacity();
	}
}

void UAccountNoticeModalWidget::RebuildFacts(const TArray<FAccountFact>& Facts)
{
	if (!SummaryList || !WidgetTree)
	{
		return;
	}
	// 견본 줄도 여기서 빠진다 ― 글꼴·잉크는 CacheAuthoredLooks 가 먼저 읽어 두었다
	SummaryList->ClearChildren();
	for (int32 Index = 0; Index < Facts.Num(); ++Index)
	{
		UHorizontalBox* Row = WidgetTree->ConstructWidget<UHorizontalBox>();
		UTextBlock* Label = WidgetTree->ConstructWidget<UTextBlock>();
		UTextBlock* Value = WidgetTree->ConstructWidget<UTextBlock>();
		Label->SetText(Facts[Index].Label);
		Value->SetText(Facts[Index].Value);
		Value->SetJustification(ETextJustify::Right);
		if (SummarySampleLabel)
		{
			Label->SetFont(FactLabelFont);
			Label->SetColorAndOpacity(FactLabelInk);
		}
		if (SummarySampleValue)
		{
			Value->SetFont(FactValueFont);
			Value->SetColorAndOpacity(FactValueInk);
		}
		Label->SetVisibility(ESlateVisibility::HitTestInvisible);
		Value->SetVisibility(ESlateVisibility::HitTestInvisible);
		if (UHorizontalBoxSlot* LabelSlot = Row->AddChildToHorizontalBox(Label))
		{
			LabelSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
			LabelSlot->SetVerticalAlignment(VAlign_Center);
		}
		if (UHorizontalBoxSlot* ValueSlot = Row->AddChildToHorizontalBox(Value))
		{
			ValueSlot->SetPadding(FMargin(32.f, 0.f, 0.f, 0.f));
			ValueSlot->SetVerticalAlignment(VAlign_Center);
		}
		if (UVerticalBoxSlot* RowSlot = SummaryList->AddChildToVerticalBox(Row))
		{
			RowSlot->SetPadding(FMargin(0.f, Index > 0 ? 10.f : 0.f, 0.f, 0.f));
		}
	}
}

UFirebaseAuthSubsystem* UAccountNoticeModalWidget::GetAuth() const
{
	const UGameInstance* GameInstance = GetGameInstance();
	return GameInstance ? GameInstance->GetSubsystem<UFirebaseAuthSubsystem>() : nullptr;
}
