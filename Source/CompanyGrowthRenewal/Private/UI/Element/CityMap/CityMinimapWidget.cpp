#include "UI/Element/CityMap/CityMinimapWidget.h"
#include "UI/Element/CityMap/CityMapViewWidget.h"

#include "Enum/WidgetType.h"
#include "Manager/CityMapSubsystem.h"
#include "Manager/SettingsManagerSubsystem.h"
#include "Manager/SoundManagerSubsystem.h"
#include "Manager/TableManagerSubsystem.h"
#include "Manager/UIManagerSubsystem.h"
#include "Player/MainMapPlayerController.h"
#include "UI/Element/Buttons/ButtonWidget.h"
#include "UI/UIBase.h"
#include "UI/UISoundTags.h"
#include "Utils/FWidgetAnimationUtils.h"
#include "Components/Button.h"
#include "Components/Image.h"
#include "Components/RetainerBox.h"
#include "Widgets/SWidget.h"
#include "Components/TextBlock.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"

namespace
{
	constexpr float FoldDuration = 0.2f;
	constexpr float FoldStartScale = 0.94f;
}

void UCityMinimapWidget::ApplyBadgeState(UWidget& Badge, UTextBlock& Text, int32 BuyableCount, int32 DemolishCount)
{
	const int32 TotalCount = FMath::Max(0, BuyableCount) + FMath::Max(0, DemolishCount);
	Badge.SetVisibility(TotalCount > 0 ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
	Text.SetText(TotalCount > 0 ? FText::AsNumber(TotalCount) : FText::GetEmpty());
}

UWidget* UCityMinimapWidget::GetOpenMapGuideTarget() const
{
	if (!MapSource.IsValid() || !MapSource->IsActive() || CurrentPromptCount > 0 || !GetIsEnabled() ||
		GetVisibility() != ESlateVisibility::SelfHitTestInvisible) return nullptr;

	const bool bFolded = FoldedRoot && FoldedRoot->IsVisible();
	if (!bFolded && (!ExpandedRoot || !ExpandedRoot->IsVisible())) return nullptr;
	UWidget* Target = bFolded ? static_cast<UWidget*>(FoldedButton.Get()) : static_cast<UWidget*>(OpenButton.Get());
	return Target && Target->IsVisible() && Target->GetIsEnabled() ? Target : nullptr;
}

void UCityMinimapWidget::NativeConstruct()
{
	Super::NativeConstruct();

	FoldButton->OnClicked().AddUObject(this, &ThisClass::HandleFoldClicked);
	FoldedButton->OnClicked().AddUObject(this, &ThisClass::HandleUnfoldClicked);
	OpenButton->OnClicked.AddDynamic(this, &ThisClass::HandleOpenClicked);

	if (UWorld* CurrentWorld = GetWorld())
	{
		MapSource = CurrentWorld->GetSubsystem<UCityMapSubsystem>();
		if (UCityMapSubsystem* Map = MapSource.Get())
		{
			MapChangedHandle = Map->OnChanged.AddUObject(this, &ThisClass::HandleMapChanged);
		}
	}

	if (UGameInstance* GameInstance = GetGameInstance())
	{
		if (const UUIManagerSubsystem* UIMgr = GameInstance->GetSubsystem<UUIManagerSubsystem>())
		{
			if (UUIBase* UIBase = UIMgr->GetUIBase())
			{
				PromptSource = UIBase;
				PromptCountHandle = UIBase->OnPromptCountChanged.AddUObject(this, &ThisClass::HandlePromptCountChanged);
				CurrentPromptCount = UIBase->GetPromptStackCount();
			}
		}
	}

	ApplyFoldState(false);
	RefreshCounts();
	RefreshVisibility();
}

void UCityMinimapWidget::NativeDestruct()
{
	if (FoldButton) FoldButton->OnClicked().RemoveAll(this);
	if (FoldedButton) FoldedButton->OnClicked().RemoveAll(this);
	if (OpenButton) OpenButton->OnClicked.RemoveDynamic(this, &ThisClass::HandleOpenClicked);
	if (UCityMapSubsystem* Map = MapSource.Get()) Map->OnChanged.Remove(MapChangedHandle);
	if (UUIBase* UIBase = PromptSource.Get()) UIBase->OnPromptCountChanged.Remove(PromptCountHandle);
	MapSource.Reset();
	PromptSource.Reset();
	bFoldAnimationPlaying = false;
	Super::NativeDestruct();
}

void UCityMinimapWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);
	if (!bFoldAnimationPlaying) return;

	FoldAnimationTime = FMath::Min(FoldDuration, FoldAnimationTime + InDeltaTime);
	const float Alpha = FWidgetAnimationUtils::EaseOutQuad(FoldAnimationTime / FoldDuration);
	const float Scale = FMath::Lerp(FoldStartScale, 1.f, Alpha);
	UWidget* IncomingRoot = FoldedRoot->GetVisibility() == ESlateVisibility::Collapsed ? ExpandedRoot.Get() : FoldedRoot.Get();
	IncomingRoot->SetRenderScale(FVector2D(Scale));
	IncomingRoot->SetRenderOpacity(Alpha);
	bFoldAnimationPlaying = FoldAnimationTime < FoldDuration;
}

void UCityMinimapWidget::HandleMapChanged()
{
	RefreshCounts();
	RefreshVisibility();
}

