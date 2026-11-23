// Fill out your copyright notice in the Description page of Project Settings.


#include "UI/Element/Building/UpgradeSlot.h"

#include "CommonTextBlock.h"
#include "CommonBorder.h"
#include "Components/Image.h"
#include "Components/Button.h"
#include "Components/PanelWidget.h"
#include "UI/Element/Buttons/ButtonWidget.h"
#include "UI/Element/Buttons/CostActionButtonWidget.h"
#include "UI/Element/Common/ResourceWidget.h"
#include "Global/GlobalUtilFunctions.h"
#include "Manager/ResourceItemManager.h"
#include "Manager/SoundManagerSubsystem.h"
#include "Manager/SettingsManagerSubsystem.h"
#include "UI/UISoundTags.h"
#include "TimerManager.h"
#include "Rendering/DrawElements.h"
#include "NiagaraSystemWidget.h"
#include "NiagaraUIComponent.h"

void UUpgradeSlot::NativePreConstruct()
{
	Super::NativePreConstruct();

	ApplyDesignTimeSettings();
}

void UUpgradeSlot::NativeConstruct()
{
	Super::NativeConstruct();
}

void UUpgradeSlot::NativeDestruct()
{
	StopPurchaseFeedback();
	Super::NativeDestruct();
}

int32 UUpgradeSlot::NativePaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry,
	const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements,
	int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const
{
	const int32 DrawLayer = Super::NativePaint(Args, AllottedGeometry, MyCullingRect,
		OutDrawElements, LayerId, InWidgetStyle, bParentEnabled);
	if (!bPurchaseFeedbackActive || bPurchaseVisualsSuppressed || !IconImage
		|| !IconImage->IsVisible() || PurchaseFeedbackElapsed >= .42f)
	{
		return DrawLayer;
	}
	const FGeometry IconGeometry = IconImage->GetCachedGeometry();
	const FVector2D Size = IconGeometry.GetLocalSize();
	if (Size.X <= 0.f || Size.Y <= 0.f) return DrawLayer;
	const float Opacity = FMath::Sin(PI * FMath::Clamp(PurchaseFeedbackElapsed / .42f, 0.f, 1.f))
		* .8f * InWidgetStyle.GetColorAndOpacityTint().A;
	const FVector2D Centers[] = {
		AllottedGeometry.AbsoluteToLocal(IconGeometry.LocalToAbsolute(Size * FVector2D(.2f, .22f))),
		AllottedGeometry.AbsoluteToLocal(IconGeometry.LocalToAbsolute(Size * FVector2D(.76f, .18f))),
		AllottedGeometry.AbsoluteToLocal(IconGeometry.LocalToAbsolute(Size * FVector2D(.82f, .72f)))
	};
	const double Radius = FMath::Clamp(FMath::Min(Size.X, Size.Y) * .06, 4.0, 8.0);
	for (int32 Index = 0; Index < 3; ++Index)
	{
		const FLinearColor Color = FLinearColor::FromSRGBColor(Index == 1
			? FColor(255, 215, 130) : FColor(255, 247, 222)).CopyWithNewOpacity(Opacity);
		TArray<FVector2D> Stroke;
		Stroke.Add(Centers[Index] + FVector2D(-Radius, 0.f));
		Stroke.Add(Centers[Index] + FVector2D(Radius, 0.f));
		FSlateDrawElement::MakeLines(OutDrawElements, DrawLayer + 1, AllottedGeometry.ToPaintGeometry(),
			Stroke, ESlateDrawEffect::None, Color, true, 1.5f);
		Stroke.Reset();
		Stroke.Add(Centers[Index] + FVector2D(0.f, -Radius));
		Stroke.Add(Centers[Index] + FVector2D(0.f, Radius));
		FSlateDrawElement::MakeLines(OutDrawElements, DrawLayer + 1, AllottedGeometry.ToPaintGeometry(),
			Stroke, ESlateDrawEffect::None, Color, true, 1.5f);
	}
	return DrawLayer + 1;
}

