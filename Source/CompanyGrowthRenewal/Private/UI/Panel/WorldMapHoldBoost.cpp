#include "UI/Panel/WorldMapPanelWidget.h"

#include "UI/Element/Trade/CountryNameWidget.h"
#include "UI/Panel/CountryDetailWidget.h"
#include "UI/Element/Effects/FactoryBoostWidget.h"
#include "Manager/MineManager.h"
#include "Manager/WorldFactoryManager.h"
#include "Manager/OverseasDioramaSubsystem.h"
#include "Utils/OverseasHoldBoostRules.h"
#include "Components/CanvasPanel.h"
#include "Components/Image.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "TimerManager.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/Application/SlateUser.h"
#include "Framework/Application/IInputProcessor.h"

namespace
{
	// 서랍(Z50) 위 ― 서랍 가장자리 가까이 눌러도 배지가 서랍 밑에 묻히지 않는다.
	constexpr int32 HoldBoostBadgeZOrder = 60;
}

class FWorldMapHoldInputProcessor final : public IInputProcessor
{
public:
	explicit FWorldMapHoldInputProcessor(UWorldMapPanelWidget* InPanel) : Panel(InPanel) {}
	virtual void Tick(const float, FSlateApplication&, TSharedRef<ICursor>) override {}
	virtual bool HandleMouseButtonDownEvent(FSlateApplication&, const FPointerEvent& Event) override
	{
		if (Panel.IsValid()) { Panel->ObserveHoldPointerDown(Event); }
		return false;
	}
	virtual bool HandleMouseButtonUpEvent(FSlateApplication&, const FPointerEvent& Event) override
	{
		if (Panel.IsValid()) { Panel->ObserveHoldPointerUp(Event); }
		return false;
	}
	virtual bool HandleMouseMoveEvent(FSlateApplication&, const FPointerEvent& Event) override
	{
		if (Panel.IsValid()) { Panel->ObserveHoldPointerMove(Event); }
		return false;
	}
	virtual const TCHAR* GetDebugName() const override { return TEXT("WorldMapHoldBoost"); }
private:
	TWeakObjectPtr<UWorldMapPanelWidget> Panel;
};

void UWorldMapPanelWidget::RegisterHoldInputProcessor()
{
	if (!HoldInputProcessor.IsValid() && FSlateApplication::IsInitialized())
	{
		HoldInputProcessor = MakeShared<FWorldMapHoldInputProcessor>(this);
		FSlateApplication::Get().RegisterInputPreProcessor(HoldInputProcessor);
	}
}

void UWorldMapPanelWidget::ObserveHoldPointerDown(const FPointerEvent& Event)
{
	if (!IsActivated() || (!Event.IsTouchEvent() && Event.GetEffectingButton() != EKeys::LeftMouseButton))
	{
		return;
	}
	if (HoldCandidateCountry != ECountryType::None)
	{
		CancelHoldCandidate();
		return;
	}
	HoldStartPosition = Event.GetScreenSpacePosition();
	HoldPointerIndex = Event.GetPointerIndex();
	HoldUserIndex = Event.GetUserIndex();
	bHoldIsTouch = Event.IsTouchEvent();
	bHoldPointerArmed = true;
}

void UWorldMapPanelWidget::ObserveHoldPointerMove(const FPointerEvent& Event)
{
	if (HoldCandidateCountry == ECountryType::None || Event.GetPointerIndex() != HoldPointerIndex ||
		Event.GetUserIndex() != HoldUserIndex || Event.IsTouchEvent() != bHoldIsTouch)
	{
		return;
	}
	bool bOutsidePin = false;
	if (HoldPin.IsValid())
	{
		const FGeometry& Geometry = HoldPin->GetCachedGeometry();
		const FVector2D Local = Geometry.AbsoluteToLocal(Event.GetScreenSpacePosition());
		const FVector2D Size = Geometry.GetLocalSize();
		bOutsidePin = Local.X < 0.0 || Local.X > Size.X || Local.Y < 0.0 || Local.Y > Size.Y;
	}
	if (bOutsidePin || (Event.GetScreenSpacePosition() - HoldStartPosition).SizeSquared() > FMath::Square(12.0f))
	{
		CancelHoldCandidate();
	}
}

