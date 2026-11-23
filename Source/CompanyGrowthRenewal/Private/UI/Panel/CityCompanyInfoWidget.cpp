#include "UI/Panel/CityCompanyInfoWidget.h"
#include "CommonTextBlock.h"
#include "UI/Element/Common/ConfirmCancelWidget.h"
#include "Components/Image.h"
#include "Components/PanelWidget.h"
#include "Components/SizeBox.h"
#include "UI/Element/Buttons/ButtonWidget.h"
#include "UI/UISoundTags.h"
#include "Manager/TableManagerSubsystem.h"
#include "Manager/UIManagerSubsystem.h"
#include "Manager/ResourceItemManager.h"
#include "Manager/CityAcquisitionManager.h"
#include "Manager/SoundManagerSubsystem.h"
#include "Components/AudioComponent.h"
#include "Table/CityCompanyData.h"
#include "Enum/ResourceType.h"
#include "Global/GlobalUtilFunctions.h"
#include "Core/CGGameInstance.h"
#include "Player/MainMapPlayerController.h"

namespace
{
	// 라이트 플레이트 금액 잉크 #1E2733 — 결과 착지색에서 견적으로 돌아올 때 복원값 (linear)
	const FLinearColor AmountInkColor(0.012983f, 0.020289f, 0.033105f, 1.f);

	// 팔레트 레드 #C22B2E — 손해 가능 / 손해 확정
	const FLinearColor PaletteRedColor(0.539424f, 0.024301f, 0.027475f, 1.f);

	// 판정 그린 #2E8B3E — 운이 나빠도 손해 없음
	const FLinearColor JudgeGreenColor(0.027321f, 0.258183f, 0.048172f, 1.f);

	// 착지 골드 #B8770E — 라이트 플레이트 대비 3.47:1 (구 #C98A18 은 2.95:1 로 폐기)
	const FLinearColor LandGoldColor(0.479320f, 0.184475f, 0.004391f, 1.f);

	constexpr float RevealCountUpSeconds = 1.4f;
	constexpr float VerdictRiseSeconds = 0.3f;
	constexpr float VerdictRiseOffsetY = 30.f;

	// 흰 판(#EEF0F3 기준 휘도 0.87) 위 글자가 4.5:1 을 넘는 상대 휘도 상한
	constexpr float LightPlateMaxInkLuminance = 0.15f;

	// DT 업종색은 다크 HUD 기준으로 밝다 — 색상은 유지한 채 선형 RGB 를 같은 비율로 낮춰 흰 판 대비만 맞춘다
	FLinearColor DarkenForLightPlate(const FLinearColor& In)
	{
		const float Luminance = 0.2126f * In.R + 0.7152f * In.G + 0.0722f * In.B;
		if (Luminance <= LightPlateMaxInkLuminance || Luminance <= KINDA_SMALL_NUMBER)
		{
			return FLinearColor(In.R, In.G, In.B, 1.f);
		}
		const float Scale = LightPlateMaxInkLuminance / Luminance;
		return FLinearColor(In.R * Scale, In.G * Scale, In.B * Scale, 1.f);
	}

