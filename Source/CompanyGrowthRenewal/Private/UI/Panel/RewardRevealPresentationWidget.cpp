#include "UI/Panel/RewardRevealPresentationWidget.h"

#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/VerticalBoxSlot.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Blueprint/WidgetTree.h"
#include "CommonTextBlock.h"
#include "Engine/GameInstance.h"
#include "Engine/Texture2D.h"
#include "HAL/IConsoleManager.h"
#include "UObject/ConstructorHelpers.h"

#include "UI/Element/Cards/ItemCardSlotWidget.h"
#include "UI/Element/Buttons/ButtonWidget.h"
#include "UI/Element/Common/RewardChipUtils.h"
#include "Manager/TableManagerSubsystem.h"
#include "Manager/SoundManagerSubsystem.h"
#include "Table/ResourceInfo.h"
#include "Table/ShopItemTable.h"
#include "Global/GlobalUtilFunctions.h"
#include "Utils/FWidgetAnimationUtils.h"

namespace RewardRevealToastPrivate
{
#if !UE_BUILD_SHIPPING
	TAutoConsoleVariable<float> CVarRewardToastTimeScale(
		TEXT("cg.RewardToast.TimeScale"), 1.f,
		TEXT("보상 토스트 움직임 배속 (개발 확인용, 0.25 = 4배 느리게)"));
	TAutoConsoleVariable<float> CVarRewardToastFreezeAt(
		TEXT("cg.RewardToast.FreezeAt"), -1.f,
		TEXT("0 이상이면 보상 토스트를 그 시각(초)의 장면에 멈춘다 (캡처용, -1 = 끔)"));
#endif

	void ApplyToastPose(UWidget* Target, const FWidgetTransform& Base, const RewardToastMotion::FPose& Pose)
	{
		if (!Target)
		{
			return;
		}
		FWidgetTransform Xf = Base;
		Xf.Translation += FVector2D(Pose.Offset);
		Xf.Scale *= FVector2D(Pose.Scale);
		Target->SetRenderTransform(Xf);
		Target->SetRenderOpacity(Pose.Opacity);
	}
}

URewardRevealPresentationWidget::URewardRevealPresentationWidget(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	// 박스 WBP 하드 참조 — 쿠킹 안전 (가챠 리빌 위젯 패턴)
	static ConstructorHelpers::FClassFinder<UUserWidget> BoxFinder(
		TEXT("/Game/CompanyGrowth/UI/Elements/Cards/UIE_ItemCard_QtyBelow"));
	if (BoxFinder.Succeeded())
	{
		BoxWidgetClass = BoxFinder.Class;
	}

	// 토스트 변형 — 검은 밴드 위 기준 (수량필 S3 #2A3447 / 카드↔수량 간격 / 글자 크기 자체 보유)
	static ConstructorHelpers::FClassFinder<UUserWidget> ToastBoxFinder(
		TEXT("/Game/CompanyGrowth/UI/Elements/Cards/UIE_ItemCard_QtyBelow_Toast"));
	if (ToastBoxFinder.Succeeded())
	{
		ToastBoxWidgetClass = ToastBoxFinder.Class;
	}
}