void UWorldMapPanelWidget::ObserveHoldPointerUp(const FPointerEvent& Event)
{
	if (Event.GetPointerIndex() != HoldPointerIndex || Event.GetUserIndex() != HoldUserIndex ||
		Event.IsTouchEvent() != bHoldIsTouch)
	{
		return;
	}
	if (HoldCandidateCountry != ECountryType::None)
	{
		CancelHoldCandidate(HoldActiveCountry != ECountryType::None);
	}
	bHoldPointerArmed = false;
}

void UWorldMapPanelWidget::HandleCountryFlagPressed(ECountryType Country)
{
	if (!bHoldPointerArmed) { return; }
	if (HoldCandidateCountry != ECountryType::None)
	{
		CancelHoldCandidate();
		return;
	}
	HoldPin = Medallions.FindRef(Country);
	if (HoldPin.IsValid() && HoldPin->IsHoldEligible())
	{
		BeginHoldCandidate(Country, false);
		if (HoldCandidateCountry == ECountryType::None) { HoldPin.Reset(); }
	}
	else { HoldPin.Reset(); }
}

void UWorldMapPanelWidget::HandleCountryFlagReleased(ECountryType Country)
{
	if (Country == HoldCandidateCountry && !bHoldFromDiorama)
	{
		CancelHoldCandidate(HoldActiveCountry != ECountryType::None);
	}
}

void UWorldMapPanelWidget::HandleCountryFlagCanceled(ECountryType Country)
{
	if (Country == HoldCandidateCountry && !bHoldFromDiorama)
	{
		CancelHoldCandidate();
	}
}

void UWorldMapPanelWidget::BeginHoldCandidate(ECountryType Country, bool bFromDiorama)
{
	if (!IsActivated() || Country == ECountryType::None || !HasRunningProduction(Country))
	{
		return;
	}
	HoldCandidateCountry = Country;
	bHoldFromDiorama = bFromDiorama;
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().SetTimer(HoldActivationHandle, this,
			&UWorldMapPanelWidget::ActivateHoldCandidate, OverseasHoldBoost::ActivationDelaySeconds, false);
	}
}

void UWorldMapPanelWidget::ActivateHoldCandidate()
{
	const ECountryType Country = HoldCandidateCountry;
	if (!IsActivated() || Country == ECountryType::None || !HasRunningProduction(Country) ||
		(bHoldFromDiorama ? (!bHoldPointerDown || !IsInDioramaImage(HoldStartPosition))
			: (!HoldPin.IsValid() || !HoldPin->IsHoldPointerDown())))
	{
		CancelHoldCandidate();
		return;
	}
	UGameInstance* GI = GetGameInstance();
	UMineManager* Mines = GI ? GI->GetSubsystem<UMineManager>() : nullptr;
	UWorldFactoryManager* Factories = GI ? GI->GetSubsystem<UWorldFactoryManager>() : nullptr;
	const bool bMineBoosted = Mines && Mines->SetHoldBoostActive(Country, true);
	const bool bFactoryBoosted = Factories && Factories->SetHoldBoostActive(Country, true);
	if (!bMineBoosted || !bFactoryBoosted)
	{
		if (bMineBoosted) { Mines->ClearHoldBoost(); }
		if (bFactoryBoosted) { Factories->ClearHoldBoost(); }
		CancelHoldCandidate();
		return;
	}
	HoldActiveCountry = Country;
	if (HoldPin.IsValid())
	{
		HoldPin->SuppressHoldClick();
	}
	if (UOverseasDioramaSubsystem* Diorama = GetDioramaSubsystem())
	{
		Diorama->SetHoldBoostCountry(Country);
	}
	// 속도가 바뀌면 선택 이름표의 분당 생산, 진행 막대, 완료 예정 타이머(모두 받기·받기 말풍선)가 함께 달라진다.
	RefreshCountry(Country);
	RequestBubbleRefresh();
	ShowHoldBoostBadge();
}

