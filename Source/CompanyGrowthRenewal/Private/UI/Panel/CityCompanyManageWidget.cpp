#include "UI/Panel/CityCompanyManageWidget.h"
#include "UI/Element/Common/PanelHeaderWidget.h"
#include "Manager/PanelIntroSubsystem.h"
#include "TimerManager.h"
#include "Blueprint/UserWidget.h"
#include "CommonButtonBase.h"
#include "Components/TextBlock.h"
#include "Components/Image.h"
#include "Components/Button.h"
#include "Components/Overlay.h"
#include "Components/HorizontalBox.h"
#include "Components/ScaleBox.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "UI/Element/Common/CoinFlyoutContainerWidget.h"
#include "UI/Element/Buttons/CloseButtonWidget.h"
#include "UI/Element/Common/ConfirmCancelWidget.h"
#include "UI/Element/Buttons/CostActionButtonWidget.h"
#include "UI/Element/Common/ResourceWidget.h"
#include "Manager/CloudEconomySubsystem.h"
#include "Manager/ResourceItemManager.h"
#include "UI/UIBase.h"
#include "Enum/WidgetType.h"
#include "Manager/CityAcquisitionManager.h"
#include "Manager/TableManagerSubsystem.h"
#include "Manager/UIManagerSubsystem.h"
#include "Table/CityCompanyData.h"
#include "Table/ResourceInfo.h"
#include "Enum/ResourceType.h"
#include "Global/GlobalUtilFunctions.h"
#include "Core/CGGameInstance.h"
#include "Player/MainMapPlayerController.h"
#include "Player/PlayerCamera.h"

// 유니티 빌드에서 다른 .cpp 의 익명 네임스페이스와 이름이 겹치지 않게 고유 이름을 쓴다
namespace CityCompanyManageUI
{
	// 막대 기하 = 시안(2560×1440) 값. WBP GaugeCanvas 가 같은 높이·폭으로 저작돼 있다
	constexpr float GaugeDesignWidth = 912.f;
	constexpr float TrackTop = 62.f;
	constexpr float TrackHeight = 72.f;
	constexpr float PillMinWidth = 72.f;      // 금고가 거의 비어도 알약 모양을 잃지 않는 최소 폭
	constexpr float GapOvershoot = 20.f;      // 손해 빗금이 본전선을 지나 끝나는 길이
	constexpr float BreakEvenTop = 44.f;
	constexpr float BreakEvenHeight = 108.f;
	constexpr float BreakEvenWidth = 8.f;
	constexpr float BreakEvenRim = 3.f;
	constexpr float LabelEdgeInset = 100.f;   // 본전 라벨이 막대 밖으로 나가지 않게 가운데를 이만큼 안쪽에 묶는다
	constexpr double LossScalePad = 1.04;     // 손해 결과면 본전선이 막대 끝에 붙지 않게 눈금 범위를 넓힌다
	constexpr float QuickFillDuration = 0.35f;

	FLinearColor Ink() { return FLinearColor(FColor(0x1E, 0x27, 0x33)); }
	FLinearColor Blue() { return FLinearColor(FColor(0x1F, 0x7F, 0xD0)); }
	FLinearColor Gold() { return FLinearColor(FColor(0xB8, 0x77, 0x0E)); }
	FLinearColor Red() { return FLinearColor(FColor(0xC2, 0x2B, 0x2E)); }
	FLinearColor LineDark() { return FLinearColor(FColor(0x23, 0x2C, 0x39)); }
	FLinearColor LineGold() { return FLinearColor(FColor(0xE2, 0xA2, 0x3A)); }

