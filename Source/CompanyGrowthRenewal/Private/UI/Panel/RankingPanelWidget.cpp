#include "UI/Panel/RankingPanelWidget.h"
#include "UI/Element/Common/PanelHeaderWidget.h"
#include "Player/MainMapPlayerController.h"
#include "UI/Element/Cards/RankingEntryCardWidget.h"
#include "UI/Element/Buttons/ButtonWidget.h"
#include "UI/Element/Buttons/CloseButtonWidget.h"
#include "UI/Ranking/RankingBuildingPreviewRenderer.h"
#include "Manager/RankingManagerSubsystem.h"
#include "Manager/TableManagerSubsystem.h"
#include "Manager/FirebaseAuthSubsystem.h"
#include "Manager/GameClockSubsystem.h"
#include "Manager/SaveLoadManager.h"
#include "Manager/ResourceItemManager.h"
#include "Enum/ResourceType.h"
#include "Data/GameSaveData.h"
#include "Enum/WidgetType.h"
#include "Components/ScrollBox.h"
#include "Components/WidgetSwitcher.h"
#include "Components/Spacer.h"
#include "Components/Button.h"
#include "Components/Image.h"
#include "Components/TextBlock.h"
#include "CommonButtonBase.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Global/GlobalUtilFunctions.h"
#include "Groups/CommonButtonGroupBase.h"
#include "Manager/SoundManagerSubsystem.h"
#include "Misc/DateTime.h"
#include "TimerManager.h"
#include "UI/UISoundTags.h"

URankingPanelWidget::URankingPanelWidget()
{
	AppearPopTargetName = TEXT("RankingBody");
}

namespace RankingPanelPresentation
{
	// 로딩=가라앉은 슬레이트 #8FA2B8, 실패=재시도 가능 앰버 #C77E08 (둘 다 linear 환산값)
	static const FLinearColor LoadingInk(0.275f, 0.361f, 0.479f, 1.f);
	static const FLinearColor FailedInk(0.571f, 0.209f, 0.002f, 1.f);
	// 칸 수를 3으로 고정해 가운데 정렬 라벨이 좌우로 흔들리지 않게 한다
	static const TCHAR* LoadingDots[3] = { TEXT(".  "), TEXT(".. "), TEXT("...") };

	static UTextBlock* MessageText(UUserWidget* Owner, int32 TabIndex)
	{
		return Owner ? Cast<UTextBlock>(Owner->GetWidgetFromName(FName(*FString::Printf(TEXT("RankingEmpty%d"), TabIndex)))) : nullptr;
	}