void UWorldMapPanelWidget::ShowHoldBoostBadge()
{
	if (!HoldBoostBadge)
	{
		UCanvasPanel* HostCanvas = Cast<UCanvasPanel>(GetRootWidget());
		if (!HostCanvas)
		{
			UE_LOG(LogTemp, Warning, TEXT("[WorldMapPanel] 루트가 CanvasPanel 이 아니라 홀드 화살표·배수를 띄우지 못했습니다."));
			return;
		}
		HoldBoostBadge = UFactoryBoostWidget::CreateInCanvas(*this, *HostCanvas, HoldBoostBadgeZOrder);
		if (!HoldBoostBadge) { return; }
	}
	HoldBoostBadge->BeginBoost(OverseasHoldBoost::Multiplier, HoldStartPosition);
}

void UWorldMapPanelWidget::CancelHoldCandidate(bool bSuppressTap)
{
	const int32 CapturedUserIndex = bHoldFromDiorama ? HoldUserIndex : INDEX_NONE;
	const int32 CapturedPointerIndex = HoldPointerIndex;
	const ECountryType EndedCountry = HoldActiveCountry;
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(HoldActivationHandle);
	}
	if (bSuppressTap && HoldPin.IsValid())
	{
		HoldPin->SuppressHoldClick();
	}
	HoldPin.Reset();
	HoldCandidateCountry = ECountryType::None;
	HoldActiveCountry = ECountryType::None;
	HoldPointerIndex = INDEX_NONE;
	HoldUserIndex = INDEX_NONE;
	bHoldPointerDown = false;
	bHoldFromDiorama = false;
	bHoldIsTouch = false;
	bHoldPointerArmed = false;
	if (EndedCountry != ECountryType::None)
	{
		if (HoldBoostBadge) { HoldBoostBadge->EndBoost(); }
		if (UGameInstance* GI = GetGameInstance())
		{
			if (UMineManager* Mines = GI->GetSubsystem<UMineManager>()) { Mines->ClearHoldBoost(); }
			if (UWorldFactoryManager* Factories = GI->GetSubsystem<UWorldFactoryManager>()) { Factories->ClearHoldBoost(); }
		}
		if (UOverseasDioramaSubsystem* Diorama = GetDioramaSubsystem())
		{
			Diorama->SetHoldBoostCountry(ECountryType::None);
		}
		// 비활성 패널은 다시 활성될 때 전체를 새로 그리므로 활성 중에만 기본 속도 기준으로 다시 잡는다.
		if (IsActivated())
		{
			RefreshCountry(EndedCountry);
			RequestBubbleRefresh();
		}
	}
	if (CapturedUserIndex != INDEX_NONE && CapturedPointerIndex != INDEX_NONE && FSlateApplication::IsInitialized())
	{
		const TSharedPtr<FSlateUser> SlateUser = FSlateApplication::Get().GetUser(CapturedUserIndex);
		if (SlateUser.IsValid() && SlateUser->DoesWidgetHaveCapture(GetCachedWidget(), CapturedPointerIndex))
		{
			SlateUser->ReleaseCapture(CapturedPointerIndex);
		}
	}
}

bool UWorldMapPanelWidget::HasRunningProduction(ECountryType Country) const
{
	if (const UCountryNameWidget* Pin = Medallions.FindRef(Country))
	{
		if (!Pin->IsHoldEligible()) { return false; }
	}
	else
	{
		return false;
	}
	const UGameInstance* GI = GetGameInstance();
	const UMineManager* Mines = GI ? GI->GetSubsystem<UMineManager>() : nullptr;
	if (Mines)
	{
		for (const FMineLineState& Line : Mines->GetMineLines(Country))
		{
			FMineIntakeState Intake;
			if (Mines->GetIntakeState(Country, Line.Resource, Intake) && !Intake.bFull && Intake.RatePerMinute > 0.0f)
			{
				return true;
			}
		}
	}
	const UWorldFactoryManager* Factories = GI ? GI->GetSubsystem<UWorldFactoryManager>() : nullptr;
	if (Factories)
	{
		for (const FWorldFactoryLineState& Line : Factories->GetActiveLines(Country))
		{
			FWorldFactoryLineState Live;
			if (Factories->GetLineState(Country, Line.LineId, Live) && !Live.bCompleted && Live.RatePerSecond > 0.0f)
			{
				return true;
			}
		}
	}
	return false;
}