	void Show(UWidget* W, bool bVisible)
	{
		if (W)
		{
			W->SetVisibility(bVisible ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
		}
	}

	void Place(UWidget* W, float X, float Y, float Width, float Height)
	{
		if (UCanvasPanelSlot* CanvasSlot = W ? Cast<UCanvasPanelSlot>(W->Slot) : nullptr)
		{
			CanvasSlot->SetPosition(FVector2D(X, Y));
			CanvasSlot->SetSize(FVector2D(Width, Height));
		}
	}

	void SetInk(UTextBlock* Text, const FLinearColor& Color)
	{
		if (Text)
		{
			Text->SetColorAndOpacity(FSlateColor(Color));
		}
	}

	FText CompanyMoneyText(int64 Value)
	{
		return UGlobalUtilFunctions::AbbreviateNumber(Value);
	}

	// 공용 비용 버튼은 SetCost 마다 칩 숫자를 다크 HUD 기준 재화색으로 다시 칠한다 — 이 창의 흰 칩 위에선 안 읽혀 잉크로 덮는다(살 수 없음 빨강은 그대로 우선)
	void InkCostChip(UCostActionButtonWidget* Button)
	{
		if (UResourceWidget* Chip = Button ? Cast<UResourceWidget>(Button->GetWidgetFromName(TEXT("CostWidget"))) : nullptr)
		{
			Chip->SetAmountStyleOverride(LineDark(), FString());
		}
	}

	// 칩 글자를 감싼 맞춤 상자는 지난 프레임 칸 크기로 배율을 잡는다 — 금고 숫자를 따라 글자가 길어지는 순간 쪼그라들므로, 폭이 자유로운 이 칩은 맞춤을 끈다
	void DisableChipFitScale(UCostActionButtonWidget* Button)
	{
		UResourceWidget* Chip = Button ? Cast<UResourceWidget>(Button->GetWidgetFromName(TEXT("CostWidget"))) : nullptr;
		UWidget* AmountText = Chip ? Chip->GetWidgetFromName(TEXT("ResourceAmountText")) : nullptr;
		if (UScaleBox* FitBox = AmountText ? Cast<UScaleBox>(AmountText->GetParent()) : nullptr)
		{
			FitBox->SetStretch(EStretch::None);
		}
	}
}

void UCityCompanyManageWidget::NativeConstruct()
{
	Super::NativeConstruct();

	// 풀 재사용 인스턴스는 이전 세션의 CompanyKey 를 들고 들어온다 — 소유권은 매 세션 ConfigureForCompany 가 다시 준다
	bOwnsFocusTarget = false;

	if (Button_Demolish)
	{
		Button_Demolish->OnClicked().AddUObject(this, &UCityCompanyManageWidget::HandleDemolish);
		CityCompanyManageUI::DisableChipFitScale(Button_Demolish);
	}
	if (Button_SkipRecovery)
	{
		Button_SkipRecovery->OnClicked().AddUObject(this, &UCityCompanyManageWidget::HandleSkipRecovery);
	}
	if (UCloseButtonWidget* PanelCloseButton = PanelHeader ? PanelHeader->GetCloseButton() : nullptr)
	{
		PanelCloseButton->OnCloseClicked.AddDynamic(this, &UCityCompanyManageWidget::HandleCloseClicked);
	}
	if (BackgroundBtn)
	{
		BackgroundBtn->OnClicked.AddDynamic(this, &UCityCompanyManageWidget::HandleBackgroundClicked);
	}
	// 코인 컨테이너는 첫 연출 때 한 번 만들어 EffectCanvas 에 남는다 — 풀 재사용 세션은 NativeDestruct 가 푼 착지 바인딩을 여기서 다시 건다
	if (DripCoinFlyout)
	{
		DripCoinFlyout->OnStreamCoinArrived.BindUObject(this, &UCityCompanyManageWidget::HandleStreamCoinArrived);
	}

	if (UGameInstance* GI = GetGameInstance())
	{
		if (UCloudEconomySubsystem* Cloud = GI->GetSubsystem<UCloudEconomySubsystem>())
		{
			Cloud->OnEconomyReady.AddUObject(this, &UCityCompanyManageWidget::HandleEconomyReady);
		}
	}
}

void UCityCompanyManageWidget::HandleEconomyReady(bool bReady)
{
	// 잠긴 동안에도 [즉시 완료] 는 살려 둔다 — 조용히 죽은 버튼은 "보석이 사라졌다" 로 읽힌다.
	// 해제되면 서버값으로 정정된 보석 잔액으로 비용 배지를 다시 계산한다
	RefreshFromProgress();
}

void UCityCompanyManageWidget::NativeDestruct()
{
	if (Button_Demolish)
	{
		Button_Demolish->OnClicked().RemoveAll(this);
	}
	if (Button_SkipRecovery)
	{
		Button_SkipRecovery->OnClicked().RemoveAll(this);
	}
	if (UCloseButtonWidget* PanelCloseButton = PanelHeader ? PanelHeader->GetCloseButton() : nullptr)
	{
		PanelCloseButton->OnCloseClicked.RemoveAll(this);
	}
	if (BackgroundBtn)
	{
		BackgroundBtn->OnClicked.RemoveDynamic(this, &UCityCompanyManageWidget::HandleBackgroundClicked);
	}
	if (DripCoinFlyout)
	{
		DripCoinFlyout->OnStreamCoinArrived.Unbind();
	}
	if (UCityAcquisitionManager* AcqMgr = GetWorld() ? GetWorld()->GetSubsystem<UCityAcquisitionManager>() : nullptr)
	{
		AcqMgr->OnCompanyProgressChanged.RemoveAll(this);
	}
	if (UGameInstance* GI = GetGameInstance())
	{
		if (UCloudEconomySubsystem* Cloud = GI->GetSubsystem<UCloudEconomySubsystem>())
		{
			Cloud->OnEconomyReady.RemoveAll(this);
		}
	}
	Super::NativeDestruct();
}

void UCityCompanyManageWidget::NativeOnActivated()
{
	Super::NativeOnActivated();

	// 최초 진입 코치마크 — 등장 모션이 끝난 뒤 딤을 덮는다
	if (GetWorld())
	{
		GetWorld()->GetTimerManager().SetTimer(
			PanelIntroTimer, this, &UCityCompanyManageWidget::TryPlayPanelIntro, 0.5f, false);
	}

	if (UCGGameInstance* GI = Cast<UCGGameInstance>(GetGameInstance()))
	{
		if (AMainMapPlayerController* PC = Cast<AMainMapPlayerController>(GI->GetCurrentPlayerController()))
		{
			PC->GoToUIMode();

			// 비활성화 때 해제한 가림 고스트를 복귀 시 되살린다 — 카메라는 건드리지 않는다(프레이밍은 이미 맞다)
			if (bOwnsFocusTarget)
			{
				UCityAcquisitionManager* AcqMgr = GetWorld() ? GetWorld()->GetSubsystem<UCityAcquisitionManager>() : nullptr;
				APlayerCamera* Camera = Cast<APlayerCamera>(PC->GetPawn());
				if (AcqMgr && Camera)
				{
					Camera->RestoreFocusTarget(AcqMgr->GetCompanyActor(CompanyKey));
				}
			}
		}
	}
}

void UCityCompanyManageWidget::TryPlayPanelIntro()
{
	// 타이머 대기 중 창이 닫혔을 수 있다
	if (!IsActivated())
	{
		return;
	}
	UPanelIntroSubsystem* IntroMgr = GetGameInstance()
		? GetGameInstance()->GetSubsystem<UPanelIntroSubsystem>() : nullptr;
	if (!IntroMgr)
	{
		return;
	}
	// 함수 지역 static 이라 유니티 빌드 셰도잉이 없다
	static const FName IntroKey(TEXT("CityCompanyManage"));
	PanelIntroOverlay = IntroMgr->PlayIntro(this, IntroKey, /*bIgnoreSeen=*/false);
	if (UPanelIntroOverlayWidget* Overlay = PanelIntroOverlay.Get())
	{
		Overlay->OnIntroFinished.AddUObject(this, &UCityCompanyManageWidget::HandlePanelIntroFinished);
	}
}

void UCityCompanyManageWidget::HandlePanelIntroFinished()
{
	PanelIntroOverlay.Reset();
}

void UCityCompanyManageWidget::NativeOnDeactivated()
{
	if (UCGGameInstance* GI = Cast<UCGGameInstance>(GetGameInstance()))
	{
		if (AMainMapPlayerController* PC = Cast<AMainMapPlayerController>(GI->GetCurrentPlayerController()))
		{
			// 가림 고스트 해제 — 모드 복원과 쌍 (복귀는 NativeOnActivated 가 재등록)
			if (APlayerCamera* Camera = Cast<APlayerCamera>(PC->GetPawn()))
			{
				Camera->ClearFocusTarget();
			}

			if (PC->GetCurrentInputMode() == EInputMode::UI)
			{
				PC->GoToNormalMode();
			}
		}
	}
	Super::NativeOnDeactivated();

	// 인트로는 뷰포트 오버레이라 스택이 안 거둬간다 — RemoveFromParent → NativeDestruct 가 복구 신호를 쏜다
	if (GetWorld())
	{
		GetWorld()->GetTimerManager().ClearTimer(PanelIntroTimer);
	}
	if (UPanelIntroOverlayWidget* Intro = PanelIntroOverlay.Get())
	{
		Intro->RemoveFromParent();
	}
	PanelIntroOverlay.Reset();
}

UWidget* UCityCompanyManageWidget::GetDemolishButtonWidget() const
{
	return Button_Demolish;
}

UWidget* UCityCompanyManageWidget::GetSkipRecoveryButtonWidget() const
{
	return Button_SkipRecovery;
}

UWidget* UCityCompanyManageWidget::GetSkipConfirmButtonWidget() const
{
	return GetPendingConfirmButton(/*bWantSkip=*/true);
}

UWidget* UCityCompanyManageWidget::GetDemolishConfirmButtonWidget() const
{
	return GetPendingConfirmButton(/*bWantSkip=*/false);
}

UWidget* UCityCompanyManageWidget::GetPendingConfirmButton(bool bWantSkip) const
{
	const UConfirmCancelWidget* Confirm = PendingConfirm.Get();
	// 프롬프트 풀이 같은 인스턴스를 다른 소비자에게 넘겼으면 바인딩이 Clear 돼 이 패널 것이 아니다
	if (!Confirm || !Confirm->IsActivated() || bPendingConfirmIsSkip != bWantSkip || !Confirm->OnConfirm.IsBoundToObject(this))
	{
		return nullptr;
	}
	return Confirm->GetConfirmButtonWidget();
}

void UCityCompanyManageWidget::ConfigureForCompany(int32 InKey)
{
	CompanyKey = InKey;

	UCGGameInstance* GI = Cast<UCGGameInstance>(GetGameInstance());
	if (!GI) { return; }

	UTableManagerSubsystem* TableMgr = GI->GetSubsystem<UTableManagerSubsystem>();
	UCityAcquisitionManager* AcqMgr = GetWorld() ? GetWorld()->GetSubsystem<UCityAcquisitionManager>() : nullptr;
	if (!TableMgr || !AcqMgr) { return; }

	// 진행도 유효성 1차 검사 — Milking/Depleted 가 아니면 열 이유 없음
	int64 Cost = 0, Earned = 0, Remaining = 0;
	bool bDepleted = false;
	if (!AcqMgr->GetCompanyProgress(InKey, Cost, Earned, Remaining, bDepleted))
	{
		DeactivateWidget();
		return;
	}

	// 여는 쪽(OpenManagePanel)이 이 회사로 카메라 포커스를 걸어 둔다 — 이후 복귀 시 되살릴 대상이 확정되는 지점
	bOwnsFocusTarget = true;

	// 오픈 시점 Earned 를 델타 기준점으로 — 첫 프레임에 코인이 쏟아지지 않게
	LastEarnedForFx = Earned;

	// 풀 재사용 인스턴스는 이전 회사의 펀치 상태를 들고 들어온다
	EarnedPunch = FScalePunchAnimation();
	if (Text_Earned)
	{
		Text_Earned->SetRenderScale(FVector2D(1.f, 1.f));
	}

	// 정적 정보(회사명/아이콘)는 변하지 않으므로 여기서 1회만 채움
	FCityCompanyData D;
	const bool bHasData = TableMgr->GetCityCompanyData(InKey, D);

	if (Text_CompanyName)
	{
		Text_CompanyName->SetText(bHasData ? FText::FromString(D.GetDisplayName()) : FText::GetEmpty());
	}

	// 로고 아이콘 (없으면 Collapsed — 자리 유지 안 함). 앞 회사가 접어 둔 표시를 되살리는 것까지가 이 회사의 몫
	if (Image_CompanyIcon)
	{
		UTexture2D* IconTex = (bHasData && !D.CompanyIcon.IsNull()) ? D.CompanyIcon.LoadSynchronous() : nullptr;
		FLinearColor IconTint = FLinearColor::White;
		FCityCompanyIndustryLook IndustryLook;
		// 로고가 없는 회사(그룹 등)는 업종 글리프를 업종색으로 대신 보인다 ― 인수 창과 같은 규칙
		if (!IsValid(IconTex) && bHasData && TableMgr->GetCityCompanyIndustryLook(D, IndustryLook) && !IndustryLook.Glyph.IsNull())
		{
			IconTex = IndustryLook.Glyph.LoadSynchronous();
			IconTint = IndustryLook.Accent;
		}
		if (IsValid(IconTex))
		{
			Image_CompanyIcon->SetBrushFromTexture(IconTex);
			Image_CompanyIcon->SetColorAndOpacity(IconTint);
			Image_CompanyIcon->SetVisibility(ESlateVisibility::HitTestInvisible);
		}
		else
		{
			Image_CompanyIcon->SetVisibility(ESlateVisibility::Collapsed);
		}
	}

	DemolishChipLabel.Reset();
	RefreshFromProgress();
	// 오픈 시엔 0→현재로 차오르지 않게 즉시 스냅 — 고갈로 열리면 처음부터 가득이라 「회수 완료」와 덜 찬 막대가 같이 보이지 않는다
	bQuickFill = false;
	DisplayedPct = TargetPct;
	ApplyDisplay(DisplayedPct);

	// 매니저 진행도 이벤트 구독 — 1초 드립/고갈 전환 시 푸시. 재사용 위젯 대비 중복 구독 가드.
	AcqMgr->OnCompanyProgressChanged.RemoveAll(this);
	AcqMgr->OnCompanyProgressChanged.AddUObject(this, &UCityCompanyManageWidget::HandleProgressChanged);
}

void UCityCompanyManageWidget::RefreshFromProgress()
{
	using namespace CityCompanyManageUI;

	UCityAcquisitionManager* AcqMgr = GetWorld() ? GetWorld()->GetSubsystem<UCityAcquisitionManager>() : nullptr;
	if (!AcqMgr) { return; }

	int64 Cost = 0, Earned = 0, Remaining = 0;
	bool bDepleted = false;
	if (!AcqMgr->GetCompanyProgress(CompanyKey, Cost, Earned, Remaining, bDepleted)) { return; }

	const bool bWasDepleted = bDepletedCached;
	CachedCost = Cost;
	CachedTotal = Earned + Remaining;
	TargetPct = bDepleted ? 1.f
		: ((CachedTotal > 0) ? FMath::Clamp((float)((double)Earned / (double)CachedTotal), 0.f, 1.f) : 0.f);
	bDepletedCached = bDepleted;

	// 즉시 완료·마지막 드립으로 고갈되는 순간 — 상태 글자는 바로 바뀌므로 막대도 짧게 따라붙는다
	if (bDepleted && !bWasDepleted && DisplayedPct < TargetPct)
	{
		bQuickFill = true;
		QuickFillFrom = DisplayedPct;
		QuickFillElapsed = 0.f;
	}

	int64 Chunk = 0;
	float SecondsPerDrip = 0.f;
	AcqMgr->GetDripInfo(CompanyKey, Chunk, ExpectedPerSec, SecondsPerDrip);
	// 티어가 오르면 드립이 드물어 「초당」이 0으로 반올림된다 — 단위는 표준 포매터가 고른다
	CachedRateText = UGlobalUtilFunctions::FormatRatePerBestUnit(ExpectedPerSec, SecondsPerDrip);

	const bool bProfit = CachedTotal >= CachedCost;

	// 회사 줄 상태 — 색과 글자가 함께 바뀐다
	if (Text_StateTag)
	{
		Text_StateTag->SetText(bDepleted
			? NSLOCTEXT("CityAcq", "StateDone", "회수 완료")
			: NSLOCTEXT("CityAcq", "StateMilking", "회수 중"));
		SetInk(Text_StateTag, bDepleted ? Gold() : Blue());
	}
	if (Text_DripRate)
	{
		Text_DripRate->SetText(FText::FromString(CachedRateText));
		Show(Text_DripRate, !bDepleted);
	}

	if (Text_PotTotal)
	{
		Text_PotTotal->SetText(FText::Format(NSLOCTEXT("CityAcq", "PotTotal", "다 받으면 {0}"), CompanyMoneyText(CachedTotal)));
	}

	// 요약 3칸 — 회수 중 3칸(남은 돈)은 금고와 함께 흘러야 해서 ApplyDisplay 가 채운다
	if (Text_Cost)
	{
		Text_Cost->SetText(CompanyMoneyText(Cost));
	}
	if (Text_SumLabel2)
	{
		Text_SumLabel2->SetText(bDepleted
			? NSLOCTEXT("CityAcq", "SumTotal", "받을 돈")
			: NSLOCTEXT("CityAcq", "SumRate", "모이는 속도"));
	}
	if (Text_SumValue2)
	{
		Text_SumValue2->SetText(bDepleted ? CompanyMoneyText(CachedTotal) : FText::FromString(CachedRateText));
	}
	if (Text_SumLabel3)
	{
		Text_SumLabel3->SetText(!bDepleted ? NSLOCTEXT("CityAcq", "SumLeft", "아직 남은 돈")
			: (bProfit ? NSLOCTEXT("CityAcq", "SumProfit", "이익") : NSLOCTEXT("CityAcq", "SumLoss", "손해")));
	}
	if (Text_Remaining)
	{
		if (bDepleted)
		{
			// NEXON 에 U+2212 글리프가 없어 손해 부호는 ASCII 하이픈
			const int64 Diff = CachedTotal - CachedCost;
			Text_Remaining->SetText(FText::Format(NSLOCTEXT("CityAcq", "SumDiff", "{0}{1}"),
				FText::FromString(bProfit ? TEXT("+") : TEXT("-")), CompanyMoneyText(FMath::Abs(Diff))));
			SetInk(Text_Remaining, bProfit ? Gold() : Red());
		}
		else
		{
			SetInk(Text_Remaining, Ink());
		}
	}

	// 돈 받는 방법 — 2번 줄은 굵은 구간을 따로 조판한다
	if (Text_How1)
	{
		Text_How1->SetText(bDepleted
			? NSLOCTEXT("CityAcq", "HowDone1", "돈이 다 모였습니다.")
			: NSLOCTEXT("CityAcq", "HowMilking1", "시간이 지나면 금고에 돈이 쌓입니다."));
	}
	if (Text_How2Lead && Text_How2Bold && Text_How2Tail)
	{
		if (bDepleted)
		{
			// 조사(을/를)는 금액 끝 글자가 정한다 — 붙인 결과에서 금액 뒤만 떼어 꼬리에 싣는다
			const FString Amount = CompanyMoneyText(CachedTotal).ToString();
			const FString WithParticle = FText::Format(NSLOCTEXT("CityAcq", "HowParticle", "{0}|hpp(을,를)"), CompanyMoneyText(CachedTotal)).ToString();
			Text_How2Lead->SetText(NSLOCTEXT("CityAcq", "HowDone2Lead", "철거하면"));
			Text_How2Bold->SetText(FText::FromString(TEXT(" ") + Amount));
			Text_How2Tail->SetText(FText::FromString(WithParticle.RightChop(Amount.Len()) + TEXT(" 받고 땅이 비워집니다.")));
		}
		else
		{
			Text_How2Lead->SetText(NSLOCTEXT("CityAcq", "HowMilking2Lead", "철거할 때 금고의 돈을"));
			Text_How2Bold->SetText(NSLOCTEXT("CityAcq", "HowMilking2Bold", " 한 번에"));
			Text_How2Tail->SetText(NSLOCTEXT("CityAcq", "HowMilking2Tail", " 받습니다."));
		}
	}

	// 철거 = 금고 수령(캐시아웃)이라 언제든 누를 수 있다. 회수 중이면 HandleDemolish 가 확인 모달로 한 번 막는다.
	// 칩은 받는 금액이라 비용 게이트를 끈다(SetEnabled(true)·bCheckAfford=false). 칩 글자는 금고 숫자와 같은 표시값이라 ApplyDisplay 가 싣는다
	if (Button_Demolish)
	{
		Button_Demolish->SetButtonText(bDepleted
			? NSLOCTEXT("CityAcq", "DemolishDone", "받고 철거")
			: NSLOCTEXT("CityAcq", "DemolishNow", "지금 받고 철거"));
		ApplyDemolishStyle(bDepleted);
		Button_Demolish->SetEnabled(true);
		Button_Demolish->SetCost(Earned, EResourceType::Money, /*bCheckAfford=*/false);
		InkCostChip(Button_Demolish);
	}

	// [보석] 즉시 완료 — 회수가 남아 있을 때만 살 게 있다. 고갈이면 접는다.
	// 가격 표시·afford 체크·부족 안내는 전부 UCostActionButtonWidget 이 한다(SetCost 한 줄).
	if (Button_SkipRecovery)
	{
		Button_SkipRecovery->SetVisibility(bDepleted ? ESlateVisibility::Collapsed : ESlateVisibility::Visible);
		if (!bDepleted)
		{
			Button_SkipRecovery->SetCost(AcqMgr->GetSkipDiamondCost(CompanyKey), EResourceType::Diamond);
			InkCostChip(Button_SkipRecovery);
		}
	}
}

void UCityCompanyManageWidget::ApplyDemolishStyle(bool bDepleted)
{
	const TSubclassOf<UCommonButtonStyle> Style = bDepleted ? DemolishStyleDepleted : DemolishStyleMilking;
	if (!Button_Demolish || !Style)
	{
		return;
	}
	// 부품은 PreConstruct 에서만 판색을 입힌다 — 상태로 바뀌는 판색은 안쪽 버튼에 직접 걸고, 재구성 때를 위해 값도 남긴다
	Button_Demolish->ButtonStyleClass = Style;
	if (UCommonButtonBase* InnerButton = Cast<UCommonButtonBase>(Button_Demolish->GetWidgetFromName(TEXT("Btn"))))
	{
		InnerButton->SetStyle(Style);
	}

	// 회색 판은 흰 글자, 밝은 초록 판은 흰 글자가 안 읽혀 부품 기본 잉크(#293D35)로
	const FLinearColor LabelColor = bDepleted ? FLinearColor(FColor(0x29, 0x3D, 0x35)) : FLinearColor::White;
	Button_Demolish->BtnTextColor = FSlateColor(LabelColor);
	if (UTextBlock* Label = Cast<UTextBlock>(Button_Demolish->GetWidgetFromName(TEXT("BtnText"))))
	{
		Label->SetColorAndOpacity(FSlateColor(LabelColor));
	}
}

void UCityCompanyManageWidget::ApplyDisplay(float Pct)
{
	using namespace CityCompanyManageUI;

	// 금고 금액 / 남은 돈은 DisplayedPct × 총액으로 역산 — 막대와 함께 부드럽게 흐름
	const int64 Pot = (int64)FMath::RoundToDouble((double)Pct * (double)CachedTotal);
	const int64 Left = FMath::Max((int64)0, CachedTotal - Pot);
	const bool bProfit = CachedTotal >= CachedCost;

	const FText PotText = CompanyMoneyText(Pot);
	if (Text_Earned)
	{
		Text_Earned->SetText(PotText);
		SetInk(Text_Earned, (bDepletedCached && bProfit) ? Gold() : Ink());
	}

	// 철거 칩 = 금고 숫자와 같은 값·같은 내림 표기. 칩은 문구 교체 때 슬롯을 다시 잡으므로 글자가 바뀔 때만 싣는다
	if (Button_Demolish)
	{
		const FString& PotString = PotText.ToString();
		if (!PotString.Equals(DemolishChipLabel, ESearchCase::CaseSensitive))
		{
			DemolishChipLabel = PotString;
			Button_Demolish->SetCostLabel(PotText);
		}
	}

	ApplyGauge((double)Pot);

	if (Text_BreakEvenNote)
	{
		if (bDepletedCached)
		{
			const int64 Diff = CachedTotal - CachedCost;
			Text_BreakEvenNote->SetText(Diff >= 0
				? FText::Format(NSLOCTEXT("CityAcq", "VerdictProfit", "본전보다 {0} 더 벌었습니다"), CompanyMoneyText(Diff))
				: FText::Format(NSLOCTEXT("CityAcq", "VerdictLoss", "본전보다 {0} 적게 받았습니다"), CompanyMoneyText(-Diff)));
			SetInk(Text_BreakEvenNote, Diff >= 0 ? Gold() : Red());
		}
		else
		{
			const int64 Need = CachedCost - Pot;
			if (Need > 0)
			{
				const bool bFallsShort = CachedTotal < CachedCost && Pot >= CachedTotal;
				Text_BreakEvenNote->SetText(bFallsShort
					? NSLOCTEXT("CityAcq", "NoteShort", "본전에 못 미칩니다")
					: FText::Format(NSLOCTEXT("CityAcq", "NoteNeed", "본전까지 {0} 남음"), CompanyMoneyText(Need)));
				SetInk(Text_BreakEvenNote, Blue());
			}
			else
			{
				Text_BreakEvenNote->SetText(FText::Format(NSLOCTEXT("CityAcq", "NoteOver", "본전보다 {0} 더"), CompanyMoneyText(-Need)));
				SetInk(Text_BreakEvenNote, Gold());
			}
		}
	}

	// 다 모이기까지 = 남은 돈 ÷ 초당 기대 드립 (올림 — 남았는데 「0초」로 보이지 않게). 고갈이면 오른쪽을 비운다
	const bool bShowEta = !bDepletedCached && ExpectedPerSec > 0;
	Show(EtaRow ? static_cast<UWidget*>(EtaRow) : static_cast<UWidget*>(Text_Eta), bShowEta);
	if (Text_Eta && bShowEta)
	{
		const int64 EtaSec = (Left + ExpectedPerSec - 1) / ExpectedPerSec;
		Text_Eta->SetText(FText::Format(NSLOCTEXT("CityAcq", "EtaFill", "다 모이기까지 {0}"),
			UGlobalUtilFunctions::FormatDurationKorean((double)EtaSec)));
	}

	if (Text_Remaining && !bDepletedCached)
	{
		Text_Remaining->SetText(CompanyMoneyText(Left));
	}
}

void UCityCompanyManageWidget::ApplyGauge(double Pot)
{
	using namespace CityCompanyManageUI;
	if (!GaugeCanvas)
	{
		return;
	}

	// 첫 프레임엔 지오메트리가 없다 — WBP 가 같은 폭으로 저작돼 있어 시안 폭으로 대신한다
	float Width = GaugeCanvas->GetCachedGeometry().GetLocalSize().X;
	if (Width < 1.f)
	{
		Width = GaugeDesignWidth;
	}

	const double Total = (double)CachedTotal;
	const double Cost = (double)CachedCost;
	const bool bLossResult = Total < Cost;
	const double Range = FMath::Max(Total, Cost) * (bLossResult ? LossScalePad : 1.0);
	auto ToX = [Range, Width](double V)
	{
		return Range > 0.0 ? (float)(FMath::Clamp(V / Range, 0.0, 1.0) * (double)Width) : 0.f;
	};
	const float XCost = ToX(Cost);
	const float XTotal = ToX(Total);
	const float XPot = ToX(Pot);

	const bool bHasTrack = XTotal > 0.f;
	for (UWidget* TrackPart : { static_cast<UWidget*>(GaugeTrack), static_cast<UWidget*>(GaugeTrackShade), static_cast<UWidget*>(GaugeTickRow) })
	{
		Show(TrackPart, bHasTrack);
		Place(TrackPart, 0.f, TrackTop, XTotal, TrackHeight);
	}

	Show(GaugeGap, bLossResult);
	if (bLossResult)
	{
		Place(GaugeGap, XTotal, TrackTop, XCost - XTotal + GapOvershoot, TrackHeight);
	}

	// 본전 전 = 파랑 알약 하나 / 본전 넘음 = 금색 알약 위에 본전까지만 왼쪽이 둥근 파랑 — 색 경계가 본전선 아래에 숨는다
	const bool bHasFill = Pot > 0.0;
	const bool bPastCost = bHasFill && Pot > Cost && XPot > XCost;
	const float FillWidth = FMath::Max(XPot, PillMinWidth);
	Show(GaugeFillBlue, bHasFill && !bPastCost);
	Show(GaugeFillGold, bPastCost);
	Show(GaugeFillBlueLeft, bPastCost && XCost > 0.f);
	Show(GaugeFillGloss, bHasFill);
	Place(GaugeFillBlue, 0.f, TrackTop, FillWidth, TrackHeight);
	Place(GaugeFillGold, 0.f, TrackTop, FillWidth, TrackHeight);
	Place(GaugeFillBlueLeft, 0.f, TrackTop, XCost, TrackHeight);
	Place(GaugeFillGloss, 0.f, TrackTop, FillWidth, TrackHeight);

	const bool bReached = Pot >= Cost;
	const float LineCenter = FMath::Min(XCost, Width - BreakEvenWidth * 0.5f);
	Place(GaugeBreakEvenRim, LineCenter - BreakEvenWidth * 0.5f - BreakEvenRim, BreakEvenTop - BreakEvenRim,
		BreakEvenWidth + BreakEvenRim * 2.f, BreakEvenHeight + BreakEvenRim * 2.f);
	Place(GaugeBreakEven, LineCenter - BreakEvenWidth * 0.5f, BreakEvenTop, BreakEvenWidth, BreakEvenHeight);
	if (GaugeBreakEven)
	{
		GaugeBreakEven->SetColorAndOpacity(bReached ? LineGold() : LineDark());
	}

	if (Text_BreakEven)
	{
		Text_BreakEven->SetText(bReached
			? NSLOCTEXT("CityAcq", "BreakEvenPassed", "본전 돌파")
			: FText::Format(NSLOCTEXT("CityAcq", "BreakEvenAt", "본전 {0}"), CompanyMoneyText(CachedCost)));
		SetInk(Text_BreakEven, bReached ? Gold() : LineDark());
		// 라벨은 자동 크기 + 가운데 정렬 앵커라 위치만 옮긴다
		if (UCanvasPanelSlot* LabelSlot = Cast<UCanvasPanelSlot>(Text_BreakEven->Slot))
		{
			const float LabelX = Width > LabelEdgeInset * 2.f
				? FMath::Clamp(XCost, LabelEdgeInset, Width - LabelEdgeInset) : Width * 0.5f;
			LabelSlot->SetPosition(FVector2D(LabelX, 0.f));
		}
	}
}

void UCityCompanyManageWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);

	if (bQuickFill)
	{
		QuickFillElapsed += InDeltaTime;
		const float Alpha = FMath::Clamp(QuickFillElapsed / CityCompanyManageUI::QuickFillDuration, 0.f, 1.f);
		DisplayedPct = FMath::Lerp(QuickFillFrom, TargetPct, 1.f - FMath::Pow(1.f - Alpha, 3.f));
		if (Alpha >= 1.f)
		{
			bQuickFill = false;
			DisplayedPct = TargetPct;
		}
		ApplyDisplay(DisplayedPct);
	}
	// 1초 드립마다 점프하는 TargetPct 를 매 프레임 부드럽게 따라가 금고·막대가 차오르는 느낌
	else if (!FMath::IsNearlyEqual(DisplayedPct, TargetPct, 0.0005f))
	{
		DisplayedPct = FMath::FInterpTo(DisplayedPct, TargetPct, InDeltaTime, 2.0f);
		if (FMath::IsNearlyEqual(DisplayedPct, TargetPct, 0.0005f)) { DisplayedPct = TargetPct; }
		ApplyDisplay(DisplayedPct);
	}

	// 코인 착지 펀치 — 금고 금액 스케일 (종료 시 원복)
	if (EarnedPunch.IsPlaying() && Text_Earned)
	{
		const float S = EarnedPunch.Tick(InDeltaTime);
		Text_Earned->SetRenderScale(FVector2D(S, S));
		if (!EarnedPunch.IsPlaying())
		{
			Text_Earned->SetRenderScale(FVector2D(1.f, 1.f));
		}
	}
}