void URewardRevealPresentationWidget::SetupRewards(
	const TArray<FMissionReward>& InRewards,
	const FText& InTitle,
	bool bInToastMode,
	bool bInShowToastTitle)
{
	bPackageMode = false;
	bToastMode = bInToastMode;
	HoldDelay = AutoCloseDelay;
	ToastClock = -1.f;
	ToastLayoutWaitTicks = 0;
	bToastSoundPlayed = false;

	// 토스트는 게임 입력을 막지 않는다. SelfHitTestInvisible 은 자식(카드 내부 버튼)이 클릭을 삼켜
	// 아래 월드 입력을 가로채므로 부족하다 — 자식까지 통과시키는 HitTestInvisible 이어야 한다.
	// WBP 에서 유실돼도 동작이 깨지지 않도록 코드에서 못박는다 (RewardClaimSplashWidget 선례).
	if (bToastMode)
	{
		SetVisibility(ESlateVisibility::HitTestInvisible);
	}

	if (TitleText)
	{
		// 토스트는 기본으로 타이틀을 접는다 — 미션 카드를 방금 탭한 직후라 맥락이 이미 명확하고,
		// 한 줄이 빠지면 밴드가 세로로 짧아져 화면을 덜 가린다.
		if (bToastMode && !bToastShowTitle && !bInShowToastTitle)
		{
			TitleText->SetVisibility(ESlateVisibility::Collapsed);
		}
		else
		{
			TitleText->SetVisibility(ESlateVisibility::HitTestInvisible);
			TitleText->SetText(InTitle.IsEmpty() ? NSLOCTEXT("Reward", "RewardTitle", "보상 획득!") : InTitle);
		}
	}

	if (!BoxRow)
	{
		// 여기서 그냥 return 하면 홀드/페이드 타이머가 하나도 안 서서 위젯이 영원히 안 닫힌다
		// (모달이면 딤이 박혀 게임 입력 영구 차단). 스스로 물러나게 한다.
		UE_LOG(LogTemp, Warning, TEXT("[RewardReveal] BoxRow 바인딩 없음 — 보상 표시 생략하고 즉시 닫음"));
		BeginClose();
		return;
	}
	BoxRow->ClearChildren();
	Boxes.Reset();

	UTableManagerSubsystem* TableMgr = GetGameInstance() ? GetGameInstance()->GetSubsystem<UTableManagerSubsystem>() : nullptr;

	for (const FMissionReward& R : InRewards)
	{
		// 자원(돈/다이아) 박스 — 툴팁 = 재화 이름/설명 (FResourceInfo)
		if (R.ResourceType != EResourceType::None && R.Amount > 0 && TableMgr)
		{
			bool bFound = false;
			const FResourceInfo Info = TableMgr->GetResourceInfo(R.ResourceType, bFound);
			UTexture2D* Icon = (bFound && !Info.Icon.IsNull()) ? Info.Icon.LoadSynchronous() : nullptr;
			// "+" 접두는 2026-07-27 사용자 기각 — 아이콘이 이미 재화를 말하고 보상 맥락이라 군더더기.
			MakeBox(Icon, UGlobalUtilFunctions::AbbreviateNumber(R.Amount), Info.DisplayName, Info.Description);
		}
		// 아이템(채용권 등) 박스 — 툴팁 = 아이템 이름 (DT_ShopItem, 설명 컬럼 없음)
		if (R.ItemType != EItemType::None && R.ItemAmount > 0 && TableMgr)
		{
			bool bFound = false;
			UObject* Icon = TableMgr->GetItemIconResource(R.ItemType, bFound);
			CGRewardChip::FDisplayEntry NameEntry;
			NameEntry.ItemType = R.ItemType;
			const FText ItemName = CGRewardChip::ResolveDisplayName(GetGameInstance(), NameEntry);
			MakeBox(Icon, FText::Format(NSLOCTEXT("Reward", "Qty", "x{0}"), FText::AsNumber(R.ItemAmount)), ItemName, FText::GetEmpty());
		}
	}

	if (bToastMode)
	{
		ToastParams.Speed = ToastMotionSpeed;
		ToastParams.Stagger = ToastStaggerSeconds;
		ToastParams.CardRise = ToastCardRisePx;
		ToastParams.CardStartScale = FMath::Min(ToastCardStartScale, 1.f);
		ToastParams.CardLandSquash = ToastCardLandSquash;
		ToastParams.Hold = ToastHoldSeconds;
		ToastParams.bCenterOut = bToastCardsFromCenter;
		ToastTimeline = RewardToastMotion::MakeTimeline(ToastParams, Boxes.Num());
		// 첫 레이아웃 전엔 띠 높이를 모르고 글자도 배치 전이라 통째로 숨겨 둔다 — 시계는 TickToastMotion 이 켠다
		SetRenderOpacity(0.f);
		AutoCloseElapsed = -1.f;
	}
	else
	{
		// 모달은 받은 보상을 첫 화면부터 전부 보인다 ― 한 장씩 띄우면 앞 몇 장만 보이고 나머지 자리가 비어 「보상이 3개뿐」으로 읽힌다
		for (UWidget* Box : Boxes)
		{
			if (Box) { Box->SetRenderOpacity(1.f); }
		}
		AutoCloseElapsed = 0.f;
	}

	// 카운트다운 초기 표시 (모달 전용 — 토스트 트리엔 CountdownText 가 없다)
	LastShownSec = FMath::CeilToInt(HoldDelay);
	if (CountdownText)
	{
		CountdownText->SetText(FText::Format(NSLOCTEXT("Reward", "Countdown", "{0}초 후 자동으로 받기"), FText::AsNumber(LastShownSec)));
	}
	if (!bToastMode && !Boxes.IsEmpty())
	{
		if (USoundManagerSubsystem* SoundMgr = GetGameInstance() ? GetGameInstance()->GetSubsystem<USoundManagerSubsystem>() : nullptr)
		{
			SoundMgr->PlaySound(TEXT("Reward_Reveal"));
		}
	}
}