	// 빈 상태 워터마크 글리프. 로딩/실패 때는 숨긴다 — 아이콘이 "비었다"는 뜻이라 오해를 만든다.
	static void SetEmptyGlyphVisible(UUserWidget* Owner, int32 TabIndex, bool bVisible)
	{
		if (!Owner) return;
		if (UWidget* Glyph = Owner->GetWidgetFromName(FName(*FString::Printf(TEXT("RankingEmptyIcon%d"), TabIndex))))
		{
			Glyph->SetVisibility(bVisible ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
		}
	}

	static FName WidgetName(int32 TabIndex, int32 Rank, const TCHAR* Suffix)
	{
		return FName(*FString::Printf(TEXT("Podium%d%d%s"), TabIndex, Rank, Suffix));
	}
}

void URankingPanelWidget::NativeConstruct()
{
	Super::NativeConstruct();
	if (UGameInstance* GI = GetGameInstance())
	{
		RankingMgr = GI->GetSubsystem<URankingManagerSubsystem>();
		TableMgr = GI->GetSubsystem<UTableManagerSubsystem>();
	}
	TabButtonGroup = NewObject<UCommonButtonGroupBase>(this);
	TabButtonGroup->SetSelectionRequired(true);
	for (UCommonButtonBase* Tab : {MarketCapTab.Get(), WeeklyRevenueTab.Get()})
	{
		if (!Tab) continue;
		Tab->SetIsSelectable(true);
		TabButtonGroup->AddWidget(Tab);
		// 전환음은 이 패널이 낸다 — 버튼 자체 클릭음을 끊어 두 발을 막는다
		if (UButtonWidget* TabBtn = Cast<UButtonWidget>(Tab)) TabBtn->SetPlayClickSound(false);
	}
	TabButtonGroup->OnSelectedButtonBaseChanged.AddDynamic(this, &URankingPanelWidget::OnTabSelectionChanged);
	TabButtonGroup->SelectButtonAtIndex(0);
	// 빈 목록 잉크는 텍스트 스타일이 구운 값이라, C++ 이 로딩/실패 색으로 덮기 전에 한 번 받아 둔다
	if (UTextBlock* Message = RankingPanelPresentation::MessageText(this, 0)) ListMessageInkDefault = Message->GetColorAndOpacity().GetSpecifiedColor();
	CurrentTabIndex = 0;
	if (ContentSwitcher)
	{
		ContentSwitcher->SetActiveWidgetIndex(0);
		ContentSwitcher->SetClipping(EWidgetClipping::ClipToBounds);
	}
	// WBP 의 표기는 디자이너 미리보기용 예시 문구다 ― 보드가 오기 전엔 접는다
	RefreshLeaderboardAge();
	for (int32 TabIndex = 0; TabIndex < 2; ++TabIndex)
	{
		for (int32 Rank = 1; Rank <= 3; ++Rank)
		{
			if (UCommonButtonBase* Visit = Cast<UCommonButtonBase>(GetWidgetFromName(RankingPanelPresentation::WidgetName(TabIndex, Rank, TEXT("Visit")))))
			{
				Visit->OnClicked().AddWeakLambda(this, [this, TabIndex, Rank]()
				{
					if (PodiumEntries[TabIndex].IsValidIndex(Rank - 1)) VisitEntry(PodiumEntries[TabIndex][Rank - 1], OwnPlayerIds[TabIndex]);
				});
			}
			if (!PreviewMaterialBase)
			{
				if (UImage* PreviewImage = Cast<UImage>(GetWidgetFromName(RankingPanelPresentation::WidgetName(TabIndex, Rank, TEXT("Building")))))
					PreviewMaterialBase = Cast<UMaterialInterface>(PreviewImage->GetBrush().GetResourceObject());
			}
		}
		RefreshPodium(TabIndex);
	}
	for (URankingEntryCardWidget* OwnCard : {MyRankingEntryCard.Get(), MyLevelRankingEntryCard.Get()})
	{
		if (OwnCard)
		{
			OwnCard->SetVisitEnabled(false);
			if (UImage* RowSurface = Cast<UImage>(OwnCard->GetWidgetFromName(TEXT("RankingRowSurface")))) RowSurface->SetColorAndOpacity(FLinearColor::Transparent);
		}
	}
	if (UCloseButtonWidget* PanelCloseButton = PanelHeader ? PanelHeader->GetCloseButton() : nullptr) PanelCloseButton->OnCloseClicked.AddDynamic(this, &URankingPanelWidget::OnCloseButtonClicked);
	for (int32 TabIndex = 0; TabIndex < 2; ++TabIndex)
	{
		UCommonButtonBase* Tab = TabIndex == 0 ? MarketCapTab.Get() : WeeklyRevenueTab.Get();
		if (!Tab) continue;
		// 이미 선택된 탭은 그룹 선택이 안 바뀌어 재시도가 걸리지 않는다 — 클릭을 직접 받는다
		Tab->OnClicked().AddWeakLambda(this, [this, TabIndex]()
		{
			if (!bSessionActive || TabIndex != CurrentTabIndex || bTabLoaded[TabIndex] || bTabRequested[TabIndex]) return;
			if (UGameInstance* GI = GetGameInstance())
			{
				if (USoundManagerSubsystem* SM = GI->GetSubsystem<USoundManagerSubsystem>()) SM->PlayUISound(CGUISoundTags::TabSwitch);
			}
			SwitchToTab(TabIndex);
		});
	}
	if (BackgroundBtn) BackgroundBtn->OnClicked.AddDynamic(this, &URankingPanelWidget::OnBackgroundClicked);
}

void URankingPanelWidget::NativeDestruct()
{
	if (RankingMgr) RankingMgr->CancelPendingVisit();
	ReleasePresentation();
	if (TabButtonGroup)
	{
		TabButtonGroup->OnSelectedButtonBaseChanged.RemoveAll(this);
		// 선택 필수인 채로 비우면 엔진이 남은 탭을 재선택한다(클릭음 또는 ensure)
		TabButtonGroup->SetSelectionRequired(false);
		// 재구성 때 새 그룹이 같은 탭을 받으므로 옛 그룹의 탭 바인딩을 끊는다
		TabButtonGroup->RemoveAll();
		TabButtonGroup = nullptr;
	}
	for (int32 TabIndex = 0; TabIndex < 2; ++TabIndex)
	{
		for (int32 Rank = 1; Rank <= 3; ++Rank)
		{
			if (UCommonButtonBase* Visit = Cast<UCommonButtonBase>(GetWidgetFromName(RankingPanelPresentation::WidgetName(TabIndex, Rank, TEXT("Visit"))))) Visit->OnClicked().RemoveAll(this);
		}
	}
	if (UCloseButtonWidget* PanelCloseButton = PanelHeader ? PanelHeader->GetCloseButton() : nullptr) PanelCloseButton->OnCloseClicked.RemoveAll(this);
	for (UCommonButtonBase* Tab : {MarketCapTab.Get(), WeeklyRevenueTab.Get()})
	{
		if (Tab) Tab->OnClicked().RemoveAll(this);
	}
	if (BackgroundBtn) BackgroundBtn->OnClicked.RemoveAll(this);
	Super::NativeDestruct();
}

void URankingPanelWidget::NativeOnActivated()
{
	Super::NativeOnActivated();
	ReleasePresentation();
	bSessionActive = true;
	if (RankingMgr)
	{
		RankingMgr->OnLeaderboardLoaded.AddUObject(this, &URankingPanelWidget::HandleLeaderboardLoaded);
		RankingMgr->OnOwnRankLoaded.AddUObject(this, &URankingPanelWidget::HandleOwnRankLoaded);
		RankingMgr->OnCitySnapshotLoaded.AddUObject(this, &URankingPanelWidget::ApplyPodiumSnapshot);
		RankingMgr->OnRankingError.AddUObject(this, &URankingPanelWidget::HandleRankingError);
		RankingMgr->OnVisitPendingEnded.AddUObject(this, &URankingPanelWidget::HandleVisitPendingEnded);
		RankingMgr->ForceUploadRevenueScore();
	}
	SwitchToTab(CurrentTabIndex);
	// 보드는 15분마다 만들어진다 ― 열려 있는 동안 분 단위 경과만 다시 쓴다(NativeTick 없이)
	if (GetWorld()) GetWorld()->GetTimerManager().SetTimer(LeaderboardAgeTimer, this, &URankingPanelWidget::RefreshLeaderboardAge, 60.f, true);
}

void URankingPanelWidget::NativeOnDeactivated()
{
	if (RankingMgr) RankingMgr->CancelPendingVisit();
	ReleasePresentation();
	if (AMainMapPlayerController* PC = Cast<AMainMapPlayerController>(GetWorld() ? GetWorld()->GetFirstPlayerController() : nullptr))
	{
		if (PC->GetCurrentInputMode() == EInputMode::UI) PC->GoToNormalMode();
	}
	Super::NativeOnDeactivated();
}

void URankingPanelWidget::ReleasePresentation()
{
	bSessionActive = false;
	bVisitBusy = false;
	if (RankingMgr)
	{
		RankingMgr->OnLeaderboardLoaded.RemoveAll(this);
		RankingMgr->OnOwnRankLoaded.RemoveAll(this);
		RankingMgr->OnCitySnapshotLoaded.RemoveAll(this);
		RankingMgr->OnRankingError.RemoveAll(this);
		RankingMgr->OnVisitPendingEnded.RemoveAll(this);
	}
	if (GetWorld()) for (auto& Pair : SnapshotTimeouts) GetWorld()->GetTimerManager().ClearTimer(Pair.Value);
	if (GetWorld()) GetWorld()->GetTimerManager().ClearTimer(LeaderboardAgeTimer);
	SnapshotTimeouts.Reset(); RequestedSnapshotIds.Reset(); CompletedSnapshotIds.Reset(); SnapshotStatuses.Reset(); PreviewMaterials.Reset();
	StopListLoadingPulse(ListLoadingTab);
	if (RevenueLeaderboardScrollBox) RevenueLeaderboardScrollBox->ClearChildren();
	if (LevelLeaderboardScrollBox) LevelLeaderboardScrollBox->ClearChildren();
	for (int32 TabIndex = 0; TabIndex < 2; ++TabIndex)
	{
		if (GetWorld()) GetWorld()->GetTimerManager().ClearTimer(LeaderboardTimeouts[TabIndex]);
		PodiumEntries[TabIndex].Reset(); OwnPlayerIds[TabIndex].Reset();
		ListEntryIdentities[TabIndex].Reset();
		OwnCardEntries[TabIndex] = FRankingEntry();
		bOwnRankRequested[TabIndex] = false; bOwnRankKnown[TabIndex] = false;
		OwnServerRanks[TabIndex] = 0; OwnServerScores[TabIndex] = 0;
		if (URankingEntryCardWidget* OwnCard = TabIndex == 0 ? MyRankingEntryCard.Get() : MyLevelRankingEntryCard.Get())
		{
			FRankingEntry EmptyEntry;
			EmptyEntry.HQLevel = 0;
			OwnCard->SetEntryData(EmptyEntry);
			OwnCard->SetScoreAvailable(false);
			OwnCard->SetVisitEnabled(false);
		}
		bTabLoaded[TabIndex] = false; bTabRequested[TabIndex] = false;
		LeaderboardBuiltAt[TabIndex] = 0;
		// 로딩/실패 잉크를 남긴 채 풀로 돌아가면 다음 NativeConstruct 가 그 색을 저작 기본 잉크로 잡는다
		if (UTextBlock* Message = RankingPanelPresentation::MessageText(this, TabIndex)) Message->SetColorAndOpacity(ListMessageInkDefault);
		RefreshPodium(TabIndex);
	}
	RefreshLeaderboardAge();
	if (BuildingPreview) BuildingPreview->Release();
	BuildingPreview = nullptr;
}

void URankingPanelWidget::OnTabSelectionChanged(UCommonButtonBase* SelectedButton, int32 ButtonIndex)
{
	if (UGameInstance* GI = GetGameInstance())
	{
		if (USoundManagerSubsystem* SM = GI->GetSubsystem<USoundManagerSubsystem>()) SM->PlayUISound(CGUISoundTags::TabSwitch);
	}
	SwitchToTab(ButtonIndex);
}
void URankingPanelWidget::OnCloseButtonClicked() { DeactivateWidget(); }
void URankingPanelWidget::OnBackgroundClicked() { DeactivateWidget(); }

void URankingPanelWidget::StartListLoadingPulse(int32 TabIndex)
{
	ListLoadingTab = TabIndex;
	ListLoadingPhase = 0;
	AdvanceListLoadingPulse();
	// 응답이 15초까지 걸려 정지 화면으로 보인다 — NativeTick 없이 타이머로만 점을 돌린다
	if (GetWorld()) GetWorld()->GetTimerManager().SetTimer(ListLoadingPulse, this, &URankingPanelWidget::AdvanceListLoadingPulse, 0.35f, true);
}

void URankingPanelWidget::AdvanceListLoadingPulse()
{
	UTextBlock* Message = RankingPanelPresentation::MessageText(this, ListLoadingTab);
	if (!Message) return;
	Message->SetText(FText::FromString(FString(TEXT("랭킹 불러오는 중 ")) + RankingPanelPresentation::LoadingDots[ListLoadingPhase % 3]));
	++ListLoadingPhase;
}

void URankingPanelWidget::StopListLoadingPulse(int32 TabIndex)
{
	if (ListLoadingTab != TabIndex) return;
	ListLoadingTab = INDEX_NONE;
	if (GetWorld()) GetWorld()->GetTimerManager().ClearTimer(ListLoadingPulse);
}

FText URankingPanelWidget::FormatLeaderboardAge(int64 BuiltAtUnix, int64 NowUnix)
{
	if (BuiltAtUnix <= 0) return FText::GetEmpty();
	// 서버와 기기 시계가 몇 초 어긋나 만든 시각이 미래로 와도 「방금」으로 본다
	const int64 Minutes = FMath::Max<int64>(0, NowUnix - BuiltAtUnix) / 60;
	if (Minutes < 1) return FText::FromString(TEXT("방금 기준"));
	return FText::FromString(FString::Printf(TEXT("%s 전 기준"), *UGlobalUtilFunctions::FormatDurationKorean(static_cast<double>(Minutes * 60)).ToString()));
}

void URankingPanelWidget::RefreshLeaderboardAge()
{
	if (!LeaderboardAgeText) return;
	FText Label;
	if (bTabLoaded[CurrentTabIndex] && LeaderboardBuiltAt[CurrentTabIndex] > 0)
	{
		// 게임 인스턴스가 없는 시험 환경은 기기 UTC ― 표시 전용이라 시각 권위가 필요 없다
		const UGameClockSubsystem* Clock = GetGameInstance() ? GetGameInstance()->GetSubsystem<UGameClockSubsystem>() : nullptr;
		const int64 NowUnix = Clock ? Clock->GetServerNowUnix() : FDateTime::UtcNow().ToUnixTimestamp();
		Label = FormatLeaderboardAge(LeaderboardBuiltAt[CurrentTabIndex], NowUnix);
	}
	LeaderboardAgeText->SetText(Label);
	LeaderboardAgeText->SetVisibility(Label.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
}


void URankingPanelWidget::SwitchToTab(int32 TabIndex)
{
	if (TabIndex < 0 || TabIndex > 1) return;
	CurrentTabIndex = TabIndex;
	if (ContentSwitcher) ContentSwitcher->SetActiveWidgetIndex(TabIndex);
	RefreshLeaderboardAge();
	if (bSessionActive && RankingMgr && !bTabLoaded[TabIndex] && !bTabRequested[TabIndex])
	{
		bTabRequested[TabIndex] = true;
		if (UTextBlock* EmptyText = Cast<UTextBlock>(GetWidgetFromName(FName(*FString::Printf(TEXT("RankingEmpty%d"), TabIndex)))))
		{
			EmptyText->SetColorAndOpacity(RankingPanelPresentation::LoadingInk);
			RankingPanelPresentation::SetEmptyGlyphVisible(this, TabIndex, false);
			StartListLoadingPulse(TabIndex);
			EmptyText->SetVisibility(ESlateVisibility::HitTestInvisible);
		}
		if (GetWorld()) GetWorld()->GetTimerManager().SetTimer(LeaderboardTimeouts[TabIndex], FTimerDelegate::CreateWeakLambda(this, [this, TabIndex]() { FailLeaderboardRequest(TabIndex); }), 15.f, false);
		RankingMgr->FetchLeaderboard(TabIndex);
	}
}

void URankingPanelWidget::HandleLeaderboardLoaded(int32 TabIndex, const TArray<FRankingEntry>& Entries)
{
	if (!bSessionActive || TabIndex < 0 || TabIndex > 1) return;
	FRankingEntry OwnEntry;
	// 보드 행의 pid 와 표시 이름의 정본 = 인증 세션(서버 players.profile)
	if (const UFirebaseAuthSubsystem* Auth = GetGameInstance()->GetSubsystem<UFirebaseAuthSubsystem>())
	{
		OwnEntry.Pid = Auth->GetPid();
		OwnEntry.DisplayName = Auth->GetDisplayName();
	}
	bool bOwnScoreAvailable = false;
	bool bOwnListed = false;
	for (const FRankingEntry& Entry : Entries)
	{
		if (!OwnEntry.Pid.IsEmpty() && Entry.Pid == OwnEntry.Pid) { OwnEntry = Entry; bOwnScoreAvailable = true; bOwnListed = true; break; }
	}
	if (OwnEntry.DisplayName.IsEmpty()) OwnEntry.DisplayName = TEXT("나");
	if (USaveLoadManager* SaveMgr = GetGameInstance()->GetSubsystem<USaveLoadManager>())
	{
		if (USaveGame_GameData* SaveData = SaveMgr->GetCurrentSaveData())
		{
			OwnEntry.HQLevel = SaveData->GameData.HQLevel;
			OwnEntry.ProfileImageID = SaveData->GameData.ProfileImageID;
		}
	}
	if (!bOwnScoreAvailable && TabIndex == 0)
	{
		if (UResourceItemManager* Resources = GetGameInstance()->GetSubsystem<UResourceItemManager>())
		{
			OwnEntry.TotalRevenue = Resources->GetResourceAmount(EResourceType::MarketCap);
			bOwnScoreAvailable = true;
		}
	}
	OwnCardEntries[TabIndex] = OwnEntry;
	ApplyLeaderboard(TabIndex, Entries, OwnEntry, bOwnScoreAvailable, RankingMgr ? RankingMgr->GetLeaderboardBuiltAt(TabIndex) : 0);
	// 상위 100 스냅샷에 내가 없을 때만 실시간 순위를 묻는다 ― 그 전까지는 위 로컬 값이 카드를 채운다
	if (!bOwnListed && !OwnEntry.Pid.IsEmpty())
	{
		if (bOwnRankKnown[TabIndex]) ApplyOwnServerRank(TabIndex);
		else if (!bOwnRankRequested[TabIndex] && RankingMgr) { bOwnRankRequested[TabIndex] = true; RankingMgr->FetchOwnRank(TabIndex); }
	}
	RequestPodiumSnapshots(TabIndex);
}

void URankingPanelWidget::HandleOwnRankLoaded(int32 TabIndex, bool bRanked, int32 Rank, int64 Score)
{
	if (!bSessionActive || TabIndex < 0 || TabIndex > 1 || !bOwnRankRequested[TabIndex]) return;
	// 순위 없음(점수 0·이번 주 기록 없음) ― 카드는 로컬 폴백 그대로 둔다
	if (!bRanked) return;
	bOwnRankKnown[TabIndex] = true;
	OwnServerRanks[TabIndex] = Rank;
	OwnServerScores[TabIndex] = Score;
	ApplyOwnServerRank(TabIndex);
}

void URankingPanelWidget::ApplyOwnServerRank(int32 TabIndex)
{
	FRankingEntry& OwnEntry = OwnCardEntries[TabIndex];
	OwnEntry.Rank = OwnServerRanks[TabIndex];
	OwnEntry.TotalRevenue = OwnServerScores[TabIndex];
	if (URankingEntryCardWidget* OwnCard = TabIndex == 0 ? MyRankingEntryCard.Get() : MyLevelRankingEntryCard.Get())
	{
		OwnCard->SetEntryData(OwnEntry);
		OwnCard->SetScoreAvailable(true);
		OwnCard->SetVisitEnabled(false);
	}
}

void URankingPanelWidget::ApplyLeaderboard(int32 TabIndex, const TArray<FRankingEntry>& Entries, const FRankingEntry& OwnEntry, bool bOwnScoreAvailable, int64 BuiltAtUnix)
{
	if (TabIndex < 0 || TabIndex > 1) return;
	if (!TableMgr && GetGameInstance()) TableMgr = GetGameInstance()->GetSubsystem<UTableManagerSubsystem>();
	if (GetWorld()) GetWorld()->GetTimerManager().ClearTimer(LeaderboardTimeouts[TabIndex]);
	bTabRequested[TabIndex] = false;
	bTabLoaded[TabIndex] = true; OwnPlayerIds[TabIndex] = OwnEntry.Pid;
	LeaderboardBuiltAt[TabIndex] = FMath::Max<int64>(0, BuiltAtUnix);
	RefreshLeaderboardAge();
	PodiumEntries[TabIndex].SetNum(3);
	for (FRankingEntry& Entry : PodiumEntries[TabIndex]) Entry = FRankingEntry();
	for (const FRankingEntry& Entry : Entries)
	{
		if (Entry.Rank >= 1 && Entry.Rank <= 3) PodiumEntries[TabIndex][Entry.Rank - 1] = Entry;
	}
	RefreshPodium(TabIndex);
	URankingEntryCardWidget* OwnCard = TabIndex == 0 ? MyRankingEntryCard.Get() : MyLevelRankingEntryCard.Get();
	if (OwnCard) { OwnCard->SetEntryData(OwnEntry); OwnCard->SetScoreAvailable(bOwnScoreAvailable); OwnCard->SetVisitEnabled(false); }
	PopulateScrollBox(TabIndex == 0 ? RevenueLeaderboardScrollBox.Get() : LevelLeaderboardScrollBox.Get(), Entries, OwnEntry.Pid);
	if (UTextBlock* EmptyText = Cast<UTextBlock>(GetWidgetFromName(FName(*FString::Printf(TEXT("RankingEmpty%d"), TabIndex)))))
	{
		StopListLoadingPulse(TabIndex);
		EmptyText->SetColorAndOpacity(ListMessageInkDefault);
		EmptyText->SetText(FText::FromString(TEXT("아직 등록된 기업이 없습니다")));
		const bool bHasRows = Entries.ContainsByPredicate([](const FRankingEntry& Entry) { return Entry.Rank > 3; });
		EmptyText->SetVisibility(bHasRows ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
		RankingPanelPresentation::SetEmptyGlyphVisible(this, TabIndex, !bHasRows);
	}
}

void URankingPanelWidget::RefreshPodium(int32 TabIndex)
{
	for (int32 Rank = 1; Rank <= 3; ++Rank)
	{
		const FRankingEntry* Entry = PodiumEntries[TabIndex].IsValidIndex(Rank - 1) ? &PodiumEntries[TabIndex][Rank - 1] : nullptr;
		const bool bHasEntry = Entry && Entry->Rank == Rank && !Entry->Pid.IsEmpty();
		auto SetText = [this, TabIndex, Rank](const TCHAR* Suffix, const FText& Value)
		{
			if (UTextBlock* Label = Cast<UTextBlock>(GetWidgetFromName(RankingPanelPresentation::WidgetName(TabIndex, Rank, Suffix)))) Label->SetText(Value);
		};
		SetText(TEXT("Name"), bHasEntry ? FText::FromString(Entry->DisplayName) : FText::FromString(TEXT("순위 대기")));
		SetText(TEXT("Level"), bHasEntry ? FText::FromString(FString::Printf(TEXT("Lv.%d"), Entry->HQLevel)) : FText::GetEmpty());
		SetText(TEXT("Score"), bHasEntry ? UGlobalUtilFunctions::AbbreviateNumber(Entry->TotalRevenue, ENumberAbbrevStyle::Auto, ENumberRoundMode::Floor) : FText::GetEmpty());
		UMaterialInstanceDynamic* Preview = bHasEntry ? PreviewMaterials.FindRef(Entry->Pid) : nullptr;
		FText Status;
		if (bHasEntry && !Preview)
		{
			const FText* CachedStatus = SnapshotStatuses.Find(Entry->Pid);
			Status = CachedStatus ? *CachedStatus : FText::FromString(TEXT("건물 불러오는 중"));
		}
		SetText(TEXT("Status"), Status);
		if (UImage* BuildingImage = Cast<UImage>(GetWidgetFromName(RankingPanelPresentation::WidgetName(TabIndex, Rank, TEXT("Building")))))
		{
			if (!PreviewMaterialBase) PreviewMaterialBase = Cast<UMaterialInterface>(BuildingImage->GetBrush().GetResourceObject());
			if (Preview) BuildingImage->SetBrushFromMaterial(Preview);
			else if (PreviewMaterialBase) BuildingImage->SetBrushFromMaterial(PreviewMaterialBase);
			BuildingImage->SetVisibility(Preview ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Hidden);
		}
		if (UCommonButtonBase* Visit = Cast<UCommonButtonBase>(GetWidgetFromName(RankingPanelPresentation::WidgetName(TabIndex, Rank, TEXT("Visit")))))
		{
			Visit->SetIsEnabled(bHasEntry && Entry->Pid != OwnPlayerIds[TabIndex] && !bVisitBusy);
			Visit->SetVisibility(bHasEntry ? ESlateVisibility::Visible : ESlateVisibility::Hidden);
		}
	}
}

void URankingPanelWidget::RequestPodiumSnapshots(int32 TabIndex)
{
	if (!bSessionActive || !RankingMgr || !GetWorld()) return;
	for (const FRankingEntry& Entry : PodiumEntries[TabIndex])
	{
		if (Entry.Pid.IsEmpty() || RequestedSnapshotIds.Contains(Entry.Pid)) continue;
		if (RequestedSnapshotIds.Num() >= 6) { SnapshotStatuses.Add(Entry.Pid, FText::FromString(TEXT("다시 열면 건물을 표시합니다"))); continue; }
		const FString PlayerId = Entry.Pid;
		RequestedSnapshotIds.Add(PlayerId);
		FTimerHandle Timeout;
		GetWorld()->GetTimerManager().SetTimer(Timeout, FTimerDelegate::CreateWeakLambda(this, [this, PlayerId]()
		{
			SnapshotTimeouts.Remove(PlayerId);
			if (!PreviewMaterials.Contains(PlayerId)) SnapshotStatuses.Add(PlayerId, FText::FromString(TEXT("건물을 불러오지 못했습니다")));
			RefreshPodium(0); RefreshPodium(1);
		}), 15.f, false);
		SnapshotTimeouts.Add(PlayerId, Timeout);
		RankingMgr->FetchCitySnapshot(PlayerId);
	}
	RefreshPodium(TabIndex);
}

void URankingPanelWidget::ApplyPodiumSnapshot(const FString& PlayerId, const FCitySnapshot& Snapshot)
{
	const bool bCurrent = PodiumEntries[0].ContainsByPredicate([&PlayerId](const FRankingEntry& Entry) { return Entry.Pid == PlayerId; })
		|| PodiumEntries[1].ContainsByPredicate([&PlayerId](const FRankingEntry& Entry) { return Entry.Pid == PlayerId; });
	if (PlayerId.IsEmpty() || !bCurrent || CompletedSnapshotIds.Contains(PlayerId) || CompletedSnapshotIds.Num() >= 6) return;
	CompletedSnapshotIds.Add(PlayerId);
	if (FTimerHandle* Timeout = SnapshotTimeouts.Find(PlayerId))
	{
		if (GetWorld()) GetWorld()->GetTimerManager().ClearTimer(*Timeout);
		SnapshotTimeouts.Remove(PlayerId);
	}
	if (!BuildingPreview) BuildingPreview = NewObject<URankingBuildingPreviewRenderer>(this);
	if (Snapshot.Buildings.IsEmpty()) SnapshotStatuses.Add(PlayerId, FText::FromString(TEXT("등록된 건물 없음")));
	else if (UTextureRenderTarget2D* Target = BuildingPreview->CaptureRepresentative(GetWorld(), TableMgr, Snapshot))
	{
		if (PreviewMaterialBase)
		{
			UMaterialInstanceDynamic* Preview = UMaterialInstanceDynamic::Create(PreviewMaterialBase, this);
			Preview->SetTextureParameterValue(TEXT("RT"), Target);
			Preview->SetVectorParameterValue(TEXT("UVWindow"), FLinearColor(0, 0, 1, 1));
			Preview->SetScalarParameterValue(TEXT("OutlineThickness"), 0.f);
			PreviewMaterials.Add(PlayerId, Preview); SnapshotStatuses.Remove(PlayerId);
		}
		else SnapshotStatuses.Add(PlayerId, FText::FromString(TEXT("건물을 표시할 수 없습니다")));
	}
	else SnapshotStatuses.Add(PlayerId, FText::FromString(TEXT("건물을 표시할 수 없습니다")));
	RefreshPodium(0); RefreshPodium(1);
}

void URankingPanelWidget::FailLeaderboardRequest(int32 TabIndex)
{
	if (TabIndex < 0 || TabIndex > 1 || bTabLoaded[TabIndex] || !bTabRequested[TabIndex]) return;
	bTabRequested[TabIndex] = false;
	if (GetWorld()) GetWorld()->GetTimerManager().ClearTimer(LeaderboardTimeouts[TabIndex]);
	if (UTextBlock* EmptyText = Cast<UTextBlock>(GetWidgetFromName(FName(*FString::Printf(TEXT("RankingEmpty%d"), TabIndex)))))
	{
		StopListLoadingPulse(TabIndex);
		EmptyText->SetColorAndOpacity(RankingPanelPresentation::FailedInk);
		RankingPanelPresentation::SetEmptyGlyphVisible(this, TabIndex, false);
		EmptyText->SetText(FText::FromString(TEXT("랭킹을 불러오지 못했습니다. 탭을 다시 누르면 재시도합니다.")));
		EmptyText->SetVisibility(ESlateVisibility::HitTestInvisible);
	}
}

void URankingPanelWidget::HandleRankingError(const FString& ErrorMessage)
{
	FailLeaderboardRequest(0); FailLeaderboardRequest(1);
	for (auto& Pair : SnapshotTimeouts)
	{
		if (GetWorld()) GetWorld()->GetTimerManager().ClearTimer(Pair.Value);
		SnapshotStatuses.Add(Pair.Key, FText::FromString(TEXT("건물을 불러오지 못했습니다")));
	}
	SnapshotTimeouts.Reset(); RefreshPodium(0); RefreshPodium(1);
}

void URankingPanelWidget::VisitEntry(const FRankingEntry& Entry, const FString& OwnPlayerId)
{
	if (!bSessionActive || bVisitBusy || !RankingMgr || Entry.Pid.IsEmpty() || Entry.Pid == OwnPlayerId) return;
	RankingMgr->EnterVisitMode(Entry.Pid, Entry.DisplayName);
	// 즉시 실패(오프라인·서버 미연결)면 대기가 시작되지 않는다 ― 그때는 버튼을 그대로 둔다
	SetVisitBusy(RankingMgr->IsVisitPending());
}

void URankingPanelWidget::HandleVisitPendingEnded()
{
	SetVisitBusy(false);
}

void URankingPanelWidget::SetVisitBusy(bool bBusy)
{
	if (bVisitBusy == bBusy) return;
	bVisitBusy = bBusy;
	RefreshPodium(0); RefreshPodium(1);
	for (UScrollBox* ScrollBox : {RevenueLeaderboardScrollBox.Get(), LevelLeaderboardScrollBox.Get()})
	{
		if (!ScrollBox) continue;
		for (UWidget* Child : ScrollBox->GetAllChildren())
		{
			if (URankingEntryCardWidget* Card = Cast<URankingEntryCardWidget>(Child)) Card->SetVisitBusy(bBusy);
		}
	}
}

void URankingPanelWidget::PopulateScrollBox(UScrollBox* ScrollBox, const TArray<FRankingEntry>& Entries, const FString& OwnPlayerId)
{
	if (!ScrollBox || !TableMgr) return;
	const int32 TabIndex = ScrollBox == RevenueLeaderboardScrollBox.Get() ? 0 : 1;
	TArray<const FRankingEntry*> ListEntries;
	TArray<TPair<int32, FString>> Identities;
	for (const FRankingEntry& Entry : Entries)
	{
		if (Entry.Rank <= 3) continue;
		ListEntries.Add(&Entry);
		Identities.Emplace(Entry.Rank, Entry.Pid);
	}
	TArray<URankingEntryCardWidget*> ExistingCards;
	for (UWidget* Child : ScrollBox->GetAllChildren())
	{
		if (URankingEntryCardWidget* Card = Cast<URankingEntryCardWidget>(Child)) ExistingCards.Add(Card);
	}
	if (Identities == ListEntryIdentities[TabIndex] && ExistingCards.Num() == ListEntries.Num())
	{
		for (int32 Index = 0; Index < ListEntries.Num(); ++Index)
		{
			const FRankingEntry& Entry = *ListEntries[Index];
			ExistingCards[Index]->SetEntryData(Entry);
			ExistingCards[Index]->SetVisitEnabled(!Entry.Pid.IsEmpty() && Entry.Pid != OwnPlayerId);
		}
		return;
	}
	ScrollBox->ClearChildren();
	ListEntryIdentities[TabIndex] = MoveTemp(Identities);
	TSubclassOf<UUserWidget> CardClass = TableMgr->GetWidgetClass(EWidgetType::RankingEntryCard);
	if (!CardClass) return;
	for (const FRankingEntry* ListEntry : ListEntries)
	{
		const FRankingEntry& Entry = *ListEntry;
		URankingEntryCardWidget* Card = CreateWidget<URankingEntryCardWidget>(this, CardClass);
		if (!Card) continue;
		Card->SetVisitBusy(bVisitBusy);
		Card->SetEntryData(Entry); Card->SetVisitEnabled(!Entry.Pid.IsEmpty() && Entry.Pid != OwnPlayerId);
		Card->OnEntryCardClicked.AddWeakLambda(this, [this, TabIndex](const FRankingEntry& ClickedEntry) { VisitEntry(ClickedEntry, OwnPlayerIds[TabIndex]); });
		ScrollBox->AddChild(Card);
		USpacer* Gap = NewObject<USpacer>(this); Gap->SetSize(FVector2D(1.f, 8.f)); ScrollBox->AddChild(Gap);
	}
}