void UCityCompanyManageWidget::HandleProgressChanged(int32 ChangedKey)
{
	if (ChangedKey != CompanyKey) { return; }

	// Earned 증가분만큼 코인 연출 (고갈 전환 브로드캐스트는 델타 0 → 코인 없음)
	if (UCityAcquisitionManager* AcqMgr = GetWorld() ? GetWorld()->GetSubsystem<UCityAcquisitionManager>() : nullptr)
	{
		int64 Cost = 0, Earned = 0, Remaining = 0;
		bool bDepleted = false;
		if (AcqMgr->GetCompanyProgress(CompanyKey, Cost, Earned, Remaining, bDepleted))
		{
			const int64 Delta = Earned - LastEarnedForFx;
			if (Delta > 0)
			{
				SpawnDripCoinFx();
			}
			LastEarnedForFx = Earned;
		}
	}

	RefreshFromProgress();
}

void UCityCompanyManageWidget::SpawnDripCoinFx()
{
	if (!EffectCanvas || !LogoOverlay || !Text_Earned) { return; }

	// 상주 컨테이너 1회 생성 — AddToViewport 금지(팝업 위 그려짐), EffectCanvas 풀스트레치 자식
	if (!DripCoinFlyout)
	{
		DripCoinFlyout = CreateWidget<UCoinFlyoutContainerWidget>(this);
		if (!DripCoinFlyout) { return; }
		DripCoinFlyout->StreamCoinDrawSize = 64.f;   // 패널 위 드립은 HUD 기본(44)보다 크게
		DripCoinFlyout->SetVisibility(ESlateVisibility::HitTestInvisible);
		if (UCanvasPanelSlot* FxSlot = EffectCanvas->AddChildToCanvas(DripCoinFlyout))
		{
			FxSlot->SetAnchors(FAnchors(0.f, 0.f, 1.f, 1.f));
			FxSlot->SetOffsets(FMargin(0.f));
		}
		DripCoinFlyout->OnStreamCoinArrived.BindUObject(this, &UCityCompanyManageWidget::HandleStreamCoinArrived);
	}

	// Money 아이콘 텍스처 1회 로드 캐시 (OfficeLayer CachedCoinTexture 패턴)
	if (!CachedCoinTexture)
	{
		if (UGameInstance* GI = GetGameInstance())
		{
			if (UTableManagerSubsystem* TM = GI->GetSubsystem<UTableManagerSubsystem>())
			{
				bool bOk = false;
				const FResourceInfo Info = TM->GetResourceInfo(EResourceType::Money, bOk);
				if (bOk && !Info.Icon.IsNull())
				{
					CachedCoinTexture = Info.Icon.LoadSynchronous();
				}
			}
		}
	}

	// 로고 중심 → 금고 금액 숫자 중심 (Absolute 좌표 — 로컬 변환은 CoinFlyout 내부 담당)
	const FGeometry& LogoGeo = LogoOverlay->GetCachedGeometry();
	const FGeometry& PotGeo = Text_Earned->GetCachedGeometry();
	const FVector2D StartAbs = LogoGeo.LocalToAbsolute(LogoGeo.GetLocalSize() * 0.5f);
	const FVector2D TargetAbs = PotGeo.LocalToAbsolute(PotGeo.GetLocalSize() * 0.5f);
	DripCoinFlyout->SpawnStreamCoin(StartAbs, TargetAbs, CachedCoinTexture);
}

