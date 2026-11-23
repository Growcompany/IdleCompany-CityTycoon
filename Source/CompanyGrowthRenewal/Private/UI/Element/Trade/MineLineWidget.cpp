// Fill out your copyright notice in the Description page of Project Settings.

#include "UI/Element/Trade/MineLineWidget.h"
#include "UI/Element/Buttons/CostActionButtonWidget.h"
#include "Manager/TableManagerSubsystem.h"
#include "Global/GlobalUtilFunctions.h"
#include "Table/ResourceInfo.h"
#include "UI/Panel/CountryDrawerModel.h"
#include "Components/Image.h"
#include "Components/ProgressBar.h"
#include "Components/WidgetSwitcher.h"
#include "CommonTextBlock.h"
#include "Engine/Texture2D.h"
#include "Blueprint/WidgetTree.h"
#include "Components/TextBlock.h"
#include "Rendering/DrawElements.h"

namespace
{
	constexpr float kMineRowRefreshSec = 0.25f;
}

void UMineLineWidget::NativePreConstruct()
{
	Super::NativePreConstruct();
	// 자식 버튼의 PreConstruct 가 라벨을 저작 잉크로 되돌린 뒤라 잠김 상태를 다시 입힌다
	ApplyButtonLabelInk();
}

void UMineLineWidget::ApplyButtonLabelInk()
{
	if (!InstantFinishLabel && InstantFinishButton && InstantFinishButton->WidgetTree)
	{
		InstantFinishLabel = Cast<UTextBlock>(InstantFinishButton->WidgetTree->FindWidget(TEXT("BtnText")));
	}
	if (InstantFinishLabel && InstantFinishButton->bOverrideTextStyle)
	{
		InstantFinishLabel->SetColorAndOpacity(bInstantFinishLocked ? DisabledLabelInk : InstantFinishButton->BtnTextColor);
	}
}

int32 UMineLineWidget::NativePaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
	FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const
{
	const int32 Layer = Super::NativePaint(Args, AllottedGeometry, MyCullingRect, OutDrawElements, LayerId, InWidgetStyle, bParentEnabled);
	if (!FlowStripe || !FlowStripe->IsVisible() || FlowPeriod <= 1.0f)
	{
		return Layer;
	}
	const FGeometry& StripeGeometry = FlowStripe->GetCachedGeometry();
	const FVector2D Size = StripeGeometry.GetLocalSize();
	if (Size.X <= 1.0 || Size.Y <= 1.0)
	{
		return Layer;
	}
	// 시안의 110deg 빗금 = 세로에서 20도 기운 띠. 선 굵기는 띠 폭을 기울기만큼 줄인 값.
	const double Slant = Size.Y * 0.364;
	const float Thickness = FlowBand * 0.94f;
	const FLinearColor Tint = FlowColor * InWidgetStyle.GetColorAndOpacityTint();
	OutDrawElements.PushClip(FSlateClippingZone(StripeGeometry));
	for (double X = static_cast<double>(FlowOffset) - FlowPeriod - Slant; X < Size.X + FlowPeriod; X += FlowPeriod)
	{
		const TArray<FVector2D> Points = { FVector2D(X, Size.Y), FVector2D(X + Slant, 0.0) };
		FSlateDrawElement::MakeLines(OutDrawElements, Layer + 1, StripeGeometry.ToPaintGeometry(), Points,
			ESlateDrawEffect::None, Tint, true, Thickness);
	}
	OutDrawElements.PopClip();
	return Layer + 1;
}

void UMineLineWidget::NativeConstruct()
{
	Super::NativeConstruct();

	if (InstantFinishButton)
	{
		InstantFinishButton->OnClicked().AddUObject(this, &UMineLineWidget::HandleInstantFinishClicked);
	}
	// 받기 칸은 없어졌다 ― 남은 칸 번호를 쓰던 저작물도 ≫ 칸을 보이게 한다.
	if (BtnSwitcher)
	{
		BtnSwitcher->SetActiveWidgetIndex(0);
	}
	PullFromManager();
	RefreshInstantFinishCost();
}

void UMineLineWidget::NativeDestruct()
{
	if (InstantFinishButton)
	{
		InstantFinishButton->OnClicked().RemoveAll(this);
	}
	Super::NativeDestruct();
}

void UMineLineWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);
	if (FlowStripe && FlowStripe->IsVisible() && FlowPeriod > 1.0f)
	{
		FlowOffset = FMath::Fmod(FlowOffset + InDeltaTime * FlowSpeed, FlowPeriod);
		Invalidate(EInvalidateWidgetReason::Paint);
	}
	// 접힌 페이지에선 틱이 멈추므로 경과는 월드 시계로 잰다 ― 다시 보이는 첫 프레임에 바로 갱신된다.
	const UWorld* World = GetWorld();
	const double Now = World ? World->GetRealTimeSeconds() : 0.0;
	if (Now - LastPullTime < kMineRowRefreshSec)
	{
		return;
	}
	LastPullTime = Now;
	PullFromManager();
	RefreshInstantFinishCost();
}

void UMineLineWidget::PullFromManager()
{
	if (CachedCountry == ECountryType::None || CachedResource == EResourceType::None)
	{
		return;
	}
	const UGameInstance* GI = GetGameInstance();
	const UMineManager* MineMgr = GI ? GI->GetSubsystem<UMineManager>() : nullptr;
	FMineLineState Individual;
	if (MineMgr && MineMgr->GetLineStateByIndex(CachedCountry, CachedLineIndex, Individual))
	{
		const float Rate = Individual.BaseRatePerSecond * 60.0f * MineMgr->GetRateMultiplier(CachedCountry)
			* MineMgr->GetHoldBoostMultiplier(CachedCountry);
		if (!FMath::IsNearlyEqual(CachedRatePerMinute, Rate))
		{
			CachedRatePerMinute = Rate;
			ApplyRateText();
		}
	}
	FMineIntakeState State;
	if (MineMgr && MineMgr->GetIntakeState(CachedCountry, CachedResource, State))
	{
		ApplyIntakeState(State);
	}
}

void UMineLineWidget::SetLineState(ECountryType Country, const FMineLineState& State, int64 TargetQty,
	int32 RateLevel, float EffectiveRatePerMinute)
{
	CachedCountry = Country;
	CachedResource = State.Resource;
	CachedLineIndex = State.LineIndex;
	CachedRateLevel = RateLevel;
	CachedRatePerMinute = FMath::Max(0.0f, EffectiveRatePerMinute);
	bHasState = false;
	LastShownEtaSeconds = -1;

	ApplyResourceMeta(State.Resource);
	ApplyLevelText();
	ApplyRateText();

	FMineIntakeState Preview;
	Preview.Stock = State.CurrentQty;
	Preview.Cap = TargetQty;
	Preview.RatePerMinute = CachedRatePerMinute;
	Preview.bFull = TargetQty > 0 && State.CurrentQty >= TargetQty;
	if (!Preview.bFull && CachedRatePerMinute > 0.0f)
	{
		Preview.SecondsToFull = static_cast<double>(TargetQty - State.CurrentQty) / (CachedRatePerMinute / 60.0);
	}
	ApplyIntakeState(Preview);
	PullFromManager();
	RefreshInstantFinishCost();
}

