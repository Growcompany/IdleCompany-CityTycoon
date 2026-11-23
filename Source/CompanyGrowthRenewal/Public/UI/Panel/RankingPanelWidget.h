#pragma once

#include "CoreMinimal.h"
#include "UI/AnimatedActivatableWidget.h"
#include "Data/RankingData.h"
#include "RankingPanelWidget.generated.h"

class UScrollBox;
class UTextBlock;
class UWidgetSwitcher;
class UCommonButtonBase;
class UCommonButtonGroupBase;
class UButton;
class URankingManagerSubsystem;
class UTableManagerSubsystem;
class UPanelHeaderWidget;
class URankingEntryCardWidget;
class URankingBuildingPreviewRenderer;
class UMaterialInstanceDynamic;
class UMaterialInterface;

UCLASS()
class COMPANYGROWTHRENEWAL_API URankingPanelWidget : public UAnimatedActivatableWidget
{
	GENERATED_BODY()

public:
	URankingPanelWidget();
	// 실데이터와 UI 검증이 같은 표시 경로를 사용하며 네트워크 조회를 일으키지 않는다.
	void ApplyLeaderboard(int32 TabIndex, const TArray<FRankingEntry>& Entries, const FRankingEntry& OwnEntry, bool bOwnScoreAvailable = true, int64 BuiltAtUnix = 0);
	void ApplyPodiumSnapshot(const FString& PlayerId, const FCitySnapshot& Snapshot);

	// 상위 100 스냅샷이 몇 분 전 것인지(「방금 기준」/「N분 전 기준」). BuiltAt 0 = 빈 텍스트 = 표기 숨김
	static FText FormatLeaderboardAge(int64 BuiltAtUnix, int64 NowUnix);

protected:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	virtual void NativeOnActivated() override;
	virtual void NativeOnDeactivated() override;

	UPROPERTY(BlueprintReadWrite, meta = (BindWidget))
	TObjectPtr<URankingEntryCardWidget> MyRankingEntryCard = nullptr;
	UPROPERTY(BlueprintReadWrite, meta = (BindWidget))
	TObjectPtr<UScrollBox> RevenueLeaderboardScrollBox = nullptr;
	UPROPERTY(BlueprintReadWrite, meta = (BindWidget))
	TObjectPtr<URankingEntryCardWidget> MyLevelRankingEntryCard = nullptr;
	UPROPERTY(BlueprintReadWrite, meta = (BindWidget))
	TObjectPtr<UScrollBox> LevelLeaderboardScrollBox = nullptr;
	UPROPERTY(BlueprintReadWrite, meta = (BindWidget))
	TObjectPtr<UWidgetSwitcher> ContentSwitcher = nullptr;
	UPROPERTY(BlueprintReadWrite, meta = (BindWidget))
	TObjectPtr<UCommonButtonBase> MarketCapTab = nullptr;
	UPROPERTY(BlueprintReadWrite, meta = (BindWidget))
	TObjectPtr<UCommonButtonBase> WeeklyRevenueTab = nullptr;
	UPROPERTY(BlueprintReadWrite, meta = (BindWidget))
	TObjectPtr<UPanelHeaderWidget> PanelHeader;
	UPROPERTY(BlueprintReadWrite, meta = (BindWidget))
	TObjectPtr<UButton> BackgroundBtn = nullptr;
	// 선택 바인딩 ― C++ 빌드와 WBP 저작 사이에 다른 세션이 패널을 열어도 컴파일이 깨지지 않게 한다
	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> LeaderboardAgeText = nullptr;

private:
	UPROPERTY() TObjectPtr<URankingManagerSubsystem> RankingMgr = nullptr;
	UPROPERTY() TObjectPtr<UTableManagerSubsystem> TableMgr = nullptr;
	UPROPERTY() TObjectPtr<UCommonButtonGroupBase> TabButtonGroup = nullptr;
	UPROPERTY() TObjectPtr<URankingBuildingPreviewRenderer> BuildingPreview = nullptr;
	UPROPERTY() TMap<FString, TObjectPtr<UMaterialInstanceDynamic>> PreviewMaterials;
	UPROPERTY() TObjectPtr<UMaterialInterface> PreviewMaterialBase = nullptr;

	TArray<FRankingEntry> PodiumEntries[2];
	TArray<TPair<int32, FString>> ListEntryIdentities[2];
	FString OwnPlayerIds[2];

	// 내 카드 ― 목록에 내가 없으면 서버 실시간 순위로 채운다(패널 세션당 탭마다 1회 조회)
	FRankingEntry OwnCardEntries[2];
	bool bOwnRankRequested[2] = {false, false};
	bool bOwnRankKnown[2] = {false, false};
	int32 OwnServerRanks[2] = {0, 0};
	int64 OwnServerScores[2] = {0, 0};
	void HandleOwnRankLoaded(int32 TabIndex, bool bRanked, int32 Rank, int64 Score);
	void ApplyOwnServerRank(int32 TabIndex);
	TSet<FString> RequestedSnapshotIds;
	TSet<FString> CompletedSnapshotIds;
	TMap<FString, FText> SnapshotStatuses;
	TMap<FString, FTimerHandle> SnapshotTimeouts;
	FTimerHandle LeaderboardTimeouts[2];
	void FailLeaderboardRequest(int32 TabIndex);
	FTimerHandle ListLoadingPulse;
	int32 ListLoadingPhase = 0;
	int32 ListLoadingTab = INDEX_NONE;
	FLinearColor ListMessageInkDefault = FLinearColor::White;
	void StartListLoadingPulse(int32 TabIndex);
	void AdvanceListLoadingPulse();
	void StopListLoadingPulse(int32 TabIndex);
	bool bTabLoaded[2] = {false, false};
	bool bTabRequested[2] = {false, false};
	int64 LeaderboardBuiltAt[2] = {0, 0};
	FTimerHandle LeaderboardAgeTimer;
	void RefreshLeaderboardAge();
	bool bSessionActive = false;
	int32 CurrentTabIndex = 0;

	UFUNCTION() void OnTabSelectionChanged(UCommonButtonBase* SelectedButton, int32 ButtonIndex);
	UFUNCTION() void OnCloseButtonClicked();
	UFUNCTION() void OnBackgroundClicked();
	void HandleLeaderboardLoaded(int32 TabIndex, const TArray<FRankingEntry>& Entries);
	void HandleRankingError(const FString& ErrorMessage);
	void PopulateScrollBox(UScrollBox* ScrollBox, const TArray<FRankingEntry>& Entries, const FString& OwnPlayerId);
	void SwitchToTab(int32 TabIndex);
	void RefreshPodium(int32 TabIndex);
	void RequestPodiumSnapshots(int32 TabIndex);
	void VisitEntry(const FRankingEntry& Entry, const FString& OwnPlayerId);
	void ReleasePresentation();

	// 방문할 도시를 받는 동안(최대 15초) 방문 버튼을 꺼 둔다 ― 누른 반응이 없어 연타하거나 다른 도시를 누르지 않게
	bool bVisitBusy = false;
	void SetVisitBusy(bool bBusy);
	void HandleVisitPendingEnded();
};