void UCityCompanyManageWidget::HandleStreamCoinArrived()
{
	// 코인은 금고 숫자에만 착지한다 — 돈은 철거 때 한 번에 지갑으로 가므로 머니바는 건드리지 않는다.
	// 원 크기보다 커지면 큰 숫자가 래스터째 번진다 — 살짝 눌렸다 돌아오는 쪽으로만
	if (Text_Earned)
	{
		EarnedPunch.Start(0.94f, 0.3f);
	}
}

void UCityCompanyManageWidget::HandleDemolish()
{
	UCityAcquisitionManager* AcqMgr = GetWorld() ? GetWorld()->GetSubsystem<UCityAcquisitionManager>() : nullptr;
	if (!AcqMgr) { return; }

	const EAcqState CurState = AcqMgr->GetState(CompanyKey);

	// 회수가 끝났으면(Depleted) 포기할 게 없다 — 되물을 이유도 없다
	if (CurState == EAcqState::Depleted)
	{
		AcqMgr->Demolish(CompanyKey);
		DeactivateWidget();
		return;
	}

	// 회수 중 철거는 되돌릴 수 없고 남은 회수를 버린다 — 한 번 되묻는다
	if (CurState == EAcqState::Milking)
	{
		ShowDemolishConfirm();
	}
}