void URewardRevealPresentationWidget::SetupPackageRewards(const TArray<FMissionReward>& InRewards, const FText& InTitle)
{
	SetupRewards(TArray<FMissionReward>(), InTitle);
	if (!BoxRow || !WidgetTree)
	{
		return;
	}
	bPackageMode = true;
	if (CountdownText)
	{
		CountdownText->SetVisibility(ESlateVisibility::Collapsed);
	}
	if (ReceiveButton)
	{
		ReceiveButton->SetButtonText(NSLOCTEXT("Reward", "PackageConfirm", "확인"));
	}

	BoxRow->ClearChildren();
	Boxes.Reset();
	// 받은 아이템을 가로 2줄 격자로 한눈에 보인다 — 세로 목록은 끝까지 스크롤해야 다 보였다
	UVerticalBox* RewardRows = WidgetTree->ConstructWidget<UVerticalBox>();
	UHorizontalBox* RowBoxes[2] = { WidgetTree->ConstructWidget<UHorizontalBox>(), WidgetTree->ConstructWidget<UHorizontalBox>() };
	for (UHorizontalBox* RowBox : RowBoxes)
	{
		if (UVerticalBoxSlot* RowSlot = RewardRows->AddChildToVerticalBox(RowBox))
		{
			RowSlot->SetHorizontalAlignment(HAlign_Center);
			RowSlot->SetPadding(FMargin(0.f, 10.f));
		}
	}
	if (PackageScrollCap)
	{
		PackageScrollCap->ClearChildren();
		PackageScrollCap->AddChild(RewardRows);
		BoxRow->AddChildToHorizontalBox(PackageScrollCap);
	}
	else
	{
		BoxRow->AddChildToHorizontalBox(RewardRows);
	}

	struct FPackageEntry
	{
		UObject* Icon = nullptr;
		FText Amount;
		FText Name;
		FText Description;
	};
	TArray<FPackageEntry> Entries;
	UTableManagerSubsystem* TableMgr = GetGameInstance() ? GetGameInstance()->GetSubsystem<UTableManagerSubsystem>() : nullptr;
	auto AddRewardEntry = [&Entries](UObject* Icon, const FText& Amount, const FText& Name, const FText& Description)
	{
		Entries.Add({ Icon, Amount, Name, Description });
	};

	TMap<EResourceType, int64> ResourceTotals;
	TArray<EResourceType> ResourceOrder;
	TMap<EItemType, int64> ItemTotals;
	TArray<EItemType> ItemOrder;
	for (const FMissionReward& Reward : InRewards)
	{
		if (Reward.ResourceType != EResourceType::None && Reward.Amount > 0)
		{
			if (!ResourceTotals.Contains(Reward.ResourceType))
			{
				ResourceOrder.Add(Reward.ResourceType);
			}
			ResourceTotals.FindOrAdd(Reward.ResourceType) += Reward.Amount;
		}
		if (Reward.ItemType != EItemType::None && Reward.ItemAmount > 0)
		{
			if (!ItemTotals.Contains(Reward.ItemType))
			{
				ItemOrder.Add(Reward.ItemType);
			}
			ItemTotals.FindOrAdd(Reward.ItemType) += Reward.ItemAmount;
		}
	}
	for (EResourceType ResourceType : ResourceOrder)
	{
		bool bFound = false;
		const FResourceInfo Info = TableMgr ? TableMgr->GetResourceInfo(ResourceType, bFound) : FResourceInfo();
		UTexture2D* Icon = bFound && !Info.Icon.IsNull() ? Info.Icon.LoadSynchronous() : nullptr;
		CGRewardChip::FDisplayEntry DisplayEntry;
		DisplayEntry.ResourceType = ResourceType;
		DisplayEntry.Quantity = ResourceTotals[ResourceType];
		AddRewardEntry(Icon, FText::AsNumber(DisplayEntry.Quantity),
			CGRewardChip::ResolveDisplayName(GetGameInstance(), DisplayEntry), Info.Description);
	}
	for (EItemType ItemType : ItemOrder)
	{
		bool bFound = false;
		UObject* Icon = TableMgr ? TableMgr->GetItemIconResource(ItemType, bFound) : nullptr;
		CGRewardChip::FDisplayEntry DisplayEntry;
		DisplayEntry.ItemType = ItemType;
		DisplayEntry.Quantity = ItemTotals[ItemType];
		AddRewardEntry(Icon, FText::Format(NSLOCTEXT("Reward", "Qty", "x{0}"), FText::AsNumber(DisplayEntry.Quantity)),
			CGRewardChip::ResolveDisplayName(GetGameInstance(), DisplayEntry), FText::GetEmpty());
	}

	// 홀수면 윗줄이 하나 더 많다 (10개 = 5+5, 9개 = 5+4)
	const int32 TopRowCount = (Entries.Num() + 1) / 2;
	for (int32 Index = 0; Index < Entries.Num() && BoxWidgetClass; ++Index)
	{
		const FPackageEntry& Pending = Entries[Index];
		UItemCardSlotWidget* Card = CreateWidget<UItemCardSlotWidget>(this, BoxWidgetClass);
		if (!Card)
		{
			continue;
		}
		Card->SetIconResource(Pending.Icon);
		Card->SetLabel(Pending.Amount);
		Card->SetTooltipInfo(Pending.Name, Pending.Description, Pending.Icon, 0, 10001);
		Card->SetRenderTransformPivot(FVector2D(0.5f, 0.5f));

		UVerticalBox* Entry = WidgetTree->ConstructWidget<UVerticalBox>();
		if (UVerticalBoxSlot* CardSlot = Entry->AddChildToVerticalBox(Card))
		{
			CardSlot->SetHorizontalAlignment(HAlign_Center);
		}
		UTextBlock* NameText = WidgetTree->ConstructWidget<UTextBlock>();
		NameText->SetText(Pending.Name);
		NameText->SetAutoWrapText(true);
		NameText->SetJustification(ETextJustify::Center);
		if (CountdownText)
		{
			NameText->SetFont(CountdownText->GetFont());
			NameText->SetColorAndOpacity(CountdownText->GetColorAndOpacity());
		}
		USizeBox* NameBox = WidgetTree->ConstructWidget<USizeBox>();
		NameBox->SetWidthOverride(PackageEntryWidth);
		NameBox->AddChild(NameText);
		if (UVerticalBoxSlot* NameSlot = Entry->AddChildToVerticalBox(NameBox))
		{
			NameSlot->SetHorizontalAlignment(HAlign_Center);
			NameSlot->SetPadding(FMargin(0.f, 6.f, 0.f, 0.f));
		}
		if (UHorizontalBoxSlot* EntrySlot = RowBoxes[Index < TopRowCount ? 0 : 1]->AddChildToHorizontalBox(Entry))
		{
			EntrySlot->SetVerticalAlignment(VAlign_Top);
			EntrySlot->SetPadding(FMargin(10.f, 0.f));
		}
		Boxes.Add(Card);
	}
	if (!Boxes.IsEmpty())
	{
		if (USoundManagerSubsystem* SoundMgr = GetGameInstance() ? GetGameInstance()->GetSubsystem<USoundManagerSubsystem>() : nullptr)
		{
			SoundMgr->PlaySound(TEXT("Reward_Reveal"));
		}
	}
}