	// 금액을 숫자부/단위부 두 블록에 나눠 쓴다 — 내는 돈·받는 돈이 같은 조판 규칙을 쓴다
	void ApplySplitAmount(UCommonTextBlock* ValueText, UCommonTextBlock* UnitText, int64 Amount, ENumberRoundMode RoundMode)
	{
		FString NumberPart;
		FString UnitPart;
		UGlobalUtilFunctions::SplitAbbreviatedNumber(Amount, NumberPart, UnitPart, ENumberAbbrevStyle::Auto, RoundMode);

		if (ValueText)
		{
			ValueText->SetText(FText::FromString(NumberPart));
		}
		if (UnitText)
		{
			UnitText->SetText(FText::FromString(UnitPart));
			UnitText->SetVisibility(UnitPart.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
		}
	}
}

void UCityCompanyInfoWidget::NativePreConstruct()
{
	Super::NativePreConstruct();

	// 디자인 타임에 MessageText 숨김(ContentSlot 사용 패턴)
	if (ConfirmCancelWidget)
	{
		ConfirmCancelWidget->HideMessageText();
	}
}

void UCityCompanyInfoWidget::NativeConstruct()
{
	Super::NativeConstruct();

	if (ConfirmCancelWidget)
	{
		ConfirmCancelWidget->bAutoRemove = false;
		ConfirmCancelWidget->HideMessageText();
		ConfirmCancelWidget->SetTitle(FText::FromString(TEXT("회사 인수")));
		ConfirmCancelWidget->SetConfirmButtonText(FText::FromString(TEXT("인수")));
		ConfirmCancelWidget->SetCancelButtonText(FText::FromString(TEXT("취소")));
		// SetCancelOnly 호출 금지 — 확인·취소 둘 다 노출
		ConfirmCancelWidget->OnConfirm.AddUObject(this, &UCityCompanyInfoWidget::HandleAcquireConfirmed);
		ConfirmCancelWidget->OnCancel.AddUObject(this, &UCityCompanyInfoWidget::HandleCancelled);
	}
}

void UCityCompanyInfoWidget::NativeDestruct()
{
	if (UAudioComponent* ActiveSound = AcquisitionResultSound.Get()) { ActiveSound->Stop(); if (IsValid(ActiveSound)) ActiveSound->DestroyComponent(); }
	AcquisitionResultSound.Reset();
	if (ConfirmCancelWidget)
	{
		ConfirmCancelWidget->OnConfirm.RemoveAll(this);
		ConfirmCancelWidget->OnCancel.RemoveAll(this);
	}
	Super::NativeDestruct();
}

void UCityCompanyInfoWidget::NativeOnActivated()
{
	Super::NativeOnActivated();

	// 모달이 열리는 순간 UI 모드 전환 — 닫힘 시 NativeOnDeactivated 가 Normal 복원
	if (UCGGameInstance* GI = Cast<UCGGameInstance>(GetGameInstance()))
	{
		if (AMainMapPlayerController* PC = Cast<AMainMapPlayerController>(GI->GetCurrentPlayerController()))
		{
			PC->GoToUIMode();
		}
	}
}

void UCityCompanyInfoWidget::NativeOnDeactivated()
{
	if (UAudioComponent* ActiveSound = AcquisitionResultSound.Get()) { ActiveSound->Stop(); if (IsValid(ActiveSound)) ActiveSound->DestroyComponent(); }
	AcquisitionResultSound.Reset();
	Super::NativeOnDeactivated();

	// 관리 패널로 잇는 체인이면 Push 만 하고 GoToNormalMode 는 건너뜀 — 관리 패널 NativeOnActivated 가 다시 GoToUIMode 를 불러
	// Normal→UI 로 한 프레임 튀며 그 사이 월드 입력이 열리는 사고(스치는 탭이 뒤 빌딩에 꽂힘)를 막는다.
	// 이 생략이 안전한 전제: PromptStack 에 이 모달 아래 다른 위젯이 없다 — OnCompanyClicked 의
	// GetPromptStackCount()>0 가드가 그걸 보장한다(가드가 없어지면 이 분기는 조용히 회귀한다).
	if (bPendingManagePanelOpen)
	{
		bPendingManagePanelOpen = false;
		if (UCityAcquisitionManager* Acq = GetWorld() ? GetWorld()->GetSubsystem<UCityAcquisitionManager>() : nullptr)
		{
			if (Acq->OpenManagePanel(CompanyKey)) return;
		}
	}

	// 연속으로 다른 모달이 열리는 경우가 아니면 UI 모드 해제
	if (UCGGameInstance* GI = Cast<UCGGameInstance>(GetGameInstance()))
	{
		if (AMainMapPlayerController* PC = Cast<AMainMapPlayerController>(GI->GetCurrentPlayerController()))
		{
			if (PC->GetCurrentInputMode() == EInputMode::UI)
			{
				PC->GoToNormalMode();
			}
		}
	}
}

void UCityCompanyInfoWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);

	// 결과 연출 구동 전용 — 끝나면 아무 상태도 만지지 않는다(데이터 폴링 아님)
	if (!bRevealRunning)
	{
		return;
	}

	if (RevealCountUp.IsPlaying())
	{
		const float Alpha = RevealCountUp.Tick(InDeltaTime);
		ApplyReturnAmount(int64(double(RevealToAmount) * double(Alpha)));

		if (!RevealCountUp.IsPlaying())
		{
			ApplyReturnAmount(RevealToAmount);
			HandleRevealLanded();
		}
		return;
	}

	if (VerdictRiseElapsed >= 0.f)
	{
		VerdictRiseElapsed = FMath::Min(VerdictRiseElapsed + InDeltaTime, VerdictRiseSeconds);
		ApplyVerdictRise(VerdictRiseElapsed / VerdictRiseSeconds);

		if (VerdictRiseElapsed >= VerdictRiseSeconds)
		{
			VerdictRiseElapsed = -1.f;
			bRevealRunning = false;
			HandleRevealFinished();
		}
		return;
	}

	// 어느 채널도 안 돌면 연출이 끝난 것 — 안전망
	bRevealRunning = false;
	HandleRevealFinished();
}