void UCityCompanyManageWidget::ShowDemolishConfirm()
{
	UGameInstance* GI = GetGameInstance();
	UUIManagerSubsystem* UIMgr = GI ? GI->GetSubsystem<UUIManagerSubsystem>() : nullptr;
	UTableManagerSubsystem* TableMgr = GI ? GI->GetSubsystem<UTableManagerSubsystem>() : nullptr;
	UCityAcquisitionManager* AcqMgr = GetWorld() ? GetWorld()->GetSubsystem<UCityAcquisitionManager>() : nullptr;
	if (!UIMgr || !UIMgr->GetUIBase() || !TableMgr || !AcqMgr) { return; }

	TSubclassOf<UUserWidget> Cls = TableMgr->GetWidgetClass(EWidgetType::ConfirmCancel);
	if (!Cls) { return; }

	UConfirmCancelWidget* Confirm = Cast<UConfirmCancelWidget>(UIMgr->GetUIBase()->PushPromptClass(Cls.Get()));
	if (!Confirm) { return; }

	// 프롬프트 스택은 위젯 풀 재사용 — 이전 소비자의 잔류 바인딩을 지우지 않으면 확인 1회에 핸들러가 N번 돈다.
	// ⚠ 버튼 표시 상태도 잔류한다: SetConfirmOnly/SetCancelOnly 는 버튼 Visibility 를 영구히 바꾸므로
	//    앞선 소비자가 켜 뒀으면 이 모달에 취소 버튼이 없는 채로 뜬다. 소유 시점에 명시적으로 되돌린다.
	Confirm->OnConfirm.Clear();
	Confirm->OnCancel.Clear();
	Confirm->SetConfirmOnly(false);
	Confirm->SetCancelOnly(false);

	// 잔여 회수액(RRemaining)은 비공개다 — "얼마가 사라지는지" 는 말하지 않고 "사라진다" 까지만.
	const int64 Pot = AcqMgr->GetPotAmount(CompanyKey);
	Confirm->SetTitle(NSLOCTEXT("CityAcq", "DemolishTitle", "철거"));
	Confirm->SetMessage(Pot > 0
		? FText::Format(NSLOCTEXT("CityAcq", "DemolishMsg", "지금 철거하면 {0}|hpp(을,를) 받고 남은 회수는 사라집니다."),
			UGlobalUtilFunctions::AbbreviateNumber(Pot))
		: NSLOCTEXT("CityAcq", "DemolishMsgEmpty", "아직 회수된 금액이 없습니다. 지금 철거하면 아무것도 받지 못합니다."));
	Confirm->SetConfirmButtonText(NSLOCTEXT("CityAcq", "DemolishConfirm", "철거"));
	Confirm->SetCancelButtonText(NSLOCTEXT("CityAcq", "DemolishCancel", "취소"));

	Confirm->OnConfirm.AddUObject(this, &UCityCompanyManageWidget::HandleDemolishConfirmed);
	PendingConfirm = Confirm;
	bPendingConfirmIsSkip = false;
}