UItemCardSlotWidget* URewardRevealPresentationWidget::MakeBox(UObject* Icon, const FText& Label, const FText& TooltipName, const FText& TooltipDesc, int32 TooltipPrice)
{
	// 토스트 변형이 없으면 원본으로 폴백 (미생성 상태에서도 보상은 뜬다)
	TSubclassOf<UUserWidget> CardClass = (bToastMode && ToastBoxWidgetClass) ? ToastBoxWidgetClass : BoxWidgetClass;
	if (!CardClass || !BoxRow)
	{
		return nullptr;
	}
	UItemCardSlotWidget* Box = CreateWidget<UItemCardSlotWidget>(this, CardClass);
	if (!Box)
	{
		return nullptr;
	}
	Box->SetIconResource(Icon);
	Box->SetLabel(Label);

	// 토스트는 카드 크기/간격/필 색을 코드로 건드리지 않는다 — 전부 변형 WBP 소유.
	if (!bToastMode)
	{
		// 클릭 → 인라인 툴팁 활성화. ZOrder = 이 오버레이(10000)+1 → 딤 위로 띄움 (안 그러면 보상창 뒤에 가려짐).
		// 토스트는 HitTestInvisible 이라 클릭을 못 받는다 → 툴팁 opt-in 생략 (정확수치는 HUD 칩 클릭으로 제공).
		Box->SetTooltipInfo(TooltipName, TooltipDesc, Icon, TooltipPrice, /*ZOrder*/10001);
	}

	if (UHorizontalBoxSlot* BoxSlot = BoxRow->AddChildToHorizontalBox(Box))
	{
		BoxSlot->SetPadding(bToastMode ? FMargin(ToastCardGapPx * 0.5f, 0.f) : FMargin(12.f, 0.f));
		BoxSlot->SetVerticalAlignment(VAlign_Center);
	}
	Box->SetRenderTransformPivot(FVector2D(0.5f, 0.5f));
	Boxes.Add(Box);
	return Box;
}