void UMineLineWidget::ApplyIntakeState(const FMineIntakeState& State)
{
	const int64 EtaSeconds = State.bFull ? 0 : static_cast<int64>(FMath::FloorToDouble(State.SecondsToFull));
	const bool bChanged = !bHasState || State.Stock != LastState.Stock || State.Cap != LastState.Cap
		|| State.bFull != LastState.bFull;
	if (!bChanged && EtaSeconds == LastShownEtaSeconds)
	{
		return;
	}
	LastState = State;
	bHasState = true;
	LastShownEtaSeconds = EtaSeconds;

	if (CurrentStatValueText)
	{
		CurrentStatValueText->SetText(UGlobalUtilFunctions::AbbreviateNumber(State.Stock, ENumberAbbrevStyle::Auto, ENumberRoundMode::Floor));
	}
	if (StatValueText)
	{
		StatValueText->SetText(FText::FromString(FString::Printf(TEXT("/%s"),
			*UGlobalUtilFunctions::AbbreviateNumber(State.Cap, ENumberAbbrevStyle::Auto, ENumberRoundMode::Floor).ToString())));
	}
	if (BarText)
	{
		BarText->SetText(CountryDrawer::MineBarText(State.Stock, State.Cap));
	}
	if (ProgressBar)
	{
		const float Percent = State.Cap > 0 ? static_cast<float>(static_cast<double>(State.Stock) / static_cast<double>(State.Cap)) : 0.0f;
		ProgressBar->SetPercent(FMath::Clamp(Percent, 0.0f, 1.0f));
		ProgressBar->SetFillColorAndOpacity(State.bFull ? GaugeColorSaturated : GaugeColorNormal);
	}
	if (StatusText)
	{
		StatusText->SetText(CountryDrawer::MineInfoText(State));
		StatusText->SetColorAndOpacity(State.bFull ? StatusDoneInk : StatusInk);
	}
	if (RemainingTimeText)
	{
		RemainingTimeText->SetText(State.bFull ? FText::GetEmpty() : CountryDrawer::DurationLabel(FTimespan::FromSeconds(static_cast<double>(EtaSeconds))));
	}
	if (FlowStripe)
	{
		FlowStripe->SetVisibility(!State.bFull && State.RatePerMinute > 0.0f
			? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	}
	if (bChanged)
	{
		OnQuantityChanged.Broadcast(this);
	}
}

void UMineLineWidget::UpdateRate(int32 RateLevel, float EffectiveRatePerMinute)
{
	CachedRateLevel = RateLevel;
	CachedRatePerMinute = FMath::Max(0.0f, EffectiveRatePerMinute);
	ApplyLevelText();
	ApplyRateText();
	PullFromManager();
	RefreshInstantFinishCost();
}

void UMineLineWidget::RefreshInstantFinishCost()
{
	if (!InstantFinishButton) return;
	const UGameInstance* GI = GetGameInstance();
	const UMineManager* MineMgr = GI ? GI->GetSubsystem<UMineManager>() : nullptr;
	const bool bKnown = MineMgr && CachedCountry != ECountryType::None && CachedResource != EResourceType::None;
	const int64 Cost = bKnown ? MineMgr->GetInstantFinishCost(CachedCountry, CachedResource) : 0;
	const bool bPending = bKnown && MineMgr->IsInstantFinishPending(CachedCountry, CachedResource);
	// 가득이면 견적이 0 이라 ≫ 는 회색으로 남는다(숨기지 않는다).
	const bool bAvailable = Cost > 0 && !bPending;
	InstantFinishButton->SetVisibility(ESlateVisibility::Visible);
	InstantFinishButton->SetCostVisible(bAvailable);
	InstantFinishButton->SetEnabled(bAvailable);
	if (bAvailable)
	{
		InstantFinishButton->SetCost(Cost, EResourceType::Diamond, /*bCheckAfford=*/false);
		CountryDrawer::StyleChipCount(InstantFinishButton, /*bIncoming=*/false);
	}
	bInstantFinishLocked = !bAvailable;
	ApplyButtonLabelInk();
}

void UMineLineWidget::ApplyResourceMeta(EResourceType Resource)
{
	UGameInstance* GI = GetGameInstance();
	UTableManagerSubsystem* TableMgr = GI ? GI->GetSubsystem<UTableManagerSubsystem>() : nullptr;
	if (!TableMgr) return;

	bool bSucc = false;
	const FResourceInfo Info = TableMgr->GetResourceInfo(Resource, bSucc);
	if (!bSucc) return;

	if (ProductText && !Info.DisplayName.IsEmpty())
	{
		ProductText->SetText(Info.DisplayName);
	}
	if (IconImage && !Info.Icon.IsNull())
	{
		if (UTexture2D* IconTex = Info.Icon.LoadSynchronous())
		{
			IconImage->SetBrushFromTexture(IconTex);
		}
	}
}

void UMineLineWidget::ApplyLevelText()
{
	if (LevelText)
	{
		LevelText->SetText(FText::FromString(FString::Printf(TEXT("Lv.%d"), CachedRateLevel)));
	}
}

void UMineLineWidget::ApplyRateText()
{
	if (ProductionRateText)
	{
		ProductionRateText->SetText(CachedRatePerMinute > 0.0f
			? FText::Format(NSLOCTEXT("MineLine", "IndividualRate", "+{0}/분"), FText::AsNumber(CachedRatePerMinute))
			: FText::GetEmpty());
		ProductionRateText->SetVisibility(CachedRatePerMinute > 0.0f ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	}
}

void UMineLineWidget::SetLineNumber(int32 InNumber)
{
	if (LineNumberText)
	{
		LineNumberText->SetText(FText::AsNumber(InNumber));
	}
}

void UMineLineWidget::HandleInstantFinishClicked()
{
	OnInstantFinishRequested.Broadcast(this);
}