void UCityCompanyManageWidget::HandleSkipRecovery()
{
	UGameInstance* GI = GetGameInstance();
	UUIManagerSubsystem* UIMgr = GI ? GI->GetSubsystem<UUIManagerSubsystem>() : nullptr;
	UTableManagerSubsystem* TableMgr = GI ? GI->GetSubsystem<UTableManagerSubsystem>() : nullptr;
	UCityAcquisitionManager* AcqMgr = GetWorld() ? GetWorld()->GetSubsystem<UCityAcquisitionManager>() : nullptr;
	if (!UIMgr || !UIMgr->GetUIBase() || !TableMgr || !AcqMgr) { return; }
	if (AcqMgr->GetState(CompanyKey) != EAcqState::Milking) { return; }

	// 보석 부족은 버튼이 먼저 삼키고 부족액 토스트까지 띄운다(UCostActionButtonWidget::ShouldRejectInput).
	// 여기 도달했다는 건 통과했다는 뜻이라, 방어만 하고 알림은 중복 발행하지 않는다.
	const int32 Cost = AcqMgr->GetSkipDiamondCost(CompanyKey);
	UResourceItemManager* ResMgr = GI->GetSubsystem<UResourceItemManager>();
	if (ResMgr && !ResMgr->HasResource(EResourceType::Diamond, Cost)) { return; }

	TSubclassOf<UUserWidget> Cls = TableMgr->GetWidgetClass(EWidgetType::ConfirmCancel);
	if (!Cls) { return; }
	UConfirmCancelWidget* Confirm = Cast<UConfirmCancelWidget>(UIMgr->GetUIBase()->PushPromptClass(Cls.Get()));
	if (!Confirm) { return; }

	// 풀 재사용 리셋 — 바인딩뿐 아니라 버튼 표시 상태(SetConfirmOnly/SetCancelOnly)도 잔류한다
	Confirm->OnConfirm.Clear();
	Confirm->OnCancel.Clear();
	Confirm->SetConfirmOnly(false);
	Confirm->SetCancelOnly(false);

	// 한 줄로 끝낸다 — 파는 것이 시간뿐이라 되물을 위험 자체가 없다.
	Confirm->SetTitle(NSLOCTEXT("CityAcq", "SkipTitle", "즉시 완료"));
	Confirm->SetMessage(FText::Format(
		NSLOCTEXT("CityAcq", "SkipMsg", "다이아 {0}개로 남은 회수를 바로 끝냅니다."),
		FText::AsNumber(Cost)));
	Confirm->SetConfirmButtonText(NSLOCTEXT("CityAcq", "SkipConfirm", "즉시 완료"));
	Confirm->SetCancelButtonText(NSLOCTEXT("CityAcq", "SkipCancel", "취소"));

	Confirm->OnConfirm.AddUObject(this, &UCityCompanyManageWidget::HandleSkipConfirmed);
	PendingConfirm = Confirm;
	bPendingConfirmIsSkip = true;
}