void URewardRevealPresentationWidget::NativeConstruct()
{
	Super::NativeConstruct();
	if (ReceiveButton)
	{
		ReceiveButton->OnClicked().AddUObject(this, &URewardRevealPresentationWidget::OnReceiveClicked);
	}
}

void URewardRevealPresentationWidget::NativeDestruct()
{
	OnPresentationClosed.Broadcast();
	OnPresentationClosed.Clear();
	if (ReceiveButton)
	{
		ReceiveButton->OnClicked().RemoveAll(this);
	}
	Super::NativeDestruct();
}

void URewardRevealPresentationWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);

	if (bToastMode)
	{
		TickToastMotion();
		return;
	}

	// 0) 카운트다운 텍스트 — 초가 바뀔 때만 갱신 (5→4→3→2→1)
	if (CountdownText && !bPackageMode && !bClosing)
	{
		const float Remain = (AutoCloseElapsed < 0.f) ? HoldDelay : FMath::Max(HoldDelay - AutoCloseElapsed, 0.f);
		const int32 Secs = FMath::CeilToInt(Remain);
		if (Secs != LastShownSec)
		{
			LastShownSec = Secs;
			CountdownText->SetText(FText::Format(NSLOCTEXT("Reward", "Countdown", "{0}초 후 자동으로 받기"), FText::AsNumber(FMath::Max(Secs, 0))));
		}
	}

	// 1) 홀드 만료 → 닫기
	if (!bClosing && !bPackageMode && AutoCloseElapsed >= 0.f)
	{
		AutoCloseElapsed += InDeltaTime;
		if (AutoCloseElapsed >= HoldDelay)
		{
			BeginClose();
		}
	}

	// 2) 페이드아웃 닫기
	if (bClosing)
	{
		CloseElapsed += InDeltaTime;
		const float T = FMath::Clamp(CloseElapsed / CloseDuration, 0.f, 1.f);
		SetRenderOpacity(1.f - T);
		if (T >= 1.f)
		{
			RemoveFromParent();
		}
	}
}

bool URewardRevealPresentationWidget::IsRevealComplete() const
{
	if (bToastMode)
	{
		return ToastClock >= ToastTimeline.EnterEnd;
	}
	return AutoCloseElapsed >= 0.f;
}

TArray<UWidget*, TInlineAllocator<6>> URewardRevealPresentationWidget::GetToastChrome() const
{
	return { ToastFadeBG, ToastRuleTopBox, ToastRuleBottomBox, TitleText, ToastDividerL, ToastDividerR };
}