UWidget* UCityCompanyInfoWidget::GetAcquireButtonWidget() const
{
	return ConfirmCancelWidget ? ConfirmCancelWidget->GetConfirmButtonWidget() : nullptr;
}

UWidget* UCityCompanyInfoWidget::GetCloseButtonWidget() const
{
	return ConfirmCancelWidget && !bAwaitingResultConfirm ? ConfirmCancelWidget->GetCancelButtonWidget() : nullptr;
}

void UCityCompanyInfoWidget::ConfigureForCompany(int32 InKey)
{
	CompanyKey = InKey;
	ShownPayCost = 0;

	// 위젯 풀 재사용 리셋 — 안 하면 다음 회사 모달이 결과 화면(제목·버튼·판정 문구)을 그대로 들고 열리고
	// 첫 클릭이 곧장 관리 패널로 빠지거나, Cancel 이 이전 회사에서 숨겨진 채로 남는다.
	bAwaitingResultConfirm = false;
	bPendingManagePanelOpen = false;
	bRevealRunning = false;
	RevealCountUp.Finish();
	VerdictRiseElapsed = -1.f;

	if (ConfirmCancelWidget)
	{
		ConfirmCancelWidget->SetTitle(FText::FromString(TEXT("회사 인수")));
		ConfirmCancelWidget->SetConfirmButtonText(FText::FromString(TEXT("인수")));
		ConfirmCancelWidget->SetConfirmOnly(false); // 결과 연출 때 숨긴 Cancel 을 되살림
		if (UWidget* ConfirmW = ConfirmCancelWidget->GetConfirmButtonWidget())
		{
			ConfirmW->SetVisibility(ESlateVisibility::Visible); // 결과 연출 동안 자리만 남기고 숨긴 것을 되돌림
		}
		if (UWidget* CancelW = ConfirmCancelWidget->GetCancelButtonWidget())
		{
			CancelW->SetIsEnabled(true);
		}
	}

	if (Text_ReturnApprox) { Text_ReturnApprox->SetVisibility(ESlateVisibility::HitTestInvisible); }
	if (Text_Range)        { Text_Range->SetVisibility(ESlateVisibility::HitTestInvisible); }
	if (JudgeRow)          { JudgeRow->SetVisibility(ESlateVisibility::HitTestInvisible); }
	if (Text_Verdict)
	{
		Text_Verdict->SetVisibility(ESlateVisibility::Collapsed);
		Text_Verdict->SetRenderTranslation(FVector2D::ZeroVector);
		Text_Verdict->SetRenderOpacity(1.f);
	}
	if (Text_ReturnValue) { Text_ReturnValue->SetColorAndOpacity(FSlateColor(AmountInkColor)); }
	if (Text_ReturnUnit)  { Text_ReturnUnit->SetColorAndOpacity(FSlateColor(AmountInkColor)); }

	UCGGameInstance* GI = Cast<UCGGameInstance>(GetGameInstance());
	if (!GI) { return; }

	UTableManagerSubsystem* TableMgr = GI->GetSubsystem<UTableManagerSubsystem>();
	if (!TableMgr) { return; }

	FCityCompanyData D;
	if (!TableMgr->GetCityCompanyData(InKey, D)) { return; }

	FCityCompanyIndustryLook IndustryLook;
	const bool bIndustryOk = TableMgr->GetCityCompanyIndustryLook(D, IndustryLook);

	if (Text_CompanyName)
	{
		Text_CompanyName->SetText(FText::FromString(D.GetDisplayName()));
	}

	// 산업명 = 회사 행의 업종 표시(그룹) 또는 DT_CompanyInfo.DisplayName. 구 enum DisplayName 조회는 UMETA 가 에디터 전용이라
	// 패키징 빌드에서 "Game"/"Finance" 로 떨어졌다. 미등록이면 비우고 경고(코드 폴백 금지).
	if (Chip_Industry)
	{
		const FText IndustryName = bIndustryOk ? IndustryLook.Name : FText::GetEmpty();
		if (IndustryName.IsEmpty())
		{
			UE_LOG(LogTemp, Warning, TEXT("[CityCompanyInfo] DT_CompanyInfo DisplayName 없음 (Industry=%d)"), static_cast<int32>(D.Industry));
			Chip_Industry->SetText(FText::GetEmpty());
		}
		else
		{
			Chip_Industry->SetText(FText::FromString(FString::Printf(TEXT("%s 업종"), *IndustryName.ToString())));
			Chip_Industry->SetColorAndOpacity(FSlateColor(DarkenForLightPlate(IndustryLook.Accent)));
		}
	}

	if (Image_CompanyIcon)
	{
		UTexture2D* IconTex = D.CompanyIcon.IsNull() ? nullptr : D.CompanyIcon.LoadSynchronous();
		FLinearColor IconTint = FLinearColor::White;

		// 로고 미등록 행(향후 확장분) 방어 — 산업 글리프로 대체
		if (!IconTex && bIndustryOk && !IndustryLook.Glyph.IsNull())
		{
			IconTex = IndustryLook.Glyph.LoadSynchronous();
			IconTint = IndustryLook.Accent;
		}

		if (IconTex)
		{
			Image_CompanyIcon->SetBrushFromTexture(IconTex);
			Image_CompanyIcon->SetColorAndOpacity(IconTint);
			Image_CompanyIcon->SetVisibility(ESlateVisibility::HitTestInvisible);
		}
		else
		{
			Image_CompanyIcon->SetVisibility(ESlateVisibility::Collapsed);
		}

		// 아이콘도 글리프도 없으면 빈 근흑 사각만 남는다 — 로고 칩(SizeBox 조상)째 접는다
		UWidget* LogoChip = nullptr;
		for (UPanelWidget* Ancestor = Image_CompanyIcon->GetParent(); Ancestor; Ancestor = Ancestor->GetParent())
		{
			if (Ancestor->IsA<USizeBox>()) { LogoChip = Ancestor; break; }
		}
		if (LogoChip)
		{
			LogoChip->SetVisibility(IconTex ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
		}
	}

	const UCityAcquisitionManager* CostAcq = GetWorld() ? GetWorld()->GetSubsystem<UCityAcquisitionManager>() : nullptr;
	const int64 PayCost = CostAcq ? CostAcq->GetEffectiveAcquisitionCost(InKey) : D.AcquisitionCost;
	ShownPayCost = PayCost;
	ApplySplitAmount(Text_CostValue, Text_CostUnit, PayCost, ENumberRoundMode::Ceil);
	if (PayCost <= 0 && D.AcquisitionCost > 0 && Text_CostValue)
	{
		Text_CostValue->SetText(NSLOCTEXT("CityCompanyInfo", "TutorialFreeAcquire", "무료"));
	}
	ApplyReturnAmount(D.GetExpectedReturn());

	const int64 MinReturn = D.GetMinReturn();
	if (Text_Range)
	{
		Text_Range->SetText(FText::FromString(FString::Printf(TEXT("운에 따라 %s ~ %s"),
			*UGlobalUtilFunctions::AbbreviateNumber(MinReturn).ToString(),
			*UGlobalUtilFunctions::AbbreviateNumber(D.GetMaxReturn()).ToString())));
	}

	// 판정은 아이콘 모양(삼각 경고 / 원형 체크) + 문구 + 색 세 가지로 말한다 — 색만으로 손해 여부를 전하지 않는다
	const bool bMayLose = MinReturn < PayCost;
	if (Image_JudgeWarn) { Image_JudgeWarn->SetVisibility(bMayLose ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed); }
	if (Image_JudgeOk)   { Image_JudgeOk->SetVisibility(bMayLose ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible); }
	if (Text_Judge)
	{
		Text_Judge->SetText(FText::FromString(bMayLose
			? TEXT("운이 나쁘면 손해를 볼 수도 있습니다.")
			: TEXT("운이 나빠도 손해는 없습니다.")));
		Text_Judge->SetColorAndOpacity(FSlateColor(bMayLose ? PaletteRedColor : JudgeGreenColor));
	}

	if (Text_EstTime)
	{
		Text_EstTime->SetText(FText::FromString(FString::Printf(TEXT("약 %s 동안 조금씩 들어옵니다"),
			*UGlobalUtilFunctions::FormatEstimateDurationKorean(D.GetExpectedSeconds()).ToString())));
	}

	UResourceItemManager* ResMgr = GI->GetSubsystem<UResourceItemManager>();
	const int64 OwnedMoney = ResMgr ? ResMgr->GetResourceAmount(EResourceType::Money) : 0;
	const bool bShortOnMoney = ResMgr && OwnedMoney < PayCost; // 매니저가 없으면 "부족"으로 단정하지 않는다

	// 인수 게이트 — 확인 버튼 상태
	if (ConfirmCancelWidget)
	{
		UCityAcquisitionManager* Acq = GetWorld() ? GetWorld()->GetSubsystem<UCityAcquisitionManager>() : nullptr;
		const bool bCanAcquire = Acq && Acq->CanAcquire(InKey);

		if (UButtonWidget* ConfirmBtn = Cast<UButtonWidget>(ConfirmCancelWidget->GetConfirmButtonWidget()))
		{
			// 자금만 모자란 거면 버튼을 살려 둔다 — 창에 보유액이 없으니 누르면 부족 토스트가 얼마 모자란지 말한다.
			// 이미 인수됨/DT 행 없음 같은 구조적 불가는 그대로 비활성.
			ConfirmBtn->SetIsEnabled(bCanAcquire || bShortOnMoney); // 재호출 대비 매번 명시적 토글
			if (!bCanAcquire && bShortOnMoney)
			{
				ConfirmBtn->SetRejectInsufficient(EResourceType::Money, PayCost);
			}
			else
			{
				ConfirmBtn->ClearRejectReason();
			}
		}
	}
}

void UCityCompanyInfoWidget::ApplyReturnAmount(int64 Amount)
{
	ApplySplitAmount(Text_ReturnValue, Text_ReturnUnit, Amount, ENumberRoundMode::Floor);
}

void UCityCompanyInfoWidget::ApplyVerdictRise(float T01)
{
	if (!Text_Verdict)
	{
		return;
	}
	const float Eased = FMath::InterpEaseOut(0.f, 1.f, FMath::Clamp(T01, 0.f, 1.f), 3.f);
	const float OffsetY = FMotionGate::IsReduced() ? 0.f : VerdictRiseOffsetY * (1.f - Eased);
	Text_Verdict->SetRenderTranslation(FVector2D(0.f, OffsetY));
	Text_Verdict->SetRenderOpacity(Eased);
}

void UCityCompanyInfoWidget::HandleAcquireConfirmed()
{
	// 결과 연출 후 Confirm 이 "회수 현황 보기" 로 바뀐 상태의 클릭 — 관리 패널로 전환.
	// 닫기(DeactivateWidget)를 먼저 호출하고 push 는 NativeOnDeactivated 에서 — 순서를 바꾸면 안 된다.
	if (bAwaitingResultConfirm)
	{
		bAwaitingResultConfirm = false;
		bPendingManagePanelOpen = true;
		DeactivateWidget();
		return;
	}

	UCityAcquisitionManager* Acq = GetWorld() ? GetWorld()->GetSubsystem<UCityAcquisitionManager>() : nullptr;
	// 손익 기준은 실제로 낸 돈(튜토리얼 무료면 0) — Acquire 가 미션을 넘기면 무료 판정이 사라지므로 그 전에 읽는다
	const int64 PaidCost = Acq ? Acq->GetEffectiveAcquisitionCost(CompanyKey) : 0;
	if (Acq && PaidCost != ShownPayCost)
	{
		// 창에 보인 금액과 지금 낼 금액이 다르다 — 보이지 않은 금액으로 결제하지 않고 새 금액을 보여 다시 누르게 한다
		ConfigureForCompany(CompanyKey);
		if (UUIManagerSubsystem* UIMgr = GetGameInstance() ? GetGameInstance()->GetSubsystem<UUIManagerSubsystem>() : nullptr)
		{
			UIMgr->ShowRejectNotification(
				NSLOCTEXT("CityCompanyInfo", "AcquireCostChanged", "인수 금액이 바뀌었습니다. 다시 확인해 주세요."));
		}
		return;
	}
	if (!Acq || !Acq->Acquire(CompanyKey))
	{
		// Acquire 내부 CanAcquire 재검사에서 탈락. 조용히 닫으면 인수된 줄 알게 되므로
		// 사유를 알리고 창은 열어 둔다 (자금이 채워지면 그대로 다시 누를 수 있다).
		if (UUIManagerSubsystem* UIMgr = GetGameInstance() ? GetGameInstance()->GetSubsystem<UUIManagerSubsystem>() : nullptr)
		{
			UIMgr->ShowRejectNotification(
				NSLOCTEXT("CityCompanyInfo", "AcquireFailed", "지금은 인수할 수 없습니다"));
		}
		return;
	}

	// 굴린 회수액 역산 — 인수 직후라 Earned=0 이므로 Remaining 이 곧 총액이다.
	// 원 굴림값이 아니라 RTotal 에서 뽑는다: 플레이어가 실제로 받는 값이라 이쪽이 정확하다.
	int64 RolledTotal = 0;
	int64 Cost = 0, Earned = 0, Remaining = 0;
	bool bDepleted = false;
	if (Acq->GetCompanyProgress(CompanyKey, Cost, Earned, Remaining, bDepleted) && Cost > 0)
	{
		RolledTotal = Earned + Remaining;
	}

	if (ConfirmCancelWidget)
	{
		ConfirmCancelWidget->SetTitle(FText::FromString(TEXT("인수 완료")));
		// 인수가 이미 끝나 취소할 대상이 없다 — Cancel 은 접고, Confirm 은 연출 동안 자리만 남겨 버튼 줄 높이를 지킨다
		ConfirmCancelWidget->SetConfirmOnly(true);
		if (RolledTotal > 0)
		{
			if (UWidget* ConfirmW = ConfirmCancelWidget->GetConfirmButtonWidget())
			{
				ConfirmW->SetVisibility(ESlateVisibility::Hidden);
			}
		}
	}

	if (RolledTotal > 0)
	{
		// 결과가 나왔으므로 "약"·구간·판정은 무의미 — 구간 줄은 두 금액 열 높이가 흔들리지 않게 자리만 남긴다
		if (Text_ReturnApprox) { Text_ReturnApprox->SetVisibility(ESlateVisibility::Collapsed); }
		if (Text_Range)        { Text_Range->SetVisibility(ESlateVisibility::Hidden); }
		if (JudgeRow)          { JudgeRow->SetVisibility(ESlateVisibility::Collapsed); }

		RevealToAmount = RolledTotal;
		RevealCost = PaidCost;

		// 회수 속도는 회사마다 고정이라 걸리는 시간은 굴린 총액이 정한다 ― 관리 창의 남은 시간과 같은 식
		int64 DripChunk = 0;
		int64 DripPerSec = 0;
		float SecPerDrip = 0.f;
		if (Text_EstTime && Acq->GetDripInfo(CompanyKey, DripChunk, DripPerSec, SecPerDrip) && DripPerSec > 0)
		{
			Text_EstTime->SetText(FText::FromString(FString::Printf(TEXT("%s 동안 조금씩 들어옵니다"),
				*UGlobalUtilFunctions::FormatEstimateDurationKorean(static_cast<double>(RolledTotal) / static_cast<double>(DripPerSec)).ToString())));
		}

		// 판정 문구는 지금 확정해 투명한 채 자리를 잡아 둔다 — 착지 순간 레이아웃이 다시 늘어나 창이 튀지 않게
		if (Text_Verdict)
		{
			const bool bProfit = RevealToAmount >= RevealCost;
			const int64 Diff = bProfit ? RevealToAmount - RevealCost : RevealCost - RevealToAmount;
			Text_Verdict->SetText(FText::FromString(FString::Printf(bProfit ? TEXT("+%s 이익") : TEXT("-%s 손해"),
				*UGlobalUtilFunctions::AbbreviateNumber(Diff).ToString())));
			Text_Verdict->SetColorAndOpacity(FSlateColor(bProfit ? LandGoldColor : PaletteRedColor));
			Text_Verdict->SetVisibility(ESlateVisibility::HitTestInvisible);
			ApplyVerdictRise(0.f);
		}

		ApplyReturnAmount(0);
		bRevealRunning = true;
		RevealCountUp.Start(0.f, 1.f, RevealCountUpSeconds); // 알파만 애니 — 실값은 int64 보간
		return; // 닫기는 "회수 현황 보기" 클릭 후
	}

	HandleRevealFinished();
}

void UCityCompanyInfoWidget::HandleRevealLanded()
{
	// 본전 이상이면 골드, 미만이면 레드 — 금액에 색이 붙는 유일한 순간(결과 확정). 판정 문구가 같은 뜻을 글로 말한다.
	const bool bProfit = RevealToAmount >= RevealCost;
	const FLinearColor LandColor = bProfit ? LandGoldColor : PaletteRedColor;
	if (Text_ReturnValue) { Text_ReturnValue->SetColorAndOpacity(FSlateColor(LandColor)); }
	if (Text_ReturnUnit)  { Text_ReturnUnit->SetColorAndOpacity(FSlateColor(LandColor)); }

	// 착지 강조는 크기 펀치 대신 판정 문구의 상승 — 원 크기를 넘는 스케일은 클립·래스터가 깨진다
	if (Text_Verdict)
	{
		VerdictRiseElapsed = 0.f;
		ApplyVerdictRise(0.f);
	}

	// 착지 성패음 — 인수=투자 결과라 돈 계열: 본전 이상 성취음, 미만 은은한 경고
	if (USoundManagerSubsystem* SoundMgr = GetGameInstance() ? GetGameInstance()->GetSubsystem<USoundManagerSubsystem>() : nullptr)
	{
		if (bProfit) AcquisitionResultSound = SoundMgr->PlayActionSound(TEXT("Acquisition_ConfirmedProfit"));
		else SoundMgr->PlayUISound(CGUISoundTags::NotificationWarning);
	}
}

void UCityCompanyInfoWidget::HandleRevealFinished()
{
	// 인수 후 갈 곳은 항상 관리 패널 — 결과를 띄운 채 대기하다 클릭 시 전환한다.
	// 역산이 실패해 연출을 못 켠 경우도 이 경로로 합류 — 연출만 생략될 뿐 목적지는 동일하다.
	bAwaitingResultConfirm = true;
	if (ConfirmCancelWidget)
	{
		ConfirmCancelWidget->SetConfirmButtonText(FText::FromString(TEXT("회수 현황 보기")));
		if (UWidget* ConfirmW = ConfirmCancelWidget->GetConfirmButtonWidget())
		{
			ConfirmW->SetVisibility(ESlateVisibility::Visible);
			ConfirmW->SetIsEnabled(true); // Cancel 은 SetConfirmOnly 로 접힌 상태 유지
		}
	}
}

void UCityCompanyInfoWidget::HandleCancelled()
{
	DeactivateWidget();
}