UWidget* UWorldMapPanelWidget::GetProductionHoldGuideWidget() const
{
	if (!DioramaView || !HasRunningProduction(DioramaCountry)) return nullptr;
	const FGeometry& GuideGeometry = DioramaView->GetCachedGeometry();
	return IsInDioramaImage(GuideGeometry.LocalToAbsolute(GuideGeometry.GetLocalSize() * 0.5f)) ? DioramaView.Get() : nullptr;
}

bool UWorldMapPanelWidget::IsInDioramaImage(const FVector2D& AbsolutePosition) const
{
	if (!IsDrawerOpen() || DioramaCountry == ECountryType::None || !DioramaTransition.bEntering ||
		!DioramaView || DioramaView->GetVisibility() != ESlateVisibility::HitTestInvisible)
	{
		return false;
	}
	const FGeometry& Geometry = DioramaView->GetCachedGeometry();
	const FVector2D Size = Geometry.GetLocalSize();
	if (Size.X <= 1.0 || Size.Y <= 1.0) { return false; }
	const FVector2D Local = Geometry.AbsoluteToLocal(AbsolutePosition);
	return Local.X >= 0.0 && Local.X <= Size.X && Local.Y >= 0.0 && Local.Y <= Size.Y;
}

void UWorldMapPanelWidget::HandleAppInterrupted()
{
	CancelHoldCandidate();
}

FReply UWorldMapPanelWidget::NativeOnMouseButtonUp(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	if (bHoldFromDiorama && !bHoldIsTouch && InMouseEvent.GetPointerIndex() == HoldPointerIndex &&
		InMouseEvent.GetUserIndex() == HoldUserIndex && InMouseEvent.GetEffectingButton() == EKeys::LeftMouseButton)
	{
		CancelHoldCandidate();
		return FReply::Handled().ReleaseMouseCapture();
	}
	return Super::NativeOnMouseButtonUp(InGeometry, InMouseEvent);
}

FReply UWorldMapPanelWidget::NativeOnTouchEnded(const FGeometry& InGeometry, const FPointerEvent& InTouchEvent)
{
	if (bHoldFromDiorama && bHoldIsTouch && InTouchEvent.GetPointerIndex() == HoldPointerIndex &&
		InTouchEvent.GetUserIndex() == HoldUserIndex)
	{
		CancelHoldCandidate();
		return FReply::Handled().ReleaseMouseCapture();
	}
	return Super::NativeOnTouchEnded(InGeometry, InTouchEvent);
}

FReply UWorldMapPanelWidget::NativeOnMouseMove(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	if (bHoldFromDiorama && !bHoldIsTouch &&
		(InMouseEvent.GetScreenSpacePosition() - HoldStartPosition).SizeSquared() > FMath::Square(12.0f))
	{
		CancelHoldCandidate();
		return FReply::Handled().ReleaseMouseCapture();
	}
	return Super::NativeOnMouseMove(InGeometry, InMouseEvent);
}

FReply UWorldMapPanelWidget::NativeOnTouchMoved(const FGeometry& InGeometry, const FPointerEvent& InTouchEvent)
{
	if (bHoldFromDiorama && bHoldIsTouch &&
		(InTouchEvent.GetPointerIndex() != HoldPointerIndex || InTouchEvent.GetUserIndex() != HoldUserIndex ||
		 (InTouchEvent.GetScreenSpacePosition() - HoldStartPosition).SizeSquared() > FMath::Square(12.0f)))
	{
		CancelHoldCandidate();
		return FReply::Handled().ReleaseMouseCapture();
	}
	return Super::NativeOnTouchMoved(InGeometry, InTouchEvent);
}

void UWorldMapPanelWidget::NativeOnMouseLeave(const FPointerEvent& InMouseEvent)
{
	CancelHoldCandidate();
	Super::NativeOnMouseLeave(InMouseEvent);
}

void UWorldMapPanelWidget::NativeOnMouseCaptureLost(const FCaptureLostEvent& CaptureLostEvent)
{
	CancelHoldCandidate();
	Super::NativeOnMouseCaptureLost(CaptureLostEvent);
}