void URewardRevealPresentationWidget::TickToastMotion()
{
	const double Now = FPlatformTime::Seconds();
	if (ToastClock < 0.f)
	{
		ToastBandHeight = ToastBandRoot ? static_cast<float>(ToastBandRoot->GetCachedGeometry().GetLocalSize().Y) : 0.f;
		if (ToastBandHeight <= 0.f && ++ToastLayoutWaitTicks < MaxToastLayoutWaitTicks)
		{
			return;
		}
		if (ToastBandHeight <= 0.f)
		{
			UE_LOG(LogTemp, Warning, TEXT("[RewardToast] ToastBandRoot 높이를 못 읽음 — 위아래 선이 가운데에서 벌어지지 않는다"));
		}
		ToastBaseTransforms.Reset();
		for (const UWidget* Chrome : GetToastChrome())
		{
			ToastBaseTransforms.Add(Chrome ? Chrome->GetRenderTransform() : FWidgetTransform());
		}
		ToastClock = 0.f;
		ToastLastRealTime = Now;
	}
	else
	{
		// 실제 흐른 시간으로 센다 ― 위젯 델타는 느린 프레임에서 1/8초로 잘려 연출이 늘어진다
		float TimeScale = 1.f;
#if !UE_BUILD_SHIPPING
		TimeScale = FMath::Max(RewardRevealToastPrivate::CVarRewardToastTimeScale.GetValueOnGameThread(), 0.f);
#endif
		ToastClock += static_cast<float>(Now - ToastLastRealTime) * TimeScale;
		ToastLastRealTime = Now;
	}

	float T = ToastClock;
#if !UE_BUILD_SHIPPING
	const float FreezeAt = RewardRevealToastPrivate::CVarRewardToastFreezeAt.GetValueOnGameThread();
	if (FreezeAt >= 0.f)
	{
		T = FMath::Min(FreezeAt, ToastTimeline.Total);
		ToastClock = FMath::Min(ToastClock, ToastTimeline.HoldEnd);
	}
#endif

	if (!bToastSoundPlayed && !Boxes.IsEmpty() && T >= ToastTimeline.SoundAt)
	{
		bToastSoundPlayed = true;
		if (USoundManagerSubsystem* SoundMgr = GetGameInstance() ? GetGameInstance()->GetSubsystem<USoundManagerSubsystem>() : nullptr)
		{
			SoundMgr->PlaySound(TEXT("Reward_Reveal"));
		}
	}

	if (FMotionGate::IsReduced())
	{
		// 움직임 없이 띠 전체만 짧게 나타났다 사라진다
		ApplyToastFrame(RewardToastMotion::RestFrame(Boxes.Num()));
		const float FadeIn = RewardToastMotion::Seg(T, 0.f, ReducedFadeSeconds);
		const float FadeOut = 1.f - RewardToastMotion::Seg(T, ToastTimeline.Total - ReducedFadeSeconds, ReducedFadeSeconds);
		SetRenderOpacity(FMath::Min(FadeIn, FadeOut));
	}
	else
	{
		ApplyToastFrame(RewardToastMotion::Sample(T, ToastParams, Boxes.Num(), ToastBandHeight, ToastTimeline));
		SetRenderOpacity(1.f);
	}

	if (ToastClock >= ToastTimeline.Total)
	{
		RemoveFromParent();
	}
}

void URewardRevealPresentationWidget::ApplyToastFrame(const RewardToastMotion::FFrame& Frame)
{
	const RewardToastMotion::FPose* Poses[] = { &Frame.BandBG, &Frame.RuleTop, &Frame.RuleBottom, &Frame.Title, &Frame.DividerL, &Frame.DividerR };
	const TArray<UWidget*, TInlineAllocator<6>> Chrome = GetToastChrome();
	for (int32 i = 0; i < Chrome.Num() && i < ToastBaseTransforms.Num(); ++i)
	{
		RewardRevealToastPrivate::ApplyToastPose(Chrome[i], ToastBaseTransforms[i], *Poses[i]);
	}
	for (int32 i = 0; i < Boxes.Num() && i < Frame.Cards.Num(); ++i)
	{
		RewardRevealToastPrivate::ApplyToastPose(Boxes[i], FWidgetTransform(), Frame.Cards[i]);
	}
}

void URewardRevealPresentationWidget::OnReceiveClicked()
{
	BeginClose();
}

void URewardRevealPresentationWidget::BeginClose()
{
	if (bClosing) { return; }
	bClosing = true;
	CloseElapsed = 0.f;
	// 토스트는 시간표가 퇴장까지 소유한다 — 여기 오는 건 띠를 못 만든 경우뿐이라 바로 내린다
	if (bToastMode)
	{
		RemoveFromParent();
	}
}