void UCityCompanyManageWidget::HandleSkipConfirmed()
{
	UCityAcquisitionManager* AcqMgr = GetWorld() ? GetWorld()->GetSubsystem<UCityAcquisitionManager>() : nullptr;
	if (!AcqMgr) { return; }

	// 확인~클릭 사이 상태/잔액 변동은 매니저가 다시 검사한다. 차감은 서버가 하고 압축은 성공 응답 뒤다.
	// 실패 원인은 코드로 갈린다 — "즉시 완료할 수 없습니다" 가 서버·네트워크 실패까지 덮지 않게(1-B-4c)
	const int32 SkipCost = AcqMgr->GetSkipDiamondCost(CompanyKey);
	AcqMgr->RequestSkipRecovery(CompanyKey,
		FOnCloudEconomyOpDone::CreateWeakLambda(this, [this, SkipCost](bool bOk, FName Code)
	{
		if (!bOk)
		{
			if (UUIManagerSubsystem* UIMgr = GetGameInstance() ? GetGameInstance()->GetSubsystem<UUIManagerSubsystem>() : nullptr)
			{
				// 잔액 부족은 부족액 토스트로 — 그 외에는 원인별 문구가 나간다
				UIMgr->NotifyCloudOpFailure(Code, EResourceType::Diamond, SkipCost);
			}
			return;
		}
		// 패널은 열어 둔다 — 100% 로 찬 링을 보고 철거(수령)를 누르는 게 다음 행동이다.
		// 표시 갱신은 ApplySkipRecoveryEffect 가 브로드캐스트한 OnCompanyProgressChanged 가 처리한다.
	}));
}

void UCityCompanyManageWidget::HandleDemolishConfirmed()
{
	// 확인을 누르기까지 사이에 고갈로 바뀌었어도 Demolish 는 양쪽 상태에서 유효하다
	if (UCityAcquisitionManager* AcqMgr = GetWorld() ? GetWorld()->GetSubsystem<UCityAcquisitionManager>() : nullptr)
	{
		AcqMgr->Demolish(CompanyKey);
	}
	DeactivateWidget();
}

UWidget* UCityCompanyManageWidget::GetCloseButtonWidget() const
{
	return PanelHeader ? PanelHeader->GetCloseButton() : nullptr;
}

void UCityCompanyManageWidget::HandleCloseClicked()
{
	DeactivateWidget();
}

void UCityCompanyManageWidget::HandleBackgroundClicked()
{
	DeactivateWidget();
}