void UUpgradeSlot::ApplyDesignTimeSettings()
{
	if (IconPlate && IconPlateMaterialOverride)
	{
		IconPlate->SetStyle(nullptr);
		IconPlate->SetBrushFromMaterial(IconPlateMaterialOverride);
	}

	// 아이콘 설정
	if (IconImage && Icon.ToSoftObjectPath().IsValid())
	{
		UTexture2D* IconTexture = Icon.LoadSynchronous();
		if (IconTexture)
		{
			IconImage->SetBrushFromTexture(IconTexture);
		}
	}

	// 제목 텍스트 설정
	if (DescriptionText)
	{
		DescriptionText->SetText(Description);
	}

	// 설명 텍스트 설정
	if (SubDescriptionText)
	{
		if (SubDescription.IsEmpty())
		{
			SubDescriptionText->SetVisibility(ESlateVisibility::Collapsed);
		}
		else
		{
			SubDescriptionText->SetText(SubDescription);
			SubDescriptionText->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
		}
	}

	// 잠금 조건 텍스트 설정
	if (LockConditionTextBlock)
	{
		LockConditionTextBlock->SetText(LockConditionText);
	}

	// 잠금 상태 미리보기 (에디터용)
	if (LockedBorder)
	{
		LockedBorder->SetVisibility(bPreviewLocked ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
	}

	if (LockedOverlay)
	{
		LockedOverlay->SetVisibility(bPreviewLocked ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
	}
	ApplyValueRowLockVisibility(bPreviewLocked);

	// 버튼 텍스트 설정
	if (UpgradeBtn && !ButtonText.IsEmpty())
	{
		UpgradeBtn->SetButtonText(ButtonText);
	}

	// 부가 병기는 값 주입 전까지 숨김 (금고 외 슬롯은 계속 숨김 유지)
	if (SecondaryValueText)
	{
		SecondaryValueText->SetVisibility(ESlateVisibility::Collapsed);
	}
}

void UUpgradeSlot::ApplyValueRowLockVisibility(bool bIsLocked)
{
	if (!bHideValuesWhenLocked || !CurrentValueText)
	{
		return;
	}
	// 현재 값·화살표·다음 값·증가분은 한 행(부모 상자)에 묶여 있다 ― Hidden 이라 행 높이는 그대로
	if (UPanelWidget* ValueRow = CurrentValueText->GetParent())
	{
		ValueRow->SetVisibility(bIsLocked ? ESlateVisibility::Hidden : ESlateVisibility::SelfHitTestInvisible);
	}
}

void UUpgradeSlot::SetSecondaryAnnotation(const FText& InText)
{
	if (!SecondaryValueText)
	{
		return;
	}
	if (InText.IsEmpty())
	{
		SecondaryValueText->SetVisibility(ESlateVisibility::Collapsed);
	}
	else
	{
		SecondaryValueText->SetText(InText);
		SecondaryValueText->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
	}
}

void UUpgradeSlot::SetLevelBadgeOverride(const FText& InText)
{
	LevelBadgeOverride = InText;
}

void UUpgradeSlot::UpdateInfo(int32 Level, float CurrentValue, float NextValue, int64 Cost, bool bIsLocked, int32 MaxLevel)
{
	UpdateInfo(Level, CurrentValue, NextValue, Cost, bIsLocked, MaxLevel,
		/*bBulkMode=*/false, /*BulkCount=*/1, /*BulkTotalCost=*/Cost, /*AvailableAmount=*/0);
}

void UUpgradeSlot::UpdateInfo(int32 Level, float CurrentValue, float NextValue, int64 Cost, bool bIsLocked, int32 MaxLevel,
	bool bBulkMode, int32 BulkCount, int64 BulkTotalCost, int64 AvailableAmount)
{
	const bool bIsMaxLevel = (MaxLevel > 0 && Level >= MaxLevel);

	// 레벨 텍스트 업데이트
	if (LevelText)
	{
		if (!LevelBadgeOverride.IsEmpty())
		{
			LevelText->SetText(LevelBadgeOverride);
		}
		else if (MaxLevel > 0)
		{
			// 최대 레벨 정보가 있으면 "Lv.현재레벨 / 최대레벨" 형식으로 표시
			LevelText->SetText(FText::Format(
				FText::FromString(TEXT("Lv.{0} / {1}")), Level, MaxLevel));
		}
		else
		{
			// 최대 레벨 정보가 없으면 기존 형식 유지
			LevelText->SetText(FText::Format(
				FText::FromString(TEXT("Lv.{0}")), Level));
		}
	}

	auto FormatNumber = [this](float Value) -> FText
	{
		// Small percentage gains keep their precision even when totals use compact notation.
		if (bAbbreviateValue && (ValueUnit != TEXT("%") || FMath::Abs(Value) >= 10.f))
		{
			// 금액 슬롯은 1만 미만에서도 원 아래 소수를 내지 않는다(1만 이상 경로와 같은 내림)
			return bIsInteger
				? UGlobalUtilFunctions::AbbreviateNumber(static_cast<int64>(FMath::FloorToDouble(Value)))
				: UGlobalUtilFunctions::AbbreviateNumberFloat(Value);
		}
		return bIsInteger
			? FText::AsNumber(FMath::RoundToInt(Value))
			: FText::AsNumber(Value, &FNumberFormattingOptions::DefaultNoGrouping());
	};

	auto FormatValue = [this, &FormatNumber](float Value, const TCHAR* Format)
	{
		return FText::Format(FText::FromString(Format),
			FText::FromString(ValuePrefix), FormatNumber(Value), FText::FromString(ValueUnit));
	};

	// 현재 값 업데이트
	if (CurrentValueText)
	{
		CurrentValueText->SetText(FormatValue(CurrentValue, TEXT("{0}{1}{2} ")));
	}

	// 다음 레벨 값 업데이트
	if (NextValueText)
	{
		NextValueText->SetText(FormatValue(NextValue, TEXT("{0}{1}{2}")));
	}

	// 증가분 표기 — 원시값 두 개만으론 "나아지고 있는지" 가 안 읽힌다
	if (DeltaValueText)
	{
		const float Delta = NextValue - CurrentValue;
		// 임계값 = AsNumber 기본 소수 3자리의 반올림 경계. 이보다 작으면 "(+0)" 이라는 거짓말이 찍힌다
		if (!bShowDelta || bIsMaxLevel || FMath::IsNearlyZero(Delta, 5.e-4f))
		{
			DeltaValueText->SetVisibility(ESlateVisibility::Collapsed);
			CachedDeltaString.Reset();
		}
		else
		{
			const float AbsDelta = FMath::Abs(Delta);
			const FString NumberPart = FormatNumber(AbsDelta).ToString();

			const FString NewDelta = FString::Printf(TEXT("(%s%s%s)"),
				Delta > 0.f ? TEXT("+") : TEXT("-"), *NumberPart, *ValueUnit);

			if (NewDelta != CachedDeltaString)
			{
				CachedDeltaString = NewDelta;
				DeltaValueText->SetText(FText::FromString(NewDelta));
			}
			DeltaValueText->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
		}
	}

	// 잠금 상태 UI 업데이트
	if (LockConditionTextBlock)
	{
		LockConditionTextBlock->SetText(LockConditionText);
	}
	if (LockedBorder)
	{
		LockedBorder->SetVisibility(bIsLocked ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
	}

	if (LockedOverlay)
	{
		LockedOverlay->SetVisibility(bIsLocked ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
	}
	ApplyValueRowLockVisibility(bIsLocked);

	// 비용 업데이트 및 활성화/비활성화 (UpgradeBtnWidget 사용)
	if (UpgradeBtn)
	{
		UpgradeBtn->SetMaxLevelState(bIsMaxLevel);

		// 벌크 모드는 버튼 비용/부족 판정/부족 토스트 전부 합산 비용 기준
		const int64 ButtonCost = bBulkMode ? BulkTotalCost : Cost;

		if (bIsMaxLevel || bIsLocked)
		{
			// MAX/잠금은 무조건 비활성화, 비용은 체크 안함 (MAX 는 비용 행 자체가 Collapsed)
			UpgradeBtn->SetLockedState(true);
			UpgradeBtn->SetCost(ButtonCost, CostResourceType, false);
		}
		else
		{
			// 자금 부족은 잠금 축을 건드리지 않으므로, 잠금 해제 복귀는 여기서 명시적으로
			UpgradeBtn->SetLockedState(false);
			UpgradeBtn->SetCost(ButtonCost, CostResourceType, true);
		}
	}
}

void UUpgradeSlot::SetPunchSuppressed(bool bSuppressed)
{
	if (UpgradeBtn)
	{
		UpgradeBtn->SetPunchSuppressed(bSuppressed);
	}
}

void UUpgradeSlot::SetIconTexture(UTexture2D* InTexture)
{
	if (!IconImage)
	{
		return;
	}

	if (InTexture)
	{
		IconImage->SetBrushFromTexture(InTexture);
		IconImage->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
	}
	else
	{
		IconImage->SetBrush(FSlateBrush());
		IconImage->SetVisibility(ESlateVisibility::Collapsed);
	}
}

void UUpgradeSlot::SetIconPlateMaterial(UMaterialInterface* InMaterial)
{
	IconPlateMaterialOverride = InMaterial;
	if (IconPlate && IconPlateMaterialOverride)
	{
		IconPlate->SetStyle(nullptr);
		IconPlate->SetBrushFromMaterial(IconPlateMaterialOverride);
	}
}

void UUpgradeSlot::SetRuntimePresentation(const FText& InTitle, const FText& InDescription,
	EResourceType InCostResourceType)
{
	Description = InTitle;
	SubDescription = InDescription;
	CostResourceType = InCostResourceType;

	if (DescriptionText)
	{
		DescriptionText->SetText(Description);
	}

	if (SubDescriptionText)
	{
		SubDescriptionText->SetText(SubDescription);
		SubDescriptionText->SetVisibility(SubDescription.IsEmpty()
			? ESlateVisibility::Collapsed
			: ESlateVisibility::SelfHitTestInvisible);
	}
}

void UUpgradeSlot::PlayUpgradeEffect(bool bPlaySound)
{
	if (UpgradeNiagaraEffect)
	{
		UpgradeNiagaraEffect->DeactivateSystem();
		UpgradeNiagaraEffect->ActivateSystem(true);
	}

	if (!bPlaySound)
	{
		return;
	}

	PlayUpgradeSound();
}

void UUpgradeSlot::PlayUpgradeSound()
{
	if (UGameInstance* GI = GetGameInstance())
	{
		if (USoundManagerSubsystem* SM = GI->GetSubsystem<USoundManagerSubsystem>())
		{
			SM->PlayUISound(CGUISoundTags::UpgradeSuccess);
		}
	}
}

void UUpgradeSlot::PlayPurchaseFeedback(bool bPlaySound)
{
	if (bPurchaseFeedbackActive || !GetWorld()) return;
	bPurchaseFeedbackActive = true;
	bPurchaseVisualsSuppressed = USettingsManagerSubsystem::IsReduceMotion(this);
	PurchaseFeedbackStartTime = GetWorld()->GetTimeSeconds();
	PurchaseFeedbackElapsed = 0.f;
	if (bPurchaseVisualsSuppressed)
	{
		if (bPlaySound) PlayUpgradeSound();
	}
	else
	{
		bPurchaseNiagaraActivated = UpgradeNiagaraEffect != nullptr;
		PlayUpgradeEffect(bPlaySound);
	}
	if (!bPurchaseVisualsSuppressed)
	{
		if (IconImage)
		{
			IconOriginalTransform = IconImage->GetRenderTransform();
			IconOriginalPivot = IconImage->GetRenderTransformPivot();
			IconImage->SetRenderTransformPivot(FVector2D(.5f, .5f));
			bIconFeedbackCaptured = true;
		}
		PlayCurrentValuePulse();
	}
	GetWorld()->GetTimerManager().SetTimer(PurchaseFeedbackTimer, this,
		&UUpgradeSlot::TickPurchaseFeedback, .016f, true);
	TickPurchaseFeedback();
}

void UUpgradeSlot::TickPurchaseFeedback()
{
	if (!GetWorld())
	{
		StopPurchaseFeedback();
		return;
	}
	PurchaseFeedbackElapsed = static_cast<float>(GetWorld()->GetTimeSeconds() - PurchaseFeedbackStartTime);
	if (!bPurchaseVisualsSuppressed && USettingsManagerSubsystem::IsReduceMotion(this))
	{
		bPurchaseVisualsSuppressed = true;
		if (bIconFeedbackCaptured && IconImage)
		{
			IconImage->SetRenderTransform(IconOriginalTransform);
			IconImage->SetRenderTransformPivot(IconOriginalPivot);
		}
		bIconFeedbackCaptured = false;
		StopCurrentValuePulse();
		if (bPurchaseNiagaraActivated && UpgradeNiagaraEffect)
		{
			UpgradeNiagaraEffect->DeactivateSystem();
			if (UNiagaraUIComponent* ParticleComponent = UpgradeNiagaraEffect->GetNiagaraComponent())
			{
				ParticleComponent->DeactivateImmediate();
			}
		}
		bPurchaseNiagaraActivated = false;
	}
	if (PurchaseFeedbackElapsed >= .42f)
	{
		StopPurchaseFeedback();
		return;
	}
	if (!bPurchaseVisualsSuppressed && bIconFeedbackCaptured && IconImage)
	{
		const float T = FMath::Clamp(PurchaseFeedbackElapsed / .28f, 0.f, 1.f);
		FWidgetTransform Transform = IconOriginalTransform;
		Transform.Scale *= 1.f + .1f * FMath::Sin(PI * T);
		IconImage->SetRenderTransform(Transform);
	}
	Invalidate(EInvalidateWidgetReason::Paint);
}

void UUpgradeSlot::StopPurchaseFeedback()
{
	if (GetWorld()) GetWorld()->GetTimerManager().ClearTimer(PurchaseFeedbackTimer);
	if (bIconFeedbackCaptured && IconImage)
	{
		IconImage->SetRenderTransform(IconOriginalTransform);
		IconImage->SetRenderTransformPivot(IconOriginalPivot);
	}
	if (bPurchaseNiagaraActivated && UpgradeNiagaraEffect)
	{
		UpgradeNiagaraEffect->DeactivateSystem();
		if (UNiagaraUIComponent* ParticleComponent = UpgradeNiagaraEffect->GetNiagaraComponent())
		{
			ParticleComponent->DeactivateImmediate();
		}
	}
	StopCurrentValuePulse();
	bPurchaseFeedbackActive = false;
	bPurchaseVisualsSuppressed = false;
	bIconFeedbackCaptured = false;
	bPurchaseNiagaraActivated = false;
	PurchaseFeedbackElapsed = 0.f;
	Invalidate(EInvalidateWidgetReason::Paint);
}

void UUpgradeSlot::PlayCurrentValuePulse()
{
	if (!CurrentValueText || !GetWorld() || USettingsManagerSubsystem::IsReduceMotion(this)
		|| bCurrentValuePulseActive) return;
	CurrentValueOriginalTransform = CurrentValueText->GetRenderTransform();
	CurrentValueOriginalPivot = CurrentValueText->GetRenderTransformPivot();
	CurrentValueText->SetRenderTransformPivot(FVector2D(.5f, .5f));
	bCurrentValuePulseActive = true;
	CurrentValuePulseElapsed = 0.f;
	CurrentValuePulseStartTime = GetWorld()->GetTimeSeconds();
	GetWorld()->GetTimerManager().SetTimer(CurrentValuePulseTimer, this,
		&UUpgradeSlot::TickCurrentValuePulse, .016f, true);
	TickCurrentValuePulse();
}

void UUpgradeSlot::TickCurrentValuePulse()
{
	if (!CurrentValueText || !GetWorld() || USettingsManagerSubsystem::IsReduceMotion(this))
	{
		StopCurrentValuePulse();
		return;
	}
	CurrentValuePulseElapsed = static_cast<float>(GetWorld()->GetTimeSeconds() - CurrentValuePulseStartTime);
	constexpr float Duration = .28f;
	if (CurrentValuePulseElapsed >= Duration)
	{
		StopCurrentValuePulse();
		return;
	}
	const float T = CurrentValuePulseElapsed / Duration;
	const float Scale = 1.f + .12f * FMath::Sin(PI * T);
	FWidgetTransform Transform = CurrentValueOriginalTransform;
	Transform.Scale *= Scale;
	CurrentValueText->SetRenderTransform(Transform);
}

void UUpgradeSlot::StopCurrentValuePulse()
{
	if (GetWorld()) GetWorld()->GetTimerManager().ClearTimer(CurrentValuePulseTimer);
	if (bCurrentValuePulseActive && CurrentValueText)
	{
		CurrentValueText->SetRenderTransform(CurrentValueOriginalTransform);
		CurrentValueText->SetRenderTransformPivot(CurrentValueOriginalPivot);
	}
	CurrentValuePulseElapsed = 0.f;
	bCurrentValuePulseActive = false;
}

UButton* UUpgradeSlot::GetRawButton() const
{
	return UpgradeBtn ? UpgradeBtn->GetButton() : nullptr;
}