void UCityMinimapWidget::HandlePromptCountChanged(int32 PromptCount)
{
	CurrentPromptCount = PromptCount;
	RefreshVisibility();
}

void UCityMinimapWidget::RefreshVisibility()
{
	const UCityMapSubsystem* Map = MapSource.Get();
	if (!Map || !Map->IsActive())
	{
		SetVisibility(ESlateVisibility::Collapsed);
		return;
	}
	const bool bWasHidden = GetVisibility() == ESlateVisibility::Hidden;
	SetVisibility(CurrentPromptCount > 0 ? ESlateVisibility::Hidden : ESlateVisibility::SelfHitTestInvisible);
	if (bWasHidden && CurrentPromptCount == 0 && MapView)
	{
		// 창 뒤의 투명한 지도 캐시를 재사용하지 않도록 복귀 때 안팎을 함께 다시 그린다.
		if (const TSharedPtr<SWidget> MapSlate = MapView->GetCachedWidget())
		{
			MapSlate->Invalidate(EInvalidateWidgetReason::Paint);
		}
		if (const URetainerBox* MapRetainer = Cast<URetainerBox>(MapView->GetParent()))
		{
			if (const TSharedPtr<SWidget> RetainerSlate = MapRetainer->GetCachedWidget())
			{
				RetainerSlate->Invalidate(EInvalidateWidgetReason::Paint);
			}
		}
	}
}

void UCityMinimapWidget::RefreshCounts()
{
	const UCityMapSubsystem* Map = MapSource.Get();
	const int32 BuyableCount = Map ? Map->GetBuyablePlotCount() : 0;
	const int32 DemolishCount = Map ? Map->GetDemolishCount() : 0;
	BuyableCountText->SetText(FText::AsNumber(BuyableCount));
	DemolishCountText->SetText(FText::AsNumber(DemolishCount));
	ApplyBadgeState(*BadgeRoot, *BadgeText, BuyableCount, DemolishCount);
}

void UCityMinimapWidget::ApplyFoldState(bool bAnimate)
{
	const UGameInstance* GameInstance = GetGameInstance();
	const USettingsManagerSubsystem* Settings = GameInstance ? GameInstance->GetSubsystem<USettingsManagerSubsystem>() : nullptr;
	const bool bFolded = Settings && Settings->IsCityMinimapFolded();
	UWidget* IncomingRoot = bFolded ? FoldedRoot.Get() : ExpandedRoot.Get();
	UWidget* OutgoingRoot = bFolded ? ExpandedRoot.Get() : FoldedRoot.Get();
	OutgoingRoot->SetVisibility(ESlateVisibility::Collapsed);
	IncomingRoot->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
	bFoldAnimationPlaying = bAnimate && !USettingsManagerSubsystem::IsReduceMotion(this);
	FoldAnimationTime = 0.f;
	IncomingRoot->SetRenderScale(FVector2D(bFoldAnimationPlaying ? FoldStartScale : 1.f));
	IncomingRoot->SetRenderOpacity(bFoldAnimationPlaying ? 0.f : 1.f);
}

void UCityMinimapWidget::HandleFoldClicked()
{
	if (UGameInstance* GameInstance = GetGameInstance())
	{
		if (USettingsManagerSubsystem* Settings = GameInstance->GetSubsystem<USettingsManagerSubsystem>())
		{
			Settings->SetCityMinimapFolded(true);
			Settings->SaveSettings();
			ApplyFoldState(true);
		}
	}
}

void UCityMinimapWidget::HandleUnfoldClicked()
{
	if (UGameInstance* GameInstance = GetGameInstance())
	{
		if (USettingsManagerSubsystem* Settings = GameInstance->GetSubsystem<USettingsManagerSubsystem>())
		{
			Settings->SetCityMinimapFolded(false);
			Settings->SaveSettings();
			ApplyFoldState(true);
		}
	}
}

void UCityMinimapWidget::HandleOpenClicked()
{
	if (!MapSource.IsValid() || !MapSource->IsActive()) return;
	UGameInstance* GameInstance = GetGameInstance();
	UUIManagerSubsystem* UIMgr = GameInstance ? GameInstance->GetSubsystem<UUIManagerSubsystem>() : nullptr;
	UUIBase* UIBase = UIMgr ? UIMgr->GetUIBase() : nullptr;
	UTableManagerSubsystem* Tables = GameInstance ? GameInstance->GetSubsystem<UTableManagerSubsystem>() : nullptr;
	if (!UIBase || !Tables || UIBase->GetPromptStackCount() > 0) return;

	const TSubclassOf<UUserWidget> PanelClass = Tables->GetWidgetClass(EWidgetType::CityMapPanel);
	if (!PanelClass)
	{
		UE_LOG(LogTemp, Warning, TEXT("[CityMinimap] CityMapPanel class is missing from DT_WidgetClass"));
		return;
	}
	if (!UIBase->PushPromptClass(TSubclassOf<UCommonActivatableWidget>(PanelClass))) return;

	if (USoundManagerSubsystem* Sounds = GameInstance->GetSubsystem<USoundManagerSubsystem>())
	{
		Sounds->PlayUISound(CGUISoundTags::ButtonClick);
	}
	if (UWorld* CurrentWorld = GetWorld())
	{
		if (AMainMapPlayerController* PC = Cast<AMainMapPlayerController>(CurrentWorld->GetFirstPlayerController()))
		{
			PC->GoToUIMode();
		}
	}
}
